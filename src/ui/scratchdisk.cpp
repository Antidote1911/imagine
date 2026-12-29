#include "scratchdisk.h"

#include "canvaswidget.h"
#include "documentarea.h"
#include "mainwindow.h"
#include "preferences.h"
#include "session.h"
#include "../core/smartobject.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStatusBar>

#include <algorithm>

#ifdef Q_OS_LINUX
#include <sys/vfs.h>
#endif

namespace {

constexpr int kSettleMs = 150;               // après une modification
constexpr int kAgainMs = 10000;              // au-dessus du plafond, mais plus rien à prendre
constexpr std::chrono::microseconds kSlice{2000};
constexpr size_t kBatch = 64u << 20;

#ifdef Q_OS_LINUX
bool keptInMemory(QString folder)
{
    // Un dossier pas encore créé est sur le disque de celui qui le contient
    while (!QFileInfo::exists(folder) && folder.size() > 1) folder = QFileInfo(folder).path();
    struct statfs s;
    if (statfs(QFile::encodeName(folder).constData(), &s) != 0) return false;
    const auto type = static_cast<unsigned long>(s.f_type) & 0xffffffffUL;
    return type == 0x01021994UL || type == 0x858458f6UL; // tmpfs, ramfs
}
#endif

} // namespace

QString ScratchDisk::systemFolder()
{
    static const QString folder = [] {
        const QString temp = QDir::tempPath();
#ifdef Q_OS_LINUX
        if (keptInMemory(temp)) {
            const QString var = QStringLiteral("/var/tmp"), cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
            if (QFileInfo(var).isWritable() && !keptInMemory(var)) return var;
            if (!cache.isEmpty() && !keptInMemory(cache)) return cache + QStringLiteral("/imagine/scratch");
        }
#endif
        return temp;
    }();
    return folder;
}

QStringList ScratchDisk::foldersOf(const Preferences& prefs)
{
    QStringList out;
    for (const Preferences::ScratchFolder& f : prefs.scratchFolders)
        if (f.on && !f.path.trimmed().isEmpty()) out << (f.path == Preferences::kSystemTemp ? systemFolder() : f.path.trimmed());
    out.removeDuplicates();
    return out;
}

ScratchDisk::ScratchDisk(MainWindow* window) : QObject(window), w_(window)
{
    pool_.setMaxThreadCount(1);
    pool_.setThreadPriority(QThread::LowPriority);
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, &ScratchDisk::run);
    ceiling_ = static_cast<uint64_t>(std::max(0, qEnvironmentVariableIntValue("IMAGINE_MEMORY_MB"))) << 20;
    configure(w_->prefs_);
    for (Session* s : sessions()) watch(s);
}

bool ScratchDisk::working() const
{
    return busy_ || leaving_ || (timer_.isActive() && timer_.remainingTime() < 1000);
}

ScratchDisk::~ScratchDisk()
{
    stop_ = true;
    scratch_->store.leaving = true;
    pool_.waitForDone();
}

void ScratchDisk::configure(const Preferences& prefs)
{
    const QStringList folders = foldersOf(prefs);
    const uint64_t limit = static_cast<uint64_t>(prefs.scratchLimitMb) << 20;
    if (folders != folders_ || limit != limit_) {
        folders_ = folders;
        limit_ = limit;
        retry_ = QDeadlineTimer(0);
        told_ = false; // un autre réglage : un refus se dit de nouveau
        std::vector<std::filesystem::path> paths;
        for (const QString& f : folders) paths.emplace_back(f.toStdU16String());
        pool_.start([scratch = scratch_, paths = std::move(paths), limit] {
            const std::lock_guard held(scratch->lock);
            scratch->store.configure(paths, limit);
        });
        searched_.clear();
        timer_.start(kSettleMs);
    }
    if (percent_ != prefs.memoryPercent) {
        percent_ = prefs.memoryPercent;
        timer_.start(kSettleMs);
    }
}

void ScratchDisk::setCeiling(uint64_t bytes)
{
    ceiling_ = bytes;
    searched_.clear();
    timer_.start(0);
}

std::vector<Session*> ScratchDisk::sessions() const
{
    std::vector<Session*> out;
    for (int i = 0; i < w_->area_->count(); ++i)
        if (CanvasWidget* c = w_->canvasAt(i); c && std::ranges::find(out, c->session()) == out.end()) out.push_back(c->session());
    std::ranges::stable_partition(out, [front = w_->currentSession()](const Session* s) { return s != front; });
    return out;
}

void ScratchDisk::watch(Session* s)
{
    connect(s, &Session::historyChanged, this, [this, s] { check(s); });
    connect(s, &QObject::destroyed, this, [this, s] { searched_.remove(s); });
    check(s);
}

void ScratchDisk::check(Session* s)
{
    searched_.remove(s);
    s->history_.restartColdTiles();
    if (!busy_ && (!timer_.isActive() || timer_.remainingTime() > 1000)) timer_.start(static_cast<int>(std::max<qint64>(kSettleMs, retry_.remainingTime())));
}

void ScratchDisk::run()
{
    if (busy_ || folders_.isEmpty()) return;
    const std::vector<Session*> open = sessions();
    // Un geste se finit d'abord. Un bouton que le système croit tenu n'arrête pas longtemps
    const bool stroke = std::ranges::any_of(open, [this](const Session* s) { return std::ranges::any_of(w_->viewsOf(s), [](const CanvasWidget* c) { return c->isStroking(); }); });
    if (stroke || (QApplication::mouseButtons() != Qt::NoButton && ++held_ < 100)) {
        timer_.start(200);
        return;
    }
    held_ = 0;
    QElapsedTimer clock;
    clock.start();
    const auto spent = qScopeGuard([&] { stats_.longest = std::max(stats_.longest, clock.nsecsElapsed() / 1000); });
    const img::MemorySample now = measure();
    const uint64_t most = ceiling_ ? ceiling_ : img::memoryCeiling(now, percent_);
    if (!most) return; // mémoire inconnue sur ce système
    // Au-dessus du plafond, descendre à 90 % : sans cet écart, chaque trait ferait partir quelques tuiles
    const uint64_t low = most / 10 * 9;
    if (now.resident <= (leaving_ ? low : most)) {
        leaving_ = false;
        return;
    }
    leaving_ = true;
    // D'abord ce qui se recalcule : les étapes gardées des filtres dynamiques
    if (auto stages = img::forgetSmartStages(); !stages.empty()) {
        busy_ = true;
        pool_.start([this, stages = std::move(stages)]() mutable {
            stages.clear();
            QMetaObject::invokeMethod(this, [this] {
                busy_ = false;
                timer_.start(0);
            }, Qt::QueuedConnection);
        });
        return;
    }
    auto job = std::make_shared<Job>();
    for (Session* s : open) {
        if (searched_.contains(s)) continue;
        const auto left = kSlice - std::chrono::microseconds(clock.nsecsElapsed() / 1000);
        const bool done = left.count() > 0 && s->history_.coldTiles(static_cast<size_t>(std::min<uint64_t>(now.resident - low, kBatch)), left, job->tiles);
        if (auto unused = s->history_.takeUnused(); !unused.empty()) pool_.start([unused = std::move(unused)]() mutable { unused.clear(); });
        if (!job->tiles.empty()) {
            job->session = s;
            break;
        }
        if (!done) {
            timer_.start(5);
            return;
        }
        searched_.insert(s);
    }
    if (job->tiles.empty()) {
        // Une copie de secours ou un calcul en tenait peut-être : regarder de nouveau plus tard
        searched_.clear();
        leaving_ = false;
        timer_.start(kAgainMs);
        return;
    }
    for (const auto& t : job->tiles) job->places.push_back(job->session->history_.keptPlace(t));
    busy_ = true;
    pool_.start([this, job] {
        for (size_t i = 0; i < job->tiles.size() && !stop_; ++i) {
            if (job->places[i]) continue;
            const std::lock_guard held(scratch_->lock);
            img::ScratchStore& store = scratch_->store;
            try {
                job->places[i] = job->tiles[i].write(store);
            } catch (const std::bad_alloc&) {
                break;
            }
            if (!job->places[i]) {
                job->refusal = store.refusal();
                job->error = QString::fromLocal8Bit(store.error());
                job->folder = QString::fromStdU16String(store.folder().u16string());
                job->retry = std::max<qint64>(store.retryIn().count(), 100);
                break;
            }
            ++job->written;
        }
        {
            const std::lock_guard held(scratch_->lock);
            img::ScratchStore& store = scratch_->store;
            store.trim();
            job->used = store.used();
            if (store.file()) job->handle = store.file()->handle();
        }
        QMetaObject::invokeMethod(this, [this, job] { finished(job); }, Qt::QueuedConnection);
    });
}

void ScratchDisk::finished(const std::shared_ptr<Job>& job)
{
    QElapsedTimer clock;
    clock.start();
    size_t moved = 0;
    if (job->session) moved = job->session->history_.putAway(job->tiles, job->places, job->loose);
    stats_.moved += moved;
    stats_.written += job->written;
    stats_.used = job->used;
    stats_.handle = job->handle;
    stats_.longest = std::max(stats_.longest, clock.nsecsElapsed() / 1000);
    retry_ = QDeadlineTimer(job->retry);
    using Refusal = img::ScratchStore::Refusal;
    if (job->refusal != Refusal::None && !std::exchange(told_, true)) {
        ++stats_.refusals;
        const QString where = QDir::toNativeSeparators(job->folder), why = job->refusal == Refusal::Silent ? tr("il ne répond pas") : job->error.isEmpty() ? tr("erreur inconnue") : job->error;
        const QString text = job->refusal == Refusal::Full    ? tr("Le disque de travail (%1) n'a presque plus de place : les anciens états d'historique restent en mémoire.").arg(where)
                             : job->refusal == Refusal::Limit ? tr("Le fichier d'échange a atteint sa taille maximale : les autres états d'historique restent en mémoire.")
                                                              : tr("Le disque de travail (%1) n'est pas utilisable : %2. Les anciens états d'historique restent en mémoire.").arg(where, why);
        w_->statusBar()->showMessage(text, 15000);
    }
    // Les pixels se libèrent dans l'autre fil, avant la mesure suivante
    pool_.start([this, job] {
        job->tiles.clear();
        job->places.clear();
        job->loose.release();
        QMetaObject::invokeMethod(this, [this, wait = job->retry] {
            busy_ = false;
            timer_.start(static_cast<int>(wait));
        }, Qt::QueuedConnection);
    });
}

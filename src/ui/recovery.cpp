#include "recovery.h"
#include "appfolders.h"

#include "actionspanel.h"
#include "canvaswidget.h"
#include "core/colormanage.h"
#include "core/parallel.h"
#include "documentarea.h"
#include "filebands.h"
#include "homescreen.h"
#include "layerspanel.h"
#include "mainwindow.h"
#include "preferences.h"
#include "session.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QRegularExpression>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>

#include <algorithm>
#include <functional>
#include <new>

#ifdef Q_OS_UNIX
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <QLockFile>
#endif

namespace {
constexpr auto kOwnerOnly = QFileDevice::ReadOwner | QFileDevice::WriteOwner;
constexpr int kMaxSidecar = 1 << 20;
constexpr int kAttempts = 2;
constexpr int kSurvivedMs = 10000;
constexpr qint64 kOrphanMs = 24LL * 60 * 60 * 1000; // bien plus long qu'aucune écriture

img::PieceHash blake2(std::span<const uint8_t> bytes)
{
    img::PieceHash h{};
    const QByteArray got = QCryptographicHash::hash(QByteArrayView(bytes.data(), static_cast<qsizetype>(bytes.size())), QCryptographicHash::Blake2b_256);
    std::copy(got.begin(), got.end(), h.begin());
    return h;
}

// Une copie à mettre à jour sur place ; sinon un ancien fichier, ou rien
bool readable(const QString& path)
{
    QString error;
    filebands::Input copy(path);
    img::FileSource last;
    return QFileInfo(path).isFile() && copy.open(error) && img::openCopy(copy.source(), last);
}
} // namespace

// ---------------------------------------------------------------- dossier des copies

// Un verrou du système : il part avec le programme, même tué, et ne dépend pas de son numéro
class RecoveryStore::Lock {
public:
#ifdef Q_OS_UNIX
    // Vide si un autre le tient, ou si le fichier ne s'ouvre pas (error)
    static std::unique_ptr<Lock> take(const QString& path, QString& error)
    {
        const QByteArray name = QFile::encodeName(path);
        const int fd = ::open(name.constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) {
            error = QString::fromLocal8Bit(std::strerror(errno));
            return nullptr;
        }
        // Un système de fichiers sans verrous : comme si personne d'autre n'était là (PhotoCraft)
        if (::flock(fd, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
            error = QString::fromLocal8Bit(std::strerror(errno));
            ::close(fd);
            return nullptr;
        }
        return std::unique_ptr<Lock>(new Lock(name, fd));
    }
    ~Lock() { ::close(fd_); }
    bool valid() const // faux si le fichier du verrou a disparu, avec tout le dossier par exemple
    {
        struct stat mine {}, there {};
        return ::fstat(fd_, &mine) == 0 && ::stat(name_.constData(), &there) == 0 && mine.st_ino == there.st_ino && mine.st_dev == there.st_dev;
    }
    void remove() { ::unlink(name_.constData()); } // encore tenu : personne ne le prend entre-temps

private:
    Lock(QByteArray name, int fd) : name_(std::move(name)), fd_(fd) {}
    const QByteArray name_;
    const int fd_;
#else
    static std::unique_ptr<Lock> take(const QString& path, QString& error)
    {
        std::unique_ptr<Lock> l(new Lock(path));
        l->file_.setStaleLockTime(0); // jamais périmé par son âge : une écriture peut être longue
        if (l->file_.tryLock(0)) return l;
        error = QStringLiteral("lock");
        return nullptr;
    }
    bool valid() const { return file_.isLocked(); }
    void remove() {} // QLockFile s'en charge

private:
    explicit Lock(const QString& path) : file_(path) {}
    QLockFile file_;
#endif
};

QString RecoveryStore::folder()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
    if (!QStandardPaths::isTestModeEnabled()) {
        QString state = qEnvironmentVariable("XDG_STATE_HOME");
        if (!QDir::isAbsolutePath(state)) state = QDir::homePath() + QStringLiteral("/.local/state");
        return state + QStringLiteral("/Imagine/Recovery");
    }
#endif
    return appfolders::writable(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/Recovery");
}

RecoveryStore::RecoveryStore(QString dir)
    : dir_(std::move(dir)), session_(QStringLiteral("%1_%2").arg(QDateTime::currentMSecsSinceEpoch(), 0, 16).arg(QCoreApplication::applicationPid(), 0, 16))
{
}

RecoveryStore::~RecoveryStore() = default;

QString RecoveryStore::newKey()
{
    // Unique d'un lancement à l'autre, et entre deux dossiers ouverts par le même programme
    static std::atomic<int> stores = 0;
    if (!count_) count_ = stores.fetch_add(1) * 100000;
    return QStringLiteral("doc-%1-%2").arg(session_).arg(++count_);
}

QString RecoveryStore::file(const QString& key, const char* suffix) const
{
    return dir_ + QLatin1Char('/') + key + QLatin1Char('.') + QLatin1String(suffix);
}

RecoveryStore::Lock* RecoveryStore::held(const QString& key) const
{
    const auto it = std::ranges::find_if(locks_, [&](const auto& l) { return l.first == key; });
    return it == locks_.end() ? nullptr : it->second.get();
}

bool RecoveryStore::hold(const QString& key, QString& error)
{
    if (const Lock* mine = held(key)) {
        if (mine->valid()) return true;
        release(key);
    }
    auto lock = Lock::take(file(key, "lock"), error);
    if (!lock) return false;
    locks_.emplace_back(key, std::move(lock));
    return true;
}

bool RecoveryStore::write(const QString& key, const img::Document& doc, const Info& info, QString& error, img::CopyStats* stats)
{
    // Le dossier a pu disparaître depuis la dernière copie
    if (!QDir().mkpath(dir_)) {
        error = QCoreApplication::translate("Recovery", "le dossier « %1 » ne peut pas être créé").arg(QDir::toNativeSeparators(dir_));
        return false;
    }
    QFile::setPermissions(dir_, kOwnerOnly | QFileDevice::ExeOwner);
    if (!hold(key, error)) return false;
    // Un lien posé là par un autre ne détourne pas l'écriture
    for (const char* suffix : {"imagine", "json"})
        if (const QString path = file(key, suffix); QFileInfo(path).isSymLink()) QFile::remove(path);
    QJsonArray contents;
    for (const auto& [child, layer] : info.contents) contents << QJsonObject{{QStringLiteral("key"), child}, {QStringLiteral("layer"), layer}};
    QJsonObject about{{QStringLiteral("name"), info.name},
                      {QStringLiteral("path"), info.path},
                      {QStringLiteral("size"), info.size},
                      {QStringLiteral("modified"), info.modified},
                      {QStringLiteral("saved"), info.saved},
                      {QStringLiteral("upright"), info.upright}};
    if (!contents.isEmpty()) about.insert(QStringLiteral("contents"), contents);
    if (info.raw) about.insert(QStringLiteral("raw"), true);
    const QByteArray json = QJsonDocument(about).toJson(QJsonDocument::Compact);
    const std::span note(reinterpret_cast<const uint8_t*>(json.constData()), static_cast<size_t>(json.size()));
    const QString path = file(key, "imagine");
    const bool sure = !unsure_.removeOne(key);
    if (sure && readable(path)) {
        bool confirmed = true;
        if (filebands::edit(path, error, [&](const img::FileSource& from, const img::FileSink& to, const std::function<bool()>& sync) {
                return img::updateCopy(doc, note, {from, to, [&] { return confirmed = sync(); }}, blake2, stats);
            }))
            return true;
        if (!confirmed) unsure_ << key;
        return false;
    }
    // La première, ou à la place d'une copie de l'ancien format : à part, puis d'un coup
    if (!filebands::save(path, error, [&](const img::FileSink& to) { return img::updateCopy(doc, note, {{}, to, [] { return true; }}, blake2, stats); }, true)) return false;
    QFile::remove(file(key, "json")); // elle vaut moins que la note qui vient d'être écrite
#ifdef Q_OS_UNIX
    // Les noms eux-mêmes, pour une coupure de courant
    if (const int fd = ::open(QFile::encodeName(dir_).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC); fd >= 0) {
        (void)::fsync(fd);
        ::close(fd);
    }
#endif
    return true;
}

// Sans note lisible, le document se rouvre quand même, sans fichier
RecoveryStore::Info RecoveryStore::infoOf(const QString& key) const
{
    Info info{QCoreApplication::translate("Recovery", "Document récupéré"), {}, -1, 0, QFileInfo(copyPath(key)).lastModified().toMSecsSinceEpoch(), false, {}, false};
    QByteArray json;
    QString error;
    try {
        filebands::Input copy(copyPath(key));
        if (!copy.open(error)) return info;
        if (const img::FileSource source = copy.source(); img::isCopyFile(source)) {
            std::vector<uint8_t> note;
            if (img::FileSource last; img::openCopy(source, last, &note)) json = QByteArray(reinterpret_cast<const char*>(note.data()), static_cast<qsizetype>(note.size()));
        } else if (QFile beside(file(key, "json")); !QFileInfo(beside).isSymLink() && beside.size() <= kMaxSidecar && beside.open(QIODevice::ReadOnly)) json = beside.readAll();
    } catch (const std::bad_alloc&) { // une table démesurée : la lire échouera de même
    }
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.isEmpty()) return info;
    if (const QString name = o.value(QLatin1String("name")).toString(); !name.isEmpty()) info.name = name;
    info.path = o.value(QLatin1String("path")).toString();
    info.size = o.value(QLatin1String("size")).toInteger(-1);
    info.modified = o.value(QLatin1String("modified")).toInteger();
    info.saved = o.value(QLatin1String("saved")).toInteger(info.saved);
    info.upright = o.value(QLatin1String("upright")).toBool();
    info.raw = o.value(QLatin1String("raw")).toBool();
    for (const QJsonValue& c : o.value(QLatin1String("contents")).toArray())
        info.contents.emplaceBack(c.toObject().value(QLatin1String("key")).toString(), c.toObject().value(QLatin1String("layer")).toInt(-1));
    return info;
}

std::vector<RecoveryStore::Entry> RecoveryStore::claim()
{
    std::vector<Entry> out;
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9_-]+$"));
    for (const QFileInfo& copy : QDir(dir_).entryInfoList({QStringLiteral("*.imagine")}, QDir::Files | QDir::NoSymLinks)) {
        const QString key = copy.completeBaseName();
        QString busy;
        if (!plain.match(key).hasMatch() || held(key) || !hold(key, busy)) continue;
        if (!QFileInfo::exists(copy.filePath())) { // jetée par son programme juste avant
            release(key);
            continue;
        }
        out.push_back({key, infoOf(key)});
    }
    std::ranges::stable_sort(out, std::greater(), [](const Entry& e) { return e.info.saved; });
    sweep();
    return out;
}

// Ce que rien ne pourra jamais relire : le fichier provisoire d'une écriture interrompue, la description ou le verrou d'une
// copie disparue. Jamais une copie, même illisible
void RecoveryStore::sweep()
{
    static const QRegularExpression temporary(QStringLiteral("^(doc-[A-Za-z0-9_-]+)\\.(imagine|json)\\.[A-Za-z0-9]{6}$"));
    static const QRegularExpression rest(QStringLiteral("^(doc-[A-Za-z0-9_-]+)\\.(json|lock|try)$"));
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (const QFileInfo& f : QDir(dir_).entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks)) {
        if (now - f.lastModified().toMSecsSinceEpoch() < kOrphanMs) continue;
        const auto temp = temporary.match(f.fileName()), left = rest.match(f.fileName());
        const QString key = temp.hasMatch() ? temp.captured(1) : left.captured(1);
        if (key.isEmpty() || (left.hasMatch() && QFileInfo::exists(copyPath(key))) || held(key)) continue;
        QString busy;
        const auto lock = Lock::take(file(key, "lock"), busy);
        if (!lock) continue;
        QFile::remove(f.filePath());
        if (!QFileInfo::exists(copyPath(key))) lock->remove();
    }
}

bool RecoveryStore::read(const QString& key, img::Document& doc, QString& error) const
{
    return Session::readNative(copyPath(key), doc, error);
}

bool RecoveryStore::attempt(const QString& key)
{
    const QString path = file(key, "try");
    if (QFileInfo(path).isSymLink()) QFile::remove(path);
    QFile f(path);
    int before = 0;
    if (f.open(QIODevice::ReadOnly)) {
        before = f.read(8).trimmed().toInt();
        f.close();
    }
    if (before >= kAttempts) { // le lancement d'après essaiera de nouveau
        f.remove();
        return false;
    }
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.setPermissions(kOwnerOnly);
        f.write(QByteArray::number(before + 1));
    }
    return true;
}

void RecoveryStore::survived(const QString& key) { QFile::remove(file(key, "try")); }

void RecoveryStore::release(const QString& key)
{
    std::erase_if(locks_, [&](const auto& l) { return l.first == key; });
}

void RecoveryStore::discard(const QString& key)
{
    QString error;
    if (!QFileInfo::exists(dir_) || !hold(key, error)) return;
    if (QFile::remove(copyPath(key)) || !QFileInfo::exists(copyPath(key))) {
        QFile::remove(file(key, "json"));
        survived(key);
        held(key)->remove();
    }
    release(key);
}

// ---------------------------------------------------------------- documents ouverts

Recovery::Recovery(MainWindow* window, const QString& dir) : QObject(window), w_(window), store_(dir)
{
    pool_.setMaxThreadCount(1); // les copies et leur suppression, dans l'ordre
    connect(&timer_, &QTimer::timeout, this, &Recovery::saveNow);
    retry_.setSingleShot(true);
    connect(&retry_, &QTimer::timeout, this, &Recovery::run);
    for (Session* s : sessions()) watch(s);
    configure(w_->prefs_);
}

Recovery::~Recovery()
{
    stop_ = true;
    pool_.waitForDone();
    for (const QString& key : fresh_) store_.survived(key); // une fin normale
}

void Recovery::configure(const Preferences& prefs)
{
    // IMAGINE_RECOVERY_SECONDS : un intervalle court, pour les essais du programme entier
    const int seconds = qEnvironmentVariableIntValue("IMAGINE_RECOVERY_SECONDS");
    const int ms = !prefs.autoRecovery ? 0 : seconds > 0 ? seconds * 1000 : Preferences::nearestRecoveryMinutes(prefs.recoveryMinutes) * 60000;
    if (!ms) timer_.stop();
    else if (!timer_.isActive() || timer_.interval() != ms) timer_.start(ms);
}

void Recovery::work(std::function<void()> job)
{
    ++jobs_;
    pool_.start(img::withColorSettings([this, job = std::move(job)]() mutable {
        job();
        job = {}; // l'instantané du document se libère ici, pas dans l'interface
        QMetaObject::invokeMethod(this, [this] {
            if (--jobs_ == 0 && !unreadable_.isEmpty()) retry_.start(250);
        }, Qt::QueuedConnection);
    }));
}

std::vector<Session*> Recovery::sessions() const
{
    std::vector<Session*> out;
    for (int i = 0; i < w_->area_->count(); ++i)
        if (CanvasWidget* c = w_->canvasAt(i); c && std::ranges::find(out, c->session()) == out.end()) out.push_back(c->session());
    return out;
}

Recovery::Track* Recovery::find(const Session* s)
{
    const auto it = std::ranges::find_if(tracks_, [s](const Track& t) { return t.session == s; });
    return it == tracks_.end() ? nullptr : &*it;
}

void Recovery::watch(Session* s)
{
    // Enregistré : la copie ne sert plus
    connect(s, &Session::titleChanged, this, [this, s] {
        if (!s->isModified()) closed(s);
    });
}

void Recovery::closed(Session* s)
{
    Track* t = find(s);
    if (!t) return;
    if (t->cancel) *t->cancel = true;
    work([this, key = t->key] { store_.discard(key); });
    tracks_.erase(tracks_.begin() + (t - tracks_.data()));
}

void Recovery::saveNow()
{
    due_ = true;
    held_ = 0;
    run();
}

// Rien d'en cours sur ce document : son contenu est celui de l'état d'historique courant, avec ce qui ne s'y inscrit pas
bool Recovery::quiet(const Session* s) const
{
    if (s->previewing() || s->healing() || s->isTransforming() || w_->forcedSession_ || QApplication::activeModalWidget() || QApplication::activePopupWidget()) return false;
    return std::ranges::none_of(w_->viewsOf(s), [](const CanvasWidget* c) {
        return c->isStroking() || c->isEditingText() || c->isPuppetWarping() || c->isPerspectiveWarping() || c->contentMoveBoxUp();
    });
}

void Recovery::run()
{
    const auto open = sessions();
    const bool stroke = std::ranges::any_of(open, [this](const Session* s) {
        return std::ranges::any_of(w_->viewsOf(s), [](const CanvasWidget* c) { return c->isStroking(); });
    });
    const bool pressed = QApplication::mouseButtons() != Qt::NoButton;
    if (!loaded_.empty() || (!unreadable_.isEmpty() && !jobs_)) {
        const Session* s = w_->currentSession();
        if (stroke || pressed || w_->actionsPanel_->playing() || QApplication::activeModalWidget() || (s && !quiet(s))) retry_.start(250);
        else if (!loaded_.empty()) {
            const Loaded next = std::move(loaded_.front());
            loaded_.pop_front();
            admit(next);
            retry_.start(0);
            return;
        } else reportUnreadable();
    }
    if (!due_) return;
    // Un geste se finit d'abord. Un bouton que le système croit tenu ne prive pas longtemps de copie
    if (stroke || (pressed && ++held_ < 240)) {
        retry_.start(250);
        return;
    }
    due_ = false;
    // Toutes les clés d'abord : la copie d'un document cite celles de ses contenus ouverts à part
    for (Session* s : open)
        if (s->isModified() && !find(s)) tracks_.push_back({s, store_.newKey(), 0, 0, false, {}, {}, {}});
    for (Session* s : open) {
        if (!s->isModified()) continue;
        Track& t = *find(s);
        const bool exact = !pressed && quiet(s);
        // Un enregistrement fini depuis, sans la dernière retouche, donne au fichier une version que la copie doit connaître
        if (t.writing || (t.saved == s->revision() && (t.exact || !exact) && t.contents == contentsOf(s) && t.stamp == s->fileStamp())) continue;
        save(t, exact);
    }
}

QStringList Recovery::contentsOf(const Session* s) const
{
    QStringList keys;
    for (const Track& t : tracks_)
        if (t.session && t.session != s && t.session->smartParent() == s) keys << t.key;
    keys.sort();
    return keys;
}

void Recovery::save(Track& t, bool exact)
{
    Session* const s = t.session;
    t.writing = s->revision();
    t.exact = exact;
    t.contents = contentsOf(s);
    t.stamp = s->fileStamp();
    t.cancel = std::make_shared<std::atomic<bool>>(false);
    // Les tuiles sont partagées : une copie du document ne coûte que ses tables. Pendant un aperçu ou une transformation, le
    // dernier état d'historique : jamais des pixels que l'utilisateur n'a pas validés
    auto doc = std::make_shared<img::Document>(s->doc());
    if (!exact) s->history().revert(*doc);
    RecoveryStore::Info info{s->title(), s->path(), -1, 0, QDateTime::currentMSecsSinceEpoch(), s->upright(), {}, s->rawOriginal()};
    if (const auto& stamp = s->fileStamp()) info.size = stamp->first, info.modified = stamp->second.toMSecsSinceEpoch();
    for (const Track& child : tracks_)
        if (t.contents.contains(child.key))
            for (int i = 0; i < doc->layerCount(); ++i)
                if (const auto& smart = doc->layer(i).smart; smart && smart->contentsId == child.session->smartContentsId()) {
                    info.contents.emplaceBack(child.key, i);
                    break;
                }
    work([this, doc, info, key = t.key, cancel = t.cancel] {
        QString error;
        try {
            const img::SerialScope one; // un seul cœur : les autres restent au dessin
            const img::CancelScope scope(cancel.get());
            if (!store_.write(key, *doc, info, error) && error.isEmpty()) error = tr("erreur inconnue");
        } catch (const img::Cancelled&) {
            return; // enregistré ou fermé entre-temps
        } catch (const std::bad_alloc&) {
            error = tr("mémoire insuffisante");
        } catch (const std::exception& e) {
            error = QString::fromLocal8Bit(e.what());
        }
        QMetaObject::invokeMethod(this, [this, key, error] { finished(key, error); }, Qt::QueuedConnection);
    });
}

void Recovery::finished(const QString& key, const QString& error)
{
    const auto t = std::ranges::find(tracks_, key, &Track::key);
    if (t == tracks_.end()) return;
    const uint64_t revision = std::exchange(t->writing, 0);
    t->cancel.reset();
    if (error.isEmpty()) {
        t->saved = revision;
        failed_ = false;
        return;
    }
    t->saved = 0; // à refaire, même sans autre modification
    // Une fois par série d'échecs ; l'intervalle suivant essaie de nouveau
    if (!std::exchange(failed_, true))
        w_->statusBar()->showMessage(tr("Les informations de récupération n'ont pas pu être enregistrées : %1. Nouvel essai à l'intervalle suivant.").arg(error), 15000);
}

// ---------------------------------------------------------------- lancement suivant

void Recovery::reopen()
{
    work([this] {
        const auto post = [this](Loaded l, bool ok) {
            QMetaObject::invokeMethod(this, [this, l = std::move(l), ok] {
                if (ok) loaded_.push_back(l);
                else unreadable_ << l.entry.key;
                if (!retry_.isActive()) retry_.start(0);
            }, Qt::QueuedConnection);
        };
        const img::CancelScope scope(&stop_);
        for (const RecoveryStore::Entry& e : store_.claim()) {
            if (stop_) return;
            auto doc = std::make_shared<img::Document>();
            QString error;
            bool ok = false;
            try {
                ok = store_.attempt(e.key) && store_.read(e.key, *doc, error);
            } catch (const img::Cancelled&) {
                store_.survived(e.key);
                return;
            } catch (const std::exception&) { // mémoire insuffisante, par exemple : la copie attendra un autre lancement
            }
            if (!ok) {
                store_.survived(e.key);
                store_.release(e.key); // reste sur le disque
                doc.reset();
            }
            post({e, doc}, ok);
        }
    });
}

void Recovery::admit(const Loaded& l)
{
    const QPointer<CanvasWidget> active = w_->currentCanvas();
    const bool home = active && w_->pages_->currentWidget() == w_->home_;
    const RecoveryStore::Info& info = l.entry.info;
    auto* s = new Session(std::move(*l.doc), MainWindow::tr("Ouvrir"));
    // Version inconnue (-1) : aucun fichier ne l'a, et le remplacer se demande
    s->setRecovered(info.name, info.path, info.path.isEmpty() ? std::nullopt : std::optional(std::pair(info.size, QDateTime::fromMSecsSinceEpoch(info.modified))));
    s->setUpright(info.upright);
    s->setRawOriginal(info.raw);
    fresh_ << l.entry.key;
    QTimer::singleShot(kSurvivedMs, this, [this, key = l.entry.key] {
        if (fresh_.removeOne(key)) work([this, key] { store_.survived(key); });
    });
    // La copie est à jour : elle ne se réécrit qu'à la prochaine modification, au même endroit
    QStringList cited;
    for (const auto& [child, layer] : info.contents) cited << child;
    cited.sort();
    tracks_.push_back(Track{s, l.entry.key, s->revision(), 0, true, cited, s->fileStamp(), {}});
    w_->layersPanel_->collapseEffects(s->doc());
    w_->addCanvas(s);
    // Les prochains « Sans titre » n'en reprennent pas le nom
    while (std::ranges::any_of(sessions(), [this](const Session* o) { return o->title() == MainWindow::tr("Sans titre %1").arg(w_->untitledCounter_ + 1); })) ++w_->untitledCounter_;
    if (active) { // le document au premier plan le reste
        w_->area_->tabs()->setCurrentIndex(w_->area_->indexOf(active));
        if (home) w_->setHomeVisible(true);
    }
    for (const auto& [child, layer] : info.contents)
        if (layer >= 0 && layer < s->doc().layerCount() && s->doc().layer(layer).smart) links_.push_back({s, child, s->doc().layer(layer).smart->contentsId});
    link();
    w_->statusBar()->showMessage(tr("« %1 » a été récupéré.").arg(s->title()), 10000);
}

// Un contenu ouvert à part retrouve son document, une fois les deux revenus : l'enregistrer le met de nouveau à jour
void Recovery::link()
{
    std::erase_if(links_, [this](const Link& l) {
        if (!l.parent) return true;
        const auto t = std::ranges::find(tracks_, l.child, &Track::key);
        if (t == tracks_.end() || !t->session) return false;
        const Session* up = l.parent;
        for (int i = 0; up && up != t->session && i < 100; ++i) up = up->smartParent();
        if (!up && !t->session->smartParent()) t->session->setSmartParent(l.parent, l.contentsId); // jamais en rond
        return true;
    });
}

// Dite une fois par copie : elle reste dans le dossier, et chaque lancement essaie de nouveau de la lire
void Recovery::reportUnreadable()
{
    const QString setting = QStringLiteral("recovery/unreadable");
    const QStringList known = QSettings().value(setting).toStringList(), now = std::exchange(unreadable_, {});
    QSettings().setValue(setting, now);
    QStringList files;
    for (const QString& key : now)
        if (!known.contains(key)) files << QDir::toNativeSeparators(store_.copyPath(key));
    if (files.isEmpty()) return;
    auto* box = new QMessageBox(QMessageBox::Warning, tr("Récupération"), tr("Ces documents non enregistrés n'ont pas pu être récupérés. Leurs copies restent sur le disque :\n%1").arg(files.join(QLatin1Char('\n'))),
                                QMessageBox::Ok, w_);
    box->setObjectName(QStringLiteral("recoveryUnreadable"));
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
}

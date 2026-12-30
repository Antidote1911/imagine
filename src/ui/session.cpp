#include "core/colormode.h"
#include "adjustdialogs.h"
#include "core/psd/psdmap.h"
#include "toolstate.h"
#include "session.h"
#include "autooptions.h"
#include "diagnostics.h"

#include "core/depthlink.h"
#include "core/displacelink.h"
#include "core/dynamicmask.h"
#include "core/memory.h"
#include "core/mockup.h"
#include "core/livegradient.h"

#include "colordialogs.h"
#include "core/colormanage.h"
#include "core/imagefile.h"
#include "core/nativepixels.h"
#include "core/parallel.h"

#include "core/smartadjustment.h"
#include "core/smartobject.h"
#include "core/smartwarp.h"
#include "core/projection.h"
#include "core/xmp.h"

#include "filebands.h"
#include "imageio.h"
#include "preferences.h"

#include "core/artboard.h"
#include "core/frame.h"
#include "core/frequency.h"
#include "core/pathsymmetry.h"
#include "core/align.h"
#include "core/objectselect.h"
#include "textrender.h"
#include "toolcolor.h"

#include "core/quickselect.h"

#include "core/heal.h"
#include "core/retouch.h"
#include "core/selectmodify.h"
#include "core/selectioncoverage.h"
#include "core/matting.h"
#include "core/applyimage.h"

#include <QBuffer>
#include <QApplication>
#include <QColor>
#include <QKeyEvent>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QScrollBar>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <vector>

#include "actionrecorder.h"
#include "core/copyfile.h"
#include "core/fileformat.h"
#include "core/layermask.h"

#include <QLocale>
#include <QRegularExpression>
#include <QSettings>
#include <QCoreApplication>
#include <QTime>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <chrono>
#include <mutex>

namespace {
// Comme dans Photoshop (et PhotoCraft) : avant une modification que l'arrière-plan ne peut pas recevoir
// (transformation, masque de fusion), il devient un calque ordinaire, « Calque 0 ».
void unlockBackground(img::Layer& layer)
{
    if (!layer.background) return;
    layer.background = false;
    layer.name = QCoreApplication::translate("Session", "Calque 0").toStdString();
}

// Verrou de position posé par l'utilisateur (celui de l'arrière-plan n'empêche pas de le transformer)
bool positionLockedByUser(const img::Layer& layer)
{
    return layer.allLocks() & (img::LockPosition | img::LockAll);
}
} // namespace

Session::Session(img::Document doc, const QString& firstStateLabel, QObject* parent) : QObject(parent), doc_(std::move(doc))
{
    doc_.refreshGroupLocks();
    img::adoptSmartProfiles(doc_);
    img::refreshMockups(doc_); // les rendus que lisent les maquettes, qui ne sont pas dans le fichier
    img::adoptDynamicMasks(doc_);  // de même, l'image que suivent les masques dynamiques
    img::adoptDisplaceLinks(doc_); // et les calques que suivent les cartes de Dispersion
    img::refreshDepthLinks(doc_);
    for (auto signal : {&Session::historyChanged, &Session::titleChanged, &Session::layersChanged, &Session::pathsChanged, &Session::selectionChanged})
        connect(this, signal, this, &Session::endNudges);
    liveFilterMaskTimer_.setSingleShot(true);
    liveFilterMaskTimer_.setInterval(8);
    connect(&liveFilterMaskTimer_, &QTimer::timeout, this, &Session::showLiveFilterMask);
    const auto changed = [this] { ++changes_; };
    for (const auto signal : {&Session::layersChanged, &Session::historyChanged, &Session::selectionChanged, &Session::sizeChanged, &Session::pathsChanged, &Session::timelineChanged, &Session::layerDropChanged})
        connect(this, signal, this, changed);
    connect(this, &Session::pixelsChanged, this, changed);
    noteLinks();
    connect(this, &Session::historyChanged, this, &Session::noteLinks);
    connect(this, &Session::pixelsChanged, this, &Session::followLinks);
    connect(this, &Session::layersChanged, this, &Session::followLinks);
    livePool_.setMaxThreadCount(1);
    liveRest_.setSingleShot(true);
    connect(&liveRest_, &QTimer::timeout, this, [this] {
        if (std::exchange(liveAgain_, false)) startLive();
    });
    connect(this, &Session::layersChanged, this, &Session::clearLayerDrop);
    connect(this, &Session::pixelsChanged, this, &Session::clearLayerDrop);
    connect(this, &Session::historyChanged, this, &Session::clearLayerDrop);
    img::History::autoFirstSnapshot = historyOption(HistoryOption::FirstSnapshot);
    img::History::nonLinear = historyOption(HistoryOption::NonLinear);
    img::History::visibilityUndoable = historyOption(HistoryOption::VisibilityUndoable);
    img::numberChannels(doc_.channels);
    noteSavedChannels(doc_);
    history_.reset(doc_, firstStateLabel.toStdString());
    opened_ = doc_;
    savedFrom_ = doc_.fromOpened;
    savedOpenedSize_ = doc_.openedSize;
    savedSize_ = docRect().size();
    readSamplers();
    // Les noms des nouveaux calques continuent la numérotation du document (« Calque 1 », …)
    for (const img::Layer& l : doc_.layers()) {
        const QString name = QString::fromStdString(l.name);
        const QString prefix = tr("Calque ");
        bool ok = false;
        const int n = !l.group && name.startsWith(prefix) ? name.mid(prefix.size()).toInt(&ok) : 0;
        if (ok) layerCounter_ = std::max(layerCounter_, n);
    }
}

img::Document Session::documentFromImage(const QImage& image, bool consumed)
{
    imageio::ImageRows rows(image.width(), image.height());
    for (int y = 0; y < image.height(); y += img::kTile) {
        // Les rangées de l'image, sans copie
        QImage band(image.constScanLine(y), image.width(), std::min(img::kTile, image.height() - y), image.bytesPerLine(), image.format());
        band.setColorTable(image.colorTable());
        rows.add(band, y);
        if (consumed) img::dropPages(image.constScanLine(y), static_cast<size_t>(band.height()) * static_cast<size_t>(image.bytesPerLine()));
    }
    return rows.finish(tr("Arrière-plan").toStdString(), tr("Calque 0").toStdString());
}

bool Session::readNative(const QString& path, img::Document& doc, QString& error)
{
    filebands::Input input(path);
    if (!input.open(error)) return false;
    std::string why;
    img::FileSource source = input.source();
    const bool copy = img::isCopyFile(source); // de secours
    if (copy) {
        img::FileSource last;
        if (!img::openCopy(source, last)) {
            error = tr("Cette copie de secours est endommagée.");
            return false;
        }
        source = last;
    }
    if (img::decodeDocument(source, doc, why, copy)) return true;
    error = input.failure().isEmpty() ? QString::fromStdString(why) : input.failure();
    return false;
}

bool Session::canSavePreview(const img::Document& doc)
{
    // L'accueil peut lire la vignette en tête du fichier sans décompresser les calques. Ne pas imposer
    // une fusion démesurée à l'enregistrement, notamment pour une grande zone de travail presque vide.
    const qint64 pixels = qint64(doc.width()) * doc.height();
    return pixels <= (64LL << 20) && pixels * doc.layerCount() <= (512LL << 20);
}

static QByteArray nativePreview(const img::Document& doc, std::optional<bool> preview)
{
    QByteArray png;
    if (Session::canSavePreview(doc) && (preview ? *preview : Preferences::load().imagePreviews != 1)) {
        QBuffer buffer(&png);
        if (!buffer.open(QIODevice::WriteOnly) || !imageio::filePreview(doc).save(&buffer, "PNG")) png.clear();
    }
    return png;
}

namespace {
// Un document dont le fichier serait refusé à la relecture ne s'écrit pas : l'ancien fichier reste
bool readable(const img::Document& doc, QString& error)
{
    const std::string why = img::unreadableLayer(doc);
    if (!why.empty()) error = QString::fromStdString(why);
    return why.empty();
}
} // namespace

bool Session::writeCopy(const img::Document& doc, const QString& path, QString& error, std::optional<bool> preview)
{
    if (!readable(doc, error)) return false;
    const QByteArray png = nativePreview(doc, preview);
    const std::span<const uint8_t> thumbnail(reinterpret_cast<const uint8_t*>(png.constData()), static_cast<size_t>(png.size()));
    return filebands::save(path, error, [&](const img::FileSink& sink) { return img::encodeDocument(doc, sink, thumbnail); });
}

bool Session::writeNative(const QString& path, QString& error, std::optional<bool> preview, QString* note)
{
    return writeStored(withHistory(), path, error, preview, note);
}

Session::Saving Session::withHistory()
{
    finishHistory();
    Saving now = saving();
    if (history_.isStored()) {
        now.history = std::make_shared<const img::StoredHistory>(history_.store());
        now.historyLimit = historyFileLimit();
    }
    return now;
}

bool Session::writeStored(const Saving& saving, const QString& path, QString& error, std::optional<bool> preview, QString* note)
{
    if (!saving.history) return writeCopy(saving.doc, path, error, preview);
    if (!readable(saving.doc, error)) return false;
    const QByteArray png = nativePreview(saving.doc, preview);
    const auto* bytes = reinterpret_cast<const uint8_t*>(png.constData());
    const std::span<const uint8_t> thumbnail(bytes, static_cast<size_t>(png.size()));
    const int most = saving.historyLimit;
    img::HistorySaved saved;
    if (!filebands::save(path, error, [&](const img::FileSink& sink) { return img::encodeDocument(saving.doc, *saving.history, static_cast<uint64_t>(most) << 20, sink, thumbnail, &saved); }))
        return false;
    if (note && saved.left + saved.snapshotsLeft > 0) {
        *note = saved.unreadable ? tr("Historique : %1 états sur %2 enregistrés, le reste n'a pas pu être relu sur le disque de travail.")
                                 : tr("Historique : %1 états sur %2 enregistrés, les plus éloignés dépassent la limite de %3 Mo.").arg("%1", "%2", QLocale().toString(most));
        *note = note->arg(saved.states).arg(saved.states + saved.left);
        if (saved.snapshotsLeft) *note += QLatin1Char(' ') + tr("%n instantané(s) laissé(s).", nullptr, saved.snapshotsLeft);
    }
    return true;
}

QString Session::title() const
{
    return path_.isEmpty() ? untitled_ : QFileInfo(path_).fileName();
}

std::optional<std::pair<qint64, QDateTime>> Session::fileStampOf(const QString& path)
{
    const QFileInfo file(path);
    if (path.isEmpty() || !file.exists()) return std::nullopt;
    return std::pair(file.size(), file.lastModified());
}

bool Session::changedOnDisk() const
{
    const auto now = fileStampOf(path_);
    return fileStamp_ && now && *now != *fileStamp_;
}

void Session::setRecovered(const QString& name, const QString& path, const std::optional<std::pair<qint64, QDateTime>>& stamp)
{
    path_ = path;
    fileStamp_ = stamp;
    setUntitledName(name);
    setModified(true);
}

void Session::takeSavedGeometry(img::Document& file) const
{
    const bool same = QSize(file.width(), file.height()) == savedSize_; // sinon un autre logiciel l'a remplacé
    file.fromOpened = same ? savedFrom_ : std::nullopt;
    file.openedSize = same ? savedOpenedSize_ : img::Document::OpenedSize{};
}

void Session::noteSavedGeometry(const img::Document& doc)
{
    savedFrom_ = doc.fromOpened;
    savedOpenedSize_ = doc.openedSize;
    savedSize_ = QSize(doc.width(), doc.height());
}

void Session::noteOwnCopy(const Saving& written)
{
    noteSavedGeometry(written.doc);
    fileStamp_ = written.stamp;
}

void Session::markSaved(const QString& path)
{
    Saving now = saving();
    now.stamp = fileStampOf(path);
    markSaved(path, now);
}

void Session::markSaved(const QString& path, const Saving& written)
{
    noteSavedGeometry(written.doc);
    noteSavedChannels(written.doc);
    path_ = path;
    fileStamp_ = written.stamp;
    if (written.revision == revision_) {
        dropFloating(); // l'état enregistré n'est plus remplacé
        modified_ = false;
    }
    fileReplaced_ = rawOriginal_ = false;
    if (fresh_) { // ouverture d'un fichier : l'instantané d'ouverture prend son nom
        history_.setOpenSnapshotName(title().toStdString());
        fresh_ = false;
        emit historyChanged();
    } else if (historyOption(HistoryOption::SnapshotOnSave)) {
        // Options d'historique › Créer automatiquement un nouvel instantané lors de l'enregistrement : nommé avec l'heure
        // de l'enregistrement, sauf si le document n'a pas changé depuis celui du dernier enregistrement (PhotoCraft)
        const uint64_t state = written.state;
        bool same = false;
        for (int i = 0; i < history_.snapshotCount(); ++i) same |= saveSnapshot_ && history_.snapshotId(i) == *saveSnapshot_ && saveSnapshotStateId_ == state;
        if (!same) {
            const int i = history_.newSnapshot(written.doc, QTime::currentTime().toString(QStringLiteral("HH:mm:ss")).toStdString());
            saveSnapshot_ = history_.snapshotId(i);
            saveSnapshotStateId_ = state;
            emit historyChanged();
        }
    }
    emit titleChanged();
}

bool Session::historyOption(HistoryOption o)
{
    switch (o) {
    case HistoryOption::FirstSnapshot: return QSettings().value(QStringLiteral("history/autoFirstSnapshot"), true).toBool();
    case HistoryOption::SnapshotOnSave: return QSettings().value(QStringLiteral("history/snapshotOnSave"), false).toBool();
    case HistoryOption::NonLinear: return QSettings().value(QStringLiteral("history/nonLinear"), false).toBool();
    case HistoryOption::NewSnapshotDialog: return QSettings().value(QStringLiteral("history/newSnapshotDialog"), false).toBool();
    case HistoryOption::VisibilityUndoable: return QSettings().value(QStringLiteral("history/visibilityUndoable"), true).toBool();
    }
    return false;
}

void Session::setHistoryOption(HistoryOption o, bool on)
{
    switch (o) {
    case HistoryOption::FirstSnapshot: QSettings().setValue(QStringLiteral("history/autoFirstSnapshot"), on); break;
    case HistoryOption::SnapshotOnSave: QSettings().setValue(QStringLiteral("history/snapshotOnSave"), on); break;
    case HistoryOption::NewSnapshotDialog: QSettings().setValue(QStringLiteral("history/newSnapshotDialog"), on); break;
    case HistoryOption::NonLinear:
        QSettings().setValue(QStringLiteral("history/nonLinear"), on);
        img::History::nonLinear = on;
        break;
    case HistoryOption::VisibilityUndoable:
        QSettings().setValue(QStringLiteral("history/visibilityUndoable"), on);
        img::History::visibilityUndoable = on;
        break;
    }
}

int Session::historyFileLimit() { return std::clamp(QSettings().value(QStringLiteral("history/fileLimitMb"), 500).toInt(), 1, kMaxHistoryFile); }
void Session::setHistoryFileLimit(int mb) { QSettings().setValue(QStringLiteral("history/fileLimitMb"), std::clamp(mb, 1, kMaxHistoryFile)); }

void Session::setHistoryStored(bool on)
{
    finishLate();
    if (history_.isStored() == on) return;
    history_.setStored(on);
    setModified(true);
    emit historyChanged();
}

void Session::loadHistory(const QString& path, img::Document read, std::shared_ptr<img::SharedScratch> scratch)
{
    if (historyLoad_ || history_.count() != 1) return;
    auto input = std::make_shared<filebands::Input>(path);
    QString error;
    if (!input->open(error)) return;
    const auto place = img::findHistory(input->source());
    if (!place) return;
    history_.setStored(true); // le choix reste, même si l'historique est perdu
    historyLoad_ = std::make_unique<HistoryLoad>();
    HistoryLoad* const job = historyLoad_.get();
    const img::MemorySample memory = img::measureMemory();
    const uint64_t room = historyRoom ? historyRoom : memory.available ? memory.available / 2 : uint64_t{4} << 30;
    watchGestures();
    job->thread = std::thread(img::withColorSettings([this, job, room, place = *place, input = std::move(input), read = std::move(read), scratch = std::move(scratch)]() mutable {
        std::string why;
        try {
            const img::CancelScope scope(&job->cancel);
            if (!img::decodeHistory(input->source(), place, read, job->history, room, why, scratch.get())) job->error = input->failure().isEmpty() ? QString::fromStdString(why) : input->failure();
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
            job->error = tr("Mémoire insuffisante.");
        }
        input.reset(); // Windows ne remplace pas un fichier ouvert
        read = {};
        job->ended.set_value();
        QMetaObject::invokeMethod(this, [this, job] {
            if (historyLoad_.get() == job) finishHistory();
        }, Qt::QueuedConnection);
    }));
}

void Session::finishHistory()
{
    if (!historyLoad_ || historyLoad_->awaited) return;
    if (const auto ended = historyLoad_->ended.get_future(); waitHistory && ended.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
        const QPointer<Session> self(this);
        std::atomic<bool> stop{false};
        historyLoad_->awaited = true;
        waitHistory([&] {
            if (stop && self && historyLoad_) historyLoad_->cancel = true;
            return ended.wait_for(std::chrono::milliseconds(30)) == std::future_status::ready;
        }, stop);
        if (!self || !historyLoad_) return;
        if (stop) historyLoad_->error = tr("Lecture annulée.");
    }
    const std::unique_ptr<HistoryLoad> job = std::move(historyLoad_);
    watchGestures();
    const bool gui = qobject_cast<QGuiApplication*>(qApp) != nullptr;
    if (gui) QGuiApplication::setOverrideCursor(Qt::WaitCursor);
    job->thread.join();
    if (gui) QGuiApplication::restoreOverrideCursor();
    if (!job->error.isEmpty() || !history_.adopt(std::move(job->history))) {
        emit historyLost(job->error);
        return;
    }
    history_.setOpenSnapshotName(title().toStdString()); // le fichier a pu changer de nom
    emit historyChanged();
}

void Session::watchGestures()
{
    qApp->removeEventFilter(this);
    if (late_ || historyLoad_ || heals_) qApp->installEventFilter(this);
}

struct Session::HealQueue {
    std::thread thread;
    std::mutex mutex;
    uint64_t layer = 0;
    img::Plane at;                                    // après le dernier trait réparé ; au fil tant qu'il tourne
    std::vector<Heal> works;                          // sous le verrou, comme la suite
    std::vector<std::optional<img::TileBuffer>> made; // nul : la mémoire a manqué
    bool running = false, held = false;
    std::atomic<bool> drop{false};
    ~HealQueue()
    {
        drop = true;
        if (thread.joinable()) thread.join();
    }
};

void Session::startHeal(img::Plane before, Heal heal)
{
    constexpr size_t kMost = 16; // chacun garde le calque d'après lui
    if (heals_ && heals_->works.size() >= kMost) finishHeals();
    if (!heals_) {
        finishLate();
        heals_ = std::make_unique<HealQueue>();
        heals_->layer = doc_.activeLayer()->uid;
        heals_->at = std::move(before);
        watchGestures();
        emit titleChanged(); // il y a de quoi enregistrer
    }
    HealQueue* const q = heals_.get();
    q->held = false;
    {
        const std::lock_guard lock(q->mutex);
        q->works.push_back(std::move(heal));
        if (q->running) return;
        q->running = true;
    }
    if (q->thread.joinable()) q->thread.join();
    q->thread = std::thread(img::withColorSettings([this, q] {
        for (;;) {
            const Heal* work = nullptr;
            Heal copy;
            {
                const std::lock_guard lock(q->mutex);
                if (q->made.size() == q->works.size() || q->drop) {
                    q->running = false;
                    break;
                }
                copy = q->works[q->made.size()];
                work = &copy;
            }
            std::optional<img::TileBuffer> made;
            try {
                img::Plane next = q->at;
                work->repair(next);
                q->at = next;
                made = std::move(next.pixels);
            } catch (const std::bad_alloc&) {
            }
            const std::lock_guard lock(q->mutex);
            q->made.push_back(std::move(made));
            if (!q->made.back()) { // la suite partirait d'un mauvais calque : tout se finit sur place
                q->running = false;
                break;
            }
        }
        QMetaObject::invokeMethod(this, [this, q] {
            if (heals_.get() == q) holdHeals(q->held);
        }, Qt::QueuedConnection);
    }));
}

void Session::holdHeals(bool on)
{
    if (!heals_) return;
    heals_->held = on;
    bool idle = false;
    {
        const std::lock_guard lock(heals_->mutex);
        idle = !heals_->running;
    }
    if (!on && idle) finishHeals();
}

void Session::restoreStroke(StrokeMark mark)
{
    endLiveFilterMask();
    const bool whole = doc_.maskView || doc_.maskTint || alphaTarget() >= 0 || jointAlpha() >= 0;
    const std::optional<img::Rect> area = whole ? std::nullopt : img::paintedArea(doc_, mark.doc);
    doc_ = std::move(mark.doc);
    filterMaskWork_ = std::move(mark.filterMask);
    filterMaskDirty_ = mark.filterMaskDirty;
    editingMask_ = mark.editingMask;
    layerCounter_ = mark.layerCounter;
    if (!area) emit layersChanged();
    if (!area || !area->empty()) emit pixelsChanged(area ? toQRect(*area) : docRect());
    followLinks();
}

void Session::finishHeals()
{
    if (!heals_) return;
    const std::unique_ptr<HealQueue> q = std::move(heals_);
    watchGestures();
    if (q->thread.joinable()) q->thread.join();
    for (int i = 0; i < doc_.layerCount(); ++i) {
        img::Layer& layer = doc_.layer(i);
        if (layer.uid != q->layer) continue;
        img::Rect area;
        for (size_t k = 0; k < q->works.size(); ++k) {
            if (k < q->made.size() && q->made[k]) layer.pixels = std::move(*q->made[k]);
            else {
                layer.pixels = q->at.pixels;
                q->works[k].repair(layer);
                q->at.pixels = layer.pixels;
            }
            area = area.united(q->works[k].area);
            if (k + 1 == q->works.size() && !area.empty()) emit pixelsChanged(QRect(area.x, area.y, area.w, area.h));
            commit(q->works[k].label, img::History::Change::PixelEdit);
        }
        break;
    }
    emit healed();
}

void Session::setConverting(std::optional<img::DocumentColor> from)
{
    converting_ = std::move(from);
    emit titleChanged();
}

void Session::purgeStoredHistory()
{
    finishLate();
    if (isTransforming()) return;
    history_.purgeStored(doc_);
    undoOrRedoLast_ = false;
    fadeBlocked_ = true;
    saveSnapshot_.reset();
    setModified(true);
    emit historyChanged();
}

bool Session::switchBranch(int i)
{
    finishLate();
    if (isTransforming() || i < 0 || i >= history_.branchCount()) return false;
    const uint64_t to = history_.branchId(i);
    stepHistory([this, i] { return history_.switchBranch(i, doc_); });
    if (history_.currentBranchId() != to) return false;
    setModified(true);
    return true;
}

bool Session::renameBranch(uint64_t id, const QString& name)
{
    if (!history_.renameBranch(id, name.trimmed().toStdString())) return false;
    setModified(true);
    emit historyChanged();
    return true;
}

bool Session::deleteBranch(int i)
{
    if (isTransforming() || !history_.deleteBranch(i)) return false;
    setModified(true);
    emit historyChanged();
    return true;
}

QString Session::branchTitle(uint64_t id, const std::string& name) { return name.empty() ? tr("Branche %1").arg(id) : QString::fromStdString(name); }

QString Session::nextSnapshotName() const
{
    return tr("Instantané %1").arg(history_.nextSnapshotNumber());
}

int Session::newSnapshot(const QString& name, img::History::SnapshotFrom from)
{
    finishHistory();
    if (isTransforming()) return -1;
    const QString n = name.trimmed().isEmpty() ? nextSnapshotName() : name.trimmed();
    const int i = history_.newSnapshot(doc_, n.toStdString(), from, false, tr("Calques fusionnés").toStdString());
    if (i >= 0) emit historyChanged();
    return i;
}

bool Session::selectSnapshot(int i)
{
    finishLate();
    if (isTransforming() || i < 0 || i >= history_.snapshotCount()) return false;
    img::Document doc = doc_;
    if (!history_.restoreSnapshot(i, doc)) {
        reportUnreadable();
        return false;
    }
    replaceKeepingChannels(std::move(doc), QString::fromStdString(history_.snapshotName(i)));
    return true;
}

bool Session::renameSnapshot(int i, const QString& name)
{
    if (name.trimmed().isEmpty() || !history_.renameSnapshot(i, name.trimmed().toStdString())) return false;
    emit historyChanged();
    return true;
}

bool Session::deleteSnapshot(int i)
{
    if (!history_.deleteSnapshot(i)) return false;
    emit historyChanged();
    return true;
}

bool Session::setHistorySource(int stateIndex)
{
    if (!history_.setSourceState(stateIndex)) return false;
    emit historyChanged();
    return true;
}

bool Session::setHistorySourceSnapshot(int i)
{
    if (!history_.setSourceSnapshot(i)) return false;
    emit historyChanged();
    return true;
}

void Session::setModified(bool m)
{
    if (m) ++revision_;
    if (modified_ == m) return;
    modified_ = m;
    emit titleChanged();
}

QImage Session::render() const
{
    QImage out(doc_.width(), doc_.height(), QImage::Format_RGBA8888_Premultiplied);
    doc_.composite(doc_.bounds(), out.bits(), out.bytesPerLine());
    return out;
}

bool Session::colorRangeSelect(const img::ColorRangeOptions& o)
{
    img::Mask m = img::colorRangeMask(doc_, o);
    if (m.empty()) return false;
    doc_.setSelection(std::move(m));
    emit selectionChanged();
    commit(tr("Plage de couleurs"));
    return true;
}

bool Session::applyCalculations(const std::vector<float>& values, int result)
{
    const int w = doc_.width(), h = doc_.height();
    if (values.size() != static_cast<size_t>(w) * static_cast<size_t>(h)) return false;
    if (result == 2) {
        std::vector<uint8_t> bytes(values.size());
        for (size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<uint8_t>(std::lround(values[i] * 255.0f));
        img::Mask m = img::Mask::fromBytes(w, h, bytes.data(), w);
        if (m.empty()) doc_.clearSelection();
        else doc_.setSelection(std::move(m));
        emit selectionChanged();
        commit(tr("Opérations"));
        return true;
    }
    if (!admitChannel()) return false;
    img::AlphaChannel c;
    c.name = nextChannelName().toStdString();
    img::writeCoverage(c.plane.pixels, doc_.color.format.sample, doc_.bounds(), values.data());
    commitNewChannel(std::move(c), tr("Opérations")); // comme Nouvelle couche (PhotoCraft #14514)
    return true;
}

QImage Session::renderActiveLayer() const
{
    if (!doc_.activeLayer()) return {};
    return renderLayerAlone(doc_.active(), true);
}

std::vector<Session::LayerAsset> Session::selectedAssets() const
{
    std::vector<LayerAsset> out;
    std::vector<int> chosen = doc_.selectedLayers();
    std::ranges::sort(chosen, std::greater<>());
    QSet<QString> used;
    for (int i : chosen) {
        QPoint origin;
        bool clipping = false; // avec les calques écrêtés, comme l'original (PhotoCraft #14813)
        QImage image = renderLayerAlone(i, true, &origin, &clipping);
        if (image.isNull()) continue;
        QString stem = QString::fromStdString(doc_.layer(i).name);
        for (QChar& ch : stem)
            if (QStringLiteral("<>:\"/\\|?*").contains(ch) || ch.unicode() < 32) ch = QLatin1Char('_');
        if (std::ranges::all_of(stem, [](QChar ch) { return ch.isSpace() || ch == QLatin1Char('.'); })) stem = tr("calque");
        QString name = stem;
        for (int n = 1; used.contains(name.toCaseFolded()); ++n) name = QStringLiteral("%1-%2").arg(stem, QString::number(n));
        used.insert(name.toCaseFolded());
        out.push_back({name, std::move(image), i, origin, clipping});
    }
    return out;
}

std::vector<Session::LayerFile> Session::layerFileNames(const QString& prefix, bool visibleOnly) const
{
    std::vector<LayerFile> out;
    // Caractères interdits dans un nom de fichier remplacés par « _ »
    const auto clean = [](QString n) {
        for (QChar& c : n)
            if (QStringLiteral("/\\:*?\"<>|").contains(c) || c.unicode() < 32) c = QLatin1Char('_');
        return n;
    };
    const std::function<void(int, const QString&, bool)> walk = [&](int group, const QString& path, bool shown) {
        std::vector<int> kids = doc_.childrenOf(group);
        std::reverse(kids.begin(), kids.end()); // du haut vers le bas
        int layers = 0, groups = 0;
        for (int k : kids) {
            const img::Layer& l = doc_.layer(k);
            const bool visible = shown && l.visible;
            if (l.group) {
                walk(k, path + QStringLiteral("%1s_").arg(groups++, 4, 10, QLatin1Char('0')), visible);
                continue;
            }
            const int n = layers++;
            if (visibleOnly && !visible) continue;
            out.push_back({k, prefix + QLatin1Char('_') + path + QStringLiteral("%1_").arg(n, 4, 10, QLatin1Char('0')) + clean(QString::fromStdString(l.name))});
        }
    };
    walk(-1, QString(), true);
    return out;
}

QImage Session::renderLayerAlone(int layer, bool trim, QPoint* corner, bool* clipping) const
{
    if (layer < 0 || layer >= doc_.layerCount()) return {};
    img::Document solo = doc_;
    if (clipping) *clipping = solo.isolateClipping(layer);
    if (!clipping || !*clipping) solo.isolateLayer(layer);
    solo.clearSelection();
    QImage out(solo.width(), solo.height(), QImage::Format_RGBA8888_Premultiplied);
    out.fill(Qt::transparent);
    solo.composite(solo.bounds(), out.bits(), out.bytesPerLine());
    int x0 = out.width(), y0 = out.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < out.height(); ++y) {
        const uint8_t* row = out.constScanLine(y);
        for (int x = 0; x < out.width(); ++x)
            if (row[x * 4 + 3]) {
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
            }
    }
    if (!trim) return out;
    if (x1 < 0) return {};
    if (corner) *corner = {x0, y0};
    return out.copy(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
}

QImage Session::thumbnail(int maxSide) const
{
    QImage out = imageio::thumbnail(doc_, maxSide);
    colorui::toScreen(doc_.color, out);
    return out;
}

namespace {
// Une même lecture dans les couches du document pour la Pipette et le panneau Informations.
std::optional<img::Readout> sampleArea(const img::Document& doc, QPoint p, Session::SampleBox size, bool allLayers = true)
{
    if (!QRect(0, 0, doc.width(), doc.height()).contains(p)) return std::nullopt;
    const QRect box = size.around(p);
    const img::Rect r = img::Rect{box.x(), box.y(), box.width(), box.height()}.intersected(doc.bounds());
    const size_t n = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
    std::vector<float> px(n * static_cast<size_t>(doc.color.format.channels()));
    const auto* layer = doc.activeLayer();
    if (allLayers || !layer) img::mergedNative(doc, r, px.data());
    else img::readNative(layer->pixels, doc.color, r.translated(-layer->x, -layer->y), px.data());
    return img::averageReadout(doc.color, px.data(), n);
}
} // namespace

QRect Session::SampleBox::around(QPoint p) const
{
    const int half = std::max(size, 1) / 2;
    if (size <= 1 || !(zoom > 0) || zoom > 1 + 1e-8) return {p.x() - half, p.y() - half, 2 * half + 1, 2 * half + 1};
    constexpr double kWidest = 4096; // en pixels de l'image : à 1 %, une grande moyenne en lirait 10 200
    const int side = static_cast<int>(std::clamp(std::round((size + 1) / zoom), double(size + 1), kWidest));
    const int before = (side + 1) / 2 - 1; // le pixel visé est juste avant le milieu
    return {p.x() - before, p.y() - before, side, side};
}

std::optional<QColor> Session::sampleColor(QPoint p, int size, bool allLayers) const
{
    const auto value = sampleArea(doc_, p, size, allLayers);
    if (!value) return std::nullopt;
    const auto level = [](float v) { return qRound(v * 255.f); };
    return QColor(level(value->rgb[0]), level(value->rgb[1]), level(value->rgb[2]), level(value->alpha));
}

std::optional<QColor> Session::pickColor(QPoint p, SampleBox size, img::SampleLayers from) const
{
    std::optional<img::Document> shown;
    if (from != img::SampleLayers::All && !(shown = img::sampledDocument(doc_, from))) return std::nullopt;
    const auto value = sampleArea(shown ? *shown : doc_, p, size);
    if (!value) return std::nullopt;
    if (img::linearLight(doc_.color.format)) return lightColor(value->linear);
    const auto level = [](float v) { return qRound(v * 255.f); };
    return QColor(level(value->rgb[0]), level(value->rgb[1]), level(value->rgb[2]));
}

std::optional<std::array<float, 3>> Session::pickLab(QPoint p, SampleBox size, img::SampleLayers from) const
{
    if (doc_.color.format.mode != img::ColorMode::Lab || doc_.color.format.sample == img::SampleType::F32) return std::nullopt;
    std::optional<img::Document> shown;
    if (from != img::SampleLayers::All && !(shown = img::sampledDocument(doc_, from))) return std::nullopt;
    const auto value = sampleArea(shown ? *shown : doc_, p, size);
    return value ? std::optional(value->lab) : std::nullopt;
}

namespace {
std::optional<QColor> samplePlane(const img::Document& doc, const img::LayerMask& plane, QPoint p, int size)
{
    if (!QRect(0, 0, doc.width(), doc.height()).contains(p)) return std::nullopt;
    const int half = std::max(size, 1) / 2;
    const img::Rect r = img::Rect{p.x() - half, p.y() - half, 2 * half + 1, 2 * half + 1}.intersected(doc.bounds());
    double sum = 0;
    for (int y = r.y; y < r.bottom(); ++y)
        for (int x = r.x; x < r.right(); ++x) sum += plane.value(x, y);
    const int level = qRound(sum / (double(r.w) * r.h));
    return QColor(level, level, level);
}
} // namespace

std::optional<QColor> Session::pickMask(QPoint p, int size) const
{
    const img::LayerMask* mask = editingMask() && !editingFilterMask() ? doc_.chosenMask() : nullptr;
    return mask ? samplePlane(doc_, *mask, p, size) : std::nullopt;
}

std::optional<QColor> Session::pickChannel(QPoint p, SampleBox size, img::SampleLayers from, bool& aimed) const
{
    aimed = false;
    if (const int k = alphaTarget(); k >= 0) {
        const img::AlphaChannel& c = doc_.channels[static_cast<size_t>(k)];
        aimed = !c.spot; // un ton direct garde de l'encre, pas un ton
        return aimed ? samplePlane(doc_, c.plane, p, size.size) : std::nullopt;
    }
    const unsigned colors = colorTarget();
    if (img::panelColors(doc_) < 2 || std::popcount(colors) != 1 || maskView() || editingFilterMask()) return std::nullopt;
    aimed = true;
    std::optional<img::Document> shown;
    if (from != img::SampleLayers::All && !(shown = img::sampledDocument(doc_, from))) return std::nullopt;
    const auto value = sampleArea(shown ? *shown : doc_, p, size);
    if (!value) return std::nullopt;
    const auto c = static_cast<size_t>(std::countr_zero(colors));
    float tone = 0;
    switch (doc_.color.format.mode) {
    case img::ColorMode::Cmyk: tone = 1.f - value->cmyk[c]; break;
    case img::ColorMode::Lab: tone = c == 0 ? value->lab[0] / 100.f : (value->lab[c] + 128.f) / 255.f; break;
    default: tone = value->rgb[c]; break;
    }
    const int level = std::clamp(qRound(tone * 255.f), 0, 255);
    return QColor(level, level, level);
}

std::optional<QColor> Session::pickInkTone(QPoint p, int size) const
{
    const int k = img::hasComposite(doc_) || inQuickMask() ? -1 : alphaRow();
    if (k < 0) return std::nullopt;
    const img::AlphaChannel& c = doc_.channels[static_cast<size_t>(k)];
    const std::optional<QColor> tone = samplePlane(doc_, c.plane, p, size);
    if (!tone || !c.spot) return tone;
    const int paper = 255 - tone->red(); // une encre pleine est noire
    return QColor(paper, paper, paper);
}

std::optional<img::Readout> Session::sampleValues(QPoint p, SampleBox size) const
{
    return sampleArea(doc_, p, size, true);
}

std::optional<float> Session::quickMaskValue(QPoint p) const
{
    const auto c = std::ranges::find_if(doc_.channels, &img::AlphaChannel::quickMask);
    if (c == doc_.channels.end() || !docRect().contains(p)) return std::nullopt;
    float v = 1;
    img::readMaskRow(c->plane, p.x(), p.y(), 1, &v);
    return v;
}

std::optional<float> Session::quickMaskInk(QPoint p) const
{
    const img::PixelFormat f = doc_.color.format;
    if (f.mode != img::ColorMode::Rgb || f.sample != img::SampleType::F32) return std::nullopt;
    const auto v = quickMaskValue(p);
    return v && *v >= 0 && *v <= 1 ? std::optional(1 - *v) : std::nullopt;
}

std::optional<img::Plane> Session::paintTargetBeforePreview()
{
    const img::Plane* target = paintTarget();
    if (!target) return std::nullopt;
    img::Plane copy = *target;
    if (preview_) copy.pixels = preview_->pixels;
    return copy;
}

std::optional<QColor> Session::sampleBeforeAdjustment(QPoint p, int size, int index) const
{
    if (!docRect().contains(p)) return std::nullopt;
    img::Document d = doc_;
    if (index >= 0 && index < d.layerCount()) {
        d.hideLayersAbove(index);
        d.layer(index).visible = false;
    } else if (preview_ && !editingMask_ && d.activeLayer()) {
        d.activeLayer()->pixels = preview_->pixels;
    }
    const int half = std::max(size, 1) / 2;
    const img::Rect r = img::Rect{p.x() - half, p.y() - half, 2 * half + 1, 2 * half + 1}.intersected(d.bounds());
    std::vector<uint8_t> px(static_cast<size_t>(r.w) * r.h * 4);
    d.composite(r, px.data(), r.w * 4);
    double sr = 0, sg = 0, sb = 0, sa = 0;
    for (size_t i = 0; i < px.size(); i += 4) {
        sr += px[i];
        sg += px[i + 1];
        sb += px[i + 2];
        sa += px[i + 3];
    }
    if (sa <= 0) return std::nullopt;
    const auto v = [&](double s) { return std::clamp(static_cast<int>(std::lround(s * 255.0 / sa)), 0, 255); };
    return QColor(v(sr), v(sg), v(sb));
}

std::optional<std::array<float, 3>> Session::sampleRowsBeforeAdjustment(QPoint p, int size, int index) const
{
    if (!docRect().contains(p)) return std::nullopt;
    const img::PixelFormat& f = doc_.color.format;
    if (f.mode != img::ColorMode::Cmyk && f.mode != img::ColorMode::Lab) return std::nullopt;
    img::Document d = doc_;
    if (index >= 0 && index < d.layerCount()) {
        d.hideLayersAbove(index);
        d.layer(index).visible = false;
    } else if (preview_ && !editingMask_ && d.activeLayer()) {
        d.activeLayer()->pixels = preview_->pixels;
    }
    const int half = std::max(size, 1) / 2;
    const img::Rect r = img::Rect{p.x() - half, p.y() - half, 2 * half + 1, 2 * half + 1}.intersected(d.bounds());
    const auto n = static_cast<size_t>(f.channels());
    std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
    img::mergedNative(d, r, px.data());
    std::array<double, 3> sum{};
    double alpha = 0;
    for (size_t i = 0; i < px.size(); i += n) {
        const double a = px[i + n - 1];
        alpha += a;
        for (size_t c = 0; c < 3; ++c) sum[c] += a * px[i + c];
    }
    if (alpha <= 0) return std::nullopt;
    std::array<float, 3> out{};
    for (size_t c = 0; c < 3; ++c) {
        const auto v = static_cast<float>(sum[c] / alpha);
        out[c] = std::clamp(f.mode == img::ColorMode::Cmyk ? 1 - v : v, 0.f, 1.f);
    }
    return out;
}

void Session::setSamplers(std::vector<QPoint> points, bool record)
{
    if (points.size() > static_cast<size_t>(kMaxSamplers)) points.resize(kMaxSamplers);
    if (points == samplers_ || (record && isTransforming())) return; // une étape romprait la transformation en cours
    // Les modes suivent leur point : un point retiré emporte le sien, un nouveau prend « Couleurs réelles »
    std::vector<int> modes;
    for (const QPoint& p : points) {
        const auto it = std::find(samplers_.begin(), samplers_.end(), p);
        modes.push_back(it != samplers_.end() ? samplerModes_[static_cast<size_t>(it - samplers_.begin())] : 0);
    }
    if (points.size() == samplers_.size()) // un point déplacé garde son mode
        for (size_t i = 0; i < points.size(); ++i)
            if (std::find(samplers_.begin(), samplers_.end(), points[i]) == samplers_.end()) modes[i] = samplerModes_[i];
    const SamplerStep step = points.size() > samplers_.size() ? SamplerStep::New : points.size() < samplers_.size() ? SamplerStep::Delete : SamplerStep::Drag;
    samplers_ = std::move(points);
    samplerModes_ = std::move(modes);
    syncSamplers();
    if (record) commitSamplers(step);
}

void Session::commitSamplers(SamplerStep step)
{
    commit(step == SamplerStep::New      ? tr("Nouvel échantillonnage de couleur")
           : step == SamplerStep::Delete ? tr("Supprimer l'échantillonnage de couleur")
                                         : tr("Faire glisser l'échantillonnage de couleur"));
}

void Session::setRuler(const std::optional<img::Document::RulerLine>& r)
{
    if (r == doc_.ruler) return;
    doc_.ruler = r;
    history_.updateRuler(doc_);
    setModified(true);
}

void Session::setRulerZero(QPointF at)
{
    const auto coordinate = [](double v) { return std::isfinite(v) ? std::clamp(std::round(v * 1000) / 1000, -img::Document::kMaxRulerZero, img::Document::kMaxRulerZero) : 0.0; };
    const std::array<double, 2> zero{coordinate(at.x()), coordinate(at.y())};
    if (zero == doc_.rulerZero) return;
    doc_.rulerZero = zero;
    setModified(true);
    emit guidesChanged();
}

void Session::setSamplerMode(int index, int mode)
{
    if (index < 0 || index >= static_cast<int>(samplers_.size()) || samplerModes_[static_cast<size_t>(index)] == mode) return;
    samplerModes_[static_cast<size_t>(index)] = mode;
    syncSamplers();
    history_.updateSamplerModes(doc_);
    setModified(true);
}

void Session::readSamplers()
{
    std::vector<QPoint> points;
    std::vector<int> modes;
    for (const auto& p : doc_.samplers) {
        if (points.size() == kMaxSamplers) break;
        points.emplace_back(p[0], p[1]);
        modes.push_back(p[2]);
    }
    if (points == samplers_ && modes == samplerModes_) return;
    samplers_ = std::move(points);
    samplerModes_ = std::move(modes);
    emit samplersChanged();
}

void Session::syncSamplers()
{
    doc_.samplers.clear();
    for (size_t i = 0; i < samplers_.size(); ++i) doc_.samplers.push_back({samplers_[i].x(), samplers_[i].y(), samplerModes_[i]});
    emit samplersChanged();
}

// Taille aplatie, puis avec les calques : ceux de pixels et les objets dynamiques, couleur et transparence, sur leur étendue
// dans le document ; l'arrière-plan n'y est pas (PhotoCraft #27842)
std::pair<qint64, qint64> Session::documentSizes() const
{
    const img::PixelFormat& f = doc_.color.format;
    const qint64 w = doc_.width(), h = doc_.height(), sample = img::sampleBytes(f.sample);
    const bool bitmap = f.mode == img::ColorMode::Bitmap, indexed = f.mode == img::ColorMode::Indexed;
    const qint64 colors = indexed ? 3 : f.colors(); // l'image indexée se modifie développée en RVB
    const qint64 flat = bitmap ? (w + 7) / 8 * h : indexed ? w * h : w * h * colors * sample;
    qint64 layered = 0;
    for (const img::Layer& l : doc_.layers()) {
        if (l.background || !l.hasPixels() || l.text || l.shape || l.fill) continue;
        const img::Rect b = l.bounds().intersected(doc_.bounds());
        layered += static_cast<qint64>(b.w) * b.h * (colors + 1) * sample;
    }
    return {flat, layered};
}

void Session::toggleLastState()
{
    finishLate();
    if (history_.isCleared()) {
        stepBack();
        return;
    }
    if (legacyUndo_) {
        stepHistory([this] { return history_.toggleLegacy(doc_); }, false);
        return;
    }
    // Après Annuler ou Rétablir du menu Édition, il n'y a plus de dernier état tant que rien de neuf ne s'est passé (PhotoCraft #29663)
    if (undoOrRedoLast_) return;
    if (history_.canRedo()) stepHistory([this] { return history_.redo(doc_); }, false);
    else if (history_.canUndo()) stepHistory([this] { return history_.undo(doc_); }, false);
}

void Session::replaceDocument(img::Document doc, const QString& label)
{
    // La transformation en cours référence les rangs de la pile d'origine. Le demandeur
    // doit la valider ou l'annuler avant de remplacer cette pile.
    if (isTransforming()) return;
    const QSize before = docRect().size();
    doc_ = std::move(doc);
    editingMask_ = false;
    linkMoment_.whole = true;
    commit(label);
    afterRestore(before);
}

// Un instantané ou le fichier relu : la cible et les yeux restent à leurs couches. Une cible qui n'y est plus laisse la composite,
// toutes les couches de couleur montrées (PhotoCraft #27562)
void Session::replaceKeepingChannels(img::Document doc, const QString& label)
{
    if (isTransforming()) return;
    const std::vector<img::AlphaChannel> was = doc_.channels;
    const int alpha = alphaTarget_, joint = jointAlpha_;
    const uint8_t color = colorTarget_;
    const auto shown = doc_.colorShown;
    const bool same = doc.color.format.mode == doc_.color.format.mode;
    targetColors(); // toutes les couches changent, quelle que soit la cible
    jointAlpha_ = -1;
    replaceDocument(std::move(doc), label);
    if (!same || quickRow() >= 0) return;
    alphaTarget_ = alpha;
    jointAlpha_ = joint;
    colorTarget_ = color;
    doc_.colorShown = shown;
    followChannels(was);
    if (alphaTarget_ >= static_cast<int>(doc_.channels.size())) {
        targetColors();
        doc_.colorShown.fill(true);
    }
    fixChannelView();
    emit pixelsChanged(docRect());
    emit layersChanged();
}

void Session::replaceWithFile(img::Document doc, const QString& label)
{
    // Les mêmes couches, dans le même ordre, sont celles qui ont été enregistrées
    if (std::ranges::equal(doc.channels, savedChannels_, {}, &img::AlphaChannel::name, &img::AlphaChannel::name))
        for (size_t k = 0; k < doc.channels.size(); ++k) doc.channels[k].id = savedChannels_[k].id;
    img::numberChannels(doc.channels);
    img::keepEyes(doc.channels, doc_.channels);
    replaceKeepingChannels(std::move(doc), label);
}

void Session::noteSavedChannels(const img::Document& doc)
{
    savedChannels_ = doc.channels;
    for (img::AlphaChannel& c : savedChannels_) c.plane = img::LayerMask(0);
}

void Session::followChannels(const std::vector<img::AlphaChannel>& was)
{
    const int count = static_cast<int>(was.size());
    const auto place = [&](int k) { return k >= 0 && k < count ? img::channelPlace(doc_.channels, was[static_cast<size_t>(k)].id) : -1; };
    jointAlpha_ = place(jointAlpha_);
    if (alphaTarget_ < 0 || alphaTarget_ >= count) return;
    const int at = place(alphaTarget_);
    alphaTarget_ = at >= 0 ? at : static_cast<int>(doc_.channels.size()); // partie : l'appelant choisit la suivante
}

void Session::replaceColors(img::Document doc, const QString& label)
{
    if (isTransforming()) return;
    const QSize before = docRect().size();
    const ChannelView view = channelView();
    const img::ColorMode was = doc_.color.format.mode;
    const bool mode = doc.color.format.mode != was;
    finishHistory(); // les états changent de numéro
    const img::ChannelId alpha = view.alpha >= 0 && was == img::ColorMode::Multichannel && !inQuickMask() ? doc_.channels[static_cast<size_t>(view.alpha)].id : img::ChannelId{};
    const uint64_t from = history_.stateId(history_.index());
    colorTarget_ = kAllColors; // toutes les couches changent, quelle que soit la cible
    if (doc_.hasSelection() && !doc.hasSelection()) lastSelection_ = doc_.selection(); // Bitmap
    doc_ = std::move(doc);
    if (mode) changeChannelMode(view, was);
    if (const int k = img::channelPlace(doc_.channels, alpha); mode && k >= 0) { // les encres parties, la couche alpha reste la cible (PhotoCraft #7002)
        alphaTarget_ = k;
        colorTarget_ = 0;
    }
    editingMask_ = false;
    linkMoment_.whole = true;
    commit(label);
    if (!mode) colorTarget_ = view.color; // le même mode garde ses couches, et la couche ciblée
    else if (was == img::ColorMode::Multichannel || doc_.color.format.mode == img::ColorMode::Multichannel)
        keepStepView({.from = from, .before = view, .after = channelView()}); // rétabli, la cible et les yeux d'après la conversion (PhotoCraft)
    else keepView(from, view, false);
    afterRestore(before);
}

std::optional<std::pair<int, int>> Session::onlyChannelTarget() const
{
    using enum img::ColorMode;
    const img::ColorMode mode = doc_.color.format.mode;
    if ((mode != Rgb && mode != Cmyk && mode != Lab && mode != Indexed) || inQuickMask()) return {};
    if (const int k = alphaTarget(); k >= 0) return std::pair{-1, k};
    if (mode == Indexed || doc_.maskView || !std::has_single_bit(colorTarget())) return {};
    return std::pair{std::countr_zero(colorTarget()), -1};
}

void Session::extractChannel(img::Document doc, const QString& label)
{
    targetColors();
    doc_.colorShown.fill(true);
    for (img::AlphaChannel& a : doc_.channels) a.visible = false;
    replaceColors(std::move(doc), label);
}

// Les couches ciblées et montrées avant l'étape qui vient d'être faite, pour l'annuler
void Session::keepView(uint64_t from, const ChannelView& view, bool deletion)
{
    keepStepView({.from = from, .before = view, .deletion = deletion});
}

void Session::keepStepView(ModeView kept)
{
    kept.to = history_.stateId(history_.index());
    const uint64_t from = kept.from, to = kept.to;
    if (to == from) return;
    const auto gone = [this](uint64_t id) {
        for (int i = 0; i < history_.count(); ++i)
            if (history_.stateId(i) == id) return false;
        return true;
    };
    std::erase_if(modeViews_, [&](const ModeView& v) { return gone(v.from) || gone(v.to); });
    modeViews_.push_back(std::move(kept));
}

// La couche ajoutée devient la cible, seule visible ; annuler rend la vue d'avant, rétablir celle-ci
void Session::commitNewChannel(img::AlphaChannel channel, const QString& label)
{
    const uint64_t from = history_.stateId(history_.index());
    const ChannelView before = channelView();
    selectChannel(img::alphaBase(doc_) + insertChannel(std::move(channel)), false);
    commit(label);
    keepStepView({.from = from, .before = before, .after = channelView()});
}

Session::ChannelView Session::channelView() const
{
    ChannelView v{alphaTarget_, colorTarget_, doc_.colorShown, {}, img::colorsShown(doc_) == 0, quickHiddenByAlpha_, maskChosen(), doc_.maskView == 1, quickMaskInk_};
    for (const img::AlphaChannel& a : doc_.channels) v.alphas.push_back(a.visible);
    return v;
}

void Session::changeChannelMode(const ChannelView& before, img::ColorMode was)
{
    colorTarget_ = kAllColors;
    const bool inks = doc_.color.format.mode == img::ColorMode::Multichannel, ink = was == img::ColorMode::Multichannel || inks;
    if (ink) alphaTarget_ = -1; // ses couches sont celles du document : leurs rangs changent
    if (inks && was != img::ColorMode::Multichannel) {
        // La composite devient toutes les encres ; une couche de couleur, son encre ; une couche alpha, elle-même derrière les encres
        const int count = static_cast<int>(doc_.channels.size()), added = count - static_cast<int>(before.alphas.size());
        if (before.alpha >= 0) alphaTarget_ = before.alpha + added;
        else if (std::has_single_bit(before.color)) alphaTarget_ = std::countr_zero(before.color);
        if (alphaTarget_ >= count) alphaTarget_ = -1;
        if (alphaTarget_ >= 0) colorTarget_ = 0;
    }
    doc_.colorShown.fill(ink || before.alpha < 0 || !before.hidden);
}

bool Session::pencilMaskTarget() const
{
    if (alphaTarget() >= 0) return !spotTarget();
    return editingMask() && !editingFilterMask() && !doc_.activeLayer()->group;
}

// Un gris écrit tel quel dans le document c : light, linéaire, le garde plus fin que 8 bits ; un document 32 bits le stocke ainsi
static img::ToolColor grayLevel(const img::DocumentColor& c, float gray)
{
    const auto level = static_cast<uint8_t>(std::lround(gray * 255));
    const float light = img::linearLight(c.format) ? gray : img::srgbToLinear(gray);
    return img::ToolColor{img::Rgba8{level, level, level, 255}, std::array{light, light, light}};
}

static std::optional<img::ToolColor> pencilGray(const img::DocumentColor& color, const img::ToolColor& c)
{
    const std::optional<float> gray = img::pencilMaskGray(color, c);
    if (!gray) return {};
    const auto level = static_cast<uint8_t>(std::lround(*gray * 255));
    const float light = img::srgbToLinear(*gray); // light est linéaire : la brosse retrouve le gris sans l'arrondir à 8 bits
    return img::ToolColor{img::Rgba8{level, level, level, 255}, std::array{light, light, light}};
}

img::ToolColor Session::pencilColor(const img::ToolColor& c) const
{
    if (pencilMaskTarget())
        if (const std::optional<img::ToolColor> gray = pencilGray(doc_.color, c)) return *gray;
    if (!grayTarget() && alphaTarget() < 0)
        if (const std::optional<float> gray = img::pencilDocumentGray(doc_.color, c)) return grayLevel(doc_.color, *gray);
    return targetColor(c);
}

img::ToolColor Session::inkDensity(const img::ToolColor& c) const
{
    const std::optional<float> gray = img::inkFillGray(c);
    return gray ? grayLevel(doc_.color, 1 - std::round(*gray * 255) / 255) : targetColor(c);
}

// Le ton ; où il n'est pas mesuré, les poids du RVB
static float spotLevel(const img::DocumentColor& color, const img::ToolColor& c)
{
    const float tone = img::spotTone(color, c).value_or(static_cast<float>(img::maskGray(c).r) / 255.f);
    return color.format.sample == img::SampleType::U8 ? std::round(tone * 255) / 255 : tone;
}

img::ToolColor Session::spotInk(const img::DocumentColor& color, const img::ToolColor& c) { return grayLevel(color, 1 - spotLevel(color, c)); }

img::ToolColor Session::brushColor(const img::ToolColor& c) const
{
    if (inQuickMask() && alphaTarget() >= 0)
        if (const std::optional<float> gray = img::brushQuickMaskGray(doc_.color, c)) return grayLevel(doc_.color, *gray);
    return targetColor(c);
}

std::function<img::ToolColor(const img::ToolColor&)> Session::pencilMaskColors() const
{
    if (spotTarget()) return [color = doc_.color](const img::ToolColor& c) { return spotInk(color, c); };
    return [color = doc_.color, mask = editingMask()](const img::ToolColor& c) {
        const std::optional<img::ToolColor> gray = pencilGray(color, c);
        const img::Rgba8 plain = c;
        return gray ? *gray : img::ToolColor(mask ? img::maskGray(plain) : plain);
    };
}

int Session::singleComponent() const
{
    if (grayTarget() || alphaTarget() >= 0 || allColorsTargeted() || !std::has_single_bit(colorTarget())) return -1;
    return std::countr_zero(colorTarget());
}

std::function<img::ToolColor(const img::ToolColor&)> Session::pencilComponentColors() const
{
    return [color = doc_.color](const img::ToolColor& c) {
        const std::optional<float> gray = img::pencilMaskGray(color, c);
        return gray ? grayLevel(color, *gray) : c;
    };
}

void Session::logToMetadata(const QString& line)
{
    if (!historyLog_) historyLog_ = img::xmpValue(doc_.xmp, "photoshop:History").value_or(std::string());
    if (!historyLog_->empty() && historyLog_->back() != '\n') *historyLog_ += '\n';
    *historyLog_ += line.toStdString() + '\n';
}

void Session::writeLogToMetadata()
{
    if (historyLog_) doc_.xmp = img::xmpWithHistory(doc_.xmp, *historyLog_);
}

img::ToolColor Session::eraserColor(const img::ToolColor& c) const
{
    const img::Rgba8 plain = c;
    if (grayTarget()) {
        // Le masque d'un groupe et un masque filtrant : pas en bichromie, ni sous une sélection (non mesuré ; #28511)
        const bool apart = editingFilterMask() || (editingMask() && doc_.activeLayer()->group);
        if (!editingMask() || (apart && (doc_.hasSelection() || doc_.color.format.mode == img::ColorMode::Duotone))) return targetColor(c);
        const std::optional<float> gray = img::eraserMaskGray(doc_.color, plain);
        if (!gray) return targetColor(c);
        const auto level = static_cast<uint8_t>(std::lround(*gray * 255));
        return img::Rgba8{level, level, level, plain.a};
    }
    // Une seule couche d'une image RVB 8 bits : le gris que la couleur donne sur un masque (PhotoCraft #17705)
    if (singleComponent() >= 0 && doc_.color.format.mode == img::ColorMode::Rgb && doc_.color.format.sample == img::SampleType::U8) return img::maskGray(plain);
    const std::optional<img::Rgba8> gray = img::eraserSwatch(doc_.color, plain);
    return gray ? img::ToolColor(*gray) : docColor(c);
}

img::Rgba8 Session::docColor(img::Rgba8 straight) const
{
    // Un premier plan ou un arrière-plan choisi en CMJN pose ses encres mêmes (PhotoCraft #4344, #4351, #13060)
    if (doc_.color.format.mode == img::ColorMode::Cmyk && toolColors && pickedInks)
        if (const auto inks = pickedInks(straight)) return img::inksInDocument(doc_.color, *inks, straight.a);
    return img::swatchInDocument(doc_.color, straight);
}

img::ToolColor Session::docColor(const img::ToolColor& c) const
{
    img::ToolColor o = docColor(static_cast<const img::Rgba8&>(c));
    if (!c.light || !img::linearLight(doc_.color.format)) return o;
    std::array<float, 3> v = *c.light;
    if (doc_.color.format.colors() == 1) {
        // Un gris prend celui de la couleur ; dans 0 à 1, il passe par l'espace de gris du document
        if (std::all_of(v.begin(), v.end(), [](float x) { return x >= 0 && x <= 1; })) return o;
        if (v[0] != v[1] || v[1] != v[2]) {
            const float g = img::rgbToGray({img::linearToSrgb(v[0]), img::linearToSrgb(v[1]), img::linearToSrgb(v[2])});
            v = {img::srgbToLinear(g), img::srgbToLinear(g), img::srgbToLinear(g)};
        }
    }
    o.light = v;
    return o;
}

// Une couleur de plan de travail ou de comptage : ses valeurs mêmes, mais seulement dans un document RVB 32 bits
img::ToolColor Session::keptColor(const img::ToolColor& c) const
{
    const bool light = doc_.color.format.mode == img::ColorMode::Rgb && img::linearLight(doc_.color.format);
    return light ? c : img::ToolColor(static_cast<const img::Rgba8&>(c));
}

std::array<float, 4> Session::mixerColor(const img::ToolColor& straight) const
{
    const img::ToolColor shown = docColor(straight);
    if (shown.light && !grayTarget()) return {(*shown.light)[0], (*shown.light)[1], (*shown.light)[2], 1};
    const auto* exact = grayTarget() ? img::coverageColor(doc_.color.format.sample).get() : &doc_.color;
    const auto rgb = img::documentRgb(exact, {shown.r / 255.f, shown.g / 255.f, shown.b / 255.f});
    return {rgb[0], rgb[1], rgb[2], 1};
}

std::array<float, 3> Session::docColor(const std::array<float, 3>& c) const
{
    // En RVB, la couleur garde sa précision ; au-delà du blanc, seulement en 32 bits
    if (doc_.color.format.mode == img::ColorMode::Rgb && img::linearLight(doc_.color.format)) return c;
    if (doc_.color.format.mode == img::ColorMode::Rgb) return {std::clamp(c[0], 0.f, 1.f), std::clamp(c[1], 0.f, 1.f), std::clamp(c[2], 0.f, 1.f)};
    if (img::linearLight(doc_.color.format) && std::any_of(c.begin(), c.end(), [](float v) { return v < 0 || v > 1; }))
        return img::codedRgb(docColor(toToolColor(codedColor(c))));
    const auto byte = [](float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    const img::Rgba8 o = docColor(img::Rgba8{byte(c[0]), byte(c[1]), byte(c[2]), 255});
    return {o.r / 255.f, o.g / 255.f, o.b / 255.f};
}

// Les couleurs neuves d'un texte passent dans le document ; celles qu'il avait déjà ne bougent plus (frappe)
img::TextContent Session::docText(img::TextContent t, const img::TextContent* before) const
{
    const auto place = [&](std::array<float, 3>& c) {
        const bool known = before && (c == before->color || std::any_of(before->runs.begin(), before->runs.end(), [&](const img::CharRun& r) { return r.style.color == c; }));
        if (!known) c = docColor(c);
    };
    place(t.color);
    for (img::CharRun& r : t.runs) place(r.style.color);
    t.tabs = img::TextContent::TabStop::at(doc_.resolution);
    return t;
}

void Session::previewDocument(const img::Document& doc)
{
    doc_ = doc;
    emit pixelsChanged(docRect());
}

// Nouveau groupe de comptage : couleur et tailles de la dernière modification d'un groupe (réglages gardés par l'application)
img::CountGroup Session::countDefaults()
{
    img::CountGroup g;
    const QSettings st;
    const QColor c = st.value(QStringLiteral("count/color")).value<QColor>();
    if (c.isValid()) g.color = {static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), 255};
    g.markerSize = std::clamp(st.value(QStringLiteral("count/markerSize"), g.markerSize).toInt(), 1, 10);
    g.labelSize = std::clamp(st.value(QStringLiteral("count/labelSize"), g.labelSize).toInt(), 8, 72);
    return g;
}

void Session::newCountGroup(const QString& name)
{
    img::CountGroup g = countDefaults();
    const size_t n = doc_.countGroups.size();
    g.name = (name.isEmpty() ? tr("Groupe de comptage %1").arg(n + 1) : name).toStdString();
    doc_.countGroups.push_back(std::move(g));
    doc_.activeCountGroup = static_cast<int>(n);
    emit countsChanged();
    commit(tr("Nouveau groupe de comptage"));
}

void Session::addCount(QPointF at)
{
    if (doc_.countGroups.empty()) {
        img::CountGroup g = countDefaults();
        g.name = tr("Groupe de comptage 1").toStdString();
        doc_.countGroups.push_back(std::move(g));
        doc_.activeCountGroup = 0;
    }
    const int i = std::clamp(doc_.activeCountGroup, 0, static_cast<int>(doc_.countGroups.size()) - 1);
    doc_.countGroups[static_cast<size_t>(i)].points.push_back({static_cast<float>(at.x()), static_cast<float>(at.y())});
    emit countsChanged();
    commit(tr("Ajouter un objet de comptage"));
}

void Session::removeCount(int group, int index)
{
    if (group < 0 || group >= static_cast<int>(doc_.countGroups.size())) return;
    auto& pts = doc_.countGroups[static_cast<size_t>(group)].points;
    if (index < 0 || index >= static_cast<int>(pts.size())) return;
    pts.erase(pts.begin() + index);
    emit countsChanged();
    commit(tr("Supprimer un objet de comptage"));
}

void Session::moveCount(int group, int index, QPointF to)
{
    if (group < 0 || group >= static_cast<int>(doc_.countGroups.size())) return;
    auto& pts = doc_.countGroups[static_cast<size_t>(group)].points;
    if (index < 0 || index >= static_cast<int>(pts.size())) return;
    const img::PointF destination{static_cast<float>(to.x()), static_cast<float>(to.y())};
    if (pts[static_cast<size_t>(index)] == destination) return;
    pts[static_cast<size_t>(index)] = destination;
    emit countsChanged();
    commit(tr("Déplacer un objet de comptage"));
}

void Session::clearCount()
{
    if (doc_.countGroups.empty()) return;
    auto& g = doc_.countGroups[static_cast<size_t>(std::clamp(doc_.activeCountGroup, 0, static_cast<int>(doc_.countGroups.size()) - 1))];
    if (g.points.empty()) return;
    g.points.clear();
    emit countsChanged();
    commit(tr("Effacer le comptage"));
}

void Session::deleteCountGroup()
{
    if (doc_.countGroups.size() < 2) return; // le dernier groupe reste, comme dans Photoshop
    const int i = std::clamp(doc_.activeCountGroup, 0, static_cast<int>(doc_.countGroups.size()) - 1);
    doc_.countGroups.erase(doc_.countGroups.begin() + i);
    doc_.activeCountGroup = 0; // le premier groupe devient l'actif (PhotoCraft #11771)
    emit countsChanged();
    commit(tr("Supprimer le groupe de comptage"));
}

void Session::setActiveCountGroup(int group)
{
    if (group < 0 || group >= static_cast<int>(doc_.countGroups.size()) || group == doc_.activeCountGroup) return;
    doc_.activeCountGroup = group;
    emit countsChanged();
}

void Session::editCountGroup(const std::function<void(img::CountGroup&)>& change, const QString& label, bool first)
{
    if (doc_.countGroups.empty()) {
        if (!first) return;
        img::CountGroup made = countDefaults();
        made.name = tr("Groupe de comptage 1").toStdString();
        doc_.countGroups.push_back(std::move(made));
        doc_.activeCountGroup = 0;
    }
    img::CountGroup& g = doc_.countGroups[static_cast<size_t>(std::clamp(doc_.activeCountGroup, 0, static_cast<int>(doc_.countGroups.size()) - 1))];
    const img::CountGroup old = g;
    change(g);
    if (g.color != old.color || g.markerSize != old.markerSize || g.labelSize != old.labelSize) {
        QSettings st;
        st.setValue(QStringLiteral("count/color"), QColor(g.color.r, g.color.g, g.color.b));
        st.setValue(QStringLiteral("count/markerSize"), g.markerSize);
        st.setValue(QStringLiteral("count/labelSize"), g.labelSize);
    }
    emit countsChanged();
    commit(label);
}

int Session::addNote(QPointF at, const QString& author, img::Rgba8 color)
{
    img::Note n;
    n.author = author.toStdString();
    n.color = color;
    n.position = {static_cast<float>(at.x()), static_cast<float>(at.y())};
    doc_.notes.push_back(std::move(n));
    selectedNote_ = static_cast<int>(doc_.notes.size()) - 1;
    emit notesChanged();
    commit(tr("Nouvelle annotation"));
    return selectedNote_;
}

void Session::setNoteText(int index, const QString& text)
{
    if (index < 0 || index >= static_cast<int>(doc_.notes.size())) return;
    const std::string t = text.toStdString();
    if (doc_.notes[static_cast<size_t>(index)].text == t) return;
    doc_.notes[static_cast<size_t>(index)].text = t;
    emit notesChanged();
    commit(tr("Modifier l'annotation"));
}

void Session::setNoteAuthor(int index, const QString& author)
{
    if (index < 0 || index >= static_cast<int>(doc_.notes.size())) return;
    const std::string a = author.toStdString();
    if (doc_.notes[static_cast<size_t>(index)].author == a) return;
    doc_.notes[static_cast<size_t>(index)].author = a;
    emit notesChanged();
    commit(tr("Auteur de l'annotation"));
}

void Session::setNoteColor(int index, img::Rgba8 color)
{
    if (index < 0 || index >= static_cast<int>(doc_.notes.size())) return;
    if (doc_.notes[static_cast<size_t>(index)].color == color) return;
    doc_.notes[static_cast<size_t>(index)].color = color;
    emit notesChanged();
    commit(tr("Couleur de l'annotation"));
}

void Session::moveNote(int index, QPointF to, bool commitNow)
{
    if (index < 0 || index >= static_cast<int>(doc_.notes.size())) return;
    doc_.notes[static_cast<size_t>(index)].position = {static_cast<float>(to.x()), static_cast<float>(to.y())};
    emit notesChanged();
    if (commitNow) commit(tr("Déplacer l'annotation"));
}

void Session::deleteNote(int index)
{
    if (index < 0 || index >= static_cast<int>(doc_.notes.size())) return;
    doc_.notes.erase(doc_.notes.begin() + index);
    selectedNote_ = doc_.notes.empty() ? -1 : std::min(index, static_cast<int>(doc_.notes.size()) - 1);
    emit notesChanged();
    commit(tr("Supprimer l'annotation"));
    deletedNotes_.emplace_back(history_.stateId(history_.index()), index);
}

void Session::clearNotes()
{
    if (doc_.notes.empty()) return;
    doc_.notes.clear();
    selectedNote_ = -1;
    emit notesChanged();
    commit(tr("Supprimer toutes les annotations"));
}

void Session::importNotes(std::vector<img::Note> notes)
{
    if (notes.empty()) return;
    for (img::Note& n : notes) doc_.notes.push_back(std::move(n));
    emit notesChanged();
    commit(tr("Importer des annotations"));
}

bool Session::insertFrameLayers(const std::vector<img::VideoFrame>& frames)
{
    if (frames.empty()) return false;
    std::vector<img::Layer> layers;
    for (size_t i = 0; i < frames.size(); ++i) {
        img::Layer l;
        l.name = tr("Image %1").arg(i + 1).toStdString();
        l.pixels = frames[i]->pixels;
        layers.push_back(std::move(l));
    }
    if (!doc_.insertLayers(std::move(layers))) return false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Images vidéo dans des calques"));
    return true;
}

bool Session::changeTimeline(const std::function<bool(img::Document&)>& change)
{
    if (isTransforming()) return false;
    const auto before = doc_.timeline;
    const bool video = std::any_of(doc_.layers().begin(), doc_.layers().end(), [](const img::Layer& l) { return img::isVideo(l); });
    if (!change(doc_)) return false;
    if (doc_.timeline == before) return true; // même image, mêmes réglages : rien n'a changé
    history_.updateTimeline(doc_);
    setModified(true);
    if (video) {
        if (!fadeBlocked_) { // Atténuer ne mêle pas deux images différentes
            fadeBlocked_ = true;
            emit historyChanged();
        }
        emit pixelsChanged(docRect());
    }
    emit timelineChanged();
    return true;
}

QString Session::editVideo(const QString& label, const std::function<std::string(img::Document&)>& change)
{
    if (isTransforming()) return tr("Terminez d'abord la transformation en cours.");
    if (const std::string error = change(doc_); !error.empty()) return QString::fromStdString(error);
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit timelineChanged();
    commit(label);
    return {};
}

void Session::selectNote(int index)
{
    if (index < -1 || index >= static_cast<int>(doc_.notes.size()) || index == selectedNote_) return;
    selectedNote_ = index;
    emit notesChanged();
}

int Session::countTotal() const
{
    int n = 0;
    for (const auto& g : doc_.countGroups) n += static_cast<int>(g.points.size());
    return n;
}

bool Session::purgeUndo()
{
    finishHistory();
    if (isTransforming() || !history_.purgeUndo()) return false;
    undoOrRedoLast_ = false;
    fadeBlocked_ = true;
    emit historyChanged();
    return true;
}

bool Session::deleteHistoryFrom(int index)
{
    finishHistory();
    if (isTransforming()) return false;
    const auto current = history_.stateId(history_.index());
    const QSize before = docRect().size();
    if (!history_.dropFrom(index, doc_)) {
        reportUnreadable();
        return false;
    }
    undoOrRedoLast_ = false;
    // Supprimer une ligne antérieure en mode non linéaire décale le rang du document sans le modifier.
    if (history_.stateId(history_.index()) != current) afterRestore(before);
    else emit historyChanged();
    return true;
}

void Session::dropEyeSweep()
{
    const int at = history_.index();
    const bool made = eyeSweep_ && *eyeSweep_ && history_.stateId(at) == *eyeSweep_ && !history_.canRedo() && history_.origin(at) == at - 1;
    endEyeSweep();
    if (made && deleteHistoryFrom(at)) setModified(sweepModified_);
}

bool Session::purgeHistory(bool panel)
{
    finishHistory();
    if (isTransforming() || !history_.purgeAll(panel)) return false;
    undoOrRedoLast_ = false;
    fadeBlocked_ = true;
    emit historyChanged();
    return true;
}

void Session::nudge(const QString& target, int pauseMs, const std::function<void()>& move)
{
    const bool join = pauseMs > 0 && nudgeAt_.isValid() && nudgeAt_.elapsed() <= pauseMs && nudgeTarget_ == target;
    endNudges();
    const QScopedValueRollback scope(nudge_, join ? Nudge::Join : Nudge::First);
    move();
    if (pauseMs > 0 && nudge_ == Nudge::Recorded) {
        nudgeTarget_ = target;
        nudgeAt_.start();
    }
}

void Session::commit(const QString& label, img::History::Change change)
{
    if (!blendBefore_.empty()) previewBlend(std::nullopt); // un mode seulement survolé ne s'enregistre pas
    if (inkPass_) {
        inkStep_ = {label, change};
        return;
    }
    // Un calcul du document entier est parti du document d'avant ce changement : il se refait après lui
    std::unique_ptr<Late> overtaken;
    if (late_ && late_->whole && !late_->cancel) {
        cancelLate();
        overtaken = std::move(late_);
        overtaken->thread.join();
        watchGestures();
    }
    const auto again = qScopeGuard([this, &overtaken] {
        if (!overtaken) return;
        const Later later(this);
        changeWhole(overtaken->whole->label, overtaken->whole->work, overtaken->whole->keep);
    });
    finishLate(); // un état validé par un minuteur, le document déjà changé : le rendu en retard prend l'état d'avant
    if (diagnostics::enabled()) diagnostics::record("history.commit", this, nullptr, {{"kind", int(change)}});
    syncFilterMask();
    wrapped_ = false;
    undoOrRedoLast_ = false;
    fresh_ = false;
    if (change == img::History::Change::Visibility && !img::History::visibilityUndoable) {
        // Le même état a changé depuis le dernier enregistrement. L'œil d'un autre calque
        // laisse Atténuer disponible, mais masquer la cible interrompt la retouche (#13805).
        saveSnapshot_.reset();
        const auto* active = doc_.activeLayer();
        const auto* before = active ? history_.currentLayer(active->uid) : nullptr;
        if (alphaTarget() >= 0 || !before || before->visible != active->visible) fadeBlocked_ = true;
    } else {
        fadeBlocked_ = allInks(); // toutes les encres changées ensemble ne s'atténuent pas (PhotoCraft)
    }
    // Couches de couleur ciblées (panneau Couches) : les autres reprennent leurs valeurs d'avant
    // (sur les valeurs exactes, donc après settle, dans un document qui n'est pas en RVB 8 bits)
    const auto keepOthers = [this] {
        if (allColorsTargeted() || alphaTarget() >= 0) return;
        if (img::Layer* l = doc_.activeLayer(); l && l->hasPixels())
            if (const img::Layer* before = history_.currentLayer(l->uid)) {
                const img::Rect r = img::keepChannels(*l, *before, colorTarget_, doc_.color);
                if (!r.empty()) emit pixelsChanged(QRect(r.x, r.y, r.w, r.h));
            }
    };
    const bool plain = doc_.color.format.plainRgb8();
    img::adoptSmartProfiles(doc_);
    if (plain) keepOthers();
    // Document 16 ou 32 bits, CMJN, Lab ou gris : les pixels changés prennent leur valeur exacte dans ce format
    if (const img::Rect r = img::settle(doc_, history_.layersAt(history_.index()), history_.channelsAt(history_.index())); !r.empty()) emit pixelsChanged(QRect(r.x, r.y, r.w, r.h));
    if (!plain) keepOthers();
    doc_.refreshGroupLocks();
    shareProperties(true);
    img::dropLostSymmetry(doc_); // le tracé de la symétrie de peinture supprimé, ou sans plus aucun axe
    // Les maquettes suivent leur fond, la zone de travail et leur place (PhotoCraft refresh_changed_calibration)
    if (const img::Rect r = img::refreshMockups(doc_); !r.empty()) emit pixelsChanged(QRect(r.x, r.y, r.w, r.h));
    // Le flou de l'objectif d'un calque de filtre suit la couche ou le masque qui lui sert de carte
    if (const img::Rect r = img::refreshDepthLinks(doc_); !r.empty()) emit pixelsChanged(toQRect(r));
    // Les masques dynamiques et les cartes de Dispersion prises dans le document suivent leurs calques : dans cet état, ou
    // juste après lui
    bool linksLater = false;
    const std::vector<int> stale = img::staleDisplaceLinks(doc_);
    if (const img::StaleMasks masks = img::staleDynamicMasks(doc_); !stale.empty() || !masks.which.empty()) {
        constexpr int64_t kQuickMasks = 1 << 23; // au-delà, le calcul des masques se sentirait au relâchement
        linksLater = lateLinks_ && (masks.work > kQuickMasks || (bigEnoughForLate() && std::ranges::any_of(stale, [this](int i) { return doc_.layer(i).smart != nullptr; })));
        linksLater = linksLater || !sharedFilters_.empty();
        if (!linksLater)
            if (const img::Rect r = img::refreshFollowers(doc_); !r.empty()) emit pixelsChanged(toQRect(r));
    }
    linksLater = linksLater || !sharedFilters_.empty();
    img::updateLayerSlices(doc_); // les tranches d'après un calque suivent son contenu
    // Arrière-plan devenu « Calque 0 » (ou l'inverse) : le panneau Calques doit relire son nom et son verrou
    bool backgroundChanged = false;
    if (doc_.layerCount() > 0) {
        const img::Layer& bottom = doc_.layer(0);
        const img::Layer* was = history_.currentLayer(bottom.uid);
        backgroundChanged = was && was->background != bottom.background;
    }
    // Si la transformation a déplacé l'image, sa validation est aussi celle du placement ; une copie prend le nom de la transformation.
    const std::string name = (placement_ && placement_->copy == StagedCopy::None ? placement_->label : label).toStdString();
    placement_.reset();
    img::numberChannels(doc_.channels);
    const bool changed = modified_ || !history_.onlySelectionChanged(doc_); // choisir une zone ne modifie pas le document (PhotoCraft #6865)
    const bool swept = eyeSweep_ && *eyeSweep_ && history_.stateId(history_.index()) == *eyeSweep_;
    if (((nudge_ == Nudge::Join || resumed_) && history_.index() > 0 && !history_.canRedo() && history_.label(history_.index()) == name) || (swept && !history_.canRedo())) {
        history_.amend(doc_);
    } else {
        const uint64_t before = history_.stateId(history_.index());
        history_.push(doc_, name, change);
        if (const uint64_t made = history_.stateId(history_.index()); eyeSweep_ && made != before) eyeSweep_ = made; // une visibilité hors de l'historique n'en fait pas
    }
    if (nudge_ != Nudge::None) nudge_ = Nudge::Recorded;
    if (changed) setModified(true);
    emit historyChanged();
    emit committed(QString::fromStdString(name));
    if (backgroundChanged) emit layersChanged();
    if (!linksLater) return dropLive();
    stopLive(); // ce qu'il a montré reste jusqu'au résultat exact, sauf ce que cet état a déjà
    bool given = false;
    for (auto k = live_.begin(); k != live_.end();) {
        const bool here = k->parts && !(k->parts & img::ShareFilters);
        if (here) k->parts = 0;
        given = given || here;
        k = here && !k->masks ? live_.erase(k) : k + 1;
    }
    if (given) emit liveLinksChanged(liveAreas_, {});
    startLinks();
}

void Session::amendLast()
{
    shareProperties(false);
    history_.amend(doc_);
    setModified(true);
    emit historyChanged();
}

// Les calques liés par propriété reçoivent ce qui a changé depuis l'état d'historique actuel
void Session::shareProperties(bool later)
{
    const img::LinkMoment moment = [&] {
        img::LinkMoment m = std::exchange(linkMoment_, {});
        m.transformed = transformed_;
        m.laterFilters = later && lateLinks_ && bigEnoughForLate();
        return m;
    }();
    const std::vector<img::Layer>* const before = history_.layersAt(history_.index());
    if (!before || !img::hasPropertyLinks(doc_.layers())) return;
    img::settlePropertyLinks(doc_);
    const img::Document was = doc_;
    const img::LinkSpread spread = img::spreadLinks(doc_, *before, moment);
    sharedFilters_.insert(sharedFilters_.end(), spread.filters.begin(), spread.filters.end());
    if (spread.changed) {
        if (editingMask_ && !hasMask()) editingMask_ = false;
        const std::optional<img::Rect> area = img::paintedArea(was, doc_);
        emit pixelsChanged(area ? toQRect(*area) : docRect());
        if (spread.settings) {
            emit pathsChanged();
            emit layersChanged();
        }
    }
    if (spread.fixed) emit refused(tr("Des filtres réglés à une place du document (Fluidité, maquette, carte liée…) ne vont pas aux objets liés d'une autre échelle ou rotation, ni à ceux qui ont déjà les leurs : ils gardent leurs propres filtres."));
    warnLocked(spread.locked);
}

void Session::warnLocked(const std::vector<uint64_t>& layers)
{
    QStringList names;
    for (const img::Layer& l : doc_.layers())
        if (std::ranges::find(layers, l.uid) != layers.end()) names.push_back(QString::fromStdString(l.name));
    if (names.isEmpty()) return;
    emit refused(tr("Calques liés verrouillés, restés tels quels : %1").arg(names.join(QStringLiteral(", "))));
}

bool Session::canLinkByProperty() const
{
    const img::Layer* active = doc_.activeLayer();
    if (!active) return false;
    return active->shared || img::commonParts(doc_, propertyLinkLayers()) != 0;
}

bool Session::linkByProperty(uint16_t parts)
{
    if (isTransforming() || !doc_.activeLayer()) return false;
    beforeTargetChange();
    if (!parts) {
        if (!img::leavePropertyLinks(doc_, img::propertyLinkMembers(doc_, doc_.activeLayer()->shared.group))) return false;
        emit layersChanged();
        commit(tr("Délier les propriétés"));
        return true;
    }
    img::LinkSpread given;
    if (!img::linkByProperty(doc_, propertyLinkLayers(), parts, given, lateLinks_ && bigEnoughForLate())) return false;
    sharedFilters_ = given.filters;
    if (given.changed) {
        emit pixelsChanged(docRect());
        emit pathsChanged();
    }
    emit layersChanged();
    commit(tr("Lier par propriété"));
    warnLocked(given.locked);
    return true;
}

bool Session::leavePropertyLink()
{
    if (isTransforming()) return false;
    beforeTargetChange();
    if (!img::leavePropertyLinks(doc_, doc_.selectedLayers())) return false;
    emit layersChanged();
    commit(tr("Délier les propriétés"));
    return true;
}

void Session::refreshLinks()
{
    if (sharedFilters_.empty() && img::staleDisplaceLinks(doc_).empty() && img::staleDynamicMasks(doc_).which.empty()) return;
    const img::Document before = doc_;
    img::Document made = doc_;
    try {
        for (const auto& pair : sharedFilters_) img::shareFilters(made, pair);
        img::refreshFollowers(made);
    } catch (const std::bad_alloc&) {
        sharedFilters_.clear();
        return dropLive(); // l'état suivant essaiera encore
    }
    keepLinks(before, made);
}

void Session::keepLinks(const img::Document& before, const img::Document& made)
{
    sharedFilters_.clear();
    std::vector<img::Layer> layers = doc_.layers();
    const img::Rect r = img::takeRefreshed(layers, before, made).united(img::takeRefreshedMasks(layers, before, made));
    history_.updateLayers(before, made);
    // Même sans rien changer à l'image, un masque sait désormais d'après quoi il est à jour
    for (int i = 0; i < doc_.layerCount(); ++i) doc_.layer(i) = std::move(layers[static_cast<size_t>(i)]);
    if (!r.empty()) emit pixelsChanged(toQRect(r));
    dropLive();
}

// Le document part tel qu'il est dans l'état qui vient d'être enregistré
void Session::startLinks()
{
    auto late = std::make_unique<Late>();
    late->linkedBefore = doc_;
    late->linked = doc_;
    std::vector<std::shared_ptr<const img::SmartObject>> ready;
    std::vector<int> receivers; // les filtres d'un calque lié par propriété y sont posés, à rendre
    for (const auto& pair : sharedFilters_)
        if (img::shareFilters(*late->linked, pair, false)) receivers.push_back(img::layerIndex(*late->linked, pair.second));
    for (int i = 0; i < doc_.layerCount(); ++i) {
        img::Layer& l = late->linked->layer(i);
        const bool receives = std::ranges::find(receivers, i) != receivers.end();
        if (l.smart && (receives || img::hasDisplaceLink(l) || img::hasMockup(l))) {
            auto resolved = resolvedForLate(l);
            if (!resolved) return refreshLinks();
            l.smart = resolved->smart;
        }
        ready.push_back(receives ? nullptr : l.smart);
    }
    if (late_) return refreshLinks();
    late->render = [job = late.get(), ready, receivers] {
        for (const int i : receivers) img::renderSmartObject(job->linked->layer(i));
        img::refreshFollowers(*job->linked);
        for (int i = 0; i < job->linked->layerCount(); ++i) // ceux qui n'ont pas changé restent les mêmes
            if (img::Layer& l = job->linked->layer(i); l.smart == ready[static_cast<size_t>(i)]) l.smart = job->linkedBefore->layer(i).smart;
        job->linkedDone = true;
        return img::Layer();
    };
    launchLate(std::move(late));
}

std::optional<bool> Session::workChosen() const
{
    if (doc_.activePath >= 0 && doc_.paths[static_cast<size_t>(doc_.activePath)].work) return true;
    return doc_.activePath == -1 && shownWorkPath(true) >= 0 ? std::optional(false) : std::nullopt;
}

void Session::afterRestore(QSize before, std::optional<bool> workChosen, std::optional<QRect> area, bool quickPlaced, bool selectionOnly)
{
    // Le tracé de travail reste choisi, ou non choisi (PhotoCraft : selected_path n'est pas dans l'historique) : la Plume ne
    // le choisit qu'après ses points
    if (const auto now = this->workChosen(); workChosen && now && *workChosen != *now) doc_.activePath = *workChosen ? shownWorkPath(true) : -1;
    dropFloating();
    dropLive();
    readSamplers();
    emit rulerMoved();
    if (modified_ || !selectionOnly) setModified(true);
    // Masque filtrant en cours de modification : la copie repart de l'état rétabli
    if (editingFilterMask_) {
        const img::Layer* l = doc_.activeLayer();
        filterMaskDirty_ = false;
        endLiveFilterMask();
        if (l && l->smart && l->smart->filterMask && l->uid == filterMaskLayer_) filterMaskWork_ = img::placedFilterMask(*l);
        else {
            leaveFilterMask();
        }
    }
    if (alphaTarget_ >= static_cast<int>(doc_.channels.size())) selectChannel(-1, false);
    // Mode Masque rétabli : sa couche redevient la cible des outils
    for (int k = 0; !quickPlaced && k < static_cast<int>(doc_.channels.size()); ++k)
        if (doc_.channels[static_cast<size_t>(k)].quickMask && alphaTarget_ != k) {
            alphaTarget_ = k;
            colorTarget_ = 0;
        }
    fixChannelView();
    if (!hasMask()) editingMask_ = false;
    if (!editingVectorMask()) vectorMaskTarget_ = 0;
    if (before != docRect().size()) emit sizeChanged();
    emit layersChanged();
    emit timelineChanged();
    emit pixelsChanged(area.value_or(docRect()));
    emit selectionChanged();
    emit countsChanged();
    emit notesChanged();
    emit pathsChanged();
    std::erase_if(selectedSlices_, [this](uint32_t id) { return !slice(id); });
    emit slicesChanged();
    emit guidesChanged();
    emit historyChanged();
}

void Session::targetColors()
{
    colorTarget_ = kAllColors;
    alphaTarget_ = -1;
}

void Session::stepHistory(const std::function<bool()>& step, bool keepWorkChosen, bool command, bool jump)
{
    const QSize before = docRect().size();
    const std::optional<bool> work = keepWorkChosen ? workChosen() : std::nullopt;
    // Annuler un trait ne recompose que les tuiles peintes. Une vue du masque ou de l'incrustation suit la cible : tout est refait
    const bool whole = movedPiece_ || doc_.maskView || doc_.maskTint || alphaTarget() >= 0 || jointAlpha() >= 0;
    const img::Document was = doc_;
    const ChannelView view = channelView();
    const bool oneColor = alphaTarget() < 0 && !allColorsTargeted();
    const uint64_t left = history_.stateId(history_.index());
    const int leftIndex = history_.index();
    const int quickBefore = quickRow();
    const bool onQuick = quickMaskTargeted(), quickEye = quickBefore >= 0 && doc_.channels[static_cast<size_t>(quickBefore)].visible;
    if (!step()) { // rien n'a bougé : Basculer vers le dernier état garde ce qu'il avait
        reportUnreadable();
        return;
    }
    undoOrRedoLast_ = command;
    // L'annotation que rend l'annulation de sa suppression redevient la choisie (PhotoCraft #31274)
    if (doc_.notes.size() == was.notes.size() + 1 && history_.index() == leftIndex - 1)
        if (const auto it = std::ranges::find(deletedNotes_, left, &std::pair<uint64_t, int>::first); it != deletedNotes_.end()) selectedNote_ = it->second;
    // Un changement de mode annulé rend les couches ciblées et montrées avant lui ; rétabli, il revient à la composite
    const uint64_t now = history_.stateId(history_.index());
    bool shown = false;
    const auto show = [this, &shown](const ChannelView& v) {
        shown = true;
        quickHiddenByAlpha_ = v.quickByAlpha;
        alphaTarget_ = v.alpha;
        colorTarget_ = v.color;
        doc_.colorShown = v.shown;
        editingMask_ = v.mask && hasMask();
        quickMaskInk_ = v.ink;
        if (v.maskAlone && editingMask_) doc_.maskView = 1;
        for (size_t k = 0; k < doc_.channels.size() && k < v.alphas.size(); ++k) doc_.channels[k].visible = v.alphas[k];
    };
    // Un saut, d'un état ou de plusieurs : la cible et les yeux restent à leurs couches ; si la cible n'est pas dans l'état
    // atteint, la composite la remplace, toutes les couleurs montrées. Une couche qui revient a l'œil fermé (mesuré, PhotoCraft #28048)
    const auto carry = [&] {
        const auto uid = [](const img::Document& d) { return d.activeLayer() ? d.activeLayer()->uid : 0; };
        const bool sameColors = doc_.color.format.mode == was.color.format.mode, sameLayer = uid(doc_) == uid(was);
        const bool colours = img::colorsShown(was) > 0;
        bool gone = !sameColors && oneColor;
        if (!sameColors) colorTarget_ = kAllColors;
        if (view.mask && (!sameLayer || !hasMask())) gone = true;
        if (!sameLayer || !hasMask()) editingMask_ = false;
        followChannels(was.channels);
        gone = gone || alphaTarget_ >= static_cast<int>(doc_.channels.size());
        if (gone) targetColors();
        if (!colours && !sameLayer && std::ranges::none_of(was.channels, &img::AlphaChannel::visible)) gone = true; // le masque seul se montrait
        doc_.colorShown = view.shown;
        if (gone || !sameColors) doc_.colorShown.fill(gone || colours);
        for (img::AlphaChannel& c : doc_.channels) {
            const int k = img::channelPlace(was.channels, c.id);
            const bool ink = doc_.color.format.mode == img::ColorMode::Multichannel && c.spot;
            c.visible = (ink && (gone || (k < 0 && alphaTarget_ < 0 && (sameColors || colours)))) || (k >= 0 && was.channels[static_cast<size_t>(k)].visible);
        }
    };
    const auto undone = std::ranges::find_if(modeViews_, [&](const ModeView& v) { return v.to == left && v.from == now && v.before; });
    const auto redone = std::ranges::find_if(modeViews_, [&](const ModeView& v) { return v.from == left && v.to == now && (v.after || v.mask || v.quick); });
    if (jump) carry();
    else if (undone != modeViews_.end()) show(*undone->before);
    else if (redone != modeViews_.end() && redone->after) show(*redone->after);
    else if (redone != modeViews_.end() && redone->quick) {
        // Rétablir ne reprend que la cible : les yeux restent comme ils sont
        const bool inks = doc_.color.format.mode == img::ColorMode::Multichannel;
        if (inQuickMask()) quickMaskInk_ = inks && view.alpha >= 0 ? was.channels[static_cast<size_t>(view.alpha)].id : img::ChannelId{};
        followChannels(was.channels);
        if (!inQuickMask()) {
            const int ink = img::channelPlace(doc_.channels, std::exchange(quickMaskInk_, {}));
            if (inks) {
                alphaTarget_ = ink;
                colorTarget_ = ink < 0 ? kAllColors : 0;
            }
        }
    } else if (redone != modeViews_.end()) {
        if (alphaTarget() >= 0 || !allColorsTargeted()) doc_.colorShown.fill(true); // une couche seule se montrait seule
        if (!inQuickMask()) targetColors();
        editingMask_ = true;
    } else if (doc_.color.format.mode != was.color.format.mode) changeChannelMode(view, was.color.format.mode);
    else if (std::ranges::any_of(modeViews_, [&](const ModeView& v) { return v.deletion && v.from == left && v.to == now; })) targetColors();
    else followChannels(was.channels); // la cible reste à sa couche, où qu'elle soit maintenant (PhotoCraft #27562)
    if (const int quick = quickRow(); quick < 0) quickHiddenByAlpha_ = false;
    else if (!shown) {
        // Les yeux suivent les rangs, que l'étape a pu décaler ; le mode Masque rétabli se montre
        doc_.channels[static_cast<size_t>(quick)].visible = quickBefore < 0 || quickEye;
        if (quickBefore < 0 || onQuick || alphaTarget_ == quick || alphaTarget_ >= static_cast<int>(doc_.channels.size())) {
            // Sa couche est la cible des outils, aussi quand la couche alpha ciblée est partie
            if (quickHiddenByAlpha_) doc_.colorShown.fill(true);
            leaveAlphaTarget();
            alphaTarget_ = quick;
            colorTarget_ = 0;
        } else if (alphaTarget_ < 0 || doc_.channels[static_cast<size_t>(alphaTarget_)].spot) leaveAlphaTarget();
    }
    const std::optional<img::Rect> area = whole || quickBefore >= 0 ? std::nullopt : img::paintedArea(was, doc_);
    afterRestore(before, work, area ? std::optional(toQRect(*area)) : std::nullopt, true, !modified_ && img::sameButSelection(was, doc_));
}

void Session::reportUnreadable()
{
    if (history_.takeUnreadable()) emit refused(tr("Cet état d'historique n'a pas pu être relu sur le disque de travail. Le document n'a pas changé."));
}

bool Session::readHistorySource(bool erase, bool art)
{
    const img::Plane* source = historyPaintSource(erase, art);
    const img::Layer* background = doc_.color.format.mode == img::ColorMode::Indexed ? history_.sourceBackground() : nullptr;
    const bool ok = (!source || history_.load(*source)) && (!background || history_.load(*background));
    if (!ok) reportUnreadable();
    return ok;
}

void Session::undo() { moveBack(true); }
void Session::redo() { moveForward(true); }
void Session::stepBack() { moveBack(false); }
void Session::stepForward() { moveForward(false); }

void Session::moveBack(bool command)
{
    finishLate();
    if (history_.isCleared()) {
        // Le document n'a pas changé, uniquement les lignes et la source du panneau.
        history_.undo(doc_);
        undoOrRedoLast_ = command;
        emit historyChanged();
        return;
    }
    stepHistory([this] { return legacyUndo_ ? history_.stepLegacy(doc_, true) : history_.undo(doc_); }, true, command);
}

void Session::moveForward(bool command)
{
    finishLate();
    stepHistory([this] { return legacyUndo_ ? history_.stepLegacy(doc_, false) : history_.redo(doc_); }, true, command);
}

void Session::jumpTo(int index)
{
    finishLate();
    if (index == history_.index()) return; // le panneau Historique se remet sur l'état actuel
    stepHistory([this, index] { return history_.jumpTo(index, doc_); }, true, false, true);
}

// Un aperçu de réglage, de filtre ou de Pièce doit rendre ses pixels à la cible d'origine.
void Session::beforeTargetChange()
{
    finishLate();
    diagnostics::record("target.leaving", this);
    dropFloating();
    emit paintTargetChanging();
    finishLate(); // un trait vient peut-être de finir
    if (previewing()) endPreview(false, {});
}

void Session::withLayerAlone(int layer, const std::function<void()>& edit)
{
    if (layer < 0 || layer >= doc_.layerCount() || isTransforming()) return;
    const std::vector<int> selected = doc_.selectedLayers();
    const int active = doc_.activeOrNone();
    const int count = doc_.layerCount();
    const bool mask = editingMask_;
    bool committed = false;
    const auto watch = connect(this, &Session::historyChanged, this, [&committed] { committed = true; });
    doc_.setActive(layer);
    editingMask_ = false;
    edit();
    disconnect(watch);
    if (active < 0 || doc_.layerCount() != count) return;
    doc_.setActive(active);
    for (const int i : selected) doc_.setLayerSelected(i, true);
    editingMask_ = mask && hasMask();
    if (committed) amendLast();
    emit layersChanged();
}

void Session::setActiveLayer(int i, bool reveal)
{
    typedLevel_.reset();
    if (i == doc_.activeOrNone() || i < 0 || i >= doc_.layerCount()) return;
    clickedLayers_.clear();
    beforeTargetChange();
    syncFilterMask();
    doc_.setActive(i);
    if (reveal)
        for (int g = doc_.parentOf(i); g >= 0; g = doc_.parentOf(g)) doc_.layer(g).expanded = true;
    editingMask_ = false; // un autre calque : la cible redevient ses pixels
    iconTarget_ = 0;
    vectorMaskTarget_ = 0;
    jointAlpha_ = -1;
    leaveFilterMask();
    if (doc_.maskView) {
        doc_.maskView = 0; // et l'affichage, l'image
        emit pixelsChanged(docRect());
    } else if (doc_.maskTint) {
        emit pixelsChanged(docRect()); // l'incrustation du Pinceau de réglage suit le calque actif
    }
    syncLayerPath();
    history_.updateTarget(doc_);
    emit layersChanged();
}

void Session::syncLayerPath()
{
    // Un calque de forme actif montre sa forme aux outils, sans la choisir dans le panneau Tracés (PhotoCraft)
    const img::Layer* l = doc_.activeLayer();
    // Un tracé enregistré ou de travail choisi le reste
    const int before = doc_.activePath;
    if (l && l->shape) showShapePath();
    else if (doc_.activePath == kLayerPath) doc_.activePath = -1;
    if (doc_.activePath == before && !editsLayer_) return;
    editPath(-1);
    emit pathsChanged();
}

// Sans calque actif, le groupe ouvert tout en haut de la pile compte pour lui : le nouveau calque y entre (PhotoCraft #32063)
void Session::anchorNewLayer()
{
    if (!doc_.layerCount()) return;
    if (doc_.hasActive()) {
        // De plusieurs calques choisis, le plus haut (PhotoCraft #19635) ; répartis entre plus de deux groupes, ou entre
        // un plan de travail et un groupe, le calque actif
        const std::vector<int> chosen = doc_.selectedLayers();
        if (chosen.size() < 2) return;
        std::set<int> groups;
        for (const int i : chosen)
            if (const int p = doc_.parentOf(i); p >= 0 && !doc_.layer(p).artboard && !doc_.layer(p).frame) groups.insert(p);
        if (groups.size() > 1 && (groups.size() != 2 || std::ranges::any_of(chosen, [&](int i) { return groups.contains(i) || img::artboardOf(doc_, i) >= 0; }))) return;
        const std::vector<int> blocks = doc_.selectedBlocks();
        doc_.setActive(*std::ranges::max_element(blocks));
        return;
    }
    const img::Layer& top = doc_.layer(doc_.layerCount() - 1);
    if (top.group && top.expanded && !top.artboard && !top.frame) doc_.setActive(doc_.layerCount() - 1);
}

void Session::beginBrushLayer(bool below)
{
    beforeTargetChange();
    if (!below || !doc_.hasActive()) anchorNewLayer();
    img::Layer made;
    made.name = tr("Calque %1").arg(++layerCounter_).toStdString();
    const int index = below ? doc_.insertLayerBelow(std::move(made)) : doc_.insertNewLayer(std::move(made));
    if (!doc_.color.format.plainRgb8()) doc_.layer(index).pixels.setColor(std::make_shared<const img::DocumentColor>(doc_.color));
    doc_.refreshGroupLocks();
    emit layersChanged();
}

void Session::addLayer(bool below)
{
    beginBrushLayer(below);
    commit(tr("Nouveau calque"));
}

bool Session::selectedLayersLinked() const
{
    const std::vector<int> picked = doc_.selectedLayers();
    if (picked.empty()) return false;
    const uint32_t link = doc_.layer(picked.front()).link;
    return link != 0 && std::all_of(picked.begin(), picked.end(), [&](int i) { return doc_.layer(i).link == link; });
}

void Session::toggleLinkLayers() { linkLayers(!selectedLayersLinked()); }

bool Session::linkLayers(bool on)
{
    const std::vector<int> picked = doc_.selectedLayers();
    if (!on) { // Délier : les calques sélectionnés quittent leur lien
        if (std::ranges::none_of(picked, [&](int i) { return doc_.layer(i).link != 0; })) return false;
        for (int i : picked) doc_.layer(i).link = 0;
        // Un lien qui ne garde qu'un calque disparaît
        for (int i = 0; i < doc_.layerCount(); ++i) {
            const uint32_t l = doc_.layer(i).link;
            if (!l) continue;
            int n = 0;
            for (int k = 0; k < doc_.layerCount(); ++k) n += doc_.layer(k).link == l;
            if (n < 2) doc_.layer(i).link = 0;
        }
        emit layersChanged();
        commit(tr("Délier les calques"));
        return true;
    }
    if (picked.size() < 2) return false;
    if (selectedLayersLinked()) return true;
    // Des calques ajoutés à un seul lien le rejoignent ; sinon un lien neuf (PhotoCraft « a new layer joins the existing link »)
    uint32_t next = 0;
    bool several = false;
    for (int i : picked)
        if (const uint32_t link = doc_.layer(i).link) {
            several = several || (next && next != link);
            next = link;
        }
    if (next && !several) several = std::ranges::count_if(doc_.layers(), [next](const img::Layer& l) { return l.link == next; }) < 2;
    if (!next || several) {
        next = 1;
        for (const img::Layer& l : doc_.layers()) next = std::max(next, l.link + 1);
    }
    for (int i : picked) doc_.layer(i).link = next;
    emit layersChanged();
    commit(tr("Lier les calques"));
    return true;
}

void Session::selectLinkedLayers()
{
    const img::Layer* a = doc_.activeLayer();
    if (!a || !a->link) return;
    const uint32_t link = a->link;
    const int active = doc_.active();
    const std::vector<int> before = doc_.selectedLayers();
    doc_.setActive(active);
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (doc_.layer(i).link == link) doc_.setLayerSelected(i, i != active);
    emit layersChanged();
    // Une étape, sans que le document compte comme modifié (PhotoCraft #30580)
    if (doc_.selectedLayers() != before) noteStep(tr("Sélectionner les calques liés"));
}

bool Session::selectedLayersHidden() const
{
    const std::vector<int> picked = doc_.selectedLayers();
    return !picked.empty() && std::none_of(picked.begin(), picked.end(), [this](int i) { return doc_.layer(i).visible; });
}

void Session::toggleSelectedLayersVisible()
{
    const bool show = selectedLayersHidden();
    // Le calque d'index ne se masque pas : avec lui, rien ne change (PhotoCraft #26992)
    if (!show && std::ranges::any_of(doc_.selectedLayers(), [this](int i) { return doc_.layer(i).visible && img::isIndexLayer(doc_, i); })) return;
    bool changed = false;
    for (int i : doc_.selectedLayers())
        if (doc_.layer(i).visible != show) {
            doc_.layer(i).visible = show;
            changed = true;
        }
    if (!changed) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Visibilité du calque"), img::History::Change::Visibility); // montrer comme masquer, un calque ou plusieurs (PhotoCraft #30570)
}

void Session::reverseLayers()
{
    if (isTransforming() || !doc_.reverseSelected()) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Inverser les calques"));
}

void Session::selectAllLayers(const std::vector<int>* listed)
{
    // Les calques du niveau supérieur (un groupe sélectionné emporte son contenu), sauf l'arrière-plan ; avec un filtre
    // du panneau Calques, ceux qu'il liste seulement (PhotoCraft #27747)
    std::vector<int> picked;
    if (listed) {
        for (const int i : *listed)
            if (i >= 0 && i < doc_.layerCount() && !doc_.layer(i).background) picked.push_back(i);
        std::sort(picked.begin(), picked.end());
    } else {
        for (int i = 0; i < doc_.layerCount(); ++i)
            if (doc_.parentOf(i) < 0 && !doc_.layer(i).background) picked.push_back(i);
    }
    if (picked.empty()) return;
    const int active = std::find(picked.begin(), picked.end(), doc_.active()) != picked.end() ? doc_.active() : picked.back();
    clickedLayers_.clear();
    beforeTargetChange();
    doc_.setActive(active);
    for (int i : picked) doc_.setLayerSelected(i, i != active);
    editingMask_ = false;
    history_.updateTarget(doc_);
    emit layersChanged();
}

void Session::deselectLayers()
{
    if (!doc_.hasActive() && doc_.selectedLayers().empty()) return;
    beforeTargetChange();
    syncFilterMask();
    doc_.deselectLayers();
    // Comme pour un autre calque : plus de masque ciblé ni affiché, plus de tracé de calque de forme
    editingMask_ = false;
    leaveFilterMask();
    if (doc_.maskView || doc_.maskTint) {
        doc_.maskView = 0;
        emit pixelsChanged(docRect());
    }
    syncLayerPath();
    history_.updateTarget(doc_);
    emit layersChanged();
}

void Session::setLayerSelection(const std::vector<int>& layers, int active)
{
    if (active < 0 || active >= doc_.layerCount()) return;
    clickedLayers_.clear();
    setActiveLayer(active);
    doc_.setActive(active); // repart d'une sélection vide
    for (const int i : layers)
        if (i >= 0 && i < doc_.layerCount()) doc_.setLayerSelected(i, i != active);
    history_.updateTarget(doc_);
    emit layersChanged();
}

bool Session::clicksHold(const std::vector<int>& picked) const
{
    return clickedLayers_.size() == picked.size() && std::ranges::all_of(picked, [this](int i) { return std::ranges::find(clickedLayers_, doc_.layer(i).uid) != clickedLayers_.end(); });
}

int Session::firstClickedLayer() const
{
    const std::vector<int> picked = doc_.selectedLayers();
    if (picked.size() == 1) return picked[0];
    if (picked.empty() || !clicksHold(picked)) return -1;
    const auto it = std::ranges::find_if(picked, [this](int i) { return doc_.layer(i).uid == clickedLayers_.front(); });
    return it == picked.end() ? -1 : *it;
}

void Session::toggleLayerSelected(int i)
{
    if (i < 0 || i >= doc_.layerCount()) return;
    if (!doc_.hasActive()) { // aucun calque sélectionné : il devient le seul
        setActiveLayer(i);
        return;
    }
    beforeTargetChange();
    const uint64_t uid = doc_.layer(i).uid;
    if (const std::vector<int> picked = doc_.selectedLayers(); picked.size() == 1) clickedLayers_ = {doc_.layer(picked[0]).uid};
    else if (!clicksHold(picked)) clickedLayers_.clear(); // une suite de calques : sans ordre
    if (i != doc_.activeOrNone()) {
        if (doc_.layer(i).selected) std::erase(clickedLayers_, uid);
        else if (!clickedLayers_.empty()) clickedLayers_.push_back(uid);
    } else if (doc_.selectedLayers().size() > 1) std::erase(clickedLayers_, uid);
    if (i != doc_.activeOrNone()) {
        if (doc_.layer(i).selected) doc_.setLayerSelected(i, false);
        else { // il rejoint la sélection et devient actif
            doc_.setLayerSelected(doc_.active(), true);
            doc_.setActive(i, true);
        }
    } else { // le calque actif quitte la sélection : un autre calque sélectionné devient actif
        const std::vector<int> picked = doc_.selectedLayers();
        if (picked.size() < 2) return;
        doc_.setLayerSelected(i, false);
        const int next = picked.back() == i ? picked[picked.size() - 2] : picked.back();
        doc_.setLayerSelected(next, false);
        doc_.setActive(next, true);
    }
    editingMask_ = false;
    history_.updateTarget(doc_);
    emit layersChanged();
}

void Session::selectLayerRange(int i, const std::vector<int>& rows)
{
    // Sans calque actif, il n'y a pas de point de départ : le calque cliqué seul (PhotoCraft)
    const auto a = std::find(rows.begin(), rows.end(), doc_.activeOrNone()), b = std::find(rows.begin(), rows.end(), i);
    if (a == rows.end() || b == rows.end()) return setActiveLayer(i);
    clickedLayers_.clear();
    beforeTargetChange();
    const int active = doc_.active();
    doc_.setActive(active); // repart d'une sélection vide
    for (auto k = std::min(a, b); k <= std::max(a, b); ++k) doc_.setLayerSelected(*k, *k != active);
    editingMask_ = false;
    history_.updateTarget(doc_);
    emit layersChanged();
}

// Les lignes du panneau Calques sous i, puis celles du dessus de la plus proche à la plus haute ; sans le contenu des
// groupes fermés, sauf quand i est lui-même dans l'un d'eux
static std::vector<uint64_t> deletionNeighbours(const img::Document& doc, int target)
{
    const auto rows = [&](bool all) {
        std::vector<int> out;
        for (int i = doc.layerCount() - 1; i >= 0; --i) {
            bool shown = true;
            for (int p = doc.parentOf(i); p >= 0 && !all; p = doc.parentOf(p)) shown = shown && doc.layer(p).expanded;
            if (shown) out.push_back(i);
        }
        return out;
    };
    std::vector<int> order = rows(false);
    auto at = std::ranges::find(order, target);
    if (at == order.end()) at = std::ranges::find(order = rows(true), target);
    std::vector<uint64_t> out;
    for (auto it = at; it != order.end(); ++it)
        if (it != at) out.push_back(doc.layer(*it).uid);
    while (at != order.begin()) out.push_back(doc.layer(*--at).uid);
    return out;
}

bool Session::deletionLocked() const
{
    if (inQuickMask()) return false;
    for (int i : doc_.selectedLayers())
        for (int at = i; at >= 0; at = doc_.parentOf(at))
            if (const img::Layer& l = doc_.layer(at); (l.locks & img::LockAll) && !l.artboard) return true;
    return false;
}

void Session::removeLayer(bool withContent, bool toColors, bool byKey)
{
    if (toColors) {
        const uint64_t from = history_.stateId(history_.index());
        const ChannelView view = channelView();
        removeLayer(withContent, false, byKey);
        if (history_.stateId(history_.index()) == from) return;
        keepView(from, view, true);
        targetColors();
        emit layersChanged();
        return;
    }
    beforeTargetChange();
    if (!withContent && activeIsGroup() && doc_.selectedLayers().size() == 1) {
        const std::vector<uint64_t> bound = img::boundLayers(doc_);
        if (!doc_.ungroup(doc_.active())) return;
        img::dropUnbound(doc_, bound);
        emit layersChanged();
        emit pixelsChanged(docRect());
        commit(tr("Supprimer le groupe"));
        return;
    }
    // Du haut vers le bas : supprimer un bloc ne change pas l'index des blocs du dessous
    std::vector<int> blocks = doc_.selectedBlocks();
    if (blocks.empty()) return;
    const std::vector<uint64_t> bound = img::boundLayers(doc_);
    // Nom de l'état : Supprimer les calques seulement quand ce sont tous des groupes (PhotoCraft #30495)
    const bool groups = std::ranges::all_of(blocks, [&](int i) { return doc_.layer(i).group; });
    const std::vector<uint64_t> next = deletionNeighbours(doc_, blocks.back());
    const int parent = blocks.size() == 1 ? doc_.parentOf(blocks.front()) : -1;
    const uint64_t parentUid = parent >= 0 ? doc_.layer(parent).uid : 0;
    const bool board = blocks.size() == 1 && doc_.layer(blocks.front()).artboard.has_value();
    bool removed = false;
    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it) removed = doc_.removeLayer(*it) || removed;
    if (!removed) return;
    // Le calque visible dans le panneau sous le plus haut supprimé devient actif, sinon celui du dessus ; un groupe
    // qui vient de perdre son seul calque passe avant (PhotoCraft #30496, #32055)
    const auto rowOf = [&](uint64_t uid) {
        for (int i = 0; i < doc_.layerCount(); ++i)
            if (doc_.layer(i).uid == uid) return i;
        return -1;
    };
    int row = parentUid ? rowOf(parentUid) : -1;
    if (row >= 0 && !doc_.childrenOf(row).empty()) row = -1;
    for (size_t k = 0; row < 0 && k < next.size(); ++k) row = rowOf(next[k]);
    if (row >= 0) doc_.setActive(row);
    img::dropUnbound(doc_, bound); // leurs variables partent avec eux, dans le même état
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(!groups || byKey ? tr("Supprimer le calque") : blocks.size() > 1 ? tr("Supprimer les calques")
           : board ? tr("Supprimer le plan de travail") : tr("Supprimer le groupe")); // PhotoCraft #30866
}

// Un document garde un calque (PhotoCraft #30492). Un groupe choisi seul reste permis : sa boîte peut ne supprimer que le groupe
bool Session::deletesEveryLayer() const
{
    if (inQuickMask() || (activeIsGroup() && doc_.selectedLayers().size() == 1)) return false;
    const std::vector<int> chosen = doc_.selectedLayers(), roots = doc_.childrenOf(-1);
    return !roots.empty() && std::ranges::all_of(roots, [&](int i) { return !doc_.layer(i).artboard && std::ranges::find(chosen, i) != chosen.end(); });
}

std::vector<int> Session::guideShapes() const
{
    std::vector<int> out;
    const auto take = [&](int i) {
        const img::Layer& l = doc_.layer(i);
        if (l.visible && l.shape && l.vmask && l.vmask->path.curveBounds() && std::ranges::find(out, i) == out.end()) out.push_back(i);
    };
    for (const int i : doc_.selectedLayers()) {
        const img::Layer& l = doc_.layer(i);
        if (!l.visible) continue;
        if (l.group && !l.artboard && !l.frame)
            for (const int k : doc_.childrenOf(i)) take(k);
        else take(i);
    }
    return out;
}

bool Session::hasHiddenLayers() const
{
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (!doc_.layer(i).visible) return true;
    return false;
}

// Masqué, ou écrêté sur un calque masqué : il ne paraît pas non plus et part avec lui, sauf tout verrouillé, lui ou un calque
// visible qu'il contient (PhotoCraft #30499)
bool Session::goesWithHidden(int i) const
{
    const img::Layer& l = doc_.layer(i);
    if (!l.visible) return true;
    if (!l.clipped) return false;
    for (int k = doc_.subtreeStart(i); k <= i; ++k) {
        bool shown = true;
        for (int up = k; shown && up != i; up = doc_.parentOf(up)) shown = doc_.layer(up).visible;
        if (shown && (doc_.layer(k).allLocks() & img::LockAll)) return false;
    }
    int base = -1;
    for (int k = i - 1; k >= 0 && base < 0; --k)
        if (doc_.parentOf(k) == doc_.parentOf(i) && !doc_.layer(k).clipped) base = k;
    return base >= 0 && !doc_.layer(base).visible;
}

// Tout verrouiller, le sien ou celui d'un groupe, protège un calque masqué ; sur un plan de travail, non mesuré (PhotoCraft #30491)
bool Session::canRemoveHiddenLayers() const
{
    for (int i = 0; i < doc_.layerCount(); ++i) {
        if (doc_.layer(i).visible || !(doc_.layer(i).allLocks() & img::LockAll)) continue;
        int top = i;
        while (doc_.parentOf(top) >= 0) top = doc_.parentOf(top);
        if (!doc_.layer(top).artboard) return false;
    }
    // Au moins un calque doit rester (PhotoCraft #30492)
    if (std::ranges::none_of(doc_.childrenOf(-1), [&](int i) { return !goesWithHidden(i) || doc_.layer(i).artboard; })) return false;
    return hasHiddenLayers();
}

void Session::removeHiddenLayers()
{
    const std::vector<uint64_t> bound = img::boundLayers(doc_);
    bool removed = false;
    std::vector<uint64_t> next, chosen;
    const uint64_t active = doc_.hasActive() ? doc_.layer(doc_.active()).uid : 0;
    if (active) {
        next = deletionNeighbours(doc_, doc_.active());
        for (const int i : doc_.selectedLayers()) chosen.push_back(doc_.layer(i).uid);
    }
    // Du haut vers le bas ; un groupe masqué part avec son contenu, ce qui ne change pas les index du dessous
    for (int i = doc_.layerCount() - 1; i >= 0; --i) {
        if (i >= doc_.layerCount()) continue;
        if (!goesWithHidden(i)) continue;
        removed = doc_.removeLayer(i) || removed;
    }
    if (!removed) return;
    if (active) {
        const auto rowOf = [&](uint64_t uid) {
            for (int i = 0; i < doc_.layerCount(); ++i)
                if (doc_.layer(i).uid == uid) return i;
            return -1;
        };
        const auto firstLeft = [&](const std::vector<uint64_t>& from, bool chosenOnly) {
            for (const uint64_t uid : from)
                if (const int row = rowOf(uid); row >= 0 && (!chosenOnly || std::ranges::find(chosen, uid) != chosen.end())) return row;
            return -1;
        };
        // Le calque actif, s'il reste ; sinon un calque choisi qui reste, le plus proche dessous, puis dessus (peut-être dans
        // un groupe fermé, sans ligne) ; sinon la ligne la plus proche (PhotoCraft #30500)
        int row = rowOf(active);
        if (row < 0) row = firstLeft(next, true);
        if (row < 0) row = firstLeft(chosen, false);
        if (row < 0) row = firstLeft(next, false);
        if (row >= 0) doc_.setActive(row);
        for (const uint64_t uid : chosen)
            if (const int i = rowOf(uid); i >= 0 && i != row) doc_.setLayerSelected(i, true);
    }
    img::dropUnbound(doc_, bound);
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer les calques masqués"));
}

std::string Session::copySuffix()
{
    return QSettings().value(QStringLiteral("layers/addCopy"), true).toBool() ? tr("copie").toStdString() : std::string();
}

QString Session::layerModeRefusal() const
{
    switch (doc_.color.format.mode) {
    case img::ColorMode::Bitmap: return tr("Non disponible en mode Bitmap.");
    case img::ColorMode::Indexed: return tr("Non disponible en mode Couleurs indexées.");
    case img::ColorMode::Multichannel: return tr("Non disponible en mode Multicouche.");
    default: return {};
    }
}

QString Session::duplicateRefusal() const
{
    const QString why = layerModeRefusal();
    return !why.isEmpty() || doc_.activeLayer() ? why : tr("Aucun calque actif.");
}

bool Session::duplicateLayer(const QString& name, uint64_t board, QString* error)
{
    if (!duplicateRefusal().isEmpty()) return false;
    const std::vector<int> blocks = doc_.selectedBlocks();
    const size_t n = blocks.size();
    int to = -1;
    if (board) {
        for (int i = 0; i < doc_.layerCount() && to < 0; ++i)
            if (doc_.layer(i).uid == board && doc_.layer(i).artboard && doc_.parentOf(i) < 0) to = i;
        if (to < 0 || n != 1) return false;
        if (img::artboardOf(doc_, blocks[0]) == to) to = -1; // une simple copie, à côté de l'original
        else if (doc_.layer(blocks[0]).group) return false;
    }
    if (to >= 0) {
        const auto by = img::boardCopyOffset(doc_, blocks[0], to);
        if (!by) {
            if (error) *error = tr("La copie sortirait des coordonnées possibles dans ce plan de travail.");
            return false;
        }
        img::Layer copy = doc_.layer(blocks[0]);
        const uint32_t link = copy.link;
        copy.depth = 0;
        copy.name = doc_.copyName(copy.name, copySuffix());
        if (copy.background) copy.locks = 0;
        if (!doc_.insertLayers({std::move(copy)}, to)) return false;
        doc_.activeLayer()->link = link; // un calque copié seul garde son lien
        img::moveArtboard(doc_, doc_.active(), by->first, by->second);
        editingMask_ = false;
    } else if (!doc_.duplicateSelected(copySuffix())) return false;
    for (const int i : doc_.selectedBlocks()) {
        // Des copies restées chacune au-dessus de son original ; dans un bloc, une copie écrêtée garde sa base
        if (const int above = doc_.siblingAbove(i); i != doc_.active() && !doc_.layer(i).clipped && above >= 0 && !doc_.isSelected(above)) doc_.releaseAbove(i);
    }
    doc_.releaseAbove(doc_.active());
    if (auto& l = doc_.layer(doc_.active()); n == 1 && !name.isEmpty() && l.name != name.toStdString()) {
        l.name = name.toStdString();
        noteTypedName(l);
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Dupliquer le calque")); // un calque ou plusieurs (PhotoCraft #14611)
    return true;
}

bool Session::receiveLayers(const img::Document& from, const QString& name, std::optional<uint64_t> artboard, QString* error,
                            const std::optional<LayerLanding>& landing)
{
    std::vector<img::Layer> copies;
    const std::vector<int> blocks = from.selectedBlocks();
    std::vector<img::Rect> boards; // les plans de travail copiés
    for (const int i : blocks) {
        if (from.layer(i).artboard) boards.push_back(from.layer(i).artboard->rect);
        for (int k = from.subtreeStart(i); k <= i; ++k) {
            copies.push_back(from.layer(k));
            copies.back().depth -= from.depth(i);
            copies.back().fromArtboard = false;
            if (copies.back().background) { // il devient un calque ordinaire de ce document (PhotoCraft)
                copies.back().locks = 0;
                // La boîte Dupliquer le calque lui laisse son nom, aussi avec d'autres calques (#32915) ; pas un glisser
                if (!artboard) copies.back().name = nextLayerName().toStdString();
            }
        }
    }
    if (copies.empty()) return false;
    // Dans les couleurs de ce document : profil, mode et profondeur
    colorui::awaitUntagged(from.color);
    colorui::awaitUntagged(doc_.color);
    if (!img::convertLayers(copies, {from.width(), from.height()}, from.color, doc_.color)) {
        if (error) *error = tr("Les calques ne peuvent pas être copiés entre les modes de couleur de ces deux documents.");
        return false;
    }
    // Le plan de travail qui reçoit les copies de la boîte Dupliquer le calque (PhotoCraft #14613, #27852) : celui
    // qu'elle désigne par son identifiant, plusieurs pouvant porter le même nom ; avec Zone de travail (0), celui du
    // calque actif de ce document, sauf si ce calque est le plan lui-même ou si un plan est copié. Un glisser n'en
    // désigne pas
    int board = -1;
    if (landing && landing->board) {
        for (int i = 0; i < doc_.layerCount() && board < 0; ++i)
            if (doc_.layer(i).uid == landing->board && doc_.layer(i).artboard && doc_.parentOf(i) < 0) board = i;
    } else if (artboard && *artboard) {
        for (int i = 0; i < doc_.layerCount() && board < 0; ++i)
            if (doc_.layer(i).uid == *artboard && doc_.layer(i).artboard && doc_.parentOf(i) < 0) board = i;
        if (board < 0 || !boards.empty()) return false; // un plan de travail reste au premier niveau : il n'entre pas dans un autre
    } else if (artboard && boards.empty() && doc_.hasActive() && !doc_.layer(doc_.active()).artboard) board = img::artboardOf(doc_, doc_.active());
    if (blocks.size() == 1 && !name.isEmpty()) copies.back().name = name.toStdString();
    // Au-dessus du calque actif s'il est dans ce plan, sinon en haut du contenu du plan
    const bool onBoard = board >= 0 && doc_.hasActive() && doc_.active() != board && img::artboardOf(doc_, doc_.active()) == board;
    img::Rect target = doc_.bounds();
    int ox = 0, oy = 0;
    if (board >= 0) {
        // Les copies gardent leur place comptée depuis l'origine du plan ; centrées dans le plan quand elles tomberaient
        // toutes hors de lui. La mesure se fait avec le plan ramené à l'origine
        const img::Rect r = doc_.layer(board).artboard->rect;
        target = {0, 0, r.w, r.h};
        ox = r.x;
        oy = r.y;
    }
    // Des calques d'un même plan de travail y gardent leur place, comptée depuis son origine ; un glisser compte depuis la
    // zone de travail (PhotoCraft #28104)
    const auto within = artboard ? img::sharedArtboardOrigin(from, blocks) : std::pair{0, 0};
    auto [dx, dy] = img::copyOffset(from, blocks, target, {ox, oy}, artboard && *artboard, within);
    // Zone de travail, aucun plan ne contenant le calque actif : un seul calque de contenu garde sa place sans être centré, et va
    // en haut du plan qui prend plus d'un dixième de sa largeur et de sa hauteur (PhotoCraft #27138)
    if (artboard && !*artboard && board < 0 && boards.empty() && blocks.size() == 1 && !landing) {
        const img::Layer& one = from.layer(blocks.front());
        const bool content = one.visible && !one.group && !one.adjustment && !one.filterLayer && (!one.fill || one.shape);
        const bool here = std::ranges::any_of(doc_.layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
        const img::Rect shown = content && here ? img::copiedBounds(from, blocks, false) : img::Rect{};
        if (!shown.empty() && img::canShift(from, blocks.front(), -int64_t(within.first), -int64_t(within.second))) {
            dx = -within.first;
            dy = -within.second;
            board = img::artboardTaking(doc_, shown.translated(dx, dy));
        }
    }
    if (landing) {
        QPointF by;
        if (landing->kind == LayerLanding::Kind::Offset) by = landing->at;
        else if (landing->kind != LayerLanding::Kind::Keep) {
            const img::Rect r = img::copiedBounds(from, blocks);
            const QPointF to = landing->kind == LayerLanding::Kind::At ? landing->at : QPointF(doc_.width() / 2.0, doc_.height() / 2.0);
            by = to - QPointF(r.x + r.w / 2.0, r.y + r.h / 2.0);
        }
        dx = static_cast<int>(std::lround(std::clamp(by.x(), -1e7, 1e7)));
        dy = static_cast<int>(std::lround(std::clamp(by.y(), -1e7, 1e7)));
    }
    const bool apart = std::abs(int64_t(ox) - within.first) > INT_MAX || std::abs(int64_t(oy) - within.second) > INT_MAX;
    if ((board >= 0 || within != std::pair{0, 0}) && (apart || !std::ranges::all_of(blocks, [&](int i) { return img::canShift(from, i, dx, dy); }))) {
        if (error) *error = tr("Les copies sortiraient des coordonnées possibles dans ce document.");
        return false;
    }
    // Des plans de travail dupliqués seuls par la boîte ont leur place à côté de ce que montre ce document ; un glisser, ou
    // d'autres calques avec eux, gardent la place d'avant (PhotoCraft #28103)
    std::optional<std::vector<std::pair<int, int>>> shifts;
    if (artboard && !boards.empty() && boards.size() == blocks.size()) {
        shifts = img::duplicatedBoardShifts(doc_, boards);
        if (!shifts) {
            if (error) *error = tr("Ce document n'a pas la place de recevoir les plans de travail copiés.");
            return false;
        }
    }
    const QSize before = docRect().size();
    const QString step = landing && !landing->step.isEmpty() ? landing->step : tr("Dupliquer le calque");
    std::optional<img::Document> undone;
    if (shifts) undone = doc_;
    // Les styles de texte que nomment les copies viennent avec elles ; ceux de ce document gardent leur définition
    const img::TextStyles styles = img::usedTextStyles(from.textStyles, copies);
    const bool numbered = std::ranges::any_of(copies, [next = nextLayerName().toStdString()](const img::Layer& l) { return l.name == next; });
    int into = board >= 0 && !onBoard ? board : -1;
    // Collés avec un plan de travail actif, en haut de ce plan, sauf verrouillé ; ceux que leur place met dehors en sortent plus bas
    if (landing && board < 0 && boards.empty() && doc_.hasActive())
        if (const img::Layer& l = doc_.layer(doc_.active()); l.artboard && !(l.locks & (img::LockTransparency | img::LockPixels | img::LockPosition | img::LockAll))) into = doc_.active();
    if (!doc_.insertLayers(std::move(copies), into)) return false;
    if (numbered) ++layerCounter_;
    if (artboard) doc_.releaseAbove(doc_.active()); // la boîte, pas un glisser
    if (landing && !landing->step.isEmpty() && doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    if (const img::TextStyles was = doc_.textStyles; img::addMissingTextStyles(doc_.textStyles, styles), !(doc_.textStyles == was)) emit textStylesChanged(was);
    // Ce qui tomberait hors du canevas est centré sur lui (PhotoCraft)
    if (shifts) {
        const std::vector<int> placed = doc_.selectedBlocks();
        for (size_t k = 0; k < placed.size() && k < shifts->size(); ++k) img::moveArtboard(doc_, placed[k], (*shifts)[k].first, (*shifts)[k].second);
    } else if (dx || dy) {
        // Un masque délié vient avec la copie, à la même distance d'elle, et reste délié (PhotoCraft #9684, #27089)
        for (const int i : doc_.selectedBlocks()) {
            doc_.moveLayerBy(i, dx, dy);
            for (int k = doc_.subtreeStart(i); k <= i; ++k) {
                img::Layer& l = doc_.layer(k);
                if (l.mask)
                    l.mask->each([&](img::LayerMask& m) {
                        if (!m.linked) m.x += dx, m.y += dy;
                    });
                if (l.vmask && !l.vmask->linked) img::translateVectorMask(*l.vmask, dx, dy);
            }
        }
    }
    // Collés hors du plan de travail du calque actif, ils en sortent (PhotoCraft #22471)
    if (landing && board < 0 && boards.empty()) img::settleContents(doc_, doc_.selectedBlocks());
    // Un plan copié hors de la zone de travail l'agrandit : par zones de travail entières depuis la boîte, au plus juste
    // après un glisser
    if (!boards.empty()) {
        const auto [sx, sy] = artboard ? img::fitCanvasToDuplicatedBoards(doc_) : img::fitCanvasToArtboards(doc_);
        if (undone) {
            const img::Rect canvas = doc_.bounds();
            const std::vector<int> placed = doc_.selectedBlocks();
            if (!std::ranges::all_of(placed, [&](int i) { return doc_.layer(i).artboard->rect.intersected(canvas) == doc_.layer(i).artboard->rect; })) {
                doc_ = std::move(*undone);
                if (error) *error = tr("La zone de travail de ce document ne peut pas assez grandir pour contenir les plans de travail copiés.");
                return false;
            }
        }
        if (sx || sy) mapSamplers([&](QPoint p) { return p + QPoint(sx, sy); });
        editingMask_ = false;
        geometryChanged(before, step);
        return true;
    }
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(step);
    return true;
}

void Session::setLayerColor(int color)
{
    bool changed = false;
    for (int i : doc_.selectedLayers())
        if (doc_.layer(i).color != color) {
            doc_.layer(i).color = static_cast<uint8_t>(color);
            changed = true;
        }
    if (!changed) return;
    emit layersChanged();
    commit(tr("Propriétés du calque"));
}

void Session::amendLayerColor(int color)
{
    img::Layer* l = doc_.activeLayer();
    if (!l || color == l->color) return;
    l->color = static_cast<uint8_t>(color);
    history_.amend(doc_);
    emit layersChanged();
}

void Session::amendClipping(int i)
{
    if (!doc_.setClipped(i, true)) return;
    history_.amend(doc_);
    refreshLinks();
    emit pixelsChanged(docRect());
    emit layersChanged();
}

void Session::newLayer(const QString& name, int color, img::BlendMode mode, int opacity, bool clip, std::optional<img::Rgba8> neutral)
{
    // Le nom proposé par la boîte consomme son numéro, comme un nouveau calque ordinaire
    if (name.isEmpty() || name == nextLayerName()) ++layerCounter_;
    anchorNewLayer();
    const img::Layer* anchor = doc_.activeLayer();
    const bool loose = anchor && anchor->depth == 0 && !anchor->group && !anchor->background;
    const int at = doc_.addLayer(name.isEmpty() ? tr("Calque %1").arg(layerCounter_).toStdString() : name.toStdString());
    img::Layer& l = doc_.layer(at);
    l.color = static_cast<uint8_t>(color);
    l.blend = mode;
    l.opacity = static_cast<uint8_t>(std::lround(std::clamp(opacity, 0, 100) * 2.55));
    if (clip && at > 0) l.clipped = true;
    if (neutral) {
        img::FillOptions how;
        // En CMJN 8 bits, les encres du neutre annoncé, les mêmes sur les quatre plaques : converti par le profil, il teinterait
        // l'image (PhotoCraft #17368)
        if (doc_.color.format.mode == img::ColorMode::Cmyk && doc_.color.format.sample == img::SampleType::U8) {
            how.exact.emplace();
            how.exact->fill(1 - static_cast<float>(neutral->r) / 255);
        }
        img::fillColor(l, doc_.bounds(), *neutral, img::Mask(), how);
    }
    if (neutral && loose) img::nestFilled(doc_, at, doc_.bounds());
    emit layersChanged();
    if (neutral) emit pixelsChanged(docRect());
    commit(tr("Nouveau calque"));
}

namespace {
// Les plaques CMJN ou Lab choisies seules : chacune tirée à ses propres bouts (Ton), ou toutes à leurs bouts communs
// (Contraste). Les encres comptent en lumière du papier, comme dans Niveaux
img::Adjustment autoPlates(const img::Plane& plane, const img::DocumentColor& color, img::Rect area, uint8_t targets, bool common)
{
    using Space = img::Adjustment::ToneSpace;
    const bool ink = color.format.mode == img::ColorMode::Cmyk;
    const int stride = color.format.channels(), colors = std::min(color.format.colors(), 4);
    std::array<std::array<int, 256>, 4> hist{};
    std::array<int, 256> all{};
    std::vector<float> row(static_cast<size_t>(std::max(area.w, 0)) * static_cast<size_t>(stride));
    const int step = std::max(1, static_cast<int>(static_cast<int64_t>(area.w) * area.h / 4'000'000));
    for (int y = area.y; y < area.bottom(); y += step) {
        img::readNative(plane.pixels, color, {area.x - plane.x, y - plane.y, area.w, 1}, row.data());
        for (int x = 0; x < area.w; ++x) {
            const float* px = &row[static_cast<size_t>(x) * static_cast<size_t>(stride)];
            if (px[stride - 1] <= 0) continue;
            for (int k = 0; k < colors; ++k) {
                if (!(targets >> k & 1)) continue;
                const auto level = static_cast<size_t>(std::lround(255 * std::clamp(ink ? 1 - px[k] : px[k], 0.f, 1.f)));
                ++hist[static_cast<size_t>(k)][level];
                ++all[level];
            }
        }
    }
    img::Adjustment adj{.kind = img::Adjustment::Kind::Levels};
    adj.toneSpace = ink ? Space::Cmyk : Space::Lab;
    for (int k = 0; k < colors; ++k)
        if (targets >> k & 1)
            (k == 3 ? adj.levelsBlack : adj.levelsChannels[static_cast<size_t>(k)]) =
                img::autoLevelsChannel({}, common ? all : hist[static_cast<size_t>(k)]);
    return adj;
}
} // namespace

// Ton et Contraste automatiques prennent un masque, une couche ou les couches de couleur choisies, et n'en changent pas
// d'autres ; Couleur automatique a besoin du composite. Le masque d'un groupe, d'un réglage ou d'un texte les grise :
// ces calques n'ont pas de pixels (PhotoCraft #30420)
// Sur un objet dynamique incorporé, la correction devient un filtre dynamique : le contenu reste intact et tout nouveau rendu
// la refait. D'autres filtres la refusent (PhotoCraft #30443)
bool Session::autoAdjustsSmart() const
{
    const img::Layer* l = doc_.activeLayer();
    return smartFilterTarget() && !l->pixelsLocked() && !l->smart->linked() && !isTransforming() && !capturing_ && !allInks() && allColorsTargeted() &&
           std::ranges::all_of(l->smart->filters, [](const img::SmartFilter& f) {
               return f.command == "image.autoTone" || f.command == "image.autoContrast" || f.command == "image.adjustments.levels";
           });
}

bool Session::canAutoAdjust(img::AutoLevels kind) const
{
    // Toutes les encres ensemble : chacune s'étire à son tour ; la couleur ne se règle pas (PhotoCraft #30437)
    if (allInks() && !inkPass_) return kind != img::AutoLevels::Color && !isTransforming();
    if ((!canAdjust() && !autoAdjustsSmart()) || editingFilterMask()) return false;
    if (kind == img::AutoLevels::Color && (grayTarget() || !allColorsTargeted() || doc_.color.format.mode != img::ColorMode::Rgb)) return false; // RVB seul (PhotoCraft #30440)
    if (alphaTarget() >= 0) return true;
    const img::Layer* l = doc_.activeLayer();
    // Sur les pixels : un seul calque, visible, et jamais en Bitmap (PhotoCraft #30439)
    if (!editingMask()) return l && l->visible && doc_.selectedLayers().size() <= 1 && doc_.color.format.mode != img::ColorMode::Bitmap;
    return l && !l->group && l->hasPixels() && !l->text && !l->smart;
}

bool Session::autoAdjust(img::AutoLevels kind)
{
    if (allInks() && !inkPass_) return canAutoAdjust(kind) && eachInk([&] { return autoAdjust(kind); }); // chacune la sienne (PhotoCraft #30437)
    const img::Plane* target = paintTarget();
    if (!target || !canAutoAdjust(kind) || filterMaskKept()) return false;
    img::Rect area = doc_.hasSelection() ? doc_.selection().bounds() : doc_.bounds();
    area = area.intersected(doc_.bounds());
    const uint8_t colors = grayTarget() || allColorsTargeted() ? kAllColors : colorTarget();
    img::Adjustment adj;
    const auto& stored = target->pixels.color();
    if (colors != kAllColors && stored && (stored->format.mode == img::ColorMode::Cmyk || stored->format.mode == img::ColorMode::Lab)) {
        adj = autoPlates(*target, *stored, area, colors, kind == img::AutoLevels::Contrast);
    } else {
        img::ChannelHistograms h = img::layerHistograms(*target, area);
        for (size_t c = 0; c < h.size(); ++c)
            if (!(colors >> c & 1)) h[c] = {};
        // Une encre unie n'a rien à étirer
        if (doc_.color.format.mode == img::ColorMode::Multichannel && std::ranges::count_if(h[0], [](auto n) { return n > 0; }) < 2) return false;
        adj = img::autoLevels(h, grayTarget() ? img::AutoOptions{.algorithm = kind} : savedAutoOptions(kind));
    }
    const QString label = kind == img::AutoLevels::Tone ? tr("Ton automatique") : kind == img::AutoLevels::Contrast ? tr("Contraste automatique") : tr("Couleur automatique");
    if (autoAdjustsSmart()) {
        img::SmartFilter f;
        f.name = label.toStdString();
        // Aux réglages d'origine et sur tout l'objet, il se mesure de nouveau à chaque rendu, comme celui d'un PSD ; sinon, les
        // niveaux mesurés maintenant
        const bool again = kind != img::AutoLevels::Color && !doc_.hasSelection() && img::encodeAdjustment(adj) == img::encodeAdjustment(img::autoLevels(*target, area, kind));
        f.command = !again ? "image.adjustments.levels" : kind == img::AutoLevels::Tone ? "image.autoTone" : "image.autoContrast";
        if (!again) f.values = {"-", img::smartAdjustmentValue(adj)};
        f.fn = img::recordedAdjustmentFilter(f);
        return editSmartFilters(doc_.active(), label, [f, selection = doc_.selection()](img::SmartObject& sm) {
            if (sm.filters.empty() && !sm.filterMask) sm.filterMask = selection.empty() ? img::LayerMask(255) : img::maskFromSelection(selection, true);
            sm.filters.push_back(f);
        });
    }
    return adjust(adj, label);
}

bool Session::canMatte() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && !isTransforming() && l->hasPixels() && !l->group && !l->background && !editingMask() && alphaTarget() < 0 && !targetLocked();
}

// Elle part du masque de fusion : sans lui, ou désactivé, elle n'a rien à lire (PhotoCraft #27198)
bool Session::canDecontaminate() const
{
    return canMatte() && doc_.activeLayer()->mask && doc_.activeLayer()->mask->enabled;
}

// L'arrière-plan parmi les calques choisis refuse aussi, quel que soit le calque actif (PhotoCraft #30604)
bool Session::canRemoveMatte() const
{
    return canMatte() && std::ranges::none_of(doc_.selectedLayers(), [this](int i) { return doc_.layer(i).background; });
}

bool Session::removeMatte(bool white)
{
    if (!canRemoveMatte()) return false;
    return painted(img::removeMatte(*doc_.activeLayer(), white ? img::Matte::White : img::Matte::Black, doc_.selection()),
                   white ? tr("Retirer le cache blanc") : tr("Retirer le cache noir"), img::History::Change::Other);
}

bool Session::defringe(int width)
{
    if (!canMatte()) return false;
    return painted(img::defringe(*doc_.activeLayer(), width, doc_.selection()), tr("Supprimer la frange"), img::History::Change::Other);
}

bool Session::canTrap() const
{
    const img::Layer* l = doc_.activeLayer();
    // 8 bits seulement : un document CMJN, ou un Multicouche fait depuis le CMJN (PhotoCraft #26679)
    if (doc_.color.format.sample != img::SampleType::U8 || isTransforming()) return false;
    if (doc_.color.format.mode == img::ColorMode::Multichannel) return img::hasProcessInks(doc_);
    return doc_.color.format.mode == img::ColorMode::Cmyk && l && l->hasPixels() && !l->group &&
           !editingMask() && alphaTarget() < 0 && !targetLocked() && (doc_.layerCount() > 1 || l->visible); // seul calque, masqué : PhotoCraft #26678
}

bool Session::trap(int width)
{
    if (!canTrap() || width < 1) return false;
    if (doc_.color.format.mode == img::ColorMode::Multichannel) {
        if (img::trapChannels(doc_, width).empty()) return false;
        commit(tr("Recouvrement"));
        emit pixelsChanged(docRect());
        return true;
    }
    const img::Rect changed = img::trap(*doc_.activeLayer(), doc_.bounds(), width);
    if (changed.empty()) return false;
    return painted(changed, tr("Recouvrement"), img::History::Change::Other);
}

bool Session::canStroke() const
{
    const img::Layer* l = doc_.activeLayer();
    // Un calque de pixels vide ouvre la boîte ; OK dit alors qu'il n'y a rien à entourer (nothingToStroke)
    return l && !isTransforming() && (doc_.hasSelection() || (l->hasPixels() && (!grayTarget() || !l->pixels.bounds().empty())));
}

bool Session::nothingToStroke() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && !doc_.hasSelection() && !grayTarget() && l->hasPixels() && l->pixels.bounds().empty();
}

bool Session::stroke(int width, int location, const img::ToolColor& color, const img::FillOptions& options)
{
    img::Plane* target = paintTarget();
    if (!target || targetLocked() || !canStroke() || nothingToStroke() || refusedBeforeClip()) return false;
    const img::Mask edge = doc_.hasSelection() ? doc_.selection() : img::selectionFromLayer(*doc_.activeLayer(), doc_.width(), doc_.height());
    const img::Mask band = img::strokeBand(edge, width, location, !doc_.hasSelection());
    img::FillOptions o = options;
    o.fillRule = true;
    if (grayTarget()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    return painted(fillTarget(*target, color, band, o), tr("Contour"));
}

// L'historique identifie la nature de l'opération. Son nom, traduit ou choisi par l'utilisateur,
// ne suffit pas à reconnaître une peinture, une atténuation ou un changement de visibilité.
std::optional<Session::FadeSource> Session::fadeSource() const
{
    using Change = img::History::Change;
    if (isTransforming() || fadeBlocked_ || editingFilterMask()) return std::nullopt;
    int i = history_.index();
    const int channel = alphaTarget();
    const img::Layer* active = doc_.activeLayer();
    // En mode non linéaire, la ligne précédente peut appartenir à un autre essai.
    if (history_.change(i) == Change::Fade) i = history_.origin(i);
    while (history_.change(i) == Change::Visibility) {
        // L'œil d'un autre calque ne coupe pas Atténuer (#13805).
        if (channel >= 0 || !active) return std::nullopt;
        i = history_.origin(i);
        const auto* old = history_.layerAt(i, active->uid);
        if (!old || old->visible != active->visible) return std::nullopt;
    }
    const int before = history_.origin(i);
    if (before < 0 || history_.change(i) != Change::PixelEdit || history_.widthAt(before) != history_.widthAt(i) ||
        history_.heightAt(before) != history_.heightAt(i)) return std::nullopt;
    const auto changed = [](const img::Plane& a, const img::Plane& b) {
        return a.x != b.x || a.y != b.y || a.pixels.fillValue() != b.pixels.fillValue() || !a.pixels.sameTiles(b.pixels);
    };
    if (channel >= 0) {
        const auto *was = history_.channelsAt(before), *now = history_.channelsAt(i);
        const auto k = static_cast<size_t>(channel);
        if (!was || !now || was->size() != now->size() || k >= now->size()) return std::nullopt;
        const auto &a = (*was)[k], &b = (*now)[k];
        if (a.quickMask != b.quickMask || !changed(a.plane, b.plane)) return std::nullopt;
        return FadeSource{i, &a.plane, &b.plane};
    }
    if (!active) return std::nullopt;
    const auto *was = history_.layersAt(before), *now = history_.layersAt(i);
    if (!was || !now || was->size() != now->size()) return std::nullopt;
    std::optional<FadeSource> source;
    for (size_t k = 0; k < now->size(); ++k) {
        const auto &a = (*was)[k], &b = (*now)[k];
        if (a.uid != b.uid || a.mask.has_value() != b.mask.has_value()) return std::nullopt;
        // Un seul des masques composés peut avoir changé, celui qui est choisi
        if (a.mask && a.mask->count() != b.mask->count()) return std::nullopt;
        int which = -1, touched = 0;
        for (int m = 0; a.mask && m < a.mask->count(); ++m)
            if (changed(a.mask->at(m), b.mask->at(m))) which = m, ++touched;
        const bool pixels = changed(a, b), mask = touched > 0;
        if (!pixels && !mask) continue;
        if (b.uid != active->uid || (pixels && mask) || mask != editingMask() || (mask && (touched > 1 || which != doc_.chosenMaskIndex()))) return std::nullopt;
        if (mask) source = FadeSource{i, &a.mask->at(which), &b.mask->at(which)};
        else if (active->hasPixels() && !active->smart && !active->text) source = FadeSource{i, &a, &b};
    }
    return source;
}

std::optional<QString> Session::fadeable() const
{
    if (auto source = fadeSource()) return QString::fromStdString(history_.label(source->step));
    return std::nullopt;
}

void Session::fadePreview(int opacityPercent, img::BlendMode mode)
{
    const auto source = fadeSource();
    if (!source) return;
    auto* out = paintTarget();
    if (!out) return;
    if (!history_.load(*source->before) || !history_.load(*source->after)) {
        reportUnreadable();
        return;
    }
    const float k = static_cast<float>(std::clamp(opacityPercent, 0, 100)) / 100.f;
    const auto r = grayTarget() ? img::fadeCoverage(*out, *source->before, *source->after, doc_.bounds(), doc_.color.format.sample,
                                                    k, mode, doc_.selection())
                                : img::fadePixels(*out, *source->before, *source->after, static_cast<uint8_t>(std::lround(255 * k)), mode, doc_.selection());
    emit pixelsChanged(grayTarget() ? docRect() : toQRect(r));
}

void Session::endFade(bool keep)
{
    const auto label = fadeable();
    if (!label) return;
    if (!keep) {
        revert();
        return;
    }
    // Une deuxième atténuation remplace la première, pour toute cible (#13804).
    if (history_.change(history_.index()) == img::History::Change::Fade) amendLast();
    else commit(tr("Atténuer %1").arg(*label), img::History::Change::Fade);
    emit layersChanged();
}

bool Session::duplicateForMove()
{
    if (!duplicateRefusal().isEmpty() || !doc_.duplicateSelected(copySuffix(), true)) return false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    return true;
}

void Session::noteStep(const QString& label)
{
    const bool was = isModified();
    commit(label);
    if (!was) setModified(false);
}

void Session::arrangeLayers(int delta, const QString& label)
{
    if (!doc_.arrange(delta)) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
}

void Session::moveLayerBlock(int i, int at, int depth)
{
    if (doc_.moveSubtree(i, at, depth) < 0) {
        emit layersChanged(); // la liste du panneau a peut-être bougé : elle se remet d'accord
        return;
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ordre des calques"));
}

// L’aperçu et le dépôt passent par le même déplacement. Une copie de travail partage les tuiles
// et permet de refuser un dépôt après duplication sans modifier la sélection ni la pile de départ.
static std::unique_ptr<img::Document> reordered(const img::Document& source, int layer, int ref, bool into, int depth, bool copy)
{
    if (layer >= source.layerCount() || ref >= source.layerCount() || (into && ref < 0)) return {};
    auto result = std::make_unique<img::Document>(source);
    auto& doc = *result;
    if (layer >= 0 && !doc.isSelected(layer)) {
        doc.setActive(layer);
        doc.maskView = 0;
    }
    // Un cadre n'a que son image : on la lui donne par fillFrame()
    if (const int holder = into ? ref : ref >= 0 ? doc.parentOf(ref) : -1; holder >= 0 && doc.layer(holder).frame && depth > doc.depth(holder)) return {};
    int at = ref + (into ? 0 : 1);
    // Le bord du dernier enfant peut encore viser l’intérieur du groupe déplacé.
    for (int top : doc.selectedBlocks()) {
        if (!doc.isGroup(top)) continue;
        const int first = doc.subtreeStart(top);
        if (at <= top && (at > first || (at == first && depth > doc.depth(top)))) return {};
    }
    // D'un plan de travail à un autre, un calque garde sa place dans le plan, si sa position n'est verrouillée ni avant (sauf
    // une copie) ni après (PhotoCraft #10489)
    struct Origin {
        uint64_t uid = 0;
        std::optional<img::Rect> board;
        bool pinned = false;
    };
    const auto boardOf = [&doc](int i) -> std::optional<img::Rect> {
        const int b = doc.layer(i).artboard ? -1 : img::artboardOf(doc, i);
        return b < 0 ? std::nullopt : std::optional(doc.layer(b).artboard->rect);
    };
    const auto pinned = [&doc](int i) {
        for (int k = i; k >= 0; k = doc.parentOf(k))
            if (doc.layer(k).allLocks() & (img::LockPosition | img::LockAll)) return true;
        return false;
    };
    std::vector<Origin> origins;
    for (const int i : doc.selectedBlocks()) origins.push_back({doc.layer(i).uid, boardOf(i), !copy && pinned(i)});
    if (copy) {
        const uint64_t refUid = ref >= 0 ? doc.layer(ref).uid : 0;
        if (!doc.duplicateSelected(Session::copySuffix())) return {};
        if (refUid)
            for (int k = 0; k < doc.layerCount(); ++k)
                if (doc.layer(k).uid == refUid) {
                    at = into ? k : k + 1;
                    break;
                }
        // La duplication place déjà les copies juste au-dessus des originaux.
        const auto blocks = doc.selectedBlocks();
        if (blocks.size() == origins.size())
            for (size_t k = 0; k < blocks.size(); ++k) origins[k].uid = doc.layer(blocks[k]).uid;
        bool together = !blocks.empty(); // des copies de plusieurs groupes sont restées chacune dans le sien
        for (size_t k = 1; k < blocks.size(); ++k) together = together && doc.subtreeStart(blocks[k]) == blocks[k - 1] + 1;
        if (together && at == doc.subtreeStart(blocks.front()) && depth == doc.depth(blocks.front())) return result;
    }
    if (!doc.moveBlocks(doc.selectedBlocks(), at, depth)) return {};
    for (const Origin& o : origins) {
        const int i = doc.indexOfUid(o.uid);
        const auto to = i < 0 || !o.board ? std::nullopt : boardOf(i);
        if (to && !o.pinned && !pinned(i) && (to->x != o.board->x || to->y != o.board->y)) doc.moveLayerBy(i, to->x - o.board->x, to->y - o.board->y);
    }
    return result;
}

void Session::previewLayerDrop(int layer, int ref, bool into, int depth, bool copy)
{
    const LayerDrop target{layer, ref, depth, into, copy};
    if (dropTarget_ == target) return;
    dropTarget_ = target;
    const bool shown = dropPreview_ != nullptr;
    dropPreview_ = reordered(doc_, layer, ref, into, depth, copy);
    if (shown || dropPreview_) emit layerDropChanged();
}

void Session::clearLayerDrop()
{
    dropTarget_.reset();
    if (!dropPreview_) return;
    dropPreview_.reset();
    emit layerDropChanged();
}

bool Session::moveSelectedBlocks(int ref, bool into, int depth, bool copy)
{
    clearLayerDrop();
    auto moved = reordered(doc_, -1, ref, into, depth, copy);
    if (!moved) {
        emit layersChanged(); // la liste du panneau se remet d'accord
        return false;
    }
    doc_ = std::move(*moved);
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(copy ? tr("Dupliquer le calque") : tr("Ordre des calques"));
    return true;
}

bool Session::fillFrame(uint64_t frame, uint64_t content, bool copy, QString* error)
{
    const auto indexOf = [](const img::Document& d, uint64_t uid) {
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).uid == uid) return i;
        return -1;
    };
    const auto refuse = [&](const QString& why) {
        if (error) *error = why;
        return false;
    };
    const int f = indexOf(doc_, frame), c = indexOf(doc_, content);
    if (f < 0 || c < 0 || !doc_.layer(f).frame || img::frameContent(doc_, f) == c) return false;
    const img::Layer& source = doc_.layer(c);
    if (!source.hasPixels() || source.group || source.text || source.shape || source.video)
        return refuse(tr("Un cadre ne prend qu'un calque de pixels ou un objet dynamique."));
    if (img::frameLocked(doc_, f)) return refuse(tr("Le cadre est verrouillé."));
    if (source.positionLocked()) return refuse(tr("Impossible de déplacer le calque : sa position est verrouillée."));
    img::Document d = doc_;
    for (int i = 0; i < d.layerCount(); ++i) d.layer(i).selected = false;
    d.setActive(c);
    if (!source.smart && !img::convertToSmartObject(d)) return refuse(tr("Le calque est vide."));
    img::Layer child = d.layer(d.activeOrNone());
    child.clipped = false;
    std::vector<img::Layer> layers = (copy ? doc_ : d).layers();
    if (!copy) std::erase_if(layers, [&](const img::Layer& l) { return l.uid == child.uid; });
    child.uid = copy ? img::newLayerUid() : content; // la conversion en avait donné un autre
    d.restore(std::move(layers), 0, doc_.selection());
    img::putInFrame(d, indexOf(d, frame), std::move(child));
    doc_ = std::move(d);
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Remplacer le contenu du cadre"));
    return true;
}

void Session::mergeDown()
{
    QString label = tr("Fusionner avec le calque inférieur");
    if (doc_.selectedBlocks().size() > 1) {
        // Plusieurs calques : rassemblés dans un groupe isolé, puis fusionnés ; le résultat prend le nom du plus haut
        const std::string top = doc_.layer(doc_.selectedBlocks().back()).name;
        const std::vector<img::Layer> before = doc_.layers();
        const int active = doc_.active();
        // Des calques simples et visibles : le résultat reste le calque du haut, que la Forme d'historique et Remplir ›
        // Historique retrouvent dans les états d'avant (PhotoCraft #17802)
        const std::vector<int> chosen = doc_.selectedLayers();
        const bool keeps = std::ranges::all_of(chosen, [this](int k) {
            const img::Layer& l = doc_.layer(k);
            return !l.group && !l.clipped && !l.background && doc_.shown(k);
        });
        const uint64_t topUid = doc_.layer(doc_.selectedBlocks().back()).uid;
        const int g = doc_.groupSelected(top);
        if (g < 0) return;
        doc_.layer(g).blend = img::BlendMode::Normal;
        if (!doc_.mergeDown(g)) {
            doc_.restore(before, active);
            return;
        }
        if (keeps && doc_.hasActive()) doc_.activeLayer()->uid = topUid;
        label = tr("Fusionner les calques");
    } else if (activeIsGroup()) {
        if (!doc_.mergeDown(doc_.active())) return;
        label = tr("Fusionner le groupe");
    } else if (doc_.canMergeClipping(doc_.active())) {
        if (!doc_.mergeClipping(doc_.active())) return;
        label = tr("Fusionner le masque d'écrêtage");
    } else if (doc_.mergeDownRefused(doc_.active())) {
        return;
    } else if (!doc_.mergeDown(doc_.active())) {
        return;
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
}

// ---------------------------------------------------------------- groupes

// Un de plus que le plus haut « Groupe N » du document, calques et groupes imbriqués compris (PhotoCraft #25801)
QString Session::nextGroupName() const
{
    const QString prefix = tr("Groupe %1").arg(QString());
    int highest = 0;
    for (const img::Layer& l : doc_.layers()) {
        const QString name = QString::fromStdString(l.name);
        if (!name.startsWith(prefix)) continue;
        const QString number = name.mid(prefix.size());
        const int n = number.toInt();
        if (n > highest && n < std::numeric_limits<int>::max() && number == QString::number(n)) highest = n; // ni « 05 » ni « +6 »
    }
    return tr("Groupe %1").arg(highest + 1);
}

void Session::newGroup(const QString& name, img::BlendMode mode, int opacity, bool below)
{
    beforeTargetChange();
    const int g = doc_.addGroup(name.toStdString(), below);
    doc_.layer(g).blend = mode;
    doc_.layer(g).opacity = static_cast<uint8_t>(std::clamp(opacity, 0, 100) * 255 / 100);
    emit layersChanged();
    if (mode != img::BlendMode::PassThrough || opacity < 100) emit pixelsChanged(docRect());
    commit(tr("Nouveau groupe"));
}

// Associer les calques demande un autre calque que l'arrière-plan (PhotoCraft #27147)
bool Session::canGroupLayers() const
{
    const std::vector<int> chosen = doc_.selectedLayers();
    return doc_.hasActive() && std::ranges::any_of(chosen, [this](int i) { return !doc_.layer(i).background; });
}

bool Session::groupSelected(const QString& name, img::BlendMode mode, int opacity, bool fromLayers, bool footer)
{
    if (!canGroupLayers()) return false;
    // Groupe d'après des calques refuse l'arrière-plan, même rejoué par un script (PhotoCraft #14709)
    if (fromLayers)
        for (const int i : doc_.selectedLayers())
            if (doc_.layer(i).background) return false;
    beforeTargetChange();
    const bool single = doc_.selectedBlocks().size() == 1;
    const int g = doc_.groupSelected(name.toStdString(), fromLayers);
    if (g < 0) return false;
    doc_.layer(g).expanded = single; // fermé quand il prend plusieurs calques (PhotoCraft)
    doc_.layer(g).blend = mode;
    doc_.layer(g).opacity = static_cast<uint8_t>(std::clamp(opacity, 0, 100) * 255 / 100);
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(fromLayers || footer ? tr("Créer un groupe d'après des calques") : tr("Associer les calques"));
    return true;
}

bool Session::ungroupLayers()
{
    const int i = doc_.active();
    if (!doc_.hasActive()) return false;
    if (activeIsGroup()) {
        if (!doc_.ungroup(i)) return false;
    } else {
        const int parent = doc_.parentOf(i);
        if (parent < 0) return false;
        // Le calque sort du groupe et se place juste au-dessus
        if (doc_.moveSubtree(i, parent, doc_.depth(i) - 1) < 0) return false;
    }
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Dissocier les calques"));
    return true;
}

void Session::setGroupExpanded(int i, bool on, GroupScope scope)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.isGroup(i) || doc_.layer(i).frame) return;
    if (scope != GroupScope::Single) {
        bool changed = false;
        for (int k = 0; k < doc_.layerCount(); ++k) {
            if (scope == GroupScope::Others && k == i) continue;
            auto& layer = doc_.layer(k);
            if (!layer.group || layer.frame || layer.expanded == on) continue;
            layer.expanded = on;
            changed = true;
        }
        if (changed) {
            history_.updateGroupView(doc_);
            emit layersChanged();
        }
        return;
    }
    if (doc_.layer(i).expanded == on) return;
    doc_.layer(i).expanded = on;
    if (!on) {
        // Une sélection à cheval sur le groupe garde les autres calques choisis.
        // La ligne du groupe remplace ses descendants devenus invisibles.
        const int first = doc_.subtreeStart(i);
        const auto inside = [=](int k) { return k >= first && k < i; };
        auto selected = doc_.selectedLayers();
        if (std::erase_if(selected, inside) && std::any_of(selected.begin(), selected.end(), [i](int k) { return k != i; })) {
            if (!doc_.isSelected(i)) selected.push_back(i);
            setLayerSelection(selected, inside(doc_.active()) ? i : doc_.active());
            history_.updateGroupView(doc_);
            return;
        }
    }
    history_.updateGroupView(doc_);
    emit layersChanged();
}

void Session::collapseAllGroups()
{
    const auto open = [](const img::Layer& l) { return l.group && !l.frame && l.expanded; };
    if (std::none_of(doc_.layers().begin(), doc_.layers().end(), open)) return;
    history_.updateGroupView(doc_);
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (open(doc_.layers()[static_cast<size_t>(i)])) doc_.layer(i).expanded = false;
    emit layersChanged();
    commit(tr("Réduire tous les groupes"));
}

bool Session::stampVisible()
{
    beforeTargetChange();
    const int before = doc_.layerCount();
    if (!doc_.stampVisible(nextLayerName().toStdString())) return false;
    if (doc_.layerCount() > before) ++layerCounter_;
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Tampon des calques visibles"));
    return true;
}

bool Session::stampDown(QString* why)
{
    const auto refuse = [&](const QString& reason) {
        if (why) *why = reason;
        return false;
    };
    const std::vector<int> blocks = doc_.selectedBlocks();
    if (blocks.size() > 1 && std::ranges::none_of(blocks, [this](int i) { return doc_.layer(i).visible; })) return refuse(tr("Les calques sélectionnés sont tous masqués."));
    QString label = tr("Estampiller vers le bas");
    if (blocks.size() > 1) {
        beforeTargetChange();
        const QString top = QString::fromStdString(doc_.layer(blocks.back()).name);
        doc_.setActive(img::stampEntries(doc_, blocks, tr("%1 (fusionné)").arg(top).toStdString()));
        editingMask_ = false;
        label = tr("Estampiller les calques");
    } else {
        if (!doc_.hasActive()) return refuse(tr("Impossible d'estampiller : aucun calque n'est sélectionné."));
        switch (doc_.stampDown(doc_.active())) {
        case img::Document::Stamp::Done: break;
        case img::Document::Stamp::NoneBelow: return refuse(tr("Impossible d'estampiller : il n'y a pas de calque en dessous."));
        case img::Document::Stamp::NotPixels: return refuse(tr("Impossible d'estampiller : le calque du dessous n'est pas un calque de pixels."));
        case img::Document::Stamp::Locked: return refuse(tr("Impossible d'estampiller : le calque du dessous est verrouillé."));
        case img::Document::Stamp::Hidden: return refuse(tr("Impossible d'estampiller : le calque est masqué."));
        }
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
    return true;
}

bool Session::showOnly(int i)
{
    if (i < 0 || i >= doc_.layerCount()) return false;
    const auto inside = [&](int k, int block) { return k <= block && k >= doc_.subtreeStart(block); }; // le calque et son contenu
    const auto alone = [&](int block) {
        for (int k = 0; k < doc_.layerCount(); ++k)
            if (inside(block, k) ? !doc_.layer(k).visible : !inside(k, block) && doc_.layer(k).visible) return false;
        return true;
    };
    // L'affichage retenu ne vaut que tant que son calque reste seul
    if (showOnly_) {
        int kept = -1;
        for (int k = 0; k < doc_.layerCount(); ++k)
            if (doc_.layer(k).uid == showOnly_->first) kept = k;
        if (kept < 0 || !alone(kept)) showOnly_.reset();
    }
    const bool solo = !alone(i);
    if (solo) {
        std::vector<std::pair<uint64_t, bool>> before;
        if (showOnly_) before = std::move(showOnly_->second);
        else
            for (const img::Layer& l : doc_.layers()) before.emplace_back(l.uid, l.visible);
        for (int k = 0; k < doc_.layerCount(); ++k)
            if (inside(i, k) || !inside(k, i)) doc_.layer(k).visible = inside(i, k);
        showOnly_ = {doc_.layer(i).uid, std::move(before)};
    } else {
        for (int k = 0; k < doc_.layerCount(); ++k) {
            img::Layer& l = doc_.layer(k);
            if (!showOnly_) l.visible = true;
            else if (const auto was = std::ranges::find(showOnly_->second, l.uid, [](const auto& p) { return p.first; }); was != showOnly_->second.end()) l.visible = was->second;
        }
        showOnly_.reset();
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Visibilité du calque"), img::History::Change::Visibility);
    return true;
}

bool Session::mergeVisible()
{
    if (doc_.mergedVisible()) { // le calque reste tel quel, un réglage ou un texte compris ; l'étape seule s'ajoute
        commit(tr("Fusionner les calques visibles"));
        return true;
    }
    if (!doc_.mergeVisible()) return false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Fusionner les calques visibles"));
    return true;
}

void Session::flatten()
{
    // Un calque seul s'aplatit aussi : sa transparence devient blanche, son masque et ses effets se fondent (PhotoCraft #1238)
    if (doc_.layers().empty() || (doc_.layerCount() == 1 && doc_.layer(0).background)) return;
    // La tranche d'un calque affiché reste, sans calque à suivre ; celle d'un calque masqué part avec lui (PhotoCraft #30833)
    const auto shown = [this](int i) {
        for (; i >= 0; i = doc_.parentOf(i))
            if (!doc_.layer(i).visible) return false;
        return true;
    };
    std::erase_if(doc_.slices, [&](img::Slice& s) {
        if (s.origin != img::Slice::Origin::Layer) return false;
        const auto at = std::ranges::find(doc_.layers(), s.layerUid, &img::Layer::uid);
        if (at == doc_.layers().end() || s.rect.empty() || !shown(static_cast<int>(at - doc_.layers().begin()))) return true;
        s.origin = img::Slice::Origin::User;
        s.layerUid = 0;
        return false;
    });
    doc_.flatten(tr("Arrière-plan").toStdString());
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Aplatir l'image"));
}

void Session::setLayerVisible(int i, bool visible)
{
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).visible == visible) return;
    if (!visible && img::isIndexLayer(doc_, i)) return emit layersChanged(); // le calque d'index ne se masque pas (PhotoCraft #20026) : son œil revient
    doc_.layer(i).visible = visible;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commitUnderBox(tr("Visibilité du calque"), img::History::Change::Visibility);
}

void Session::setLayerBlend(int i, img::BlendMode mode)
{
    if (i >= 0 && i < doc_.layerCount() && (doc_.layer(i).allLocks() & img::LockAll)) return; // « Tout verrouiller »
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).blend == mode) return;
    unlockBackground(doc_.layer(i)); // l'arrière-plan reste en Normal : il devient « Calque 0 » (PhotoCraft)
    doc_.layer(i).blend = mode;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Mode de fusion"));
}

void Session::renameLayer(int i, const QString& name, bool commitNow)
{
    if (i < 0 || i >= doc_.layerCount()) return;
    if (name.trimmed().isEmpty()) { // des espaces seuls ne font pas un nom, ceux du bord restent (PhotoCraft #2459)
        if (!name.isEmpty()) emit layersChanged(); // la ligne reprend l'ancien
        return;
    }
    if (doc_.layer(i).name == name.toStdString()) return;
    doc_.layer(i).name = name.toStdString();
    noteTypedName(doc_.layer(i));
    emit layersChanged();
    if (commitNow) commit(tr("Renommer le calque"));
}

void Session::renameSelectedLayers(const QString& name, bool number, int start, int digits)
{
    const std::vector<int> selected = doc_.selectedLayers();
    if (selected.empty() || name.trimmed().isEmpty()) return;
    // Du haut vers le bas, un groupe avant ses calques, comme les montre le panneau
    qint64 n = start;
    for (size_t k = selected.size(); k-- > 0; ++n)
        doc_.layer(selected[k]).name = (number ? name + QLatin1Char(' ') + QString::number(n).rightJustified(digits, QLatin1Char('0')) : name).toStdString();
    for (int i : selected) noteTypedName(doc_.layer(i));
    emit layersChanged();
    commit(tr("Renommer le calque"));
}

void Session::setLayerOpacity(int i, int percent)
{
    if (i >= 0 && i < doc_.layerCount() && (doc_.layer(i).allLocks() & img::LockAll)) return; // « Tout verrouiller »
    if (i < 0 || i >= doc_.layerCount()) return;
    const auto v = static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
    if (doc_.layer(i).opacity == v) return;
    // L'arrière-plan reste opaque : il devient « Calque 0 » (PhotoCraft)
    if (doc_.layer(i).background) {
        unlockBackground(doc_.layer(i));
        emit layersChanged();
    }
    doc_.layer(i).opacity = v;
    emit pixelsChanged(docRect());
}

bool Session::canStyle(int i) const
{
    if (i < 0 || i >= doc_.layerCount()) return false;
    return !doc_.layer(i).adjustment;
}

bool Session::effectsLocked(int i) const { return i >= 0 && i < doc_.layerCount() && (doc_.layer(i).locks & img::LockAll); }

void Session::setStyleState(int i, std::optional<img::LayerStyle> style, img::BlendMode blend, int opacity, int fill, img::GlobalLight light,
                            std::optional<img::AdvancedBlending> advanced, const img::Layer* original)
{
    if (!canStyle(i)) return;
    img::Layer& l = doc_.layer(i);
    // Pendant l'aperçu, déplacer un curseur d'effet ne change que le rendu. Ne pas
    // reconstruire les panneaux Calques et Propriétés si leurs lignes restent identiques.
    const auto properties = [&l] { return std::tuple{l.background, l.blend, l.opacity, l.fillOpacity, l.advanced}; };
    const auto before = properties();
    const bool sameEffects = original && l.style && style && l.style->enabled == style->enabled &&
        std::ranges::equal(l.style->items, style->items, [](const img::Effect& a, const img::Effect& b) {
            return a.kind == b.kind && a.enabled == b.enabled;
        });
    // Chaque aperçu repart de l'arrière-plan d'origine, y compris si un aperçu précédent l'a déverrouillé.
    if (original && original->background) {
        l.background = true;
        l.name = original->name;
        l.blend = original->blend;
        l.opacity = original->opacity;
        l.fillOpacity = original->fillOpacity;
        l.advanced = original->advanced;
    }
    const bool styled = style && !style->items.empty();
    if (styled && (!l.style || l.style->items.empty())) emit firstLayerEffect(l.uid);
    if (l.background && (styled || blend != img::BlendMode::Normal || opacity < 100 || fill < 100 || (advanced && !advanced->isDefault())))
        unlockBackground(l); // l'arrière-plan devient « Calque 0 » (Photoshop)
    if (!styled && l.style && !l.style->items.empty()) img::dropPsdStyle(l);
    l.style = styled ? std::make_shared<const img::LayerStyle>(std::move(*style)) : nullptr;
    if (!l.background) {
        l.blend = blend;
        // Les pourcentages des champs ne permettent pas de reconstituer les 256 valeurs du fichier.
        const auto level = [](int percent, int old) {
            if (old >= 0 && (old * 100 + 127) / 255 == percent) return static_cast<uint8_t>(old);
            return static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
        };
        l.opacity = level(opacity, original ? original->opacity : -1);
        if (const uint8_t v = level(fill, original ? original->fillOpacity : -1); !l.group) {
            l.fillOpacity = v;
            l.noFill = original && original->noFill && v == original->fillOpacity;
        }
        if (advanced) l.advanced = *advanced;
    }
    doc_.light = light;
    const bool refreshLayers = !sameEffects || properties() != before;
    emit pixelsChanged(docRect());
    if (refreshLayers) emit layersChanged();
}

bool Session::setLayerStyle(int i, std::optional<img::LayerStyle> style, const QString& label)
{
    if (!canStyle(i)) return false;
    const img::Layer was = doc_.layer(i); // les opacités gardent leur valeur exacte
    setStyleState(i, std::move(style), was.blend, (was.opacity * 100 + 127) / 255, (was.fillOpacity * 100 + 127) / 255, doc_.light, std::nullopt, &was);
    if (!label.isEmpty()) commit(label);
    return true;
}

bool Session::clearLayerStyles(const std::vector<int>& layers)
{
    bool any = false;
    for (const int i : layers) {
        if (!canStyle(i)) continue;
        const img::Layer& l = doc_.layer(i);
        const bool effects = l.style && !l.style->items.empty();
        const bool blending = !l.group && (l.blend != img::BlendMode::Normal || l.opacity != 255 || l.fillOpacity != 255 || !l.advanced.isDefault());
        if (!effects && !blending) continue;
        const img::Layer was = l; // un groupe garde son opacité exacte
        if (l.group) setStyleState(i, std::nullopt, was.blend, (was.opacity * 100 + 127) / 255, 100, doc_.light, std::nullopt, &was);
        else setStyleState(i, std::nullopt, img::BlendMode::Normal, 100, 100, doc_.light, img::AdvancedBlending{});
        any = true;
    }
    if (any) commit(tr("Effacer le style de calque"));
    return any;
}

bool Session::canTransferEffects(int from, int effect, int to) const
{
    if (from == to || !canStyle(from) || !canStyle(to) || effectsLocked(from) || effectsLocked(to)) return false;
    const auto& style = doc_.layer(from).style;
    if (!style || style->items.empty() || effect >= static_cast<int>(style->items.size())) return false;
    const auto& there = doc_.layer(to).style;
    return effect < 0 || !there || !img::fullOfEffects(*there, style->items[static_cast<size_t>(effect)].kind);
}

bool Session::transferEffects(int from, int effect, int to, bool copy)
{
    if (!canTransferEffects(from, effect, to)) return false;
    img::LayerStyle moved = *doc_.layer(from).style, left = moved;
    if (effect >= 0) {
        const img::Effect one = moved.items[static_cast<size_t>(effect)];
        moved = doc_.layer(to).style ? *doc_.layer(to).style : img::LayerStyle{};
        img::receiveEffect(moved, one);
        left.items.erase(left.items.begin() + effect);
    } else left.items.clear();
    setLayerStyle(to, std::move(moved), QString());
    if (!copy) setLayerStyle(from, std::move(left), QString());
    commit(effect >= 0 ? (copy ? tr("Copier les effets de calque") : tr("Déplacer les effets de calque"))
                       : (copy ? tr("Dupliquer tous les effets de calque") : tr("Déplacer tous les effets de calque")));
    return true;
}

bool Session::setGlobalLight(img::GlobalLight light, const QString& label)
{
    doc_.light = light;
    emit pixelsChanged(docRect());
    if (!label.isEmpty()) commit(label);
    return true;
}

img::TileBuffer Session::bakeStyled(const img::Layer& l, bool whole) const
{
    // Le calque seul avec son style, sur un document transparent ; son masque de fusion reste à part, son masque
    // vectoriel aussi, sauf pour un calque de forme dont il est la forme
    img::Document t(doc_.width(), doc_.height());
    t.addLayer("tmp");
    img::Layer copy = l;
    if (whole) {
        // Ce qui dépend des calques du dessous n'a plus d'effet ; Fondu n'en dépend pas : sa trame passe dans les pixels
        img::AdvancedBlending& a = copy.advanced;
        a.excluded = 0;
        a.knockout = 0;
        for (auto& range : a.blendIf) range[1] = {};
        if (a.curves) {
            img::BlendCurveSet set = a.curves.set();
            for (auto& curve : set.curves) curve[img::BlendCurveSet::Below] = {};
            a.curves = img::BlendCurves(std::move(set));
        }
    } else {
        copy.mask.reset();
        if (!l.shape) copy.vmask.reset();
        copy.opacity = 255;
    }
    if (!whole || l.blend != img::BlendMode::Dissolve) copy.blend = img::BlendMode::Normal;
    copy.visible = true;
    copy.clipped = false;
    copy.background = false;
    copy.group = false;
    copy.depth = 0;
    t.light = doc_.light;
    if (!doc_.color.format.plainRgb8()) {
        t.color = doc_.color;
        t.layer(0) = copy;
        return t.nativePixels(doc_.bounds(), false);
    }
    t.layer(0) = copy;
    img::TileBuffer pixels;
    std::vector<uint8_t> buf(static_cast<size_t>(img::kTile) * img::kTile * 4);
    for (int ty = 0; ty * img::kTile < doc_.height(); ++ty)
        for (int tx = 0; tx * img::kTile < doc_.width(); ++tx) {
            const img::Rect part = img::Rect{tx * img::kTile, ty * img::kTile, img::kTile, img::kTile}.intersected(doc_.bounds());
            std::fill(buf.begin(), buf.end(), uint8_t(0));
            t.composite(part, buf.data(), img::kTile * 4);
            pixels.writeRect(part, buf.data(), img::kTile * 4);
        }
    pixels.pruneEmpty();
    return pixels;
}

// Le contenu du calque et ses effets sont dans ses pixels, à la taille du document
static void becomePixels(img::Layer& l)
{
    l.x = l.y = 0;
    l.shape = l.alignEdges = false;
    l.stroke.reset();
    l.fill.reset();
    l.fillRendering.reset();
    l.text.reset();
    l.smart.reset();
    l.video.reset();
    l.style.reset();
    l.fillOpacity = 255;
}

bool Session::canBakeStyle(int i) const
{
    if (!canStyle(i)) return false;
    const img::Layer& l = doc_.layer(i);
    return l.style && !l.style->items.empty() && !l.group && !l.filterLayer;
}

bool Session::rasterizeStyle()
{
    // Chaque calque choisi qui a un style ; avec eux, les formes sans style deviennent aussi des pixels (PhotoCraft #30588)
    const std::vector<int> chosen = doc_.selectedLayers();
    const auto styled = [this](int i) { return canBakeStyle(i); };
    if (!doc_.hasActive() || std::ranges::none_of(chosen, styled)) return false;
    const img::ColorMode mode = doc_.color.format.mode;
    // Ailleurs, Fusionner si et Couches n'ont jamais agi : le calque les garde
    const bool applied = mode == img::ColorMode::Rgb || doc_.color.format.colors() == 1;
    bool shapes = false;
    for (const int i : chosen) {
        img::Layer& l = doc_.layer(i);
        if (styled(i)) {
            // Il reste un calque Normal à 100 %, dont un contour extérieur garde sa couleur (PhotoCraft #30587)
            shapes = shapes || l.shape || l.vmask;
            // « Tout verrouiller » d'un texte part avec lui, hors d'un groupe verrouillé (PhotoCraft #30589)
            const int parent = doc_.parentOf(i);
            if (l.text && (l.locks & img::LockAll) && (parent < 0 || !doc_.layer(parent).allLocks())) l.locks = 0;
            l.pixels = bakeStyled(l, true);
            becomePixels(l);
            l.mask.reset();
            l.vmask.reset();
            l.opacity = 255;
            l.blend = img::BlendMode::Normal;
            img::AdvancedBlending& a = l.advanced;
            if (applied) {
                a.blendIf = {};
                a.excluded = 0;
            }
            if (a.curves.active(mode)) a.curves = {};
            a.knockout = 0;
            a.blendInterior = a.maskHidesEffects = a.vmaskHidesEffects = false;
        } else if (l.shape && (!l.style || l.style->items.empty())) {
            img::rasterizeFill(l, doc_.bounds());
            img::rasterizeShapeStroke(l, doc_.bounds());
        }
    }
    emit pixelsChanged(docRect());
    emit layersChanged();
    if (shapes) emit pathsChanged();
    commit(tr("Pixelliser le style de calque"));
    return true;
}

int Session::flattenAllEffects(int* kept)
{
    if (kept) *kept = 0;
    if (isTransforming()) return 0;
    int n = 0;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        img::Layer& l = doc_.layer(i);
        if (!l.style || l.group || l.adjustment || l.filterLayer) continue;
        // Ses effets agrandiraient la forme où les calques du dessus sont écrêtés (PhotoCraft #30004)
        const auto holdsClipped = [&] {
            if (l.clipped) return false;
            for (int k = i + 1; k < doc_.layerCount() && doc_.layer(k).depth >= l.depth; ++k) {
                if (doc_.layer(k).depth > l.depth) continue; // l'intérieur d'un groupe
                if (!doc_.layer(k).clipped) return false;
                if (doc_.layer(k).visible) return true;
            }
            return false;
        };
        if (l.style->active() && holdsClipped()) {
            if (kept) ++*kept;
            continue;
        }
        // Règle de PhotoCraft : le contenu (texte, forme, remplissage compris) devient des pixels avec ses effets ;
        // les masques restent sur le calque
        l.pixels = bakeStyled(l);
        if (l.shape) l.vmask.reset();
        becomePixels(l);
        ++n;
    }
    if (!n) return 0;
    emit pixelsChanged(docRect());
    emit layersChanged();
    emit pathsChanged();
    commit(tr("Aplatir tous les effets de calque"));
    return n;
}

bool Session::applyStylePreset(const img::StylePreset& preset, bool add)
{
    // Refusé quand tous les calques choisis sont entièrement verrouillés ; un seul libre, et tous le prennent (PhotoCraft #32107)
    if (std::ranges::all_of(doc_.selectedLayers(), [this](int i) { return effectsLocked(i); })) return false;
    // L'arrière-plan seul ne prend pas de style, sauf ajouté ; parmi d'autres, il devient un calque (PhotoCraft #32106)
    if (const auto chosen = doc_.selectedLayers(); !add && chosen.size() == 1 && doc_.layer(*chosen.begin()).background) return false;
    bool any = false;
    for (int i : doc_.selectedLayers()) {
        if (!canStyle(i)) continue;
        img::Layer& l = doc_.layer(i);
        if (l.background) unlockBackground(l); // il devient « Calque 0 »
        img::applyStylePreset(l, preset, add);
        if (l.group) l.fillOpacity = 255; // un groupe n'a pas de fond
        any = true;
    }
    if (!any) return false;
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Appliquer le style"));
    return true;
}

void Session::createStyleLayers()
{
    const int i = doc_.active();
    if (!doc_.hasActive() || !canStyle(i)) return;
    changeWhole(tr("Créer des calques"), [i](img::Document& doc) { return doc.createStyleLayers(i) != 0; }, [this](img::Document made) {
        doc_ = std::move(made);
        emit pixelsChanged(docRect());
        emit layersChanged();
        commit(tr("Créer des calques"));
    });
}

bool Session::setEffectVisible(int i, int effect, bool visible)
{
    if (!canStyle(i) || !doc_.layer(i).style) return false;
    img::LayerStyle s = *doc_.layer(i).style;
    if (effect < 0) s.enabled = visible;
    else if (effect < static_cast<int>(s.items.size())) s.items[static_cast<size_t>(effect)].enabled = visible;
    else return false;
    doc_.layer(i).style = std::make_shared<const img::LayerStyle>(std::move(s));
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(visible ? tr("Afficher l'effet de calque") : tr("Masquer l'effet de calque"));
    return true;
}

void Session::setLayerFillOpacity(int i, int percent)
{
    if (i < 0 || i >= doc_.layerCount() || (doc_.layer(i).allLocks() & img::LockAll) || doc_.layer(i).group) return;
    const auto v = static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
    if (doc_.layer(i).fillOpacity == v) return;
    if (doc_.layer(i).background) { // comme l'opacité : l'arrière-plan devient « Calque 0 »
        unlockBackground(doc_.layer(i));
        emit layersChanged();
    }
    doc_.layer(i).setFillOpacity(v);
    emit pixelsChanged(docRect());
}

void Session::commitLevel(bool fill, bool typed)
{
    emit layersChanged();
    const img::Layer* l = doc_.activeLayer();
    const auto here = [&] { return TypedLevel{l->uid, history_.currentId(), history_.stepsBack(), fill}; };
    typed = typed && l && doc_.selectedLayers().size() == 1 && !floating_;
    if (typed && typedLevel_ == here() && !history_.canRedo()) return amendLast();
    const uint64_t was = history_.currentId();
    commitUnderBox(fill ? tr("Opacité du fond") : tr("Opacité du calque"));
    if (typed && history_.currentId() != was) typedLevel_ = here();
    else typedLevel_.reset();
}

std::vector<int> Session::movedBlocks() const
{
    std::vector<int> blocks = doc_.selectedBlocks();
    // Les calques liés aux calques déplacés suivent
    std::vector<uint32_t> links;
    for (int i : doc_.selectedLayers())
        if (doc_.layer(i).link) links.push_back(doc_.layer(i).link);
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (doc_.layer(i).link && std::find(links.begin(), links.end(), doc_.layer(i).link) != links.end() &&
            std::find(blocks.begin(), blocks.end(), i) == blocks.end() && !doc_.isSelected(i))
            blocks.push_back(i);
    if (!img::hasPropertyLinks(doc_.layers())) return blocks;
    // Ceux qui partagent leur transformation aussi, sauf ce que leurs verrous retiennent
    std::vector<char> carried(static_cast<size_t>(doc_.layerCount()), 0);
    std::vector<uint32_t> groups;
    const auto carry = [&](int b) {
        for (int k = doc_.subtreeStart(b); k <= b; ++k) {
            carried[static_cast<size_t>(k)] = 1;
            if (const img::PropertyLink& p = doc_.layer(k).shared; p && (p.parts & img::ShareTransform)) groups.push_back(p.group);
        }
    };
    for (const int b : blocks) carry(b);
    for (size_t g = 0; g < groups.size(); ++g)
        for (const int i : img::propertyLinkMembers(doc_, groups[g])) {
            const auto first = carried.begin() + doc_.subtreeStart(i), last = carried.begin() + i + 1;
            if (doc_.layer(i).positionLocked() || std::find(first, last, 1) != last) continue;
            blocks.push_back(i);
            carry(i);
        }
    return blocks;
}

// Un masque délié, choisi comme cible, se déplace sans son calque ; un masque dynamique, lui, n'a pas de place à lui
bool Session::movesMaskAlone() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->mask && editingMask() && !doc_.chosenMask()->linked && !doc_.chosenMask()->dynamic;
}

void Session::commitMove(const QString& label, bool nest)
{
    const img::Layer* active = doc_.activeLayer();
    const bool maskOnly = active && (movesMaskAlone() || movesVectorMask());
    const std::vector<int> movedNow = movedBlocks();
    if (wrapMoves_ && !maskOnly) // des pixels refaits, chacun à sa place
        for (const int b : movedNow)
            for (int k = doc_.subtreeStart(b); k <= b; ++k) linkMoment_.together.push_back(doc_.layer(k).uid);
    if (doc_.hasBackground() && !maskOnly && !doc_.movesInks(0) && std::ranges::find(movedNow, 0) != movedNow.end()) {
        img::fillBehind(doc_.layer(0), doc_.bounds(), {255, 255, 255, 255}); // l'arrière-plan déplacé découvre du blanc
        emit pixelsChanged(docRect());
    }
    const bool boards = std::ranges::any_of(doc_.layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
    if (nest && boards && !maskOnly && img::autoNest(doc_, movedBlocks())) {
        emit layersChanged();
        emit pixelsChanged(docRect());
    }
    std::vector<img::Rect> loose;
    if (boards && !maskOnly)
        for (int i : movedBlocks()) {
            const img::Layer& l = doc_.layer(i);
            if (doc_.depth(i) > 0 || l.background || l.group || l.shape || l.text || !(l.hasPixels() || l.smart)) continue;
            if (const img::Rect r = img::contentBounds(l); !r.empty()) loose.push_back(r);
        }
    if (std::ranges::all_of(loose, [&](const img::Rect& r) { return r.intersected(doc_.bounds()) == r; })) {
        commit(label);
        return;
    }
    const QSize before = docRect().size();
    img::growCanvasBySteps(doc_, loose);
    readSamplers();
    geometryChanged(before, label);
}

QString Session::moveRefusal() const
{
    if (movesVectorMask() || movesMaskAlone()) return {};
    const std::vector<int> blocks = movedBlocks();
    bool linked = false;
    for (const int i : blocks) {
        if (!moveLocked(i)) continue;
        const std::vector<int> chosen = doc_.selectedBlocks();
        if (std::ranges::find(chosen, i) != chosen.end()) return tr("Impossible de déplacer le calque : sa position est verrouillée.");
        linked = true;
    }
    if (linked) return tr("Impossible de déplacer les calques : des calques liés sont verrouillés.");
    for (const int i : blocks) {
        if (!doc_.isGroup(i) || doc_.layer(i).artboard) continue; // un plan de travail emporte tout
        for (const int c : doc_.childrenOf(i))
            if (doc_.layer(c).locks & (img::LockPosition | img::LockAll)) return tr("Impossible de déplacer le groupe : il contient un calque verrouillé.");
    }
    return {};
}

void Session::moveActiveLayerBy(int dx, int dy)
{
    img::Layer* layer = doc_.activeLayer();
    if ((dx == 0 && dy == 0) || !layer || moveLocked(doc_.active())) return;
    QRect dirty = docRect();
    wrapped_ = wrapMoves_;
    // Un masque délié se déplace seul quand il est la cible ; sinon le calque bouge (avec son masque s'il est lié)
    if (movesVectorMask()) {
        img::mapVectorMask(*layer->vmask, [dx, dy](double x, double y) { return std::pair{x + dx, y + dy}; });
        emit pathsChanged();
    } else if (movesMaskAlone()) {
        if (wrapMoves_) doc_.moveMaskWrapped(doc_.active(), dx, dy);
        else doc_.moveMaskBy(doc_.active(), dx, dy);
    } else if (const auto blocks = movedBlocks(); blocks.size() > 1 || layer->group) {
        for (int i : blocks)
            if (!moveLocked(i)) {
                if (wrapMoves_) doc_.moveLayerWrapped(i, dx, dy);
                else doc_.moveLayerBy(i, dx, dy);
            }
    } else if (wrapMoves_) {
        doc_.moveLayerWrapped(doc_.active(), dx, dy);
    } else if (layer->hasPixels() && !layer->mask && !doc_.movesInks(doc_.active())) {
        const QRect before = toQRect(layer->bounds());
        doc_.moveLayerBy(doc_.active(), dx, dy);
        dirty = before.united(toQRect(layer->bounds()));
    } else {
        // Une forme est calculée à partir du masque vectoriel. Ses tuiles de pixels sont vides
        // et ne délimitent ni son remplissage ni son contour, même après le déplacement.
        doc_.moveLayerBy(doc_.active(), dx, dy);
    }
    // Refaire les maquettes après le déplacement de tous les calques, avant d'afficher chaque position du geste.
    const img::Rect mockups = img::refreshMockups(doc_);
    emit pixelsChanged(dirty.united(toQRect(mockups)));
}

// Les vérifications tiennent lieu de liste des commandes qui posent la pièce : un état, une tuile ou une sélection qui n'est
// plus celle du dernier déplacement, et elle ne flotte plus.
bool Session::hasFloatingPixels()
{
    if (!movedPiece_ || lifting_ || previewing() || isTransforming()) return false;
    const img::Plane* target = paintTarget();
    const img::Layer* layer = doc_.activeLayer();
    const MovedPiece& f = *movedPiece_;
    if (target && !history_.canRedo() && history_.stateId(history_.index()) == f.state && (layer ? layer->uid : 0) == f.layer &&
        alphaTarget() == f.channel && grayTarget() == f.gray && (f.gray || allColorsTargeted()) && target->x == f.placed.x &&
        target->y == f.placed.y && target->pixels.sameTiles(f.placed.pixels) && doc_.selection() == f.selection)
        return true;
    dropFloating();
    return false;
}

void Session::dropFloating()
{
    if (!movedPiece_) return;
    movedPiece_.reset();
    endNudges(); // une flèche après la pose déplace une nouvelle pièce, dans un nouvel état
}

bool Session::insideSelection(QPoint p)
{
    if (doc_.hasSelection() && doc_.bounds().contains(p.x(), p.y())) return doc_.selection().at(p.x(), p.y()) > 0;
    if (!hasFloatingPixels()) return false;
    const QPoint at = p - movedPiece_->by;
    return movedPiece_->piece.lifted.pixelAt(at.x(), at.y()).a > 0;
}

bool Session::resumeMoveSelected()
{
    if (!hasFloatingPixels() || targetLocked()) return false;
    lifting_ = movedPiece_->piece;
    liftedBy_ = movedPiece_->by;
    resumed_ = true;
    return true;
}

std::optional<img::Layer> Session::liftedLayer() const
{
    const img::Layer* l = doc_.activeLayer();
    if (!lifting_ || !l || grayTarget() || doc_.selectedLayers().size() != 1 || lifting_->bounds.empty()) return std::nullopt;
    img::Layer piece;
    piece.name = l->name;
    piece.opacity = l->opacity;
    const QPoint by = resumed_ ? movedPiece_->by : QPoint();
    piece.x = lifting_->lifted.x + by.x();
    piece.y = lifting_->lifted.y + by.y();
    piece.pixels = lifting_->lifted.pixels;
    return piece;
}

void Session::takeBackLayers(std::vector<img::Layer> layers, int active)
{
    doc_.restore(std::move(layers), active, doc_.selection(), false);
    emit layersChanged();
    emit pixelsChanged(docRect());
}

QString Session::emptyMoveWhy()
{
    return tr("Impossible de déplacer la sélection : la zone sélectionnée est vide.");
}

QString Session::beginMoveSelected(bool duplicate, img::Rgba8 background)
{
    dropFloating();
    liftCopies_ = duplicate;
    if (!doc_.hasSelection() || lifting_) return tr("Aucune sélection.");
    img::Plane* target = paintTarget();
    if (!target) return tr("Impossible de déplacer la sélection : le calque cible n'a pas de pixels.");
    if (const img::Layer* l = doc_.activeLayer(); l && l->smart && !grayTarget())
        return tr("Impossible de déplacer la sélection : l'objet dynamique n'est pas directement modifiable.");
    if (targetLocked()) return tr("Impossible de déplacer la sélection : les pixels du calque sont verrouillés.");
    if (editingFilterMask())
        if (const QString why = keptFilterRefusal(doc_.active()); !why.isEmpty()) return why;
    const img::Layer* layer = doc_.activeLayer();
    if (alphaTarget() < 0 && layer && (layer->allLocks() & (img::LockPosition | img::LockAll)))
        return tr("Impossible de déplacer la sélection : la position du calque est verrouillée.");
    // À la place des pixels : la couleur d'arrière-plan sur l'arrière-plan, son gris sur un masque ou une couche
    std::optional<img::Rgba8> hole;
    if (grayTarget()) hole = targetGray(background);
    else if (layer && layer->transparencyLocked()) hole = background;
    liftedFrom_.x = target->x;
    liftedFrom_.y = target->y;
    liftedFrom_.pixels = target->pixels;
    lifting_ = img::liftSelection(*target, doc_.selection(), duplicate, hole, doc_.bounds());
    liftedSelection_ = doc_.selection();
    // La sélection se réduit à ce que les pixels déplacés ont emporté : leur alpha (PhotoCraft)
    if (!grayTarget() && !lifting_->bounds.empty()) {
        img::Layer piece;
        piece.pixels = lifting_->lifted.pixels;
        if (img::Mask outline = img::selectionFromLayer(piece, doc_.width(), doc_.height()); !outline.empty()) lifting_->selection = std::move(outline);
    }
    liftedBy_ = {};
    if (lifting_->bounds.empty()) {
        lifting_.reset();
        return emptyMoveWhy();
    }
    moveSelectedTo(0, 0);
    return {};
}

void Session::moveSelectedTo(int dx, int dy)
{
    if (!lifting_) return;
    img::Plane* target = paintTarget();
    if (!target) return;
    if (resumed_) { // depuis la coupe
        dx += movedPiece_->by.x();
        dy += movedPiece_->by.y();
    }
    const img::Rect before = lifting_->bounds.translated(liftedBy_.x(), liftedBy_.y());
    img::Rect changed = before;
    if (resumed_ && dx == 0 && dy == 0) { // revenue où elle a été coupée : les pixels d'origine (PhotoCraft)
        target->x = movedPiece_->from.x;
        target->y = movedPiece_->from.y;
        target->pixels = movedPiece_->from.pixels;
        changed = changed.united(lifting_->bounds);
    } else if (wrapMoves_) {
        changed = img::placeLiftedWrapped(*target, *lifting_, dx, dy, doc_.bounds()).united(before);
    } else {
        changed = img::placeLifted(*target, *lifting_, dx, dy).united(before);
    }
    liftedBy_ = {dx, dy};
    doc_.setSelection(wrapMoves_ ? img::wrapMask(lifting_->selection, dx, dy) : img::translateMask(lifting_->selection, dx, dy));
    emit pixelsChanged(QRect(changed.x, changed.y, changed.w, changed.h));
    emit selectionChanged();
}

bool Session::movedLayersWrap() const
{
    if (movesMaskAlone()) return true;
    const auto wraps = [this](int b) {
        for (int k = doc_.subtreeStart(b); k <= b; ++k) {
            const img::Layer& l = doc_.layer(k);
            if (l.text || l.shape || l.smart || l.frame || l.artboard) return false;
        }
        return true;
    };
    return std::ranges::any_of(doc_.selectedBlocks(), wraps);
}

void Session::moveOutlineTo(const img::Mask& start, int dx, int dy, bool carried)
{
    if (wrapMoves_ && (!carried || movedLayersWrap())) {
        movingOutline_.reset();
        doc_.setSelection(img::wrapMask(start, dx, dy));
        emit selectionChanged();
        return;
    }
    if (movingOutline_ && movingOutline_->shown == start) keepWholeOutline(std::move(movingOutline_->whole), movingOutline_->origin, start);
    movingOutline_.reset();
    const auto from = std::ranges::find_if(wholeOutlines_, [&](const WholeOutline& o) { return o.shown == start; });
    if (from != wholeOutlines_.end() && (dx || dy)) {
        const QPoint at = from->origin + QPoint(dx, dy);
        doc_.setSelection(img::placeMask(from->whole, at.x(), at.y(), doc_.width(), doc_.height()));
        movingOutline_ = WholeOutline{from->whole, at, doc_.selection()};
    } else {
        doc_.setSelection(img::translateMask(start, dx, dy));
    }
    emit selectionChanged();
}

void Session::forgetWholeOutline(const img::Mask& shown)
{
    std::erase_if(wholeOutlines_, [&](const WholeOutline& o) { return o.shown == shown; });
}

void Session::keepWholeOutline(img::Mask whole, QPoint origin, const img::Mask& shown)
{
    forgetWholeOutline(shown);
    if (wholeOutlines_.size() >= 16) wholeOutlines_.erase(wholeOutlines_.begin());
    wholeOutlines_.push_back({std::move(whole), origin, shown});
}

std::optional<Session::WholeOutline> Session::wholeOutlineOf(const img::Mask& shown) const
{
    if (movingOutline_ && movingOutline_->shown == shown) return movingOutline_;
    const auto it = std::ranges::find_if(wholeOutlines_, [&](const WholeOutline& o) { return o.shown == shown; });
    return it != wholeOutlines_.end() ? std::optional(*it) : std::nullopt;
}

void Session::endMoveOutline() { commit(tr("Déplacer la sélection")); }

void Session::endMoveSelected()
{
    if (!lifting_) return;
    if (resumed_) {
        const auto done = qScopeGuard([this] { resumed_ = false; });
        const QPoint by = liftedBy_;
        lifting_.reset();
        if (by == movedPiece_->by) return; // un simple clic
        commit(QString::fromStdString(history_.label(history_.index()))); // le même état, sous le nom de son premier geste
        movedPiece_->by = by;
        keepFloating();
        return;
    }
    const bool moved = !liftedBy_.isNull();
    const img::Mask selection = liftedSelection_;
    img::LiftedPixels piece = std::move(*lifting_);
    lifting_.reset();
    if (!moved) { // un simple clic : rien ne change
        if (img::Plane* target = paintTarget()) {
            target->x = liftedFrom_.x;
            target->y = liftedFrom_.y;
            target->pixels = liftedFrom_.pixels;
        }
        doc_.setSelection(selection);
        liftedFrom_.pixels.clear();
        emit pixelsChanged(docRect());
        return;
    }
    commit(liftCopies_ && nudge_ == Nudge::None ? tr("Dupliquer") : tr("Déplacement")); // Alt + glisser copie les pixels (PhotoCraft #11383)
    if (grayTarget() || allColorsTargeted()) { // sinon les couches non ciblées gardent leurs valeurs : rien à reprendre
        // Le calque sans la pièce prend ses valeurs exactes une fois pour toutes (16 bits, CMJN…)
        const img::TileBuffer& from = liftedFrom_.pixels;
        if (grayTarget()) img::fitCoverage(piece.rest.pixels, doc_.color.format.sample, &from);
        else img::settle(piece.rest.pixels, &from, doc_.color);
        movedPiece_ = MovedPiece{};
        movedPiece_->piece = std::move(piece);
        movedPiece_->from.x = liftedFrom_.x;
        movedPiece_->from.y = liftedFrom_.y;
        movedPiece_->from.pixels = from;
        movedPiece_->by = liftedBy_;
        movedPiece_->copy = liftCopies_;
        keepFloating();
    }
    liftedFrom_.pixels.clear();
}

void Session::keepFloating()
{
    const img::Plane* target = paintTarget();
    if (!target) return movedPiece_.reset();
    const img::Layer* layer = doc_.activeLayer();
    movedPiece_->state = history_.stateId(history_.index());
    movedPiece_->layer = layer ? layer->uid : 0;
    movedPiece_->channel = alphaTarget();
    movedPiece_->gray = grayTarget();
    movedPiece_->placed.x = target->x;
    movedPiece_->placed.y = target->y;
    movedPiece_->placed.pixels = target->pixels;
    movedPiece_->selection = doc_.selection();
}

// ---------------------------------------------------------------- sélection

void Session::setSelection(img::Mask mask, const QString& label)
{
    if (mask.empty() && !doc_.hasSelection()) return;
    if (mask.empty()) lastSelection_ = doc_.selection();
    doc_.setSelection(std::move(mask));
    emit selectionChanged();
    commit(label);
}

void Session::makeSelection(img::Mask mask, const QString& label)
{
    setSelection(std::move(mask), label);
    if (doc_.hasSelection()) emit selectionMade();
}

void Session::selectionBrush(img::Mask result)
{
    makeSelection(std::move(result), tr("Pinceau de sélection"));
}

QRect Session::outlineRoom() const
{
    const int mx = std::clamp(doc_.width(), 1024, 8192), my = std::clamp(doc_.height(), 1024, 8192);
    return docRect().adjusted(-mx, -my, mx, my);
}

void Session::combineText(const img::TextContent& t, img::Mask::Op op, const QString& label)
{
    img::Mask wide;
    QPoint origin;
    const img::Mask shape = textMask(t, doc_.width(), doc_.height(), &wide, &origin, outlineRoom());
    combineSelection(shape, op, label, wide, origin);
}

void Session::combineSelection(const img::Mask& shape, img::Mask::Op op, const QString& label, const img::Mask& wide, QPoint origin)
{
    img::Mask result = doc_.hasSelection() ? doc_.selection() : img::Mask(doc_.width(), doc_.height());
    // Ce qui dépasse de l'image, dans la sélection ou dans la forme, se combine de même (PhotoCraft #18117)
    std::optional<WholeOutline> before;
    if (op != img::Mask::Op::Replace) before = wholeOutlineOf(result);
    const QRect image = docRect();
    QRect area = image;
    if (before) area = area.united(QRect(before->origin, QSize(before->whole.width(), before->whole.height())));
    if (!wide.empty()) area = area.united(QRect(origin, QSize(wide.width(), wide.height())));
    img::Mask whole;
    if (area != image) {
        const auto placed = [&](const img::Mask& m, QPoint at) { return img::placeMask(m, at.x() - area.x(), at.y() - area.y(), area.width(), area.height()); };
        whole = before ? placed(before->whole, before->origin) : placed(result, {});
        whole.combine(wide.empty() ? placed(shape, {}) : placed(wide, origin), op);
        // Dans l'image, exactement la sélection
        whole.combine(img::Mask::rect(area.width(), area.height(), {-area.x(), -area.y(), image.width(), image.height()}), img::Mask::Op::Subtract);
    }
    result.combine(shape, op);
    makeSelection(std::move(result), label);
    if (!doc_.hasSelection()) return;
    if (whole.empty()) return forgetWholeOutline(doc_.selection()); // une autre sélection, égale dans l'image, dépassait peut-être
    whole.combine(img::placeMask(doc_.selection(), -area.x(), -area.y(), area.width(), area.height()), img::Mask::Op::Add);
    keepWholeOutline(std::move(whole), area.topLeft(), doc_.selection());
}

namespace {

// Les couches (0 à 255, alpha en dernier) d'un calque à 8 bits dans le format du document, sur toute l'image
std::vector<uint8_t> storedLevels(const img::Layer& layer, const img::DocumentColor& own, int w, int h)
{
    const auto n = static_cast<size_t>(own.format.channels());
    std::vector<uint8_t> levels(static_cast<size_t>(w) * h * n);
    constexpr int kBand = 64;
    img::parallelFor(static_cast<size_t>((h + kBand - 1) / kBand), [&](size_t i) {
        const int y = static_cast<int>(i) * kBand;
        const img::Rect r{-layer.x, y - layer.y, w, std::min(kBand, h - y)};
        std::vector<float> px(static_cast<size_t>(w) * r.h * n);
        img::readNative(layer.pixels, own, r, px.data());
        uint8_t* out = &levels[static_cast<size_t>(y) * w * n];
        for (const float v : px) *out++ = static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255 + 0.5f);
    });
    return levels;
}

// Les niveaux que compare la Gomme magique en 32 bits (PhotoCraft #18065, #20165) : r, dans le document ; layer nul : tous les calques
std::vector<int> floatLevels(const img::Document& doc, const img::Layer* layer, img::Rect r)
{
    const auto n = static_cast<size_t>(doc.color.format.channels());
    const bool gray = n < 4;
    std::vector<int> levels(static_cast<size_t>(r.w) * r.h * 4);
    constexpr int kBand = 64;
    const auto read = [&](int y, int rows) {
        std::vector<float> px(static_cast<size_t>(r.w) * rows * n);
        const img::Rect band{r.x, r.y + y, r.w, rows};
        if (layer) img::readNative(layer->pixels, doc.color, band.translated(-layer->x, -layer->y), px.data());
        else img::mergedNative(doc, band, px.data());
        int* out = &levels[static_cast<size_t>(y) * r.w * 4];
        for (const float* p = px.data(); p < px.data() + px.size(); p += n, out += 4) {
            for (size_t c = 0; c < 3; ++c) out[c] = img::floatWandLevel(p[gray ? 0 : c], gray);
            out[3] = static_cast<int>(std::clamp(p[n - 1], 0.f, 1.f) * 255 + 0.5f);
        }
    };
    if (layer) img::parallelFor(static_cast<size_t>((r.h + kBand - 1) / kBand), [&](size_t i) { read(static_cast<int>(i) * kBand, std::min(kBand, r.h - static_cast<int>(i) * kBand)); });
    else read(0, r.h);
    return levels;
}

} // namespace

bool Session::magicWand(QPoint at, int sampleSize, int tolerance, bool contiguous, bool antialias, bool allLayers, img::Mask::Op op)
{
    if (!docRect().contains(at)) return false;
    const img::Layer* layer = doc_.activeLayer();
    // Comme dans Photoshop : le calque actif (un groupe n'a pas de pixels : l'image fusionnée), ou tous les calques
    const bool merged = allLayers || !layer || layer->group;
    const bool within = doc_.hasSelection() && (op == img::Mask::Op::Subtract || op == img::Mask::Op::Intersect);
    const auto finish = [&](const img::Mask& region) {
        if (region.empty() && op != img::Mask::Op::Intersect && op != img::Mask::Op::Replace) return false;
        combineSelection(region, op, tr("Baguette magique"));
        return true;
    };
    QImage sample(doc_.width(), doc_.height(), QImage::Format_RGBA8888_Premultiplied);
    if (img::shownGray(doc_, doc_.bounds(), sample.bits(), sample.bytesPerLine())) { // un masque ou une couche tient lieu d'image
        uint8_t at0[4];
        img::averageSample(sample.constBits(), sample.width(), sample.height(), sample.bytesPerLine(), at.x(), at.y(), sampleSize, at0);
        return finish(img::wandRegion(sample.constBits(), sample.width(), sample.height(), sample.bytesPerLine(), at.x(), at.y(), tolerance, contiguous,
                                      antialias, sampleSize > 1 ? at0 : nullptr, within ? &doc_.selection() : nullptr));
    }
    // Calque Lab ou CMJN 8 bits : la Tolérance se mesure sur les couches du document (PhotoCraft #11785)
    const std::shared_ptr<const img::DocumentColor> own = merged || alphaTarget() >= 0 ? nullptr : layer->pixels.color();
    if (own && own->format == doc_.color.format && own->format.sample == img::SampleType::U8 &&
        (own->format.mode == img::ColorMode::Lab || own->format.mode == img::ColorMode::Cmyk)) {
        const auto n = static_cast<size_t>(own->format.channels());
        const int w = doc_.width();
        const std::vector<uint8_t> levels = storedLevels(*layer, *own, w, doc_.height());
        return finish(img::wandRegionStored(levels.data(), static_cast<int>(n), w, doc_.height(), at.x(), at.y(), sampleSize, colorTarget(), tolerance,
                                            contiguous, antialias, within ? &doc_.selection() : nullptr));
    }
    sample.fill(Qt::transparent);
    if (merged) doc_.composite(doc_.bounds(), sample.bits(), sample.bytesPerLine());
    else layer->pixels.readRect(doc_.bounds().translated(-layer->x, -layer->y), sample.bits(), sample.bytesPerLine());
    // Une seule couche RVB ciblée : la baguette compare cette composante, alpha gardé (PhotoCraft b040a945d8)
    const uint8_t target = colorTarget();
    if (doc_.color.format.mode == img::ColorMode::Rgb && alphaTarget() < 0 && (target == 1 || target == 2 || target == 4)) {
        const int c = target == 1 ? 0 : target == 2 ? 1 : 2;
        for (int y = 0; y < sample.height(); ++y) {
            uint8_t* row = sample.scanLine(y);
            for (int x = 0; x < sample.width(); ++x) row[x * 4] = row[x * 4 + 1] = row[x * 4 + 2] = row[x * 4 + c];
        }
    }
    uint8_t reference[4];
    img::averageSample(sample.constBits(), sample.width(), sample.height(), sample.bytesPerLine(), at.x(), at.y(), sampleSize, reference);
    // RVB 8 et 16 bits et Couleurs indexées, toutes les couches ciblées : des écarts opposés entre couches comptent aussi
    const bool paired = (doc_.color.format.mode == img::ColorMode::Rgb || doc_.color.format.mode == img::ColorMode::Indexed) &&
                        doc_.color.format.sample != img::SampleType::F32 && (alphaTarget() >= 0 || allColorsTargeted());
    return finish(img::wandRegion(sample.constBits(), sample.width(), sample.height(), sample.bytesPerLine(), at.x(), at.y(), tolerance, contiguous,
                                  antialias, sampleSize > 1 ? reference : nullptr, within ? &doc_.selection() : nullptr,
                                  paired ? img::WandDistance::HalvedPairsVisible : img::WandDistance::LargestChannel, !merged));
}

// Pixels lus par les sélections intelligentes : le calque actif, ou l'image fusionnée (« Échantillonner tous les
// calques », ou un calque sans pixels), en couleur droite
img::QuickSampler smartSampler(const img::Document& doc, bool allLayers)
{
    const img::Layer* layer = doc.activeLayer();
    const bool composite = allLayers || !layer || !layer->hasPixels();
    return [&doc, layer, composite](img::Rect r, std::vector<std::array<float, 4>>& out) {
        std::vector<uint8_t> px(static_cast<size_t>(r.w) * r.h * 4);
        if (composite) doc.composite(r, px.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
        else layer->pixels.readRect(r.translated(-layer->x, -layer->y), px.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
        out.resize(static_cast<size_t>(r.w) * r.h);
        for (size_t i = 0; i < out.size(); ++i) {
            const uint8_t* p = &px[i * 4];
            const float a = p[3] / 255.0f;
            for (int c = 0; c < 3; ++c) out[i][static_cast<size_t>(c)] = p[3] ? std::min(1.0f, p[c] / 255.0f / a) : 0.0f;
            out[i][3] = a;
        }
    };
}

namespace {

img::Mask regionMask(const img::QuickRegion& region, int w, int h)
{
    std::vector<uint8_t> full(static_cast<size_t>(w) * h);
    for (int y = 0; y < region.bounds.h; ++y)
        std::copy_n(region.coverage.begin() + static_cast<std::ptrdiff_t>(y) * region.bounds.w, region.bounds.w,
                    full.begin() + static_cast<std::ptrdiff_t>(region.bounds.y + y) * w + region.bounds.x);
    return img::Mask::fromBytes(w, h, full.data(), w);
}

} // namespace

// PhotoCraft 7bcd231d30
bool Session::selectAndMaskMode() const
{
    const auto mode = doc_.color.format.mode;
    return mode != img::ColorMode::Bitmap && mode != img::ColorMode::Indexed;
}

bool Session::canSelectAndMask() const
{
    if (!selectAndMaskMode()) return false;
    const img::Layer* l = doc_.activeLayer();
    return doc_.hasSelection() || (l && l->mask);
}

img::Mask Session::selectAndMaskStart(bool targetMask) const
{
    const img::Layer* l = doc_.activeLayer();
    const bool mask = l && l->mask;
    if (mask && (targetMask || !doc_.hasSelection())) return img::selectionFromMask(*doc_.chosenMask(), doc_.width(), doc_.height());
    return doc_.hasSelection() ? doc_.selection() : img::Mask(doc_.width(), doc_.height());
}

Session::RefineOutput Session::defaultRefineOutput() const
{
    const img::Layer* l = doc_.activeLayer();
    return !doc_.hasSelection() && l && l->mask ? RefineOutput::LayerMask : RefineOutput::Selection;
}

// Remplace les pixels d'un masque et garde le reste : réglages, place dans la liste et identifiant
static void replacePixels(img::LayerMask* mask, img::LayerMask pixels)
{
    mask->x = pixels.x;
    mask->y = pixels.y;
    mask->pixels = std::move(pixels.pixels);
    mask->dynamic.reset();
}

bool Session::selectAndMask(const RefineEdgeOptions& o, std::optional<img::Document>* newDocument)
{
    using O = RefineOutput;
    O output = o.output.value_or(defaultRefineOutput());
    if (o.decontaminate && (output == O::Selection || output == O::LayerMask)) output = O::NewLayerWithMask;
    const int w = doc_.width(), h = doc_.height();
    const img::Layer* active = doc_.activeLayer();
    if (!doc_.hasSelection() && !(active && active->mask) && o.edits.empty()) return false;
    if (output != O::Selection && !active) return false;
    if (output != O::Selection && output != O::LayerMask && !active->hasPixels()) return false; // calque sans pixels
    const img::Mask start = selectAndMaskStart(o.targetMask);
    const img::Mask sel =
        o.edits.empty() ? start : img::applyEdits(start, o.edits, w, h, [this](bool all) { return ::smartSampler(doc_, all); });
    const auto brush = img::EdgeBrush::make(o.strokes, doc_.bounds());
    const img::Mask region = img::refineMask(::smartSampler(doc_, o.sampleAllLayers), sel, o.params, brush ? &*brush : nullptr);
    const QString label = tr("Sélectionner et masquer");
    switch (output) {
    case O::Selection:
        setSelection(region, label);
        return true;
    case O::LayerMask: {
        img::Layer& layer = *doc_.activeLayer();
        unlockBackground(layer); // l'arrière-plan n'a pas de masque : il devient « Calque 0 »
        img::LayerMask m = img::maskFromSelection(region, true);
        if (layer.mask) {
            // Le masque garde ses réglages (activé, lié, densité, contour progressif) et sa place parmi les masques composés ;
            // la région, partie du masque déjà inversé, n'est plus à inverser
            replacePixels(doc_.chosenMask(), std::move(m));
            doc_.chosenMask()->inverted = false;
        } else {
            layer.mask = std::move(m);
        }
        if (doc_.hasSelection()) {
            lastSelection_ = doc_.selection();
            doc_.clearSelection();
            emit selectionChanged();
        }
        editingMask_ = true;
        emit layersChanged();
        emit pixelsChanged(docRect());
        commit(label);
        return true;
    }
    default: break;
    }
    const int src = doc_.active();
    const img::Layer& source = doc_.layer(src);
    img::Plane pixels{source.x, source.y, source.pixels};
    if (o.decontaminate) img::decontaminate(pixels, region, o.params.radius, o.amount);
    img::Layer layer;
    layer.name = doc_.copyName(source.name, copySuffix());
    const bool withMask = output == O::NewLayerWithMask || output == O::NewDocumentWithMask;
    if (withMask) {
        layer.x = pixels.x;
        layer.y = pixels.y;
        layer.pixels = std::move(pixels.pixels);
        layer.mask = img::maskFromSelection(region, true);
    } else {
        // Copie dosée par la sélection améliorée : rien hors de son étendue
        const img::Rect area = region.bounds().intersected(doc_.bounds());
        if (!area.empty()) {
            if (pixels.pixels.color()) {
                img::Plane exact = img::selectedPixels(pixels, region, area, false);
                layer.x = exact.x;
                layer.y = exact.y;
                layer.pixels = std::move(exact.pixels);
            } else {
                std::vector<uint8_t> px(static_cast<size_t>(area.w) * area.h * 4);
                pixels.pixels.readRect(area.translated(-pixels.x, -pixels.y), px.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
                img::maskPixels(px.data(), area, static_cast<std::ptrdiff_t>(area.w) * 4, region);
                layer.pixels.writeRect(area, px.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
            }
        }
    }
    if (output == O::NewDocument || output == O::NewDocumentWithMask) {
        // Même taille, même mode, même profondeur, même profil et même résolution : les pixels n'ont rien à convertir
        img::Document doc(w, h);
        doc.color = doc_.color;
        doc.resolution = doc_.resolution;
        layer.name = source.name;
        doc.restore({std::move(layer)}, 0);
        if (newDocument) *newDocument = std::move(doc);
        return true;
    }
    // Au-dessus du calque source, qui est masqué ; le nouveau calque devient actif
    std::vector<img::Layer> blocks;
    layer.depth = 0;
    blocks.push_back(std::move(layer));
    doc_.setActive(src);
    if (!doc_.insertLayers(std::move(blocks))) return false;
    doc_.layer(src).visible = false;
    if (doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    editingMask_ = withMask;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
    return true;
}

bool Session::objectSelection(QRect r, const std::vector<QPointF>& lasso, bool allLayers, img::Mask::Op op, bool objectSubtract, bool hardEdge)
{
    const int w = doc_.width(), h = doc_.height();
    std::vector<img::PointF> poly;
    for (const QPointF& p : lasso) poly.push_back({static_cast<float>(p.x()), static_cast<float>(p.y())});
    if (poly.size() >= 3) {
        float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
        for (const img::PointF& p : poly) {
            x0 = std::min(x0, p.x);
            y0 = std::min(y0, p.y);
            x1 = std::max(x1, p.x);
            y1 = std::max(y1, p.y);
        }
        r = QRect(QPoint(static_cast<int>(std::floor(x0)), static_cast<int>(std::floor(y0))), QPoint(static_cast<int>(std::ceil(x1)) - 1, static_cast<int>(std::ceil(y1)) - 1));
    }
    r = r.intersected(docRect());
    if (r.width() < 2 || r.height() < 2) return false;
    const img::Mask shape = poly.size() >= 3 ? img::Mask::polygon(w, h, poly, true) : img::Mask::rect(w, h, toRect(r));
    if (op == img::Mask::Op::Subtract && !objectSubtract) {
        combineSelection(shape, op, tr("Sélection d'objet"));
        return true;
    }
    std::vector<bool> inside;
    if (poly.size() >= 3) {
        inside.resize(static_cast<size_t>(r.width()) * r.height());
        for (int y = 0; y < r.height(); ++y)
            for (int x = 0; x < r.width(); ++x) inside[static_cast<size_t>(y) * r.width() + x] = shape.at(r.x() + x, r.y() + y) >= 128;
    }
    // Le calque actif n'a pas de pixels ici : rien à trouver, mais le geste garde son état (PhotoCraft #12861)
    if (const img::Layer* l = doc_.activeLayer(); !allLayers && l && l->hasPixels()) {
        std::vector<uint8_t> px(static_cast<size_t>(r.width()) * static_cast<size_t>(r.height()) * 4);
        l->pixels.readRect(toRect(r).translated(-l->x, -l->y), px.data(), static_cast<std::ptrdiff_t>(r.width()) * 4);
        bool bare = true;
        for (size_t i = 0; bare && i * 4 < px.size(); ++i) bare = px[i * 4 + 3] == 0 || (!inside.empty() && !inside[i]);
        if (bare) {
            commit(tr("Sélection d'objet"));
            return false;
        }
    }
    const auto region = img::objectSelect(smartSampler(doc_, allLayers), w, h, toRect(r), inside.empty() ? nullptr : &inside);
    if (!region) return false;
    combineSelection(regionMask(hardEdge ? *region : img::softenObjectEdge(*region, w, h), w, h), op, tr("Sélection d'objet"));
    return true;
}

std::string Session::sliceBaseName() const
{
    // Le nom du document sans extension, sans caractères interdits dans un nom de fichier
    QString n = title();
    if (const qsizetype dot = n.lastIndexOf(QLatin1Char('.')); dot > 0) n.truncate(dot);
    QString out;
    for (const QChar c : n) out += c.isLetterOrNumber() || c == QLatin1Char('-') || c == QLatin1Char('_') ? c : QLatin1Char('_');
    return out.isEmpty() ? std::string("Sans_titre") : out.toStdString();
}

std::vector<img::ResolvedSlice> Session::resolvedSlices() const
{
    return img::resolveSlices(doc_.bounds(), doc_.slices, sliceBaseName());
}

void Session::commitSlices(const QString& label)
{
    emit slicesChanged();
    commit(label);
}

void Session::colorGuide(img::Guide& g) const
{
    if (g.color || !guideColor_.isValid() || img::isArtboardGuide(doc_, g)) return;
    g.color = img::Rgba8{static_cast<uint8_t>(guideColor_.red()), static_cast<uint8_t>(guideColor_.green()), static_cast<uint8_t>(guideColor_.blue()), 255};
}

void Session::addGuide(const img::Guide& g, const QString& label)
{
    doc_.guides.push_back(g);
    colorGuide(doc_.guides.back());
    emit guidesChanged();
    if (!label.isEmpty()) commit(label);
}

void Session::moveGuide(int i, double position, const QString& label)
{
    if (i < 0 || i >= static_cast<int>(doc_.guides.size())) return;
    doc_.guides[static_cast<size_t>(i)].position = position;
    emit guidesChanged();
    if (!label.isEmpty()) commit(label);
}

void Session::setGuides(std::vector<img::Guide> guides, const QString& label)
{
    if (guides == doc_.guides) return;
    if (!label.isEmpty())
        for (img::Guide& g : guides)
            if (std::ranges::none_of(doc_.guides, [&g](const img::Guide& old) { return old.vertical == g.vertical && old.position == g.position; })) colorGuide(g);
    doc_.guides = std::move(guides);
    emit guidesChanged();
    if (!label.isEmpty()) commit(label);
}

void Session::removeGuides(std::vector<int> indices, const QString& label)
{
    std::sort(indices.begin(), indices.end(), std::greater<>());
    bool any = false;
    for (int i : indices)
        if (i >= 0 && i < static_cast<int>(doc_.guides.size())) {
            doc_.guides.erase(doc_.guides.begin() + i);
            any = true;
        }
    if (!any) return;
    emit guidesChanged();
    if (!label.isEmpty()) commit(label);
}

bool Session::slicesFromGuides()
{
    // Comme dans Photoshop : les tranches existantes sont remplacées par une tranche par case de la grille des
    // repères (bords du document compris)
    std::vector<int> xs{0, doc_.width()}, ys{0, doc_.height()};
    for (const img::Guide& g : doc_.guides) {
        const int v = static_cast<int>(std::lround(g.position));
        if (g.vertical && v > 0 && v < doc_.width()) xs.push_back(v);
        if (!g.vertical && v > 0 && v < doc_.height()) ys.push_back(v);
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    if (xs.size() == 2 && ys.size() == 2) return false;
    doc_.slices.clear();
    uint32_t id = 0;
    for (size_t j = 0; j + 1 < ys.size(); ++j)
        for (size_t i = 0; i + 1 < xs.size(); ++i) {
            img::Slice sl;
            sl.id = ++id;
            sl.rect = {xs[i], ys[j], xs[i + 1] - xs[i], ys[j + 1] - ys[j]};
            doc_.slices.push_back(sl);
        }
    selectedSlices_.clear();
    selectedAuto_.reset();
    commitSlices(tr("Tranches d'après les repères"));
    return true;
}

void Session::selectSlices(std::vector<uint32_t> ids, std::optional<QRect> autoRect)
{
    selectedSlices_ = std::move(ids);
    selectedAuto_ = selectedSlices_.empty() ? autoRect : std::nullopt;
    emit slicesChanged();
}

const img::Slice* Session::slice(uint32_t id) const
{
    for (const img::Slice& s : doc_.slices)
        if (s.id == id) return &s;
    return nullptr;
}

void Session::restoreSlices(std::vector<img::Slice> slices)
{
    doc_.slices = std::move(slices);
    emit slicesChanged();
}

bool Session::moveSlicesBy(QPoint delta, const QString& label)
{
    bool moved = false;
    for (img::Slice& s : doc_.slices)
        if (std::find(selectedSlices_.begin(), selectedSlices_.end(), s.id) != selectedSlices_.end() && !delta.isNull()) {
            s.rect.x += delta.x();
            s.rect.y += delta.y();
            if (s.origin == img::Slice::Origin::Layer) s.origin = img::Slice::Origin::User;
            moved = true;
        }
    if (!moved) return false;
    if (label.isEmpty()) emit slicesChanged();
    else commitSlices(label);
    return true;
}

bool Session::alignSlices(int mode)
{
    std::vector<img::Slice*> v;
    for (img::Slice& s : doc_.slices)
        if (std::find(selectedSlices_.begin(), selectedSlices_.end(), s.id) != selectedSlices_.end()) v.push_back(&s);
    if (v.size() < (mode < 6 ? 2u : 3u)) return false;
    const bool vertical = mode % 6 < 3; // haut, centre vertical, bas : déplacement vertical
    const int part = mode % 3;          // 0 : bord de début, 1 : centre, 2 : bord de fin
    const auto key = [&](const img::Slice* s) {
        const int a = vertical ? s->rect.y : s->rect.x, len = vertical ? s->rect.h : s->rect.w;
        return part == 0 ? 2 * a : part == 1 ? 2 * a + len : 2 * (a + len); // en demi-pixels
    };
    const auto shift = [&](img::Slice* s, int halfDelta) {
        const int d = halfDelta / 2;
        (vertical ? s->rect.y : s->rect.x) += d;
        if (d && s->origin == img::Slice::Origin::Layer) s->origin = img::Slice::Origin::User;
    };
    const std::vector<img::Slice> before = doc_.slices;
    if (mode < 6) {
        int target = key(v[0]);
        for (const img::Slice* s : v) target = part == 0 ? std::min(target, key(s)) : part == 2 ? std::max(target, key(s)) : target;
        if (part == 1) {
            // Centres : le milieu de l'ensemble
            int lo = INT32_MAX, hi = INT32_MIN;
            for (const img::Slice* s : v) {
                lo = std::min(lo, 2 * (vertical ? s->rect.y : s->rect.x));
                hi = std::max(hi, 2 * ((vertical ? s->rect.y + s->rect.h : s->rect.x + s->rect.w)));
            }
            target = (lo + hi) / 2;
        }
        for (img::Slice* s : v) shift(s, target - key(s));
    } else {
        // Répartir : les repères régulièrement espacés entre le premier et le dernier
        std::sort(v.begin(), v.end(), [&](const img::Slice* a, const img::Slice* b) { return key(a) < key(b); });
        const int first = key(v.front()), last = key(v.back());
        for (size_t i = 1; i + 1 < v.size(); ++i) {
            const int target = first + static_cast<int>(std::lround(static_cast<double>(last - first) * static_cast<double>(i) / static_cast<double>(v.size() - 1) / 2.0)) * 2;
            shift(v[i], target - key(v[i]));
        }
    }
    if (doc_.slices == before) return false;
    commitSlices(mode < 6 ? tr("Aligner les tranches") : tr("Répartir les tranches"));
    return true;
}

uint32_t Session::addSlice(QRect r, const QString& label)
{
    r = r.intersected(docRect());
    if (r.isEmpty()) return 0;
    img::Slice s;
    for (const img::Slice& o : doc_.slices) s.id = std::max(s.id, o.id);
    ++s.id;
    s.rect = toRect(r);
    doc_.slices.push_back(s);
    commitSlices(label);
    return s.id;
}

bool Session::setSliceRect(uint32_t id, QRect r, const QString& label)
{
    for (img::Slice& s : doc_.slices)
        if (s.id == id) {
            if (r.isEmpty()) return false;
            s.rect = toRect(r);
            if (s.origin == img::Slice::Origin::Layer) s.origin = img::Slice::Origin::User; // déplacée : elle ne suit plus le calque
            if (label.isEmpty()) emit slicesChanged();
            else commitSlices(label);
            return true;
        }
    return false;
}

bool Session::deleteSlice(uint32_t id)
{
    const auto it = std::find_if(doc_.slices.begin(), doc_.slices.end(), [id](const img::Slice& s) { return s.id == id; });
    if (it == doc_.slices.end()) return false;
    doc_.slices.erase(it);
    commitSlices(tr("Supprimer la tranche"));
    return true;
}

bool Session::clearSlices()
{
    if (doc_.slices.empty()) return false;
    doc_.slices.clear();
    commitSlices(tr("Effacer les tranches"));
    return true;
}

uint32_t Session::promoteSlice(QRect autoRect)
{
    return addSlice(autoRect, tr("Promouvoir la tranche"));
}

uint32_t Session::promoteSlice(const img::Slice& options)
{
    img::Slice s = options;
    s.rect = s.rect.intersected(doc_.bounds());
    if (s.rect.empty()) return 0;
    s.id = 0;
    for (const img::Slice& o : doc_.slices) s.id = std::max(s.id, o.id);
    ++s.id;
    s.origin = img::Slice::Origin::User;
    doc_.slices.push_back(s);
    commitSlices(tr("Modifier les options de tranche"));
    return s.id;
}

bool Session::setSliceOptions(uint32_t id, const img::Slice& options)
{
    for (img::Slice& s : doc_.slices)
        if (s.id == id) {
            img::Slice next = options;
            next.id = s.id;
            next.origin = s.origin;
            next.layerUid = s.layerUid;
            if (next.rect != s.rect && s.origin == img::Slice::Origin::Layer) next.origin = img::Slice::Origin::User;
            if (next == s) return false;
            s = next;
            commitSlices(tr("Modifier les options de tranche"));
            return true;
        }
    return false;
}

bool Session::canSliceLayer(const img::Layer& l) const
{
    return !l.background && std::ranges::none_of(doc_.slices, [&](const img::Slice& o) { return o.origin == img::Slice::Origin::Layer && o.layerUid == l.uid; });
}

uint32_t Session::layerBasedSlice()
{
    const auto rect = [this](const img::Layer& l) { return img::contentBounds(l).intersected(doc_.bounds()); };
    const img::Layer* l = doc_.activeLayer();
    if (!l || !canSliceLayer(*l) || rect(*l).empty()) return 0;
    // Le calque actif d'abord, puis chaque autre calque sélectionné ; si l'un d'eux ne peut pas en avoir, le calque actif seul
    // (PhotoCraft #30563)
    std::vector<int> from{doc_.active()};
    for (const int i : doc_.selectedLayers()) {
        if (i == doc_.active()) continue;
        if (!canSliceLayer(doc_.layer(i)) || rect(doc_.layer(i)).empty()) {
            from.resize(1);
            break;
        }
        from.push_back(i);
    }
    uint32_t id = 0;
    for (const img::Slice& o : doc_.slices) id = std::max(id, o.id);
    const uint32_t first = id + 1;
    for (const int i : from) {
        img::Slice s;
        s.id = ++id;
        s.origin = img::Slice::Origin::Layer;
        s.layerUid = doc_.layer(i).uid;
        s.rect = rect(doc_.layer(i));
        doc_.slices.push_back(s);
    }
    commitSlices(from.size() > 1 ? tr("Nouvelles tranches d'après des calques") : tr("Nouvelle tranche d'après un calque"));
    return first;
}

bool Session::reorderSlice(uint32_t id, SliceOrder order)
{
    auto& v = doc_.slices;
    // L'ordre des tranches utilisateur entre elles : une tranche d'après un calque ne compte pas (PhotoCraft #26575)
    std::vector<size_t> users;
    for (size_t k = 0; k < v.size(); ++k)
        if (v[k].origin == img::Slice::Origin::User) users.push_back(k);
    const auto it = std::ranges::find_if(users, [&](size_t k) { return v[k].id == id; });
    if (it == users.end()) return false;
    const size_t at = static_cast<size_t>(it - users.begin()), top = users.size() - 1;
    const size_t next = order == SliceOrder::Front ? top : order == SliceOrder::Forward ? std::min(at + 1, top) : order == SliceOrder::Backward && at > 0 ? at - 1 : 0;
    if (next == at) return false;
    const size_t i = users[at], to = users[next];
    img::Slice s = v[i];
    v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
    v.insert(v.begin() + static_cast<std::ptrdiff_t>(to), s);
    const QString labels[] = {tr("Mettre la tranche au premier plan"), tr("Avancer la tranche"), tr("Reculer la tranche"), tr("Mettre la tranche à l'arrière-plan")};
    commitSlices(labels[static_cast<int>(order)]);
    return true;
}

bool Session::canCombineSlices() const
{
    if (slicesLocked_ || selectedSlices_.size() != 2) return false;
    return std::ranges::all_of(selectedSlices_, [this](uint32_t id) {
        const img::Slice* s = slice(id);
        return s && s->origin == img::Slice::Origin::User;
    });
}

bool Session::combineSlices()
{
    if (!canCombineSlices()) return false;
    auto& v = doc_.slices;
    const auto chosen = [this](const img::Slice& s) { return std::ranges::find(selectedSlices_, s.id) != selectedSlices_.end(); };
    const auto lower = std::ranges::find_if(v, chosen);
    const auto upper = std::find_if(lower + 1, v.end(), chosen);
    lower->rect = lower->rect.united(upper->rect);
    const uint32_t kept = lower->id;
    v.erase(upper);
    selectSlices({kept});
    commitSlices(tr("Combiner les tranches"));
    return true;
}

std::optional<std::vector<img::Slice>> Session::dividedSlices(uint32_t id, const std::vector<int>& xs, const std::vector<int>& ys) const
{
    std::vector<img::Slice> v = doc_.slices;
    const auto it = std::find_if(v.begin(), v.end(), [id](const img::Slice& s) { return s.id == id; });
    if (it == v.end()) return std::nullopt;
    const img::Slice base = *it;
    const img::Rect r = base.rect;
    std::vector<int> cx{0}, cy{0};
    for (int x : xs)
        if (x > cx.back() && x < r.w) cx.push_back(x);
    for (int y : ys)
        if (y > cy.back() && y < r.h) cy.push_back(y);
    cx.push_back(r.w);
    cy.push_back(r.h);
    if (cx.size() == 2 && cy.size() == 2) return std::nullopt;
    if ((cx.size() - 1) * (cy.size() - 1) > 10000) return std::nullopt; // refusé d'un bloc (PhotoCraft #1020)
    uint32_t next = 0;
    for (const img::Slice& o : v) next = std::max(next, o.id);
    std::vector<img::Slice> parts;
    for (size_t j = 0; j + 1 < cy.size(); ++j)
        for (size_t i = 0; i + 1 < cx.size(); ++i) {
            img::Slice p = base;
            p.rect = {r.x + cx[i], r.y + cy[j], cx[i + 1] - cx[i], cy[j + 1] - cy[j]};
            p.origin = img::Slice::Origin::User;
            p.id = (i == 0 && j == 0) ? base.id : ++next;
            if (i || j) p.name.clear();
            parts.push_back(p);
        }
    const auto at = v.erase(it);
    v.insert(at, parts.begin(), parts.end());
    return v;
}

bool Session::divideSlice(uint32_t id, const std::vector<int>& xs, const std::vector<int>& ys)
{
    auto next = dividedSlices(id, xs, ys);
    if (!next) return false;
    doc_.slices = std::move(*next);
    commitSlices(tr("Diviser les tranches"));
    return true;
}

void Session::previewSlices(std::vector<img::Slice> slices)
{
    doc_.slices = std::move(slices);
    emit slicesChanged();
}

// Verrous du calque i et des groupes qui le contiennent ; celui de la position d'un plan de travail ne tient que le plan
bool Session::pickable(int i, LayerPick pick) const
{
    if (pick == LayerPick::Any) return true;
    if (doc_.layer(i).background && pick == LayerPick::Movable) return !moveLocked(i);
    for (int k = i; k >= 0; k = doc_.parentOf(k)) {
        const unsigned locks = doc_.layer(k).locks;
        if (locks & img::LockAll) return false;
        if (pick == LayerPick::Movable && (locks & img::LockPosition) && !(k != i && doc_.layer(k).artboard)) return false;
    }
    return true;
}

// Le calque, ou le groupe le plus extérieur qui le contient, dans son plan de travail
int Session::outerGroup(int i) const
{
    for (int g = doc_.parentOf(i); g >= 0 && !doc_.layer(g).artboard; g = doc_.parentOf(g)) i = g;
    return i;
}

// Un calque de couleur unie se voit-il dans area à travers son masque de fusion ? Vrai pour tout autre calque : un calque de
// pixels compte aussi là où son masque le cache, un dégradé, un motif et un masque vectoriel de même (PhotoCraft #28546)
static bool showsThroughMask(const img::Layer& l, img::Rect canvas, img::Rect area)
{
    if (!l.fill || l.fill->kind != img::FillContent::Kind::Solid || l.vmask || !l.mask || !l.mask->shown()) return true;
    if (l.mask->any([](const img::LayerMask& m) { return m.enabled && m.density < 1; })) return true;
    std::vector<float> row(static_cast<size_t>(area.w));
    for (int y = area.y; y < area.bottom(); ++y) {
        img::readEffectiveMaskRow(*l.mask, canvas, area.x, y, area.w, row.data());
        if (std::ranges::any_of(row, [](float v) { return v > 0; })) return true;
    }
    return false;
}

bool Session::selectLayersIn(QRectF area, bool group, bool add, LayerPick pick)
{
    const QRect r = area.normalized().toAlignedRect();
    std::vector<int> hits; // du haut vers le bas
    for (int i = doc_.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc_.layer(i);
        if (l.group || l.filterLayer || l.isAdjustment() || l.background || !doc_.shown(i) || !pickable(i, pick)) continue;
        QRect b = toQRect(img::contentBounds(l));
        if (l.fill && !l.shape) b = docRect();
        if (const int board = img::artboardOf(doc_, i); board >= 0) {
            const img::Rect& a = doc_.layer(board).artboard->rect;
            b = b.intersected(toQRect(a));
        }
        if (b.isEmpty() || !b.intersects(r) || !showsThroughMask(l, doc_.bounds(), toRect(b.intersected(r)))) continue;
        const int hit = group ? outerGroup(i) : i;
        if (std::ranges::find(hits, hit) == hits.end()) hits.push_back(hit);
    }
    if (hits.empty()) return false;
    std::vector<int> all = hits;
    if (add)
        for (int i : doc_.selectedLayers())
            if (std::ranges::find(all, i) == all.end()) all.push_back(i);
    doc_.setActive(hits.front());
    for (int i : all) doc_.setLayerSelected(i, i != hits.front());
    editingMask_ = false;
    history_.updateTarget(doc_);
    emit layersChanged();
    return true;
}

int Session::layerAt(QPoint p, bool group, LayerPick pick) const
{
    for (int i = doc_.layerCount() - 1; i >= 0; --i)
        if (hitsLayer(i, p, pick)) return group ? outerGroup(i) : i;
    return -1;
}

std::vector<int> Session::layersAt(QPoint p) const
{
    std::vector<int> hits;
    for (int i = doc_.layerCount() - 1; i >= 0; --i)
        if (!doc_.layer(i).background && !doc_.layer(i).positionLocked() && hitsLayer(i, p, LayerPick::Movable)) hits.push_back(i);
    return hits;
}

QRect Session::wholeBounds(int i) const
{
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).background) return {};
    const img::Layer& l = doc_.layer(i);
    if (l.group && !l.artboard) {
        QRect all;
        for (int k : doc_.childrenOf(i)) all = all.united(wholeBounds(k));
        return all;
    }
    // Un réglage n'a pas d'étendue, sauf celle de son masque
    if (l.isAdjustment()) {
        if (!l.mask) return {};
        if (l.mask->composed() || l.mask->inverted) return toQRect(img::maskShapeBounds(*l.mask).value_or(img::Rect()));
        return toQRect(img::coverageBounds(*l.mask));
    }
    return layerOutline(i);
}

QRect Session::layerOutline(int i) const
{
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).background) return {};
    const img::Layer& l = doc_.layer(i);
    if (l.artboard) return toQRect(l.artboard->rect);
    if (l.group) {
        QRect all;
        for (int k : doc_.childrenOf(i))
            if (doc_.layer(k).visible) all = all.united(layerOutline(k));
        return all;
    }
    if (l.filterLayer || l.isAdjustment()) return {};
    if (l.fill && !l.shape) return docRect();
    if (l.shape && l.vmask) return toQRect(img::shapeFrame(l, doc_.color.format.sample, doc_.bounds())); // une forme n'a pas de pixels
    return toQRect(img::contentBounds(l));
}

// Ce que montre à p le calque i, masques compris (0 à 255)
static int coverageAt(const img::Document& doc, const img::Layer& l, QPoint p)
{
    int a = l.hasPixels() ? l.pixelAt(p.x(), p.y()).a : 255;
    if (a && l.vmask && l.vmask->enabled) {
        const auto aligned = img::alignedShapeMask(l);
        const std::vector<uint8_t> cov = img::vectorMaskCoverage(aligned ? *aligned : *l.vmask, {p.x(), p.y(), 1, 1});
        a = a * (cov.empty() ? 0 : cov[0]) / 255;
    }
    if (a && l.mask && l.mask->shown())
        // Densité et contour progressif compris, comme à l'affichage (PhotoCraft #4153)
        a = a * (l.mask->composed() || img::maskAdjusted(*l.mask) ? qRound(255 * img::effectiveMaskValue(*l.mask, doc.bounds(), p.x(), p.y())) : l.mask->value(p.x(), p.y())) / 255;
    return a;
}

// Ce que le calque i peint à p se voit-il ? Les masques des groupes autour de lui le laissent passer et, s'il est écrêté (ou un
// groupe autour), sa base y a des pixels (PhotoCraft #27052). Un groupe pris pour base compte partout
static bool showsAt(const img::Document& doc, int i, QPoint p)
{
    for (int k = i; k >= 0; k = doc.parentOf(k)) {
        if (k != i && !doc.layer(k).artboard && coverageAt(doc, doc.layer(k), p) <= 0) return false;
        if (!doc.layer(k).clipped) continue;
        const auto siblings = doc.childrenOf(doc.parentOf(k));
        auto at = std::find(siblings.begin(), siblings.end(), k);
        while (at != siblings.begin() && doc.layer(*at).clipped) --at;
        const img::Layer& base = doc.layer(*at);
        if (base.clipped || base.group || base.isAdjustment() || base.filterLayer) continue;
        if (base.fill && !base.shape && !doc.bounds().contains(p.x(), p.y())) return false;
        if (coverageAt(doc, base, p) <= 0) return false;
    }
    return true;
}

bool Session::hitsLayer(int i, QPoint p, LayerPick pick) const
{
    const bool outside = !docRect().contains(p);
    const img::Layer& l = doc_.layer(i);
    if (l.group || l.filterLayer || l.isAdjustment() || !doc_.shown(i)) return false;
    if (outside && l.fill && !l.shape) return false; // un calque de remplissage s'arrête au canevas (PhotoCraft)
    if (!pickable(i, pick)) return false;
    // Un plan de travail coupe ses calques
    const int board = img::artboardOf(doc_, i);
    if (board >= 0 && !doc_.layer(board).artboard->rect.contains(p.x(), p.y())) return false;
    if (pick == LayerPick::Movable && doc_.movesInks(i)) return !outside; // l'image est dans les encres
    int a = coverageAt(doc_, l, p);
    // Un texte se prend aussi entre ses lettres
    if (a <= 0 && pick != LayerPick::Any && l.text && img::contentBounds(l).contains(p.x(), p.y())) a = 255;
    return a > 0 && showsAt(doc_, i, p);
}

bool Session::canAlign(bool toCanvas) const
{
    return img::canAlignLayers(doc_, doc_.selectedLayers(), toCanvas);
}

bool Session::canDistribute() const
{
    return img::canDistributeLayers(doc_, doc_.selectedLayers());
}

bool Session::alignLayers(int edge, QString* message, bool toCanvas)
{
    static const char* labels[6] = {QT_TR_NOOP("Aligner les bords supérieurs"), QT_TR_NOOP("Aligner les centres verticaux"),
                                    QT_TR_NOOP("Aligner les bords inférieurs"), QT_TR_NOOP("Aligner les bords gauches"),
                                    QT_TR_NOOP("Aligner les centres horizontaux"), QT_TR_NOOP("Aligner les bords droits")};
    const img::AlignResult r = img::alignLayers(doc_, doc_.selectedLayers(), static_cast<img::AlignEdge>(std::clamp(edge, 0, 5)), toCanvas);
    if (!r.ok) {
        if (message) *message = QString::fromStdString(r.error);
        return false;
    }
    if (!r.moved) return false;
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr(labels[std::clamp(edge, 0, 5)]));
    return true;
}

bool Session::distributeLayers(int kind, QString* message)
{
    const img::AlignResult r = img::distributeLayers(doc_, doc_.selectedLayers(), std::clamp(kind, 0, 7));
    if (!r.ok) {
        if (message) *message = QString::fromStdString(r.error);
        return false;
    }
    if (r.moved) {
        emit pixelsChanged(docRect());
        emit layersChanged();
    }
    static const char* labels[8] = {QT_TR_NOOP("Répartir les bords supérieurs"), QT_TR_NOOP("Répartir les centres verticaux"),
                                    QT_TR_NOOP("Répartir les bords inférieurs"), QT_TR_NOOP("Répartir les bords gauches"),
                                    QT_TR_NOOP("Répartir les centres horizontaux"), QT_TR_NOOP("Répartir les bords droits"),
                                    QT_TR_NOOP("Répartir horizontalement"), QT_TR_NOOP("Répartir verticalement")};
    commit(tr(labels[std::clamp(kind, 0, 7)]));
    return true;
}

std::optional<img::Mask> Session::focusAreaMask(float range, float noise, bool soften) const
{
    if (focusAreaSelectsNothing()) return std::nullopt;
    const auto region = img::focusArea(smartSampler(doc_, focusAreaMerged()), doc_.width(), doc_.height(), range, noise);
    if (!region) return std::nullopt;
    img::Mask m = regionMask(*region, doc_.width(), doc_.height());
    if (soften) m = img::featherSelection(m, 1.0f, false);
    return m;
}

bool Session::focusAreaMerged() const
{
    if (grayTarget() || !allColorsTargeted()) return true;
    const img::Layer* l = doc_.activeLayer();
    return l && l->hasPixels() && doc_.hasSelection() && !img::hasContent(*l);
}

bool Session::focusAreaSelectsNothing() const
{
    return plainGroupActive() && !doc_.hasSelection() && !focusAreaMerged();
}

bool Session::plainGroupActive() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->group && !l->artboard && !l->frame;
}

bool Session::plainGroupTargeted(bool allLayers) const { return !allLayers && plainGroupActive() && !grayTarget() && allColorsTargeted(); }

bool Session::selectSky(bool allLayers)
{
    const auto region = img::selectSky(smartSampler(doc_, allLayers), doc_.width(), doc_.height());
    if (!region) return false;
    setSelection(regionMask(*region, doc_.width(), doc_.height()), tr("Ciel"));
    return true;
}

bool Session::selectSubject(bool allLayers)
{
    const auto region = img::selectSubject(smartSampler(doc_, allLayers), doc_.width(), doc_.height());
    if (!region) return false;
    setSelection(regionMask(*region, doc_.width(), doc_.height()), tr("Sujet"));
    return true;
}

bool Session::canRemoveBackground() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->hasPixels() && !l->text && !l->shape && !l->artboard;
}

// Supprimer l'arrière-plan (PhotoCraft, cutout_cmds.rs) : Sujet dans les pixels du calque seul, bord légèrement amélioré, puis
// masque de fusion, en une étape. Les pixels et les verrous restent : même Tout verrouiller ne l'empêche pas (#23448)
bool Session::removeBackground()
{
    if (!canRemoveBackground()) return false;
    beforeTargetChange();
    img::Layer layer = *doc_.activeLayer();
    if (layer.smart && img::contentBounds(layer).empty()) img::renderSmartObject(layer); // son rendu fait partie de l'étape
    const img::Rect canvas = doc_.bounds(), content = img::contentBounds(layer).intersected(canvas);
    if (content.empty()) return false;
    // Le sujet se cherche dans l'étendue du calque : une photo plus petite que l'image serait sinon elle-même le sujet (#8235)
    const auto within = [&](img::Rect area) -> img::QuickSampler {
        return [&layer, area](img::Rect r, std::vector<std::array<float, 4>>& out) {
            std::vector<uint8_t> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
            layer.pixels.readRect(r.translated(area.x - layer.x, area.y - layer.y), px.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
            out.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
            for (size_t i = 0; i < out.size(); ++i) {
                const uint8_t* p = &px[i * 4];
                const float a = p[3] / 255.0f;
                for (int c = 0; c < 3; ++c) out[i][static_cast<size_t>(c)] = p[3] ? std::min(1.0f, p[c] / 255.0f / a) : 0.0f;
                out[i][3] = a;
            }
        };
    };
    const img::Rect area = layer.background ? canvas : content;
    const img::QuickSampler sampler = within(area);
    img::QuickRegion found;
    if (auto region = img::selectSubject(sampler, area.w, area.h)) {
        constexpr img::RefineParams kEdge{.radius = 2, .smartRadius = true, .smooth = 10, .feather = 0.5f, .contrast = 10, .shiftEdge = 0};
        const img::Mask edge = img::refineMask(sampler, regionMask(*region, area.w, area.h), kEdge);
        if (edge.empty()) return false;
        found.bounds = area;
        found.coverage.resize(static_cast<size_t>(area.w) * static_cast<size_t>(area.h));
        for (int y = 0; y < area.h; ++y) edge.readRow(y, 0, area.w, &found.coverage[static_cast<size_t>(y) * static_cast<size_t>(area.w)]);
    } else {
        // Un objet uni et opaque qui remplit son étendue n'a plus de fond autour de lui : la transparence du reste de l'image en
        // est un. S'il s'y trouve, le masque garde son bord exact (#19672) ; une photo opaque, elle, reste refusée (#20460)
        if (area == canvas) return false;
        std::vector<std::array<float, 4>> row;
        std::optional<std::array<float, 4>> first;
        for (int y = 0; y < area.h; ++y) {
            sampler({0, y, area.w, 1}, row);
            if (!first) first = row.front();
            for (const auto& p : row)
                for (size_t c = 0; c < 4; ++c)
                    if (c == 3 ? p[3] < 1 : std::abs(p[c] - (*first)[c]) > 1.5f / 255) return false;
        }
        const auto wide = img::selectSubject(within(canvas), canvas.w, canvas.h);
        if (!wide) return false;
        const img::Mask seen = regionMask(*wide, canvas.w, canvas.h);
        bool touches = false;
        for (int y = area.y; y < area.bottom() && !touches; ++y)
            for (int x = area.x; x < area.right() && !touches; ++x) touches = seen.at(x, y) >= 128;
        if (!touches) return false;
        found.bounds = area;
        found.coverage.assign(static_cast<size_t>(area.w) * static_cast<size_t>(area.h), 255);
    }
    unlockBackground(layer); // l'arrière-plan n'a pas de masque : il devient « Calque 0 »
    layer.mask = img::maskFromSelection(regionMask(found, canvas.w, canvas.h), true);
    *doc_.activeLayer() = std::move(layer);
    if (doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    editingMask_ = true; // le nouveau masque devient la cible (#19673)
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer l'arrière-plan"));
    return true;
}

// Calque › Masquer tous les objets (règle de PhotoCraft) : les objets trouvés dans le calque (l'image fusionnée pour
// un calque sans pixels) deviennent son masque de fusion, qui remplace l'ancien
bool Session::maskAllObjects()
{
    const img::Layer* active = doc_.activeLayer();
    if (!active || (active->allLocks() & img::LockAll)) return false;
    const auto region = img::selectSubject(smartSampler(doc_, false), doc_.width(), doc_.height());
    if (!region) return false;
    img::Layer& layer = *doc_.activeLayer();
    unlockBackground(layer); // l'arrière-plan n'a pas de masque : il devient « Calque 0 »
    layer.mask = img::maskFromSelection(regionMask(*region, doc_.width(), doc_.height()), true);
    editingMask_ = true;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Masquer tous les objets"));
    return true;
}

bool Session::objectSelectionAt(QPointF p, bool allLayers, img::Mask::Op op, bool hardEdge, const img::QuickRegion* region)
{
    std::optional<img::QuickRegion> found;
    const int w = doc_.width(), h = doc_.height();
    // Un groupe n'a pas de pixels : le clic prend tout le document, pas un objet de l'image fusionnée (PhotoCraft #12863)
    const bool group = plainGroupTargeted(allLayers);
    if (group) region = nullptr;
    if (!region && !group) {
        found = img::objectAt(smartSampler(doc_, allLayers), doc_.width(), doc_.height(), static_cast<float>(p.x()), static_cast<float>(p.y()));
        if (found) region = &*found;
    }
    if (!region) {
        const img::Layer* l = doc_.activeLayer();
        if (grayTarget() || !allColorsTargeted() || !docRect().contains(QPoint(static_cast<int>(std::floor(p.x())), static_cast<int>(std::floor(p.y()))))) return false;
        if (group) found = img::wholeObjectArea(w, h);
        else if (!allLayers && l && l->hasPixels() && !l->smart && !l->text && !l->shape)
            found = img::objectAreaAt(*l, doc_.color, w, h, static_cast<int>(std::floor(p.x())), static_cast<int>(std::floor(p.y())));
        if (!found) return false;
        combineSelection(regionMask(*found, w, h), op, tr("Sélection d'objet")); // « Contour net » décoché ne change pas ces zones
        return true;
    }
    combineSelection(regionMask(hardEdge ? *region : img::softenObjectEdge(*region, w, h), w, h), op, tr("Sélection d'objet"));
    return true;
}

bool Session::quickSelection(const std::vector<QPointF>& points, float size, bool allLayers, img::Mask::Op op, bool enhanceEdge)
{
    if (points.empty()) return false;
    const auto* layer = doc_.activeLayer();
    const bool layerAlpha = !allLayers && layer && layer->hasPixels() && doc_.color.format.plainRgb8();
    // Un groupe actif, sans « Échantillonner tous les calques », n'a pas de pixels : le trait garde le disque de la pointe au lieu
    // d'une forme de l'image fusionnée (PhotoCraft #12933)
    const auto sampler = !allLayers && plainGroupActive() ? img::QuickSampler([](img::Rect r, std::vector<std::array<float, 4>>& out) {
        out.assign(static_cast<size_t>(r.w) * static_cast<size_t>(r.h), {0, 0, 0, 1});
    }) : smartSampler(doc_, allLayers);
    std::vector<std::pair<float, float>> pts;
    for (const QPointF& p : points) pts.emplace_back(static_cast<float>(p.x()), static_cast<float>(p.y()));
    const auto region = img::quickSelect(sampler, doc_.width(), doc_.height(), pts, size, layerAlpha);
    if (!region) {
        // Un clic sur la table de montage désélectionne, sauf en soustraction (PhotoCraft #12931).
        if (op == img::Mask::Op::Subtract || std::ranges::any_of(points, [&](QPointF p) {
                return p.x() >= 0 && p.x() < doc_.width() && p.y() >= 0 && p.y() < doc_.height();
            })) return false;
        if (doc_.hasSelection()) setSelection(img::Mask(doc_.width(), doc_.height()), tr("Sélection rapide"));
        else commit(tr("Sélection rapide"));
        return true;
    }
    auto mask = regionMask(*region, doc_.width(), doc_.height());
    if (enhanceEdge) mask = img::enhanceQuickSelection(sampler, mask);
    if (mask.empty()) return false;
    // Sans « Échantillonner tous les calques », sur un calque de pixels ou de texte dont les pixels sont visés, la
    // sélection laisse de côté les pixels transparents du calque, dans tous les modes (PhotoCraft #12919)
    if (!allLayers && layer && !grayTarget() && layer->hasPixels() && !layer->smart && !layer->shape && !layer->fill && !layer->group &&
        colorTarget() == static_cast<uint8_t>((1 << img::alphaBase(doc_)) - 1)) {
        const int w = doc_.width(), h = doc_.height();
        std::vector<uint8_t> alpha(static_cast<size_t>(w) * h), row(static_cast<size_t>(w) * 4);
        for (int y = 0; y < h; ++y) {
            std::ranges::fill(row, uint8_t{0});
            layer->pixels.readRect({-layer->x, y - layer->y, w, 1}, row.data(), static_cast<std::ptrdiff_t>(w) * 4);
            for (int x = 0; x < w; ++x) alpha[static_cast<size_t>(y) * w + x] = row[static_cast<size_t>(x) * 4 + 3] ? 255 : 0;
        }
        const img::Mask opaque = img::Mask::fromBytes(w, h, alpha.data(), w);
        img::Mask result = doc_.hasSelection() ? doc_.selection() : img::Mask(w, h);
        result.combine(mask, op);
        result.combine(opaque, img::Mask::Op::Intersect);
        makeSelection(std::move(result), tr("Sélection rapide"));
        return true;
    }
    combineSelection(mask, op, tr("Sélection rapide"));
    return true;
}

void Session::modifySelection(Modify kind, double value, bool atCanvasBounds)
{
    if (!doc_.hasSelection()) return;
    const img::Mask& m = doc_.selection();
    const int r = static_cast<int>(std::lround(value));
    switch (kind) {
    case Modify::Border: setSelection(img::borderSelection(m, r), tr("Cadre")); break;
    case Modify::Smooth: setSelection(img::smoothSelection(m, r, atCanvasBounds), tr("Lisser")); break;
    case Modify::Expand: setSelection(img::expandSelection(m, r, atCanvasBounds), tr("Dilater")); break;
    case Modify::Contract:
        // Aux limites de la zone de travail, le retrait part du vrai contour, même hors de l'image : là où il la traverse, il n'y
        // a pas de bord (PhotoCraft #26970)
        if (const auto known = atCanvasBounds ? wholeOutlineOf(m) : std::nullopt) {
            img::Mask whole = img::contractSelection(known->whole, r, true);
            img::Mask shown = img::placeMask(whole, known->origin.x(), known->origin.y(), doc_.width(), doc_.height());
            const QPoint origin = known->origin;
            setSelection(std::move(shown), tr("Contracter"));
            if (doc_.hasSelection()) keepWholeOutline(std::move(whole), origin, doc_.selection());
            break;
        }
        setSelection(img::contractSelection(m, r, atCanvasBounds), tr("Contracter"));
        break;
    case Modify::Feather: setSelection(img::featherSelection(m, static_cast<float>(value), atCanvasBounds), tr("Contour progressif")); break;
    }
}

void Session::growSelection(int tolerance, bool allLayers, bool contiguous)
{
    if (!doc_.hasSelection()) return;
    // Comme la baguette magique : le calque actif, ou l'image fusionnée
    const img::Layer* layer = doc_.activeLayer();
    // Etendre lit le calque actif : un groupe n'a pas de pixels, tout le canevas est donc de la même couleur. Un plan de
    // travail montre l'image (PhotoCraft #31857)
    if (contiguous && !allLayers && layer && layer->group && !layer->artboard) {
        const img::Rect r = doc_.bounds();
        bool half = false;
        for (int y = 0; y < r.h && !half; ++y)
            for (int x = 0; x < r.w && !half; ++x) half = doc_.selection().at(x, y) >= 128;
        if (half) setSelection(img::Mask::rect(r.w, r.h, r), tr("Etendre"));
        return;
    }
    QImage sample(doc_.width(), doc_.height(), QImage::Format_RGBA8888_Premultiplied);
    sample.fill(Qt::transparent);
    if (allLayers || !layer || layer->group) doc_.composite(doc_.bounds(), sample.bits(), sample.bytesPerLine());
    else layer->pixels.readRect(doc_.bounds().translated(-layer->x, -layer->y), sample.bits(), sample.bytesPerLine());
    setSelection(img::growSelection(doc_.selection(), sample.constBits(), sample.bytesPerLine(), tolerance, contiguous),
                 contiguous ? tr("Etendre") : tr("Généraliser"));
}

void Session::selectAll()
{
    // Le calque actif dans un plan de travail, ou ce plan : lui seul, s'il touche encore le canevas (PhotoCraft #10258)
    const int board = doc_.hasActive() ? img::artboardOf(doc_, doc_.active()) : -1;
    const img::Rect r = board >= 0 ? doc_.layer(board).artboard->rect.intersected(doc_.bounds()) : img::Rect{};
    if (!r.empty()) setSelection(img::Mask::rect(doc_.width(), doc_.height(), r), tr("Tout sélectionner"));
    else setSelection(img::Mask::all(doc_.width(), doc_.height()), tr("Sélectionner la zone de travail")); // (#31841)
    if (doc_.hasSelection()) forgetWholeOutline(doc_.selection()); // rien ne dépasse
}

void Session::deselect()
{
    setSelection({}, tr("Désélectionner"));
}

void Session::reselect()
{
    if (!canReselect()) return;
    img::Mask mask = lastSelection_;
    if (mask.width() != doc_.width() || mask.height() != doc_.height()) // prise avant un changement de taille : ce qui tient dans l'image
        mask = img::transformedMask(mask, {}, img::Resample::Nearest, doc_.width(), doc_.height());
    if (!mask.empty()) setSelection(std::move(mask), tr("Resélectionner"));
}

void Session::invertSelection()
{
    if (!doc_.hasSelection()) return;
    img::Mask m = doc_.selection();
    m.invert();
    setSelection(std::move(m), tr("Intervertir la sélection"));
}

// ---------------------------------------------------------------- presse-papiers

QImage Session::copyImage(bool merged, QPoint* topLeft) const
{
    const img::Layer* layer = doc_.activeLayer();
    // Copier avec fusion n'a pas besoin d'un calque actif (PhotoCraft)
    if ((!layer && !merged && !grayTarget()) || (!doc_.hasSelection() && (merged || !canCopyWholeTarget()))) return {};
    const img::Mask area = copyArea();
    const img::Rect r = area.bounds();
    QImage out(r.w, r.h, QImage::Format_RGBA8888_Premultiplied);
    if (out.isNull()) return {};
    if (merged) doc_.composite(r, out.bits(), out.bytesPerLine());
    else if (grayTarget()) { // le masque ou la couche alpha, en gris
        const img::Plane* g = const_cast<Session*>(this)->paintTarget();
        g->pixels.readRect(r.translated(-g->x, -g->y), out.bits(), out.bytesPerLine());
    }
    else layer->pixels.readRect(r.translated(-layer->x, -layer->y), out.bits(), out.bytesPerLine());
    img::maskPixels(out.bits(), r, out.bytesPerLine(), area);
    // Une sélection rectangulaire nette, plus petite que la zone de travail, garde sa marge transparente (PhotoCraft
    // #12522) ; Tout sélectionner et les sélections progressives ou irrégulières prennent les bornes des pixels copiés
    const bool marquee = r != doc_.bounds() && area.sharpRect();
    if (!marquee) {
        int x0 = r.w, y0 = r.h, x1 = -1, y1 = -1;
        for (int y = 0; y < r.h; ++y) {
            const uchar* line = out.constScanLine(y);
            for (int x = 0; x < r.w; ++x)
                if (line[x * 4 + 3]) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
        }
        if (x1 < 0) return {};
        if (x0 > 0 || y0 > 0 || x1 < r.w - 1 || y1 < r.h - 1) out = out.copy(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
        if (topLeft) *topLeft = QPoint(r.x + x0, r.y + y0);
        return out;
    }
    if (topLeft) *topLeft = QPoint(r.x, r.y);
    return out;
}

static QPoint pastePosition(const Session::PastePlacement& p, const img::Layer& layer, QSize size, QRect canvas, QRect selection, bool masked, bool free, bool channel = false);
static std::optional<QPoint> canvasCentre(const Session::PastePlacement& p, const img::Rect& ink, const img::Document& doc);
static QPoint resizedPlace(const Session::PastePlacement& p, const img::Rect& ink, const img::Document& doc);
static bool plainPixels(const img::Layer& l) { return l.hasPixels() && !l.text && !l.smart && !l.shape && !l.video; }

bool Session::canCopyLayers() const { return !doc_.hasSelection() && doc_.activeLayer() && canPasteLayers(true); }
bool Session::canCopyWholeTarget() const
{
    if (doc_.hasSelection() || allInks()) return false;
    const img::Layer* l = doc_.activeLayer();
    return grayTarget() || (colorsTargeted() && l && l->hasPixels());
}
img::Mask Session::copyArea() const { return doc_.hasSelection() ? doc_.selection() : img::Mask::all(doc_.width(), doc_.height()); }
bool Session::canPasteLayers(bool whole) const { return (!grayTarget() || pastesAboveAdjustment() || (whole && layersPassMask())) && !colorsTargeted() && layerModeRefusal().isEmpty(); }

bool Session::copiedAsLayer(const img::Document& copied)
{
    return copied.layerCount() == 1 && (plainPixels(copied.layer(0)) || copied.layer(0).text);
}

std::optional<std::pair<uint64_t, QPoint>> Session::copiedBoard() const
{
    int board = -1;
    for (const int i : doc_.selectedBlocks()) {
        const int at = doc_.layer(i).artboard ? -1 : img::artboardOf(doc_, i);
        if (at < 0 || (board >= 0 && at != board)) return std::nullopt;
        board = at;
    }
    if (board < 0) return std::nullopt;
    const img::Rect& r = doc_.layer(board).artboard->rect;
    return std::pair{doc_.layer(board).uid, QPoint(r.x, r.y)};
}

std::shared_ptr<const img::Document> Session::copyLayers(QImage* image, QPoint* topLeft, img::PixelClip* exact) const
{
    if (!canCopyLayers()) return {};
    const std::vector<int> blocks = doc_.selectedBlocks();
    std::vector<img::Layer> copies;
    for (const int i : blocks) {
        for (int k = doc_.subtreeStart(i); k <= i; ++k) {
            copies.push_back(doc_.layer(k));
            copies.back().depth -= doc_.depth(i);
        }
        img::Layer& l = copies.back();
        l.fromArtboard = l.group && !l.artboard && doc_.inArtboard(i); // PhotoCraft #26256
        if (l.background) { // un calque ordinaire, qui garde son nom s'il est seul
            l.background = false;
            l.locks = 0;
            if (blocks.size() > 1) l.name = tr("Calque 0").toStdString();
        }
        if (l.clipped) { // écrêté, il ne le reste qu'avec sa base (PhotoCraft #9736)
            int base = doc_.siblingBelow(i);
            while (base >= 0 && doc_.layer(base).clipped) base = doc_.siblingBelow(base);
            if (std::ranges::find(blocks, base) == blocks.end()) l.clipped = false;
        }
    }
    auto out = std::make_shared<img::Document>(doc_.width(), doc_.height());
    out->color = doc_.color;
    out->resolution = doc_.resolution;
    out->light = doc_.light;
    out->textStyles = doc_.textStyles;
    if (!out->insertLayers(std::move(copies))) return {};
    // Un calque de pixels donne les siens ; les autres, ce qu'ils montrent
    const img::Rect canvas = out->bounds();
    QImage all(canvas.w, canvas.h, QImage::Format_RGBA8888_Premultiplied);
    if (all.isNull()) return {};
    const bool plain = out->layerCount() == 1 && plainPixels(out->layer(0));
    if (plain) {
        const img::Layer& l = out->layer(0);
        l.pixels.readRect(canvas.translated(-l.x, -l.y), all.bits(), all.bytesPerLine());
    } else {
        img::Document shown = *out;
        for (const int i : shown.selectedBlocks()) shown.layer(i).visible = true;
        shown.composite(canvas, all.bits(), all.bytesPerLine());
    }
    int x0 = canvas.w, y0 = canvas.h, x1 = -1, y1 = -1;
    for (int y = 0; y < canvas.h; ++y) {
        const uchar* line = all.constScanLine(y);
        for (int x = 0; x < canvas.w; ++x)
            if (line[x * 4 + 3]) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    if (x1 < 0) {
        if (plain) return {};
        x0 = y0 = 0, x1 = canvas.w - 1, y1 = canvas.h - 1; // un réglage ne montre rien seul : il vaut pour toute la zone de travail
    }
    *topLeft = {x0, y0};
    *image = all.copy(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
    if (plain && !doc_.color.format.plainRgb8()) {
        img::Layer layer = out->layer(0);
        *exact = img::copyPixels(out->tagged(layer), toRect(QRect(*topLeft, image->size())), img::Mask::rect(canvas.w, canvas.h, canvas));
    }
    return out;
}

bool Session::pasteLayers(const img::Document& copied, const PastePlacement& placement, QSize size, QString* error)
{
    if (!canPasteLayers(true) || !copied.hasActive()) return false;
    const std::vector<int> blocks = copied.selectedBlocks();
    const bool one = blocks.size() == 1, plain = one && copied.layerCount() == 1 && plainPixels(copied.layer(0));
    LayerLanding landing{.kind = LayerLanding::Kind::Offset, .step = copiedAsLayer(copied) ? tr("Dupliquer le calque") : tr("Coller")};
    const int active = doc_.hasActive() ? doc_.active() : -1;
    const int to = active < 0 ? -1 : doc_.layer(active).artboard ? active : img::artboardOf(doc_, active);
    if (placement.sameDocument && placement.board && to >= 0 && doc_.layer(to).uid != placement.board->first) {
        // Vers un autre plan de travail : à la même place dans lui (PhotoCraft #8788)
        const img::Rect& r = doc_.layer(to).artboard->rect;
        landing.at = QPointF(QPoint(r.x, r.y) - placement.board->second);
        landing.board = doc_.layer(to).uid;
    } else {
        const QPoint origin = placement.origin.value_or(QPoint());
        const img::Rect ink = plain ? img::contentBounds(copied.layer(0)) : img::copiedBounds(copied, blocks, false);
        if (const auto by = canvasCentre(placement, ink, doc_)) landing.at = QPointF(*by);
        else {
            // Un calque de pixels se place comme des pixels copiés ; les autres, sans suivre la sélection
            img::Layer pixels;
            if (plain) {
                pixels = copied.layer(0);
                pixels.x -= origin.x();
                pixels.y -= origin.y();
            }
            const QRect selection = plain && doc_.hasSelection() ? toQRect(doc_.selection().bounds()) : QRect();
            landing.at = QPointF(pastePosition(placement, pixels, size, docRect(), selection, false, false) - origin);
            if (one) landing.at += QPointF(resizedPlace(placement, ink, doc_));
        }
    }
    return receiveLayers(copied, {}, std::nullopt, error, landing);
}

img::PixelClip Session::copyChannels(QImage* image, QPoint* topLeft) const
{
    const img::Layer* layer = doc_.activeLayer();
    if (!layer || !(doc_.hasSelection() || canCopyWholeTarget()) || !colorsTargeted()) return {};
    const img::Mask area = copyArea();
    const img::Rect r = area.bounds().intersected(doc_.bounds());
    img::PixelClip clip = img::copyChannels(*layer, doc_.color, r, area, colorTarget());
    if (clip.empty()) return clip;
    // L'image pour les autres logiciels ; la zone garde sa marge vide, qui place le collage dans un autre document
    *image = QImage(r.w, r.h, QImage::Format_RGBA8888_Premultiplied);
    if (image->isNull()) return {};
    clip.plane.pixels.readRect(clip.size, image->bits(), image->bytesPerLine());
    *topLeft = QPoint(r.x, r.y);
    return clip;
}

img::PixelClip Session::copyExact(bool merged, const QRect& copied) const
{
    if (doc_.color.format.plainRgb8() || doc_.layers().empty() || !(doc_.hasSelection() || (!merged && canCopyWholeTarget())) || copied.isEmpty()) return {};
    const img::Rect r = toRect(copied); // reprendre le rectangle déjà calculé par copyImage
    if (merged) return img::copyPixels(visibleImage(), r, doc_.selection());
    if (grayTarget()) return img::copyPixels(*const_cast<Session*>(this)->paintTarget(), r, copyArea());
    img::Layer layer = doc_.layers()[static_cast<size_t>(doc_.active())];
    return img::copyPixels(doc_.tagged(layer), r, doc_.selection());
}

bool Session::painted(const img::Rect& changed, const QString& label, img::History::Change change)
{
    if (changed.empty()) return false;
    emit pixelsChanged(toQRect(changed));
    emit layersChanged(); // vignette du calque
    commit(label, change);
    return true;
}

bool Session::clearSelected(const QString& label, const img::ToolColor& background, bool cut)
{
    if (allInks()) return false;
    img::Layer* layer = doc_.activeLayer();
    if ((!layer && !grayTarget()) || !doc_.hasSelection() || targetLocked() || filterMaskKept()) return false;
    img::Plane* target = paintTarget();
    if (!target) return false;
    if (grayTarget()) return painted(img::fillColor(*target, doc_.bounds(), targetGray(background), doc_.selection(), {}), label, img::History::Change::Other);
    // Pixels transparents verrouillés, ou couches de couleur ciblées (une couche n'a pas de transparence à elle, PhotoCraft
    // #2698, #2720) : la sélection prend l'arrière-plan
    img::Rect changed;
    if (layer->transparencyLocked() || colorsTargeted()) {
        img::FillOptions keep;
        keep.preserveTransparency = true;
        changed = img::fillColor(*layer, doc_.bounds(), background, doc_.selection(), keep);
    } else {
        changed = img::clearPixels(*layer, doc_.bounds(), doc_.selection(), true);
    }
    // Couper les pixels du calque enlève la sélection avec eux ; une couche ou un masque la gardent (PhotoCraft #29616)
    if (cut && !colorsTargeted() && !changed.empty()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    return painted(changed, label, img::History::Change::Other);
}

// Copié dans ce document, sans sélection ni plan de travail, et la zone de travail entière à l'écran : au milieu d'elle, l'encre
// seule comptée, un reste impair allant à gauche et en haut (PhotoCraft #29661). Rien : la place habituelle.
static std::optional<QPoint> canvasCentre(const Session::PastePlacement& p, const img::Rect& ink, const img::Document& doc)
{
    const img::Rect canvas = doc.bounds();
    if (p.inPlace || !p.sameDocument || !p.origin || doc.hasSelection() || ink.empty() || ink.w > canvas.w || ink.h > canvas.h) return std::nullopt;
    if (!p.view.isEmpty() && !p.view.contains(QRectF(0, 0, canvas.w, canvas.h))) return std::nullopt;
    if (std::ranges::any_of(doc.layers(), [](const img::Layer& l) { return bool(l.artboard); })) return std::nullopt;
    const auto shift = [](int64_t at, int64_t span, int64_t extent) { return static_cast<int>((extent - 2 * at - span) >> 1); };
    return QPoint(shift(ink.x, ink.w, canvas.w), shift(ink.y, ink.h, canvas.h));
}

// En place dans un document d'une autre taille : le milieu des pixels garde sa fraction de la largeur et de la hauteur,
// tronqué vers zéro comme dans l'application de référence (PhotoCraft #29679)
static QPoint resizedPlace(const Session::PastePlacement& p, const img::Rect& ink, const img::Document& doc)
{
    const QSize canvas(doc.width(), doc.height());
    if (!p.inPlace || !p.origin || p.sameDocument || p.canvas.isEmpty() || p.canvas == canvas || ink.empty() ||
        std::ranges::any_of(doc.layers(), [](const img::Layer& l) { return bool(l.artboard); })) return {};
    const auto shift = [](int at, int span, int from, int to) { return static_cast<int>((at + span / 2.0) * to / from - span / 2.0) - at; };
    return {shift(ink.x, ink.w, p.canvas.width(), canvas.width()), shift(ink.y, ink.h, p.canvas.height(), canvas.height())};
}

// Le rectangle de copie peut entourer les pixels peints d’une marge transparente.
// Coller en place et les deux collages sous masque (masked) gardent ce rectangle tel quel.
// free : centré sur la sélection, même hors de la zone de travail (vers une couche ou un masque, ou avec des plans de travail).
static QPoint pastePosition(const Session::PastePlacement& p, const img::Layer& layer, QSize size, QRect canvas, QRect selection, bool masked, bool free, bool channel)
{
    const QPoint origin = p.origin.value_or(QPoint());
    if (p.inPlace && p.origin) return origin;
    const QRect cell(origin, size);
    const bool visible = p.origin && (p.view.isEmpty() || p.view.intersects(cell));
    if (p.sameDocument && selection.isEmpty() && visible && canvas.contains(cell)) return origin;

    QRectF target = visible || p.view.isEmpty() ? QRectF(canvas) : p.view;
    if (!selection.isEmpty()) target = selection;
    QRect bounds = cell;
    if (!masked && p.origin) {
        // Dans le document source, centrer l’encre sur la sélection (#21540) ; vers une couche ou un masque, aussi depuis
        // un autre document (#29308).
        // Ailleurs, n’écarter la marge que sur les axes où la copie déborde (#12522).
        const bool ink = (p.sameDocument || channel) && !selection.isEmpty();
        const bool x = ink || size.width() > canvas.width(), y = ink || size.height() > canvas.height();
        if (x || y) {
            const QRect painted = toQRect(img::contentBounds(layer)).translated(origin);
            if (!painted.isEmpty()) {
                if (x) bounds.setCoords(painted.left(), bounds.top(), painted.right(), bounds.bottom());
                if (y) bounds.setCoords(bounds.left(), painted.top(), bounds.right(), painted.bottom());
            }
        }
    }
    // Arrondir le déplacement dans le repère d’origine, notamment pour un demi-pixel vers la gauche.
    const QPointF delta = target.center() - QRectF(bounds).center();
    const QPoint shift(static_cast<int>(std::lround(delta.x())), static_cast<int>(std::lround(delta.y())));
    if (free) return origin + shift;
    const auto clamp = [](int pos, int span, int extent) { return std::clamp(pos, 0, std::max(0, extent - span)); };
    const QPoint at(clamp(bounds.x() + shift.x(), bounds.width(), canvas.width()),
                    clamp(bounds.y() + shift.y(), bounds.height(), canvas.height()));
    return at - (bounds.topLeft() - origin);
}

// Masque, couche alpha ou mode Masque ciblé : la luminosité des pixels collés s'y pose, à travers leur transparence et la
// sélection de Coller dedans ou dehors ; les pixels collés restent sélectionnés, aussi forts qu'ils sont opaques (PhotoCraft
// #1035, #29072)
void Session::pasteIntoTarget(const QImage& rgba, const PastePlacement& placement, int into, const img::PixelClip* exact, const QString& label)
{
    img::Layer placed;
    placed.pixels.writeRect({0, 0, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    const QRect selection = doc_.hasSelection() ? toQRect(doc_.selection().bounds()) : QRect();
    const QPoint at = pastePosition(placement, placed, rgba.size(), docRect(), selection, into != 0, into != 0, true);
    const img::Rect area = img::Rect{at.x(), at.y(), rgba.width(), rgba.height()}.intersected(doc_.bounds());
    if (area.empty()) return;
    img::Plane& target = *paintTarget();
    const bool spot = spotTarget(); // de l'encre : le collage se pose sur son ton
    // Les valeurs exactes d'un autre masque ; sinon le gris 8 bits de l'image
    const auto own = exact && !exact->empty() ? exact->plane.pixels.color() : nullptr;
    const bool same = own && own->format.coverage && doc_.color.format.sample != img::SampleType::U8;
    // Une copie en gris (couche de couleur copiée seule, document en niveaux de gris) garde sa finesse
    const bool tone = own && !own->format.coverage && own->format.mode == img::ColorMode::Grayscale && own->format.sample != img::SampleType::U8;
    std::vector<float> tones(tone ? static_cast<size_t>(area.w) * 2 : 0);
    const auto w = static_cast<size_t>(area.w);
    std::vector<float> values(w * static_cast<size_t>(area.h)), grays(w);
    std::vector<uint8_t> pasted(static_cast<size_t>(doc_.width()) * static_cast<size_t>(doc_.height()), 0), limit(w);
    for (int y = 0; y < area.h; ++y) {
        float* row = &values[static_cast<size_t>(y) * w];
        img::readCoverage(target.pixels, area.x - target.x, area.y + y - target.y, area.w, row);
        if (into != 0) doc_.selection().readRow(area.y + y, area.x, area.w, limit.data());
        const uchar* line = rgba.constScanLine(area.y + y - at.y()) + (area.x - at.x()) * 4;
        if (same) img::readCoverage(exact->plane.pixels, area.x - at.x(), area.y + y - at.y(), area.w, grays.data());
        if (tone) {
            img::readNative(exact->plane.pixels, *own, {area.x - at.x(), area.y + y - at.y(), area.w, 1}, tones.data());
            for (size_t x = 0; x < w; ++x) grays[x] = img::linearLight(own->format) ? img::linearToSrgb(std::max(tones[x * 2], 0.f)) : tones[x * 2];
        }
        for (size_t x = 0; x < w; ++x) {
            const uchar* p = line + x * 4;
            pasted[static_cast<size_t>(area.y + y) * static_cast<size_t>(doc_.width()) + static_cast<size_t>(area.x) + x] = p[3];
            if (!p[3]) continue;
            const auto straight = [&](int k) { return static_cast<uint8_t>(std::min(255, (p[k] * 255 + p[3] / 2) / p[3])); };
            const float gray = same || tone ? grays[x] : static_cast<float>(img::maskGray({straight(0), straight(1), straight(2), 255}).r) / 255.f;
            float a = static_cast<float>(p[3]) / 255.f;
            if (into != 0) a *= static_cast<float>(into > 0 ? limit[x] : 255 - limit[x]) / 255.f;
            const float under = spot ? 1.f - row[x] : row[x], out = under + (gray - under) * a;
            row[x] = spot ? 1.f - out : out;
        }
    }
    img::writeCoverage(target.pixels, doc_.color.format.sample, area.translated(-target.x, -target.y), values.data());
    selectPasted(pasted);
    commit(label);
}

// Les pixels collés dans une couche ou un masque restent sélectionnés ; alpha : une valeur par pixel du document
void Session::selectPasted(const std::vector<uint8_t>& pasted)
{
    if (doc_.hasSelection()) lastSelection_ = doc_.selection();
    img::Mask left = img::Mask::fromBytes(doc_.width(), doc_.height(), pasted.data(), doc_.width());
    if (left.empty()) doc_.clearSelection();
    else doc_.setSelection(std::move(left));
    emit selectionChanged();
    emit layersChanged();
    emit pixelsChanged(docRect());
}

void Session::pasteIntoColors(const QImage& rgba, const PastePlacement& placement, int into, const img::PixelClip* exact, const QString& label)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->hasPixels() || targetLocked()) return;
    img::PixelClip clip;
    clip.plane.pixels.writeRect({0, 0, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    clip.size = {0, 0, rgba.width(), rgba.height()};
    img::Layer placed;
    placed.pixels = clip.plane.pixels;
    if (exact && !exact->empty()) clip = *exact;
    const uint8_t targets = colorTarget();
    if (!clip.components.empty() && static_cast<int>(clip.components.size()) != std::popcount(targets)) {
        emit refused(tr("Impossible de coller : la copie et la cible doivent avoir le même nombre de couches de couleur."));
        return;
    }
    const QRect selection = doc_.hasSelection() ? toQRect(doc_.selection().bounds()) : QRect();
    const QPoint at = pastePosition(placement, placed, rgba.size(), docRect(), selection, into != 0, into != 0, true);
    const img::Rect area = img::Rect{at.x(), at.y(), rgba.width(), rgba.height()}.intersected(doc_.bounds());
    if (area.empty()) return;
    img::pasteChannels(*layer, doc_.color, doc_.bounds(), clip, at.x(), at.y(), targets, into != 0 ? &doc_.selection() : nullptr, into > 0);
    std::vector<uint8_t> pasted(static_cast<size_t>(doc_.width()) * static_cast<size_t>(doc_.height()), 0);
    for (int y = area.y; y < area.y + area.h; ++y) {
        const uchar* line = rgba.constScanLine(y - at.y()) + (area.x - at.x()) * 4;
        uint8_t* out = &pasted[static_cast<size_t>(y) * static_cast<size_t>(doc_.width()) + static_cast<size_t>(area.x)];
        for (int x = 0; x < area.w; ++x) out[x] = line[x * 4 + 3];
    }
    selectPasted(pasted);
    commit(label); // les couches non ciblées et la transparence y reprennent leurs valeurs
}

bool Session::canPasteInto() const
{
    if (!doc_.hasSelection()) return false;
    if ((grayTarget() && !allInks() && !editingDynamicMask()) || colorsTargeted()) return true;
    const img::Layer* l = doc_.activeLayer();
    return l && l->visible;
}

void Session::pasteImage(const QImage& image, const PastePlacement& placement, int into, const img::PixelClip* exact)
{
    if (image.isNull()) return;
    const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    const QString label = into > 0 ? tr("Coller dedans") : into < 0 ? tr("Coller dehors") : placement.inPlace ? tr("Coller en place") : tr("Coller");
    if (into != 0 && !doc_.hasSelection()) into = 0;
    if (editingMask() && !pastesAboveAdjustment() && maskLocked()) return;
    // Toutes les encres ciblées tiennent lieu de composite : le collage fait un calque, comme dans PhotoCraft
    const bool gray = grayTarget() && !allInks() && !pastesAboveAdjustment();
    // Le calque collé entrerait avec un masque dans un groupe tout verrouillé, qui le refuse (PhotoCraft)
    if (into != 0 && !gray && !colorsTargeted() && doc_.hasActive() && (doc_.activeLayer()->groupLocks & img::LockAll)) {
        emit refused(tr("Impossible de coller : le groupe du calque est verrouillé."));
        return;
    }
    // Un masque dynamique ne reçoit pas de pixels : le collage fait un calque, comme sans masque choisi
    if (gray && filterMaskKept()) return;
    if (gray && !editingDynamicMask() && paintTarget()) return pasteIntoTarget(rgba, placement, into, exact, label);
    if (colorsTargeted()) return pasteIntoColors(rgba, placement, into, exact, label);
    const int at = doc_.addLayer(tr("Calque %1").arg(++layerCounter_).toStdString(), {}, img::Document::Edited);
    img::Layer& layer = doc_.layer(at);
    if (exact && !exact->empty() && !doc_.color.format.plainRgb8()) img::pastePixels(layer, doc_.color, *exact);
    else layer.pixels.writeRect({0, 0, rgba.width(), rgba.height()}, rgba.constBits(), rgba.bytesPerLine());
    const QRect selection = doc_.hasSelection() ? toQRect(doc_.selection().bounds()) : QRect();
    // Dedans et dehors, le calque reste dans la zone de travail, comme avec Coller (PhotoCraft #29682)
    const bool boards = std::ranges::any_of(doc_.layers(), [](const img::Layer& l) { return bool(l.artboard); });
    QPoint topLeft = pastePosition(placement, layer, rgba.size(), docRect(), selection, into != 0, into != 0 && boards);
    topLeft += resizedPlace(placement, img::contentBounds(layer).translated(topLeft.x(), topLeft.y()), doc_);
    if (const QPoint origin = placement.origin.value_or(QPoint()); into == 0)
        if (const auto by = canvasCentre(placement, img::contentBounds(layer).translated(origin.x(), origin.y()), doc_)) topLeft = origin + *by;
    layer.x = topLeft.x();
    layer.y = topLeft.y();
    if (into != 0 && doc_.hasSelection()) {
        layer.mask = img::maskFromSelection(doc_.selection(), into > 0);
        layer.mask->linked = false; // comme dans Photoshop : l'image se déplace sous le masque
    }
    img::settleContent(doc_, at);
    if (doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    emit layersChanged();
    emit pixelsChanged(into != 0 ? docRect() : QRect(topLeft, rgba.size()));
    commit(label);
}

// ---------------------------------------------------------------- remplissages

// Toutes les encres d'un document Multicouche : en Normal la densité se mélange telle quelle, les autres modes se calculent sur
// le ton. Un motif ne va que dans la première encre ; les autres deviennent blanches (PhotoCraft #17479, #25358)
bool Session::fillInks(const std::optional<img::ToolColor>& color, img::FillOptions o, const QString& label, const img::Mask& where,
                       const std::function<img::Rect(img::Plane&, const img::FillOptions&)>& pattern)
{
    if (doc_.color.format.sample == img::SampleType::F32) {
        emit refused(tr("Un document Multicouche de 32 bits par couche ne se remplit pas dans toutes ses couches : ciblez une couche."));
        return false;
    }
    if (o.mode == img::BlendMode::Behind || o.mode == img::BlendMode::Clear) return false; // une encre n'a pas de transparence
    o.preserveTransparency = false;
    o.fillRule = true;
    float gray = 1;
    if (color && o.halfGray) gray = doc_.color.format.sample == img::SampleType::U8 ? 128 / 255.f : .5f;
    else if (color) gray = img::inkFillGray(*color).value_or(static_cast<float>(img::maskGray(*color).r) / 255);
    bool first = true;
    return eachInk([&] {
        img::Plane& ink = *paintTarget();
        const bool tiles = std::exchange(first, false) && !color;
        if (tiles) {
            const img::Adjustment invert{.kind = img::Adjustment::Kind::Invert};
            img::applyAdjustment(ink, doc_.bounds(), invert, {});
            const img::Rect changed = pattern(ink, o);
            img::applyAdjustment(ink, doc_.bounds(), invert, {});
            return painted(changed, label);
        }
        const bool density = o.mode == img::BlendMode::Normal;
        const auto level = grayLevel(doc_.color, density ? 1 - gray : gray);
        const auto paint = [&](const img::Rect& r) { return img::fillColor(ink, r, level, where, o); };
        return painted(density ? paint(doc_.bounds()) : img::paintInkTone(ink, doc_.bounds(), where, doc_.color.format.sample, paint), label);
    });
}

img::Rect Session::fillTarget(img::Plane& target, const std::function<img::Rect(const img::Rect&)>& paint, const img::Mask& area)
{
    return spotTarget() ? img::paintInkTone(target, doc_.bounds(), area, doc_.color.format.sample, paint) : paint(doc_.bounds());
}

img::Rect Session::fillTarget(img::Plane& target, const img::ToolColor& color, const img::Mask& area, const img::FillOptions& options)
{
    if (!spotTarget() || options.mode == img::BlendMode::Normal || options.mode == img::BlendMode::Dissolve)
        return img::fillColor(target, doc_.bounds(), targetColor(color), area, options);
    const img::ToolColor gray = grayLevel(doc_.color, spotLevel(doc_.color, color));
    return fillTarget(target, [&](const img::Rect& r) { return img::fillColor(target, r, gray, area, options); }, area);
}

img::Rect Session::unselectedFillArea(bool* canvasOnly, int aside) const
{
    if (grayTarget() || doc_.hasSelection() || !doc_.hasActive()) return doc_.bounds();
    // Les pixels du calque hors de la zone de travail aussi (PhotoCraft #17466). Deux points très éloignés suffisent à demander des
    // Gio : au-delà de 2^27 pixels (2^25 pour un script, calculé d'un bloc), seulement si la zone prend moins d'un quart de la mémoire libre, et jamais plus de 2^29
    const auto size = [](const img::Rect& r) { return int64_t(r.w) * r.h; };
    const img::Rect own = img::contentBounds(*doc_.activeLayer());
    img::Rect whole = doc_.bounds().united(own);
    const int64_t most = std::max(size(doc_.bounds()), int64_t(1) << (aside ? 25 : 27));
    if (const int64_t n = size(whole); n > most) {
        const uint64_t bytes = uint64_t(n) * uint64_t(doc_.color.format.pixelBytes() + aside);
        if (n > std::max(most, int64_t(1) << 29) || bytes > img::measureMemory().available / 4) {
            whole = doc_.bounds();
            if (canvasOnly) *canvasOnly = true;
        }
    }
    const int board = img::artboardOf(doc_, doc_.active());
    if (board < 0 || !doc_.layer(board).artboard) return whole;
    const img::Rect r = doc_.layer(board).artboard->rect;
    // Un calque qui dépasse de son plan, et des plans qui se recouvrent, ne sont pas mesurés
    if (!own.empty() && own.intersected(r) != own) return whole;
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (i != board && doc_.layer(i).artboard && !doc_.layer(i).artboard->rect.intersected(r).empty()) return whole;
    return r.intersected(whole);
}

void Session::tellCanvasOnly() { emit refused(tr("Seule la zone de travail a été remplie : les pixels du calque vont trop loin au-delà.")); }

// Couleurs indexées, pixels d'un calque : la table d'où un remplissage ne sort pas
std::shared_ptr<const img::ColorTable> Session::indexedTable() const
{
    const auto& table = doc_.color.table;
    return !grayTarget() && doc_.color.format.mode == img::ColorMode::Indexed && table && !table->colors.empty() ? table : nullptr;
}

bool Session::patternFillsHere(const img::Pattern& pattern) const { return doc_.color.format.mode != img::ColorMode::Indexed || pattern.table; }

QString Session::patternRefusal() const { return tr("Ce motif ne peut pas remplir l'image : il vient d'une image dans un autre mode de couleur."); }

bool Session::fill(const img::ToolColor& color, const img::FillOptions& options, const QString& label, const img::Pattern* pattern)
{
    if (allInks())
        return fillInks(pattern ? std::nullopt : std::optional(color), options, label, doc_.selection(),
                        [&](img::Plane& ink, const img::FillOptions& o) { return img::fillPattern(ink, doc_.bounds(), *pattern, doc_.selection(), o, true); });
    img::Plane* target = paintTarget();
    if (!target || targetLocked() || refusedBeforeClip() || (pattern && !patternFillsHere(*pattern))) return false;
    img::FillOptions o = options;
    o.fillRule = true;
    o.lab8 = true;
    if (grayTarget()) o.preserveTransparency = false; // un masque n'a pas de transparence
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    if (grayTarget() || pattern) o.exact.reset();
    o.table = indexedTable();
    img::ToolColor ink = targetColor(color);
    // Mode Masque d'un document RVB de 16 ou 32 bits : le gris exact de la couleur, 0,30 R + 0,59 V + 0,11 B (PhotoCraft #28216),
    // sur la grille de 0 à 32768 en 16 bits (#28220) ; Soustraction garde les valeurs négatives en 32 bits (#28221) ; et, en Normal,
    // l'opacité au pas de 1/255 sur les pixels entièrement sélectionnés (#28218)
    const bool quick = alphaTarget() >= 0 && !pattern && inQuickMask() && doc_.color.format.mode == img::ColorMode::Rgb;
    if (quick && doc_.color.format.sample == img::SampleType::U8) { // le rouge pur y donne 77, les moitiés montent (PhotoCraft #17485)
        const img::Rgba8 c = color;
        const auto level = static_cast<uint8_t>((30u * c.r + 59u * c.g + 11u * c.b + 50u) / 100u);
        ink = img::Rgba8{level, level, level, 255};
    } else if (quick) {
        const bool deep = doc_.color.format.sample == img::SampleType::U16;
        if (deep) ink = grayLevel(doc_.color, img::quickMaskGray16(img::codedRgb(color)));
        else if (const std::optional<img::ToolColor> gray = pencilGray(doc_.color, color)) ink = *gray;
        o.belowZero = !deep;
        if (o.mode == img::BlendMode::Normal && (!doc_.hasSelection() || doc_.selection().sharpRect())) o.opacity = std::round(o.opacity * 255) / 255;
    }
    if (!pattern && quickMaskTargeted())
        if (const std::optional<float> gray = img::quickMaskFillGray(doc_.color, color)) ink = grayLevel(doc_.color, *gray); // #17487
    bool canvasOnly = false;
    const img::Rect area = unselectedFillArea(&canvasOnly); // le motif garde l'origine de la zone de travail (PhotoCraft #17467)
    const auto tiles = [&](const img::Rect& r) { return img::fillPattern(*target, r, *pattern, doc_.selection(), o, grayTarget()); };
    const img::Rect changed = pattern ? (spotTarget() ? fillTarget(*target, tiles, doc_.selection()) : tiles(area))
                              : spotTarget() ? fillTarget(*target, color, doc_.selection(), o)
                                             : img::fillColor(*target, area, ink, doc_.selection(), o);
    const bool done = painted(changed, label);
    if (done && canvasOnly) tellCanvasOnly();
    return done;
}

bool Session::fillScripted(const img::Pattern& pattern, img::ScriptedPattern script, const img::FillOptions& options, const QString& label, QString* why)
{
    img::Plane* target = paintTarget();
    if (!target || targetLocked() || refusedBeforeClip()) return false;
    if (!patternFillsHere(pattern)) {
        if (why) *why = patternRefusal();
        return false;
    }
    if (script.usesPath() && hasSelectedPath()) script.path = img::scriptLines(*pathAt(doc_.activePath));
    if (script.script == img::PatternScript::PlaceAlongPath && !script.path) {
        if (why) *why = tr("Aucun tracé n'est sélectionné. Sélectionnez au moins un tracé.");
        return false;
    }
    img::FillOptions o = options;
    o.fillRule = true;
    if (grayTarget()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    o.table = indexedTable();
    bool tooMany = false, done = false, canvasOnly = false;
    const img::Rect zone = unselectedFillArea(&canvasOnly, 16);
    const auto paint = [&](img::Plane& p, const img::FillOptions& how) { return img::fillScripted(p, doc_.bounds(), pattern, script, doc_.selection(), how, grayTarget(), &tooMany, zone); };
    if (allInks()) {
        // Un tracé qui demande trop de carreaux se sait avant de toucher aux encres
        img::Plane trial = *target;
        paint(trial, o);
        if (!tooMany) return fillInks({}, options, label, doc_.selection(), paint);
    } else {
        // La mise en place d'un script dépend de l'image entière : l'encre s'inverse d'un bloc
        const img::Adjustment invert{.kind = img::Adjustment::Kind::Invert};
        if (spotTarget()) img::applyAdjustment(*target, doc_.bounds(), invert, {});
        const img::Rect area = paint(*target, o);
        if (spotTarget()) img::applyAdjustment(*target, doc_.bounds(), invert, {});
        done = !tooMany && painted(area, label);
    }
    if (tooMany) {
        if (why)
            *why = tr("Le tracé demande plus de %L1 carreaux à cette échelle et à cet espacement : rien n'a été rempli. Prenez un motif, une échelle ou un espacement plus grands, "
                      "ou un tracé plus court.")
                       .arg(img::kMaxPathTiles);
        return false;
    }
    if (done && canvasOnly) tellCanvasOnly();
    return done;
}

bool Session::hasSelectedPath() const
{
    return doc_.activePath == kLayerPath ? hasLayerPath() : doc_.activePath >= 0 && doc_.activePath < static_cast<int>(doc_.paths.size());
}

const img::Plane* Session::historyPaintSource(bool erase, bool art) const
{
    if (const int k = alphaTarget(); k >= 0) {
        const auto* channel = history_.sourceChannel(k, doc_.channels[static_cast<size_t>(k)].quickMask);
        return channel ? &channel->plane : nullptr;
    }
    const auto* layer = doc_.activeLayer();
    const auto* src = layer ? historySourceLayer(*layer, erase) : nullptr;
    // La Forme d'historique artistique retrouve l'ancien arrière-plan du calque dans une source d'avant (PhotoCraft #21217)
    if (!src && layer && art && !grayTarget() && layer->uid == fromBackgroundUid_ &&
        std::ranges::none_of(doc_.layers(), [this](const img::Layer& l) { return l.uid == backgroundUid_; }))
        src = history_.sourceLayer(backgroundUid_);
    if (!src) return nullptr;
    if (editingFilterMask()) return src->smart && src->smart->filterMask ? &*src->smart->filterMask : nullptr;
    if (editingMask()) { // le même masque ; un masque refait depuis n'en a pas, sauf le premier
        const int k = src->mask ? src->mask->indexOf(doc_.chosenMask()->id) : -1;
        if (k >= 0) return &src->mask->at(k);
        return src->mask && doc_.chosenMaskIndex() == 0 ? &*src->mask : nullptr;
    }
    return src->hasPixels() ? src : nullptr;
}

std::shared_ptr<const img::IndexedSource> Session::historyIndexedSource(bool erase, bool* remapped) const
{
    if (remapped) *remapped = false;
    const img::Layer* layer = doc_.activeLayer();
    const img::DocumentColor* from = history_.sourceColor();
    if (!layer || !from || grayTarget() || doc_.color.format.mode != img::ColorMode::Indexed || !doc_.color.table ||
        from->format.mode != img::ColorMode::Indexed || !from->table)
        return nullptr;
    const img::Layer* background = history_.sourceBackground();
    if (!erase && !history_.sourceLayer(layer->uid) && layer->background && background && background->hasPixels()) {
        if (remapped) *remapped = true;
        return std::make_shared<const img::IndexedSource>(*background, *from, doc_.color.table);
    }
    const img::Plane* same = historyPaintSource(erase);
    return same ? std::make_shared<const img::IndexedSource>(*same, *from, nullptr) : nullptr;
}

bool Session::fillHistoryUsable() const
{
    const img::History& h = history_;
    const img::PixelFormat now = doc_.color.format, then = h.sourceFormat();
    if (now.mode == img::ColorMode::Indexed || now.mode == img::ColorMode::Bitmap) return false; // PhotoCraft #17476
    return h.hasSource() && h.sourceWidth() == doc_.width() && h.sourceHeight() == doc_.height() && now.mode == then.mode && now.sample == then.sample;
}

QString Session::fillHistory(const img::FillOptions& options, const QString& label, const img::Mask* area)
{
    const img::Mask& where = area ? *area : doc_.selection();
    img::Plane* target = paintTarget();
    if (!target || targetLocked()) return tr("La cible ne peut pas être remplie.");
    if (!grayTarget())
        if (const std::string why = img::videoPaintRefusal(doc_, *doc_.activeLayer()); !why.empty()) return QString::fromStdString(why);
    if (allInks()) return tr("Remplir avec l'historique ne va pas dans toutes les couches d'un document Multicouche : ciblez une couche.");
    if (doc_.color.format.mode == img::ColorMode::Indexed || doc_.color.format.mode == img::ColorMode::Bitmap)
        return tr("Remplir avec l'historique n'est pas disponible en Couleurs indexées ni en Bitmap.");
    const img::History& h = history_;
    if (!h.hasSource()) return tr("La source de la Forme d'historique a été supprimée : choisissez une nouvelle source dans le panneau Historique.");
    if (h.sourceWidth() != doc_.width() || h.sourceHeight() != doc_.height())
        return tr("La taille de la zone de travail (%1 × %2) ne correspond pas à celle de la source de la Forme d'historique (%3 × %4) : "
                  "choisissez une source de cette taille dans le panneau Historique.")
            .arg(doc_.width())
            .arg(doc_.height())
            .arg(h.sourceWidth())
            .arg(h.sourceHeight());
    if (!fillHistoryUsable())
        return tr("Remplir avec l'historique demande une source dans le mode colorimétrique et la profondeur du document : choisissez-en une "
                  "dans le panneau Historique.");
    bool canvasOnly = false;
    const img::Rect zone = area ? doc_.bounds() : unselectedFillArea(&canvasOnly);
    img::FillOptions o = options;
    o.fillRule = true;
    o.restore = true;
    if (grayTarget()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    // Ce que la cible était dans la source : couche alpha, masque filtrant, masque de fusion ou pixels du calque
    const img::Plane* from = nullptr;
    const img::Layer* layer = doc_.activeLayer();
    const img::Layer* src = layer ? h.sourceLayer(layer->uid) : nullptr;
    if (grayTarget()) {
        from = historyPaintSource(false);
    } else if (src && src->hasPixels()) {
        from = src;
    } else if (!src) {
        // Un calque de pixels que la source n'a pas y est transparent ; l'arrière-plan (après Aplatir l'image) y est blanc
        const img::Rgba8 none = layer->background ? img::Rgba8{255, 255, 255, 255} : img::Rgba8{0, 0, 0, 0};
        if (painted(img::fillColor(*target, zone, none, where, o), label) && canvasOnly) tellCanvasOnly();
        return {};
    }
    if (!from) return tr("La cible n'existait pas (pixels, masque ou couche) dans cet état d'historique.");
    if (!history_.load(*from)) {
        history_.takeUnreadable();
        return tr("Cet état d'historique n'a pas pu être relu sur le disque de travail. Le document n'a pas changé.");
    }
    if (painted(img::fillFromPlane(*target, zone, *from, where, o), label) && canvasOnly) tellCanvasOnly();
    return {};
}

bool Session::hasLayerPath() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->vmask;
}

bool Session::hasTypePath() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->text && l->text->shape && !l->vmask && doc_.shown(doc_.active());
}

bool Session::replaceTypePath(img::Path path, const QString& label)
{
    if (!hasTypePath()) return false;
    img::TextContent t = *doc_.activeLayer()->text;
    std::string why;
    if (!img::setTypePath(t, std::move(path), why)) return false;
    setLayerText(doc_.active(), t);
    commit(label);
    return true;
}

QString Session::layerPathName() const
{
    const img::Layer* l = doc_.activeLayer();
    if (!l || !l->vmask) return {};
    return QString::fromStdString(l->name) + (l->shape ? tr(" Tracé de forme") : tr(" Masque vectoriel"));
}

int Session::chosenPath() const
{
    const img::Layer* l = doc_.activeLayer();
    return doc_.activePath == kLayerPath && !layerPathChosen_ && l && l->shape ? -1 : doc_.activePath;
}

void Session::aimLayerPath()
{
    if (doc_.activePath != kLayerPath) layerPathChosen_ = false;
    editsLayer_ = false;
    doc_.activePath = kLayerPath;
}

void Session::showShapePath()
{
    if (doc_.activePath < 0) aimLayerPath();
}

void Session::setActivePath(int index)
{
    if (index == kLayerPath && !hasLayerPath()) return;
    if (index < kLayerPath || index >= static_cast<int>(doc_.paths.size())) return;
    editsLayer_ = false;
    if (index != doc_.activePath || !drawsWork_) editsWork_.reset(); // la Plume garde celui qu'elle dessine
    const bool chosen = std::exchange(layerPathChosen_, index == kLayerPath);
    if (index == doc_.activePath && chosen == layerPathChosen_) return;
    doc_.activePath = index;
    if (index >= 0 && doc_.paths[static_cast<size_t>(index)].work) hiddenWork_.reset();
    emit pathsChanged();
}

int Session::shownWorkPath(bool evenHidden) const
{
    for (size_t i = 0; i < doc_.paths.size(); ++i)
        if (doc_.paths[i].work)
            return static_cast<int>(i) != doc_.activePath && (evenHidden || !hiddenWork_ || *hiddenWork_ != doc_.paths[i].path) ? static_cast<int>(i) : -1;
    return -1;
}

int Session::targetPath() const
{
    if (const int chosen = chosenPath(); chosen != -1) return chosen;
    const int work = shownWorkPath();
    return work < 0 && hasLayerPath() ? kLayerPath : work;
}

int Session::panelPath() const
{
    const int i = chosenPath();
    return i >= 0 && size_t(i) < doc_.paths.size() && doc_.paths[size_t(i)].path.controlBounds() && !floating_ && !doc_.hasSelection() && !grayTarget() &&
                   !editingVectorMask() && (img::panelColors(doc_) < 2 || allColorsTargeted())
               ? i
               : -1;
}

bool Session::turnsWorkPath() const
{
    const int i = panelPath();
    return i >= 0 && doc_.paths[size_t(i)].work;
}

int Session::toolPath() const
{
    if (editsTypePath()) return kLayerPath;
    const img::Layer* l = doc_.activeLayer();
    return doc_.activePath == -1 && !(l && l->shape) ? shownWorkPath() : doc_.activePath;
}

int Session::editedPath() const
{
    if (editsLayer_) return hasLayerPath() ? kLayerPath : doc_.activePath;
    const int work = editsWork_ == doc_.activePath ? shownWorkPath(true) : -1;
    return work >= 0 ? work : editsTypePath() ? kLayerPath : doc_.activePath;
}

void Session::editPath(int index, bool draws)
{
    drawsWork_ = draws;
    editsLayer_ = index == kLayerPath && doc_.activePath >= 0 && hasLayerPath();
    if (index >= 0 && index == shownWorkPath(true)) editsWork_ = doc_.activePath;
    else editsWork_.reset();
}

void Session::forgetPath()
{
    if (chosenPath() == kLayerPath) return;
    doc_.activePath = -1;
    editsLayer_ = false;
    editsWork_.reset();
    hiddenWork_.reset();
    for (const auto& p : doc_.paths)
        if (p.work) hiddenWork_ = p.path;
    if (const img::Layer* l = doc_.activeLayer(); l && l->shape) aimLayerPath(); // la forme du calque actif se montre toujours
    emit pathsChanged();
}

img::Path* Session::pathAt(int index)
{
    if (index == kLayerPath) {
        img::Layer* l = doc_.activeLayer();
        if (l && l->vmask) return &l->vmask->path;
        if (!hasTypePath()) return nullptr;
        if (const img::TextContent& t = *l->text; typePath_.uid != l->uid || !(typePath_.shape == *t.shape) || typePath_.m != t.m)
            typePath_ = {l->uid, *t.shape, t.m, *img::typePath(t)};
        return &typePath_.path;
    }
    return index >= 0 && index < static_cast<int>(doc_.paths.size()) ? &doc_.paths[static_cast<size_t>(index)].path : nullptr;
}

int Session::drawingPath(bool shape)
{
    editsLayer_ = false;
    editsWork_.reset(); // le tracé choisi, même quand les outils modifiaient celui de travail
    if (doc_.activePath >= 0 || ((shape ? doc_.activePath : chosenPath()) == kLayerPath && hasLayerPath())) return doc_.activePath;
    // Un nouveau tracé de travail remplace l'ancien, comme dans Photoshop
    for (size_t i = 0; i < doc_.paths.size(); ++i)
        if (doc_.paths[i].work) {
            doc_.paths.erase(doc_.paths.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    doc_.paths.push_back({tr("Tracé de travail").toStdString(), {}, true});
    doc_.activePath = static_cast<int>(doc_.paths.size()) - 1;
    emit pathsChanged();
    return doc_.activePath;
}

void Session::pathEdited(const QString& label, bool commitNow, bool recorded)
{
    if (editedPath() == kLayerPath && hasTypePath()) {
        const int i = doc_.active();
        img::TextContent t = *doc_.layer(i).text;
        std::string why;
        if (typePath_.uid == doc_.layer(i).uid && img::setTypePath(t, typePath_.path, why)) {
            typePath_.shape = *t.shape;
            typePath_.m = t.m;
            if (!(t == *doc_.layer(i).text)) setLayerText(i, t);
        } else if (commitNow) { // le texte garde le tracé d'avant le geste
            typePath_.uid = 0;
            revert();
            if (!why.empty()) emit refused(QString::fromStdString(why));
            emit pathsChanged();
            return;
        }
    } else if (editedPath() == kLayerPath) {
        // Le masque vectoriel change l'image ; une forme dynamique déplacée reste dynamique
        if (img::Layer* l = doc_.activeLayer(); l && l->vmask && commitNow) img::followLiveShape(*l->vmask);
        emit pixelsChanged(docRect());
        emit layersChanged();
    }
    emit pathsChanged();
    if (!commitNow) return;
    if (recorded) recorder::path(doc_, label, editedPath(), chosenPath(), drawsWork_);
    commit(label);
}

static QString freePathName(const img::Document& doc, const QString& pattern)
{
    for (int n = 1;; ++n) {
        const std::string name = pattern.arg(n).toStdString();
        if (std::none_of(doc.paths.begin(), doc.paths.end(), [&](const img::NamedPath& p) { return p.name == name; })) return QString::fromStdString(name);
    }
}
QString Session::nextPathName() const { return freePathName(doc_, tr("Tracé %1")); }
QString Session::nextPastedPathName() const { return freePathName(doc_, tr("Tracé collé %1")); }

void Session::addSavedPath(img::Path path, const QString& name, const QString& label)
{
    const auto at = std::ranges::find_if(doc_.paths, &img::NamedPath::work);
    doc_.activePath = static_cast<int>(at - doc_.paths.begin());
    doc_.paths.insert(at, {.name = name.toStdString(), .path = std::move(path)});
    pathEdited(label, true, false);
}

std::optional<img::Symmetry> Session::symmetry() const { return img::activeSymmetry(doc_); }

bool Session::isSymmetryPath(int index) const
{
    if (index == kLayerPath) return doc_.symmetryLayer && hasLayerPath() && doc_.activeLayer()->uid == doc_.symmetryLayer && symmetry();
    return index >= 0 && index == img::activeSymmetryPath(doc_) && symmetry();
}

bool Session::newSymmetryPath(const img::Symmetry& symmetry)
{
    if (isTransforming()) return false;
    img::Path path = img::presetPath(symmetry, doc_.width(), doc_.height());
    if (path.subpaths.empty()) return false;
    const QString type = [&] {
        switch (symmetry.mode) {
        case img::SymmetryMode::Horizontal: return tr("Symétrie horizontale");
        case img::SymmetryMode::Dual: return tr("Symétrie à deux axes");
        case img::SymmetryMode::Diagonal: return tr("Symétrie diagonale");
        case img::SymmetryMode::Radial: return tr("Symétrie radiale");
        case img::SymmetryMode::Mandala: return tr("Symétrie mandala");
        default: return tr("Symétrie verticale");
        }
    }();
    addSymmetryPath(type, std::move(path), symmetry.mode);
    return true;
}

bool Session::newSymmetryCurve(img::SymmetryCurve curve)
{
    if (isTransforming()) return false;
    img::Path path = img::curvePath(curve, doc_.width(), doc_.height());
    if (path.subpaths.empty()) return false;
    const QString names[] = {tr("Symétrie en ondulation"), tr("Symétrie en cercle"), tr("Symétrie en spirale"), tr("Symétrie en lignes parallèles")};
    addSymmetryPath(names[static_cast<size_t>(curve)], std::move(path), std::nullopt, curve);
    return true;
}

void Session::addSymmetryPath(const QString& type, img::Path path, std::optional<img::SymmetryMode> mode, std::optional<img::SymmetryCurve> curve)
{
    // Un de plus que le plus grand numéro de ce type
    qulonglong highest = 0;
    for (const img::NamedPath& p : doc_.paths)
        if (const QString name = QString::fromStdString(p.name); name.startsWith(type + QLatin1Char(' '))) {
            bool number = false;
            const qulonglong n = name.mid(type.size() + 1).toULongLong(&number);
            if (number) highest = std::max(highest, n);
        }
    img::NamedPath named{QStringLiteral("%1 %2").arg(type).arg(highest + 1).toStdString(), std::move(path), false};
    named.symmetry = img::PathSymmetry{mode, std::nullopt, true, curve};
    img::deactivateSymmetry(doc_);
    // Les tracés enregistrés passent avant le tracé de travail ; le tracé choisi le reste
    const auto at = std::find_if(doc_.paths.begin(), doc_.paths.end(), [](const img::NamedPath& p) { return p.work; });
    if (doc_.activePath >= at - doc_.paths.begin()) ++doc_.activePath;
    doc_.paths.insert(at, std::move(named));
    emit pathsChanged();
    commit(tr("Nouveau tracé de symétrie"));
}

bool Session::makeSymmetryPath(int index, QString* why)
{
    if (isTransforming() || !pathAt(index)) return false;
    std::string reason;
    const auto symmetry = index == kLayerPath ? img::Symmetry::fromPath(*pathAt(index), {}, &reason)
                                              : img::symmetryOfPath(doc_.paths[static_cast<size_t>(index)], &reason);
    if (!symmetry) {
        if (why) *why = QString::fromStdString(reason);
        return false;
    }
    img::deactivateSymmetry(doc_);
    if (index == kLayerPath) {
        doc_.symmetryLayer = doc_.activeLayer()->uid;
    } else {
        auto& mark = doc_.paths[static_cast<size_t>(index)].symmetry;
        if (!mark) mark.emplace();
        mark->active = true;
    }
    emit pathsChanged();
    commit(tr("Tracé de symétrie"));
    return true;
}

bool Session::disableSymmetry()
{
    if (isTransforming() || !symmetry()) return false;
    const int path = img::activeSymmetryPath(doc_);
    lastSymmetry_ = path >= 0 ? LastSymmetry{doc_.paths[static_cast<size_t>(path)].name} : LastSymmetry{{}, doc_.symmetryLayer};
    img::deactivateSymmetry(doc_);
    emit pathsChanged();
    commit(tr("Tracé de symétrie"));
    return true;
}

bool Session::canRestoreSymmetry() const
{
    if (!lastSymmetry_ || isTransforming() || symmetry()) return false;
    if (lastSymmetry_->layer)
        return std::ranges::any_of(doc_.layers(), [&](const img::Layer& l) { return l.uid == lastSymmetry_->layer && l.vmask && img::Symmetry::fromPath(l.vmask->path, {}); });
    return std::ranges::any_of(doc_.paths, [&](const img::NamedPath& p) { return p.name == lastSymmetry_->path && img::symmetryOfPath(p); });
}

void Session::setSymmetryHidden(bool hidden)
{
    if (symmetryHidden_ == hidden) return;
    symmetryHidden_ = hidden;
    emit pathsChanged();
}

bool Session::restoreSymmetry()
{
    if (!canRestoreSymmetry()) return false;
    setSymmetryHidden(false);
    if (lastSymmetry_->layer) {
        img::deactivateSymmetry(doc_);
        doc_.symmetryLayer = lastSymmetry_->layer;
        emit pathsChanged();
        commit(tr("Tracé de symétrie"));
        return true;
    }
    const auto at = std::ranges::find_if(doc_.paths, [&](const img::NamedPath& p) { return p.name == lastSymmetry_->path; });
    return makeSymmetryPath(static_cast<int>(at - doc_.paths.begin()));
}

int Session::newPath(const QString& name)
{
    // Les tracés enregistrés passent avant le tracé de travail
    auto at = std::find_if(doc_.paths.begin(), doc_.paths.end(), [](const img::NamedPath& p) { return p.work; });
    const auto index = at - doc_.paths.begin();
    doc_.paths.insert(at, {name.toStdString(), {}, false});
    doc_.activePath = static_cast<int>(index);
    pathEdited(tr("Nouveau tracé"), true, false);
    return static_cast<int>(index);
}

void Session::savePath(int index, const QString& name)
{
    if (!pathAt(index)) return;
    img::NamedPath p = doc_.paths[static_cast<size_t>(index)];
    if (lastSymmetry_ && !lastSymmetry_->layer && lastSymmetry_->path == p.name) lastSymmetry_->path = name.toStdString();
    p.work = false;
    p.name = name.toStdString();
    doc_.paths.erase(doc_.paths.begin() + index);
    auto at = std::find_if(doc_.paths.begin(), doc_.paths.end(), [](const img::NamedPath& q) { return q.work; });
    const auto pos = at - doc_.paths.begin();
    doc_.paths.insert(at, std::move(p));
    doc_.activePath = static_cast<int>(pos);
    pathEdited(tr("Enregistrer le tracé"), true, false);
}

void Session::renamePath(int index, const QString& name)
{
    if (index < 0 || !pathAt(index) || name.isEmpty() || doc_.paths[static_cast<size_t>(index)].name == name.toStdString()) return;
    if (lastSymmetry_ && !lastSymmetry_->layer && lastSymmetry_->path == doc_.paths[static_cast<size_t>(index)].name) lastSymmetry_->path = name.toStdString();
    doc_.paths[static_cast<size_t>(index)].name = name.toStdString();
    pathEdited(tr("Renommer le tracé"), true, false);
}

int Session::clippingPath() const
{
    for (size_t i = 0; i < doc_.paths.size(); ++i)
        if (doc_.paths[i].clipping && !doc_.paths[i].work) return static_cast<int>(i);
    return -1;
}

bool Session::setClippingPath(int index, double flatness)
{
    if (isTransforming()) return false;
    if (index >= 0 && (index >= static_cast<int>(doc_.paths.size()) || doc_.paths[static_cast<size_t>(index)].work)) return false;
    flatness = std::clamp(flatness, 0.0, 100.0);
    const int before = clippingPath();
    if (index < 0 && before < 0) return false;
    if (index >= 0 && before == index && doc_.paths[static_cast<size_t>(index)].flatness == flatness) return false;
    for (img::NamedPath& p : doc_.paths) p.clipping = false, p.flatness = 0;
    if (index >= 0) {
        doc_.paths[static_cast<size_t>(index)].clipping = true;
        doc_.paths[static_cast<size_t>(index)].flatness = flatness;
    }
    emit pathsChanged();
    commit(index >= 0 ? tr("Tracé de détourage") : tr("Effacer le tracé de détourage"));
    return true;
}

QString Session::pathCopyName(const QString& name) const
{
    const QString first = name + tr(" copie");
    QString copy = first;
    for (int n = 2; std::ranges::any_of(doc_.paths, [&](const img::NamedPath& p) { return p.name == copy.toStdString(); }); ++n)
        copy = first + QStringLiteral(" %1").arg(n);
    return copy;
}

int Session::duplicatePath(int index, const QString& name)
{
    if (!pathAt(index)) return -1;
    img::NamedPath copy = index == kLayerPath ? img::NamedPath{layerPathName().toStdString(), *pathAt(index), false} : doc_.paths[static_cast<size_t>(index)];
    copy.work = false;
    copy.clipping = false; // le tracé de détourage reste unique
    copy.flatness = 0;
    copy.symmetry.reset(); // la copie d'un tracé de symétrie est un tracé ordinaire (PhotoCraft)
    copy.name = (name.isEmpty() ? pathCopyName(QString::fromStdString(copy.name)) : name).toStdString();
    auto at = std::find_if(doc_.paths.begin(), doc_.paths.end(), [](const img::NamedPath& q) { return q.work; });
    const auto pos = at - doc_.paths.begin();
    doc_.paths.insert(at, std::move(copy));
    doc_.activePath = static_cast<int>(pos);
    pathEdited(tr("Dupliquer le tracé"), true, false);
    return static_cast<int>(pos);
}

void Session::deletePath(int index, const QString& label)
{
    if (!pathAt(index)) return;
    if (index == kLayerPath) {
        // Le masque vectoriel du calque (un calque de forme garde sa forme : Photoshop ne la supprime pas ici)
        img::Layer* l = doc_.activeLayer();
        if (l->shape || !l->vmask) return;
        l->vmask.reset();
        doc_.activePath = -1;
        emit pixelsChanged(docRect());
        emit layersChanged();
        pathEdited(label.isEmpty() ? tr("Supprimer le masque vectoriel") : label, true, false);
        return;
    }
    doc_.paths.erase(doc_.paths.begin() + index);
    doc_.activePath = -1;
    pathEdited(label.isEmpty() ? tr("Supprimer le tracé") : label, true, false);
}

// Les composants subs d'un tracé (vide : tous) ; le premier combine toujours
static img::Path pathPart(const img::Path& p, const std::vector<int>& subs)
{
    if (subs.empty()) return p;
    img::Path part;
    part.rule = p.rule;
    for (int i : subs)
        if (i >= 0 && i < static_cast<int>(p.subpaths.size())) part.subpaths.push_back(p.subpaths[static_cast<size_t>(i)]);
    if (!part.subpaths.empty()) part.subpaths.front().op = img::PathOp::Combine;
    return part;
}

bool Session::selectionFromPath(int index, double feather, bool antialias, img::Mask::Op op, const std::vector<int>& subs, const QString& label)
{
    const img::Path* p = pathAt(index);
    if (!p || p->empty()) return false;
    feather = std::clamp(feather, 0.0, 250.0); // un script ou une action peut en donner un autre (PhotoCraft #29296)
    img::Mask shape = img::featheredPathMask(pathPart(*p, subs), doc_.width(), doc_.height(), static_cast<float>(feather), antialias);
    // Sans sélection, rien à combiner : chaque opération sélectionne le tracé (#29296)
    const QString step = label.isEmpty() ? tr("Définir une sélection") : label;
    if (op == img::Mask::Op::Replace || !doc_.hasSelection()) {
        makeSelection(std::move(shape), step);
    } else {
        combineSelection(shape, op, step);
    }
    return true;
}

img::Mask Session::pathArea(int index, double feather, bool antialias, const std::vector<int>& subs)
{
    const auto part = pathForPainting(index, subs);
    if (part.empty()) return {};
    img::Mask area = img::pathMask(part, doc_.width(), doc_.height(), antialias);
    if (feather > 0) area = img::featherSelection(area, static_cast<float>(feather), false);
    // Avec une sélection, seule sa partie est remplie
    if (doc_.hasSelection()) area.combine(doc_.selection(), img::Mask::Op::Intersect);
    return area;
}

// PhotoCraft #29259 : un tracé tout droit n'entoure rien ; hors du document, sans contour progressif, rien n'y revient
QString Session::fillPathRefusal(int index, double feather, const std::vector<int>& subs)
{
    const auto* path = pathAt(index);
    if (!path) return {};
    std::vector<std::vector<img::PathPoint>> lines;
    for (const img::Subpath& sub : pathPart(*path, subs).subpaths)
        if (!sub.knots.empty()) lines.push_back(img::flatten(sub));
    if (lines.empty()) return {};
    const auto straight = [](const std::vector<img::PathPoint>& p) {
        double dx = 0, dy = 0;
        for (const auto& q : p)
            if (std::hypot(q.x - p[0].x, q.y - p[0].y) > std::hypot(dx, dy)) dx = q.x - p[0].x, dy = q.y - p[0].y;
        const double length = std::hypot(dx, dy);
        return length <= 0 || std::ranges::all_of(p, [&](const auto& q) { return std::abs((q.x - p[0].x) * dy - (q.y - p[0].y) * dx) <= 1e-6 * length; });
    };
    if (std::ranges::all_of(lines, straight)) return tr("Impossible de remplir le tracé, car il n'entoure aucune surface.");
    const double pad = feather > 0 ? img::featherSelectionReach(static_cast<float>(feather)) : 0, w = doc_.width(), h = doc_.height();
    const auto beside = [&](const std::vector<img::PathPoint>& p) {
        return std::ranges::all_of(p, [&](const auto& q) { return q.x <= -pad; }) || std::ranges::all_of(p, [&](const auto& q) { return q.x >= w + pad; }) ||
               std::ranges::all_of(p, [&](const auto& q) { return q.y <= -pad; }) || std::ranges::all_of(p, [&](const auto& q) { return q.y >= h + pad; });
    };
    return std::ranges::all_of(lines, beside) ? tr("Impossible de remplir le tracé, car il est entièrement hors du document.") : QString();
}

QString Session::fillPathHistory(int index, const img::FillOptions& options, double feather, bool antialias, const std::vector<int>& subs)
{
    const img::Mask area = pathArea(index, feather, antialias, subs);
    return area.empty() ? QString() : fillHistory(options, tr("Remplir le tracé"), &area);
}

bool Session::fillPath(int index, const img::ToolColor& color, const img::FillOptions& options, double feather, bool antialias, const img::Pattern* pattern,
                       const std::vector<int>& subs)
{
    const img::Mask area = pathArea(index, feather, antialias, subs);
    img::Plane* target = paintTarget();
    if (area.empty() || !target || targetLocked() || refusedBeforeClip()) return false;
    if (allInks())
        return fillInks(pattern ? std::nullopt : std::optional(color), options, tr("Remplir le tracé"), area,
                        [&](img::Plane& ink, const img::FillOptions& o) { return img::fillPattern(ink, doc_.bounds(), *pattern, area, o, true); });
    img::FillOptions o = options;
    o.fillRule = o.lab8 = o.preserveTransparency; // avec les zones transparentes conservées, comme Edition › Remplir (PhotoCraft #29234)
    if (grayTarget()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    o.table = indexedTable();
    const img::Rect changed = pattern ? fillTarget(*target, [&](const img::Rect& r) { return img::fillPattern(*target, r, *pattern, area, o, grayTarget()); }, area)
                                      : fillTarget(*target, color, area, o);
    return painted(changed, tr("Remplir le tracé"));
}

img::Path Session::pathForPainting(int index, const std::vector<int>& subs)
{
    const auto* path = pathAt(index);
    return path ? pathPart(*path, subs) : img::Path{};
}

int Session::pasteComponents(const std::vector<img::Subpath>& subs)
{
    if (subs.empty()) return -1;
    editsLayer_ = false;
    editsWork_.reset(); // le tracé choisi d'abord
    if (doc_.activePath == kLayerPath && hasLayerPath()) {
        if (!doc_.shown(doc_.active()) || (doc_.activeLayer()->locks & (img::LockPixels | img::LockAll))) return -1;
    } else if (doc_.activePath < 0) {
        // Le tracé de travail s'il y en a un (il n'est pas remplacé), sinon un nouveau ; il reste non choisi (PhotoCraft paste)
        if (shownWorkPath(true) < 0) drawingPath();
        doc_.activePath = -1;
        editPath(shownWorkPath(true));
    }
    img::Path* p = pathAt(editedPath());
    const int first = static_cast<int>(p->subpaths.size());
    p->subpaths.insert(p->subpaths.end(), subs.begin(), subs.end());
    pathEdited(tr("Coller"));
    return first;
}

bool Session::workPathFromPath(img::Path p, const QString& label, bool dropSelection)
{
    if (p.empty()) return false;
    if (dropSelection && doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.setSelection({});
        emit selectionChanged();
    }
    for (size_t i = 0; i < doc_.paths.size(); ++i)
        if (doc_.paths[i].work) {
            doc_.paths.erase(doc_.paths.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    doc_.paths.push_back({tr("Tracé de travail").toStdString(), std::move(p), true});
    doc_.activePath = static_cast<int>(doc_.paths.size()) - 1;
    pathEdited(label, true, false);
    return true;
}

bool Session::changeActiveText(const std::function<img::TextContent(const img::TextContent&)>& f, const QString& label)
{
    const img::Layer* l = doc_.activeLayer();
    if (!l || !l->text) return false;
    const img::TextContent t = f(*l->text);
    if (t == *l->text) return false;
    setLayerText(doc_.active(), t);
    commit(label);
    return true;
}

void Session::addTextStyles(const img::TextStyles& styles)
{
    for (const img::TextStyle& s : styles.character)
        if (!img::findTextStyle(doc_.textStyles, false, s.name)) doc_.textStyles.character.push_back(s);
}

img::TextStyles Session::loadTextStyles(const img::TextStyles& saved)
{
    const img::TextStyles added = img::missingTextStyles(doc_.textStyles, saved);
    if (added.character.empty() && added.paragraph.empty()) return added;
    img::addMissingTextStyles(doc_.textStyles, added);
    history_.addTextStyles(added);
    saveSnapshot_.reset(); // le même état a changé depuis le dernier enregistrement
    setModified(true);
    emit historyChanged(); // les panneaux Styles relisent leur liste
    return added;
}

bool Session::restyleTexts(const std::function<bool(img::Document&)>& f)
{
    std::vector<std::shared_ptr<const img::TextContent>> before;
    for (const img::Layer& l : doc_.layers()) before.push_back(l.text);
    const img::TextStyles styles = doc_.textStyles;
    if (!f(doc_)) return false;
    for (int i = 0; i < doc_.layerCount() && i < static_cast<int>(before.size()); ++i) {
        img::Layer& l = doc_.layer(i);
        if (!l.text || l.text == before[static_cast<size_t>(i)] || !before[static_cast<size_t>(i)]) continue;
        const img::TextContent t = *l.text;
        l.text = before[static_cast<size_t>(i)]; // le nom du calque suit le texte d'avant
        setLayerText(i, t);
    }
    if (!(doc_.textStyles == styles)) emit textStylesChanged(styles);
    emit layersChanged();
    return true;
}

bool Session::editTextStyles(const std::function<bool(img::Document&)>& f, const QString& label)
{
    if (!restyleTexts(f)) return false;
    commit(label);
    return true;
}

void Session::previewTextStyles(const img::Document& original, const std::function<bool(img::Document&)>& f)
{
    previewDocument(original);
    if (!f || !restyleTexts(f)) emit layersChanged();
}

bool Session::editTextStyleList(const std::function<bool(img::Document&)>& f)
{
    const img::TextStyles styles = doc_.textStyles;
    if (!f(doc_) || doc_.textStyles == styles) return false;
    history_.setTextStyles(doc_.textStyles);
    saveSnapshot_.reset(); // le même état a changé depuis le dernier enregistrement
    setModified(true);
    emit textStylesChanged(styles);
    emit layersChanged();
    emit historyChanged();
    return true;
}

std::vector<int> Session::selectedTextLayers() const
{
    std::vector<int> out;
    if (!doc_.hasActive()) return out;
    for (const int i : doc_.selectedLayers())
        if (doc_.layer(i).text) out.push_back(i);
    std::ranges::sort(out);
    return out;
}

bool Session::changeTexts(const std::vector<int>& layers, const std::function<img::TextContent(const img::TextContent&)>& f, const QString& label)
{
    if (std::ranges::any_of(layers, [this](int i) { return (doc_.layer(i).allLocks() & img::LockAll) != 0; })) return false;
    bool any = false;
    for (const int i : layers) {
        if (!doc_.layer(i).text) continue;
        const img::TextContent t = f(*doc_.layer(i).text);
        if (t == *doc_.layer(i).text) continue;
        setLayerText(i, t);
        any = true;
    }
    if (any) commit(label);
    return any;
}

bool Session::convertTextsToShapes(const std::vector<int>& layers)
{
    bool any = false;
    for (const int i : layers) {
        img::Layer& l = doc_.layer(i);
        if (!l.text) continue;
        img::Path outline = textOutline(*l.text);
        img::FillContent f;
        f.color = l.text->color;
        l.text.reset();
        l.pixels = img::TileBuffer();
        l.x = l.y = 0;
        l.fill = std::make_shared<const img::FillContent>(f);
        l.vmask = img::VectorMask{std::move(outline)};
        l.shape = true;
        if (i == doc_.activeOrNone()) showShapePath();
        any = true;
    }
    if (!any) return false;
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    commit(tr("Convertir en forme"));
    return true;
}

bool Session::workPathFromSelection(double tolerance)
{
    if (!doc_.hasSelection()) return false;
    img::Path p = img::traceOutline(doc_.selection(), tolerance);
    if (p.empty()) return false;
    for (size_t i = 0; i < doc_.paths.size(); ++i)
        if (doc_.paths[i].work) {
            doc_.paths.erase(doc_.paths.begin() + static_cast<std::ptrdiff_t>(i));
            break;
        }
    doc_.paths.push_back({tr("Tracé de travail").toStdString(), std::move(p), true});
    doc_.activePath = static_cast<int>(doc_.paths.size()) - 1;
    // Le tracé remplace la sélection, dans la même étape (PhotoCraft #31561)
    lastSelection_ = doc_.selection();
    doc_.setSelection({});
    emit selectionChanged();
    pathEdited(tr("Créer un tracé"), true, false);
    return true;
}

img::OutlineResult Session::outlineFill(const std::vector<img::PointF>& points, img::Rgba8 foreground, img::Rgba8 background,
                                        img::OutlineFillOptions options, bool newLayer)
{
    using enum img::ColorMode;
    const auto mode = doc_.color.format.mode;
    if (mode == Bitmap || (mode == Indexed && (newLayer || !grayTarget())) || (newLayer && mode == Multichannel)) return {};
    if (options.paint.mode == img::BlendMode::Clear && (newLayer || grayTarget() || !targetHasTransparency())) return {};
    img::Plane fresh;
    if (newLayer && !doc_.color.format.plainRgb8()) fresh.pixels.setColor(std::make_shared<const img::DocumentColor>(doc_.color));
    if (!newLayer && (targetLocked() || (alphaTarget() < 0 && (!doc_.hasActive() || !doc_.shown(doc_.active())))) || (!newLayer && refusedBeforeClip())) return {};
    img::Plane* target = newLayer ? &fresh : paintTarget();
    if (!target) return {};
    if (allInks() && !inkPass_) {
        img::OutlineResult made;
        eachInk([&] {
            const auto one = outlineFill(points, foreground, background, options, false);
            const bool changed = !one.changed.empty();
            const img::Rect whole = made.changed.united(one.changed);
            made = one;
            made.changed = whole;
            return changed;
        });
        return made;
    }
    options.paint.preserveTransparency = !newLayer && !grayTarget() && doc_.activeLayer()->transparencyLocked();
    const auto ink = [&](img::Rgba8 c) { return newLayer ? docColor(c) : targetColor(c); };
    const auto result = img::outlineFill(*target, doc_, points, ink(foreground), ink(background), options);
    if (result.changed.empty()) return result;
    if (newLayer) {
        // La moyenne a déjà été lue. Un contour sans effet ne doit ni ajouter de calque ni perdre Rétablir.
        syncFilterMask();
        const int at = doc_.addLayer(tr("Calque %1").arg(++layerCounter_).toStdString());
        doc_.layer(at).pixels = std::move(fresh.pixels);
        editingMask_ = false;
        leaveFilterMask();
        if (doc_.maskView) {
            doc_.maskView = 0;
            emit pixelsChanged(docRect());
        }
        if (alphaTarget() >= 0 && !inQuickMask()) selectChannel(-1, false);
        syncLayerPath();
    }
    painted(result.changed, tr("Remplissage de contour"));
    return result;
}

bool Session::bucketFill(QPoint at, const img::ToolColor& color, int tolerance, bool contiguous, bool antialias, bool allLayers, const img::FillOptions& options,
                         const img::Pattern* pattern)
{
    if (allInks() && !inkPass_) return eachInk([&] { return bucketFill(at, color, tolerance, contiguous, antialias, allLayers, options, pattern); });
    img::Plane* layer = paintTarget();
    if (!layer || !docRect().contains(at) || targetLocked() || refusedBeforeClip()) return false;
    if (doc_.hasSelection() && doc_.selection().at(at.x(), at.y()) == 0) return false; // clic hors de la sélection
    const bool indexed = !grayTarget() && doc_.color.format.mode == img::ColorMode::Indexed;
    if (indexed && options.mode == img::BlendMode::Clear) return false;
    const bool threshold = indexed && !pattern && (options.opacity <= .49f || options.opacity >= .5f);
    if (threshold) antialias = false;
    // La région se cherche sur le calque actif ou sur la fusion, avant toute écriture.
    const bool locked = !grayTarget() && doc_.activeLayer()->transparencyLocked();
    const img::PixelFormat& f = doc_.color.format;
    const bool measured = f.mode == img::ColorMode::Rgb && f.sample != img::SampleType::F32; // par PhotoCraft (#17733, #17739)
    const auto rule = allLayers && (antialias || locked || !measured) ? img::BucketRule::Wand
                    : !measured ? options.mode == img::BlendMode::Clear ? img::BucketRule::BandClear : img::BucketRule::Band
                    : locked ? img::BucketRule::Locked
                    : options.mode == img::BlendMode::Clear ? img::BucketRule::Clear : img::BucketRule::Color;
    const auto read = [&](img::Rect area, uint8_t* out, std::ptrdiff_t stride) {
        if (allLayers) doc_.composite(area, out, stride);
        else layer->pixels.readRect(area.translated(-layer->x, -layer->y), out, stride);
    };
    img::Mask region = img::bucketRegion(doc_.width(), doc_.height(), at.x(), at.y(), tolerance, contiguous, antialias, rule, read);
    if (doc_.hasSelection()) region.combine(doc_.selection(), img::Mask::Op::Intersect);
    if (region.empty()) return false;
    img::FillOptions o = options;
    if (grayTarget()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    // Couleurs indexées (pixels, couleur) : l'opacité est un seuil à 50 % en mode Normal, les autres modes et Derrière
    // compris ; Fondu garde ses pixels entiers (PhotoCraft #17747)
    if (threshold && o.mode != img::BlendMode::Dissolve) {
        if (o.opacity < .5f) {
            // Le clic sur une région valide reste une étape, même sans pixel peint.
            commit(tr("Pot de peinture"), img::History::Change::PixelEdit);
            return false;
        }
        o.opacity = 1;
        o.mode = img::BlendMode::Normal;
    }
    if (pattern) return painted(fillTarget(*layer, [&](const img::Rect& r) { return img::fillPattern(*layer, r, *pattern, region, o, grayTarget()); }, region), tr("Pot de peinture"));
    return painted(fillTarget(*layer, color, region, o), tr("Pot de peinture"));
}

bool Session::patternTooLarge() const
{
    constexpr int kMaxEdge = 8000;
    const img::Rect r = doc_.hasSelection() ? doc_.selection().bounds().intersected(doc_.bounds()) : doc_.bounds();
    return std::max(r.w, r.h) > kMaxEdge;
}

std::optional<img::Pattern> Session::patternFromImage() const
{
    img::Rect r = doc_.bounds();
    if (doc_.hasSelection()) {
        // Comme Photoshop : une sélection rectangulaire sans contour progressif
        if (!doc_.selection().sharpRect()) return std::nullopt;
        r = doc_.selection().bounds().intersected(doc_.bounds());
    }
    img::Pattern p{{}, r.w, r.h, std::vector<uint8_t>(static_cast<size_t>(r.w) * r.h * 4)};
    doc_.composite(r, p.rgba.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    if (!doc_.color.format.plainRgb8()) p.exact = std::make_shared<const img::PixelClip>(img::copyPixels(visibleImage(), r, {}));
    if (doc_.color.format.mode == img::ColorMode::Indexed) p.table = doc_.color.table;
    return p;
}

bool Session::magicEraser(QPoint at, int tolerance, bool antialias, bool contiguous, bool allLayers, int opacity, img::Rgba8 background)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->hasPixels() || grayTarget() || !docRect().contains(at) || targetLocked()) return false;
    const img::Rect bounds = doc_.bounds();
    QImage sample(doc_.width(), doc_.height(), QImage::Format_RGBA8888_Premultiplied);
    // CMJN 8 bits : les encres font directement le rouge, le vert et le bleu comparés, sans profil (PhotoCraft #18066) ; Lab 8 bits :
    // ses trois couches (#18067, #23972)
    const std::shared_ptr<const img::DocumentColor> own = allLayers ? nullptr : layer->pixels.color();
    const bool stored = own && own->format == doc_.color.format && own->format.sample == img::SampleType::U8 &&
                        (own->format.mode == img::ColorMode::Cmyk || own->format.mode == img::ColorMode::Lab);
    if (stored) {
        const auto n = static_cast<size_t>(own->format.channels());
        const std::vector<uint8_t> levels = storedLevels(*layer, *own, doc_.width(), doc_.height());
        const bool inks = own->format.mode == img::ColorMode::Cmyk;
        const uint8_t* px = levels.data();
        for (int y = 0; y < doc_.height(); ++y) {
            uint8_t* out = sample.scanLine(y);
            for (int x = 0; x < doc_.width(); ++x, px += n, out += 4) {
                const int a = px[n - 1];
                for (int c = 0; c < 3; ++c) {
                    const int v = inks ? ((255 - px[c]) * (255 - px[3]) * 2 + 255) / 510 : px[c];
                    out[c] = static_cast<uint8_t>((v * a + 127) / 255);
                }
                out[3] = static_cast<uint8_t>(a);
            }
        }
    } else if (allLayers) doc_.composite(bounds, sample.bits(), sample.bytesPerLine());
    else {
        uint8_t* const to = sample.bits();
        const auto stride = sample.bytesPerLine();
        img::parallelRows(bounds.h, static_cast<size_t>(bounds.w) * static_cast<size_t>(bounds.h),
                          [&](int y) { layer->pixels.readRect({-layer->x, y - layer->y, bounds.w, 1}, to + y * stride, stride); });
    }
    // Avec une sélection nette (pixels tout ou rien), la zone contiguë se cherche dans son rectangle englobant,
    // pixels sélectionnés ou non ; un clic hors de ce rectangle ne trouve rien (mesuré par PhotoCraft)
    img::Rect area = bounds;
    if (contiguous && !allLayers && doc_.hasSelection()) {
        const img::Rect sb = doc_.selection().bounds().intersected(bounds);
        bool hard = !sb.empty();
        for (int y = sb.y; y < sb.bottom() && hard; ++y)
            for (int x = sb.x; x < sb.right() && hard; ++x) {
                const uint8_t v = doc_.selection().at(x, y);
                hard = v == 0 || v == 255;
            }
        if (hard) area = sb;
    }
    if (!area.contains(at.x(), at.y())) return false;
    const uint8_t* origin = sample.constBits() + area.y * sample.bytesPerLine() + area.x * 4;
    // Écart des couleurs selon le document (PhotoCraft #18064, #18065), lissage propre au RVB 8 bits (#11996)
    const img::PixelFormat& f = doc_.color.format;
    const bool rgb = f.mode == img::ColorMode::Rgb, rgb8 = rgb && f.sample == img::SampleType::U8;
    const img::WandDistance distance = stored                            ? img::WandDistance::HalvedPairs
                                       : !rgb                            ? img::WandDistance::LargestChannel
                                       : f.sample == img::SampleType::F32 ? img::WandDistance::Spread
                                                                          : img::WandDistance::HalvedPairs;
    // En 32 bits, les valeurs au-delà du blanc restent distinctes ; Niveaux de gris avec tous les calques : non mesuré
    const bool floats = f.sample == img::SampleType::F32 && (rgb || (f.mode == img::ColorMode::Grayscale && !allLayers));
    img::Mask local = floats ? img::wandRegionLevels(floatLevels(doc_, allLayers ? nullptr : layer, area).data(), area.w, area.h, at.x() - area.x, at.y() - area.y, tolerance,
                                                     contiguous, antialias, rgb)
                             : img::wandRegion(origin, area.w, area.h, sample.bytesPerLine(), at.x() - area.x, at.y() - area.y, tolerance, contiguous,
                                               antialias && !rgb8, nullptr, nullptr, distance);
    if (antialias && rgb8) img::magicEraserFringe(origin, area.w, area.h, sample.bytesPerLine(), at.x() - area.x, at.y() - area.y, tolerance, local);
    if (local.empty()) return false;
    const img::Mask region = [&] {
        if (area == bounds) return std::move(local);
        std::vector<uint8_t> full(static_cast<size_t>(doc_.width()) * doc_.height(), 0);
        for (int y = 0; y < area.h; ++y) local.readRow(y, 0, area.w, &full[static_cast<size_t>(area.y + y) * doc_.width() + area.x]);
        return img::Mask::fromBytes(doc_.width(), doc_.height(), full.data(), doc_.width());
    }();
    // Une région tout entière hors de la sélection n'efface rien et ne fait pas d'état d'historique (PhotoCraft #11997)
    if (doc_.hasSelection()) {
        const img::Rect rb = region.bounds();
        std::vector<uint8_t> a(static_cast<size_t>(std::max(rb.w, 0))), b(a.size());
        bool touches = false;
        for (int y = rb.y; y < rb.bottom() && !touches; ++y) {
            region.readRow(y, rb.x, rb.w, a.data());
            doc_.selection().readRow(y, rb.x, rb.w, b.data());
            for (size_t i = 0; i < a.size() && !touches; ++i) touches = a[i] && b[i];
        }
        if (!touches) return false;
    }
    // Photoshop rend l'arrière-plan transparent : il devient d'abord un calque ordinaire
    const bool converted = layer->background;
    if (converted) {
        unlockBackground(*layer);
        emit layersChanged();
    }
    const bool lock = layer->transparencyLocked();
    const img::Rgba8 seed = layer->pixelAt(at.x(), at.y());
    // Opacité : 255 pas en 8 bits (50 % donne 128) ; couleur d'arrière-plan avec tous les calques ou depuis un
    // pixel transparent : non mesuré, opacité / 100
    const float pct = static_cast<float>(std::clamp(opacity, 1, 100));
    const float amount = lock && (allLayers || seed.a == 0) ? pct / 100 : std::round(pct * 255 / 100) / 255;
    const img::Rgba8 color = targetColor(background);
    const img::Rect dirty = img::magicErase(*layer, bounds, region, amount, doc_.selection(), lock ? &color : nullptr);
    if (dirty.empty()) {
        if (converted) commit(tr("Gomme magique"));
        return converted;
    }
    return painted(dirty, tr("Gomme magique"));
}

std::optional<img::GradientOptions> Session::gradientOptions(const img::GradientOptions& options) const
{
    if (targetLocked()) return std::nullopt;
    img::GradientOptions o = options;
    o.from = targetColor(o.from);
    o.to = targetColor(o.to);
    if (grayTarget()) // masque : les arrêts passent en gris, opaques
        for (auto& [t, c] : o.stops) {
            if (editingMask() && c[0] == c[1] && c[1] == c[2]) { // un gris (img::maskToolGradient) garde sa valeur exacte
                c[3] = 1.0f;
                continue;
            }
            const img::Rgba8 g = targetGray({static_cast<uint8_t>(std::lround(c[0] * 255)), static_cast<uint8_t>(std::lround(c[1] * 255)),
                                             static_cast<uint8_t>(std::lround(c[2] * 255)), 255});
            c = {g.r / 255.0f, g.g / 255.0f, g.b / 255.0f, 1.0f};
        }
    if (grayTarget()) o.fill.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.fill.preserveTransparency = true;
    return o;
}

LiveGesture Session::gradientGesture(QPointF from, QPointF to, const img::GradientOptions& options)
{
    // Une couche ou un masque filtrant ne changent rien à ce que suivent les liens
    const img::Layer* layer = std::as_const(doc_).activeLayer();
    const bool mask = editingMask();
    if (!layer || from == to || alphaTarget() >= 0 || editingFilterMask() || !(mask ? layer->mask.has_value() : layer->hasPixels())) return {};
    std::optional<img::GradientOptions> o = gradientOptions(options);
    if (!o) return {};
    const img::PointF a{static_cast<float>(from.x()), static_cast<float>(from.y())}, b{static_cast<float>(to.x()), static_cast<float>(to.y())};
    return {[a, b, mask, o = std::move(*o)](img::Document& d) {
                if (mask) {
                    img::fillGradient(*d.chosenMask(), d.bounds(), a, b, o, d.selection());
                    return;
                }
                img::Layer& l = *d.activeLayer();
                const img::TileBuffer before = l.pixels;
                img::fillGradient(l, d.bounds(), a, b, o, d.selection());
                if (!d.color.format.plainRgb8()) img::settle(l.pixels, &before, d.color); // comme commit()
            },
            true};
}

bool Session::gradient(QPointF from, QPointF to, const img::GradientOptions& options, bool classic)
{
    // Le nom de l'étape suit la cible, et le mode de l'outil sur un masque de fusion (PhotoCraft #12014, #32949)
    const auto step = [&] {
        if (quickMaskTargeted() || spotTarget()) return tr("Dessiner un dégradé classique");
        if (alphaTarget() >= 0) return tr("Dégradé");
        if (!editingMask()) return tr("Dessiner un dégradé classique");
        if (editingFilterMask()) return tr("Dégradé");
        return classic ? tr("Dessiner un dégradé classique sur le masque") : tr("Dessiner un dégradé sur le masque");
    };
    img::Plane* layer = paintTarget();
    if (!layer || from == to || targetLocked() || refusedBeforeClip()) return false;
    const img::PointF a{static_cast<float>(from.x()), static_cast<float>(from.y())}, b{static_cast<float>(to.x()), static_cast<float>(to.y())};
    if (spotTarget()) { // de l'encre : le dégradé se pose sur son ton (img::fillGradientInk)
        img::GradientOptions o = options;
        o.from = img::maskGray(o.from);
        o.to = img::maskGray(o.to);
        for (auto& [t, c] : o.stops) {
            const auto level = [](float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
            if (c[0] != c[1] || c[1] != c[2]) c[0] = c[1] = c[2] = static_cast<float>(img::maskGray({level(c[0]), level(c[1]), level(c[2]), 255}).r) / 255.f;
            c[3] = 1.f;
        }
        o.fill.preserveTransparency = false;
        return painted(img::fillGradientInk(*layer, doc_.bounds(), a, b, o, doc_.selection(), doc_.color.format.sample), step());
    }
    return painted(img::fillGradient(*layer, doc_.bounds(), a, b, *gradientOptions(options), doc_.selection()), step());
}

// ---------------------------------------------------------------- dégradé déposé sur l'image

namespace {
// Premier nom libre « base n » parmi les calques du document (comme nextLayerName de mainwindowfilters.cpp)
QString freeLayerName(const img::Document& doc, const QString& base)
{
    int n = 1;
    for (const img::Layer& l : doc.layers()) {
        const QString name = QString::fromStdString(l.name);
        bool ok = false;
        if (name.startsWith(base + QLatin1Char(' ')))
            if (const int v = name.mid(base.size() + 1).toInt(&ok); ok) n = std::max(n, v + 1);
    }
    return QStringLiteral("%1 %2").arg(base, QString::number(n));
}
} // namespace

static bool defaultFillMasks()
{
    return QSettings().value(QStringLiteral("layers/useDefaultMasks"), true).toBool();
}

int Session::gradientDropTarget(QPoint p) const
{
    if (!docRect().contains(p)) return -1;
    const img::Rect at{p.x(), p.y(), 1, 1};
    // Les masques du calque laissent-ils voir le point ?
    const auto covers = [&](const img::Layer& l) {
        if (l.vmask && l.vmask->enabled) {
            const auto aligned = img::alignedShapeMask(l);
            const auto cov = img::vectorMaskCoverage(aligned ? *aligned : *l.vmask, at, doc_.bounds());
            if (cov.empty() || cov[0] == 0) return false;
        }
        if (!l.mask || !l.mask->shown()) return true;
        if (l.mask->composed() || l.mask->inverted) return img::effectiveMaskValue(*l.mask, doc_.bounds(), p.x(), p.y()) > 0;
        return l.mask->value(p.x(), p.y()) != 0;
    };
    const auto paints = [&](int i) { return doc_.layerPaintsAt(i, p.x(), p.y()); };
    const auto below = [&](int k) { // frère du dessous
        const int s = doc_.subtreeStart(k) - 1;
        return s >= 0 && doc_.depth(s) == doc_.depth(k) ? s : -1;
    };
    for (int i = doc_.layerCount() - 1; i >= 0; --i) {
        // Le calque et tous ses groupes : visibles, d'opacité non nulle, leurs masques ouverts au point
        bool open = true;
        for (int k = i; k >= 0 && open; k = doc_.parentOf(k)) {
            const img::Layer& a = doc_.layer(k);
            open = a.visible && a.opacity > 0 && covers(a);
        }
        if (!open) continue;
        const int board = img::artboardOf(doc_, i);
        if (board >= 0 && board != i && !doc_.layer(board).artboard->rect.contains(p.x(), p.y())) continue;
        const img::Layer& l = doc_.layer(i);
        if (l.artboard) return i;
        if (l.group) continue;
        bool hit = false;
        if (l.filterLayer || l.isAdjustment()) hit = true; // non mesuré (#17723) : un réglage arrête la recherche
        else if (l.text) hit = img::contentBounds(l).contains(p.x(), p.y()); // entre les lettres aussi
        else if (l.fill && !l.shape && l.fill->kind == img::FillContent::Kind::Gradient) { // une forme à Fond nul ne se voit que par ses effets
            uint8_t px[4]{};
            img::renderFillRow(*l.fill, img::fillFrame(l, doc_.bounds()), p.x(), p.y(), 1, px, false);
            hit = px[3] > 0;
        } else if (l.fill) hit = paints(i);
        else if (!l.smart && l.hasPixels() && !l.fillOpacity && l.blend == img::BlendMode::Normal && !l.advanced.knockout)
            // À Fond nul, seuls les effets peuvent encore peindre, même en dehors des pixels.
            hit = l.style && l.style->active() && paints(i);
        else hit = l.hasPixels() && l.pixelAt(p.x(), p.y()).a > 0;
        if (!hit) continue;
        // Un calque écrêté ne se voit que sur sa base
        if (l.clipped) {
            int base = below(i);
            while (base >= 0 && doc_.layer(base).clipped) base = below(base);
            if (base >= 0 && !paints(base)) continue;
        }
        return i;
    }
    return -1;
}

int Session::dropGradient(const img::GradientPreset& preset, QPoint p, std::array<float, 3> foreground, std::array<float, 3> background)
{
    // Règles de PhotoCraft (gradient.presets.apply avec un point, 1a67d02b95)
    if (previewing() || !docRect().contains(p)) return -1;
    const int i = gradientDropTarget(p);
    const img::Layer* l = i >= 0 ? &doc_.layer(i) : nullptr;
    const auto gradientFill = [&](const img::FillContent* keep) {
        img::FillContent f;
        f.kind = img::FillContent::Kind::Gradient;
        if (keep && keep->kind == img::FillContent::Kind::Gradient) {
            f.angle = keep->angle;
            f.scale = keep->scale;
            f.aspectRatio = keep->aspectRatio;
            f.style = keep->style;
            f.reverse = keep->reverse;
        }
        img::setFillGradient(f, preset, foreground, background);
        f.method = img::GradientMethod::Classic;
        return f;
    };
    if (l && l->fill && l->shape) { // calque de forme : son fond devient le dégradé, avec son angle, son échelle et son style
        if (l->allLocks() & (img::LockAll | img::LockPixels)) return -1;
        setLayerFill(i, gradientFill(l->fill.get()));
        commit(tr("Définir le remplissage du calque de forme"));
        return i;
    }
    if (l && l->fill) { // calque de remplissage : son dégradé change (une couleur unie ou un motif devient un dégradé)
        if (l->allLocks() & img::LockAll) return -1;
        img::FillContent f = l->fill->kind == img::FillContent::Kind::Gradient ? *l->fill : gradientFill(nullptr);
        if (l->fill->kind == img::FillContent::Kind::Gradient) {
            img::setFillGradient(f, preset, foreground, background);
            f.method = img::GradientMethod::Classic;
        }
        setLayerFill(i, f);
        commit(tr("Modifier le dégradé prédéfini"));
        return i;
    }
    if (l && l->text) { // calque de texte : une Incrustation en dégradé Lisse (celle qu'il a déjà est remplacée)
        if (l->allLocks() & img::LockAll) return -1;
        img::LayerStyle style = l->style ? *l->style : img::LayerStyle{};
        img::Effect e = img::defaultEffect(img::FxKind::GradientOverlay);
        e.blend = img::BlendMode::Normal;
        e.opacity = 1;
        e.dither = false;
        e.gradient = gradientFill(nullptr);
        e.gradient.method = img::GradientMethod::Smooth;
        e.gradient.smoothness = 1;
        style.enabled = true;
        const auto same = std::find_if(style.items.begin(), style.items.end(), [](const img::Effect& x) { return x.kind == img::FxKind::GradientOverlay; });
        if (same != style.items.end()) *same = e;
        else style.items.push_back(e);
        return setLayerStyle(i, style, tr("Incrustation en dégradé")) ? i : -1;
    }
    return dropFillLayer(i, gradientFill(nullptr), tr("Dégradé"));
}

int Session::dropPattern(const img::Pattern& pattern, QPoint p)
{
    // Règles de PhotoCraft (pattern.presets.apply avec un point, #31572)
    if (previewing() || !docRect().contains(p)) return -1;
    const int i = gradientDropTarget(p);
    const img::Layer* l = i >= 0 ? &doc_.layer(i) : nullptr;
    img::FillContent fill;
    setFillPattern(fill, pattern);
    const bool locked = l && (l->allLocks() & (img::LockAll | img::LockPixels));
    if (l && l->fill && !locked && (l->shape || l->fill->kind == img::FillContent::Kind::Pattern)) {
        // Une forme prend le motif, un calque de motif le change : l'échelle, l'angle et la place d'un motif restent
        const bool kept = l->fill->kind == img::FillContent::Kind::Pattern;
        if (kept) {
            fill = *l->fill;
            setFillPattern(fill, pattern);
        }
        const QString step = l->shape ? tr("Définir le remplissage du calque de forme") : tr("Modifier le calque de motif");
        setLayerFill(i, fill);
        commit(step);
        return i;
    }
    if (l && l->text && !locked) { // une Incrustation de motif, à la place de celle qu'il a déjà
        img::LayerStyle style = l->style ? *l->style : img::LayerStyle{};
        img::Effect e = img::defaultEffect(img::FxKind::PatternOverlay);
        e.blend = img::BlendMode::Normal;
        e.opacity = 1;
        e.pattern = pattern;
        style.enabled = true;
        const auto same = std::ranges::find(style.items, img::FxKind::PatternOverlay, &img::Effect::kind);
        if (same != style.items.end()) *same = e;
        else style.items.push_back(e);
        return setLayerStyle(i, style, tr("Incrustation de motif")) ? i : -1;
    }
    return dropFillLayer(i, fill, tr("Motif"));
}

int Session::dropFillLayer(int i, const img::FillContent& fill, const QString& kind)
{
    const img::Layer* l = i >= 0 ? &doc_.layer(i) : nullptr;
    // Calque de pixels : un calque de remplissage juste au-dessus, écrêté sauf sur l'arrière-plan ou un calque entièrement verrouillé ;
    // non écrêté, il passe au-dessus des calques déjà écrêtés sur lui. Ailleurs (rien, réglage, objet dynamique…) : au-dessus du
    // calque actif, comme un clic sur le panneau.
    std::optional<bool> clip;
    if (l && l->hasPixels() && !l->smart) {
        clip = !l->background && !(l->allLocks() & img::LockAll);
        int anchor = i;
        const auto above = [&](int k) { // frère du dessus
            for (int j = k + 1; j < doc_.layerCount() && doc_.depth(j) >= doc_.depth(k); ++j)
                if (doc_.depth(j) == doc_.depth(k)) return j;
            return -1;
        };
        if (!*clip)
            for (int k = above(anchor); k >= 0 && doc_.layer(k).clipped; k = above(k)) anchor = k;
        doc_.setActive(anchor);
    }
    // La sélection reste et le calque prend le masque par défaut (PhotoCraft, layer_place::insert_new)
    const img::Mask selection = doc_.selection(), last = lastSelection_;
    const int at = newFillLayer(fill, freeLayerName(doc_, kind), kind, img::BlendMode::Normal, 100, false);
    if (at < 0) return -1;
    if (fill.kind == img::FillContent::Kind::Pattern) // le motif part de l'origine du document (PhotoCraft #19912)
        if (const auto anchor = img::patternAnchor(doc_.layer(at), doc_.bounds())) {
            img::FillContent placed = *doc_.layer(at).fill;
            placed.patternX = static_cast<float>(-(*anchor)[0]);
            placed.patternY = static_cast<float>(-(*anchor)[1]);
            doc_.layer(at).fill = std::make_shared<const img::FillContent>(std::move(placed));
        }
    if (!selection.empty()) {
        if (defaultFillMasks()) doc_.layer(at).mask = img::LayerMask(255);
        else doc_.layer(at).mask.reset();
        doc_.setSelection(selection);
        lastSelection_ = last;
        emit selectionChanged();
    }
    if (clip) doc_.layer(at).clipped = *clip;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Nouveau calque %1").arg(kind));
    return at;
}

// ---------------------------------------------------------------- géométrie

void Session::geometryChanged(QSize before, const QString& label, bool whole)
{
    if (whole) linkMoment_.whole = true;
    renderTextLayers(); // le texte reste net : il est redessiné à sa nouvelle place
    if (before != docRect().size()) emit sizeChanged();
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit selectionChanged();
    emit pathsChanged();
    emit notesChanged();
    emit countsChanged();
    commit(label);
    emit rulerMoved();
}

void Session::mapSamplers(const std::function<QPoint(QPoint)>& f)
{
    // Les points d'échantillonnage restent sur le même pixel de l'image ; ceux qui sortent du document disparaissent
    std::vector<QPoint> out;
    std::vector<int> modes;
    for (size_t i = 0; i < samplers_.size(); ++i)
        if (const QPoint q = f(samplers_[i]); docRect().contains(q)) {
            out.push_back(q);
            modes.push_back(samplerModes_[i]);
        }
    if (out == samplers_) return;
    samplers_ = std::move(out);
    samplerModes_ = std::move(modes);
    syncSamplers();
}

bool Session::cropAlwaysDeletes() const
{
    const img::ColorMode m = doc_.color.format.mode;
    return m == img::ColorMode::Indexed || m == img::ColorMode::Bitmap || m == img::ColorMode::Multichannel;
}

void Session::crop(const QRect& r, bool deletePixels, const QString& label, img::Rgba8 fill)
{
    if (r.isEmpty() || (r == docRect() && !deletePixels)) return;
    const QSize before = docRect().size();
    img::cropDocument(doc_, toRect(r), deletePixels);
    mapSamplers([r](QPoint p) { return p - r.topLeft(); });
    // L'arrière-plan n'a pas de transparence : ce qui s'ajoute prend la couleur demandée
    if (doc_.hasBackground()) img::fillBehind(doc_.layer(0), doc_.bounds(), fill);
    geometryChanged(before, label, true);
}

QString Session::contentAwareCropRefusal() const
{
    const img::Layer* l = doc_.activeLayer();
    int selected = 0;
    for (int i = 0; i < doc_.layerCount(); ++i) selected += doc_.isSelected(i) ? 1 : 0;
    if (selected > 1) return tr("Le remplissage d'après le contenu demande un seul calque sélectionné"); // PhotoCraft #28492
    if (!l) return tr("Le remplissage d'après le contenu demande un calque sélectionné");
    if (!l->hasPixels() || l->text || l->shape || l->smart) return tr("Le remplissage d'après le contenu demande un calque de pixels actif");
    if (l->background && doc_.layerCount() > 1) return tr("Le remplissage d'après le contenu n'est pas disponible sur l'Arrière-plan quand le document a d'autres calques");
    return {};
}

void Session::cropFrame(const img::CropFrame& frame, const CropOptions& o)
{
    // Un recadrage tourné, joué par un script, est refusé en Bitmap (PhotoCraft #17678)
    if (doc_.color.format.mode == img::ColorMode::Bitmap && std::fmod(frame.angle, 360.0) != 0)
        return emit refused(tr("Impossible de recadrer en tournant une image en mode Bitmap (convertissez l'image en niveaux de gris)."));
    const QSize before = docRect().size();
    img::Mask kept;
    if (o.keepSelection && doc_.hasSelection()) {
        const img::Rect r = frame.rounded();
        std::vector<uint8_t> bytes(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        for (int y = 0; y < r.h; ++y) doc_.selection().readRow(r.y + y, r.x, r.w, bytes.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w));
        kept = img::Mask::fromBytes(r.w, r.h, bytes.data(), r.w);
    }
    // Seul un plan unique couvrant le canevas entier suit le cadre, même incliné (PhotoCraft #8111).
    // Les autres gardent la géométrie calculée par la rotation et le déplacement de l'origine.
    int board = -1;
    if (o.fitArtboard) {
        for (int i = 0; i < doc_.layerCount(); ++i) {
            const auto& b = doc_.layer(i).artboard;
            if (!b) continue;
            if (board >= 0 || b->rect != doc_.bounds()) {
                board = -1;
                break;
            }
            board = i;
        }
    }
    // Sans supprimer les pixels rognés, l'arrière-plan devient « Calque 0 », remplissage compris (PhotoCraft #10867, #28487)
    const bool unlock = !o.deletePixels && doc_.hasBackground();
    if (unlock) unlockBackground(doc_.layer(0));
    const img::CropResult done = img::cropToFrame(doc_, frame, o.deletePixels, o.contentAware, unlock ? 0 : -1);
    if (board >= 0) doc_.layer(board).artboard->rect = doc_.bounds();
    if (doc_.hasBackground()) img::fillBehind(doc_.layer(0), doc_.bounds(), o.fill);
    const QSize cut = docRect().size(), size = o.target.isEmpty() ? cut : o.target;
    if (size != cut) img::resizeDocument(doc_, size.width(), size.height(), doc_.color.format.mode == img::ColorMode::Indexed ? img::Resample::Nearest : o.resample);
    if (o.resolution > 0) doc_.resolution = o.resolution;
    if (!kept.empty()) doc_.setSelection(std::move(kept));
    mapSamplers([&](QPoint p) {
        const img::PointF q = done.map.map(p.x() + 0.5, p.y() + 0.5);
        return QPoint(static_cast<int>(std::floor(q.x * size.width() / cut.width())), static_cast<int>(std::floor(q.y * size.height() / cut.height())));
    });
    geometryChanged(before, done.filled ? tr("Recadrage d'après le contenu") : tr("Recadrer"), true);
}

void Session::resizeCanvas(const QRect& r, img::Rgba8 fill)
{
    if (r.isEmpty() || r == docRect()) return;
    const QSize before = docRect().size();
    if (r.size() != before) doc_.clearSelection(); // Annuler la rend avec la taille (PhotoCraft #14539)
    img::resizeCanvas(doc_, toRect(r));
    mapSamplers([r](QPoint p) { return p - r.topLeft(); });
    if (doc_.hasBackground()) img::fillBehind(doc_.layer(0), doc_.bounds(), fill);
    geometryChanged(before, tr("Taille de la zone de travail"), true);
}

bool Session::perspectiveCrop(const img::Quad& q, int width, int height, img::Rgba8 fill, img::Resample method, double resolution)
{
    const QSize before = docRect().size();
    if (!img::perspectiveCrop(doc_, q, width, height, method)) return false;
    if (resolution > 0) doc_.resolution = resolution; // le champ de la barre d'options (PhotoCraft #11977)
    readSamplers();
    if (doc_.hasBackground()) img::fillBehind(doc_.layer(0), doc_.bounds(), fill);
    geometryChanged(before, tr("Correction de perspective par recadrage"), true);
    return true;
}

void Session::resizeImage(int width, int height, img::Resample method, double resolution, bool scaleStyles, int noise)
{
    const bool sameSize = QSize(width, height) == docRect().size();
    const bool sameRes = resolution <= 0 || std::abs(resolution - doc_.resolution) < 1e-6;
    if (width < 1 || height < 1 || (sameSize && sameRes)) return;
    // La ligne de la Règle part, rééchantillonnage ou résolution seule ; l'échelle de mesure et le journal restent (PhotoCraft #16575)
    const auto clearRuler = [this] {
        doc_.newRulerFrame(); // Annuler la rend
        if (!doc_.ruler) return;
        doc_.ruler.reset();
        emit rulerCleared();
    };
    if (sameSize) { // la résolution seule : rien ne change dans les pixels
        clearRuler();
        doc_.resolution = resolution;
        commit(tr("Taille de l'image"));
        return;
    }
    // Une taille que la mémoire ne peut pas tenir ne commence pas (PhotoCraft #1544)
    const uint64_t pixel = static_cast<uint64_t>(doc_.color.format.colors() + 1) * img::sampleBytes(doc_.color.format.sample);
    if (const uint64_t bytes = static_cast<uint64_t>(width) * height * pixel, room = img::rasterBudget(img::measureMemory()); bytes > room) {
        const QLocale locale;
        const auto size = [&](uint64_t n) { return locale.formattedDataSize(static_cast<qint64>(n)); };
        return emit refused(tr("Une image de %1 × %2 pixels prendrait %3, et cet ordinateur ne peut en tenir que %4 : choisissez une taille plus petite.")
                                .arg(width).arg(height).arg(size(bytes), size(room)));
    }
    // Couleurs indexées et Bitmap ne gardent que leurs couleurs : toujours au plus proche (PhotoCraft #14791)
    if (doc_.color.format.mode == img::ColorMode::Indexed || doc_.color.format.mode == img::ColorMode::Bitmap) method = img::Resample::Nearest;
    changeWhole(tr("Taille de l'image"), [=](img::Document& doc) {
        if (resolution > 0) doc.resolution = resolution;
        img::resizeDocument(doc, width, height, method, scaleStyles, noise);
        return true;
    }, [=, this](img::Document made) {
        clearRuler();
        made.ruler.reset();
        made.newRulerFrame();
        const QSize before = docRect().size();
        doc_ = std::move(made);
        mapSamplers([&](QPoint p) {
            return QPoint(static_cast<int>((p.x() + 0.5) * width / before.width()), static_cast<int>((p.y() + 0.5) * height / before.height()));
        });
        geometryChanged(before, tr("Taille de l'image"), true);
    });
}

void Session::turn(img::Turn turn)
{
    const bool flip = turn == img::Turn::FlipHorizontal || turn == img::Turn::FlipVertical;
    const QString label = flip ? tr("Symétrie de la zone de travail") : tr("Rotation de l'image");
    changeWhole(label, [turn](img::Document& doc) {
        doc.clearSelection(); // elle part avec la rotation, dans le même état (PhotoCraft #30408)
        img::turnDocument(doc, turn);
        return true;
    }, [=, this](img::Document made) {
        const QSize before = docRect().size();
        if (doc_.hasSelection()) lastSelection_ = doc_.selection();
        doc_ = std::move(made);
        const int w = before.width(), h = before.height();
        mapSamplers([&](QPoint p) {
            switch (turn) {
            case img::Turn::Rotate180: return QPoint(w - 1 - p.x(), h - 1 - p.y());
            case img::Turn::Rotate90Cw: return QPoint(h - 1 - p.y(), p.x());
            case img::Turn::Rotate90Ccw: return QPoint(p.y(), w - 1 - p.x());
            case img::Turn::FlipHorizontal: return QPoint(w - 1 - p.x(), p.y());
            case img::Turn::FlipVertical: return QPoint(p.x(), h - 1 - p.y());
            }
            return p;
        });
        geometryChanged(before, label, true);
    });
}

std::optional<QRectF> Session::loneTextFrame() const
{
    const img::Layer* l = doc_.activeLayer();
    // Un masque de fusion ou vectoriel n'y change rien, sauf s'il est lui-même la cible (PhotoCraft #20036)
    if (!l || !l->text || maskTransformTarget() || editingVectorMask() || doc_.hasSelection() || !transformMembers().empty() || !l->hasPixels()) return std::nullopt;
    return textFrame(*l->text, true);
}

std::optional<img::Rect> Session::wholeTransformBounds() const
{
    if (!floating_ || floating_->outline || floating_->maskOnly || floating_->ofPath() || floating_->shape || !floating_->members.empty() ||
        !floating_->selection.empty() || floating_->original.text)
        return std::nullopt;
    const img::Rect b = img::contentBounds(floating_->original);
    return b.empty() ? std::nullopt : std::optional(b);
}

std::optional<std::pair<QRectF, img::Homography>> Session::smartBox(int i) const
{
    if (i < 0 || i >= doc_.layerCount()) return std::nullopt;
    const img::Layer& l = doc_.layer(i);
    if (!l.smart || !l.smart->contents || img::frameOf(doc_, i) >= 0) return std::nullopt;
    const auto pose = img::smartPose(l);
    if (!pose) return std::nullopt;
    return std::pair{QRectF(0, 0, l.smart->contents->width(), l.smart->contents->height()), *pose};
}

std::optional<QRect> Session::loneTextBox() const
{
    const std::optional<QRectF> frame = loneTextFrame();
    if (!frame) return std::nullopt;
    if (doc_.activeLayer()->text->box) return frame->toAlignedRect();
    // Texte de point : chaque côté au pixel le plus proche (PhotoCraft #20136) ; un texte minuscule garde un pixel
    const int x = static_cast<int>(std::floor(frame->left() + 0.5)), y = static_cast<int>(std::floor(frame->top() + 0.5));
    return QRect(QPoint(x, y), QPoint(std::max(static_cast<int>(std::floor(frame->right() + 0.5)), x + 1) - 1, std::max(static_cast<int>(std::floor(frame->bottom() + 0.5)), y + 1) - 1));
}

// Le masque vectoriel visé tourne ou se reflète seul, lié ou non, autour du centre de son tracé, tangentes comprises
// (PhotoCraft #12283) ; seul « Tout verrouiller » le retient (#28136)
void Session::turnVectorMask(img::Turn turn)
{
    img::Layer& layer = *doc_.activeLayer();
    const auto box = layer.vmask->path.controlBounds();
    if (!box || (layer.allLocks() & img::LockAll)) return;
    const double sx = (*box)[0] + (*box)[2], sy = (*box)[1] + (*box)[3], cx = sx / 2, cy = sy / 2;
    const img::Path before = layer.vmask->path;
    img::mapVectorMask(*layer.vmask, [&](double x, double y) {
        switch (turn) {
        case img::Turn::Rotate180: return std::pair{sx - x, sy - y};
        case img::Turn::Rotate90Cw: return std::pair{cx + cy - y, x + cy - cx};
        case img::Turn::Rotate90Ccw: return std::pair{y + cx - cy, cx + cy - x};
        case img::Turn::FlipHorizontal: return std::pair{sx - x, y};
        case img::Turn::FlipVertical: break;
        }
        return std::pair{x, sy - y};
    });
    if (layer.vmask->path == before) return;
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    commit(tr("Transformer le tracé"));
}

// Le nom de l'étape est celui de la commande (PhotoCraft #17898)
static QString turnLabel(img::Turn turn)
{
    switch (turn) {
    case img::Turn::FlipHorizontal: return Session::tr("Symétrie axe horizontal");
    case img::Turn::FlipVertical: return Session::tr("Symétrie axe vertical");
    default: return Session::tr("Rotation");
    }
}

std::optional<std::pair<QPointF, QPointF>> Session::turnLayer(img::Turn turn)
{
    if (editingVectorMask()) {
        turnVectorMask(turn);
        return std::nullopt;
    }
    const auto moved = [turn](const img::Rect& r) { // un quart de tour garde les pixels sur la grille
        const bool quarter = turn == img::Turn::Rotate90Cw || turn == img::Turn::Rotate90Ccw;
        const double shift = quarter && ((r.w - r.h) & 1) ? 0.5 : 0; // la demi-largeur arrondie vers le bas
        const QPointF c = QRectF(toQRect(r)).center();
        return std::pair{c, QPointF(c.x() - shift, c.y() - shift)};
    };
    const std::vector<int> many = transformMembers();
    const bool limited = std::ranges::any_of(many, [this](int i) { return limitedBySelection(i); });
    if (!many.empty() && !limited) {
        // Groupe ou plusieurs calques : ils tournent ensemble, autour du centre de leur cadre commun
        img::Rect frame;
        if (backgroundAmong()) return std::nullopt;
        for (int i : many) {
            const img::Layer& l = doc_.layer(i);
            if (transformLocked(i)) return std::nullopt;
            frame = frame.united(memberFrame(l));
        }
        if (frame.empty()) return std::nullopt;
        for (int i : many) {
            img::Layer& l = doc_.layer(i);
            if (img::layerFrame(l).empty() && !l.mask && !l.vmask) continue;
            unlockBackground(l);
            img::turnLayer(l, turn, &frame, drawnMethod());
            linkMoment_.together.push_back(l.uid);
        }
        geometryChanged(docRect().size(), turnLabel(turn));
        return moved(frame);
    }
    img::Layer* layer = doc_.activeLayer();
    const bool mask = maskTransformTarget();
    if (!layer || (!limited && (mask ? maskTransformLocked() : layer->group || transformLocked(doc_.active())))) return std::nullopt;
    if (mask || limited || (doc_.hasSelection() && !editingMask() && layer->hasPixels() && !layer->text && !layer->shape && !layer->adjustment)) {
        // Avec une sélection, seuls les pixels sélectionnés tournent, autour du centre de leur cadre (Photoshop) ;
        // la sélection les suit ; de plusieurs calques aussi (PhotoCraft)
        if (!beginTransform()) return std::nullopt;
        const img::Rect b = toRect(floating_->limits.isEmpty() ? floating_->rect : floating_->limits);
        const bool whole = !floating_->maskOnly && allColorsTargeted() && alphaTarget() < 0 && !inQuickMask();
        const bool quarter = turn == img::Turn::Rotate90Cw || turn == img::Turn::Rotate90Ccw;
        const int ow = quarter ? b.h : b.w, oh = quarter ? b.w : b.h;
        const auto floorDiv = [](int a, int n) { return a >= 0 ? a / n : -((-a + n - 1) / n); };
        const double ox = b.x + floorDiv(b.w - ow, 2), oy = b.y + floorDiv(b.h - oh, 2);
        img::Affine m;
        switch (turn) {
        case img::Turn::Rotate180: m = {-1, 0, 0, -1, ox + b.w + b.x, oy + b.h + b.y}; break;
        case img::Turn::Rotate90Cw: m = {0, 1, -1, 0, ox + b.h + b.y, oy - b.x}; break;
        case img::Turn::Rotate90Ccw: m = {0, -1, 1, 0, ox - b.y, oy + b.w + b.x}; break;
        case img::Turn::FlipHorizontal: m = {-1, 0, 0, 1, ox + b.w + b.x, 0}; break;
        case img::Turn::FlipVertical: m = {1, 0, 0, -1, 0, oy + b.h + b.y}; break;
        }
        const bool flip = turn == img::Turn::FlipHorizontal || turn == img::Turn::FlipVertical;
        // Un masque ou une couche visés n'ont pas été mesurés
        endTransform(&m, img::Resample::Nearest, flip && (mask || grayTarget()) ? tr("Symétrie") : turnLabel(turn));
        return whole ? std::optional(moved(b)) : std::nullopt;
    }
    if (img::contentBounds(*layer).empty() && !(layer->shape && layer->vmask && !layer->vmask->path.empty()) && !((layer->adjustment || layer->filterLayer) && layer->mask)) return std::nullopt;
    std::optional<std::pair<QPointF, QPointF>> about;
    unlockBackground(*layer);
    const std::optional<QRectF> frame = loneTextFrame();
    if (frame && !layer->text->box && !layer->mask && !layer->vmask) {
        // Texte de point : sa matrice tourne autour du centre exact de sa ligne ; la même commande répétée le ramène
        const double sx = 2 * frame->center().x(), sy = 2 * frame->center().y(), cx = sx / 2, cy = sy / 2;
        img::TextContent t = *layer->text;
        switch (turn) {
        case img::Turn::Rotate180: t.transform({-1, 0, 0, -1, sx, sy}); break;
        case img::Turn::Rotate90Cw: t.transform({0, 1, -1, 0, cx + cy, cy - cx}); break;
        case img::Turn::Rotate90Ccw: t.transform({0, -1, 1, 0, cx - cy, cx + cy}); break;
        case img::Turn::FlipHorizontal: t.transform({-1, 0, 0, 1, sx, 0}); break;
        case img::Turn::FlipVertical: t.transform({1, 0, 0, -1, 0, sy}); break;
        }
        layer->text = std::make_shared<const img::TextContent>(std::move(t));
        about = {frame->center(), frame->center()};
    } else {
        const img::Rect box = frame ? toRect(*loneTextBox()) : img::Rect{};
        const img::Rect content = frame ? box : img::layerFrame(*layer);
        if (!content.empty() && allColorsTargeted()) about = moved(content);
        img::turnLayer(*layer, turn, frame ? &box : nullptr, drawnMethod());
    }
    geometryChanged(docRect().size(), turnLabel(turn));
    return about;
}

bool Session::trim(img::TrimBasis basis, img::TrimSides sides)
{
    // Aucun côté, ou rien à garder : rien ne se passe ; un contenu qui touche tous les bords laisse un état (PhotoCraft #26690)
    if (!sides.top && !sides.bottom && !sides.left && !sides.right) return false;
    if (basis == img::TrimBasis::Transparent && trimTransparentRefused()) return false;
    const img::Rect r = img::trimBounds(doc_, basis, sides);
    if (r.empty()) return false;
    crop(toQRect(r), true, tr("Rogner"));
    return true;
}

void Session::revealAll()
{
    const img::Rect r = img::revealAllBounds(doc_);
    if (r == doc_.bounds()) return;
    crop(toQRect(r), false, tr("Tout faire apparaître"));
}

void Session::rotateImage(double degrees, img::Rgba8 fill, img::Resample method)
{
    if (std::fmod(degrees, 360.0) == 0) return;
    changeWhole(tr("Rotation de l'image"), [=](img::Document& doc) {
        doc.clearSelection(); // PhotoCraft #30408
        const bool boards = std::ranges::any_of(doc.layers(), [](const img::Layer& l) { return bool(l.artboard); });
        img::rotateDocument(doc, degrees, img::withoutVariants(method), !boards && doc.color.format.mode != img::ColorMode::Indexed);
        if (doc.hasBackground()) img::fillBehind(doc.layer(0), doc.bounds(), fill);
        return true;
    }, [this, degrees](img::Document made) {
        const QSize before = docRect().size(), after(made.width(), made.height());
        if (doc_.hasSelection()) lastSelection_ = doc_.selection();
        doc_ = std::move(made);
        // Un point d'échantillonnage suit le centre de son pixel, autour de celui de l'image (PhotoCraft #7372)
        mapSamplers([=, a = degrees * std::numbers::pi / 180](QPoint p) {
            const double x = p.x() + 0.5 - before.width() / 2.0, y = p.y() + 0.5 - before.height() / 2.0;
            return QPoint(static_cast<int>(std::floor(after.width() / 2.0 + std::cos(a) * x - std::sin(a) * y + 1e-6)),
                          static_cast<int>(std::floor(after.height() / 2.0 + std::sin(a) * x + std::cos(a) * y + 1e-6)));
        });
        geometryChanged(before, tr("Rotation de l'image"), true);
    });
}

bool Session::contentAwareFill(img::BlendMode mode, float opacity, bool preserveTransparency, const QString& label, bool adapt, const img::TurnedSources& turned)
{
    if (allInks()) {
        emit refused(tr("Le remplissage d'après le contenu ne va pas dans toutes les couches d'un document Multicouche : ciblez une couche."));
        return false;
    }
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !doc_.hasSelection() || targetLocked() || refusedBeforeClip()) return false;
    img::Plane* target = paintTarget();
    if (!target) return false;
    const bool keepAlpha = !grayTarget() && (preserveTransparency || layer->transparencyLocked());
    const auto fill = [=](img::Plane& plane, const img::Document& doc) {
        return img::contentAwareFill(plane, doc.selection(), doc.bounds(), mode, opacity, keepAlpha, adapt, {}, nullptr, false, turned);
    };
    if (editingFilterMask()) return painted(fill(*target, doc_), label); // sa copie peinte n'est pas dans le document
    // Le calcul prend des secondes sur une grande sélection : il finit à part (PhotoCraft #22244)
    const int alpha = alphaTarget();
    const bool mask = alpha < 0 && editingMask();
    const auto changed = std::make_shared<img::Rect>();
    const uint64_t state = history_.stateId(history_.index());
    changeWhole(label, [=](img::Document& doc) {
        img::Plane* plane = alpha >= 0 ? static_cast<img::Plane*>(&doc.channels[static_cast<size_t>(alpha)].plane) : mask ? static_cast<img::Plane*>(doc.chosenMask()) : doc.activeLayer();
        *changed = plane ? fill(*plane, doc) : img::Rect{};
        return !changed->empty();
    }, [this, changed, label](img::Document made) {
        doc_ = std::move(made);
        painted(*changed, label);
    });
    return isLate() || history_.stateId(history_.index()) != state;
}

QString Session::contentAwareFillUnavailable() const
{
    if (doc_.color.format.mode == img::ColorMode::Indexed) return tr("Non disponible en mode Couleurs indexées.");
    const img::Layer* l = doc_.activeLayer();
    if (!l) return tr("Aucun calque actif.");
    if (!l->hasPixels() || l->text || l->smart) return tr("Le calque actif n'est pas un calque de pixels.");
    if (!doc_.shown(doc_.active())) return tr("Le calque « %1 » est masqué.").arg(QString::fromStdString(l->name));
    // Verrouillé lui-même, le calque garde la commande : l'espace de travail s'ouvre, et c'est Appliquer qui refuse
    // (PhotoCraft #23469). Dans un groupe verrouillé, ni lui ni un nouveau calque ne recevraient le résultat (#20772)
    if (l->groupLocks & (img::LockPixels | img::LockAll)) return tr("Le groupe du calque est verrouillé : le Remplissage d'après le contenu ne peut pas y ajouter de calque.");
    if (!doc_.hasSelection() || doc_.selection().bounds().empty()) return tr("Sélectionnez ce qu'il faut retirer.");
    return {};
}

Session::CafInput Session::contentAwareInput(int layer, bool sampleAll) const
{
    CafInput in;
    if (layer < 0 || layer >= doc_.layerCount()) return in;
    in.layer = static_cast<const img::Plane&>(doc_.layer(layer));
    if (sampleAll) in.sample = imageSampler();
    in.selection = doc_.selection();
    in.canvas = doc_.bounds();
    return in;
}

bool Session::deleteAndFillSelection(QString* error)
{
    const auto fail = [&](const QString& why) {
        if (error) *error = why;
        return false;
    };
    if (const QString why = contentAwareFillUnavailable(); !why.isEmpty()) return fail(why);
    if (doc_.activeLayer()->pixelsLocked())
        return fail(tr("Le calque est verrouillé : le Remplissage d'après le contenu ne peut pas le remplir."));
    struct Ready {
        img::CafPlan plan;
        std::optional<float> alpha;
    };
    const auto prepare = [](const img::Document& doc, std::string& why) -> std::optional<Ready> {
        const img::Plane& own = *doc.activeLayer();
        img::CafRequest request;
        request.sampling = img::CafSampling::Rectangular;
        std::optional<img::CafPlan> plan = img::contentAwarePlan(own, {}, doc.selection(), doc.bounds(), request, &why);
        // Un calque sans aucun pixel dans la fenêtre lit l'image visible (PhotoCraft #4133)
        const auto blank = [](const img::CafPlan& p) {
            for (size_t i = static_cast<size_t>(p.ch) - 1; i < p.img.size(); i += static_cast<size_t>(p.ch))
                if (p.img[i] > 0) return false;
            return true;
        };
        if (plan && blank(*plan)) plan = img::contentAwarePlan(own, img::PixelSource::of(img::mergedPlane(doc)), doc.selection(), doc.bounds(), request, &why);
        if (!plan) return std::nullopt;
        Ready r{std::move(*plan), {}};
        if (img::prepareDeleteAndFill(r.plan, r.alpha)) return r;
        why = img::kCafNothingToSample;
        return std::nullopt;
    };
    std::string why;
    std::optional<Ready> ready = prepare(doc_, why);
    if (!ready) return fail(QString::fromStdString(why));
    // Comme pour Remplir (PhotoCraft #22244). La préparation sert une fois : refait après un autre changement, le calcul part de
    // l'image de ce moment
    const auto first = std::make_shared<std::optional<Ready>>(std::move(ready));
    const auto changed = std::make_shared<img::Rect>();
    const QString label = tr("Supprimer et remplir la sélection");
    changeWhole(label, [=](img::Document& doc) {
        std::string none;
        std::optional<Ready> r = std::exchange(*first, std::nullopt);
        if (!r) r = prepare(doc, none);
        if (!r) return false;
        std::vector<float> filled = img::contentAwareFilled(r->plan, img::detail::cancelFlag);
        img::cancellationPoint();
        if (r->alpha) img::setFilledAlpha(r->plan, filled, *r->alpha);
        img::Layer& target = *doc.activeLayer();
        *changed = img::writeContentAwareFill(target, r->plan, filled, target.transparencyLocked());
        if (changed->empty()) *changed = r->plan.window;
        doc.clearSelection();
        return true;
    }, [this, changed, label](img::Document made) {
        doc_ = std::move(made);
        emit selectionChanged();
        painted(*changed, label);
    });
    return true;
}

bool Session::contentAwareFillWorkspace(int index, const img::CafRequest& request, CafOutput output, bool sampleAll, QString* error)
{
    const auto fail = [&](const QString& why) {
        if (error) *error = why;
        return false;
    };
    if (index < 0 || index >= doc_.layerCount()) return fail(tr("Aucun calque actif."));
    const img::Layer& source = doc_.layer(index);
    if (!source.hasPixels() || source.text || source.smart) return fail(tr("Le calque actif n'est pas un calque de pixels."));
    // Verrouillé lui-même : aucune sortie ; verrouillé par son groupe : ni lui ni sa copie, et pas de nouveau calque
    // dans le groupe
    const bool own = source.locks & (img::LockPixels | img::LockAll);
    const bool inherited = source.groupLocks & (img::LockPixels | img::LockAll);
    if (own || (output != CafOutput::NewLayer && inherited))
        return fail(tr("Le calque est verrouillé : le Remplissage d'après le contenu ne peut pas le remplir."));
    if (output == CafOutput::NewLayer && inherited)
        return fail(tr("Le groupe du calque est verrouillé : le Remplissage d'après le contenu ne peut pas y ajouter de calque."));
    const auto planned = [index, request, sampleAll](const img::Document& doc, std::string* why) {
        const img::PixelSource sample = sampleAll ? img::PixelSource::of(img::mergedPlane(doc)) : img::PixelSource{};
        return img::contentAwarePlan(doc.layer(index), sample, doc.selection(), doc.bounds(), request, why);
    };
    std::string why;
    std::optional<img::CafPlan> plan = planned(doc_, &why);
    if (!plan) return fail(QString::fromStdString(why));
    if (!plan->hasSource()) {
        // Tout le document à remplir avec la zone Automatique : rien ne se passe, sans erreur (#14253)
        const auto holes = static_cast<long long>(std::count(plan->hole.begin(), plan->hole.end(), 1));
        if (request.sampling == img::CafSampling::Auto && holes == static_cast<long long>(doc_.width()) * doc_.height()) return true;
        return fail(QString::fromStdString(img::kCafNothingToSample));
    }
    // Comme pour Remplir (PhotoCraft #22244) : le plan déjà fait sert une fois
    const auto first = std::make_shared<std::optional<img::CafPlan>>(std::move(plan));
    const auto changed = std::make_shared<img::Rect>();
    const QString label = tr("Remplissage d'après le contenu");
    changeWhole(label, [=, uid = source.uid, suffix = copySuffix()](img::Document& doc) {
        if (index >= doc.layerCount() || doc.layer(index).uid != uid) return false;
        std::optional<img::CafPlan> p = std::exchange(*first, std::nullopt);
        if (!p) p = planned(doc, nullptr);
        if (!p || !p->hasSource()) return false;
        const std::vector<float> filled = img::contentAwareFilled(*p, img::detail::cancelFlag);
        img::cancellationPoint();
        const std::string name = doc.copyName(doc.layer(index).name, suffix);
        doc.setActive(index);
        switch (output) {
        case CafOutput::Current: *changed = img::writeContentAwareFill(doc.layer(index), *p, filled); break;
        case CafOutput::NewLayer: {
            img::Plane result;
            if (!doc.color.format.plainRgb8()) result.pixels.setColor(std::make_shared<const img::DocumentColor>(doc.color));
            *changed = img::writeContentAwareFill(result, *p, filled);
            const int at = doc.addLayer(name);
            static_cast<img::Plane&>(doc.layer(at)) = std::move(result);
            break;
        }
        case CafOutput::Duplicate: {
            const int at = doc.duplicateLayer(index);
            doc.layer(at).name = name;
            doc.setActive(at);
            *changed = img::writeContentAwareFill(doc.layer(at), *p, filled);
            break;
        }
        }
        // Un état de l'historique même quand le remplissage redonne les mêmes pixels (une texture régulière)
        if (changed->empty()) *changed = p->window;
        return true;
    }, [this, changed, label](img::Document made) {
        doc_ = std::move(made);
        painted(*changed, label);
    });
    return true;
}

img::Plane Session::visibleImage() const { return img::mergedPlane(doc_); }

img::PixelSource Session::imageSampler() const
{
    return img::PixelSource::of(visibleImage());
}

bool Session::removeStrokes(const std::vector<img::RemoveArea>& strokes, const RemoveSettings& settings)
{
    if (allInks() && !inkPass_) return eachInk([&] { return removeStrokes(strokes, settings); });
    img::Layer* layer = doc_.activeLayer();
    const bool under = removeFillsPixels(), gray = grayTarget() && !under;
    img::Plane* target = under ? layer : paintTarget();
    if (!target || (under ? layer->pixelsLocked() : targetLocked()) || refusedBeforeClip(under)) return false;
    const bool added = !gray && (settings.newLayer || layer->smart);
    const std::string base = tr("Modifications de l'outil Retirer").toStdString();
    // Rien ici ne lit la session : le document reçu peut être une copie, dans un autre fil
    const auto remove = [strokes, settings, gray, added, base](img::Document& doc, img::Plane& plane) -> img::Rect {
        const img::Layer* const active = doc.activeLayer();
        img::PixelSource sample = img::PixelSource::of(settings.allLayers && !gray ? img::mergedPlane(doc) : plane);
        const img::Mask selection = doc.hasSelection() ? doc.selection() : img::Mask{};
        if (!added) return img::removeStrokes(plane, strokes, sample, selection, !gray && active->transparencyLocked(), doc.bounds());
        // Un calque transparent autour du trait, comme le résultat du trait d'avant : le nouveau calque se remplit d'après ce qui se
        // voit, sans les réglages placés au-dessus, qui agiront sur lui. Un calque sans aucun pixel ne donne rien (PhotoCraft #32979)
        if (settings.newLayer && !settings.allLayers && !active->smart && !img::contentBounds(plane).empty() &&
            !img::removalSeesOwnPixels(plane, strokes, selection, doc.bounds())) {
            img::Document below = doc;
            for (const int i : doc.actingAbove(doc.active())) below.layer(i).visible = false;
            sample = img::PixelSource::of(img::mergedPlane(below));
        }
        img::Plane result;
        if (!doc.color.format.plainRgb8()) result.pixels.setColor(std::make_shared<const img::DocumentColor>(doc.color));
        const img::Rect changed = img::removeStrokes(result, strokes, sample, selection, false, doc.bounds());
        // Rien à voir autour : pas de calque vide ; un objet dynamique qui lit tous les calques ajoute le sien quand même
        if (changed.empty() || (!(active->smart && settings.allLayers) && img::contentBounds(result).empty())) return {};
        // Nom libre : « … », puis « … 1 », « … 2 »
        const auto taken = [&doc](const std::string& name) { return std::ranges::any_of(doc.layers(), [&](const img::Layer& l) { return l.name == name; }); };
        std::string name = base;
        for (int n = 1; taken(name); ++n) name = base + " " + std::to_string(n);
        const bool clipped = active->clipped;
        const int at = doc.addLayer(name, {}, img::Document::Above);
        static_cast<img::Plane&>(doc.layer(at)) = std::move(result);
        doc.layer(at).clipped = clipped;
        return changed;
    };
    const QString label = toolName(Tool::Remove);
    if (inkPass_ || editingFilterMask()) return painted(remove(doc_, *target), label); // l'encre suivante attend ; la copie peinte n'est pas dans le document
    // Le calcul prend des secondes sur un grand trait : il finit à part (PhotoCraft #22244)
    const int alpha = alphaTarget();
    const bool mask = alpha < 0 && !under && editingMask();
    const auto changed = std::make_shared<img::Rect>();
    const uint64_t state = history_.stateId(history_.index());
    changeWhole(label, [=](img::Document& doc) {
        img::Plane* plane = alpha >= 0 ? static_cast<img::Plane*>(&doc.channels[static_cast<size_t>(alpha)].plane) : mask ? static_cast<img::Plane*>(doc.chosenMask()) : doc.activeLayer();
        *changed = plane ? remove(doc, *plane) : img::Rect{};
        return !changed->empty();
    }, [this, changed, label](img::Document made) {
        doc_ = std::move(made);
        painted(*changed, label);
    });
    return isLate() || history_.stateId(history_.index()) != state;
}

img::ContentMove Session::contentMoveOf(QPoint offset, const PatchSettings& settings, const ContentMoveTransform& t)
{
    img::ContentMove move{offset.x(), offset.y(), settings.extend, settings.structure, settings.color};
    move.scaleX = t.scaleX, move.scaleY = t.scaleY, move.rotate = t.rotate;
    return move;
}

QString Session::contentMoveRefusal(img::ContentMoveCheck check)
{
    switch (check) {
    case img::ContentMoveCheck::Ok: return {};
    case img::ContentMoveCheck::Empty: return tr("La sélection est vide.");
    case img::ContentMoveCheck::TooLarge: return tr("La sélection est trop grande pour être déplacée.");
    case img::ContentMoveCheck::TransformTooLarge: return tr("La sélection transformée est trop grande pour être déplacée.");
    case img::ContentMoveCheck::BadScale: return tr("L'échelle doit être comprise entre 1 et 10 000 %.");
    case img::ContentMoveCheck::BadRotate: return tr("La rotation doit être comprise entre −36 000 et 36 000 degrés.");
    case img::ContentMoveCheck::NoMove: return tr("Faites glisser la sélection là où le contenu doit aller.");
    case img::ContentMoveCheck::OffCanvas: return tr("Aucun pixel sélectionné ne tombe sur l'image.");
    }
    return {};
}

QString Session::contentMoveProblem(QPoint offset, const PatchSettings& settings) const
{
    return contentMoveRefusal(img::checkContentMove(doc_.selection(), doc_.bounds(), contentMoveOf(offset, settings, {})));
}

bool Session::contentAwareMove(QPoint offset, const PatchSettings& settings, const ContentMoveTransform& transform, QString* why)
{
    if (allInks() && !inkPass_)
        return eachInk([&, start = doc_.selection()] { // la sélection suit le contenu : chaque encre part de la première
            doc_.setSelection(start);
            return contentAwareMove(offset, settings, transform, why);
        });
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !doc_.hasSelection() || targetLocked() || refusedBeforeClip()) return false;
    img::Plane* target = paintTarget();
    if (!target) return false;
    const bool keepAlpha = !grayTarget() && layer->transparencyLocked();
    const img::Mask sel = doc_.selection();
    const img::ContentMove move = contentMoveOf(offset, settings, transform);
    if (const img::ContentMoveCheck c = img::checkContentMove(sel, doc_.bounds(), move); c != img::ContentMoveCheck::Ok) {
        if (why) *why = contentMoveRefusal(c);
        return false;
    }
    if (!settings.moveAllLayers && patchAreaEmpty({})) { // rien à déplacer sur ce calque (PhotoCraft #12387)
        if (why) *why = tr("Impossible d'utiliser l'outil Déplacement basé sur le contenu : la zone sélectionnée est vide.");
        return false;
    }
    const img::Rect changed = img::contentAwareMove(*target, sel, doc_.bounds(), move, keepAlpha,
                                                    settings.moveAllLayers && !grayTarget() ? imageSampler() : nullptr);
    if (changed.empty()) return false;
    // La sélection suit le contenu, là seulement où il est tombé sur l'image
    img::Mask followed = img::contentMoveSelection(sel, doc_.bounds(), move);
    if (followed.empty()) doc_.clearSelection();
    else doc_.setSelection(std::move(followed));
    emit selectionChanged();
    return painted(changed, tr("Sélection déplacée selon le contenu")); // le contour tracé avec l'outil porte son nom (PhotoCraft #12184)
}

std::optional<Session::ContentMoveInput> Session::contentMoveInput(QPoint offset, const PatchSettings& settings, const ContentMoveTransform& transform)
{
    endContentMovePreview(); // l'aperçu se calcule toujours sur les pixels d'avant
    img::Layer* layer = doc_.activeLayer();
    img::Plane* target = paintTarget();
    if (!layer || !target || !doc_.hasSelection() || targetLocked()) return std::nullopt;
    ContentMoveInput in{*target, doc_.selection(), doc_.bounds(), contentMoveOf(offset, settings, transform), !grayTarget() && layer->transparencyLocked(), {}};
    in.move.margin = 48; // une petite marge : l'aperçu se calcule vite (PhotoCraft PREVIEW_MARGIN)
    if (img::checkContentMove(in.selection, in.canvas, in.move) != img::ContentMoveCheck::Ok) return std::nullopt;
    if (settings.moveAllLayers && !grayTarget()) in.sample = imageSampler();
    return in;
}

void Session::showContentMovePreview(const img::Plane& result, img::Rect changed)
{
    img::Plane* target = paintTarget();
    if (!target) return;
    if (!preview_) preview_ = Preview{target->pixels, {}};
    target->pixels = result.pixels;
    emit pixelsChanged(toQRect(preview_->shown.united(changed)));
    preview_->shown = changed;
}

void Session::endContentMovePreview()
{
    if (preview_) endPreview(false, {});
}

bool Session::patchAreaEmpty(QPoint offset) const
{
    const img::Layer* layer = doc_.activeLayer();
    if (!layer || !doc_.hasSelection() || grayTarget()) return false; // un masque ou une couche n'est jamais vide
    const img::Mask& sel = doc_.selection();
    const img::Rect to = sel.bounds().translated(offset.x(), offset.y()).intersected(doc_.bounds());
    for (int y = to.y; y < to.bottom(); ++y)
        for (int x = to.x; x < to.right(); ++x)
            if (sel.at(x - offset.x(), y - offset.y()) > 0 && layer->pixelAt(x, y).a > 0) return false;
    return true;
}

void Session::previewPatch(QPoint offset, const PatchSettings& settings)
{
    img::Layer* layer = doc_.activeLayer();
    img::Plane* target = paintTarget();
    if (!layer || !target || !doc_.hasSelection() || targetLocked() || settings.contentAware || capturing_ || smartPreview_) return;
    if (!preview_) preview_ = Preview{target->pixels, {}};
    // Toujours depuis les pixels d'avant le glisser
    img::Plane work = *target;
    work.pixels = preview_->pixels;
    img::Rect changed;
    if (!offset.isNull())
        changed = img::patchSelection(work, doc_.selection(), doc_.bounds(), offset.x(), offset.y(), settings.destination,
                                      !grayTarget() && layer->transparencyLocked(), 128 * 128);
    target->pixels = changed.empty() ? preview_->pixels : work.pixels;
    emit pixelsChanged(toQRect(preview_->shown.united(changed)));
    preview_->shown = changed;
}

bool Session::patch(QPoint offset, const PatchSettings& settings)
{
    if (allInks() && !inkPass_)
        return eachInk([&, start = doc_.selection()] { // la sélection suit la pièce : chaque encre part de la première
            doc_.setSelection(start);
            return patch(offset, settings);
        });
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !doc_.hasSelection() || targetLocked() || offset.isNull() || filterMaskKept()) return false;
    img::Plane* target = paintTarget();
    if (!target) return false;
    const bool keepAlpha = !grayTarget() && layer->transparencyLocked();
    const img::Mask sel = doc_.selection();
    const bool destination = settings.destination;
    if (settings.contentAware) {
        // La sélection est remplie d'après son entourage ; l'endroit visé n'est jamais recopié tel quel
        const img::Rect to = sel.bounds().translated(offset.x(), offset.y());
        if (to.intersected(doc_.bounds()) != to) return false; // la pièce doit rester dans la zone de travail
        return painted(img::patchFromContent(*target, sel, doc_.bounds(), settings.patchColor, keepAlpha,
                                             settings.patchAllLayers && !grayTarget() ? imageSampler() : nullptr),
                       tr("Sélection de la pièce"));
    }
    const img::Rect changed = img::patchSelection(*target, sel, doc_.bounds(), offset.x(), offset.y(), destination, keepAlpha);
    if (changed.empty()) return false;
    if (destination) {
        // Sélection rectangulaire et nette : elle suit la pièce
        const img::Rect b = sel.bounds();
        bool hard = !b.empty();
        for (int y = b.y; y < b.bottom() && hard; ++y)
            for (int x = b.x; x < b.right() && hard; ++x) hard = sel.at(x, y) == 255;
        if (hard) {
            doc_.setSelection(img::Mask::rect(doc_.width(), doc_.height(), b.translated(offset.x(), offset.y()).intersected(doc_.bounds())));
            emit selectionChanged();
        }
    }
    return painted(changed, tr("Sélection de la pièce"));
}

bool Session::patchWithPattern(const img::Pattern& pattern)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !doc_.hasSelection() || targetLocked() || !pattern.valid() || filterMaskKept()) return false;
    img::Plane* target = paintTarget();
    if (!target) return false;
    const bool keepAlpha = !grayTarget() && layer->transparencyLocked();
    return painted(img::patchFromSource(*target, doc_.selection(), doc_.bounds(), img::patternSource(pattern, {}, target->pixels.color(), grayTarget()), keepAlpha),
                   tr("Sélection de la pièce"));
}

bool Session::redEye(QPoint at, int pupil, int darken, QRect box)
{
    img::Layer* layer = doc_.activeLayer();
    box = box.intersected(docRect());
    if (!layer || !layer->hasPixels() || grayTarget() || targetLocked() || (box.isEmpty() && !docRect().contains(at)) || refusedBeforeClip()) return false;
    // Un clic hors de la sélection ne fait rien
    if (box.isEmpty() && doc_.hasSelection() && doc_.selection().at(at.x(), at.y()) == 0) return false;
    const bool keepClear = layer->transparencyLocked();
    const img::Rect changed = img::redEye(*layer, doc_.bounds(), at.x(), at.y(), static_cast<float>(pupil), static_cast<float>(darken),
                                          doc_.hasSelection() ? doc_.selection() : img::Mask{}, keepClear,
                                          box.isEmpty() ? img::Rect{} : img::Rect{box.x(), box.y(), box.width(), box.height()});
    return painted(changed, toolName(Tool::RedEye));
}

void Session::prepareTransparency()
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->background) return;
    unlockBackground(*layer);
    emit layersChanged();
}

bool Session::straighten(QPointF start, QPointF end, bool crop, img::Resample method)
{
    const double dx = end.x() - start.x(), dy = end.y() - start.y();
    const double a = std::atan2(-dy, dx) * 180 / M_PI;
    const double rot = a - 90 * std::round(a / 90); // sens horaire
    if (std::abs(rot) < 1e-9) return false;
    const QSize before = docRect().size();
    if (crop) {
        const double w0 = doc_.width(), h0 = doc_.height();
        img::rotateDocument(doc_, rot, img::Resample::Bicubic); // avec recadrage, toujours en Bicubique (PhotoCraft)
        // Plus grand rectangle droit contenu dans l'image tournée, centré
        const double r = rot * M_PI / 180, sa = std::abs(std::sin(r)), ca = std::abs(std::cos(r));
        const bool longW = w0 >= h0;
        const double lng = longW ? w0 : h0, shrt = longW ? h0 : w0;
        double cw, ch;
        if (shrt <= 2 * sa * ca * lng || std::abs(sa - ca) < 1e-10) {
            const double x = 0.5 * shrt;
            cw = longW ? x / sa : x / ca;
            ch = longW ? x / ca : x / sa;
        } else {
            const double c2 = ca * ca - sa * sa;
            cw = (w0 * ca - h0 * sa) / c2;
            ch = (h0 * ca - w0 * sa) / c2;
        }
        const double nw = doc_.width(), nh = doc_.height();
        cw = std::clamp(std::floor(cw), 1.0, nw);
        ch = std::clamp(std::floor(ch), 1.0, nh);
        img::cropDocument(doc_, {static_cast<int>(std::lround((nw - cw) / 2)), static_cast<int>(std::lround((nh - ch) / 2)), static_cast<int>(cw), static_cast<int>(ch)},
                          true);
        doc_.newRulerFrame();
        doc_.ruler.reset(); // elle part avec le redressement et revient avec Annuler, comme dans PhotoCraft
        geometryChanged(before, tr("Redresser le calque"), true);
        return true;
    }
    const auto dropRuler = [this] {
        doc_.newRulerFrame();
        doc_.ruler.reset();
        emit rulerMoved();
    };
    img::Layer* layer = doc_.activeLayer();
    if (!layer || layer->group) return false;
    const double cx = doc_.width() / 2.0, cy = doc_.height() / 2.0;
    const double sn = std::sin(rot * M_PI / 180), cs = std::cos(rot * M_PI / 180);
    const img::Affine m{cs, sn, -sn, cs, cx - (cs * cx - sn * cy), cy - (sn * cx + cs * cy)};
    // Le calque entier tourne, même avec une sélection rectangulaire, qui reste en place (mesuré par PhotoCraft) ;
    // une autre sélection ne fait tourner que ses pixels
    bool plain = !doc_.hasSelection();
    if (!plain) {
        const img::Rect b = doc_.selection().bounds();
        plain = !b.empty();
        for (int y = b.y; y < b.bottom() && plain; ++y)
            for (int x = b.x; x < b.right() && plain; ++x) plain = doc_.selection().at(x, y) == 255;
    }
    if (transformLocked(doc_.active(), plain)) return false;
    const QRect old = toQRect(layer->bounds());
    if (plain) {
        unlockBackground(*layer);
        if (!img::transformSmartLayer(*layer, img::homographyOf(m), drawnMethod())) {
            const img::Layer moved = img::transformedLayer(*layer, m, img::freeTransformMethod(layer->pixels, method));
            layer->pixels = moved.pixels;
            layer->x = moved.x;
            layer->y = moved.y;
            if (layer->mask) layer->mask->eachLinked([&](img::LayerMask& one) { img::transformMask(one, m, img::freeTransformMaskMethod(doc_, method)); });
            img::transformVectorMask(*layer, m);
            img::transformText(*layer, m);
            redrawText(*layer, m);
        }
        emit pixelsChanged(old.united(toQRect(layer->bounds())));
        emit layersChanged();
        dropRuler();
        commit(tr("Redresser le calque"));
        return true;
    }
    if (!beginTransform()) return false;
    dropRuler();
    endTransform(&m, method, tr("Redresser le calque"));
    return true;
}

// ---------------------------------------------------------------- transformation manuelle

int Session::floatingTop() const
{
    const auto& members = floating_->members;
    return members.empty() ? floating_->layer : *std::max_element(members.begin(), members.end());
}

void Session::renderClipGroup(Floating& f) const
{
    const auto alone = [this](int i, bool shape) {
        img::Document solo = doc_;
        for (int k = 0; k < solo.layerCount(); ++k) solo.layer(k).visible = k == i || solo.layer(k).group;
        img::Layer& l = solo.layer(i);
        l.clipped = false;
        l.blend = img::BlendMode::Normal;
        if (shape) l.opacity = 255; // une base écrête par sa forme
        for (int p = solo.parentOf(i); p >= 0; p = solo.parentOf(p)) solo.layer(p).opacity = 255;
        solo.clearSelection();
        QImage out(solo.width(), solo.height(), QImage::Format_RGBA8888_Premultiplied);
        out.fill(Qt::transparent);
        solo.composite(solo.bounds(), out.bits(), out.bytesPerLine());
        return out;
    };
    const int depth = doc_.layer(f.layer).depth;
    if (doc_.layer(f.layer).clipped) {
        for (int i = f.layer - 1; i >= 0 && doc_.layer(i).depth >= depth; --i)
            if (doc_.layer(i).depth == depth && !doc_.layer(i).clipped) {
                if (!doc_.layer(i).group) f.clipBase = alone(i, true);
                return;
            }
        return;
    }
    for (int i = f.layer + 1; i < doc_.layerCount() && doc_.layer(i).depth == depth && doc_.layer(i).clipped; ++i)
        if (doc_.layer(i).visible && !doc_.layer(i).adjustment) f.clipped.push_back(alone(i, false));
}

bool Session::beginPathTransform(int index, const std::vector<std::pair<int, int>>& knots)
{
    if (floating_) return false;
    const img::Path* target = pathAt(index);
    // Le tracé du calque actif, forme ou masque vectoriel, ne se transforme ici que par des points choisis (#16902)
    if (!target || (index == kLayerPath && (hasTypePath() || knots.empty() || doc_.activeLayer()->positionLocked() || doc_.activeLayer()->pixelsLocked()))) return false;
    const img::Path& path = *target;
    const auto cb = path.controlBounds();
    if (!cb) return false;
    Floating f;
    f.path = index;
    f.pathBefore = path;
    f.knots = knots;
    f.layer = doc_.activeOrNone();
    if (const img::Layer* l = doc_.activeLayer()) f.original = *l;
    // Pas de pixels : la vue dessine le tracé à travers la boîte. Un tracé droit garde une boîte d'un pixel à tourner.
    const int x0 = static_cast<int>(std::floor((*cb)[0])), y0 = static_cast<int>(std::floor((*cb)[1]));
    f.rect = QRect(x0, y0, std::max(1, static_cast<int>(std::ceil((*cb)[2])) - x0), std::max(1, static_cast<int>(std::ceil((*cb)[3])) - y0));
    floating_ = std::move(f);
    emit pathsChanged();
    return true;
}

bool Session::beginSymmetryTransform()
{
    const auto current = symmetry();
    if (floating_ || !current) return false;
    Floating f;
    f.symmetry = current;
    if (current->mode != img::SymmetryMode::Path) {
        // Les axes à travers la zone de travail ; hors d'elle, longs comme son plus grand côté
        auto segments = current->segments(doc_.width(), doc_.height());
        if (segments.empty()) {
            const double half = std::max({doc_.width(), doc_.height(), 1}) / 2.0;
            for (const auto& [dx, dy] : current->directions())
                segments.push_back({current->cx - dx * half, current->cy - dy * half, current->cx + dx * half, current->cy + dy * half});
        }
        for (const auto& s : segments) f.pathBefore.subpaths.push_back({false, {img::Knot::corner(s[0], s[1]), img::Knot::corner(s[2], s[3])}});
    } else if (const int i = img::activeSymmetryPath(doc_); i >= 0) {
        f.pathBefore = doc_.paths[static_cast<size_t>(i)].path;
    } else {
        for (const img::Layer& l : doc_.layers())
            if (l.uid == doc_.symmetryLayer && l.vmask) {
                if (positionLockedByUser(l) || l.pixelsLocked()) return false;
                f.pathBefore = l.vmask->path;
            }
    }
    const auto cb = f.pathBefore.controlBounds();
    if (!cb) return false;
    f.layer = doc_.activeOrNone();
    if (const img::Layer* l = doc_.activeLayer()) f.original = *l;
    const int x0 = static_cast<int>(std::floor((*cb)[0])), y0 = static_cast<int>(std::floor((*cb)[1]));
    f.rect = QRect(x0, y0, std::max(1, static_cast<int>(std::ceil((*cb)[2])) - x0), std::max(1, static_cast<int>(std::ceil((*cb)[3])) - y0));
    floating_ = std::move(f);
    emit pathsChanged();
    return true;
}

void Session::endSymmetryTransform(const Floating& f, const std::function<void(img::Path&)>* map)
{
    const auto done = [this](const QString& why = {}) {
        emit pathsChanged();
        if (!why.isEmpty()) emit refused(why);
    };
    if (!map) return done();
    const int index = img::activeSymmetryPath(doc_);
    if (f.symmetry->mode == img::SymmetryMode::Path) {
        // Le tracé d'où vient la symétrie se transforme : elle le suit
        img::Path moved = f.pathBefore;
        (*map)(moved);
        if (moved == f.pathBefore) return done();
        if (!img::Symmetry::fromPath(moved, {})) return done(tr("Le tracé transformé ne donnerait plus aucun axe de symétrie."));
        if (index >= 0) {
            doc_.paths[static_cast<size_t>(index)].path = std::move(moved);
        } else {
            for (int i = 0; i < doc_.layerCount(); ++i)
                if (img::Layer& l = doc_.layer(i); l.uid == doc_.symmetryLayer && l.vmask) {
                    l.vmask->path = moved;
                    img::followLiveShape(*l.vmask);
                }
            emit pixelsChanged(docRect());
            emit layersChanged();
        }
        done();
        commit(tr("Transformer le tracé"));
        return;
    }
    if (index < 0) return done();
    // Une symétrie droite : ce que la boîte fait à son centre, et à la direction de ses axes
    const auto point = [map](double x, double y) {
        img::Path p;
        p.subpaths.push_back({false, {img::Knot::corner(x, y)}});
        (*map)(p);
        const img::PathPoint q = p.subpaths.front().knots.front().anchor;
        return std::pair{q.x, q.y};
    };
    const img::Affine m = img::affineAt(point, f.symmetry->cx, f.symmetry->cy);
    const auto moved = img::transformedSymmetry(*f.symmetry, m);
    if (!moved) return done(tr("La transformation écraserait les axes de la symétrie."));
    img::NamedPath named = doc_.paths[static_cast<size_t>(index)];
    img::mapPath(named.path, [&m](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; });
    // Des axes qui ne sont plus d'équerre ou régulièrement espacés : le tracé est redessiné d'après la symétrie
    if (!img::drawsSymmetry(*moved, named)) named.path = img::presetPath(*moved, doc_.width(), doc_.height());
    if (named.path.subpaths.empty()) return done(tr("La transformation écraserait les axes de la symétrie."));
    doc_.paths[static_cast<size_t>(index)] = std::move(named);
    done();
    commit(tr("Transformer le tracé"));
}

void Session::endPathTransform(const Floating& f, const std::function<void(img::Path&)>* map, const QString& label)
{
    if (f.symmetry) return endSymmetryTransform(f, map);
    const bool ofLayer = f.path == kLayerPath;
    if (ofLayer && (f.layer < 0 || f.layer >= doc_.layerCount() || !doc_.layer(f.layer).vmask)) return;
    if (!ofLayer && f.path >= static_cast<int>(doc_.paths.size())) return;
    img::Path& path = ofLayer ? doc_.layer(f.layer).vmask->path : doc_.paths[static_cast<size_t>(f.path)].path;
    path = f.pathBefore;
    if (map && !f.knots.empty()) {
        // Transformation manuelle des points (#13209) : les autres points et leurs tangentes restent en place
        img::Path chosen = img::pickKnots(path, f.knots);
        (*map)(chosen);
        img::putKnots(path, f.knots, chosen);
    } else if (map) (*map)(path);
    if (ofLayer && !(path == f.pathBefore)) {
        // Une partie du contour seulement a bougé : ce n'est plus une forme dynamique (PhotoCraft)
        doc_.layer(f.layer).vmask->live.reset();
        doc_.layer(f.layer).vmask->liveStamp = {};
        emit pixelsChanged(docRect());
        emit layersChanged();
    }
    emit pathsChanged();
    // Un état « Transformer le tracé » (PhotoCraft path.transform), seulement si le tracé a changé
    if (map && !(path == f.pathBefore)) commit(!label.isEmpty() ? label : !f.label.isEmpty() ? f.label : f.knots.empty() ? tr("Transformer le tracé") : tr("Transformer les points"));
}

static bool fixedTransformMask(const img::Document& doc, int index)
{
    for (int i = index; i >= 0; i = doc.parentOf(i)) {
        const auto& l = doc.layer(i);
        if (l.mask && l.mask->loose()) return true;
        // Un masque de dossier reste fixe quand seul l’enfant est transformé. Si le
        // dossier est emporté aussi, l’aperçu applique la matrice à ses masques liés.
        if (i != index && (l.frame || (l.mask && l.mask->shown()) || (l.vmask && l.vmask->enabled))) return true;
        if (l.vmask && l.vmask->enabled && !l.vmask->linked && !l.shape) return true;
    }
    return false;
}

// Groupe d'écrêtage : l'aperçu à part montre en mode Normal la base et les calques écrêtés, sans leurs réglages. Un mode de fusion ou
// un réglage de l'un d'eux demande la pile entière (PhotoCraft #27073)
static bool clipGroupBlends(const img::Document& doc, int index)
{
    const int depth = doc.layer(index).depth;
    int base = index;
    if (doc.layer(index).clipped)
        while (--base >= 0 && doc.layer(base).depth >= depth)
            if (doc.layer(base).depth == depth && !doc.layer(base).clipped) break;
    if (base < 0 || doc.layer(base).depth != depth) return false;
    const auto blends = [&](int i) {
        const img::Layer& l = doc.layer(i);
        return l.visible && ((l.blend != img::BlendMode::Normal && l.blend != img::BlendMode::PassThrough) || l.adjustment || l.filterLayer);
    };
    bool any = false, alone = true;
    for (int i = base + 1; i < doc.layerCount() && doc.layer(i).depth >= depth; ++i) {
        if (doc.layer(i).depth > depth) continue; // dans un groupe écrêté, ou dans la base
        if (!doc.layer(i).clipped) break;
        alone = false;
        any = any || blends(i);
    }
    return !alone && (any || blends(base));
}

// Ce que l'aperçu d'un calque ou d'un groupe, fusionné à part, ne montrerait pas : un mode de fusion, un réglage, une fusion
// avancée ou un effet fondu dans les calques de dessous (PhotoCraft #17296, #11588). Un groupe hors du mode Transfert garde ses calques entre eux.
static bool meetsLayersBelow(const img::Document& doc, int index)
{
    const img::Layer& l = doc.layer(index);
    const auto other = [](img::BlendMode m) { return m != img::BlendMode::Normal; };
    if (!l.visible) return false;
    if (clipGroupBlends(doc, index)) return true;
    // Le dégradé du contour d'un groupe s'étend sur la zone de travail, qui ne bouge pas (PhotoCraft #27074)
    if (l.group && l.style && l.style->enabled && std::ranges::any_of(l.style->items, [](const img::Effect& e) {
            return e.enabled && e.kind == img::FxKind::Stroke && e.gradient.kind == img::FillContent::Kind::Gradient;
        }))
        return true;
    if ((other(l.blend) && l.blend != img::BlendMode::PassThrough) || l.adjustment || l.filterLayer || !l.advanced.isDefault()) return true;
    if (l.style && l.style->enabled && std::ranges::any_of(l.style->items, [&](const img::Effect& e) {
            return e.enabled && (other(e.blend) || (e.kind == img::FxKind::BevelEmboss && other(e.shadowBlend)));
        }))
        return true;
    if (!l.group || l.blend != img::BlendMode::PassThrough) return false;
    return std::ranges::any_of(doc.childrenOf(index), [&](int c) { return meetsLayersBelow(doc, c); });
}

// Un calque visible dessine par-dessus celui-ci : l'aperçu le laisse au-dessus en recomposant la pile (PhotoCraft #27067).
// Au-delà de kInPlacePixels pixels à déplacer, l'image flottante reste seule : la boîte doit suivre la souris
constexpr int64_t kInPlacePixels = 1 << 22;
static bool drawnOver(const img::Document& doc, int index)
{
    for (int i = index; i >= 0; i = doc.parentOf(i)) {
        const std::vector<int> siblings = doc.childrenOf(doc.parentOf(i));
        bool clipped = true; // les calques écrêtés sur lui le suivent
        for (auto it = std::ranges::find(siblings, i); it != siblings.end(); ++it) {
            if (*it == i) continue;
            const img::Layer& l = doc.layer(*it);
            clipped = clipped && l.clipped;
            if (!clipped && l.visible) return true;
        }
    }
    return false;
}

// Un calque de réglage ou de filtre qui a plusieurs masques liés, vectoriel compris : ils se transforment ensemble
static bool movesMasksTogether(const img::Layer& l)
{
    if (!l.adjustment && !l.filterLayer) return false;
    int linked = l.vmask && l.vmask->linked;
    if (l.mask) l.mask->each([&](const img::LayerMask& m) { linked += m.linked; });
    return linked > 1;
}

bool Session::maskTransformTarget() const
{
    const img::Layer* l = doc_.activeLayer();
    // Le masque d'une forme est toujours peint, mais il n'est la cible d'une transformation que choisi (PhotoCraft paint_target)
    if (!l || !l->mask || editingFilterMask() || !(l->shape ? editingMask_ && alphaTarget() < 0 : editingMask())) return false;
    if (doc_.chosenMask()->dynamic) return false; // calculé d'après l'image : c'est elle qui se transforme
    if (!doc_.chosenMask()->linked) return true;
    if (doc_.selectedLayers().size() > 1) return false; // plusieurs calques se transforment ensemble, masques liés compris
    if (doc_.hasSelection()) return true;
    // Un calque de réglage n'a que son masque, qui suit pourtant son masque vectoriel lié et ses calques liés (#22382)
    return (l->adjustment || l->filterLayer) && !movesMasksTogether(*l) && transformBlocks().size() < 2;
}

bool Session::maskTransformLocked() const
{
    return maskTransformTarget() && doc_.chosenMask()->linked && positionLockedByUser(*doc_.activeLayer());
}

bool Session::transformLocked(int layer, bool whole) const
{
    // Un calque de pixels qu'une sélection limite garde sa place et change ses pixels : leur verrou l'arrête, pas celui de la
    // position. Tout le reste bouge en entier, et c'est l'inverse ; un tracé lié bouge en entier dans tous les cas.
    const img::Layer& l = doc_.layer(layer);
    bool part = !whole && doc_.hasSelection() && l.hasPixels() && !l.text && !l.shape && !l.smart;
    if (part) {
        const std::vector<int> blocks = transformBlocks(); // ce qu'un groupe emporte bouge en entier
        part = std::ranges::find(blocks, layer) != blocks.end();
    }
    const int locks = l.allLocks();
    return (locks & img::LockAll) || (part && (locks & img::LockPixels)) || ((!part || (l.vmask && l.vmask->linked)) && (locks & img::LockPosition));
}

bool Session::hiddenForTransform() const
{
    const img::Layer* l = doc_.activeLayer();
    if (!l || l->visible || alphaTarget() >= 0 || inQuickMask() || doc_.selectedLayers().size() > 1) return false;
    return l->smart || !(l->group || l->text || l->shape || l->fill || l->adjustment || l->filterLayer);
}

bool Session::transformGreyed(bool ownMask) const
{
    const img::Layer* l = doc_.activeLayer();
    if (!l || floating_) return false;
    const bool selected = doc_.hasSelection(), lone = ownMask && maskTransformTarget();
    if (const std::vector<int> blocks = transformBlocks(); !lone && blocks.size() > 1)
        return selected && std::ranges::any_of(blocks, [this](int i) {
                   const img::Layer& b = doc_.layer(i);
                   return b.hasPixels() && !b.text && !b.smart && transformLocked(i);
               });
    // Sans sélection, un calque de pixels est grisé par son propre Tout verrouiller (#29665), et par sa position verrouillée
    // quand ses pixels sont la cible (#29740) ; le verrou d'un groupe garde son alerte
    const bool raster = l->hasPixels() && !l->text;
    const bool own = raster && !lone && !l->background && ((l->locks & img::LockAll) || ((l->locks & img::LockPosition) && !editingMask() && !editingVectorMask()));
    if (!l->smart && !(selected && raster) && !own) return false; // les autres gardent leur alerte
    return lone ? maskTransformLocked() : transformLocked(doc_.active());
}

QRect Session::floatingBox() const
{
    // Plusieurs calques : beginTransformMany a déjà compté la sélection
    const Floating& f = *floating_;
    return f.members.empty() && !f.outline && !f.ofPath() && !f.selection.empty() ? toQRect(f.selection.bounds()) : f.box.isEmpty() ? f.rect : f.box;
}

// La boîte laisse à sa place un arrière-plan que seul un lien emporte, mais ce lien refuse la Déformation (PhotoCraft #28320)
bool Session::linkedToBackground() const
{
    // Transformer la sélection ne déplace que son contour : il se déforme encore
    if (maskTransformTarget() || editingVectorMask() || alphaTarget() >= 0 || inQuickMask() || transformingPath() || transformingOutline()) return false;
    return std::ranges::any_of(movedBlocks(), [this](int b) { return doc_.layer(b).background && !doc_.isSelected(b); });
}

std::vector<int> Session::transformBlocks() const
{
    const std::vector<int> moved = movedBlocks();
    std::vector<int> out;
    for (int i : moved) {
        // Un lien n'emporte pas l'arrière-plan, sauf dans Transformer à nouveau
        bool carried = doc_.layer(i).background && !doc_.isSelected(i) && !linkedBackground_;
        for (int p = doc_.parentOf(i); p >= 0 && !carried; p = doc_.parentOf(p)) carried = std::ranges::find(moved, p) != moved.end();
        if (!carried) out.push_back(i);
    }
    std::ranges::sort(out);
    return out;
}

bool Session::backgroundAmong() const
{
    if (maskTransformTarget() || editingVectorMask() || alphaTarget() >= 0 || !doc_.hasBackground() || !doc_.isSelected(0)) return false;
    return doc_.selectedBlocks().size() > 1;
}

bool Session::linkedHeld(bool backgroundOnly) const
{
    if (maskTransformTarget() || editingVectorMask() || alphaTarget() >= 0 || inQuickMask()) return false;
    const auto held = [this](int b) {
        for (int i = doc_.subtreeStart(b); i <= b; ++i)
            if (transformLocked(i, i != b)) return true;
        return doc_.layer(b).background;
    };
    const std::vector<int> targets = doc_.selectedBlocks();
    if (std::ranges::any_of(targets, held)) return false;
    return std::ranges::any_of(movedBlocks(), [&](int b) {
        const uint32_t link = doc_.layer(b).link;
        return link && std::ranges::find(targets, b) == targets.end() && (backgroundOnly ? doc_.layer(b).background : held(b)) &&
               std::ranges::any_of(doc_.selectedLayers(), [&](int i) { return doc_.layer(i).link == link; });
    });
}

bool Session::lockedArtboardTarget() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->artboard && !floating_ && !doc_.hasSelection() && alphaTarget() < 0 && !inQuickMask() && !maskTransformTarget() &&
           !editingVectorMask() && doc_.selectedLayers().size() == 1 && transformBlocks().size() == 1;
}

bool Session::againTakesBackground() const
{
    if (maskTransformTarget() || editingVectorMask() || alphaTarget() >= 0 || !doc_.hasBackground()) return false;
    const std::vector<int> moved = movedBlocks();
    return moved.size() > 1 && std::ranges::find(moved, 0) != moved.end() && doc_.selectedBlocks() != std::vector<int>{0};
}

bool Session::beginTransformWithBackground()
{
    if (floating_ || !againTakesBackground()) return false;
    linkedBackground_ = true;
    const std::vector<int> members = transformMembers();
    linkedBackground_ = false;
    if (!beginTransformMany(members, true, false, false)) return false;
    floating_->dropSelection = true;
    return true;
}

Session::FilterNotice Session::transformFilterNotice() const
{
    if (!floating_ || floating_->outline || floating_->maskOnly || floating_->ofPath() || smartWarping()) return FilterNotice::None;
    const std::vector<int> blocks = transformBlocks();
    const bool filtered = std::ranges::any_of(blocks, [this](int b) {
        for (int i = doc_.subtreeStart(b); i <= b; ++i)
            if (const auto& sm = doc_.layer(i).smart; sm && !sm->filters.empty()) return true;
        return false;
    });
    if (!filtered) return FilterNotice::None;
    return blocks.size() > 1 ? FilterNotice::Several : doc_.layer(blocks.front()).group ? FilterNotice::Group : FilterNotice::One;
}

// L'objet qui garde l'effet d'un filtre non pris en charge se transforme avec lui : l'aperçu le montre
static std::optional<img::Layer> unfiltered(const img::Layer& l)
{
    return l.smart && img::keptFilter(*l.smart) ? std::nullopt : img::withoutSmartFilters(l);
}

bool Session::beginTransform(bool outline, bool whole, bool blank, bool bare, bool clear)
{
    if (outline) {
        if (floating_ || !doc_.hasSelection() || !doc_.activeLayer()) return false;
        Floating f;
        f.outline = true;
        f.layer = doc_.active();
        f.original = *doc_.activeLayer();
        f.selection = doc_.selection();
        const img::Rect b = f.selection.bounds().intersected(doc_.bounds());
        if (b.empty()) return false;
        // Seul le contour se déplace. La vue le projette sans fabriquer d'image de la sélection.
        f.rect = toQRect(b);
        floating_ = std::move(f);
        emit selectionChanged();
        emit pixelsChanged(toQRect(b));
        return true;
    }
    if (!floating_)
        if (const std::vector<int> many = transformMembers(); !many.empty()) return beginTransformMany(many, whole, blank, bare);
    img::Layer* layer = doc_.activeLayer();
    const bool mask = maskTransformTarget();
    // Un masque délié se déplace sans son calque, donc malgré ses verrous ; lié, il en garde la place (#22382)
    if (!layer || floating_ || (mask ? maskTransformLocked() : layer->group || transformLocked(doc_.active(), whole))) return false;
    Floating f;
    f.layer = doc_.active();
    f.original = *layer;
    f.selection = ((layer->smart || layer->text) && !mask) || whole ? img::Mask() : liftingSelection(!mask);
    f.asPixels = mask || !(layer->text || layer->shape || layer->smart || layer->frame);
    if (mask) {
        // La cible du panneau prime sur le tracé de la forme ou les enfants du groupe.
        // Le masque réel reste intact. Seule la copie servant à l'aperçu sera transformée.
        f.mask = doc_.chosenMaskIndex();
        f.source = img::maskAsLayer(layer->mask->at(f.mask));
        // Ce qui est peint, ou toute la zone de travail ; d'une sélection sans rien de peint, elle-même (#22382)
        img::Rect b = img::contentBounds(f.source);
        if (b.empty()) b = doc_.bounds();
        if (!f.selection.empty()) {
            const img::Rect chosen = f.selection.bounds();
            b = b.intersected(chosen);
            if (b.empty()) b = doc_.bounds().intersected(chosen);
        }
        if (b.empty()) return false;
        f.maskOnly = true;
        f.rect = toQRect(b);
        floating_ = std::move(f);
        emit pixelsChanged(docRect());
        emit selectionChanged();
        return true;
    }
    f.source = *layer;
    if (layer->shape && layer->vmask && layer->fill) {
        // Calque de forme : toute la forme se transforme (son tracé) ; l'aperçu est son rendu
        const auto aligned = img::alignedShapeMask(*layer);
        const auto& rendered = aligned ? *aligned : *layer->vmask;
        const auto cb = rendered.path.controlBounds();
        if (!cb) return false;
        // Le cadre de la forme, contour compris
        const double reach = layer->stroke ? img::strokeReach(*layer->stroke) : 0.0;
        const int x0 = static_cast<int>(std::floor((*cb)[0] - reach)), y0 = static_cast<int>(std::floor((*cb)[1] - reach));
        const img::Rect b{x0, y0, std::max(1, static_cast<int>(std::ceil((*cb)[2] + reach)) - x0), std::max(1, static_cast<int>(std::ceil((*cb)[3] + reach)) - y0)};
        f.selection = img::Mask();
        f.rect = toQRect(b);
        f.image = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
        const std::vector<uint8_t> cov = img::vectorMaskCoverage(rendered, b);
        const img::Rect frame = img::fillFrame(*layer, doc_.bounds());
        for (int y = 0; y < b.h; ++y) {
            uchar* line = f.image.scanLine(y);
            img::renderFillRow(*layer->fill, frame, b.x, b.y + y, b.w, line, static_cast<bool>(layer->shape));
            for (int x = 0; x < b.w; ++x)
                for (int k = 0; k < 4; ++k) line[x * 4 + k] = img::mul255(line[x * 4 + k], cov[static_cast<size_t>(y) * static_cast<size_t>(b.w) + static_cast<size_t>(x)]);
        }
        // L'aperçu montre aussi le contour, par-dessus le fond
        if (layer->stroke) {
            const img::ShapeStroke& st = *layer->stroke;
            const std::vector<float> sc = img::strokeCoverage8(rendered.path, st, b);
            for (int y = 0; y < b.h; ++y) {
                uchar* line = f.image.scanLine(y);
                for (int x = 0; x < b.w; ++x) {
                    const float a = sc[static_cast<size_t>(y) * static_cast<size_t>(b.w) + static_cast<size_t>(x)] * st.opacity;
                    if (a <= 0) continue;
                    for (int k = 0; k < 3; ++k)
                        line[x * 4 + k] = static_cast<uchar>(std::lround(st.color[static_cast<size_t>(k)] * 255 * a + line[x * 4 + k] * (1 - a)));
                    line[x * 4 + 3] = static_cast<uchar>(std::lround(255 * a + line[x * 4 + 3] * (1 - a)));
                }
            }
        }
        f.shape = true;
        f.selection = {}; // la sélection de pixels reste en place, même sur une forme masquée
        f.fixedMask = (layer->mask && layer->mask->shown()) || fixedTransformMask(doc_, f.layer);
        f.inPlace = int64_t(b.w) * b.h <= kInPlacePixels && (drawnOver(doc_, f.layer) || meetsLayersBelow(doc_, f.layer));
        if (!f.fixedMask) renderClipGroup(f);
        layer->vmask = img::VectorMask{{}, true}; // la forme est cachée pendant la transformation
        floating_ = std::move(f);
        emit pixelsChanged(docRect());
        emit selectionChanged();
        return true;
    }
    img::Layer rest = *layer;
    if (!f.selection.empty()) {
        // Les pixels sélectionnés flottent ; le reste du calque reste en place
        const img::Rect b = f.selection.bounds().intersected(layer->bounds());
        static_cast<img::Plane&>(f.source) = img::selectedPixels(*layer, f.selection, b);
        if (layer->background && backgroundColor && !clear) f.hole = docColor(backgroundColor());
        vacate(rest, f);
    } else {
        rest.pixels.clear();
    }
    img::Rect b = img::contentBounds(f.source); // les pixels que cache un masque aussi (PhotoCraft #28490)
    if (auto plain = bare ? unfiltered(*layer) : std::nullopt) {
        // La boîte reste sur le résultat filtré, ou se pose sur la source quand il n'en reste rien
        if (const img::Rect area = img::contentBounds(*plain); !area.empty()) {
            f.box = toQRect(b.empty() ? area : b);
            f.source = std::move(*plain);
            f.bare = true;
            b = area;
        }
    }
    if (b.empty() && blank && !f.selection.empty()) b = f.selection.bounds();
    if (b.empty()) return false; // rien à transformer
    f.rect = toQRect(b);
    f.image = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
    f.source.pixels.readRect(b.translated(-f.source.x, -f.source.y), f.image.bits(), f.image.bytesPerLine());
    // L'aperçu montre les pixels à travers leurs masques liés, qui bougent avec eux (densité et contour progressif compris)
    if (layer->mask && layer->mask->shown() && !layer->mask->loose()) {
        std::vector<uint8_t> v(static_cast<size_t>(b.w));
        for (int y = 0; y < b.h; ++y) {
            img::readEffectiveMaskRow(*layer->mask, doc_.bounds(), b.x, b.y + y, b.w, v.data());
            uchar* line = f.image.scanLine(y);
            for (int x = 0; x < b.w; ++x)
                for (int k = 0; k < 4; ++k) line[x * 4 + k] = img::mul255(line[x * 4 + k], v[static_cast<size_t>(x)]);
        }
    }
    // Le masque vectoriel lié ne suit que le calque entier
    if (layer->vmask && layer->vmask->enabled && layer->vmask->linked && f.selection.empty()) {
        const std::vector<uint8_t> v = img::vectorMaskCoverage(*layer->vmask, b, doc_.bounds());
        for (int y = 0; y < b.h; ++y) {
            uchar* line = f.image.scanLine(y);
            const uint8_t* cov = v.data() + static_cast<size_t>(y) * static_cast<size_t>(b.w);
            for (int x = 0; x < b.w; ++x)
                for (int k = 0; k < 4; ++k) line[x * 4 + k] = img::mul255(line[x * 4 + k], cov[x]);
        }
    }
    f.fixedMask = fixedTransformMask(doc_, f.layer);
    f.inPlace = int64_t(b.w) * b.h <= kInPlacePixels && (drawnOver(doc_, f.layer) || meetsLayersBelow(doc_, f.layer));
    if (!f.fixedMask && f.selection.empty()) renderClipGroup(f);
    const QRect changed = toQRect(layer->bounds());
    *layer = std::move(rest);
    floating_ = std::move(f);
    emit pixelsChanged(changed);
    emit selectionChanged();
    return true;
}


// Un masque délié, un contour de sélection et un tracé se transforment sans le texte de leur calque
bool Session::transformingText() const
{
    if (!floating_ || floating_->outline || floating_->maskOnly || floating_->ofPath()) return false;
    if (floating_->members.empty()) return bool(doc_.layer(floating_->layer).text);
    return std::any_of(floating_->members.begin(), floating_->members.end(), [&](int k) { return bool(doc_.layer(k).text); });
}

std::vector<int> Session::transformMembers() const
{
    if (maskTransformTarget()) return {};
    const std::vector<int> blocks = transformBlocks();
    const img::Layer* active = doc_.activeLayer();
    // Un calque de réglage seul transforme ensemble ses masques liés
    const bool masks = active && active->mask && movesMasksTogether(*active);
    if (blocks.size() < 2 && !masks && !(active && active->group)) return {};
    std::vector<int> out;
    for (int b : blocks) {
        if (!doc_.layer(b).group) {
            out.push_back(b);
            continue;
        }
        // Le groupe ne fournit pas de pixels au cadre commun, mais ses propres
        // masques suivent le contenu, y compris à chaque niveau d’un groupe imbriqué.
        for (int i = doc_.subtreeStart(b); i <= b; ++i) {
            const auto& l = doc_.layer(i);
            if (!l.group || l.mask || l.vmask) out.push_back(i);
        }
    }
    return out;
}

bool Session::limitedBySelection(int layer) const
{
    if (!doc_.hasSelection() || layer < 0 || layer >= doc_.layerCount()) return false;
    const img::Layer& l = doc_.layer(layer);
    if (l.group || l.text || l.shape || l.smart) return false;
    const std::vector<int> blocks = transformBlocks();
    return blocks.size() > 1 && std::ranges::find(blocks, layer) != blocks.end();
}

std::optional<img::Rect> Session::limitedFrame(int layer) const
{
    if (!floating_) return std::nullopt;
    for (size_t k = 0; k < floating_->members.size(); ++k)
        if (floating_->members[k] == layer) {
            const Floating::Part* part = floating_->part(k);
            return part ? std::optional(part->frame) : std::nullopt;
        }
    return std::nullopt;
}

// La sélection prend-elle des pixels de ce calque, ou de ses masques ? Demandé à chaque affichage des contrôles : s'arrête au premier
static bool takesFrom(const img::Layer& l, const img::Mask& sel, uint8_t least)
{
    if (!l.hasPixels()) {
        bool takes = false;
        if (l.mask) l.mask->each([&](const img::LayerMask& m) { takes = takes || !img::contentBounds(img::maskPartAsLayer(m, sel)).empty(); });
        return takes;
    }
    const img::Rect area = sel.bounds();
    std::vector<uint8_t> cover;
    for (const auto& [key, t] : l.pixels.tiles()) {
        const img::Rect tile{img::tileKeyX(key) * img::kTile + l.x, img::tileKeyY(key) * img::kTile + l.y, img::kTile, img::kTile};
        const img::Rect r = tile.intersected(area);
        if (r.empty()) continue;
        cover.resize(static_cast<size_t>(r.w));
        for (int y = r.y; y < r.bottom(); ++y) {
            sel.readRow(y, r.x, r.w, cover.data());
            const uint8_t* px = t->at(r.x - tile.x, y - tile.y);
            for (size_t x = 0; x < cover.size(); ++x)
                if (cover[x] >= least && px[x * 4 + 3]) return true;
        }
    }
    return false;
}

img::Rect Session::memberFrame(const img::Layer& l)
{
    if (l.text && l.text->box && !l.frame)
        if (const auto box = textFrame(*l.text, true)) return toRect(box->toAlignedRect());
    return img::layerFrame(l);
}

std::optional<img::Rect> Session::severalFrame() const
{
    if (maskTransformTarget() || transformBlocks().size() < 2) return std::nullopt;
    img::Rect frame;
    bool moves = false;
    for (const int i : transformMembers()) {
        const img::Layer& l = doc_.layer(i);
        const img::Rect whole = memberFrame(l);
        frame = frame.united(whole);
        if (!moves) moves = limitedBySelection(i) ? takesFrom(l, doc_.selection(), indexedPixels() ? 128 : 1) : !whole.empty();
    }
    return moves ? frame : img::Rect{};
}

void Session::vacate(img::Layer& l, const Floating& f) const
{
    if (staysBackground(l, f)) img::fillColor(l, doc_.bounds(), *f.hole, f.selection, {});
    else img::clearPixels(l, f.selection.bounds(), f.selection, true);
}

img::Mask Session::liftingSelection(bool pixels) const
{
    const img::Mask& sel = doc_.selection();
    if (!pixels || !indexedPixels() || sel.empty()) return sel;
    img::Mask hard = sel;
    for (int ty = 0; ty < sel.tilesY(); ++ty)
        for (int tx = 0; tx < sel.tilesX(); ++tx) {
            if (!sel.tile(tx, ty)) continue;
            auto t = std::make_shared<img::MaskTile>();
            for (int y = 0; y < img::kTile; ++y) sel.readRow(ty * img::kTile + y, tx * img::kTile, img::kTile, t->v.data() + static_cast<size_t>(y) * img::kTile);
            for (uint8_t& v : t->v) v = v >= 128 ? 255 : 0;
            hard.setTile(tx, ty, std::move(t));
        }
    hard.normalize();
    return hard;
}

bool Session::beginTransformMany(const std::vector<int>& members, bool whole, bool blank, bool bare)
{
    // Un seul calque que ses verrous retiennent empêche la transformation, comme dans Photoshop
    Floating f;
    img::Rect frame;
    for (int i : members) {
        const img::Layer& l = doc_.layer(i);
        if (transformLocked(i, whole)) return false;
        if (whole || !limitedBySelection(i)) {
            f.parts.emplace_back();
            frame = frame.united(memberFrame(l));
            continue;
        }
        // Limité à la sélection : ses pixels choisis flottent, le reste demeure
        Floating::Part part{l, l, {}};
        if (f.selection.empty()) f.selection = liftingSelection();
        if (l.background && backgroundColor) f.hole = docColor(backgroundColor());
        if (l.hasPixels()) {
            const img::Rect b = f.selection.bounds().intersected(l.bounds());
            static_cast<img::Plane&>(part.source) = img::selectedPixels(l, f.selection, b);
            vacate(part.rest, f);
            part.frame = img::contentBounds(part.source);
        } else if (l.mask) {
            l.mask->each([&](const img::LayerMask& m) { part.frame = part.frame.united(img::contentBounds(img::maskPartAsLayer(m, doc_.selection()))); });
        }
        if (!part.frame.empty()) frame = frame.united(doc_.selection().bounds().intersected(doc_.bounds()));
        f.parts.emplace_back(std::move(part));
    }
    if (!f.selection.empty() && !frame.empty()) {
        // La boîte entoure les calques entiers dès que la sélection prend quelque chose de l'un d'eux (PhotoCraft #25373)
        f.limits = toQRect(std::exchange(frame, {}));
        for (const int i : members) frame = frame.united(memberFrame(doc_.layer(i)));
    }
    if (frame.empty() && blank && !f.selection.empty()) frame = f.selection.bounds();
    img::Rect sources; // les objets dynamiques visibles, sans leurs filtres
    if (bare)
        for (const int i : members) {
            f.bares.push_back(doc_.shown(i) ? unfiltered(doc_.layer(i)) : std::nullopt);
            if (f.bares.back()) sources = sources.united(img::contentBounds(*f.bares.back()));
        }
    if (frame.empty() && sources.empty()) return false; // rien à transformer
    f.layer = doc_.active();
    f.original = doc_.layer(f.layer);
    f.members = members;
    const auto redrawn = [&](int i) { const img::Layer& l = doc_.layer(i); return l.text || l.shape || l.smart || l.frame; };
    f.asPixels = std::ranges::none_of(members, redrawn);
    for (const int b : transformBlocks())
        for (int i = doc_.subtreeStart(b); i <= b && f.asPixels; ++i) f.asPixels = !redrawn(i);
    for (int i : members) {
        f.originals.push_back(doc_.layer(i));
        f.fixedMask = f.fixedMask || fixedTransformMask(doc_, i);
    }
    // Un calque limité garde sa partie immobile dans la pile : l'aperçu la recompose
    f.inPlace = !f.selection.empty() || std::ranges::any_of(transformBlocks(), [&](int b) {
        const bool meets = meetsLayersBelow(doc_, b);
        return (doc_.layer(b).group && meets) || (int64_t(frame.w) * frame.h <= kInPlacePixels && (meets || drawnOver(doc_, b)));
    });
    // L'aperçu : ces calques seuls, fusionnés (leurs groupes compris), sur du transparent
    img::Document only = doc_;
    for (int i = 0; i < only.layerCount(); ++i) {
        bool keep = std::find(members.begin(), members.end(), i) != members.end();
        if (only.layer(i).group)
            for (int m : members) keep = keep || (m >= only.subtreeStart(i) && m < i);
        if (!keep) only.layer(i).visible = false;
    }
    for (size_t k = 0; k < members.size(); ++k)
        if (const img::Layer* plain = f.bareOf(k)) static_cast<img::Plane&>(only.layer(members[k])) = *plain;
    if (!sources.empty()) {
        // La boîte reste sur ce qu'elle encadre ; l'image couvre aussi les sources qui en sortent, avec leurs styles
        f.box = toQRect(frame.empty() ? sources : frame);
        const int reach = only.styleMargin();
        frame = frame.united({sources.x - reach, sources.y - reach, sources.w + 2 * reach, sources.h + 2 * reach});
    }
    // L'encre qui sort de la boîte d'un paragraphe se montre aussi
    img::Rect drawn = frame;
    for (const int i : members)
        if (doc_.layer(i).text && doc_.layer(i).text->box) drawn = drawn.united(img::layerFrame(doc_.layer(i)));
    if (drawn != frame) {
        if (f.box.isEmpty()) f.box = toQRect(frame);
        frame = drawn;
    }
    f.rect = toQRect(frame);
    f.image = QImage(frame.w, frame.h, QImage::Format_RGBA8888_Premultiplied);
    uchar* const drawnBits = f.image.bits();
    img::parallelFor(static_cast<size_t>((frame.h + img::kTile - 1) / img::kTile), [&](size_t band) {
        const img::Rect part = frame.intersected({frame.x, frame.y + static_cast<int>(band) * img::kTile, frame.w, img::kTile});
        uchar* const row = drawnBits + static_cast<qsizetype>(part.y - frame.y) * f.image.bytesPerLine();
        std::memset(row, 0, static_cast<size_t>(part.h) * static_cast<size_t>(f.image.bytesPerLine()));
        only.composite(part, row, f.image.bytesPerLine());
    });
    // Pendant la transformation, ils sont cachés : l'aperçu les remplace
    for (int i : members) doc_.layer(i).visible = false;
    floating_ = std::move(f);
    emit pixelsChanged(docRect());
    emit selectionChanged();
    return true;
}

void Session::restoreMany(const Floating& f)
{
    for (size_t k = 0; k < f.members.size(); ++k) doc_.layer(f.members[k]) = f.originals[k];
}

// Un calque entier, avec ce qui le suit. keepsText : un texte dont la police manque garde ses pixels
void Session::bendLayer(img::Layer& l, const Bend& bend, bool keepsText)
{
    if (l.shape && l.vmask && l.fill) {
        if (l.mask) l.mask->eachLinked(bend.mask);
        bend.shape(l); // la forme suit, le fond reste un fond
        l.fillRendering.reset();
        return;
    }
    if (l.group || l.adjustment || l.filterLayer || l.fill) {
        if (l.mask) l.mask->eachCarried(!l.group, bend.mask);
        bend.vector(l);
        if (l.mask || l.vmask) l.fillRendering.reset(); // le cadre du dégradé a changé (PhotoCraft #6808)
        return;
    }
    if (bend.smart(l)) return; // un objet dynamique est refait depuis son contenu, sans perte
    const img::Layer moved = bend.pixels(l);
    l.pixels = moved.pixels;
    l.x = moved.x;
    l.y = moved.y;
    if (l.mask) l.mask->eachLinked(bend.mask);
    bend.vector(l);
    if (l.text && bend.text) bend.text(l, keepsText);
}

// Groupe ou plusieurs calques : chacun, avec la même transformation
void Session::endTransformMany(Floating f, const QString& name, Bend bend)
{
    restoreMany(f);
    struct Member {
        uint64_t uid;
        bool unlock, keepsText;
        std::optional<Floating::Part> part;
    };
    std::vector<Member> members;
    for (size_t k = 0; k < f.members.size(); ++k) {
        const img::Layer& l = doc_.layer(f.members[k]);
        const bool part = f.part(k) != nullptr;
        members.push_back({l.uid, !part || !staysBackground(l, f), keepsTextPixels(l), part ? std::move(f.parts[k]) : std::nullopt});
    }
    std::vector<uint64_t> together;
    for (const Member& m : members) together.push_back(m.uid);
    transformApart(name, docRect(), 0, [bend = std::move(bend), members = std::move(members), selection = std::move(f.selection), drop = f.dropSelection](img::Document& doc) {
        for (const Member& m : members) {
            const int at = doc.indexOfUid(m.uid);
            if (at < 0) return false;
            img::Layer& l = doc.layer(at);
            if (m.unlock) unlockBackground(l);
            if (!m.part) {
                bendLayer(l, bend, m.keepsText);
                continue;
            }
            if (l.hasPixels()) {
                static_cast<img::Plane&>(l) = m.part->rest;
                img::compositeOver(l, bend.pixels(m.part->source));
            }
            if (l.mask) l.mask->eachCarried(!l.hasPixels(), [&](img::LayerMask& one) { img::moveMaskPart(one, selection, bend.maskPart); });
            bend.vector(l);
        }
        if (drop) doc.setSelection({});
        if (!selection.empty()) doc.setSelection(bend.selection(selection, doc.width(), doc.height())); // la sélection suit une seule fois
        return true;
    }, [this, drop = f.dropSelection, together = std::move(together)] {
        if (drop && doc_.hasSelection()) lastSelection_ = doc_.selection();
        linkMoment_.together.insert(linkMoment_.together.end(), together.begin(), together.end());
    });
}

// La fin d'une transformation de calques déjà remis dans le document. Un grand document se calcule dans un autre fil, avec son
// avancement ; Annuler ou Échap laisse les calques d'avant (PhotoCraft #1015). work ne lit pas la session. uid : le seul calque
// qui change (0 : plusieurs). keep : juste avant que le résultat prenne la place du document
void Session::transformApart(const QString& name, QRect before, uint64_t uid, WholeWork work, std::function<void()> keep)
{
    const uint64_t state = history_.stateId(history_.index());
    changeWhole(name, std::move(work), [=, this](img::Document made) {
        const QScopedValueRollback again(transformed_, true);
        if (keep) keep();
        doc_ = std::move(made);
        const int at = uid ? doc_.indexOfUid(uid) : -1;
        emit pixelsChanged(at < 0 ? docRect() : before.united(toQRect(doc_.layer(at).bounds())));
        if (at < 0 || doc_.layer(at).vmask) emit pathsChanged();
        emit selectionChanged();
        if (at < 0 || doc_.layer(at).text) emit layersChanged();
        commit(name);
    });
    if (history_.stateId(history_.index()) != state) return;
    emit pixelsChanged(before); // les calques d'avant, le temps du calcul ou pour de bon
    emit selectionChanged();
}

// Pendant la transformation, une copie partage les tuiles des calques restés en place. Le moteur
// de fusion applique alors les masques fixes dans le document, avant les styles et l'écrêtage.
img::Document Session::maskedTransformPreview(const img::Homography& h, img::Resample method, const img::Warp* warp, bool hardOutline) const
{
    const auto landed = warp ? std::nullopt : landing(h);
    return transformPreview(doc_, *floating_, landed ? img::homographyOf(*landed) : h, method, warp, hardOutline);
}

std::optional<img::Rect> Session::transformedArea(const img::Document& was, const img::Document& now) const
{
    if (!floating_ || was.layerCount() != now.layerCount()) return std::nullopt;
    const std::vector<int> moved = floating_->members.empty() ? std::vector<int>{floating_->layer} : floating_->members;
    img::Rect area;
    for (const int i : moved)
        for (const img::Document* d : {&was, &now}) {
            const img::Layer& l = d->layer(i);
            // Un groupe, un réglage, un fond ou une forme n'ont pas de pixels pour borner leur effet
            if (!l.hasPixels() || l.shape || l.fill || l.frame || l.pixels.fillValue().a) return std::nullopt;
            area = area.united(l.bounds());
        }
    return area;
}

img::Document Session::transformPreview(const img::Document& doc, const Floating& f, const img::Homography& h, img::Resample method, const img::Warp* warp, bool hardOutline)
{
    img::Document preview = doc;
    if (doc.color.format.mode == img::ColorMode::Indexed) method = img::Resample::Nearest, hardOutline = true;
    const int margin = doc.styleMargin();
    img::ProjectionOptions options;
    options.clip = img::Rect{-margin, -margin, doc.width() + 2 * margin, doc.height() + 2 * margin};
    // Une translation en pixels entiers déplace l'origine des tuiles, même pour une grande image.
    const double dx = h.m[2], dy = h.m[5];
    const bool shift = !warp && std::abs(dx) <= (1 << 20) && std::abs(dy) <= (1 << 20) && dx == std::round(dx) && dy == std::round(dy)
                       && h.m == img::homographyOf(img::Affine::translation(dx, dy)).m;
    const img::Resample maskMethod = img::freeTransformMaskMethod(doc, method);
    const auto project = [&](const img::Layer& source, bool mask) {
        if (shift) {
            img::Layer moved = source;
            moved.x += static_cast<int>(dx);
            moved.y += static_cast<int>(dy);
            return moved;
        }
        if (warp) return img::warpedLayerMesh(source, *warp, method, hardOutline && !mask);
        return img::projectPixels(source, h, mask ? maskMethod : img::freeTransformMethod(source.pixels, method), options);
    };
    const auto projectMask = [&](const img::Layer& source) { return project(source, true); };
    const auto map = [&](double x, double y) { return warp ? warp->map(x, y) : h.apply(x, y); };
    const bool identity = warp ? warp->isIdentity() : h.m == img::Homography{}.m;
    if (f.maskOnly) {
        if (identity) return preview;
        auto& mask = preview.layer(f.layer).mask->at(f.mask);
        if (f.selection.empty()) {
            if (shift) {
                mask.x += static_cast<int>(dx);
                mask.y += static_cast<int>(dy);
            } else img::setMaskFromLayer(mask, projectMask(f.source));
        } else img::moveMaskPart(mask, f.selection, projectMask);
        return preview;
    }
    // rest : le calque sans la partie choisie ; nul quand il se transforme entier
    // bare : source est l'objet dynamique sans ses filtres, que l'aperçu montre même sans bouger
    const auto move = [&](int i, const img::Layer& original, const img::Layer& source, const img::Layer* rest, bool bare) {
        img::Layer& layer = preview.layer(i);
        layer = original;
        if (identity) {
            if (bare) static_cast<img::Plane&>(layer) = source;
            return;
        }
        const bool shape = layer.shape && layer.vmask && layer.fill;
        if (layer.hasPixels()) {
            img::Layer moved = project(source, false);
            if (!rest) {
                static_cast<img::Plane&>(layer) = std::move(static_cast<img::Plane&>(moved));
            } else {
                static_cast<img::Plane&>(layer) = *rest;
                img::compositeOver(layer, moved);
            }
        }
        if (layer.mask) layer.mask->eachLinked([&](img::LayerMask& one) { img::moveMaskPart(one, rest ? f.selection : img::Mask(), projectMask); });
        if (layer.vmask && (!rest || !f.members.empty()) && (shape || layer.vmask->linked)) {
            if (warp) img::bendPath(layer.vmask->path, map);
            else img::mapVectorMask(*layer.vmask, map);
        }
        if (layer.mask || layer.vmask) layer.fillRendering.reset();
    };
    if (f.members.empty()) {
        move(f.layer, f.original, f.source, f.selection.empty() ? nullptr : &doc.layer(f.layer), f.bare);
    } else {
        for (size_t k = 0; k < f.members.size(); ++k) {
            const Floating::Part* part = f.part(k);
            const img::Layer* plain = f.bareOf(k);
            move(f.members[k], f.originals[k], part ? part->source : plain ? *plain : f.originals[k], part ? &part->rest : nullptr, plain != nullptr);
        }
    }
    return preview;
}

std::optional<img::Resample> Session::drawnMethod() const
{
    return imageInterpolation ? std::optional(img::drawnWith(imageInterpolation())) : std::nullopt;
}

bool Session::indexedPixels() const { return doc_.color.format.mode == img::ColorMode::Indexed; }

std::optional<img::Affine> Session::landing(const img::Homography& h) const
{
    if (!floating_ || !floating_->asPixels || h.m[8] == 0) return std::nullopt;
    const auto at = [&](size_t k) { return h.m[k] / h.m[8]; };
    // Une boîte donnée par ses coins a du bruit dans son échelle, et son décalage peut tomber un cheveu sous la moitié
    constexpr double kNoise = 1e-9;
    for (const double v : {at(0) - 1, at(1), at(3), at(4) - 1, at(6), at(7)})
        if (std::abs(v) >= kNoise) return std::nullopt;
    const auto whole = [](double v) { return std::floor(v + 0.5 + kNoise); };
    return img::Affine::translation(whole(at(2)), whole(at(5)));
}

QString Session::resultTooLarge(double x0, double y0, double x1, double y1) const
{
    const QString kept = tr("Le document n'a pas changé.");
    constexpr double kReach = 1 << 20; // ce que projectPixels atteint de chaque côté de l'origine
    const img::PixelFormat format = doc_.color.format;
    const double width = std::ceil(x1 - x0), height = std::ceil(y1 - y0), pixel = format.pixelBytes();
    const double bytes = width * height * pixel, room = static_cast<double>(img::rasterBudget(img::measureMemory()));
    const QLocale locale;
    if (bytes > room) {
        const auto size = [&](double n) { return locale.formattedDataSize(static_cast<qint64>(std::min(n, 9e18))); };
        return tr("Transformé, le calque ferait %1 × %2 pixels et prendrait %3, et cet ordinateur ne peut en tenir que %4 : choisissez une échelle plus petite.")
                   .arg(locale.toString(width, 'f', 0), locale.toString(height, 'f', 0), size(bytes), size(room)) + QLatin1Char(' ') + kept;
    }
    if (std::min(x0, y0) < -kReach || std::max(x1, y1) > kReach)
        return tr("Transformé, le calque irait à plus de %1 pixels de l'origine, plus loin qu'une transformation ne peut le poser.").arg(locale.toString(kReach, 'f', 0)) + QLatin1Char(' ') + kept;
    return {};
}

QString Session::transformTooLarge(const img::Homography& h) const
{
    if (!floating_ || floating_->ofPath() || floating_->outline) return {};
    const auto& m = h.m;
    if (m[0] == m[8] && m[4] == m[8] && m[1] == 0 && m[3] == 0 && m[6] == 0 && m[7] == 0) return {}; // un simple déplacement
    const auto check = [&](const QRect& r) -> QString {
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (const double x : {double(r.x()), double(r.x()) + r.width()})
            for (const double y : {double(r.y()), double(r.y()) + r.height()}) {
                if (!(m[6] * x + m[7] * y + m[8] > 0)) return {}; // derrière l'horizon : projectPixels borne lui-même
                const auto [px, py] = h.apply(x, y);
                x0 = std::min(x0, px), y0 = std::min(y0, py), x1 = std::max(x1, px), y1 = std::max(y1, py);
            }
        return r.isEmpty() ? QString() : resultTooLarge(x0, y0, x1, y1);
    };
    // Une forme, un remplissage ou un texte se redessine pour le document
    const auto drawn = [](const img::Layer& l) { return l.shape || l.fill || l.text || l.group; };
    if (floating_->members.empty()) return floating_->shape || (!floating_->maskOnly && drawn(floating_->original)) ? QString() : check(floatingBox());
    for (size_t k = 0; k < floating_->members.size(); ++k) {
        const Floating::Part* part = floating_->part(k);
        const img::Layer& l = floating_->originals[k];
        if (!part && (drawn(l) || (!l.hasPixels() && !l.smart))) continue;
        if (const QString why = check(toQRect(part ? part->frame : l.bounds())); !why.isEmpty()) return why;
    }
    return {};
}

QString Session::transformTooLarge(const img::Warp& w) const
{
    if (!floating_ || floating_->ofPath() || floating_->outline || floating_->shape) return {};
    const img::Warp warp = w.settled();
    const auto check = [&](const img::Rect& content) -> QString {
        const auto [x0, y0, x1, y1] = img::forwardWarpReach(content, warp.bounds, [&](double x, double y) { return warp.map(x, y); });
        return x1 > x0 && y1 > y0 ? resultTooLarge(x0, y0, x1, y1) : QString();
    };
    const Floating& f = *floating_;
    if (f.members.empty()) return check(toRect(floatingBox()));
    for (size_t k = 0; k < f.members.size(); ++k) {
        const Floating::Part* part = f.part(k);
        const img::Layer& l = f.originals[k];
        if (!part && (l.shape || l.fill || l.group || (!l.hasPixels() && !l.smart))) continue; // rien que des tracés
        if (check(part ? part->frame : l.bounds()).isEmpty()) continue; // bounds() compte des tuiles entières, sans les lire
        if (const QString why = check(part ? part->frame : img::contentBounds(l)); !why.isEmpty()) return why;
    }
    return {};
}

void Session::endTransform(const img::Affine* m, img::Resample method, const QString& label)
{
    if (!floating_) return;
    if (const QString why = m ? transformTooLarge(img::homographyOf(*m)) : QString(); !why.isEmpty()) {
        emit refused(why);
        m = nullptr; // les calques d'avant reviennent
    }
    showStoredWarp({});
    const auto landed = m ? landing(img::homographyOf(*m)) : std::nullopt;
    if (landed) m = &*landed;
    if (indexedPixels()) method = img::Resample::Nearest;
    const img::Resample maskMethod = img::freeTransformMaskMethod(doc_, method);
    const std::optional<img::Resample> objectMethod = drawnMethod();
    Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    if (f.ofPath()) {
        const std::function<void(img::Path&)> map = [m](img::Path& p) { img::mapPath(p, [m](double x, double y) { return std::pair{m->a * x + m->c * y + m->tx, m->b * x + m->d * y + m->ty}; }); };
        endPathTransform(f, m && !m->isIdentity() && m->invertible() ? &map : nullptr, label);
        return;
    }
    if (f.outline && !(m && !m->isIdentity() && m->invertible())) {
        emit selectionChanged();
        emit pixelsChanged(f.rect);
        return;
    }
    const QString name = label.isEmpty() ? tr("Transformation manuelle") : label;
    const bool changed = m && !m->isIdentity() && m->invertible();
    Bend bend;
    if (changed)
        bend = {.pixels = [m = *m, method](const img::Layer& l) { return img::transformedLayer(l, m, img::freeTransformMethod(l.pixels, method)); },
                .maskPart = [m = *m, maskMethod](const img::Layer& l) { return img::transformedLayer(l, m, maskMethod); },
                .mask = [m = *m, maskMethod](img::LayerMask& one) { img::transformMask(one, m, maskMethod); },
                .vector = [m = *m](img::Layer& l) { img::transformVectorMask(l, m); },
                .shape = [m = *m](img::Layer& l) { img::transformVectorMask(l, m); },
                .smart = [m = *m, objectMethod](img::Layer& l) { return img::transformSmartLayer(l, img::homographyOf(m), objectMethod); },
                .text = [m = *m](img::Layer& l, bool keeps) { img::transformText(l, m), redrawText(l, m, keeps); },
                .selection = [m = *m](const img::Mask& k, int w, int h) { return img::transformedMask(k, m, img::Resample::Bilinear, w, h); }};
    if (f.outline) return endTransformOutline(std::move(f), label, std::move(bend));
    if (!f.members.empty()) {
        if (changed) return endTransformMany(std::move(f), name, std::move(bend));
        restoreMany(f);
        emit pixelsChanged(docRect());
        emit pathsChanged();
        emit selectionChanged();
        emit layersChanged();
        return;
    }
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    if (!changed) {
        emit pixelsChanged(f.shape || f.maskOnly ? docRect() : before);
        emit selectionChanged();
        return;
    }
    if (f.maskOnly) return endTransformMask(std::move(f), name, std::move(bend));
    if (f.shape) {
        unlockBackground(layer);
        bendLayer(layer, bend, false);
        emit pixelsChanged(docRect());
        emit pathsChanged();
        commit(name);
        return;
    }
    if (layer.smart || (layer.text && f.selection.empty())) return endTransformWhole(f, name, std::move(bend));
    bendPixels(std::move(f), name, std::move(bend)); // l'arrière-plan : validée seulement, une transformation annulée le laisse tel quel
}

// Un objet dynamique ou un texte, seul
void Session::endTransformWhole(const Floating& f, const QString& name, Bend bend)
{
    const img::Layer& layer = doc_.layer(f.layer);
    transformApart(name, toQRect(layer.bounds()).united(f.rect), layer.uid, [bend = std::move(bend), uid = layer.uid, keeps = keepsTextPixels(layer)](img::Document& doc) {
        const int at = doc.indexOfUid(uid);
        if (at < 0) return false;
        unlockBackground(doc.layer(at));
        bendLayer(doc.layer(at), bend, keeps);
        return true;
    });
}

void Session::endTransformProjective(const img::Homography& h, img::Resample method, const QString& label)
{
    if (!floating_) return;
    if (const QString why = transformTooLarge(h); !why.isEmpty()) {
        emit refused(why);
        return endTransform(nullptr, method, label);
    }
    if (const auto moved = landing(h)) return endTransform(&*moved, method, label);
    if (indexedPixels()) method = img::Resample::Nearest;
    const img::Resample maskMethod = img::freeTransformMaskMethod(doc_, method);
    const std::optional<img::Resample> objectMethod = drawnMethod();
    Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    const QString name = label.isEmpty() ? tr("Transformation manuelle") : label;
    if (f.ofPath()) {
        const std::function<void(img::Path&)> map = [&h](img::Path& p) { img::bendPath(p, [&h](double x, double y) { return h.apply(x, y); }); };
        endPathTransform(f, &map, label);
        return;
    }
    const auto path = [h](img::Layer& l) { img::mapVectorMask(*l.vmask, [&h](double x, double y) { return h.apply(x, y); }); };
    Bend bend{.pixels = [h, method](const img::Layer& l) { return img::projectedLayer(l, h, img::freeTransformMethod(l.pixels, method)); },
              .maskPart = [h, maskMethod](const img::Layer& l) { return img::projectedLayer(l, h, maskMethod); },
              .mask = [h, maskMethod](img::LayerMask& one) { img::projectMask(one, h, maskMethod); },
              .vector = [path](img::Layer& l) { if (l.vmask && l.vmask->linked) path(l); },
              .shape = path,
              .smart = [h, objectMethod](img::Layer& l) { return img::transformSmartLayer(l, h, objectMethod); },
              .text = {},
              .selection = [h](const img::Mask& k, int w, int high) { return img::projectedMask(k, h, img::Resample::Bilinear, w, high); }};
    if (f.outline) return endTransformOutline(std::move(f), label, std::move(bend));
    if (!f.members.empty()) return endTransformMany(std::move(f), name, std::move(bend));
    img::Layer& layer = doc_.layer(f.layer);
    layer = f.original;
    if (f.maskOnly) return endTransformMask(std::move(f), name, std::move(bend));
    if (f.shape) {
        unlockBackground(layer);
        bendLayer(layer, bend, false);
        emit pixelsChanged(docRect());
        emit pathsChanged();
        commit(name);
        return;
    }
    if (layer.smart) return endTransformWhole(f, name, std::move(bend));
    bendPixels(std::move(f), name, std::move(bend));
}

// Transformer la sélection : le calque ne change pas
void Session::endTransformOutline(Floating f, const QString& label, Bend bend)
{
    transformApart(label.isEmpty() ? tr("Transformation manuelle de la sélection") : label, docRect(), 0,
                   [bend = std::move(bend), selection = std::move(f.selection)](img::Document& doc) {
                       doc.setSelection(bend.selection(selection, doc.width(), doc.height()));
                       return true;
                   });
}

// Le masque délié seul ; avec une sélection, sa partie sélectionnée, et la sélection suit
void Session::endTransformMask(Floating f, const QString& name, Bend bend)
{
    transformApart(name, docRect(), 0, [bend = std::move(bend), uid = f.original.uid, mask = f.mask, selection = std::move(f.selection)](img::Document& doc) {
        const int at = doc.indexOfUid(uid);
        if (at < 0) return false;
        img::moveMaskPart(doc.layer(at).mask->at(mask), selection, bend.maskPart);
        if (!selection.empty()) doc.setSelection(bend.selection(selection, doc.width(), doc.height()));
        return true;
    });
}

// Un calque de pixels, ou sa partie choisie
void Session::bendPixels(Floating f, const QString& name, Bend bend)
{
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(f.original.bounds()).united(f.rect);
    img::Layer ready = std::move(layer); // l'arrière-plan peut devenir un calque, et sa place se vide
    layer = f.original;
    if (!staysBackground(ready, f)) unlockBackground(ready);
    if (!f.selection.empty()) vacate(ready, f);
    transformApart(name, before, layer.uid, [bend = std::move(bend), uid = layer.uid, source = std::move(f.source), selection = std::move(f.selection), ready = std::move(ready)](img::Document& doc) {
        const int at = doc.indexOfUid(uid);
        if (at < 0) return false;
        const img::Layer moved = bend.pixels(source);
        img::Layer& l = doc.layer(at) = ready;
        if (selection.empty()) {
            l.pixels = moved.pixels;
            l.x = moved.x;
            l.y = moved.y;
            if (l.mask) l.mask->eachLinked(bend.mask); // le masque lié suit
            bend.vector(l);
        } else {
            img::compositeOver(l, moved);
            if (l.mask) l.mask->eachLinked([&](img::LayerMask& one) { img::moveMaskPart(one, selection, bend.maskPart); }); // sa partie sélectionnée suit
            doc.setSelection(bend.selection(selection, doc.width(), doc.height())); // la sélection suit les pixels
        }
        return true;
    });
}

const img::StoredWarp* Session::storedWarp()
{
    if (!transformingSmartObject()) return nullptr;
    Floating& f = *floating_;
    if (!f.storedAsked) {
        f.storedAsked = true;
        const img::Layer& l = f.original;
        const bool follows = (l.mask && l.mask->follows()) || (l.vmask && l.vmask->linked);
        if (auto w = follows ? std::nullopt : img::storedWarp(l); w && !img::contentBounds(w->flat).empty())
            f.stored = std::make_shared<const img::StoredWarp>(std::move(*w));
    }
    return f.stored.get();
}

void Session::showStoredWarp(std::optional<bool> overSource)
{
    if (!floating_ || !floating_->stored) return;
    Floating& f = *floating_;
    const int want = !overSource ? 0 : *overSource ? 2 : 1;
    if (want == f.showing) return;
    f.shown[static_cast<size_t>(f.showing)] = Floating::Pixels{std::move(f.source), std::move(f.image), f.rect};
    auto& kept = f.shown[static_cast<size_t>(want)];
    if (!kept) {
        Floating::Pixels px;
        px.source = f.stored->flat;
        if (want == 1 && f.stored->overSource) {
            // Un style ou Réinitialiser repart du cadre droit : l'objet placé, sans déformation
            px.source = f.original;
            img::replaceStoredWarp(px.source, img::Warp{.style = img::WarpStyle::None}, false);
        }
        const img::Rect b = img::contentBounds(px.source);
        px.rect = toQRect(b);
        if (!b.empty()) {
            px.image = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
            px.source.pixels.readRect(b.translated(-px.source.x, -px.source.y), px.image.bits(), px.image.bytesPerLine());
        }
        kept = std::move(px);
    }
    f.source = std::move(kept->source);
    f.image = std::move(kept->image);
    f.rect = kept->rect;
    kept.reset();
    f.showing = want;
}

bool Session::transformsType() const
{
    return transformingText() && floating_->members.empty() && floating_->selection.empty() && floating_->original.text;
}

// Un style sans inflexion ni distorsion retire la déformation (PhotoCraft #12499)
static img::TextContent withWarp(img::TextContent t, const img::Warp& w)
{
    img::Warp flat = w;
    flat.moved = {0, 0};
    if (flat.isIdentity()) {
        if (t.warped()) t.warpStyle = img::TextContent().warpStyle, t.cylinder.reset();
        return t;
    }
    if (w.style == img::WarpStyle::Cylinder) { // ses valeurs, sur la boîte du texte (PhotoCraft #28577)
        const auto box = typeWarpBox(t);
        if (!box || w.values.size() != 7) return t;
        std::array<double, 7> v{};
        std::ranges::copy(w.values, v.begin());
        v = box->toText(v);
        // Passées par les pixels du document, elles reviennent au bruit près : le même cylindre ne change rien
        const auto near = [](double a, double b) { return std::abs(a - b) <= 1e-9 * (1 + std::max(std::abs(a), std::abs(b))); };
        if (t.cylindrical() && t.cylinder && std::ranges::equal(*t.cylinder, v, near)) return t;
        const img::TextContent start;
        t.warpStyle = img::TextContent::kCylinder;
        t.warpVertical = start.warpVertical, t.warpBend = start.warpBend, t.warpHDistort = start.warpHDistort, t.warpVDistort = start.warpVDistort;
        t.cylinder = v;
        return t;
    }
    t.cylinder.reset();
    t.warpStyle = static_cast<uint8_t>(w.style);
    t.warpVertical = w.vertical;
    t.warpBend = static_cast<float>(w.bend);
    t.warpHDistort = static_cast<float>(w.hDistort);
    t.warpVDistort = static_cast<float>(w.vDistort);
    return t;
}

void Session::showTypeWarp(const std::optional<img::Warp>& w)
{
    if (!transformsType() || (!w && !floating_->typed)) return;
    Floating& f = *floating_;
    const img::TextContent t = w ? withWarp(*f.original.text, *w) : *f.original.text;
    if (f.typed ? *f.typed == t : t == *f.original.text) return;
    f.typed = t;
    f.bare = true; // l'aperçu montre source même sans bouger
    f.source = f.original;
    f.typedTooLarge = false;
    if (t != *f.original.text) {
        f.source.text = std::make_shared<const img::TextContent>(t);
        f.typedTooLarge = !renderTextLayer(f.source);
    }
    const img::Rect b = img::contentBounds(f.source);
    f.rect = toQRect(b);
    f.image = b.empty() ? QImage() : QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
    if (!b.empty()) f.source.pixels.readRect(b.translated(-f.source.x, -f.source.y), f.image.bits(), f.image.bytesPerLine());
}

QString Session::typeWarpRefusal(const img::Warp& w)
{
    if (!transformsType() || w.style != img::WarpStyle::Cylinder) return {};
    if (!typeWarpBox(*floating_->original.text)) return tr("Déformation impossible : un cylindre demande un texte aux lignes visibles, qui ne suit pas un tracé.");
    const img::TextContent t = withWarp(*floating_->original.text, w);
    if (t == *floating_->original.text) return {};
    if (!t.drawsCylinder()) return tr("Déformation impossible : le cylindre s'étend trop loin du texte.");
    showTypeWarp(w);
    return floating_->typedTooLarge ? tr("Déformation impossible : le cylindre est trop grand pour être dessiné.") : QString();
}

bool Session::endTransformType(const img::Warp& w, int dx, int dy)
{
    if (!transformsType()) return false;
    showTypeWarp(std::nullopt);
    const Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    const img::TextContent t = withWarp(*layer.text, w);
    const bool bent = t != *layer.text;
    if (!bent && dx == 0 && dy == 0) {
        emit pixelsChanged(layer.mask || layer.vmask ? docRect() : before);
        emit selectionChanged();
        return false;
    }
    transformApart(tr("Déformation"), layer.mask || layer.vmask ? docRect() : before, layer.uid, [=, uid = layer.uid](img::Document& doc) {
        const int at = doc.indexOfUid(uid);
        if (at < 0) return false;
        if (bent) {
            doc.layer(at).text = std::make_shared<const img::TextContent>(t);
            renderTextLayer(doc.layer(at));
        }
        if (dx != 0 || dy != 0) doc.moveLayerBy(at, dx, dy);
        return true;
    });
    return true;
}

void Session::endTransformStoredWarp(const img::Warp& w, bool overSource)
{
    if (!floating_ || !floating_->stored) return;
    showStoredWarp({});
    const Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    transformApart(tr("Transformation manuelle"), before, layer.uid, [w, overSource, uid = layer.uid](img::Document& doc) { // (PhotoCraft #12492)
        const int at = doc.indexOfUid(uid);
        if (at < 0) return false;
        unlockBackground(doc.layer(at));
        img::replaceStoredWarp(doc.layer(at), w, overSource);
        return true;
    });
}

void Session::endTransformWarp(const img::Warp& w, img::Resample method, const QString& label, bool hardOutline)
{
    if (!floating_) return;
    if (const QString why = transformTooLarge(w); !why.isEmpty()) {
        emit refused(why);
        return endTransform(nullptr, method, label);
    }
    if (indexedPixels()) method = img::Resample::Nearest, hardOutline = true;
    Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    // Un objet dynamique : une transformation manuelle, qui reste modifiable (PhotoCraft #12492)
    const bool smart = f.members.empty() && !f.outline && !f.ofPath() && !f.maskOnly && doc_.layer(f.layer).smart;
    const QString name = !label.isEmpty() ? label : smart ? tr("Transformation manuelle") : tr("Déformation");
    if (f.ofPath()) {
        const std::function<void(img::Path&)> map = [&w](img::Path& p) { img::bendPath(p, [&w](double x, double y) { return w.map(x, y); }); };
        endPathTransform(f, &map, label);
        return;
    }
    const auto path = [w](img::Layer& l) { img::bendPath(l.vmask->path, [&w](double x, double y) { return w.map(x, y); }); };
    Bend bend{.pixels = [w, method, hardOutline](const img::Layer& l) { return img::warpedLayerMesh(l, w, method, hardOutline); },
              .maskPart = [w, method](const img::Layer& l) { return img::warpedLayerMesh(l, w, method); },
              .mask = [w, method](img::LayerMask& one) { img::warpLayerMask(one, w, method); },
              .vector = [path](img::Layer& l) { if (l.vmask && l.vmask->linked) path(l); },
              .shape = path,
              .smart = [w, method, path](img::Layer& l) {
                  if (!img::warpSmartObject(l, w, method)) return false;
                  if (l.mask) l.mask->eachLinked([&](img::LayerMask& one) { img::warpLayerMask(one, w, method); });
                  if (l.vmask && l.vmask->linked) path(l);
                  return true;
              },
              .text = {},
              .selection = [w](const img::Mask& k, int width, int height) { return img::warpedMask(k, w, img::Resample::Bilinear, width, height); }};
    if (f.outline) return endTransformOutline(std::move(f), label, std::move(bend));
    if (!f.members.empty()) return endTransformMany(std::move(f), name, std::move(bend));
    img::Layer& layer = doc_.layer(f.layer);
    layer = f.original;
    if (f.maskOnly) return endTransformMask(std::move(f), name, std::move(bend));
    if (f.shape) {
        unlockBackground(layer);
        bendLayer(layer, bend, false);
        emit pixelsChanged(docRect());
        emit pathsChanged();
        commit(name);
        return;
    }
    if (layer.smart) return endTransformWhole(f, name, std::move(bend));
    bendPixels(std::move(f), name, std::move(bend));
}

// Un seul calque à la fois : un calque lié à un autre compte pour plusieurs (PhotoCraft #25372)
bool Session::warpsSeveral() const
{
    const img::Layer* l = doc_.activeLayer();
    return doc_.selectedBlocks().size() > 1 ||
           (l && !l->group && l->link && std::ranges::any_of(doc_.layers(), [l](const img::Layer& o) { return o.uid != l->uid && o.link == l->link; }));
}

bool Session::canPuppetWarp(bool whole) const
{
    const img::Layer* l = doc_.activeLayer();
    if (warpsSeveral()) return false;
    if (l && l->smart) {
        if (!l->visible || floating_ || !l->smart->contents || !smartFilterTarget() || l->pixelsLocked()) return false;
        return !(whole && doc_.hasSelection()) && img::hasContent(*l);
    }
    // L'arrière-plan : la Marionnette, sur ses pixels sélectionnés, sauf en Couleurs indexées (PhotoCraft #29674)
    if (l && l->background && (whole || !doc_.hasSelection() || doc_.color.format.mode == img::ColorMode::Indexed || !allColorsTargeted())) return false;
    if (!l || !l->visible || floating_ || l->group || l->text || l->shape || l->fill || l->adjustment || l->filterLayer || l->frame) return false;
    if (positionLockedByUser(*l) || l->pixelsLocked() || (editingMask() && l->mask)) return false;
    return img::hasContent(*l);
}

bool Session::puppetWarpNeedsPixels() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->text && !floating_ && !doc_.hasSelection() && doc_.shown(doc_.active()) && !l->allLocks() && !grayTarget() && !editingVectorMask() &&
           !warpsSeveral();
}

// Ce que reçoit le filtre replace (−1 : un nouveau, en dernier) de l'objet l : la pile jusqu'à lui, sans le masque filtrant
static img::Plane smartInput(img::Layer l, const img::Rect& canvas, int replace)
{
    if (replace < 0 && !l.smart->filterMask && l.smart->filtersEnabled) return static_cast<img::Plane&>(l);
    img::editSmartFilters(l, canvas, [replace](img::SmartObject& sm) {
        if (replace >= 0 && size_t(replace) < sm.filters.size()) sm.filters.resize(size_t(replace));
        sm.filtersEnabled = true;
        sm.filterMask.reset();
    });
    return static_cast<img::Plane&>(l);
}

bool Session::beginSmartWarp(const QString& command, int replace)
{
    finishLate();
    // Un filtre qu'on modifie a déjà son masque : la sélection ne compte plus
    if (!canPuppetWarp(replace < 0 && command == QLatin1String(img::kPerspectiveFilter))) return false;
    if (keptFilterStays(doc_.active(), nullptr, replace)) return false;
    img::Layer& layer = doc_.layer(doc_.active());
    Floating f;
    f.layer = doc_.active();
    f.original = layer;
    f.source = layer;
    f.smartCommand = command;
    if (replace >= 0 && size_t(replace) < layer.smart->filters.size()) {
        f.smartReplace = replace;
        f.smartOpened = img::smartFilterValues(layer, replace);
    }
    static_cast<img::Plane&>(f.source) = smartInput(layer, doc_.bounds(), f.smartReplace);
    const img::Rect b = img::contentBounds(f.source);
    if (b.empty()) return false;
    f.rect = toQRect(b);
    f.image = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
    f.source.pixels.readRect(b.translated(-f.source.x, -f.source.y), f.image.bits(), f.image.bytesPerLine());
    const QRect changed = toQRect(layer.bounds());
    layer.pixels.clear();
    floating_ = std::move(f);
    emit pixelsChanged(changed);
    emit selectionChanged();
    return true;
}

void Session::maskSmartWarp(QImage& preview, const QRectF& rect) const
{
    if (!smartWarping() || preview.isNull()) return;
    const img::Layer& l = floating_->original;
    const bool gray = l.mask && l.mask->shown(), vector = l.vmask && l.vmask->enabled && !l.shape;
    if (!gray && !vector) return;
    const int x0 = static_cast<int>(std::floor(rect.left())), w = std::max(1, static_cast<int>(std::ceil(rect.right())) - x0);
    std::vector<uint8_t> row(static_cast<size_t>(w));
    for (int y = 0; y < preview.height(); ++y) {
        const int at = static_cast<int>(std::floor(rect.top() + (y + 0.5) * rect.height() / preview.height()));
        std::vector<uint8_t> path;
        if (gray) img::readEffectiveMaskRow(*l.mask, doc_.bounds(), x0, at, w, row.data());
        if (vector) path = img::vectorMaskCoverage(*l.vmask, {x0, at, w, 1}, doc_.bounds());
        uchar* line = preview.scanLine(y);
        for (int x = 0; x < preview.width(); ++x) {
            const auto from = static_cast<size_t>(std::clamp(static_cast<int>((x + 0.5) * rect.width() / preview.width() + rect.left()) - x0, 0, w - 1));
            for (int k = 0; k < 4; ++k) {
                if (gray) line[x * 4 + k] = img::mul255(line[x * 4 + k], row[from]);
                if (vector) line[x * 4 + k] = img::mul255(line[x * 4 + k], path[from]);
            }
        }
    }
}

img::SmartFilter Session::warpFilter(const Floating& f, std::string value)
{
    img::SmartFilter filter;
    filter.command = f.smartCommand.toStdString();
    filter.values = {std::move(value)};
    if (filter.command == img::kPerspectiveFilter) // l'élément du PSD reprendra les nouveaux plans
        for (const std::string& v : f.smartOpened)
            if (v.starts_with("x:psd=")) filter.values.push_back(v);
    return filter;
}

// L'objet avec ce filtre, tel qu'endSmartWarp le laisse
LiveGesture Session::smartWarpGesture(std::string value) const
{
    const Floating& f = *floating_;
    if (value.empty()) return {};
    img::SmartFilter filter = warpFilter(f, std::move(value));
    filter.fn = img::recordedWarpFilter(filter);
    std::function<img::Layer()> render = smartEditRender(f.original, [&](img::SmartObject& sm) {
        if (f.smartReplace < 0) { // comme smartRender()
            if (sm.filters.empty() && !sm.filterMask) sm.filterMask = doc_.hasSelection() ? img::maskFromSelection(doc_.selection(), true) : img::LayerMask(255);
            return sm.filters.push_back(filter);
        }
        img::SmartFilter& at = sm.filters[static_cast<size_t>(f.smartReplace)];
        at.values = filter.values;
        at.fn = filter.fn;
        at.visible = true;
    });
    if (!render) return {};
    return {[render = std::move(render), i = f.layer](img::Document& d) { d.layer(i) = render(); }, false, f.original.uid};
}

// value vide : rien à poser. Le masque de fusion et le masque vectoriel de l'objet restent en place (PhotoCraft)
void Session::endSmartWarp(Floating f, std::string value)
{
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    emit pixelsChanged(before.united(toQRect(layer.bounds())));
    emit selectionChanged();
    if (value.empty()) return;
    const img::SmartFilter filter = warpFilter(f, std::move(value));
    const QString label = filter.command == img::kPuppetFilter ? tr("Déformation de la marionnette") : tr("Déformation de perspective");
    beginSmartFilter(f.smartCommand, f.smartReplace, label);
    setSmartFilterValues(filter.values);
    applyFilterNow(img::recordedWarpFilter(filter), label);
    endSmartFilter();
}

std::optional<img::Rect> Session::bendPuppet(img::Layer& layer, const Floating& f, const img::PuppetWarp& w, img::Resample method, std::optional<img::Mask>* follow)
{
    layer = f.original;
    const img::PuppetSolution bent = w.isIdentity() ? img::PuppetSolution() : img::solvePuppet(f.source, w);
    if (bent.mesh.tris.empty()) return std::nullopt;
    const img::Layer moved = img::meshWarpedLayer(f.source, img::puppetVertices(bent.mesh, bent.deformed), img::puppetTriangles(bent.mesh, bent.order), method);
    if (f.selection.empty()) {
        layer.pixels = moved.pixels;
        layer.x = moved.x;
        layer.y = moved.y;
        if (layer.vmask && layer.vmask->linked) img::bendPath(layer.vmask->path, img::puppetPointMap(bent.mesh, bent.deformed));
    } else {
        // Les pixels sélectionnés seuls
        img::clearPixels(layer, f.selection.bounds(), f.selection, true);
        img::compositeOver(layer, moved);
        unlockBackground(layer);
        if (follow) *follow = img::selectionFromLayer(moved, f.selection.width(), f.selection.height());
    }
    // Le masque de fusion lié suit sous le maillage, posé sur la partie choisie s'il y en a une (PhotoCraft)
    if (layer.mask) layer.mask->eachLinked([&](img::LayerMask& one) { img::puppetWarpLayerMask(one, bent.mesh, bent.deformed, bent.order, method); });
    return moved.bounds();
}

std::optional<img::Rect> Session::bendPerspective(img::Layer& layer, const Floating& f, const std::vector<img::PerspectivePlane>& planes, img::Resample method)
{
    layer = f.original;
    const auto map = img::PerspectiveMap::make(planes);
    if (!map || img::perspectiveIdentity(planes)) return std::nullopt;
    const img::Layer moved = img::perspectiveWarpedLayer(f.source, *map, method);
    if (f.selection.empty()) {
        layer.pixels = moved.pixels;
        layer.x = moved.x;
        layer.y = moved.y;
        if (layer.mask) layer.mask->eachLinked([&](img::LayerMask& one) { img::perspectiveWarpLayerMask(one, *map, method); }); // les masques liés suivent
        if (layer.vmask && layer.vmask->linked) img::bendPath(layer.vmask->path, [&map](double x, double y) { return map->map(x, y); });
    } else {
        img::clearPixels(layer, f.selection.bounds(), f.selection, true);
        img::compositeOver(layer, moved);
    }
    return moved.bounds();
}

LiveGesture Session::puppetGesture(const img::PuppetWarp& w, img::Resample method) const
{
    if (!floating_ || w.isIdentity()) return {};
    if (!floating_->smartCommand.isEmpty()) return smartWarpGesture(img::puppetValue({w, method}));
    return {[f = *floating_, w, method](img::Document& d) { bendPuppet(d.layer(f.layer), f, w, method); }};
}

LiveGesture Session::perspectiveGesture(const std::vector<img::PerspectivePlane>& planes, img::Resample method) const
{
    if (!floating_ || planes.empty() || img::perspectiveIdentity(planes)) return {};
    if (!floating_->smartCommand.isEmpty()) return smartWarpGesture(img::perspectiveValue({planes, method}));
    return {[f = *floating_, planes, method](img::Document& d) { bendPerspective(d.layer(f.layer), f, planes, method); }};
}

void Session::endTransformPuppet(const img::PuppetWarp& w, img::Resample method)
{
    if (!floating_) return;
    Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    if (!f.smartCommand.isEmpty()) {
        std::string value = f.smartReplace < 0 && w.isIdentity() ? std::string() : img::puppetValue({w, method});
        endSmartWarp(std::move(f), std::move(value));
        return;
    }
    // La sélection devient ce que couvrent les pixels déplacés, comme après un déplacement : sa part sur des pixels transparents s'en
    // va. Elle reste quand une partie seule des couches change (PhotoCraft #31167)
    endBent(std::move(f), !w.isIdentity(), [w, method, follows = allColorsTargeted()](img::Document& doc, img::Layer& layer, const Floating& f) {
        std::optional<img::Mask> follow;
        if (!bendPuppet(layer, f, w, method, follows ? &follow : nullptr)) return false;
        if (follow && follow->empty()) doc.clearSelection();
        else if (follow) doc.setSelection(std::move(*follow));
        return true;
    }, tr("Déformation de la marionnette"));
}

void Session::endTransformPerspective(const std::vector<img::PerspectivePlane>& planes, img::Resample method)
{
    if (!floating_) return;
    Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    if (!f.smartCommand.isEmpty()) {
        const bool plain = planes.empty() || img::perspectiveIdentity(planes);
        std::string value = f.smartReplace < 0 && plain ? std::string() : img::perspectiveValue({planes, method});
        endSmartWarp(std::move(f), std::move(value));
        return;
    }
    endBent(std::move(f), img::PerspectiveMap::make(planes) && !img::perspectiveIdentity(planes),
            [planes, method](img::Document&, img::Layer& layer, const Floating& f) { return bendPerspective(layer, f, planes, method).has_value(); }, tr("Déformation de perspective"));
}

void Session::endBent(Floating f, bool moves, std::function<bool(img::Document&, img::Layer&, const Floating&)> bend, const QString& label)
{
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    if (!moves) {
        emit pixelsChanged(before);
        emit selectionChanged();
        return;
    }
    transformApart(label, before, layer.uid, [bend = std::move(bend), uid = layer.uid, f = std::move(f)](img::Document& doc) {
        const int at = doc.indexOfUid(uid);
        return at >= 0 && bend(doc, doc.layer(at), f);
    });
}

void Session::endContentAwareScale(QRect dst, float amount, int protectChannel, bool skinTones, img::Rgba8 background)
{
    if (!floating_) return;
    Floating f = std::move(*floating_);
    const QScopedValueRollback transforming(transformed_, true);
    floating_.reset();
    if (!f.members.empty()) { // pas sur un groupe (la commande est grisée) : tout est remis
        restoreMany(f);
        emit pixelsChanged(docRect());
        emit pathsChanged();
        emit selectionChanged();
        emit layersChanged();
        return;
    }
    img::Layer& layer = doc_.layer(f.layer);
    const QRect before = toQRect(layer.bounds()).united(f.rect);
    layer = f.original;
    const img::Rect region = toRect(f.rect);
    if (f.maskOnly || dst.isEmpty() || (dst.size() == f.rect.size() && dst.topLeft() == f.rect.topLeft())) {
        emit pixelsChanged(f.maskOnly ? docRect() : before);
        emit selectionChanged();
        return;
    }
    transformApart(tr("Echelle basée sur le contenu"), before, layer.uid, [=, uid = layer.uid, to = toRect(dst), selection = std::move(f.selection)](img::Document& doc) {
        const int at = doc.indexOfUid(uid);
        if (at < 0) return false;
        img::Layer& l = doc.layer(at);
        img::ContentAwareOptions o;
        o.amount = amount;
        o.skinTones = skinTones;
        img::Mask protect;
        if (protectChannel >= 0 && protectChannel < static_cast<int>(doc.channels.size())) {
            protect = img::selectionFromChannel(doc.channels[static_cast<size_t>(protectChannel)], doc.width(), doc.height());
            o.protect = &protect;
        }
        const std::shared_ptr<const img::DocumentColor> exact = l.pixels.color();
        const std::vector<uint8_t> px = exact ? std::vector<uint8_t>() : img::contentAwareScaled(l, region, to.w, to.h, o);
        const std::vector<float> deep = exact ? img::contentAwareScaledExact(l, *exact, region, to.w, to.h, o) : std::vector<float>();
        // La place laissée est vidée comme par Effacer : transparente, ou la couleur d'arrière-plan sur l'arrière-plan
        if (l.background) l.pixels.fillRect(region.translated(-l.x, -l.y), background);
        else img::clearPixels(l, region, img::Mask::rect(doc.width(), doc.height(), region));
        const img::Rect local = to.translated(-l.x, -l.y);
        if (exact) img::writeNative(l.pixels, *exact, local, deep.data());
        else l.pixels.writeRect(local, px.data(), static_cast<std::ptrdiff_t>(to.w) * 4);
        l.pixels.pruneEmpty();
        // Une sélection rectangulaire suit la boîte ; une autre reste telle quelle (PhotoCraft #30949)
        if (!selection.empty())
            doc.setSelection(selection.sharpRect() ? img::Mask::rect(doc.width(), doc.height(), to.intersected(doc.bounds())) : selection);
        return true;
    });
}

std::function<QImage(bool)> Session::contentAwarePreview(QSize size, float amount, int protectChannel, bool skinTones) const
{
    if (!floating_ || size.isEmpty()) return [](bool) { return QImage(); };
    std::shared_ptr<const img::Mask> full;
    if (protectChannel >= 0 && protectChannel < static_cast<int>(doc_.channels.size()))
        full = std::make_shared<const img::Mask>(img::selectionFromChannel(doc_.channels[static_cast<size_t>(protectChannel)], doc_.width(), doc_.height()));
    // Les pixels du calque, sans son masque : la validation les lit ainsi
    const auto from = std::make_shared<const img::Layer>(floating_->original);
    return [r = floating_->rect, size, amount, skinTones, full, from](bool fine) -> QImage {
        double k = std::max(1.0, std::max({r.width(), r.height(), size.width(), size.height()}) / 256.0);
        if (fine) {
            // Chaque couture relit toute l'image : à une taille réduite k fois, le travail tombe d'autant au cube
            constexpr double kWork = 1.2e9, kPixels = 4e6;
            const double w = r.width(), h = r.height(), nw = size.width(), nh = size.height();
            const double work = w * h * std::abs(nw - w) + nw * h * std::abs(nh - h);
            const double best = std::max({1.0, std::cbrt(work / kWork), std::sqrt(std::max(w * h, nw * nh) / kPixels)});
            if (best >= k) return {};
            k = best;
        }
        const auto reduced = [k](int n) { return std::max(1, int(std::lround(n / k))); };
        const int pw = reduced(r.width()), ph = reduced(r.height()), nw = reduced(size.width()), nh = reduced(size.height());
        // Échantillons au plus proche de la zone et de la couche qui protège
        const auto near = [k](int i, int n) { return std::min(n - 1, int((i + 0.5) * k)); };
        std::vector<uint8_t> row(static_cast<size_t>(r.width()) * 4), px(static_cast<size_t>(pw) * static_cast<size_t>(ph) * 4);
        for (int y = 0; y < ph; ++y) {
            img::cancellationPoint();
            from->pixels.readRect({r.x() - from->x, r.y() + near(y, r.height()) - from->y, r.width(), 1}, row.data(), static_cast<std::ptrdiff_t>(row.size()));
            for (int x = 0; x < pw; ++x)
                std::memcpy(&px[(static_cast<size_t>(y) * static_cast<size_t>(pw) + static_cast<size_t>(x)) * 4], &row[static_cast<size_t>(near(x, r.width())) * 4], 4);
        }
        img::Layer l;
        l.pixels.writeRect({0, 0, pw, ph}, px.data(), static_cast<std::ptrdiff_t>(pw) * 4);
        img::ContentAwareOptions o;
        o.amount = amount;
        o.skinTones = skinTones;
        img::Mask protect;
        if (full) {
            std::vector<uint8_t> bytes(static_cast<size_t>(pw) * static_cast<size_t>(ph)), line(static_cast<size_t>(r.width()));
            for (int y = 0; y < ph; ++y) {
                full->readRow(r.y() + near(y, r.height()), r.x(), r.width(), line.data());
                for (int x = 0; x < pw; ++x) bytes[static_cast<size_t>(y) * static_cast<size_t>(pw) + static_cast<size_t>(x)] = line[static_cast<size_t>(near(x, r.width()))];
            }
            protect = img::Mask::fromBytes(pw, ph, bytes.data(), pw);
            o.protect = &protect;
        }
        const std::vector<uint8_t> scaled = img::contentAwareScaled(l, {0, 0, pw, ph}, nw, nh, o);
        QImage out(nw, nh, QImage::Format_RGBA8888_Premultiplied);
        if (out.isNull()) return {};
        for (int y = 0; y < nh; ++y) std::memcpy(out.scanLine(y), scaled.data() + static_cast<size_t>(y) * static_cast<size_t>(nw) * 4, static_cast<size_t>(nw) * 4);
        return out;
    };
}

bool Session::contentAwareInPlace() const
{
    if (!floating_ || floating_->maskOnly || floating_->shape || floating_->outline || floating_->ofPath() || !floating_->members.empty()) return false;
    const auto plain = [](const img::Layer& l) { return !l.clipped && !l.mask && !l.vmask && l.fillOpacity == 255 && l.advanced.isDefault() && !(l.style && l.style->active()); };
    const img::Layer& l = floating_->original;
    if (!plain(l) || l.blend != img::BlendMode::Normal || l.background || !floating_->selection.empty()) return true;
    for (int p = doc_.parentOf(floating_->layer); p >= 0; p = doc_.parentOf(p)) {
        const img::Layer& g = doc_.layer(p);
        if (!plain(g) || g.opacity < 255 || g.artboard || (g.blend != img::BlendMode::Normal && g.blend != img::BlendMode::PassThrough)) return true;
    }
    for (int i = floating_->layer + 1; i < doc_.layerCount(); ++i)
        if (!doc_.layer(i).group && doc_.shown(i)) return true;
    return false;
}

img::Document Session::contentAwareDocument(const img::Document& doc, const Floating& f, QRect dst, const QImage& scaled, img::Rgba8 background)
{
    img::Document out = doc;
    img::Layer& layer = out.layer(f.layer);
    layer = f.original;
    if (dst.isEmpty() || dst == f.rect) return out;
    // Comme endContentAwareScale : la place laissée est vidée, puis le résultat remplace les pixels
    const img::Rect region = toRect(f.rect);
    if (layer.background) layer.pixels.fillRect(region.translated(-layer.x, -layer.y), background);
    else img::clearPixels(layer, region, img::Mask::rect(doc.width(), doc.height(), region));
    const int margin = doc.styleMargin();
    const QRect part = dst.intersected(toQRect(doc.bounds()).adjusted(-margin, -margin, margin, margin));
    if (part.isEmpty()) return out;
    QImage image(part.size(), QImage::Format_RGBA8888_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.drawImage(QRectF(dst.translated(-part.topLeft())), scaled);
    p.end();
    layer.pixels.writeRect(toRect(part).translated(-layer.x, -layer.y), image.constBits(), image.bytesPerLine());
    return out;
}

LiveGesture Session::contentAwareGesture(QRect dst, const QImage& scaled, img::Rgba8 background) const
{
    if (!floating_ || floating_->maskOnly || !floating_->members.empty() || dst.isEmpty() || dst == floating_->rect) return {};
    return {[f = *floating_, dst, scaled, background](img::Document& d) { d = contentAwareDocument(d, f, dst, scaled, background); }};
}

// ---------------------------------------------------------------- couches

bool Session::inQuickMask() const
{
    return std::any_of(doc_.channels.begin(), doc_.channels.end(), [](const img::AlphaChannel& c) { return c.quickMask; });
}

int Session::quickRow() const
{
    const auto it = std::ranges::find_if(doc_.channels, &img::AlphaChannel::quickMask);
    return it == doc_.channels.end() ? -1 : static_cast<int>(it - doc_.channels.begin());
}

void Session::leaveAlphaTarget()
{
    if (!std::exchange(quickHiddenByAlpha_, false)) return;
    if (const int quick = quickRow(); quick >= 0) doc_.channels[static_cast<size_t>(quick)].visible = true;
}

bool Session::admitChannel()
{
    if (img::usedChannels(doc_) < img::kMaxDocumentChannels) return true;
    emit refused(tr("Le document a déjà le maximum de %1 couches.").arg(img::kMaxDocumentChannels));
    return false;
}

bool Session::admitMode(img::ColorMode mode)
{
    const int needed = img::channelsNeeded(doc_, mode);
    if (needed <= std::max(img::kMaxDocumentChannels, img::usedChannels(doc_))) return true;
    emit refused(tr("Ce changement de mode demande %1 couches, et un document en a %2 au plus : supprimez d'abord des couches.").arg(needed).arg(img::kMaxDocumentChannels));
    return false;
}

void Session::toggleQuickMask(const img::AlphaChannel* defaults)
{
    if (!inQuickMask() && !admitChannel()) return;
    beforeTargetChange();
    auto& channels = doc_.channels;
    doc_.alphaPicture = false;
    const ChannelView view = channelView();
    const bool onQuick = quickMaskTargeted();
    quickHiddenByAlpha_ = false;
    const auto it = std::find_if(channels.begin(), channels.end(), [](const img::AlphaChannel& c) { return c.quickMask; });
    if (it == channels.end()) {
        const uint64_t from = history_.stateId(history_.index());
        if (view.mask) setEditingMask(false); // le mode Masque prend la place du masque de fusion : en sortir vise les pixels
        // La seule couche d'un document Multicouche se voyait sans son œil : elle reste sous le voile (PhotoCraft #28416)
        if (const int lone = img::loneChannel(doc_); lone >= 0) channels[static_cast<size_t>(lone)].visible = true;
        img::AlphaChannel c;
        c.name = tr("Masque").toStdString();
        c.quickMask = true;
        c.visible = true;
        if (defaults) {
            c.color = defaults->color;
            c.opacity = defaults->opacity;
            c.selectedAreas = defaults->selectedAreas;
        }
        // Sans sélection, le voile est transparent dans les deux modes.
        c.plane = doc_.hasSelection() ? img::channelFromSelection(doc_.selection()) : img::LayerMask(c.selectedAreas ? 0 : 255);
        c.fromNothing = !doc_.hasSelection();
        channels.push_back(std::move(c));
        // L'encre se retrouve par son identifiant, même partie puis revenue par une annulation (PhotoCraft #27562)
        quickMaskInk_ = {};
        if (doc_.color.format.mode == img::ColorMode::Multichannel && alphaTarget_ >= 0 && alphaTarget_ < static_cast<int>(channels.size()) - 1)
            quickMaskInk_ = channels[static_cast<size_t>(alphaTarget_)].id;
        alphaTarget_ = static_cast<int>(channels.size()) - 1;
        colorTarget_ = 0; // les couches de couleur restent affichées : l'image sous le voile rouge
        if (doc_.hasSelection()) {
            lastSelection_ = doc_.selection();
            doc_.clearSelection();
        }
        emit selectionChanged();
        emit pixelsChanged(docRect());
        emit layersChanged();
        commit(tr("Mode Masque"));
        // Annuler l'entrée rend l'encre ciblée ; la rétablir retient celle qui l'est à ce moment-là (PhotoCraft #20747, #20748)
        if (doc_.color.format.mode == img::ColorMode::Multichannel) keepStepView({.from = from, .before = view, .quick = true});
        else if (view.mask) keepStepView({.from = from, .before = view, .after = channelView()});
        return;
    }
    // Règle de PhotoCraft : tout blanc donne Tout sélectionner, sauf si l'on était entré sans sélection
    img::Mask back = img::selectionFromChannel(*it, doc_.width(), doc_.height());
    const bool lostSelection = !it->fromNothing && back.empty();
    if (it->fromNothing && !it->selectedAreas) {
        bool white = back.bounds() == doc_.bounds();
        std::vector<uint8_t> row(static_cast<size_t>(doc_.width()));
        for (int y = 0; white && y < doc_.height(); ++y) {
            back.readRow(y, 0, doc_.width(), row.data());
            white = std::all_of(row.begin(), row.end(), [](uint8_t v) { return v == 255; });
        }
        if (white) back = img::Mask();
    }
    if (back.empty()) doc_.clearSelection();
    else doc_.setSelection(std::move(back));
    const img::ChannelId targeted =
        alphaTarget_ >= 0 && alphaTarget_ < static_cast<int>(channels.size()) && !onQuick ? channels[static_cast<size_t>(alphaTarget_)].id : img::ChannelId{};
    channels.erase(it);
    // La seule couche d'un document Multicouche se remontre, même si son œil a été fermé en mode Masque (PhotoCraft #28415)
    if (const int lone = img::loneChannel(doc_); lone >= 0) channels[static_cast<size_t>(lone)].visible = true;
    // Une image multicouche retrouve l'encre ciblée avant le masque (PhotoCraft). Une couche ciblée à la place du
    // masque le reste, et annuler la remontre (PhotoCraft #28367)
    const int ink = img::channelPlace(channels, targeted.value ? targeted : quickMaskInk_);
    quickMaskInk_ = {};
    const bool inks = doc_.color.format.mode == img::ColorMode::Multichannel;
    if (inks || onQuick) {
        alphaTarget_ = inks ? ink : -1;
        colorTarget_ = alphaTarget_ < 0 ? kAllColors : 0;
    }
    const uint64_t from = history_.stateId(history_.index());
    emit selectionChanged();
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Quitter le mode Masque"));
    if (inks || view.ink.value) keepStepView({.from = from, .before = view, .quick = true});
    else if (!onQuick) keepView(from, view, false);
    if (lostSelection) emit quickMaskEmptied();
}

bool Session::artHistoryModeAllowed(img::BlendMode mode) const
{
    using enum img::BlendMode;
    if (mode == Normal) return true;
    const auto f = doc_.color.format;
    if (f.sample != img::SampleType::U8) return false;
    if (mode == Darken || mode == Lighten)
        return grayTarget() || (f.mode != img::ColorMode::Lab && f.mode != img::ColorMode::Indexed);
    return (mode == Hue || mode == Saturation || mode == Color || mode == Luminosity) &&
           (f.mode == img::ColorMode::Lab || f.mode == img::ColorMode::Cmyk) && !grayTarget() && std::popcount(colorTarget()) > 1;
}

uint8_t Session::colorTarget() const
{
    const auto all = static_cast<uint8_t>((1 << img::alphaBase(doc_)) - 1);
    if (alphaTarget() >= 0) return 0;
    const auto t = static_cast<uint8_t>(colorTarget_ & all);
    return t && img::panelColors(doc_) ? t : all; // un mode à une seule couche n'a que la composite
}

void Session::fixChannelView()
{
    if (doc_.maskView != 0 || img::colorsShown(doc_) > 0) return;
    for (const img::AlphaChannel& a : doc_.channels)
        if (a.visible) return;
    doc_.colorShown.fill(true);
}

bool Session::canJoinColors(int k) const
{
    using M = img::ColorMode;
    return k >= 0 && k < static_cast<int>(doc_.channels.size()) && !doc_.channels[static_cast<size_t>(k)].spot && !inQuickMask() &&
           (doc_.color.format.mode == M::Rgb || doc_.color.format.mode == M::Lab) && doc_.hasBackground() && doc_.activeOrNone() == 0;
}

// Maj + clic : une couleur s'ajoute toujours aux autres ; la composite et une couche alpha, seulement l'une à l'autre
bool Session::canExtendTarget(int c) const
{
    const int base = img::alphaBase(doc_), joint = jointAlpha();
    if (c == -1) return alphaTarget() >= 0 ? canJoinColors(alphaTarget()) : joint >= 0;
    return c < base || (alphaTarget() < 0 && canJoinColors(c - base) && (joint < 0 || joint == c - base));
}

// Ajoute la couche à la cible, ou l'en retire si elle y est ; la dernière reste
void Session::extendTarget(int c)
{
    const int base = img::alphaBase(doc_);
    const auto all = static_cast<uint8_t>((1 << base) - 1);
    int alpha = alphaTarget() >= 0 ? (canJoinColors(alphaTarget()) ? alphaTarget() : -1) : jointAlpha();
    uint8_t colors = alphaTarget() >= 0 ? 0 : colorTarget();
    if (c == -1) colors = colors == all ? 0 : all;
    else if (c >= base) alpha = alpha == c - base ? -1 : c - base;
    else if (const auto bit = static_cast<uint8_t>(1 << c); !(colors & bit)) colors |= bit;
    else if (colors != bit || alpha >= 0) colors = static_cast<uint8_t>(colors & ~bit);
    alphaTarget_ = colors ? -1 : alpha;
    jointAlpha_ = colors ? alpha : -1;
    colorTarget_ = colors == all ? kAllColors : colors;
    for (int k = 0; k < base; ++k) doc_.colorShown[static_cast<size_t>(k)] = colors & 1 << k;
    for (size_t k = 0; k < doc_.channels.size(); ++k)
        if (!doc_.channels[k].quickMask) doc_.channels[k].visible = static_cast<int>(k) == alpha;
}

void Session::selectChannel(int c, bool add)
{
    const int alphas = static_cast<int>(doc_.channels.size()), base = img::alphaBase(doc_);
    if (c < -1 || c >= base + alphas || (c >= img::panelColors(doc_) && c < base)) return;
    beforeTargetChange();
    doc_.alphaPicture = false;
    leaveAlphaTarget();
    // Seule une couche alpha masque l'œil du mode Masque : elle se montre seule (PhotoCraft #28367)
    const int quick = quickRow();
    const bool quickEye = quick >= 0 && doc_.channels[static_cast<size_t>(quick)].visible;
    if (add && canExtendTarget(c)) {
        extendTarget(c);
        emit pixelsChanged(docRect());
        emit layersChanged();
        return;
    }
    jointAlpha_ = -1;
    if (c == -1 && !img::hasComposite(doc_)) {
        // Multicouche : toutes les encres, les couches alpha cachées ; en mode Masque, le masque lui-même, les yeux comme ils sont
        // (PhotoCraft #19850) ; une seule couche en tient lieu
        alphaTarget_ = -1;
        colorTarget_ = kAllColors;
        if (quick >= 0 && img::loneChannel(doc_) < 0) {
            alphaTarget_ = quick;
            colorTarget_ = 0;
        } else if (inkCount() < 2) alphaTarget_ = alphaTarget();
        if (!inQuickMask())
            for (img::AlphaChannel& a : doc_.channels) a.visible = a.spot || inkCount() == 0;
    } else if (const int lone = img::loneChannel(doc_); lone >= 0 && inQuickMask() && c >= base) {
        // La seule couche et le masque temporaire : la cible change, les yeux restent comme ils sont (PhotoCraft #28411)
        alphaTarget_ = c - base;
        colorTarget_ = 0;
        doc_.alphaPicture = alphaTarget_ == lone;
    } else if (quick >= 0 && c == base + quick) { // le masque sur l'image ; dans un document Multicouche, les yeux restent
        alphaTarget_ = quick;
        colorTarget_ = 0;
        if (img::hasComposite(doc_)) {
            doc_.colorShown.fill(true);
            for (img::AlphaChannel& a : doc_.channels) a.visible = false;
        }
    } else if (c == -1) { // composite : toutes les couches de couleur, les couches alpha cachées
        colorTarget_ = kAllColors;
        alphaTarget_ = -1;
        doc_.colorShown.fill(true);
        for (img::AlphaChannel& a : doc_.channels) a.visible = false;
    } else if (c < base) {
        colorTarget_ = static_cast<uint8_t>(1 << c);
        alphaTarget_ = -1;
        doc_.colorShown.fill(false);
        doc_.colorShown[static_cast<size_t>(c)] = true;
        for (img::AlphaChannel& a : doc_.channels) a.visible = false;
    } else {
        const int k = c - base;
        alphaTarget_ = k;
        colorTarget_ = 0;
        doc_.colorShown.fill(false);
        for (img::AlphaChannel& a : doc_.channels) a.visible = false;
        doc_.channels[static_cast<size_t>(k)].visible = true;
    }
    if (alphaTarget_ < 0 && colorTarget_ == 0) colorTarget_ = kAllColors;
    if (quick >= 0) {
        const int k = c - base;
        quickHiddenByAlpha_ = quickEye && k >= 0 && k != quick && img::hasComposite(doc_) && !doc_.channels[static_cast<size_t>(k)].spot;
        doc_.channels[static_cast<size_t>(quick)].visible = quickEye && !quickHiddenByAlpha_;
    }
    emit pixelsChanged(docRect());
    emit layersChanged(); // le panneau Couches et le titre suivent
}

// Montre toutes les couches de couleur, ou les masque toutes quand elles se voient avec une couche alpha, le mode Masque ou
// le masque de fusion. Un masque montré seul passe de la surimpression au gris et retour. La cible ne change pas
void Session::toggleColorChannels()
{
    if (doc_.color.format.mode == img::ColorMode::Multichannel) return;
    const bool gray = maskView() == 1, all = !gray && img::allColorsShown(doc_);
    const bool other = std::any_of(doc_.channels.begin(), doc_.channels.end(), [](const img::AlphaChannel& c) { return c.visible; });
    const bool alone = all && !other;
    if (alone && !maskView()) return;
    if (!alone) doc_.colorShown.fill(!all);
    if (alone || gray) setMaskView(gray ? 2 : 1);
    fixChannelView();
    emit pixelsChanged(docRect());
    emit layersChanged();
}

void Session::setChannelVisible(int c, bool visible)
{
    const int base = img::alphaBase(doc_);
    // La seule couche d'un document Multicouche reste montrée, sauf en mode Masque où le masque se voit à sa place (PhotoCraft #28414)
    if (doc_.color.format.mode == img::ColorMode::Multichannel && doc_.channels.size() == 1 && c == base) visible = true;
    if (c == -1) doc_.colorShown.fill(visible);
    else if (c >= 0 && c < img::panelColors(doc_)) doc_.colorShown[static_cast<size_t>(c)] = visible;
    else if (c >= base && c - base < static_cast<int>(doc_.channels.size())) doc_.channels[static_cast<size_t>(c - base)].visible = visible;
    else return;
    if (c >= base && c - base == quickRow()) quickHiddenByAlpha_ = false; // à la main : la cible n'y touche plus
    fixChannelView();
    emit pixelsChanged(docRect());
    emit layersChanged();
}

namespace {
QString freeChannelName(const img::Document& doc, const QString& pattern)
{
    for (int n = 1;; ++n) {
        const std::string name = pattern.arg(n).toStdString();
        bool used = false;
        for (const img::AlphaChannel& c : doc.channels) used = used || c.name == name;
        if (!used) return QString::fromStdString(name);
    }
}
} // namespace
// « Alpha N » : un de plus que le plus haut numéro ; au bout des nombres, le plus petit libre (PhotoCraft #31187)
QString Session::nextChannelName() const
{
    const QString pattern = tr("Alpha %1");
    qulonglong highest = 0;
    for (const img::AlphaChannel& c : doc_.channels)
        if (const auto n = alphaNumber(QString::fromStdString(c.name))) highest = std::max(highest, *n);
    return highest < std::numeric_limits<qulonglong>::max() ? pattern.arg(highest + 1) : freeChannelName(doc_, pattern);
}
// Le numéro d'un nom automatique, « Alpha 09 » compris ; trop grand pour 64 bits, il ne compte pas
std::optional<qulonglong> Session::alphaNumber(const QString& name)
{
    const QString before = tr("Alpha %1").section(QStringLiteral("%1"), 0, 0);
    if (!name.startsWith(before) || !std::ranges::all_of(name.mid(before.size()), [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); })) return std::nullopt;
    bool ok = false;
    const qulonglong n = name.mid(before.size()).toULongLong(&ok);
    return ok ? std::optional(n) : std::nullopt;
}
// « Ton direct N » : un de plus que le plus haut des tons directs, sans zéro devant ; le plus petit libre si une couche alpha
// porte déjà ce nom (PhotoCraft #32124)
QString Session::nextSpotName() const
{
    const QString pattern = tr("Ton direct %1"), before = pattern.section(QStringLiteral("%1"), 0, 0);
    qulonglong highest = 0;
    for (const img::AlphaChannel& c : doc_.channels) {
        const QString name = QString::fromStdString(c.name), number = name.mid(before.size());
        if (c.spot && name.startsWith(before) && QString::number(number.toULongLong()) == number) highest = std::max(highest, number.toULongLong());
    }
    if (highest < std::numeric_limits<qulonglong>::max())
        if (const QString name = pattern.arg(highest + 1); std::ranges::none_of(doc_.channels, [&](const img::AlphaChannel& c) { return c.name == name.toStdString(); })) return name;
    return freeChannelName(doc_, pattern);
}

int Session::insertChannel(img::AlphaChannel channel, bool inkFirst)
{
    beforeTargetChange();
    // Une copie du masque temporaire est une couche alpha ordinaire, indépendante du mode Masque.
    channel.quickMask = channel.fromNothing = false;
    channel.id = {};
    auto& channels = doc_.channels;
    // Un ton direct se place après les autres, avant les couches alpha (PhotoCraft #27562)
    const auto at = std::find_if(channels.begin(), channels.end(), [&](const auto& c) { return c.quickMask || (inkFirst && !c.spot); });
    const int k = static_cast<int>(at - channels.begin());
    channels.insert(at, std::move(channel));
    img::numberChannels(channels);
    if (alphaTarget_ >= k) ++alphaTarget_;
    if (jointAlpha_ >= k) ++jointAlpha_;
    return k;
}

// Pas de couche de ton direct en 32 bits, et pas d'encre à fondre dans des niveaux de gris (PhotoCraft #32128)
bool Session::canNewSpot() const { return doc_.color.format.mode != img::ColorMode::Bitmap && doc_.color.format.sample != img::SampleType::F32; }

bool Session::canMergeSpot(int k) const
{
    return k >= 0 && k < static_cast<int>(doc_.channels.size()) && doc_.channels[static_cast<size_t>(k)].spot && doc_.color.format.mode != img::ColorMode::Grayscale &&
           img::hasComposite(doc_);
}

bool Session::newSpotChannel(const img::AlphaChannel& options)
{
    if (!canNewSpot() || !admitChannel()) return false;
    img::AlphaChannel c = options;
    c.spot = true;
    c.visible = true;
    c.plane = doc_.hasSelection() ? img::channelFromSelection(doc_.selection()) : img::LayerMask(0);
    beforeTargetChange();
    const uint64_t from = history_.stateId(history_.index());
    const ChannelView before = channelView();
    if (!inQuickMask()) setEditingMask(false); // un masque montré seul rend l'image
    const int k = insertChannel(std::move(c), true);
    // Elle devient la cible, l'image et les yeux des autres restent ; en mode Masque, le masque reste la cible. Annuler rend la
    // vue d'avant (PhotoCraft #27562)
    if (!inQuickMask()) {
        doc_.alphaPicture = false;
        jointAlpha_ = -1;
        alphaTarget_ = k;
        colorTarget_ = 0;
        doc_.colorShown.fill(true);
    }
    emit pixelsChanged(docRect());
    emit layersChanged();
    // L'encre prend la place de la sélection, dans la même étape (PhotoCraft #32125)
    if (doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.setSelection({});
        emit selectionChanged();
    }
    commit(tr("Nouvelle couche de ton direct"));
    keepView(from, before, false);
    return true;
}

bool Session::mergeSpotChannel(int k)
{
    if (!canMergeSpot(k) || !img::mergeSpotChannel(doc_, k, tr("Arrière-plan").toStdString())) return false;
    selectChannel(-1, false);
    commit(tr("Fusionner la couche de ton direct"));
    return true;
}

// Alt + Mémoriser la sélection : la boîte Nouvelle couche d'abord (PhotoCraft #29065)
bool Session::saveSelection(const img::AlphaChannel& options)
{
    if (!doc_.hasSelection() || !admitChannel()) return false;
    img::AlphaChannel c;
    c.name = options.name.empty() ? nextChannelName().toStdString() : options.name;
    c.color = options.color;
    c.opacity = options.opacity;
    c.selectedAreas = options.selectedAreas;
    img::storeSelection(c, doc_.selection());
    insertChannel(std::move(c));
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Mémoriser la sélection"));
    return true;
}

bool Session::saveSelection(int into, const QString& name, img::Mask::Op op)
{
    if (!doc_.hasSelection() || (into < 0 && !admitChannel())) return false;
    if (into < 0) {
        img::AlphaChannel c;
        // Tel que tapé, espaces compris, jusqu'à 255 caractères (PhotoCraft #31820)
        // Un nom automatique tapé, « Alpha N », est remplacé par le suivant (PhotoCraft #31819)
        const auto number = alphaNumber(name);
        c.name = (name.trimmed().isEmpty() || (number && name == tr("Alpha %1").arg(*number)) ? nextChannelName() : QString::fromStdU32String(name.toStdU32String().substr(0, 255))).toStdString();
        c.plane = img::channelFromSelection(doc_.selection());
        insertChannel(std::move(c));
    } else {
        if (into >= static_cast<int>(doc_.channels.size())) return false;
        img::AlphaChannel& c = doc_.channels[static_cast<size_t>(into)];
        // Opération sur la couche : on passe par une sélection
        img::Mask m = img::selectionFromChannel(c, doc_.width(), doc_.height());
        if (c.spot) m.combine(doc_.selection(), op);
        else m.combineScaled(doc_.selection(), op); // les forces partielles se mêlent comme mesuré (PhotoCraft #31815)
        img::storeSelection(c, std::move(m));
    }
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Mémoriser la sélection"));
    return true;
}

// La vignette du calque charge sa transparence avant les masques de fusion. Un réglage ou un
// remplissage couvre tout le document. Pour une forme, le tracé et le contour font partie du dessin.
static img::Mask layerTransparency(const img::Document& doc, const img::Layer& layer)
{
    if (layer.shape) {
        img::Layer drawn = layer;
        img::rasterizeFill(drawn, doc.bounds());
        img::rasterizeShapeStroke(drawn, doc.bounds());
        return img::selectionFromLayer(drawn, doc.width(), doc.height());
    }
    if (!layer.hasPixels()) return img::Mask::all(doc.width(), doc.height());
    return img::selectionFromLayer(layer, doc.width(), doc.height());
}

bool Session::loadSelection(SelectionSource source, int channel, bool invert, img::Mask::Op op)
{
    img::Mask m;
    const img::Layer* l = doc_.activeLayer();
    switch (source) {
    case SelectionSource::Channel:
        if (channel < 0 || channel >= static_cast<int>(doc_.channels.size())) return false;
        m = img::selectionFromChannel(doc_.channels[static_cast<size_t>(channel)], doc_.width(), doc_.height());
        break;
    case SelectionSource::Color:
        if (channel < -1 || channel >= std::max(1, img::panelColors(doc_)) || !img::hasComposite(doc_)) return false;
        m = img::selectionFromColorChannel(doc_, channel);
        break;
    case SelectionSource::Transparency:
        if (!l) return false;
        if (l->group && !l->artboard) return true; // rien à charger, sans interrompre une action (#17050)
        m = layerTransparency(doc_, *l);
        break;
    case SelectionSource::LayerMask:
        if (!l || !l->mask) return false;
        m = img::selectionFromMask(*doc_.chosenMask(), doc_.width(), doc_.height());
        break;
    }
    if (invert) m.invert();
    applyLoadedSelection(std::move(m), op, tr("Récupérer la sélection"));
    return true;
}

// Sans sélection, même Soustraire et Intersection prennent toute la couche (PhotoCraft #19599).
// Avec une sélection, les vignettes emploient la même arithmétique que la boîte Récupérer la sélection.
void Session::applyLoadedSelection(img::Mask source, img::Mask::Op op, const QString& label)
{
    if (doc_.hasSelection() && op != img::Mask::Op::Replace) {
        img::Mask result = doc_.selection();
        result.combineScaled(source, op);
        source = std::move(result);
    }
    if (source.empty() && !doc_.hasSelection()) noteStep(label); // même une couche noire laisse une étape (#18436)
    else makeSelection(std::move(source), label);
}

bool Session::selectionFromColorChannel(int c, img::Mask::Op op)
{
    return loadSelection(SelectionSource::Color, c, false, op);
}

bool Session::newChannel(const QString& name)
{
    if (!admitChannel()) return false;
    img::AlphaChannel c;
    c.name = (name.isEmpty() ? nextChannelName() : name).toStdString();
    commitNewChannel(std::move(c), tr("Nouvelle couche"));
    return true;
}

bool Session::newChannel(const img::AlphaChannel& options)
{
    if (!admitChannel()) return false;
    img::AlphaChannel c;
    c.name = options.name.empty() ? nextChannelName().toStdString() : options.name;
    c.color = options.color;
    c.opacity = options.opacity;
    c.selectedAreas = options.selectedAreas;
    if (c.selectedAreas) c.plane = img::LayerMask(255); // rien de sélectionné : blanche (PhotoCraft #17641)
    commitNewChannel(std::move(c), tr("Nouvelle couche"));
    return true;
}

bool Session::moveChannel(int from, int to)
{
    const int n = static_cast<int>(doc_.channels.size());
    if (from < 0 || from >= n || doc_.channels[static_cast<size_t>(from)].quickMask) return false;
    // La couche du mode Masque reste en dernier
    int last = n - 1;
    while (last >= 0 && doc_.channels[static_cast<size_t>(last)].quickMask) --last;
    to = std::clamp(to, 0, last);
    if (to == from) return false;
    const uint64_t state = history_.stateId(history_.index());
    const ChannelView view = channelView();
    img::AlphaChannel c = std::move(doc_.channels[static_cast<size_t>(from)]);
    doc_.channels.erase(doc_.channels.begin() + from);
    doc_.channels.insert(doc_.channels.begin() + to, std::move(c));
    const auto remap = [&](int t) { return t == from ? to : from < t && t <= to ? t - 1 : to <= t && t < from ? t + 1 : t; };
    if (alphaTarget_ >= 0) alphaTarget_ = remap(alphaTarget_);
    if (jointAlpha_ >= 0) jointAlpha_ = remap(jointAlpha_);
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Réorganiser les couches"));
    keepView(state, view, false); // annuler rend la cible d'avant, comme pour une suppression (PhotoCraft #19853)
    return true;
}

bool Session::canDuplicateChannel(int c) const
{
    using M = img::ColorMode;
    const M mode = doc_.color.format.mode;
    if (mode == M::Bitmap) return false; // un bitmap n'a pas d'autre couche
    if (c == kMaskChannel) return doc_.activeLayer() && doc_.activeLayer()->mask;
    const int base = img::alphaBase(doc_);
    if (c >= base) return c - base < static_cast<int>(doc_.channels.size());
    // La composite de plusieurs couches n'a rien à dupliquer ; celle d'une image en gris est sa seule couche (PhotoCraft)
    return c >= 0 ? c < img::panelColors(doc_) : c == -1 && (mode == M::Grayscale || mode == M::Duotone);
}

std::optional<img::AlphaChannel> Session::channelCopy(int c, const QString& name, bool invert) const
{
    if (!canDuplicateChannel(c)) return std::nullopt;
    img::AlphaChannel copy;
    if (const int base = img::alphaBase(doc_); c >= base) {
        copy = doc_.channels[static_cast<size_t>(c - base)];
        copy.visible = false;
        if (copy.quickMask) { // la copie du masque est une couche alpha ordinaire, qui garde la même sélection (PhotoCraft #17641)
            img::Mask kept = img::selectionFromChannel(copy, doc_.width(), doc_.height());
            copy.quickMask = copy.fromNothing = false;
            img::storeSelection(copy, std::move(kept));
        }
    } else if (c == kMaskChannel) {
        const img::LayerMask& mask = *doc_.chosenMask();
        copy.plane = img::LayerMask(mask.outside());
        replacePixels(&copy.plane, mask);
        invert = invert != mask.inverted; // la couche montre ce que fait le masque
    } else {
        copy.plane = img::channelFromColor(doc_, c);
    }
    copy.name = name.toStdString();
    if (invert) img::applyAdjustment(copy.plane, doc_.bounds(), {.kind = img::Adjustment::Kind::Invert}, {});
    return copy;
}

bool Session::receiveChannel(img::AlphaChannel channel)
{
    if (!admitChannel()) return false;
    img::fitCoverage(channel.plane.pixels, doc_.color.format.sample);
    insertChannel(std::move(channel));
    emit layersChanged();
    commit(tr("Dupliquer la couche"));
    return true;
}

bool Session::copiedChannel(img::AlphaChannel channel, bool ofQuickMask)
{
    if (ofQuickMask) return receiveChannel(std::move(channel));
    if (!admitChannel()) return false;
    const uint64_t from = history_.stateId(history_.index());
    const ChannelView before = channelView();
    img::fitCoverage(channel.plane.pixels, doc_.color.format.sample);
    const int at = insertChannel(std::move(channel));
    // Les yeux ne changent pas, celui de la copie reste fermé
    doc_.alphaPicture = false;
    setEditingMask(false);
    jointAlpha_ = -1;
    alphaTarget_ = at;
    colorTarget_ = 0;
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Dupliquer la couche"));
    keepStepView({.from = from, .before = before, .after = channelView()});
    return true;
}

bool Session::duplicateChannel(int c, const QString& name)
{
    auto copy = channelCopy(c, name, false);
    return copy && copiedChannel(std::move(*copy), isQuickMaskRow(c));
}

bool Session::canDeleteChannel(int k) const
{
    if (k < 0 || k >= static_cast<int>(doc_.channels.size())) return false;
    if (doc_.color.format.mode != img::ColorMode::Multichannel || doc_.channels[static_cast<size_t>(k)].quickMask) return true;
    return std::ranges::count_if(doc_.channels, [](const img::AlphaChannel& c) { return !c.quickMask; }) > 1;
}

bool Session::deleteChannel(int k)
{
    if (!canDeleteChannel(k)) return false;
    if (doc_.channels[static_cast<size_t>(k)].quickMask) {
        toggleQuickMask(); // la corbeille du panneau Couches rend la sélection, comme Q (#19852)
        return true;
    }
    beforeTargetChange();
    const bool shown = doc_.channels[static_cast<size_t>(k)].visible;
    const uint64_t from = history_.stateId(history_.index());
    const ChannelView view = channelView();
    const bool ink = img::channelPlace(doc_.channels, quickMaskInk_) == k;
    doc_.channels.erase(doc_.channels.begin() + k);
    // Un document Multicouche n'a pas de composite : l'encre qui prend la place de la couche ciblée, sinon la dernière, ou à
    // défaut d'encre une autre couche, devient la cible, montrée si la couche supprimée l'était (PhotoCraft #28413)
    int next = -1;
    if (doc_.color.format.mode == img::ColorMode::Multichannel) {
        int others = 0;
        for (int i = 0; i < static_cast<int>(doc_.channels.size()); ++i) {
            const img::AlphaChannel& c = doc_.channels[static_cast<size_t>(i)];
            others += !c.quickMask;
            if (c.spot && next < k) next = i;
        }
        if (next < 0) next = std::min(k, others - 1);
        if (next >= 0 && shown && (alphaTarget_ == k || ink)) doc_.channels[static_cast<size_t>(next)].visible = true;
        if (const int lone = img::loneChannel(doc_); lone >= 0) doc_.channels[static_cast<size_t>(lone)].visible = true;
    }
    if (jointAlpha_ == k) jointAlpha_ = -1;
    else if (jointAlpha_ > k) --jointAlpha_;
    if (ink) quickMaskInk_ = next >= 0 ? doc_.channels[static_cast<size_t>(next)].id : img::ChannelId{};
    if (alphaTarget_ == k && next >= 0) alphaTarget_ = next;
    else if (alphaTarget_ == k) selectChannel(quickRow() >= 0 ? img::alphaBase(doc_) + quickRow() : -1, false); // en mode Masque, sa couche
    else if (alphaTarget_ > k) --alphaTarget_;
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Supprimer la couche"));
    // Annuler rend la cible et les yeux d'avant (PhotoCraft #19853)
    if (inQuickMask() || doc_.color.format.mode == img::ColorMode::Multichannel) keepStepView({.from = from, .before = view, .after = channelView()});
    else keepView(from, view, false);
    return true;
}

bool Session::setChannelOptions(int k, const img::AlphaChannel& options, const QString& label)
{
    if (k < 0 || k >= static_cast<int>(doc_.channels.size())) return false;
    img::AlphaChannel& c = doc_.channels[static_cast<size_t>(k)];
    // Un masque ouvert sans sélection en « Zones sélectionnées » commence tout noir.
    // Revenir aux zones masquées sans avoir peint garde le voile transparent (PhotoCraft).
    if (c.quickMask && c.fromNothing && c.selectedAreas && !options.selectedAreas &&
        img::selectionFromChannel(c, doc_.width(), doc_.height()).empty())
        c.plane = img::LayerMask(255);
    // Entre zones masquées et zones sélectionnées, le gris s'inverse et la sélection mémorisée reste (PhotoCraft #17641)
    const bool turned = !c.quickMask && !c.spot && !options.spot && c.selectedAreas != options.selectedAreas;
    if (!c.quickMask) c.name = options.name;
    c.color = options.color;
    c.opacity = options.opacity;
    c.selectedAreas = options.selectedAreas;
    // Un ton direct garde de l'encre, une couche alpha un gris : passer de l'un à l'autre inverse les valeurs, et le gris montré reste
    // (PhotoCraft #23040)
    if (const bool ink = options.spot && !c.quickMask; ink != c.spot || turned) {
        c.spot = ink;
        c.plane.inverted = true;
        c.plane = img::mergedMask(c.plane, doc_.bounds());
    }
    if (c.spot && alphaTarget_ == k) leaveAlphaTarget();
    emit pixelsChanged(docRect());
    emit layersChanged();
    if (!label.isEmpty()) commit(label);
    return true;
}

// ---------------------------------------------------------------- masque de fusion

img::Plane* Session::paintTarget()
{
    if (const int k = alphaTarget(); k >= 0) { // couche alpha ciblée
        img::LayerMask& plane = doc_.channels[static_cast<size_t>(k)].plane;
        if (const auto& c = img::coverageColor(doc_.color.format.sample); plane.pixels.color() != c) plane.pixels.setColor(c);
        return &plane;
    }
    img::Layer* layer = doc_.activeLayer();
    if (!layer) return nullptr;
    if (editingFilterMask()) {
        filterMaskWork_->pixels.setColor(img::coverageColor(doc_.color.format.sample));
        filterMaskDirty_ = true; // les outils peignent la copie, remise dans l'objet à l'état suivant
        return &*filterMaskWork_;
    }
    if (editingMask()) return doc_.chosenMask();
    if (!layer->hasPixels()) return nullptr; // groupe, calque de réglage ou de remplissage : pas de pixels
    return layer;
}

bool Session::editingVectorMask() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && vectorMaskTarget_ == l->uid && l->vmask && !l->shape && alphaTarget() < 0 && !inQuickMask();
}

void Session::setEditingVectorMask(bool on)
{
    const img::Layer* l = doc_.activeLayer();
    on = on && l && l->vmask && !l->shape;
    if (on == editingVectorMask()) return;
    if (on) setEditingMask(false);
    vectorMaskTarget_ = on ? l->uid : 0;
    contentsShown_ = 0;
    // Son tracé est montré avec lui, et quitte la vue avec lui (PhotoCraft #16783)
    if (on) setActivePath(kLayerPath);
    else if (doc_.activePath == kLayerPath) setActivePath(-1);
    emit layersChanged();
}

void Session::setEditingMask(bool on)
{
    channelMask_ = 0;
    if (editingFilterMask_) setEditingFilterMask(false);
    const bool vector = editingVectorMask();
    vectorMaskTarget_ = 0;
    const uint64_t target = !on && activeIsAdjustment() ? doc_.activeLayer()->uid : 0;
    const bool icon = std::exchange(iconTarget_, target) != target;
    // Un calque de réglage n'a que son masque ; une forme a aussi son tracé, qu'une transformation peut viser
    on = (on || (activeIsAdjustment() && !doc_.activeLayer()->shape)) && hasMask();
    // Clic sur la vignette du calque : le masque seul quitte l'écran (Photoshop)
    if (!on && doc_.maskView == 1) {
        doc_.maskView = 0;
        emit pixelsChanged(docRect());
    }
    if (on == editingMask_) {
        if (vector || icon) emit layersChanged();
        return;
    }
    beforeTargetChange();
    editingMask_ = on;
    emit layersChanged();
}

void Session::setMaskView(int view)
{
    view = hasMask() ? std::clamp(view, 0, 2) : 0;
    if (view == 1) setEditingMask(true);
    if (doc_.maskView == view) return;
    doc_.maskView = view;
    emit pixelsChanged(docRect());
    emit layersChanged();
}

void Session::setMaskOverlay(img::Rgba8 color, int opacity)
{
    const std::array<uint8_t, 3> c{color.r, color.g, color.b};
    const auto op = static_cast<uint8_t>(std::clamp(opacity, 0, 100));
    if (doc_.maskOverlayColor == c && doc_.maskOverlayOpacity == op) return;
    doc_.maskOverlayColor = c;
    doc_.maskOverlayOpacity = op;
    setModified(true);
    if (maskView() == 2) emit pixelsChanged(docRect());
}

bool Session::maskLocked() const
{
    const img::Layer* layer = doc_.activeLayer();
    return layer && (layer->allLocks() & img::LockAll);
}

std::vector<int> Session::maskTargets() const
{
    if (!doc_.hasActive()) return {};
    const std::vector<int> chosen = doc_.selectedLayers();
    std::vector<int> out;
    if (chosen.size() < 2) {
        if (!doc_.activeLayer()->mask) out.push_back(doc_.active());
    } else {
        for (int i : chosen)
            if (const img::Layer& l = doc_.layer(i); !l.mask && !l.background) out.push_back(i);
    }
    // Un seul calque tout verrouillé : aucun n'en reçoit
    if (std::ranges::any_of(out, [this](int i) { return (doc_.layer(i).allLocks() & img::LockAll) != 0; })) return {};
    return out;
}

bool Session::addMask(MaskKind kind)
{
    std::vector<int> targets = maskTargets();
    if (kind == MaskKind::FromTransparency) { // la transparence d'un seul calque
        if (!doc_.hasActive() || hasMask() || doc_.activeLayer()->pixelsLocked()) return false;
        targets = {doc_.active()};
    }
    if (targets.empty()) return false;
    if ((kind == MaskKind::RevealSelection || kind == MaskKind::HideSelection) && !doc_.hasSelection()) return false;
    beforeTargetChange();
    const auto give = [&](const img::LayerMask& mask) {
        for (int i : targets) {
            unlockBackground(doc_.layer(i)); // l'arrière-plan n'a pas de masque : il devient « Calque 0 »
            doc_.layer(i).mask = mask;
        }
    };
    const uint64_t from = history_.stateId(history_.index());
    switch (kind) {
    case MaskKind::RevealAll: give(img::LayerMask(255)); break;
    case MaskKind::HideAll: give(img::LayerMask(0)); break;
    case MaskKind::RevealSelection:
    case MaskKind::HideSelection:
        if (!doc_.hasSelection()) return false;
        give(img::maskFromSelection(doc_.selection(), kind == MaskKind::RevealSelection));
        // Comme dans Photoshop, la sélection devient le masque : elle est retirée
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
        break;
    case MaskKind::FromTransparency:
        unlockBackground(*doc_.activeLayer());
        doc_.activeLayer()->mask = img::maskFromTransparency(*doc_.activeLayer());
        img::fillBehind(*doc_.activeLayer(), doc_.bounds(), {255, 255, 255, 255}); // sous le masque, tout est opaque (PhotoCraft #30516)
        break;
    }
    editingMask_ = true; // le nouveau masque devient la cible
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ajouter un masque de fusion"));
    keepStepView({.from = from, .before = std::nullopt, .mask = true});
    return true;
}

void Session::deleteMask()
{
    if (!hasMask() || maskLocked()) return;
    beforeTargetChange();
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask) return;
    const auto anchor = img::patternAnchor(*layer, doc_.bounds());
    if (const int k = doc_.chosenMaskIndex(), n = layer->mask->count(); n > 1) {
        // Des masques composés : le masque choisi seul. Le suivant prend sa place, et devient le premier s'il le faut
        std::vector<img::LayerMask> all = layer->mask->take();
        all.erase(all.begin() + k);
        doc_.maskChoice = all[static_cast<size_t>(std::min(k, n - 2))].id;
        layer->mask->put(std::move(all));
    } else {
        layer->mask.reset();
        editingMask_ = false;
        doc_.maskView = 0;
    }
    img::keepPatternTiles(*layer, anchor, doc_.bounds());
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer le masque de fusion"));
}

int Session::deleteEmptyLayers()
{
    const int n = img::deleteEmptyLayers(doc_);
    if (n == 0) return 0;
    editingMask_ = editingMask_ && hasMask();
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer tous les calques vides"));
    return n;
}

int Session::flattenAllMasks()
{
    const int n = img::flattenAllMasks(doc_);
    if (n == 0) return 0;
    editingMask_ = editingMask_ && hasMask();
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Aplatir tous les masques"));
    return n;
}

// Copier des pixels sélectionnés demande un calque sans Tout verrouiller à lui ; le verrou d'un groupe parent ne compte pas
// (PhotoCraft #30556)
bool Session::viaLocked(bool cut) const
{
    const img::Layer* layer = doc_.activeLayer();
    return !cut && doc_.hasSelection() && layer && (layer->locks & img::LockAll);
}

bool Session::layerVia(bool cut, img::Rgba8 background, bool pixels, const ViaLook& look)
{
    const QString label = makeLayerVia(cut, background, pixels, look);
    if (label.isEmpty()) return false;
    commit(label);
    return true;
}

QString Session::makeLayerVia(bool cut, img::Rgba8 background, bool pixels, const ViaLook& look)
{
    const auto dress = [&look](img::Layer& l) {
        if (!look.name.isEmpty()) l.name = look.name.toStdString();
        if (look.opacity >= 0) l.opacity = static_cast<uint8_t>(qRound(std::min(look.opacity, 100.) * 2.55));
        if (look.blend >= 0) l.blend = static_cast<img::BlendMode>(look.blend);
        if (look.color >= 0) l.color = static_cast<uint8_t>(look.color);
    };
    img::Layer* layer = doc_.activeLayer();
    if (!layer || (cut && doc_.selectedLayers().size() > 1)) return {}; // Couper ne prend qu'un calque (PhotoCraft #30560)
    const bool wholeShape = doc_.hasSelection() && !cut && !pixels && layer->shape && doc_.selectedLayers().size() == 1;
    // Plusieurs calques, ou un groupe, se dupliquent : l'état porte ce nom (PhotoCraft #30551)
    const bool several = doc_.selectedLayers().size() > 1, group = layer->group && !layer->artboard && !layer->frame;
    const QString label = cut ? tr("Calque par Couper") : wholeShape ? tr("Calque de forme par Copier") : several || group ? tr("Dupliquer le calque") : tr("Calque par Copier");
    if ((!doc_.hasSelection() || wholeShape) && !cut) {
        if (!doc_.duplicateSelected(copySuffix())) return {};
        for (const int i : doc_.selectedLayers()) doc_.layer(i).locks = 0; // la copie n'est pas verrouillée (PhotoCraft)
        dress(*doc_.activeLayer());
        emit layersChanged();
        emit pixelsChanged(docRect());
        return label;
    }
    std::optional<img::Layer> drawn; // une forme n'a pas de pixels à elle : ceux qu'elle montre
    if (layer->shape && !cut) {
        drawn = *layer;
        if (drawn->fill) img::rasterizeFill(*drawn, doc_.bounds());
        img::rasterizeShapeStroke(*drawn, doc_.bounds());
        layer = &*drawn;
    }
    if (!layer->hasPixels() || (cut && layer->pixelsLocked()) || viaLocked(cut)) return {};
    const img::Mask sel = doc_.selection();
    const img::Rect area = (sel.empty() ? layer->bounds() : sel.bounds()).intersected(doc_.bounds());
    if (area.empty()) return {};
    std::vector<uint8_t> px(static_cast<size_t>(area.w) * area.h * 4);
    layer->pixels.readRect(area.translated(-layer->x, -layer->y), px.data(), area.w * 4);
    if (!sel.empty()) img::maskPixels(px.data(), area, area.w * 4, sel);
    bool any = false;
    for (size_t i = 3; i < px.size() && !any; i += 4) any = px[i] > 0;
    if (!any) return {};
    img::Plane exact;
    if (layer->pixels.color()) exact = img::selectedPixels(*layer, sel, area, false);
    if (cut) {
        if (layer->transparencyLocked()) {
            img::FillOptions keep;
            keep.preserveTransparency = true;
            img::fillColor(*layer, doc_.bounds(), background, sel, keep);
        } else {
            img::clearPixels(*layer, doc_.bounds(), sel, true);
        }
    }
    // L'aspect du calque d'origine : opacité et mode ; ses effets par Copier seulement (PhotoCraft #30544). Sans
    // sélection, Couper fait toujours un calque ordinaire
    const uint8_t opacity = sel.empty() ? 255 : layer->opacity;
    const img::BlendMode blend = sel.empty() ? img::BlendMode::Normal : layer->blend;
    const auto style = cut ? nullptr : layer->style;
    const int at = doc_.addLayer(tr("Calque %1").arg(++layerCounter_).toStdString());
    img::Layer& l = doc_.layer(at);
    l.opacity = opacity;
    l.blend = blend;
    l.style = style;
    dress(l);
    if (exact.pixels.color()) l.pixels = std::move(exact.pixels);
    else l.pixels.writeRect(area, px.data(), area.w * 4);
    if (!sel.empty()) {
        lastSelection_ = sel;
        doc_.clearSelection();
        emit selectionChanged();
    }
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(toQRect(area));
    return label;
}

bool Session::canApplyMask() const
{
    const img::Layer* layer = doc_.activeLayer();
    if (!layer || !img::canApplyLayerMask(*layer)) return false;
    img::Layer bare = *layer;
    if (bare.locks == img::LockPixels) bare.locks = 0;
    return !bare.pixelsLocked();
}

bool Session::canApplyVectorMask() const
{
    const img::Layer* layer = doc_.activeLayer();
    return layer && doc_.selectedLayers().size() <= 1 && img::canApplyVectorMask(*layer) && !layer->pixelsLocked();
}

void Session::applyVectorMask()
{
    if (!canApplyVectorMask()) return;
    if (editingVectorMask()) setEditingVectorMask(false);
    if (doc_.activePath == kLayerPath) doc_.activePath = -1;
    img::applyVectorMask(*doc_.activeLayer());
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Appliquer le masque vectoriel"));
}

void Session::applyMask()
{
    img::Layer* layer = doc_.activeLayer();
    // Le seul verrou des pixels du calque n'empêche pas d'appliquer son masque (PhotoCraft #30524) ; Tout verrouiller et
    // les verrous d'un groupe, si
    if (!layer || !canApplyMask()) return;
    // Désactivé, un masque coupe quand même (PhotoCraft #30521)
    if (layer->mask && !layer->mask->shown()) layer->mask->each([](img::LayerMask& m) { m.enabled = true; });
    img::applyLayerMask(*layer, doc_.bounds());
    editingMask_ = false;
    doc_.maskView = 0;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Appliquer le masque de fusion"));
}

img::Layer* Session::layerOrActive(int i)
{
    return i < 0 ? doc_.activeLayer() : i < doc_.layerCount() ? &doc_.layer(i) : nullptr;
}

img::LayerMask* Session::maskAt(img::Layer* layer, int k)
{
    if (!layer || !layer->mask) return nullptr;
    if (k < 0) k = layer == doc_.activeLayer() ? doc_.chosenMaskIndex() : 0;
    return k < layer->mask->count() ? &layer->mask->at(k) : nullptr;
}

void Session::setMaskEnabled(bool on, int at, int k)
{
    img::Layer* layer = layerOrActive(at);
    img::LayerMask* mask = maskAt(layer, k);
    if (!mask || mask->enabled == on) return;
    const auto anchor = img::patternAnchor(*layer, doc_.bounds());
    mask->enabled = on;
    img::keepPatternTiles(*layer, anchor, doc_.bounds());
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(on ? tr("Activer le masque de fusion") : tr("Désactiver le masque de fusion"));
}

void Session::resetMask()
{
    // Barre des tâches du masque › Réinitialiser le masque de fusion (PhotoCraft) : tout blanc, ses réglages gardés
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask || maskLocked()) return;
    replacePixels(doc_.chosenMask(), img::LayerMask(255));
    doc_.chosenMask()->inverted = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Réinitialiser le masque de fusion"));
}

bool Session::setMaskProperties(float density, float feather, bool validate)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask || (layer->allLocks() & img::LockAll)) return false; // Tout verrouiller (PhotoCraft)
    density = std::clamp(density, 0.f, 1.f);
    feather = std::clamp(feather, 0.f, 1000.f);
    img::LayerMask& mask = *doc_.chosenMask();
    const bool changed = mask.density != density || mask.feather != feather;
    if (changed) {
        mask.density = density;
        mask.feather = feather;
        maskEditPending_ = true;
        vectorMaskEdit_ = false;
        emit pixelsChanged(docRect());
    }
    if (validate) commitMaskEdit();
    return changed;
}

bool Session::setVectorMaskProperties(float density, float feather, bool validate)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->vmask || (layer->allLocks() & img::LockAll)) return false;
    density = std::clamp(density, 0.f, 1.f);
    feather = std::clamp(feather, 0.f, 1000.f);
    const bool changed = layer->vmask->density != density || layer->vmask->feather != feather;
    if (changed) {
        vectorDensityEdit_ |= layer->vmask->density != density;
        vectorFeatherEdit_ |= layer->vmask->feather != feather;
        layer->vmask->density = density;
        layer->vmask->feather = feather;
        maskEditPending_ = true;
        vectorMaskEdit_ = true;
        emit pixelsChanged(docRect());
    }
    if (validate) commitMaskEdit();
    return changed;
}

bool Session::commitMaskEdit()
{
    if (!maskEditPending_) return false;
    maskEditPending_ = false;
    emit layersChanged();
    // Libellés de PhotoCraft (« Edit Layer Mask », « Edit Vector Mask ») ; celui d'un masque vectoriel ou d'une forme nomme
    // la propriété changée (PhotoCraft #31389, #31396)
    const bool density = std::exchange(vectorDensityEdit_, false), feather = std::exchange(vectorFeatherEdit_, false);
    commit(!vectorMaskEdit_    ? tr("Modifier le masque de fusion")
           : density && !feather ? tr("Modification de la densité du masque vectoriel")
           : feather && !density ? tr("Modification du contour progressif du masque vectoriel")
                                 : tr("Modifier le masque vectoriel"));
    return true;
}

void Session::setMaskLinked(bool on, int at, int k)
{
    img::LayerMask* mask = maskAt(layerOrActive(at), k);
    if (!mask || mask->linked == on) return;
    mask->linked = on;
    emit layersChanged();
    commit(on ? tr("Lier le masque de fusion") : tr("Délier le masque de fusion"));
}

QString Session::dynamicMaskName(img::DynamicMask::Kind kind)
{
    switch (kind) {
    case img::DynamicMask::Kind::Luminosity: return tr("Luminosité");
    case img::DynamicMask::Kind::Hue: return tr("Plage de teintes");
    case img::DynamicMask::Kind::Band: return tr("Bande de fréquences");
    }
    return {};
}

const char* Session::dynamicMaskIcon(img::DynamicMask::Kind kind)
{
    switch (kind) {
    case img::DynamicMask::Kind::Luminosity: return "sun";
    case img::DynamicMask::Kind::Hue: return "palette";
    case img::DynamicMask::Kind::Band: return "sliders-horizontal";
    }
    return "square";
}

QString Session::maskName(const img::LayerMask& mask, int k)
{
    if (mask.name.empty() && mask.dynamic) return dynamicMaskName(mask.dynamic->kind);
    return mask.name.empty() ? tr("Masque %1").arg(k + 1) : QString::fromStdString(mask.name);
}

QString Session::maskOpName(img::MaskOp op)
{
    switch (op) {
    case img::MaskOp::Add: return tr("Ajouter");
    case img::MaskOp::Subtract: return tr("Soustraire");
    case img::MaskOp::Intersect: return tr("Croiser");
    case img::MaskOp::Exclude: return tr("Exclure");
    }
    return {};
}

const char* Session::maskOpIcon(img::MaskOp op)
{
    switch (op) {
    case img::MaskOp::Add: return "square-plus";
    case img::MaskOp::Subtract: return "square-minus";
    case img::MaskOp::Intersect: return "squares-intersect";
    case img::MaskOp::Exclude: return "squares-exclude";
    }
    return "square";
}

void Session::chooseMask(int k)
{
    const img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->mask || k < 0 || k >= layer->mask->count()) return;
    if (k != doc_.chosenMaskIndex()) {
        beforeTargetChange();
        doc_.maskChoice = layer->mask->at(k).id;
        if (doc_.maskView) emit pixelsChanged(docRect()); // la vue montre le masque choisi
        if (editingMask()) emit layersChanged();
    }
    setEditingMask(true);
}

bool Session::canAddExtraMask() const
{
    return hasMask() && !maskLocked() && doc_.selectedLayers().size() < 2 && doc_.activeLayer()->mask->count() < img::LayerMask::kMaxCount;
}

bool Session::addExtraMask()
{
    if (!canAddExtraMask()) return false;
    beforeTargetChange();
    img::Layer& layer = *doc_.activeLayer();
    const auto anchor = img::patternAnchor(layer, doc_.bounds());
    img::LayerMask made(255);
    if (doc_.hasSelection()) {
        // Comme pour le premier masque, la sélection devient le masque : elle est retirée
        made = img::maskFromSelection(doc_.selection(), true);
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    doc_.maskChoice = made.id;
    layer.mask->more.push_back(std::move(made));
    img::keepPatternTiles(layer, anchor, doc_.bounds());
    editingMask_ = true;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ajouter un masque de plus"));
    return true;
}

bool Session::canAddDynamicMask(img::DynamicMask::Kind kind) const
{
    if (!doc_.hasActive() || doc_.selectedLayers().size() > 1 || maskLocked() || inQuickMask() || (hasMask() && !canAddExtraMask())) return false;
    img::DynamicMask d;
    d.kind = kind;
    d.source = img::showsOwnImage(*doc_.activeLayer()) ? img::DynamicMask::Source::Own : img::DynamicMask::Source::Below;
    return img::dynamicMaskRefusal(doc_, doc_.active(), d).empty();
}

bool Session::addDynamicMask(img::DynamicMask::Kind kind)
{
    if (!canAddDynamicMask(kind)) return false;
    beforeTargetChange();
    img::Layer& layer = *doc_.activeLayer();
    const auto anchor = img::patternAnchor(layer, doc_.bounds());
    img::DynamicMask d;
    d.kind = kind;
    const bool own = img::showsOwnImage(layer);
    d.source = own ? img::DynamicMask::Source::Own : img::DynamicMask::Source::Below;
    img::LayerMask made(0);
    made.linked = own; // ce qu'il lit dessous ne bouge pas avec le calque
    img::setDynamicMask(made, d);
    unlockBackground(layer); // l'arrière-plan n'a pas de masque : il devient « Calque 0 »
    doc_.maskChoice = made.id;
    if (layer.mask) layer.mask->more.push_back(std::move(made));
    else layer.mask = std::move(made);
    img::refreshDynamicMasks(doc_);
    img::keepPatternTiles(layer, anchor, doc_.bounds());
    editingMask_ = true;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Masque dynamique : %1").arg(dynamicMaskName(kind)));
    return true;
}

QString Session::setDynamicMask(const img::DynamicMask& d, bool validate)
{
    img::Layer* layer = doc_.activeLayer();
    if (!hasMask() || !doc_.chosenMask()->dynamic || maskLocked()) return {};
    img::LayerMask& mask = *doc_.chosenMask();
    if (!mask.dynamic->sameSettings(d)) {
        if (const std::string why = img::dynamicMaskRefusal(doc_, doc_.active(), d); !why.empty()) return QString::fromStdString(why);
        const auto anchor = img::patternAnchor(*layer, doc_.bounds());
        if (d.source != mask.dynamic->source) mask.linked = d.source == img::DynamicMask::Source::Own;
        img::setDynamicMask(mask, d);
        const img::Rect r = img::refreshDynamicMasks(doc_);
        img::keepPatternTiles(*layer, anchor, doc_.bounds());
        maskEditPending_ = true;
        vectorMaskEdit_ = false;
        if (!r.empty()) emit pixelsChanged(toQRect(r));
    }
    if (validate) commitMaskEdit();
    return {};
}

bool Session::paintDynamicMask()
{
    if (!hasMask() || !doc_.chosenMask()->dynamic || maskLocked()) return false;
    finishLate(); // ses valeurs d'aujourd'hui
    return changeMasks([](img::LayerMask& list, int k) { img::paintedMask(list.at(k)); }, tr("Convertir en masque peint"));
}

bool Session::editingDynamicMask() const { return editingMask() && !editingFilterMask() && doc_.chosenMask()->dynamic != nullptr; }

bool Session::changeMasks(const std::function<void(img::LayerMask&, int)>& change, const QString& label)
{
    if (!hasMask() || maskLocked()) return false;
    beforeTargetChange();
    img::Layer& layer = *doc_.activeLayer();
    const auto anchor = img::patternAnchor(layer, doc_.bounds());
    const int k = doc_.chosenMaskIndex();
    doc_.maskChoice = layer.mask->at(k).id; // le même masque reste choisi quand l'ordre change
    change(*layer.mask, k);
    img::keepPatternTiles(layer, anchor, doc_.bounds());
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(label);
    return true;
}

bool Session::setMaskOp(img::MaskOp op)
{
    if (!hasMask() || doc_.chosenMask()->op == op) return false;
    return changeMasks([op](img::LayerMask& list, int k) { list.at(k).op = op; }, tr("Opération du masque de fusion"));
}

bool Session::setMaskInverted(bool on)
{
    if (!hasMask() || doc_.chosenMask()->inverted == on) return false;
    return changeMasks([on](img::LayerMask& list, int k) { list.at(k).inverted = on; }, tr("Inverser le masque de fusion"));
}

bool Session::canMoveMask(int by) const
{
    if (!hasMask() || maskLocked() || by == 0) return false;
    const int to = doc_.chosenMaskIndex() + by;
    return to >= 0 && to < doc_.activeLayer()->mask->count();
}

bool Session::moveMask(int by)
{
    if (!canMoveMask(by)) return false;
    return changeMasks(
        [by](img::LayerMask& list, int k) {
            std::vector<img::LayerMask> all = list.take();
            img::LayerMask one = std::move(all[static_cast<size_t>(k)]);
            all.erase(all.begin() + k);
            all.insert(all.begin() + k + by, std::move(one));
            list.put(std::move(all));
        },
        tr("Ordre des masques de fusion"));
}

Session::MaskDrop Session::maskDrop(bool vector, int from, int to, bool copy) const
{
    if (from == to || from < 0 || to < 0 || from >= doc_.layerCount() || to >= doc_.layerCount() || floating_) return MaskDrop::Refused;
    const img::Layer &a = doc_.layer(from), &b = doc_.layer(to);
    if (b.background || (b.allLocks() & img::LockAll)) return MaskDrop::Refused;
    if (!vector) {
        if (!a.mask || (!copy && (a.allLocks() & img::LockAll))) return MaskDrop::Refused;
        return b.mask ? MaskDrop::Replaces : MaskDrop::Free;
    }
    if (!a.vmask || a.shape || (a.allLocks() & img::LockAll) || b.frame) return MaskDrop::Refused;
    if (b.shape) return b.pixelsLocked() ? MaskDrop::Refused : MaskDrop::ShapePath;
    return b.vmask ? MaskDrop::Replaces : MaskDrop::Free;
}

bool Session::dropMask(bool vector, int from, int to, bool copy)
{
    if (maskDrop(vector, from, to, copy) == MaskDrop::Refused) return false;
    beforeTargetChange();
    img::Layer &a = doc_.layer(from), &b = doc_.layer(to);
    if (vector) {
        img::VectorMask mask = *a.vmask;
        if (b.shape && b.vmask) { // la forme ne prend que le tracé : elle n'est plus dynamique
            b.vmask->path = std::move(mask.path);
            b.vmask->live.reset();
            b.vmask->liveStamp = {};
        } else b.vmask = std::move(mask);
        if (!copy) {
            a.vmask.reset();
            if (vectorMaskTarget_ == a.uid) vectorMaskTarget_ = 0;
        }
    } else {
        img::LayerMask mask = *a.mask;
        if (copy) // des masques à part, que rien ne confond avec ceux du premier calque
            for (int k = 0; k < mask.count(); ++k) mask.at(k).id = img::newMaskId();
        b.mask = std::move(mask);
        if (!copy) {
            a.mask.reset();
            if (from == doc_.activeOrNone()) editingMask_ = false;
        }
    }
    emit layersChanged();
    if (vector) emit pathsChanged();
    emit pixelsChanged(docRect());
    commit(vector ? tr("Ajouter un masque vectoriel") : tr("Ajouter un masque de fusion"));
    return true;
}

bool Session::renameMask(const QString& name)
{
    const std::string to = name.trimmed().left(255).toStdString();
    if (!hasMask() || doc_.chosenMask()->name == to) return false;
    return changeMasks([&to](img::LayerMask& list, int k) { list.at(k).name = to; }, tr("Renommer le masque de fusion"));
}

void Session::selectFromLayer(int i, bool fromMask, img::Mask::Op op, int mask)
{
    if (i < 0 || i >= doc_.layerCount()) return;
    const img::Layer& l = doc_.layer(i);
    if (!fromMask && l.group && !l.artboard) return; // un dossier n'a pas de transparence à charger (#17050)
    const bool result = fromMask && mask == kAllMasks && l.mask;
    const img::LayerMask* from = !fromMask || result ? nullptr : maskAt(&doc_.layer(i), mask);
    if (fromMask && !from && !result) return;
    img::Mask m = result ? img::selectionFromMask(img::mergedMask(*l.mask, doc_.bounds()), doc_.width(), doc_.height())
                  : from ? img::selectionFromMask(*from, doc_.width(), doc_.height())
                         : layerTransparency(doc_, l);
    applyLoadedSelection(std::move(m), op, tr("Récupérer la sélection"));
}

void Session::selectFromVectorMask(int i, img::Mask::Op op)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).vmask) return;
    img::VectorMask shape = *doc_.layer(i).vmask;
    shape.enabled = true;
    shape.density = 1;
    shape.feather = 0;
    const std::vector<uint8_t> v = img::vectorMaskCoverage(shape, doc_.bounds(), doc_.bounds());
    img::Mask m = img::Mask::fromBytes(doc_.width(), doc_.height(), v.data(), doc_.width());
    // Un masque sans tracé, même « Tout masquer », sélectionne toute la zone de travail ; combiné à une sélection, il garde
    // ses valeurs (PhotoCraft #31394)
    if (shape.path.empty() && (op == img::Mask::Op::Replace || !doc_.hasSelection()))
        m = img::Mask::rect(doc_.width(), doc_.height(), doc_.bounds());
    applyLoadedSelection(std::move(m), op, tr("Modification de la sélection"));
}

// ---------------------------------------------------------------- verrous

bool Session::canAdjust(bool layerCopy) const
{
    const img::Layer* layer = doc_.activeLayer();
    if (layerCopy) return layer && layer->hasPixels() && !layer->text && !layer->smart && !grayTarget() && allColorsTargeted() && !targetLocked();
    // Toutes les encres ensemble : seulement les filtres qui les prennent (PhotoCraft #27246)
    if (allInks()) return inkFilter_ || inkPass_;
    if (alphaTarget() >= 0) return true;
    // Un objet dynamique n'est pas modifiable directement : seul son masque l'est
    if (layer && layer->smart && !grayTarget()) return capturing_ || (smartFilterPending() && smartFilterTarget());
    // Un calque de texte non plus : le menu Filtre propose de le pixelliser, les réglages sont grisés
    if (layer && layer->text && !grayTarget()) return false;
    return layer && (grayTarget() || (!layer->group && layer->hasPixels())) && !targetLocked();
}

bool Session::canSeparateFrequencies() const
{
    return !grayTarget() && allColorsTargeted() && !isTransforming() && img::canSeparateFrequencies(doc_);
}

bool Session::canAdjustHidden(bool onMask) const
{
    if (!canAdjust()) return false;
    if (editingMask() && !editingFilterMask()) return onMask;
    return grayTarget() || doc_.activeLayer()->visible;
}

int Session::newAdjustmentLayer(const img::Adjustment& adj, const QString& name, const QString& kindName, img::BlendMode mode, int opacityPercent,
                                bool commitNow, bool byPath)
{
    img::Adjustment made = adj;
    img::assignGrainSeed(made);
    // Une couche alpha ciblée laisse la place au masque du nouveau calque, et l'image revient ; annuler la rend. Le mode Masque
    // et un ton direct restent la cible (PhotoCraft #28270)
    const uint64_t from = history_.stateId(history_.index());
    const ChannelView before = channelView();
    const int alpha = alphaTarget();
    const bool leaves = alpha >= 0 && !inQuickMask() && !doc_.channels[static_cast<size_t>(alpha)].spot;
    if (leaves) {
        if (std::ranges::none_of(doc_.colorShown, std::identity{})) doc_.channels[static_cast<size_t>(alpha)].visible = false;
        doc_.colorShown.fill(true);
        targetColors();
    }
    const int at = newContentLayer([&made](img::Layer& l) { l.adjustment = std::make_shared<const img::Adjustment>(made); }, name, kindName, mode,
                                   opacityPercent, commitNow, byPath);
    if (leaves && commitNow) keepStepView({.from = from, .before = before, .after = channelView()});
    return at;
}

int Session::newAdjustmentBrushLayer(const img::Adjustment& adj, const QString& name, const QString& kindName, bool commitNow)
{
    const bool selected = doc_.hasSelection();
    const int at = newAdjustmentLayer(adj, name, kindName, img::BlendMode::Normal, 100, false);
    if (!selected) {
        doc_.layer(at).mask = img::LayerMask(0); // rien n'est révélé avant le trait
        emit pixelsChanged(docRect());
    }
    if (commitNow) commit(tr("Nouveau calque %1").arg(kindName));
    return at;
}

bool Session::adjustmentBrushObject(std::optional<QPointF> point, QRect rect, const img::Adjustment& adj, const QString& name, bool intoActive,
                                    bool subtract, const img::QuickRegion* region)
{
    const int w = doc_.width(), h = doc_.height();
    std::optional<img::QuickRegion> found;
    if (!region) {
        found = point ? img::chooseObjectAt(smartSampler(doc_, true), w, h, static_cast<float>(point->x()), static_cast<float>(point->y()))
                      : img::objectSelect(smartSampler(doc_, true), w, h, toRect(rect.intersected(docRect())));
        if (found) region = &*found;
    }
    if (!region) {
        commit(tr("Pinceau de réglage"));
        return false;
    }
    int at = doc_.active();
    if (!intoActive) {
        // Au-dessus du calque actif ; la sélection reste où elle est
        at = doc_.addLayer(name.toStdString());
        img::Layer& l = doc_.layer(at);
        img::Adjustment made = adj;
        img::assignGrainSeed(made);
        l.adjustment = std::make_shared<const img::Adjustment>(made);
        l.mask = img::LayerMask(0);
        editingMask_ = true;
    }
    img::LayerMask& m = *maskAt(&doc_.layer(at), -1);
    const img::Rect b = region->bounds.intersected(doc_.bounds());
    std::vector<uint8_t> px(static_cast<size_t>(b.w) * b.h * 4);
    const img::Rect local = b.translated(-m.x, -m.y);
    m.pixels.readRect(local, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    const uint8_t v = subtract ? 0 : 255;
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < b.w; ++x) {
            const int rx = b.x + x - region->bounds.x, ry = b.y + y - region->bounds.y;
            if (region->coverage[static_cast<size_t>(ry) * region->bounds.w + rx] < 128) continue; // bord net, comme Photoshop
            uint8_t* p = &px[(static_cast<size_t>(y) * b.w + x) * 4];
            p[0] = p[1] = p[2] = v;
            p[3] = 255;
        }
    m.pixels.writeRect(local, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    emit layersChanged();
    emit pixelsChanged(QRect(b.x, b.y, b.w, b.h));
    commit(intoActive ? tr("Pinceau de réglage") : tr("Nouveau calque de réglage"));
    return true;
}

int Session::makeArtboard(const QRect& r, const QString& name, img::Artboard board)
{
    const QSize before = docRect().size();
    board.color = keptColor(board.color);
    const int b = img::makeArtboard(doc_, toRect(r), board, name.toStdString(), true);
    readSamplers(); // ils ont suivi l'image
    const int shown = doc_.active();
    editingMask_ = false;
    geometryChanged(before, tr("Nouveau plan de travail"));
    return b == shown ? b : shown;
}

img::AutoAlignResult Session::autoAlign(const img::AutoAlignOptions& options)
{
    const QSize before = docRect().size();
    const img::AutoAlignResult r = img::autoAlignLayers(doc_, options, tr("Calque 0").toStdString());
    if (!r.ok()) return r;
    if (r.dx || r.dy) mapSamplers([&](QPoint p) { return p + QPoint(r.dx, r.dy); });
    geometryChanged(before, tr("Alignement automatique des calques"), true);
    return r;
}

bool Session::autoBlend(const img::AutoBlendOptions& options, bool fill, QString& error)
{
    const std::vector<int> entries = img::blendSources(doc_).entries;
    if (fill && std::ranges::none_of(entries, [&](int i) { return doc_.layer(i).visible; })) {
        error = tr("Les calques sélectionnés sont tous masqués.");
        return false;
    }
    const std::string top = entries.empty() ? std::string() : doc_.layer(entries.back()).name;
    finishLate();
    finishHistory();
    // Le remplissage qui échoue rend tout : le document, les étapes et la sélection (PhotoCraft #21279)
    struct Before {
        img::Document doc;
        img::History history;
        img::Mask lastSelection;
        bool modified, mask, undoOrRedo, fresh, fade;
    };
    std::optional<Before> before;
    if (fill) before = Before{doc_, history_, lastSelection_, modified_, editingMask_, undoOrRedoLast_, fresh_, fadeBlocked_};
    using Error = img::AutoBlendResult::Error;
    switch (img::autoBlendLayers(doc_, options, tr("Calque 0").toStdString(), tr("Fusionné").toStdString()).error) {
    case Error::None: break;
    case Error::Unavailable: error = tr("La fusion automatique demande au moins deux calques de pixels, sans texte ni objet dynamique."); return false;
    case Error::Empty: error = tr("Les calques sélectionnés sont vides."); return false;
    case Error::TooLarge: error = tr("Les calques sont trop grands pour être fusionnés."); return false;
    }
    editingMask_ = false;
    const auto show = [this](const QString& label) {
        emit layersChanged();
        emit pixelsChanged(docRect());
        commit(label);
    };
    show(tr("Fusion automatique des calques"));
    if (!fill) return true;
    const int at = img::stampEntries(doc_, entries, tr("%1 (fusionné)").arg(QString::fromStdString(top)).toStdString());
    if (at < 0) return true;
    doc_.setActive(at);
    show(tr("Estampiller les calques"));
    commit(tr("Rogner")); // la zone de travail ne change pas, mais l'état est là (PhotoCraft)
    img::Mask empty = img::selectionFromLayer(doc_.layer(at), doc_.width(), doc_.height());
    empty.invert();
    if (empty.empty()) return true;
    setSelection(std::move(empty), tr("Récupérer la sélection"));
    const img::Layer& stamped = doc_.layer(at);
    error = stamped.pixelsLocked() ? tr("Impossible de remplir les zones transparentes : le calque « %1 » est verrouillé.").arg(QString::fromStdString(stamped.name))
                                   : tr("Impossible de remplir les zones transparentes des calques fusionnés.");
    const QScopedValueRollback here(later_, false); // la suite dépend du résultat
    if (contentAwareFill(img::BlendMode::Normal, 1.0f, false, tr("Remplir"))) {
        error.clear();
        return true;
    }
    doc_ = std::move(before->doc);
    history_ = std::move(before->history);
    editingMask_ = before->mask;
    lastSelection_ = std::move(before->lastSelection);
    afterRestore(docRect().size());
    undoOrRedoLast_ = before->undoOrRedo;
    fresh_ = before->fresh;
    fadeBlocked_ = before->fade;
    setModified(before->modified);
    return false;
}

void Session::stagePlacement(img::Layer layer, bool deselect, const QString& label, uint64_t artboard)
{
    finishLate();
    placement_.emplace(Placement{doc_, label, editingMask_});
    int board = -1;
    for (int i = 0; artboard && i < doc_.layerCount(); ++i)
        if (doc_.layer(i).uid == artboard && doc_.layer(i).artboard) board = i;
    if (board >= 0 && (doc_.activeOrNone() == board || img::artboardOf(doc_, doc_.activeOrNone()) != board)) {
        constexpr int kLocks = img::LockTransparency | img::LockPixels | img::LockPosition | img::LockAll;
        int into = doc_.layer(board).locks & kLocks ? -1 : board;
        int above = board;
        if (into < 0) {
            // Un plan verrouillé ne prend rien : le calque va au-dessus, ou dans le plan plus haut qui couvre sa place
            // et le cacherait (PhotoCraft #22485)
            const img::Rect r = img::contentBounds(layer);
            const int x = static_cast<int>(std::floor((r.x + r.right()) / 2.0)), y = static_cast<int>(std::floor((r.y + r.bottom()) / 2.0));
            for (int i = doc_.layerCount() - 1; i > board && above == board; --i)
                if (const img::Layer& l = doc_.layer(i); l.artboard && l.visible && l.artboard->rect.contains(x, y)) {
                    above = i;
                    if (!(l.locks & (kLocks | img::LockAutoNest))) into = i;
                }
        }
        layer.depth = 0;
        layer.clipped = false;
        if (into < 0) {
            for (int k = above + 1; k < doc_.layerCount(); ++k)
                if (doc_.depth(k) == 0) {
                    if (!doc_.layer(k).clipped) break;
                    above = k; // au-dessus de ce qui est écrêté au plan
                }
            doc_.setActive(above);
        }
        doc_.insertLayers({std::move(layer)}, into);
    } else {
        // Un groupe ouvert actif garde son contenu : l'image se pose juste au-dessus de lui (PhotoCraft #14108)
        const int open = doc_.activeOrNone();
        const bool above = open >= 0 && doc_.isGroup(open) && doc_.layer(open).expanded && !doc_.layer(open).frame &&
                           std::ranges::none_of(doc_.layers(), [](const img::Layer& l) { return l.artboard.has_value(); });
        const int i = doc_.addLayer(layer.name, {}, above ? img::Document::Above : img::Document::Edited);
        layer.depth = doc_.layer(i).depth;
        doc_.layer(i) = std::move(layer);
        img::settleContent(doc_, i); // hors du plan de travail du calque actif (PhotoCraft #22471)
        doc_.setActive(i);
    }
    if (deselect) doc_.clearSelection();
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit selectionChanged();
}

bool Session::stageCopy(bool whole)
{
    finishLate();
    if (placement_ || !duplicateRefusal().isEmpty()) return false;
    const bool via = !whole && doc_.hasSelection();
    Placement staged{doc_, tr("Dupliquer le calque"), editingMask_, via ? StagedCopy::Via : StagedCopy::Duplicate, layerCounter_};
    if (via) {
        staged.label = makeLayerVia(false, {}, false, ViaLook());
        if (staged.label.isEmpty()) return false;
    } else if (!duplicateForMove()) return false;
    placement_.emplace(std::move(staged));
    return true;
}

void Session::finishPlacement(bool keep)
{
    if (!placement_) return; // une transformation non identique a déjà validé le placement
    if (keep) {
        commit(placement_->label);
        return;
    }
    doc_ = std::move(placement_->before);
    editingMask_ = placement_->editingMask;
    if (placement_->copy != StagedCopy::None) layerCounter_ = placement_->counter;
    placement_.reset();
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit selectionChanged();
}

bool Session::editLayers(const std::function<bool(img::Document&)>& edit, const QString& label, bool whole)
{
    const QSize before = docRect().size();
    if (!edit(doc_)) return false;
    readSamplers(); // un canevas agrandi pour un plan de travail les a décalés avec l'image
    editingMask_ = false;
    geometryChanged(before, label, whole);
    return true;
}

std::vector<int> Session::selectedArtboards() const
{
    std::vector<int> boards;
    for (const int i : doc_.selectedLayers()) {
        const int b = img::artboardOf(doc_, i);
        // Les calques d'un même plan sont consécutifs dans la pile.
        if (b >= 0 && (boards.empty() || boards.back() != b)) boards.push_back(b);
    }
    return boards;
}

void Session::setArtboardBackground(const img::Artboard& board, int only)
{
    if (only >= doc_.layerCount() || (only >= 0 && !doc_.layer(only).artboard)) return;
    int changed = 0;
    for (const int i : only < 0 ? selectedArtboards() : std::vector<int>{only}) {
        auto& current = *doc_.layer(i).artboard;
        const bool custom = board.background == img::Artboard::Background::Custom;
        // La pastille ne montre que le RVB. Garder l'alpha importé si cette couleur est déjà la bonne.
        const img::ToolColor color = keptColor(board.color);
        if (current.background == board.background && (!custom || (current.color.r == color.r &&
            current.color.g == color.g && current.color.b == color.b && current.color.light == color.light))) continue;
        current.background = board.background;
        if (custom) current.color = color;
        ++changed;
    }
    if (!changed) return;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(changed == 1 ? tr("Modifier le plan de travail") : tr("Modifier les plans de travail"));
}

void Session::setArtboardRect(int i, const QRect& r, bool moveContents, const std::optional<std::string>& preset)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).artboard || r.isEmpty()) return;
    if (toRect(r) == doc_.layer(i).artboard->rect && (!preset || *preset == doc_.layer(i).artboard->preset)) return;
    const QRect canvas = docRect().united(r);
    if (canvas.width() > img::kMaxDocumentSide || canvas.height() > img::kMaxDocumentSide || doc_.layer(i).positionLocked()) return;
    const QSize before = docRect().size();
    if (moveContents) {
        const auto old = doc_.layer(i).artboard->rect;
        if (old.x != r.x() || old.y != r.y()) doc_.moveLayerBy(i, r.x() - old.x, r.y() - old.y);
    }
    doc_.layer(i).artboard->rect = toRect(r);
    if (preset) doc_.layer(i).artboard->preset = *preset;
    if (const auto [sx, sy] = img::fitCanvasToArtboards(doc_); sx || sy) mapSamplers([&](QPoint p) { return p + QPoint(sx, sy); });
    geometryChanged(before, tr("Modifier le plan de travail"));
}

// Chaque plan garde son coin en haut à gauche, et le côté qui n'est pas donné (PhotoCraft #33254)
void Session::setArtboardSizes(std::optional<int> width, std::optional<int> height)
{
    std::vector<std::pair<int, img::Rect>> sized;
    QRect canvas = docRect();
    for (const int i : selectedArtboards()) {
        img::Rect r = doc_.layer(i).artboard->rect;
        r.w = width.value_or(r.w);
        r.h = height.value_or(r.h);
        if (r.empty() || doc_.layer(i).positionLocked()) return; // tous ou aucun
        canvas = canvas.united(toQRect(r));
        if (r != doc_.layer(i).artboard->rect) sized.emplace_back(i, r);
    }
    if (sized.empty() || canvas.width() > img::kMaxDocumentSide || canvas.height() > img::kMaxDocumentSide) return;
    const QSize before = docRect().size();
    for (const auto& [i, r] : sized) {
        doc_.layer(i).artboard->rect = r;
        doc_.layer(i).artboard->preset.clear();
    }
    if (const auto [sx, sy] = img::fitCanvasToArtboards(doc_); sx || sy) mapSamplers([&](QPoint p) { return p + QPoint(sx, sy); });
    geometryChanged(before, sized.size() == 1 ? tr("Modifier le plan de travail") : tr("Modifier les plans de travail"));
}

void Session::copyMovedArtboard(QPoint moved)
{
    moveActiveLayerBy(-moved.x(), -moved.y());
    doc_.duplicateSelected(copySuffix()); // au-dessus de l'original, et active ; refusée : le plan est seulement déplacé
    moveActiveLayerBy(moved.x(), moved.y());
    emit layersChanged();
}

void Session::fitArtboards(const QString& label)
{
    const QSize before = docRect().size();
    if (const auto [sx, sy] = img::fitCanvasToArtboards(doc_); sx || sy) mapSamplers([&](QPoint p) { return p + QPoint(sx, sy); });
    geometryChanged(before, label, true);
}

Session::FrameTarget Session::frameTarget(int frame) const
{
    const int child = img::frameContent(doc_, frame);
    if (child >= 0) {
        if (doc_.activeOrNone() == child) return FrameTarget::Content;
        if (doc_.activeOrNone() == frame && frameBoth_ == doc_.layer(frame).uid) return FrameTarget::Both;
    }
    return FrameTarget::Frame;
}

void Session::selectFrame(int frame, FrameTarget target)
{
    if (isTransforming() || frame < 0 || frame >= doc_.layerCount() || !doc_.layer(frame).frame) return;
    const int child = img::frameContent(doc_, frame);
    if (child < 0) target = FrameTarget::Frame;
    const int i = target == FrameTarget::Content ? child : frame;
    const bool changed = frameTarget(frame) != target || doc_.selectedLayers().size() > 1;
    frameBoth_.reset();
    if (target == FrameTarget::Both) frameBoth_ = doc_.layer(frame).uid;
    if (doc_.activeOrNone() != i) setActiveLayer(i, false);
    else if (changed) {
        doc_.setActive(i);
        emit layersChanged();
    }
    setEditingMask(false);
}

QString Session::fitFrame(int frame, img::FrameFit how, img::Resample method)
{
    if (img::frameLocked(doc_, frame)) return tr("Le cadre est verrouillé.");
    if (const int c = img::frameContent(doc_, frame); how != img::FrameFit::FrameToContent && c >= 0 && doc_.layer(c).positionLocked()) return tr("Le cadre est verrouillé.");
    const QString labels[] = {tr("Remplir le cadre proportionnellement"), tr("Adapter le cadre au contenu"), tr("Centrer le contenu dans le cadre")};
    editLayers([&](img::Document& d) { return img::fitFrame(d, frame, how, method); }, labels[int(how)]);
    return {};
}

QString Session::setFrameRect(int frame, std::array<double, 4> r)
{
    if (img::frameLocked(doc_, frame)) return tr("Le cadre est verrouillé.");
    editLayers([&](img::Document& d) { return img::setFrameRect(d, frame, r); }, tr("Modifier le cadre"));
    return {};
}

int Session::makeFrame(const img::Path& outline, std::optional<img::ShapeStroke> stroke, const QString& name, int content)
{
    const int f = img::makeFrame(doc_, outline, std::move(stroke), name.toStdString(), content);
    editingMask_ = false;
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Nouveau cadre"));
    return f;
}

void Session::setMaskTint(bool on)
{
    if (doc_.maskTint == on) return;
    doc_.maskTint = on;
    emit pixelsChanged(docRect());
}

// Remplir derrière (barre des tâches de PhotoCraft, #19674) : un calque de remplissage Couleur unie juste sous le calque
// actif ; sous un calque écrêté, sous la base de son masque d'écrêtage, pour rester le fond de tout le groupe ; au-dessus
// de l'arrière-plan. Il devient le calque actif.
int Session::fillBehind(const std::array<float, 3>& rgb, const QString& name)
{
    int i = doc_.activeOrNone();
    if (i < 0 || i >= doc_.layerCount()) return -1;
    while (i > 0 && doc_.layer(i).clipped) --i;
    std::array<float, 3> color = rgb;
    if (!img::linearLight(doc_.color.format))
        for (float& v : color) v = std::clamp(v, 0.f, 1.f);
    img::Layer l;
    l.name = name.toStdString();
    l.fill = std::make_shared<const img::FillContent>(img::FillContent{.kind = img::FillContent::Kind::Solid, .color = color});
    l.depth = doc_.depth(i);
    std::vector<img::Layer> layers = doc_.layers();
    const int at = doc_.layer(i).background ? i + 1 : doc_.subtreeStart(i);
    for (img::Layer& k : layers) k.selected = false;
    layers.insert(layers.begin() + at, std::move(l));
    doc_.restore(std::move(layers), at);
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Remplissage uni d'arrière-plan"));
    return at;
}

int Session::newFillLayer(const img::FillContent& fill, const QString& name, const QString& kindName, img::BlendMode mode, int opacityPercent,
                          bool commitNow, bool byPath, bool reuse, bool edited)
{
    img::FillContent content = fill;
    img::toneFillGradient(content, doc_.color);
    return newContentLayer([&content](img::Layer& l) { l.fill = std::make_shared<const img::FillContent>(content); }, name, kindName, mode, opacityPercent,
                           commitNow, byPath, reuse, edited);
}

int Session::newFillBehind(const img::FillContent& fill, const QString& name)
{
    int at = doc_.activeOrNone();
    if (at < 0) return -1;
    beforeTargetChange();
    // Sous un calque écrêté, il entrerait dans le groupe d'écrêtage : il passe sous la base (PhotoCraft, layer.fillBehind)
    while (doc_.layer(at).clipped) {
        const int below = doc_.subtreeStart(at) - 1;
        if (below < 0 || doc_.parentOf(below) != doc_.parentOf(at)) break;
        at = below;
    }
    doc_.setActive(at);
    img::Layer l;
    l.name = name.toStdString();
    l.fill = std::make_shared<const img::FillContent>(fill);
    at = doc_.insertLayerBelow(std::move(l));
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    return at;
}

// La commande annule quand tous ceux qu'elle écrêterait le sont déjà
bool Session::clippingReleases() const
{
    std::vector<int> chosen = doc_.selectedBlocks();
    std::ranges::sort(chosen);
    if (chosen.size() < 2) return doc_.hasActive() && doc_.activeLayer()->clipped;
    return std::all_of(chosen.begin() + 1, chosen.end(), [this](int k) { return doc_.layer(k).clipped; });
}

// Les calques qu'écrête la commande : celui qui est choisi ou, de plusieurs, tous sauf le plus bas, qui leur sert de base (PhotoCraft #1248)
std::vector<int> Session::clipTargets() const
{
    std::vector<int> out = doc_.selectedBlocks();
    std::ranges::sort(out);
    if (out.size() > 1) out.erase(out.begin());
    else if (out.empty() && doc_.hasActive()) out = {doc_.active()};
    std::erase_if(out, [this](int k) { return !doc_.canClip(k); });
    return out;
}

bool Session::toggleClipping()
{
    const int i = doc_.activeOrNone();
    if (i < 0 || i >= doc_.layerCount()) return false;
    const bool release = clippingReleases();
    if (release) { // tous les calques choisis (PhotoCraft #1248)
        for (const int k : doc_.selectedLayers()) doc_.setClipped(k, false);
        doc_.setClipped(i, false);
    } else {
        const std::vector<int> clips = clipTargets();
        if (clips.empty()) return false;
        for (const int k : clips) doc_.setClipped(k, true);
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(release ? tr("Annuler le masque d'écrêtage") : tr("Créer un masque d'écrêtage"));
    return true;
}

// La ligne entre deux calques : écrêter garde le calque actif ; libérer prend i, avec ceux écrêtés au-dessus, et le rend actif
bool Session::toggleClippingAt(int i)
{
    if (i < 0 || i >= doc_.layerCount()) return false;
    const bool release = doc_.layer(i).clipped;
    if (!doc_.setClipped(i, !release)) return false;
    if (release) setActiveLayer(i);
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(release ? tr("Annuler le masque d'écrêtage") : tr("Créer un masque d'écrêtage"));
    return true;
}

namespace {
void rasterizeWhole(img::Layer& l, const img::Rect& bounds)
{
    l.text.reset(); // le texte n'est plus modifiable : ses pixels restent
    l.smart.reset(); // l'objet dynamique devient ses pixels
    if (l.fill) img::rasterizeFill(l, bounds);
    img::rasterizeShapeStroke(l, bounds); // le masque vectoriel aussi, puis le contour par-dessus, comme dans Photoshop (Pixelliser › Calque)
}

// Le fond devient des pixels, le masque vectoriel reste
void rasterizeFillOnly(img::Layer& l, const img::Rect& bounds)
{
    img::rasterizeFill(l, bounds);
    l.shape = false;
    l.stroke.reset();
}
} // namespace

bool Session::rasterizes(const img::Layer& l, RasterizeKind kind)
{
    switch (kind) {
    case RasterizeKind::Layer: return l.fill || l.vmask || l.text || l.smart;
    case RasterizeKind::Type: return bool(l.text);
    case RasterizeKind::Shape: return l.shape;
    case RasterizeKind::FillContent: return bool(l.fill);
    }
    return false;
}

bool Session::rasterizeSelected(RasterizeKind kind)
{
    bool any = false, plainFill = false;
    const img::Rect bounds = doc_.bounds();
    for (const int i : doc_.selectedLayers()) {
        img::Layer& l = doc_.layer(i);
        if (!rasterizes(l, kind)) continue;
        any = true;
        if (kind == RasterizeKind::Type) l.text.reset();
        else if (kind == RasterizeKind::FillContent && l.vmask) rasterizeFillOnly(l, bounds);
        else plainFill = true, rasterizeWhole(l, bounds);
    }
    if (!any) return false;
    if (doc_.activePath == kLayerPath && !(doc_.activeLayer() && doc_.activeLayer()->vmask)) doc_.activePath = -1;
    editingMask_ = false;
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    switch (kind) {
    case RasterizeKind::Type: commit(tr("Pixelliser le calque de texte")); break;
    case RasterizeKind::Shape: commit(tr("Pixelliser la forme")); break;
    case RasterizeKind::FillContent:
        if (!plainFill) {
            commit(tr("Pixelliser le fond"));
            break;
        }
        [[fallthrough]];
    case RasterizeKind::Layer: commit(tr("Pixelliser le calque")); break;
    }
    return true;
}

bool Session::rasterize(bool all)
{
    bool any = false;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        img::Layer& l = doc_.layer(i);
        if ((!all && i != doc_.activeOrNone()) || !rasterizes(l, RasterizeKind::Layer)) continue;
        rasterizeWhole(l, doc_.bounds());
        any = true;
    }
    if (!any) return false;
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(all ? tr("Pixelliser tous les calques") : tr("Pixelliser le calque"));
    return true;
}

bool Session::rasterizeTexts(const std::vector<int>& layers)
{
    bool any = false;
    for (const int i : layers) {
        any = any || doc_.layer(i).text;
        doc_.layer(i).text.reset();
    }
    if (!any) return false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Pixelliser le calque de texte"));
    return true;
}

bool Session::rasterizeSmartObjects(const std::vector<int>& layers)
{
    bool any = false;
    for (const int i : layers)
        if (img::Layer& l = doc_.layer(i); l.smart) l.smart.reset(), any = true;
    if (!any) return false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Pixelliser le calque"));
    return true;
}

bool Session::rasterizePart(RasterizePart part, bool commitNow, const QString& name)
{
    img::Layer* l = doc_.activeLayer();
    if (!l) return false;
    QString label;
    switch (part) {
    case RasterizePart::Text: // les caractères deviennent des pixels
        if (!l->text) return false;
        l->text.reset();
        label = tr("Pixelliser le calque de texte");
        break;
    case RasterizePart::SmartObject: // l'objet dynamique devient ses pixels
        if (!l->smart) return false;
        l->smart.reset();
        label = tr("Pixelliser le calque");
        break;
    case RasterizePart::Shape: // la forme entière devient des pixels
        if (!l->shape) return false;
        img::rasterizeFill(*l, doc_.bounds());
        img::rasterizeShapeStroke(*l, doc_.bounds());
        label = tr("Pixelliser la forme");
        break;
    case RasterizePart::Fill: // le fond devient des pixels, le masque vectoriel reste
        if (!l->fill) return false;
        rasterizeFillOnly(*l, doc_.bounds());
        label = tr("Pixelliser le fond");
        break;
    case RasterizePart::VectorMask: { // le masque vectoriel devient (ou rejoint) le masque de fusion
        if (!l->vmask) return false;
        const auto aligned = img::alignedShapeMask(*l);
        const img::VectorMask vm = aligned ? *aligned : *l->vmask;
        l->vmask.reset();
        l->shape = false;
        l->alignEdges = false;
        l->stroke.reset();
        if (vm.enabled) {
            const img::Rect b = doc_.bounds();
            std::vector<float> cov = img::vectorMaskCoverageExact(vm, b);
            const bool had = l->mask.has_value();
            if (had && (l->mask->composed() || l->mask->inverted)) {
                // Des masques composés : il devient le dernier d'entre eux, qui croise le résultat des autres
                if (l->mask->count() == img::LayerMask::kMaxCount) l->mask = img::mergedMask(*l->mask, b);
                img::LayerMask made(vm.inverted ? 255 : 0);
                img::writeCoverage(made.pixels, doc_.color.format.sample, b, cov.data());
                l->mask->more.push_back(std::move(made));
                label = tr("Pixelliser le masque vectoriel");
                break;
            }
            if (!had) l->mask = img::LayerMask(vm.inverted ? 255 : 0);
            if (had) {
                std::vector<float> cur(static_cast<size_t>(b.w));
                for (int y = 0; y < b.h; ++y) {
                    img::readMaskRow(*l->mask, 0, y, b.w, cur.data());
                    for (size_t x = 0; x < cur.size(); ++x) cov[static_cast<size_t>(y) * cur.size() + x] *= cur[x];
                }
            }
            img::writeCoverage(l->mask->pixels, doc_.color.format.sample, b.translated(-l->mask->x, -l->mask->y), cov.data());
        }
        label = tr("Pixelliser le masque vectoriel");
        break;
    }
    }
    if (doc_.activePath == kLayerPath && !l->vmask) doc_.activePath = -1;
    editingMask_ = false;
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    if (commitNow) commit(name.isEmpty() ? label : name);
    return true;
}

bool Session::addVectorMask(int kind)
{
    img::Layer* l = doc_.activeLayer();
    if (!l || l->vmask || l->shape) return false;
    img::VectorMask m;
    if (kind == 1 || kind == 3) m.inverted = true; // Tout masquer, ou l'intérieur du tracé
    if (kind >= 2) {
        const int target = targetPath();
        const img::Path* p = pathAt(target);
        if (!p || target == kLayerPath) return false;
        m.path = *p; // Tracé sélectionné
    }
    beforeTargetChange();
    unlockBackground(*l); // l'arrière-plan devient « Calque 0 »
    l->vmask = std::move(m);
    // Le nouveau masque devient la cible ; celui d'un tracé devient aussi le tracé choisi (PhotoCraft #4728)
    editingMask_ = false;
    vectorMaskTarget_ = l->uid;
    contentsShown_ = 0;
    if (kind >= 2) doc_.activePath = kLayerPath, layerPathChosen_ = true;
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    commit(tr("Ajouter un masque vectoriel"));
    return true;
}

void Session::deleteVectorMask()
{
    img::Layer* l = doc_.activeLayer();
    if (!l || !l->vmask || l->shape) return;
    l->vmask.reset();
    vectorMaskTarget_ = 0;
    if (doc_.activePath == kLayerPath) doc_.activePath = -1;
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    commit(tr("Supprimer le masque vectoriel"));
}

void Session::setVectorMaskEnabled(bool on, int at)
{
    img::Layer* l = layerOrActive(at);
    if (!l || !l->vmask || l->vmask->enabled == on) return;
    l->vmask->enabled = on;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(on ? tr("Activer le masque vectoriel") : tr("Désactiver le masque vectoriel"));
}

void Session::setVectorMaskLinked(bool on, int at)
{
    img::Layer* l = layerOrActive(at);
    if (!l || !l->vmask || l->vmask->linked == on) return;
    l->vmask->linked = on;
    emit layersChanged();
    commit(on ? tr("Lier le masque vectoriel") : tr("Délier le masque vectoriel"));
}

void Session::revert()
{
    finishLate();
    const QSize before = docRect().size();
    history_.revert(doc_);
    emit countsChanged();
    emit notesChanged();
    if (!hasMask()) editingMask_ = false;
    if (!editingVectorMask()) vectorMaskTarget_ = 0;
    if (before != docRect().size()) emit sizeChanged();
    emit layersChanged();
    emit pixelsChanged(docRect());
    emit selectionChanged();
}

int Session::liveGradientLayer(const img::FillContent& fill, const QString& base)
{
    const int convert = img::liveGradientConvertTarget(doc_);
    if (convert < 0) {
        // Plusieurs calques choisis, hors groupe et sans Verrouiller tout : au-dessus du plus haut (PhotoCraft, create_anchor)
        const std::vector<int> chosen = doc_.selectedLayers();
        const bool plain = chosen.size() > 1 && std::all_of(chosen.begin(), chosen.end(), [this](int k) {
            const img::Layer& l = doc_.layer(k);
            return !(l.allLocks() & img::LockAll) && l.depth == 0 && !l.group;
        });
        if (plain) doc_.setActive(chosen.back());
        // Nom suivant : « Dégradé 1 », « Dégradé 2 »… comme le menu Calque
        int n = 1;
        for (const img::Layer& l : doc_.layers()) {
            const QString name = QString::fromStdString(l.name);
            bool ok = false;
            if (name.startsWith(base + QLatin1Char(' '))) {
                const int v = name.mid(base.size() + 1).toInt(&ok);
                if (ok) n = std::max(n, v + 1);
            }
        }
        return newFillLayer(fill, QStringLiteral("%1 %2").arg(base, QString::number(n)), base, img::BlendMode::Normal, 100, false, false, false, true);
    }
    // Le calque vide garde son nom, sa place, sa couleur, son écrêtage, son lien, son style et ses options de fusion ; le
    // mode et l'opacité sont ceux du dégradé dynamique (Normal, 100 %)
    img::Layer& l = doc_.layer(convert);
    img::FillContent content = fill;
    img::toneFillGradient(content, doc_.color);
    l.fill = std::make_shared<const img::FillContent>(std::move(content));
    l.blend = img::BlendMode::Normal;
    l.opacity = 255;
    l.psd.reset(); // ses blocs d'origine le rouvriraient comme calque de pixels
    if (doc_.hasSelection()) {
        l.mask = img::maskFromSelection(doc_.selection(), true);
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    } else if (defaultFillMasks()) {
        l.mask = img::LayerMask(255);
    }
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    return convert;
}

namespace {
size_t stopCount(const img::FillContent& f, bool opacity)
{
    return opacity ? (f.opacity.empty() ? 2 : f.opacity.size()) : f.stops.size();
}
} // namespace

Session::GradientStop Session::gradientSelection() const
{
    const img::Layer* l = doc_.activeLayer();
    const auto& sel = gradientSelection_;
    if (!l || l->uid != sel.layer || !l->fill || l->fill->kind != img::FillContent::Kind::Gradient || stopCount(*l->fill, sel.stop.opacity) != sel.count) return {};
    return sel.stop;
}

void Session::selectGradientStop(GradientStop stop)
{
    const img::Layer* l = doc_.activeLayer();
    if (!l || !l->fill || l->fill->kind != img::FillContent::Kind::Gradient) return;
    const size_t count = stopCount(*l->fill, stop.opacity);
    if (stop.index < 0 || static_cast<size_t>(stop.index) + stop.midpoint >= count) stop = {};
    if (gradientSelection_.layer == l->uid && gradientSelection_.count == count && gradientSelection_.stop == stop) return;
    gradientSelection_ = {l->uid, count, stop};
    emit gradientSelectionChanged();
}

img::FillContent Session::layerFill(int i, img::FillContent fill) const
{
    if (fill.kind != img::FillContent::Kind::Gradient || i < 0 || i >= doc_.layerCount() || doc_.layer(i).shape) return fill;
    // Le dégradé modifié est celui du dernier état : un aperçu n'a pas de couleurs à garder
    const img::Layer* before = history_.currentLayer(doc_.layer(i).uid);
    img::toneFillGradient(fill, doc_.color, before ? before->fill.get() : nullptr);
    return fill;
}

void Session::setLayerFill(int i, const img::FillContent& fill)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).fill) return;
    doc_.layer(i).fill = std::make_shared<const img::FillContent>(layerFill(i, fill));
    emit pixelsChanged(docRect());
}

// Un nom d'usine (« Calque 3 », « Layer 3 »), que personne n'a choisi
bool Session::defaultLayerName(const std::string& name) const
{
    const QString given = QString::fromStdString(name);
    for (const QString& base : {tr("Calque %1"), QStringLiteral("Calque %1"), QStringLiteral("Layer %1")}) {
        const QString prefix = base.section(QStringLiteral("%1"), 0, 0);
        const QStringView number = QStringView(given).mid(std::min(prefix.size(), given.size()));
        if (given.startsWith(prefix) && !number.isEmpty() && std::ranges::all_of(number, [](QChar c) { return c >= QLatin1Char('0') && c <= QLatin1Char('9'); })) return true;
    }
    return false;
}

// Nouveau calque de réglage ou de remplissage, au-dessus du calque actif, avec son masque (la sélection, qui est
// retirée comme dans Photoshop, sinon blanc selon les options du panneau) ; un seul état d'historique
int Session::newContentLayer(const std::function<void(img::Layer&)>& content, const QString& name, const QString& kindName, img::BlendMode mode,
                             int opacityPercent, bool commitNow, bool byPath, bool reuse, bool edited)
{
    beforeTargetChange();
    const int empty = reuse ? doc_.emptyPixelLayer() : -1;
    const int at = empty >= 0 ? empty : doc_.addLayer(name.toStdString(), {}, img::Document::ClosedBoard | (edited ? img::Document::Edited : 0u));
    img::Layer& l = doc_.layer(at);
    if (empty >= 0) {
        l.name = name.toStdString();
        l.x = l.y = 0;
        l.psd.reset(); // ses blocs d'origine le rouvriraient comme calque de pixels
    }
    content(l);
    l.blend = mode;
    l.opacity = static_cast<uint8_t>(std::clamp<long>(std::lround(opacityPercent * 2.55), 0, 255));
    const bool outlined = byPath && doc_.activePath >= 0;
    if (outlined) {
        // Le tracé choisi devient le masque vectoriel, sans masque de fusion ; la sélection reste. Le tracé du calque est alors le
        // tracé choisi : le remplissage suivant n'est pas masqué par le même (PhotoCraft #1419)
        l.vmask = img::VectorMask{*pathAt(doc_.activePath)};
        doc_.activePath = kLayerPath, layerPathChosen_ = true;
    } else if (doc_.hasSelection()) {
        // Comme dans Photoshop : la sélection devient le masque et elle est retirée
        l.mask = img::maskFromSelection(doc_.selection(), true);
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    } else if (!l.fill || defaultFillMasks()) {
        l.mask = img::LayerMask(255);
    }
    editingMask_ = activeIsAdjustment() && hasMask();
    if (outlined) {
        vectorMaskTarget_ = contentsShown_ = l.uid;
        emit pathsChanged();
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    if (commitNow) commit(tr("Nouveau calque %1").arg(kindName));
    return at;
}

int Session::newTextLayer(const img::TextContent& t, bool provisionalName, bool aboveSelected)
{
    // Maj-clic : au-dessus du plus haut des calques choisis, s'ils sont tous à la racine (PhotoCraft #17916)
    if (const std::vector<int> chosen = doc_.selectedLayers(); aboveSelected && chosen.size() > 1 &&
        std::ranges::all_of(chosen, [&](int i) { return doc_.depth(i) == 0; })) doc_.setActive(std::ranges::max(chosen));
    int at = doc_.addLayer(t.text.empty() || provisionalName ? nextLayerName().toStdString() : t.layerName(), {}, img::Document::Edited);
    doc_.layer(at).text = std::make_shared<const img::TextContent>(docText(t));
    provisionalText_ = provisionalName ? doc_.layer(at).uid : 0;
    renderTextLayer(doc_.layer(at));
    // Hors du plan de travail du calque actif (PhotoCraft #22471) ; un texte encore vide compte à la place du clic
    const auto near = [](double v) { return static_cast<int>(std::floor(std::clamp(v, -1e7, 1e7))); };
    at = img::settleContent(doc_, at, {near(t.m[4]), near(t.m[5]), 1, 1});
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    return at;
}

bool Session::textBecomesPixels(const img::TextContent& t) const
{
    const img::ColorMode mode = doc_.color.format.mode;
    if (t.box || t.vertical || t.shape) return false;
    if (mode != img::ColorMode::Multichannel) return mode == img::ColorMode::Indexed || mode == img::ColorMode::Bitmap;
    // En Multicouche 8 bits, sur l'arrière-plan vide seul, vers toutes les encres ou celle qui est ciblée (PhotoCraft #17919)
    return doc_.color.format.sample == img::SampleType::U8 && !inQuickMask() && !doc_.maskView && !editingMask() &&
           (spotTarget() || allInks()) && std::ranges::all_of(doc_.layers(), [&](const img::Layer& l) {
        return l.text ? &l == doc_.activeLayer() : l.background && !img::hasContent(l);
    });
}

void Session::paintGlyphs(img::TextContent t, const QString& label)
{
    if (doc_.color.format.mode == img::ColorMode::Multichannel) { // de l'encre pleine, lissée, que la sélection d'avant borne
        img::Mask shape = textMask(t, doc_.width(), doc_.height()), ink = shape;
        if (doc_.hasSelection()) ink.combineScaled(doc_.selection(), img::Mask::Op::Intersect);
        doc_.setSelection(std::move(shape));
        emit selectionChanged();
        if (ink.empty() || !fillInks(img::Rgba8{0, 0, 0, 255}, {}, label, ink, nullptr)) commit(label);
        if (doc_.hasSelection()) emit selectionMade();
        return;
    }
    // La seule image du document, visible et déverrouillée ; sinon les lettres sont seulement sélectionnées
    int image = -1, images = 0;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        const img::Layer& l = doc_.layer(i);
        if (!l.hasPixels() || l.group || l.smart || l.text || l.shape) continue;
        image = i;
        ++images;
    }
    if (images != 1 || !doc_.shown(image) || doc_.layer(image).pixelsLocked()) {
        combineText(t, img::Mask::Op::Replace, label);
        emit refused(tr("Le texte a seulement été sélectionné. Pour le peindre, il faut un seul calque d’image, visible et déverrouillé."));
        return;
    }
    t.antialias = img::TextContent::AntiAlias::None;
    img::Layer glyphs;
    glyphs.text = std::make_shared<const img::TextContent>(std::move(t));
    renderTextLayer(glyphs);
    const auto w = static_cast<size_t>(doc_.width()), h = static_cast<size_t>(doc_.height());
    std::vector<uint8_t> px(w * h * 4), all(w * h);
    glyphs.pixels.readRect(doc_.bounds(), px.data(), static_cast<std::ptrdiff_t>(w * 4));
    // Un masque pour chaque couleur du texte
    std::map<std::array<uint8_t, 3>, std::vector<uint8_t>> inks;
    const bool bitmap = doc_.color.format.mode == img::ColorMode::Bitmap;
    const img::Mask* selection = doc_.hasSelection() ? &doc_.selection() : nullptr;
    for (size_t i = 0; i < w * h; ++i) {
        const uint8_t* p = &px[i * 4];
        if (p[3] < 128) continue;
        all[i] = 255;
        // La sélection finale garde les lettres entières. Pour la peinture, le seuil évite
        // de mélanger deux couleurs de la palette ou d'introduire du gris en Bitmap.
        if (selection && selection->at(static_cast<int>(i % w), static_cast<int>(i / w)) < 128) continue;
        std::array<uint8_t, 3> c{};
        for (size_t k = 0; k < 3; ++k) c[k] = static_cast<uint8_t>(std::min(255, (p[k] * 255 + p[3] / 2) / p[3]));
        if (bitmap) c.fill(img::rgbToGray({c[0] / 255.f, c[1] / 255.f, c[2] / 255.f}) >= 0.5f ? 255 : 0);
        auto& mask = inks[c];
        if (mask.empty()) mask.resize(w * h);
        mask[i] = 255;
    }
    img::Layer& target = doc_.layer(image);
    img::FillOptions options;
    options.preserveTransparency = target.transparencyLocked();
    img::Rect changed;
    for (const auto& [color, mask] : inks) {
        std::optional<std::array<uint8_t, 3>> c = color;
        if (!bitmap && doc_.color.table && !doc_.color.table->colors.empty()) c = img::opaqueEntry(*doc_.color.table, color);
        if (!c) continue;
        const img::Mask area = img::Mask::fromBytes(doc_.width(), doc_.height(), mask.data(), static_cast<int>(w));
        if (area.empty()) continue; // fillColor prendrait un masque vide pour toute l'image
        changed = changed.united(img::fillColor(target, doc_.bounds(), img::Rgba8{(*c)[0], (*c)[1], (*c)[2], 255}, area, options));
    }
    if (!changed.empty()) emit pixelsChanged(toQRect(changed));
    emit layersChanged();
    img::Mask shape = img::Mask::fromBytes(doc_.width(), doc_.height(), all.data(), static_cast<int>(w));
    if (shape.empty() && !doc_.hasSelection()) return commit(label);
    makeSelection(std::move(shape), label);
}

void Session::setPixelAspect(double ratio, const QString& name, const QString& label)
{
    if (!img::Document::PixelAspect::valid(ratio)) return;
    img::Document::PixelAspect aspect{ratio, name.toStdString()};
    if (doc_.pixelAspect == aspect) return;
    doc_.pixelAspect = std::move(aspect);
    commit(label);
}

void Session::setMeasurementScale(const img::MeasurementScale& scale, const QString& label)
{
    if (doc_.scale == scale) return;
    doc_.scale = scale;
    commit(label);
}

std::vector<int> Session::scaleMarkers() const
{
    std::vector<int> out;
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (doc_.isGroup(i) && doc_.layer(i).name == tr("Marqueur d'échelle de mesure").toStdString()) out.push_back(i);
    return out;
}

int Session::placeScaleMarker(const img::Rect& bar, img::Rgba8 color, const std::optional<img::TextContent>& label, bool replace)
{
    if (replace)
        for (std::vector<int> old = scaleMarkers(); !old.empty() && doc_.removeLayer(old.back());) old = scaleMarkers();
    // Chaque calque passe en haut de la pile, hors de tout groupe
    const auto toTop = [this](int i) {
        doc_.layer(i).clipped = false;
        const int at = doc_.moveSubtree(i, doc_.layerCount() - 1, 0);
        return at < 0 ? i : at;
    };
    int b = toTop(doc_.addLayer(tr("Graphisme du marqueur").toStdString()));
    doc_.layer(b).pixels.fillRect(bar, color);
    int t = -1;
    if (label) {
        t = doc_.addLayer(label->layerName());
        doc_.layer(t).text = std::make_shared<const img::TextContent>(*label);
        renderTextLayer(doc_.layer(t));
        t = toTop(t);
        b = doc_.layerCount() - 2;
    }
    doc_.setActive(b);
    if (t >= 0) {
        doc_.setLayerSelected(b, true);
        doc_.setActive(t, true);
    }
    const int g = doc_.groupSelected(tr("Marqueur d'échelle de mesure").toStdString());
    if (g >= 0) doc_.setActive(g);
    editingMask_ = false;
    if (doc_.hasSelection()) { // retirée dans la même étape (PhotoCraft #25873)
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Placer le marqueur d'échelle de mesure"));
    return doc_.active();
}

bool Session::nameFollowsText(const img::Layer& l) const
{
    if (!l.text) return false;
    if (const auto it = typedNames_.find(l.uid); it != typedNames_.end() && it->second == l.name) return false;
    if (l.text->namedByText(l.name)) return true;
    // Sans texte, « Calque N » vient de nameEmptiedText
    static const QRegularExpression numbered(QLatin1Char('^') + QRegularExpression::escape(tr("Calque %1")).replace(QRegularExpression::escape(QStringLiteral("%1")), QStringLiteral("\\d+")) + QLatin1Char('$'));
    if (l.text->text.empty() && numbered.match(QString::fromStdString(l.name)).hasMatch()) return true;
    // « Titre copie » et « Titre copie 2 » viennent aussi du texte (PhotoCraft #9023)
    static const QRegularExpression number(QStringLiteral(" \\d+$"));
    QString root = QString::fromStdString(l.name);
    const QString copy = QLatin1Char(' ') + tr("copie");
    if (!root.endsWith(copy)) root.remove(number);
    return root.endsWith(copy) && l.text->namedByText(root.chopped(copy.size()).toStdString());
}

// Gardé vide, le calque dont le nom suivait le texte prend le prochain « Calque N » (PhotoCraft #33088)
void Session::nameEmptiedText(int i)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).text || !doc_.layer(i).text->text.empty()) return;
    img::Layer& l = doc_.layer(i);
    if (l.name != l.text->layerName() || !nameFollowsText(l)) return;
    l.name = tr("Calque %1").arg(++layerCounter_).toStdString();
    emit layersChanged();
}

void Session::setLayerText(int i, const img::TextContent& t)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).text) return;
    img::Layer& l = doc_.layer(i);
    // Le nom suit le texte tant que l'utilisateur ne l'a pas changé, comme dans Photoshop
    // (le nom provisoire d'un texte neuf reste, même quand on tape « Calque 1 »)
    const bool follow = l.uid != provisionalText_ && nameFollowsText(l);
    if (follow) typedNames_.erase(l.uid);
    const std::string old = l.text->text;
    l.text = std::make_shared<const img::TextContent>(docText(t, l.text.get()));
    if (follow && t.text != old) l.name = t.layerName();
    const img::Layer was = l;
    renderTextLayer(l);
    const bool still = was.x == l.x && was.y == l.y;
    const img::Rect changed = still ? l.pixels.keepEqualTiles(was.pixels).translated(l.x, l.y) : img::contentBounds(was).united(img::contentBounds(l));
    emit layersChanged();
    emit pixelsChanged(toQRect(changed).intersected(docRect()));
}

void Session::nameText(int i, const QString& provisional)
{
    provisionalText_ = 0;
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).text || doc_.layer(i).name != provisional.toStdString()) return;
    doc_.layer(i).name = doc_.layer(i).text->layerName();
    emit layersChanged();
}

void Session::commitText(const QString& label)
{
    commit(label);
}

void Session::cancelText()
{
    revert();
}

void Session::setVariables(const img::Variables& v, bool even)
{
    const bool changed = !(doc_.variables == v);
    if (!changed && !even) return;
    // Les valeurs gardées pour un calque absent partent : une nouvelle variable du même nom ne les reprend pas
    std::vector<std::string> stale;
    for (const img::VariableDef& d : doc_.variables.defs)
        if (std::ranges::none_of(doc_.layers(), [&](const img::Layer& l) { return l.uid == d.layer; }) &&
            std::ranges::find(v.defs, d) == v.defs.end())
            stale.push_back(d.name);
    doc_.variables = v;
    img::dropValues(doc_.variables, stale);
    commit(tr("Modifier les variables")); // un état, que Annuler reprend (PhotoCraft, #26723)
}

img::ApplyResult Session::applyDataSetNow(int index, const img::ImageLoader& load, QString& error)
{
    error.clear();
    if (index < 0 || index >= static_cast<int>(doc_.variables.dataSets.size())) return img::ApplyResult::BadFile;
    const img::DataSet set = doc_.variables.dataSets[static_cast<size_t>(index)];
    std::vector<int> texts;
    std::string path;
    const img::ApplyResult r = img::applyDataSet(doc_, doc_.variables, set, load, texts, path);
    switch (r) {
    case img::ApplyResult::Applied:
        for (int i : texts) renderTextLayer(doc_.layer(i));
        doc_.refreshGroupLocks();
        emit layersChanged();
        emit pixelsChanged(docRect());
        break;
    case img::ApplyResult::LockedText: error = tr("Impossible d'appliquer l'ensemble de données, car le calque est verrouillé."); break;
    case img::ApplyResult::MissingFile:
        error = tr("Impossible d'appliquer l'ensemble de données, car le fichier de remplacement est introuvable.") + QStringLiteral(" (%1)").arg(QString::fromStdString(path));
        break;
    case img::ApplyResult::BadFile:
        error = path.empty() ? QString() : tr("Impossible de lire l'image de remplacement « %1 ».").arg(QString::fromStdString(path));
        break;
    case img::ApplyResult::NoPixels:
        error = tr("Le remplacement de pixels n'est pas pris en charge pour le calque de remplissage ou de forme « %1 ».").arg(QString::fromStdString(path));
        break;
    }
    return r;
}

bool Session::applyDataSet(int index, const img::ImageLoader& load, QString& error)
{
    endDataSetPreview();
    const img::ApplyResult r = applyDataSetNow(index, load, error);
    const QString label = tr("Appliquer l'ensemble de données");
    if (r == img::ApplyResult::Applied) {
        doc_.variables.active = index;
        commit(label);
        return true;
    }
    // Un calque verrouillé ou un fichier introuvable : rien n'est appliqué, mais l'essai reste un état d'historique
    if (r == img::ApplyResult::LockedText || r == img::ApplyResult::MissingFile) commit(label);
    return false;
}

bool Session::previewDataSet(int index, const img::ImageLoader& load, QString& error)
{
    endDataSetPreview();
    if (applyDataSetNow(index, load, error) != img::ApplyResult::Applied) return false;
    dataSetPreview_ = true;
    return true;
}

void Session::endDataSetPreview()
{
    if (!dataSetPreview_) return;
    dataSetPreview_ = false;
    revert();
}

bool Session::importDataSets(std::vector<img::DataSet> sets, bool replace)
{
    if (!replace && sets.empty()) return false;
    if (replace) doc_.variables.dataSets = std::move(sets);
    else doc_.variables.dataSets.insert(doc_.variables.dataSets.end(), std::make_move_iterator(sets.begin()), std::make_move_iterator(sets.end()));
    if (doc_.variables.active >= static_cast<int>(doc_.variables.dataSets.size())) doc_.variables.active = -1;
    commit(tr("Importer les ensembles de données"));
    return true;
}

void Session::renderTextLayers(bool all)
{
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (doc_.layer(i).text && (all || !keepsTextPixels(doc_.layer(i)))) renderTextLayer(doc_.layer(i));
}

// Un texte transformé reste net : ses lettres sont redessinées à leur nouvelle taille, comme dans Photoshop. Celui dont la police
// manque garde ses pixels, transformés, au lieu d'une autre police (PhotoCraft #7278)
bool Session::keepsTextPixels(const img::Layer& l) { return l.text && l.hasPixels() && !missingTextFonts(*l.text).isEmpty(); }

void Session::redrawText(img::Layer& l, const img::Affine& m) { redrawText(l, m, keepsTextPixels(l)); }

void Session::redrawText(img::Layer& l, const img::Affine& m, bool keeps)
{
    if (!l.text || keeps) return;
    const auto whole = [](double v) { return v == std::round(v); };
    if (m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && whole(m.tx) && whole(m.ty)) return; // les mêmes pixels, déplacés
    img::Layer drawn = l;
    if (renderTextLayer(drawn)) l = std::move(drawn);
}

int Session::shapeFromPath(int index, const img::ToolColor& color, std::optional<img::ShapeStroke> stroke, bool alignEdges, const img::ShapeFill& fill)
{
    if (index < 0 || index >= static_cast<int>(doc_.paths.size())) return -1;
    const img::Path path = doc_.paths[static_cast<size_t>(index)].path;
    if (std::none_of(path.subpaths.begin(), path.subpaths.end(), [](const img::Subpath& sp) { return sp.knots.size() >= 2; })) return -1;
    if (doc_.paths[static_cast<size_t>(index)].work) {
        doc_.paths.erase(doc_.paths.begin() + index);
        if (doc_.activePath == index) doc_.activePath = -1;
        else if (doc_.activePath > index) --doc_.activePath;
    }
    return newShapeLayer(path, color, tr("Forme"), std::move(stroke), tr("Créer une forme à partir du tracé"), true, {}, alignEdges, fill);
}

int Session::newShapeLayer(const img::Path& shape, const img::ToolColor& color, const QString& baseName, std::optional<img::ShapeStroke> stroke,
                           const QString& label, bool commitNow, std::optional<img::LiveShape> live, bool alignEdges, const img::ShapeFill& fill)
{
    if (shape.empty()) return -1;
    // Un nom qui finit déjà par un numéro reste tel quel (PhotoCraft #13459)
    static const QRegularExpression numbered(QStringLiteral(" \\d+$"));
    QString name = baseName;
    for (int n = 1; !numbered.match(baseName).hasMatch(); ++n) {
        name = QStringLiteral("%1 %2").arg(baseName, QString::number(n));
        const std::string n8 = name.toStdString();
        if (std::none_of(doc_.layers().begin(), doc_.layers().end(), [&](const img::Layer& l) { return l.name == n8; })) break;
    }
    // Plusieurs calques frères choisis, sans groupe : la forme va au-dessus du plus haut, quel que soit l'actif (PhotoCraft #33468)
    if (const std::vector<int> chosen = doc_.selectedLayers(); chosen.size() > 1 && std::ranges::all_of(chosen, [&](int i) {
            return !doc_.layer(i).group && doc_.parentOf(i) == doc_.parentOf(chosen.front());
        }))
        doc_.setActive(chosen.back());
    const int at = doc_.addLayer(name.toStdString(), {}, img::Document::Edited);
    img::Layer& l = doc_.layer(at);
    img::FillContent f;
    if (fill.paint) f = *fill.paint;
    f.color = img::codedRgb(color);
    l.fill = std::make_shared<const img::FillContent>(f);
    if (fill.none) l.fillOpacity = 0, l.noFill = true; // sans fond, comme à la lecture d'un PSD
    l.vmask = img::VectorMask{shape};
    if (live) l.vmask->live = live, l.vmask->liveStamp = shape;
    l.shape = true;
    l.alignEdges = alignEdges;
    if (stroke) stroke->color = docColor(stroke->color);
    l.stroke = std::move(stroke);
    const int now = img::settleContent(doc_, at);
    editingMask_ = false;
    showShapePath();
    emit layersChanged();
    emit pathsChanged();
    emit pixelsChanged(docRect());
    if (commitNow) commit(label.isEmpty() ? tr("Nouveau calque de forme") : label);
    return now;
}

bool Session::addToShapeLayer(const img::Path& shape, img::PathOp op, const QString& label)
{
    img::Layer* l = doc_.activeLayer();
    if (!l || !l->vmask || shape.empty()) return false;
    for (size_t i = 0; i < shape.subpaths.size(); ++i) {
        img::Subpath s = shape.subpaths[i];
        // Un contour joint suit son composant ; le premier n'en a pas ici : joint, il rejoindrait le dernier du calque (#13469)
        if (i == 0 || s.op != img::PathOp::Join) s.op = op;
        l->vmask->path.subpaths.push_back(std::move(s));
    }
    showShapePath();
    emit pixelsChanged(docRect());
    emit layersChanged();
    emit pathsChanged();
    commit(label);
    return true;
}

// Pose les primitives sur le calque de pixels actif, sinon sur un nouveau ; rien si elles sortent toutes de l'image
std::optional<Session::DrawnArt> Session::drawArt(const std::vector<img::art::Prim>& prims, bool newLayer, const QString& layerName)
{
    if (isTransforming() || prims.empty()) return std::nullopt;
    const img::Layer* active = doc_.activeLayer();
    const bool pixels = active && active->hasPixels() && !active->shape && !active->text && !active->smart;
    if (active && active->smart && !newLayer && editingMask()) return std::nullopt; // son masque filtrant est visé
    if (pixels && !newLayer && (active->pixelsLocked() || editingMask())) return std::nullopt;
    const auto activeBefore = doc_.active();
    const bool created = newLayer || !pixels;
    if (created) doc_.addLayer(layerName.toStdString(), {}, img::Document::Edited);
    img::Rect clip = doc_.bounds();
    if (doc_.hasSelection()) clip = clip.intersected(doc_.selection().bounds());
    const img::Rect used = img::art::composite(*doc_.activeLayer(), prims, clip, doc_.hasSelection() ? &doc_.selection() : nullptr);
    if (used.empty()) {
        if (created) {
            doc_.removeLayer(doc_.active());
            doc_.setActive(activeBefore);
        }
        return std::nullopt;
    }
    return DrawnArt{used, created};
}

bool Session::renderArt(const std::vector<img::art::Prim>& prims, bool newLayer, const QString& layerName, const QString& label)
{
    const auto drawn = drawArt(prims, newLayer, layerName);
    if (!drawn) return false;
    if (drawn->created) emit layersChanged();
    return painted(drawn->area, label);
}

void Session::previewArt(const std::vector<img::art::Prim>& prims, const QString& layerName)
{
    if (!artBefore_) artBefore_ = std::make_unique<img::Document>(doc_);
    const img::Rect was = artShown_.area;
    const bool layered = artShown_.created;
    doc_ = *artBefore_; // tuiles partagées : sans copie
    artShown_ = drawArt(prims, false, layerName).value_or(DrawnArt{});
    if (layered != artShown_.created) emit layersChanged();
    if (const img::Rect changed = was.united(artShown_.area); !changed.empty()) emit pixelsChanged(toQRect(changed));
}

void Session::endArtPreview()
{
    if (!artBefore_) return;
    previewArt({}, {});
    artBefore_.reset();
}

bool Session::canCombineShapes(bool merge) const
{
    // Les quatre opérations : au moins deux calques de forme sélectionnés et rien d'autre ; Fusionner les composants
    // juge le calque actif (PhotoCraft)
    const auto shape = [](const img::Layer& l) { return l.shape && l.vmask; };
    if (merge) return doc_.activeLayer() && shape(*doc_.activeLayer());
    const std::vector<int> chosen = doc_.selectedLayers();
    return chosen.size() > 1 && std::ranges::all_of(chosen, [&](int i) { return shape(doc_.layer(i)); });
}

bool Session::mergeVectorMask(const QString& label)
{
    if (isTransforming() || !editingVectorMask()) return true;
    img::Layer& l = *doc_.activeLayer();
    if (l.vmask->path.components().size() < 2 || (l.allLocks() & (img::LockPixels | img::LockAll)) || !doc_.shown(doc_.active())) return true;
    if (!img::canBakePath(l.vmask->path)) return false;
    // Des composants qui s'annulent ne couvrent rien, mais un masque vide montre tout : il s'inverse alors
    l.vmask->path = img::bakePath(l.vmask->path);
    if (l.vmask->path.empty()) l.vmask->inverted = !l.vmask->inverted;
    emit pixelsChanged(docRect());
    emit layersChanged();
    emit pathsChanged();
    recorder::path(doc_, label, kLayerPath, chosenPath());
    commit(label);
    return true;
}

bool Session::combineShapes(std::optional<img::PathOp> op, const QString& label, bool* open)
{
    const auto bakes = [open](const img::Path& path) {
        const bool ok = img::canBakePath(path);
        if (!ok && open) *open = true;
        return ok;
    };
    if (isTransforming()) return false;
    std::vector<int> ids; // du bas vers le haut
    for (int i : doc_.selectedBlocks())
        if (doc_.layer(i).shape && doc_.layer(i).vmask) ids.push_back(i);
    if (op && !canCombineShapes(false)) ids.clear(); // des formes et autre chose : les composants du calque actif seul (PhotoCraft #18450)
    if (ids.size() > 1) {
        // Le plus bas garde ses opérations ; les composants des calques au-dessus prennent op, dans l'ordre de la pile
        img::Path path = doc_.layer(ids.front()).vmask->path;
        for (size_t n = 1; n < ids.size(); ++n) {
            const auto& subs = doc_.layer(ids[n]).vmask->path.subpaths;
            for (size_t j = 0; j < subs.size(); ++j) {
                img::Subpath sp = subs[j];
                if (j == 0) sp.op = op.value_or(img::PathOp::Combine);
                else if (op && sp.op != img::PathOp::Join) sp.op = *op;
                path.subpaths.push_back(std::move(sp));
            }
        }
        if (!op) {
            for (int i : ids) // Fusionner les composants : refusé sur un calque verrouillé (PhotoCraft)
                if (doc_.layer(i).allLocks() & (img::LockPixels | img::LockAll)) return false;
            if (!bakes(path)) return false;
            path = img::bakePath(path);
        }
        const uint64_t keep = doc_.layer(ids.back()).uid;
        for (size_t n = ids.size() - 1; n-- > 0;) doc_.removeLayer(ids[n]);
        int top = -1;
        for (int i = 0; i < doc_.layerCount(); ++i)
            if (doc_.layer(i).uid == keep) top = i;
        if (top < 0) return false;
        doc_.layer(top).vmask->path = std::move(path);
        doc_.setActive(top);
    } else {
        img::Layer* l = doc_.activeLayer();
        if (!l || !l->shape || !l->vmask) {
            if (ids.empty()) return false;
            doc_.setActive(ids.front());
            l = doc_.activeLayer();
        }
        img::Path& path = l->vmask->path;
        if (op) {
            for (size_t j = 1; j < path.subpaths.size(); ++j)
                if (path.subpaths[j].op != img::PathOp::Join) path.subpaths[j].op = *op;
        } else {
            if (l->allLocks() & (img::LockPixels | img::LockAll) || !bakes(path)) return false;
            path = img::bakePath(path);
        }
    }
    showShapePath();
    emit pixelsChanged(docRect());
    emit layersChanged();
    emit pathsChanged();
    commit(label);
    return true;
}

bool Session::fillShapePixels(const img::Path& shape, const img::ToolColor& color, const img::FillOptions& options, bool antialias, const QString& label)
{
    img::Plane* target = paintTarget();
    if (shape.empty() || !target || targetLocked() || refusedBeforeClip()) return false;
    img::Mask area = img::pathMask(shape, doc_.width(), doc_.height(), antialias);
    if (doc_.hasSelection()) area.combine(doc_.selection(), img::Mask::Op::Intersect);
    img::FillOptions o = options;
    if (grayTarget()) o.preserveTransparency = false;
    else if (doc_.activeLayer()->transparencyLocked()) o.preserveTransparency = true;
    return painted(fillTarget(*target, color, area, o), label);
}

void Session::setShapeColor(int i, const img::ToolColor& color)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).fill) return;
    img::FillContent f = *doc_.layer(i).fill;
    f.kind = img::FillContent::Kind::Solid;
    f.color = img::codedRgb(docColor(color));
    doc_.layer(i).fill = std::make_shared<const img::FillContent>(f);
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Modifier le calque de forme"));
}

void Session::setShapeFill(int i, std::optional<img::FillContent> fill)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).shape || !doc_.layer(i).fill || doc_.layer(i).pixelsLocked()) return;
    img::Layer& l = doc_.layer(i);
    if (fill ? l.fillOpacity != 0 && img::encodeFill(*fill) == img::encodeFill(*l.fill) : l.unfilled()) return;
    // Sans fond, comme à la lecture d'un PSD : une opacité de fond nulle ; un fond choisi la rend
    l.noFill = !fill;
    if (!fill) l.fillOpacity = 0;
    else {
        if (l.fillOpacity == 0) l.fillOpacity = 255;
        l.fill = std::make_shared<const img::FillContent>(std::move(*fill));
    }
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Modifier le calque de forme"));
}

Session::Recolor Session::recolorLayers(const std::vector<int>& texts, const std::vector<int>& shapes, const img::ToolColor& color, bool join)
{
    if (isTransforming()) return Recolor::None;
    if (std::ranges::any_of(texts, [this](int i) { return (doc_.layer(i).allLocks() & img::LockAll) != 0; })) return Recolor::Locked;
    const std::array<float, 3> ink = img::codedRgb(color);
    bool text = false, shape = false;
    for (const int i : texts) {
        if (!doc_.layer(i).text) continue;
        img::TextContent t = *doc_.layer(i).text;
        t.restyle(0, t.text.size(), [&](img::CharStyle& c) {
            c.color = ink;
            c.inks.reset(); // des encres d'un fichier ne valent plus
        });
        if (docText(t, doc_.layer(i).text.get()) == *doc_.layer(i).text) continue;
        setLayerText(i, t);
        text = true;
    }
    for (const int i : shapes) {
        img::Layer& l = doc_.layer(i);
        if (!l.shape || !l.fill || l.pixelsLocked()) continue;
        img::FillContent f = *l.fill;
        f.kind = img::FillContent::Kind::Solid;
        f.color = img::codedRgb(docColor(color));
        if (l.fillOpacity != 0 && img::encodeFill(f) == img::encodeFill(*l.fill)) continue;
        if (l.fillOpacity == 0) l.fillOpacity = 255; // sans fond : la couleur lui en donne un
        l.fill = std::make_shared<const img::FillContent>(std::move(f));
        shape = true;
    }
    if (!text && !shape) return Recolor::None;
    if (shape) emit pixelsChanged(docRect());
    emit layersChanged();
    if (join) amendLast();
    else commit(text ? tr("Modifier le calque de texte") : tr("Modifier le calque de forme"));
    return Recolor::Done;
}

void Session::renamePattern(const img::Pattern& previous, const std::string& name)
{
    const auto fill = [&](std::shared_ptr<const img::FillContent>& f) {
        if (!f || f->kind != img::FillContent::Kind::Pattern || f->patternName != previous.name || f->patternWidth != previous.width || f->patternHeight != previous.height || f->patternPixels != previous.rgba)
            return false;
        auto next = std::make_shared<img::FillContent>(*f);
        next->patternName = name;
        f = std::move(next);
        return true;
    };
    const auto same = [&](const img::Effect& e) { return e.pattern.name == previous.name && e.pattern.width == previous.width && e.pattern.height == previous.height && e.pattern.rgba == previous.rgba; };
    bool any = false;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        img::Layer& l = doc_.layer(i);
        any |= fill(l.fill);
        if (l.stroke) any |= fill(l.stroke->paint);
        if (l.style && std::ranges::any_of(l.style->items, same)) {
            auto style = std::make_shared<img::LayerStyle>(*l.style);
            for (img::Effect& e : style->items)
                if (same(e)) e.pattern.name = name;
            l.style = std::move(style);
            any = true;
        }
    }
    if (!any) return;
    if (!history_.canRedo() && !isTransforming()) amendLast(); // les états à rétablir restent
    else setModified(true);
    emit layersChanged();
}

void Session::setFrameStroke(int i, std::optional<img::ShapeStroke> stroke)
{
    // Barre des tâches du cadre : le contour du cadre choisi seul, pas les options de l'outil Cadre (PhotoCraft #19676)
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).frame || doc_.layer(i).stroke == stroke) return;
    doc_.layer(i).stroke = std::move(stroke);
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Définir le contour du cadre"));
}

void Session::setShapeAlignEdges(int i, bool on)
{
    if (isTransforming() || i < 0 || i >= doc_.layerCount()) return;
    auto& l = doc_.layer(i);
    if (!l.shape || l.alignEdges == on || l.pixelsLocked()) return;
    l.alignEdges = on;
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Modifier le calque de forme"));
}

void Session::setShapeStroke(int i, std::optional<img::ShapeStroke> stroke)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).shape || doc_.layer(i).stroke == stroke) return;
    doc_.layer(i).stroke = std::move(stroke);
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Modifier le calque de forme"));
}

void Session::pasteShapeAttributes(const std::vector<int>& layers, const std::shared_ptr<const img::FillContent>& fill, const std::optional<img::ShapeStroke>& stroke)
{
    if (layers.empty() || !std::ranges::all_of(layers, [this](int i) {
            return i >= 0 && i < doc_.layerCount() && doc_.layer(i).shape && doc_.layer(i).fill && !doc_.layer(i).pixelsLocked();
        })) return;
    for (const int i : layers) {
        img::Layer& l = doc_.layer(i);
        l.noFill = !fill;
        if (!fill) l.fillOpacity = 0;
        else {
            if (l.fillOpacity == 0) l.fillOpacity = 255;
            l.fill = std::make_shared<const img::FillContent>(layerFill(i, *fill));
        }
        l.stroke = stroke;
    }
    emit pixelsChanged(docRect());
    emit layersChanged();
    commit(tr("Définir le remplissage du calque de forme"));
}

void Session::resizeShape(int i, double width, double height)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).shape || !doc_.layer(i).vmask) return;
    img::Layer& l = doc_.layer(i);
    if (const img::LiveShape* live = img::liveShape(*l.vmask); live && l.vmask->linked && live->kind != img::LiveShape::Kind::Line) {
        // Forme dynamique : sa largeur et sa hauteur changent, coin haut gauche et rayons gardés (PhotoCraft)
        img::LiveShape n = *live;
        // Au centième, comme les champs ; le côté inchangé garde sa valeur exacte (PhotoCraft #22745)
        if (std::abs(width - n.rect[2]) >= 0.01) n.rect[2] = width;
        if (std::abs(height - n.rect[3]) >= 0.01) n.rect[3] = height;
        if (n.rect[2] >= 1 && n.rect[3] >= 1) editLiveShape(i, n);
        return;
    }
    const auto cb = l.vmask->path.curveBounds(); // la courbe, sans ses tangentes (PhotoCraft #33438)
    if (!cb || width < 1 || height < 1) return;
    const double w0 = (*cb)[2] - (*cb)[0], h0 = (*cb)[3] - (*cb)[1];
    if (w0 <= 1e-6 || h0 <= 1e-6 || (std::abs(w0 - width) < 0.01 && std::abs(h0 - height) < 0.01)) return;
    const double sx = width / w0, sy = height / h0;
    const img::Affine m{sx, 0, 0, sy, (*cb)[0] - sx * (*cb)[0], (*cb)[1] - sy * (*cb)[1]};
    img::transformVectorMask(l, m);
    emit pixelsChanged(docRect());
    emit pathsChanged();
    emit layersChanged();
    commit(tr("Modifier le calque de forme"));
}

// Les boutons du trait dans Propriétés visent ce calque et ses liens, indépendamment de la
// sélection multiple. Un groupe lié emporte ses enfants, une seule fois chacun.
static std::vector<int> lineFlipTargets(const img::Document& doc)
{
    const img::Layer* line = doc.activeLayer();
    if (!line || !line->shape || !line->vmask || !line->vmask->linked) return {};
    const auto* live = img::liveShape(*line->vmask);
    if (!live || !img::lineFrameSize(*live)) return {};
    std::vector<int> out;
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const auto& layer = doc.layer(i);
        const bool shares = line->shared && line->shared == layer.shared && (layer.shared.parts & img::ShareTransform) && !layer.positionLocked() && !layer.pixelsLocked();
        if (i != doc.active() && (!line->link || line->link != layer.link) && !shares) continue;
        const int start = layer.group ? doc.subtreeStart(i) : i;
        for (int k = start; k <= i; ++k) {
            const auto& member = doc.layer(k);
            if (positionLockedByUser(member) || member.pixelsLocked()) return {};
            if (!member.group) out.push_back(k);
        }
        i = start;
    }
    return out;
}

bool Session::canFlipLine() const
{
    return !isTransforming() && !lineFlipTargets(doc_).empty();
}

void Session::flipLine(img::Turn turn)
{
    if (isTransforming() || (turn != img::Turn::FlipHorizontal && turn != img::Turn::FlipVertical)) return;
    const auto targets = lineFlipTargets(doc_);
    if (targets.empty()) return;
    const img::Rect frame = img::layerFrame(*doc_.activeLayer());
    if (frame.empty()) return;
    for (int i : targets) {
        img::Layer& l = doc_.layer(i);
        if (img::layerFrame(l).empty()) continue;
        unlockBackground(l);
        img::turnLayer(l, turn, &frame, drawnMethod());
        linkMoment_.together.push_back(l.uid);
    }
    geometryChanged(docRect().size(), turnLabel(turn));
}

bool Session::resizeLine(int i, double length, double thickness)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).shape || !doc_.layer(i).vmask) return false;
    img::Layer& l = doc_.layer(i);
    const img::LiveShape* live = img::liveShape(*l.vmask);
    const auto size = live ? img::lineFrameSize(*live) : std::nullopt;
    const auto m = live ? img::lineFrameScale(*live, length, thickness) : std::nullopt;
    if (!size || !m) {
        if (const QString refusal = size && length > 0 && thickness > 0 ? lineSizeRefusal(i, length, thickness) : QString(); !refusal.isEmpty())
            emit refused(refusal);
        return false;
    }
    if (std::abs(size->first - length) < 1e-9 && std::abs(size->second - thickness) < 1e-9) return true;
    const img::Affine a{(*m)[0], (*m)[1], (*m)[2], (*m)[3], (*m)[4], (*m)[5]};
    img::mapVectorMask(*l.vmask, [&](double x, double y) { return std::pair{a.a * x + a.c * y + a.tx, a.b * x + a.d * y + a.ty}; });
    emit pixelsChanged(docRect());
    emit pathsChanged();
    emit layersChanged();
    // « Mettre à l'échelle les tracés » quand le trait reste dynamique (PhotoCraft), sinon « Modifier la forme »
    commit(img::liveShape(*l.vmask) ? tr("Mettre à l'échelle les tracés") : tr("Modifier la forme"));
    return true;
}

QString Session::lineSizeRefusal(int i, double length, double thickness) const
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).vmask) return {};
    const img::LiveShape* live = img::liveShape(*doc_.layer(i).vmask);
    const auto least = live ? img::lineFrameMinSize(*live) : std::nullopt;
    if (!least || !live->arrows() || (length >= least->first * (1 - 1e-9) && thickness >= least->second * (1 - 1e-9))) return {};
    const auto shown = [](double v) { return QLocale().toString(std::ceil(v * 100 - 1e-6) / 100, 'f', 2); };
    return tr("Un trait à pointes ne peut pas être plus court que %1 px ni plus fin que %2 px.").arg(shown(least->first), shown(least->second));
}

// first : les sous-tracés d'avant restent (le composant ajouté en dernier, seul encadré)
bool Session::scaleShapes(const std::vector<int>& layers, const img::Affine& m, size_t first)
{
    for (int i : layers) {
        const img::Layer& l = doc_.layer(i);
        if (!l.shape || !l.vmask || positionLockedByUser(l) || l.pixelsLocked()) return false;
    }
    const auto map = [&](double x, double y) { return std::pair{m.a * x + m.c * y + m.tx, m.b * x + m.d * y + m.ty}; };
    for (int i : layers) {
        img::VectorMask& mask = *doc_.layer(i).vmask;
        if (first == 0) {
            img::mapVectorMask(mask, map);
            carryLinkedMasks(doc_.layer(i), m);
        } else {
            img::Path part;
            auto& all = mask.path.subpaths;
            const auto from = all.begin() + static_cast<std::ptrdiff_t>(std::min(first, all.size()));
            part.subpaths.assign(from, all.end());
            img::mapPath(part, map);
            std::ranges::copy(part.subpaths, from);
        }
    }
    emit pixelsChanged(docRect());
    emit pathsChanged();
    emit layersChanged();
    commit(tr("Transformer le tracé"));
    return true;
}

// Les masques de fusion liés suivent la forme que son cadre transforme (PhotoCraft #33981)
void Session::carryLinkedMasks(img::Layer& l, const img::Affine& m) const
{
    if (!l.mask) return;
    const img::Resample method = img::freeTransformMaskMethod(doc_, drawnMethod().value_or(img::Resample::BicubicAutomatic));
    l.mask->eachLinked([&](img::LayerMask& one) { img::transformMask(one, m, method); });
}

bool Session::dragLine(int i, const img::LiveShape& line, bool turned)
{
    img::Layer& l = doc_.layer(i);
    if (!l.shape || !l.vmask || positionLockedByUser(l) || l.pixelsLocked()) return false;
    if (const img::LiveShape* was = img::liveShape(*l.vmask))
        if (const auto m = img::lineResizeMap(*was, line, turned)) carryLinkedMasks(l, {(*m)[0], (*m)[1], (*m)[2], (*m)[3], (*m)[4], (*m)[5]});
    img::setLiveShape(*l.vmask, line);
    emit pixelsChanged(docRect());
    emit pathsChanged();
    emit layersChanged();
    commit(tr("Transformer le tracé"));
    return true;
}

bool Session::editShapeCorners(const std::vector<std::pair<int, img::LiveShape>>& edits)
{
    if (edits.empty()) return true;
    for (const auto& [i, s] : edits) {
        const img::Layer& l = doc_.layer(i);
        if (!l.shape || !l.vmask || positionLockedByUser(l) || l.pixelsLocked()) return false;
    }
    for (const auto& [i, s] : edits) img::setLiveShape(*doc_.layer(i).vmask, s);
    emit pixelsChanged(docRect());
    emit pathsChanged();
    emit layersChanged();
    const bool triangles = std::ranges::all_of(edits, [](const auto& e) { return e.second.kind == img::LiveShape::Kind::Triangle; });
    commit(triangles ? tr("Modifier le triangle arrondi") : tr("Modifier la forme"));
    return true;
}

bool Session::editLiveShape(int i, const img::LiveShape& s)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).shape || !doc_.layer(i).vmask) return false;
    img::Layer& l = doc_.layer(i);
    const img::LiveShape* live = img::liveShape(*l.vmask);
    const bool line = s.kind == img::LiveShape::Kind::Line;
    if (!live || live->kind != s.kind || (!line && (s.rect[2] < 1 || s.rect[3] < 1))) return false;
    if (*live == s) return true;
    img::LiveShape n = s;
    for (double& r : n.radii) r = std::clamp(r, 0.0, 150000.0);
    n.cornerRadius = std::clamp(n.cornerRadius, 0.0, 150000.0);
    n.sides = std::clamp(n.sides, 3, 100);
    n.starRatio = std::clamp(n.starRatio, 0.01, 1.0);
    n.weight = std::max(n.weight, 0.0);
    // Libellés de PhotoCraft (edit_history_name) quand un seul réglage change, sinon « Modifier la forme »
    img::LiveShape only = *live;
    QString label = tr("Modifier la forme");
    const bool polygon = live->kind == img::LiveShape::Kind::Polygon && live->starRatio >= 1;
    only.cornerRadius = n.cornerRadius;
    if (only == n && n.cornerRadius != live->cornerRadius) {
        if (live->kind == img::LiveShape::Kind::Triangle) label = tr("Modifier le triangle arrondi");
        else if (polygon) label = tr("Modifier le polygone arrondi");
    }
    only = *live;
    only.sides = n.sides;
    if (only == n && n.sides != live->sides && polygon) label = tr("Modifier les côtés du polygone");
    if (line) {
        only = *live;
        only.from = n.from;
        only.to = n.to;
        if (only == n && img::lineAngle(*live) != img::lineAngle(n)) label = tr("Modifier l’angle du trait");
    }
    const auto arrow = [&](auto field, const QString& name) {
        img::LiveShape o = *live;
        o.*field = n.*field;
        if (o == n && n.*field != live->*field && live->kind == img::LiveShape::Kind::Line) label = name;
    };
    arrow(&img::LiveShape::arrowStart, tr("Modifier la pointe de départ"));
    arrow(&img::LiveShape::arrowEnd, tr("Modifier la pointe d'arrivée"));
    arrow(&img::LiveShape::arrowWidth, tr("Modifier la largeur des pointes"));
    arrow(&img::LiveShape::arrowLength, tr("Modifier la longueur des pointes"));
    arrow(&img::LiveShape::arrowConcavity, tr("Modifier la concavité des pointes"));
    img::setLiveShape(*l.vmask, n);
    emit pixelsChanged(docRect());
    emit pathsChanged();
    emit layersChanged();
    commit(label);
    return true;
}

// Le dialogue travaille sur une copie de la pile. L'historique ne reçoit que le résultat validé.
void Session::commitFilterLayer(img::Document edited, bool created, const QString& label)
{
    if (created) {
        if (doc_.hasSelection()) lastSelection_ = doc_.selection();
        setEditingFilterMask(false);
        editingMask_ = true;
    }
    doc_ = std::move(edited);
    commit(label);
    emit layersChanged();
    if (created) emit selectionChanged();
    emit pixelsChanged(docRect());
}

void Session::setLayerAdjustment(int i, const img::Adjustment& adj)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).adjustment) return;
    img::Adjustment next = adj;
    const img::Adjustment& base = *doc_.layer(i).adjustment;
    if (next.needsGrainSeed() && next.grainSeed == 0) {
        if (base.kind == next.kind && base.grainSeed != 0) next.grainSeed = base.grainSeed;
        else if (base.kind != next.kind || !base.needsGrainSeed()) {
            int& seed = firstGrainSeeds_[doc_.layer(i).uid];
            if (!seed) seed = img::nextGrainSeed();
            next.grainSeed = seed;
        }
    }
    doc_.layer(i).adjustment = std::make_shared<const img::Adjustment>(next);
    emit pixelsChanged(docRect());
}

bool Session::filterKeepsAlpha() const
{
    const img::Layer* layer = doc_.activeLayer();
    return grayTarget() || !layer || layer->transparencyLocked();
}

int Session::filterPlanes() const
{
    if (grayTarget()) return 1;
    const img::Layer* layer = doc_.activeLayer();
    return layer && layer->background ? 3 : 4;
}

void Session::floatActiveBackground()
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->background || grayTarget()) return;
    unlockBackground(*layer);
    emit layersChanged();
}

void Session::addLayerQuiet(const QString& name)
{
    doc_.addLayer(name.toStdString(), {}, img::Document::Edited);
    emit layersChanged();
}

bool Session::applyFilterNow(const Filter& filter, const QString& label, bool layerCopy, const std::optional<img::Displacement>& displacement)
{
    if (diagnostics::enabled()) diagnostics::record("filter.apply", this, nullptr, {{"layerCopy", layerCopy}, {"smart", smartFilterPending()}});
    if (capturing_) {
        captured_ = filter;
        return false;
    }
    finishLate();
    if (later_ && !layerCopy && !smartPreview_ && smartFilterPending() && smartFilterTarget()) {
        const img::Layer& target = doc_.layer(doc_.active());
        if (auto before = resolvedForLate(target)) {
            auto late = std::make_unique<Late>();
            late->layer = target.uid;
            late->render = smartRender(std::move(*before), filter, displacement);
            late->keep = [this, label, replace = smartReplace_, values = smartValues_](int i, const img::Layer& made) {
                showSmartFilters(i, made);
                if (i != doc_.active()) doc_.setActive(i);
                keepSmartFilter(label, replace, values);
            };
            late->again = [this, label, filter, displacement, command = smartCommand_, name = smartName_, replace = smartReplace_, values = smartValues_](int i) {
                if (i != doc_.active()) doc_.setActive(i);
                beginSmartFilter(command, replace, name);
                setSmartFilterValues(values);
                applyFilterNow(filter, label, false, displacement);
                endSmartFilter();
            };
            if (startLate(std::move(late))) return true;
        }
    }
    if (!layerCopy && smartFilterPreview(filter, displacement)) return endSmartPreview(true, label);
    if (!canAdjust(layerCopy) || (!layerCopy && filterMaskKept())) return false;
    if (layerCopy) {
        previewFilter(filter);
        return endPreview(true, label, true);
    }
    if (allInks()) return eachInk([&] { return painted(filter(*paintTarget(), doc_.bounds(), doc_.selection()), label); });
    return changeTarget(filter, label);
}

// L'état présent est celui de l'historique, sans préparatif (calque ajouté, arrière-plan détaché) qu'un abandon laisserait
bool Session::changesTargetLate() const
{
    const img::Layer* layer = doc_.activeLayer();
    const img::Layer* kept = layer ? history_.currentLayer(layer->uid) : nullptr;
    return later_ && bigEnoughForLate() && !allInks() && !capturing_ && !smartFilterPending() && !editingFilterMask() && kept &&
           kept->background == layer->background;
}

// Le même calcul sur la cible d'une copie du document, que la fenêtre n'attend pas ; il ne lit pas la session
bool Session::changeTarget(const Filter& filter, const QString& label)
{
    if (previewing() || !changesTargetLate()) return painted(filter(*paintTarget(), doc_.bounds(), doc_.selection()), label);
    struct Made {
        img::Plane plane;
        img::Rect changed;
    };
    const auto made = std::make_shared<Made>();
    const auto kept = std::make_shared<bool>(false);
    // Le calque de la commande, même si un autre devient actif d'ici là ; ses réglages de couleur, même si le calcul est à refaire
    const uint64_t uid = doc_.activeLayer()->uid;
    const int channel = alphaTarget();
    const bool mask = editingMask();
    const auto indexOf = [uid](const img::Document& doc) {
        for (int i = 0; i < doc.layerCount(); ++i)
            if (doc.layer(i).uid == uid) return i;
        return -1;
    };
    changeWhole(label, [made, filter, indexOf, channel, mask, color = img::coverageColor(doc_.color.format.sample), colors = img::colorSettings()](img::Document& doc) {
        const img::ColorSettingsScope scope(colors);
        const int layerAt = indexOf(doc);
        if (layerAt < 0) return false;
        if (layerAt != doc.activeOrNone()) doc.setActive(layerAt);
        img::Plane* target = nullptr;
        if (channel >= 0) {
            if (channel < static_cast<int>(doc.channels.size())) target = &doc.channels[static_cast<size_t>(channel)].plane;
            if (target && target->pixels.color() != color) target->pixels.setColor(color);
        } else if (img::Layer* layer = doc.activeLayer()) {
            target = mask ? static_cast<img::Plane*>(doc.chosenMask()) : layer->hasPixels() ? layer : nullptr;
        }
        if (!target) return false;
        made->changed = filter(*target, doc.bounds(), doc.selection());
        made->plane = *target;
        return !made->changed.empty();
    }, [this, made, kept, label, indexOf, channel, mask](const img::Document&) {
        if (const int layerAt = indexOf(doc_); layerAt < 0) return;
        else if (layerAt != doc_.activeOrNone()) setActiveLayer(layerAt);
        if (channel != alphaTarget()) selectChannel(channel < 0 ? -1 : img::alphaBase(doc_) + channel, false);
        if (channel < 0 && mask != editingMask()) setEditingMask(mask);
        img::Plane* target = paintTarget();
        if (!target) return;
        *target = std::move(made->plane);
        *kept = painted(made->changed, label);
    });
    return *kept || isWholeLate();
}

bool Session::adjust(const img::Adjustment& adj, const QString& label)
{
    if (diagnostics::enabled()) diagnostics::record("adjustment.apply", this, nullptr, diagnostics::adjustment(adj));
    if (!canAdjust() || filterMaskKept()) return false;
    // Sur un objet dynamique (ou rejoué), le réglage devient un filtre dynamique (PhotoCraft adjust_as_smart_filter)
    if (capturing_ || smartFilterPending())
        return applyFilterNow([adj](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::applyAdjustment(p, doc, adj, sel); }, label);
    return changeTarget([adj](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::applyAdjustment(p, doc, adj, sel); }, label);
}

bool Session::equalize(bool wholeLayer)
{
    if (!canAdjust() || filterMaskKept()) return false;
    if (capturing_ || smartFilterPending())
        return applyFilterNow([wholeLayer](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::equalize(p, doc, sel, wholeLayer); }, tr("Egaliser"));
    return changeTarget([wholeLayer](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::equalize(p, doc, sel, wholeLayer); }, tr("Egaliser"));
}

void Session::previewAdjustment(const img::Adjustment& adj)
{
    if (diagnostics::enabled()) diagnostics::record("adjustment.preview", this, nullptr, diagnostics::adjustment(adj));
    previewFilter([adj](img::Plane& p, const img::Rect& doc, const img::Mask& sel) { return img::applyAdjustment(p, doc, adj, sel); });
}

void Session::previewFilter(const Filter& filter)
{
    if (allInks() && !capturing_ && !smartFilterPending()) {
        auto inks = beginInkPreview();
        img::Rect changed;
        for (auto& ink : inks) changed = changed.united(filter(ink, doc_.bounds(), doc_.selection()));
        showInkPreview(std::move(inks), changed);
        return;
    }
    if (!previewing()) diagnostics::record("filter.preview", this);
    if (capturing_) {
        captured_ = filter;
        return;
    }
    if (smartFilterPreview(filter)) return;
    if (!canAdjust()) return;
    img::Plane& target = *paintTarget();
    if (!preview_) preview_ = Preview{target.pixels, {}};
    else target.pixels = preview_->pixels; // repart des pixels d'avant (tuiles partagées : sans copie)
    const img::Rect changed = filter(target, doc_.bounds(), doc_.selection());
    emit pixelsChanged(toQRect(preview_->shown.united(changed)));
    preview_->shown = changed;
}

std::vector<img::Plane> Session::beginInkPreview()
{
    if (capturing_ || smartFilterPending() || !allInks() || !canAdjust()) return {};
    if (!preview_) {
        diagnostics::record("filter.preview", this);
        preview_ = Preview{paintTarget()->pixels, {}};
        for (const auto& c : doc_.channels) inksBefore_.push_back(c.plane.pixels);
    }
    if (inksBefore_.size() != doc_.channels.size()) return {};
    std::vector<img::Plane> inks;
    for (size_t k = 0; k < doc_.channels.size(); ++k) {
        const auto& c = doc_.channels[k];
        if (!c.spot) continue;
        inks.push_back({c.plane.x, c.plane.y, inksBefore_[k]});
        inks.back().pixels.setColor(img::coverageColor(doc_.color.format.sample));
    }
    return inks;
}

void Session::showInkPreview(std::vector<img::Plane> inks, const img::Rect& changed)
{
    if (!preview_ || !allInks() || inksBefore_.size() != doc_.channels.size() || int(inks.size()) != inkCount()) return;
    size_t i = 0;
    for (auto& c : doc_.channels)
        if (c.spot) c.plane.pixels = std::move(inks[i++].pixels);
    emit pixelsChanged(toQRect(preview_->shown.united(changed)));
    preview_->shown = changed;
}

std::optional<img::Plane> Session::beginLivePreview()
{
    if (capturing_ || smartFilterPending() || !canAdjust() || allInks()) return std::nullopt;
    if (!previewing()) diagnostics::record("filter.preview", this);
    if (!preview_) preview_ = Preview{paintTarget()->pixels, {}};
    return paintTargetBeforePreview();
}

void Session::setActiveLayerOnly(bool on)
{
    if (on == activeLayerOnly_) return;
    activeLayerOnly_ = on;
    emit activeLayerOnlyChanged();
}

void Session::showLivePreview(const img::TileBuffer& pixels, const img::Rect& changed)
{
    img::Plane* target = preview_ ? paintTarget() : nullptr;
    if (!target) return;
    target->pixels = pixels;
    emit pixelsChanged(toQRect(preview_->shown.united(changed)));
    preview_->shown = changed;
}

img::Document Session::documentBeforePreview()
{
    if (smartPreview_) {
        img::Document d = doc_;
        img::Layer& l = d.layer(d.active());
        l.smart = smartPreview_->smart;
        l.pixels = smartPreview_->pixels;
        l.x = smartPreview_->x;
        l.y = smartPreview_->y;
        return d;
    }
    img::Plane* target = preview_ ? paintTarget() : nullptr;
    if (!target) return doc_;
    if (!inksBefore_.empty()) {
        img::Document d = doc_;
        for (size_t k = 0; k < std::min(d.channels.size(), inksBefore_.size()); ++k) d.channels[k].plane.pixels = inksBefore_[k];
        return d;
    }
    // Tuiles partagées : l'échange ne copie rien
    std::swap(target->pixels, preview_->pixels);
    img::Document d = doc_;
    std::swap(target->pixels, preview_->pixels);
    return d;
}

void Session::beginFlatPreview()
{
    flatSaved_ = doc_;
    if (doc_.layerCount() > 1 || !doc_.layer(0).background) doc_.flatten(tr("Arrière-plan").toStdString());
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
}

void Session::endFlatPreview(bool keep)
{
    if (!flatSaved_) return;
    if (!keep) {
        doc_ = std::move(*flatSaved_);
        emit layersChanged();
        emit pixelsChanged(docRect());
    }
    flatSaved_.reset();
}

void Session::hidePreview()
{
    if (smartPreview_) {
        img::Layer& l = doc_.layer(doc_.active());
        const img::Rect was = l.bounds();
        l.smart = smartPreview_->smart;
        l.pixels = smartPreview_->pixels;
        l.x = smartPreview_->x;
        l.y = smartPreview_->y;
        emit pixelsChanged(toQRect(was.united(l.bounds())));
        return;
    }
    if (!preview_) return;
    img::Plane* target = paintTarget();
    if (!target) {
        preview_.reset();
        return;
    }
    target->pixels = preview_->pixels;
    restoreInks();
    emit pixelsChanged(toQRect(preview_->shown));
}

void Session::restoreInks()
{
    for (size_t k = 0; k < std::min(doc_.channels.size(), inksBefore_.size()); ++k) doc_.channels[k].plane.pixels = inksBefore_[k];
}

bool Session::endPreview(bool keep, const QString& label, bool layerCopy)
{
    if (previewing()) diagnostics::record(keep ? "preview.accept" : "preview.cancel", this);
    if (capturing_) return false;
    if (smartPreview_) return endSmartPreview(keep, label);
    if (!preview_) return false;
    img::Plane* target = paintTarget();
    const img::Rect shown = preview_->shown;
    if (!target || !keep || shown.empty()) {
        if (target) target->pixels = preview_->pixels;
        restoreInks();
        inksBefore_.clear();
        preview_.reset();
        emit pixelsChanged(toQRect(shown));
        return false;
    }
    if (layerCopy) {
        const int source = doc_.active();
        const int copy = doc_.duplicateLayer(source);
        img::Layer& original = doc_.layer(source);
        original.pixels = std::move(preview_->pixels);
        // Une seule version visible pour ne pas cumuler transparence, masques et styles.
        // Un arrière-plan opaque et ordinaire peut rester visible pour doser la copie.
        if (!original.background || original.style || !original.advanced.isDefault() || original.opacity != 255
            || original.fillOpacity != 255 || original.mask || original.vmask || original.blend != img::BlendMode::Normal)
            original.visible = false;
        QString name = label;
        if (name.endsWith(QStringLiteral("…"))) name.chop(1);
        doc_.layer(copy).name = name.toStdString();
    }
    preview_.reset();
    inksBefore_.clear();
    return painted(shown, label);
}

bool Session::refusedBeforeClip(bool pixels)
{
    const img::Layer* layer = doc_.activeLayer();
    const std::string why = !layer || (!pixels && grayTarget()) ? std::string() : img::videoPaintRefusal(doc_, *layer);
    if (why.empty()) return !pixels && filterMaskKept();
    emit refused(QString::fromStdString(why));
    return true;
}

bool Session::targetLocked() const
{
    const img::Layer* layer = doc_.activeLayer();
    if (editingDynamicMask()) return true; // ses valeurs se calculent d'après l'image
    if (editingMask()) return maskLocked(); // le verrou des pixels laisse le masque, « Tout verrouiller » non (PhotoCraft)
    if (appliesImage_ && layer && !(layer->groupLocks & (img::LockPixels | img::LockAll))) return false;
    return layer && !grayTarget() && layer->pixelsLocked();
}

void Session::previewBlend(std::optional<img::BlendMode> mode)
{
    bool changed = false;
    for (const auto& [uid, was] : std::exchange(blendBefore_, {}))
        for (int i = 0; i < doc_.layerCount(); ++i)
            if (img::Layer& l = doc_.layer(i); l.uid == uid && l.blend != was) l.blend = was, changed = true;
    if (mode && !floating_) {
        const std::vector<int> layers = doc_.selectedLayers();
        for (const int i : layers) {
            img::Layer& l = doc_.layer(i);
            if ((l.background && layers.size() > 1) || (l.allLocks() & img::LockAll) || l.blend == *mode || (*mode == img::BlendMode::PassThrough && !l.group)) continue;
            blendBefore_.emplace_back(l.uid, l.blend);
            l.blend = *mode;
            changed = true;
        }
    }
    if (changed) emit pixelsChanged(docRect());
}

void Session::setSelectedBlend(img::BlendMode mode)
{
    previewBlend(std::nullopt);
    const bool several = doc_.selectedLayers().size() > 1;
    bool changed = false;
    for (int i : doc_.selectedLayers()) {
        img::Layer& l = doc_.layer(i);
        if (l.background && several) continue; // avec d'autres, le Fond reste comme il est (PhotoCraft #31406)
        if ((l.allLocks() & img::LockAll) || l.blend == mode || (mode == img::BlendMode::PassThrough && !l.group)) continue;
        unlockBackground(l);
        l.blend = mode;
        changed = true;
    }
    if (!changed) return;
    commitUnderBox(tr("Mode de fusion"));
    emit layersChanged();
    emit pixelsChanged(docRect());
}

// Pendant une transformation, l'opacité et le fond réglés dans le panneau vont aussi aux originaux que la boîte garde : son
// aperçu les montre aussitôt, dans la pile (PhotoCraft #20038)
void Session::carryUnderBox()
{
    if (!floating_ || floating_->outline || floating_->ofPath()) return;
    Floating& f = *floating_;
    f.inPlace = true;
    const auto carry = [this](img::Layer& kept, const img::Layer& l) {
        if (kept.background && !l.background) unlockBackground(kept);
        kept.opacity = l.opacity;
        if (kept.fillOpacity != l.fillOpacity) kept.setFillOpacity(l.fillOpacity);
    };
    carry(f.original, doc_.layer(f.layer));
    for (size_t k = 0; k < f.members.size(); ++k) carry(f.originals[k], doc_.layer(f.members[k]));
}

img::Document Session::restingDocument() const
{
    img::Document doc = doc_;
    if (!floating_ || floating_->outline || floating_->ofPath()) return doc;
    const Floating& f = *floating_;
    if (f.members.empty()) {
        if (f.layer >= 0 && f.layer < doc.layerCount()) doc.layer(f.layer) = f.original;
    } else {
        for (size_t k = 0; k < f.members.size(); ++k) doc.layer(f.members[k]) = f.originals[k];
    }
    return doc;
}

bool Session::inBox(int i) const
{
    return floating_ && !floating_->outline && !floating_->ofPath() && (floating_->members.empty() ? i == floating_->layer : std::ranges::count(floating_->members, i) > 0);
}

Session::HeaderHold Session::headerHold(bool boxChanged) const
{
    HeaderHold hold;
    if (!floating_) return hold;
    hold.rows = true;
    const Floating& f = *floating_;
    if (f.outline || f.ofPath() || f.maskOnly || f.layer < 0 || f.layer >= doc_.layerCount()) return hold;
    const auto live = [](const img::Layer& l) { return l.shape && l.vmask && img::liveShape(*l.vmask); };
    if (live(f.original) || std::ranges::any_of(f.originals, live)) return {true, true, true, true, true};
    if (!boxChanged) return hold;
    const img::Layer& l = f.original;
    const bool linked = l.smart && l.smart->linked();
    const bool pixels = l.hasPixels() && !l.group && !l.smart && !l.fill && !l.shape && !l.adjustment && !l.filterLayer && !l.frame;
    if (l.text || pixels || linked) hold.filter = hold.locks = true;
    hold.fill = linked;
    return hold;
}

// Une étape d'historique sans fermer la boîte de transformation ouverte
void Session::commitUnderBox(const QString& label, img::History::Change change)
{
    if (floating_ && !floating_->outline && !floating_->ofPath()) {
        // Pendant une transformation, les pixels déplacés sont retirés de la pile, ou les calques masqués.
        // Garder le réglage sur les originaux et enregistrer ceux-ci, sans déplacer ni fermer la boîte.
        Floating& f = *floating_;
        f.inPlace = true; // l'aperçu doit maintenant se fondre dans les calques de dessous
        // Remettre ensuite uniquement les pixels retirés ou les calques masqués. Les autres calques gardent
        // les modifications propagées par « Lier par propriété » pendant la validation.
        if (f.members.empty()) {
            img::Layer& l = doc_.layer(f.layer);
            if (!l.background) unlockBackground(f.original);
            f.original.blend = l.blend;
            f.original.opacity = l.opacity;
            f.original.locks = l.locks;
            if (f.original.fillOpacity != l.fillOpacity) f.original.setFillOpacity(l.fillOpacity);
            if (!placement_) { // le placement d'une image attend toujours sa validation
                img::Layer rest = std::exchange(l, f.original);
                commit(label, change);
                f.original = std::exchange(doc_.layer(f.layer), std::move(rest));
            }
        } else {
            for (size_t k = 0; k < f.members.size(); ++k) doc_.layer(f.members[k]).visible = f.originals[k].visible;
            if (!placement_) commit(label, change);
            f.original = doc_.layer(f.layer);
            for (size_t k = 0; k < f.members.size(); ++k) {
                img::Layer& l = doc_.layer(f.members[k]);
                f.originals[k] = l;
                l.visible = false;
            }
        }
    } else commit(label, change);
}

void Session::setSelectedOpacity(int percent)
{
    const bool several = doc_.selectedLayers().size() > 1;
    const auto v = static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
    bool changed = false, unlocked = false;
    for (int i : doc_.selectedLayers()) {
        img::Layer& l = doc_.layer(i);
        if (l.background && several) continue; // avec d'autres, le Fond reste comme il est (PhotoCraft #31406)
        if ((l.allLocks() & img::LockAll) || l.opacity == v) continue;
        if (l.background) {
            unlockBackground(l);
            unlocked = true;
        }
        l.opacity = v;
        changed = true;
    }
    if (changed) carryUnderBox();
    if (unlocked) emit layersChanged();
    if (changed) emit pixelsChanged(docRect());
}

void Session::setSelectedFillOpacity(int percent)
{
    const bool several = doc_.selectedLayers().size() > 1;
    const auto v = static_cast<uint8_t>(qBound(0, percent, 100) * 255 / 100);
    bool changed = false, unlocked = false;
    for (int i : doc_.selectedLayers()) {
        img::Layer& l = doc_.layer(i);
        if (l.background && several) continue; // avec d'autres, le Fond reste comme il est (PhotoCraft #31406)
        if ((l.allLocks() & img::LockAll) || l.group || l.fillOpacity == v) continue;
        if (l.background) {
            unlockBackground(l);
            unlocked = true;
        }
        l.setFillOpacity(v);
        changed = true;
    }
    if (changed) carryUnderBox();
    if (unlocked) emit layersChanged();
    if (changed) emit pixelsChanged(docRect());
}

void Session::setSelectedLocks(uint8_t mask, uint8_t values)
{
    if (doc_.color.format.mode == img::ColorMode::Indexed) return; // aucun verrou en Couleurs indexées (PhotoCraft #17606)
    if (mask & values & img::LockAll) emit aboutToLockAll();
    // Avec un groupe et un calque choisis, Position ne va qu'au calque ; l'ôter atteint aussi le groupe (PhotoCraft #30764)
    std::vector<int> skipped;
    if (mask & values & img::LockPosition) {
        bool plain = false;
        for (int i : doc_.selectedLayers()) {
            bool inside = false;
            for (int p = doc_.parentOf(i); p >= 0 && !inside; p = doc_.parentOf(p)) inside = doc_.isSelected(p);
            if (inside) continue;
            if (doc_.layer(i).group) skipped.push_back(i);
            else plain = true;
        }
        if (!plain) skipped.clear();
    }
    bool changed = false;
    for (int i : doc_.selectedLayers()) {
        img::Layer& l = doc_.layer(i);
        if (l.background) continue;
        const uint8_t own = std::ranges::count(skipped, i) ? mask & ~img::LockPosition : mask;
        uint8_t locks = (l.locks & ~own) | (values & own);
        if (locks & own & (img::LockPixels | img::LockTransparency) && locks & img::LockPixels) locks &= ~img::LockTransparency; // les pixels le comprennent (PhotoCraft #4892)
        if (locks == l.locks) continue;
        l.locks = locks;
        changed = true;
    }
    if (!changed) return;
    emit layersChanged();
    commitUnderBox(tr("Verrouillage du calque")); // la boîte ouverte garde ses pixels hors de la pile
}

void Session::unlockLayer(int i)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).locks || doc_.color.format.mode == img::ColorMode::Indexed) return;
    doc_.layer(i).locks = 0;
    emit layersChanged();
    commit(tr("Verrouillage du calque"));
}

// Ctrl+/ (PhotoCraft #30765) : Tout remplace les verrous, ou tous partent si le calque choisi le plus haut l'a déjà. Un groupe seul,
// ou un groupe avec un calque, ne change que Tout
std::optional<std::pair<uint8_t, uint8_t>> Session::lockToggle() const
{
    std::vector<int> chosen;
    for (int i : doc_.selectedLayers())
        if (!doc_.layer(i).background) chosen.push_back(i);
    if (chosen.empty() || doc_.color.format.mode == img::ColorMode::Indexed) return std::nullopt;
    int roots = 0, groups = 0;
    for (int i : chosen) {
        bool inside = false;
        for (int p = doc_.parentOf(i); p >= 0 && !inside; p = doc_.parentOf(p)) inside = doc_.isSelected(p);
        if (inside) continue;
        ++roots;
        if (doc_.layer(i).group) ++groups;
    }
    if (groups && (roots == 1 || groups < roots)) {
        const bool all = std::ranges::all_of(chosen, [&](int i) { return (doc_.layer(i).locks & img::LockAll) != 0; });
        return std::pair<uint8_t, uint8_t>{img::LockAll, all ? 0 : img::LockAll};
    }
    return std::pair<uint8_t, uint8_t>{0xff, doc_.layer(chosen.back()).locks & img::LockAll ? 0 : img::LockAll};
}

void Session::setLayerLocks(int i, uint8_t locks)
{
    if (i < 0 || i >= doc_.layerCount() || doc_.layer(i).background || doc_.layer(i).locks == locks) return;
    doc_.layer(i).locks = locks;
    emit layersChanged();
    commit(tr("Verrouillage du calque"));
}

void Session::setHistoryLimit(int states)
{
    if (history_.limit() == states) return;
    history_.setLimit(states);
    emit historyChanged();
}

// ---------------------------------------------------------------- arrière-plan

// Les cartes de Dispersion prises dans l'arrière-plan suivent le calque qu'il devient, et l'inverse
static void retargetLinks(img::Document& doc, uint64_t from, uint64_t to)
{
    if (!img::hasDisplaceLinks(doc) && !img::hasDepthLinks(doc)) return;
    std::vector<img::Layer> layers = doc.layers();
    img::remapDisplaceLinks(layers, {{from, to}});
    for (int i = 0; i < doc.layerCount(); ++i) doc.layer(i) = std::move(layers[static_cast<size_t>(i)]);
}

void Session::layerFromBackground(const QString& name, img::BlendMode mode, int opacity)
{
    img::Layer* layer = doc_.activeLayer();
    if (!layer || !layer->background) return;
    // Un nouvel identifiant : une source d'historique d'avant ne correspond plus au calque (PhotoCraft #12621)
    backgroundUid_ = layer->uid;
    layer->renameUid(fromBackgroundUid_ = img::newLayerUid());
    retargetLinks(doc_, backgroundUid_, layer->uid);
    layer->background = false;
    layer->name = name.toStdString();
    layer->blend = mode;
    layer->opacity = static_cast<uint8_t>(std::clamp(opacity, 0, 100) * 255 / 100);
    const bool hidden = !std::exchange(layer->visible, true); // un arrière-plan masqué se montre (PhotoCraft #14822)
    emit layersChanged();
    if (hidden || mode != img::BlendMode::Normal || opacity < 100) emit pixelsChanged(docRect());
    commit(tr("Calque d'après l'arrière-plan"));
}

bool Session::backgroundFromLayer(img::Rgba8 fill)
{
    if (!img::makeBackground(doc_, doc_.active(), fill)) return false;
    doc_.layer(0).name = tr("Arrière-plan").toStdString();
    // L'ancien arrière-plan rend son identifiant s'il est libre (PhotoCraft #17804)
    if (backgroundUid_ && std::ranges::none_of(doc_.layers(), [this](const img::Layer& l) { return l.uid == backgroundUid_; })) {
        const uint64_t was = doc_.layer(0).uid;
        doc_.layer(0).renameUid(backgroundUid_);
        retargetLinks(doc_, was, backgroundUid_);
    }
    editingMask_ = false;
    emit layersChanged();
    emit pixelsChanged(docRect());
    commit(tr("Convertir en arrière-plan")); // PhotoCraft #17305
    return true;
}

// ---------------------------------------------------------------- filtres dynamiques

bool Session::smartFilterTarget() const
{
    const img::Layer* l = doc_.activeLayer();
    return l && l->smart && alphaTarget() < 0 && !editingMask() && !(l->allLocks() & img::LockAll);
}

bool Session::takesSmartFilter() const { return smartFilterTarget() && !doc_.activeLayer()->pixelsLocked(); }

void Session::beginSmartFilter(const QString& command, int replace, const QString& name)
{
    finishLate();
    smartCommand_ = command;
    smartName_ = name;
    smartReplace_ = replace;
    smartValues_.clear();
}

std::optional<img::Plane> Session::filterInput()
{
    const auto* target = paintTarget();
    if (!target) return {};
    if (!smartFilterPending() || !smartFilterTarget()) return *target;
    // Dans la boîte du filtre, montrer son entrée sans appliquer deux fois la pile ou le masque.
    return smartInput(smartLayerBefore(), doc_.bounds(), smartReplace_);
}

std::optional<std::vector<std::string>> Session::editedFilterValues() const
{
    const img::Layer* l = doc_.activeLayer();
    if (!smartFilterPending() || !l || !l->smart || smartReplace_ < 0 || size_t(smartReplace_) >= l->smart->filters.size()) return {};
    return img::smartFilterValues(smartLayerBefore(), smartReplace_);
}

std::optional<img::Displacement> Session::editedDisplacement() const
{
    const img::Layer* l = doc_.activeLayer();
    if (!smartFilterPending() || !l || !l->smart || smartReplace_ < 0 || size_t(smartReplace_) >= l->smart->filters.size()) return {};
    const auto& f = l->smart->filters[size_t(smartReplace_)];
    return f.displacement ? f.displacement : img::psd::pendingDisplacement(f);
}

img::Layer Session::smartLayerBefore() const
{
    img::Layer l = doc_.layer(doc_.active());
    if (smartPreview_) {
        l.smart = smartPreview_->smart;
        l.pixels = smartPreview_->pixels;
        l.x = smartPreview_->x;
        l.y = smartPreview_->y;
    }
    return l;
}

std::function<img::Layer()> Session::smartRender(img::Layer before, const Filter& filter, const std::optional<img::Displacement>& displacement) const
{
    return [l = std::move(before), canvas = doc_.bounds(), selection = doc_.selection(), replace = smartReplace_, command = smartCommand_.toStdString(),
            name = smartName_.toStdString(), filter, displacement]() mutable {
        img::editSmartFilters(l, canvas, [&](img::SmartObject& sm) {
            img::SmartFilter f;
            f.command = command;
            f.name = name;
            if (displacement) f.displacement = displacement;
            else f.fn = filter;
            if (replace >= 0 && replace < static_cast<int>(sm.filters.size())) {
                img::SmartFilter& old = sm.filters[static_cast<size_t>(replace)];
                f.name = old.name;
                f.blend = old.blend;
                f.opacity = old.opacity;
                f.visible = true;
                old = std::move(f);
                return;
            }
            // Premier filtre : le masque filtrant est créé, blanc ou d'après la sélection (Photoshop)
            if (sm.filters.empty() && !sm.filterMask) sm.filterMask = selection.empty() ? img::LayerMask(255) : img::maskFromSelection(selection, true);
            sm.filters.push_back(std::move(f));
        });
        return std::move(l);
    };
}

bool Session::smartFilterPreview(const Filter& filter, const std::optional<img::Displacement>& displacement)
{
    if (!smartFilterPending() || !smartFilterTarget()) return false;
    const auto render = smartRender(smartLayerBefore(), filter, displacement);
    if (!smartPreview_) {
        const img::Layer& l = doc_.layer(doc_.active());
        smartPreview_ = SmartPreview{l.smart, l.pixels, l.x, l.y, l.bounds()};
    }
    const img::Layer made = render();
    showSmartLive(made, made.smart);
    return true;
}

std::optional<Session::SmartLive> Session::beginSmartLivePreview()
{
    if (capturing_ || !smartFilterPending() || !smartFilterTarget()) return std::nullopt;
    // Un filtre lu dans un fichier est reconstruit par les boîtes de l'interface : jamais depuis le fil de calcul
    auto sm = std::make_shared<img::SmartObject>(*smartLayerBefore().smart);
    if (smartReplace_ >= 0 && size_t(smartReplace_) < sm->filters.size()) sm->filters[size_t(smartReplace_)].visible = false;
    if (!img::resolveSmartFilters(*sm)) return std::nullopt;
    if (!smartPreview_) {
        const img::Layer& l = doc_.layer(doc_.active());
        smartPreview_ = SmartPreview{l.smart, l.pixels, l.x, l.y, l.bounds()};
    }
    const bool replacing = smartReplace_ >= 0 && size_t(smartReplace_) < sm->filters.size();
    if (replacing) sm->filters[size_t(smartReplace_)].visible = smartPreview_->smart->filters[size_t(smartReplace_)].visible;
    smartPreview_->live = sm;
    img::Layer before = smartLayerBefore();
    before.smart = sm;

    SmartLive live;
    live.content = img::contentBounds(before);
    live.input = [before, canvas = doc_.bounds(), replace = smartReplace_] { return smartInput(before, canvas, replace); };
    // Seul en haut de la pile, fusionné normalement : ce que donne le filtre, dosé par le masque, est ce que montre l'objet
    // Suivi d'autres, ou fondu : la même chose après eux, si tous se calculent en partie
    const auto& all = sm->filters;
    const auto visible = [](const img::SmartFilter& f) { return f.visible; };
    const size_t at = replacing ? size_t(smartReplace_) : all.size();
    const bool only = std::none_of(all.begin(), all.begin() + std::ptrdiff_t(at), visible);
    struct Fade {
        img::BlendMode blend;
        uint8_t opacity;
    };
    std::vector<Fade> fades;
    if (replacing) {
        fades.push_back({all[at].blend, all[at].opacity});
        for (size_t i = at + 1; i < all.size(); ++i)
            if (all[i].visible) fades.push_back({all[i].blend, all[i].opacity});
    }
    const bool alone = fades.empty() || (fades.size() == 1 && fades[0].blend == img::BlendMode::Normal && fades[0].opacity == 255);
    live.partial = sm->filtersEnabled && (alone || fades.size() == 1 || (smartLater_ && smartLater_->size() + 1 == fades.size()));
    if (live.partial && !alone)
        live.through = [fades, later = smartLater_.value_or(std::vector<PartialFilter>())](PartialFilter first) {
            PartialFilter out;
            std::vector<PartialFilter> steps{std::move(first)};
            steps.insert(steps.end(), later.begin(), later.end());
            out.overlap = 0;
            for (const PartialFilter& f : steps) {
                if (!f.make) return PartialFilter{};
                out.overlap = out.overlap < 0 || f.overlap < 0 ? -1 : out.overlap + f.overlap;
                out.smallest = std::max(out.smallest, f.smallest);
            }
            out.make = [steps, fades](double scale) -> Filter {
                std::vector<Filter> filters;
                for (const PartialFilter& f : steps) filters.push_back(f.make(scale));
                return [filters, fades](img::Plane& p, const img::FilterArea& area, const img::Mask&) {
                    for (size_t i = 0; i < filters.size(); ++i) { // comme filteredContents (core/smartobject.cpp)
                        const img::Plane before = p;
                        filters[i](p, area, {});
                        if (fades[i].blend == img::BlendMode::Normal && fades[i].opacity == 255) continue;
                        img::Plane out = before;
                        img::fadePixels(out, before, p, fades[i].opacity, fades[i].blend);
                        p.pixels = out.pixels;
                    }
                    return static_cast<img::Rect>(area);
                };
            };
            return out;
        };
    // Les Fibres remplissent le contenu placé, pas le document
    if (smartCommand_ == QLatin1String("filter.render.fibers") && live.content != doc_.bounds()) live.partial = false;
    const auto& mask = sm->filterMask;
    if (!mask) {
        if (all.empty()) live.mask = doc_.selection();
    } else if (mask->enabled && !(mask->pixels.bounds().empty() && mask->outside() == 255)) {
        live.mask = img::selectionFromMask(*mask, doc_.width(), doc_.height());
        if (live.mask.empty()) live.partial = false;
        else if (!only) live.under = [before, canvas = doc_.bounds()] { return smartInput(before, canvas, 0); };
    }
    return live;
}

std::function<img::Layer()> Session::smartLiveRender(const Filter& filter)
{
    img::Layer l = smartLayerBefore();
    if (smartPreview_ && smartPreview_->live) l.smart = smartPreview_->live; // les filtres voisins ont déjà leur calcul
    return smartRender(std::move(l), filter, {});
}

void Session::showSmartLive(const img::Plane& made, std::shared_ptr<const img::SmartObject> smart)
{
    if (!smartPreview_) return;
    img::Layer& l = doc_.layer(doc_.active());
    const img::Rect was = l.bounds();
    if (smart) l.smart = std::move(smart);
    l.pixels = made.pixels;
    l.x = made.x;
    l.y = made.y;
    const img::Rect now = l.bounds();
    emit pixelsChanged(toQRect(was.united(now).united(smartPreview_->shown)));
    smartPreview_->shown = now;
}

bool Session::endSmartPreview(bool keep, const QString& label)
{
    const SmartPreview saved = *smartPreview_;
    smartPreview_.reset();
    img::Layer& l = doc_.layer(doc_.active());
    if (!keep) {
        const img::Rect was = l.bounds();
        l.smart = saved.smart;
        l.pixels = saved.pixels;
        l.x = saved.x;
        l.y = saved.y;
        emit pixelsChanged(toQRect(was.united(l.bounds())));
        return false;
    }
    keepSmartFilter(label, smartReplace_, smartValues_);
    return true;
}

// Le nom et les réglages du filtre, gardés avec lui (sans changer le rendu)
// Le filtre modifié est nommé dans l'étape (PhotoCraft #31665)
QString Session::filterEditLabel(QString name)
{
    if (name.endsWith(QStringLiteral("…"))) name.chop(1);
    return tr("Modifier l'effet de filtre ( %1 )").arg(name);
}

QString Session::filterEyeLabel(const img::SmartFilter& f, bool on)
{
    QString name = f.mockup ? tr("Paramètres de la maquette") : f.command == "image.adjustments.vibrance" ? tr("Couleur et vibrance") : QString::fromStdString(f.name);
    if (name.endsWith(QStringLiteral("…"))) name.chop(1);
    return (on ? tr("Activer l'effet de filtre ( %1 )") : tr("Désactiver l'effet de filtre ( %1 )")).arg(name);
}

QString Session::filtersEyeLabel(bool on) { return on ? tr("Activer tous les filtres dynamiques") : tr("Désactiver tous les filtres dynamiques"); }
QString Session::clearFiltersLabel() { return tr("Supprimer tous les filtres dynamiques"); }

void Session::keepSmartFilter(const QString& label, int replace, const std::vector<std::string>& values)
{
    img::Layer& l = doc_.layer(doc_.active());
    auto sm = std::make_shared<img::SmartObject>(*l.smart);
    const int k = replace >= 0 && replace < static_cast<int>(sm->filters.size()) ? replace : static_cast<int>(sm->filters.size()) - 1;
    const bool vibrance = k >= 0 && sm->filters[static_cast<size_t>(k)].command == "image.adjustments.vibrance";
    if (k >= 0) {
        img::SmartFilter& f = sm->filters[static_cast<size_t>(k)];
        QString name = label;
        if (name.endsWith(QStringLiteral("…"))) name.chop(1);
        if (replace < 0 && f.name.empty()) f.name = name.toStdString();
        f.values = values;
    }
    l.smart = std::move(sm);
    emit layersChanged();
    commit(replace >= 0 ? filterEditLabel(vibrance ? tr("Couleur et vibrance") : label) : label);
}

QString Session::keptFilterRefusal(int i, const img::SmartObject* next, int replaced) const
{
    const img::SmartObject* now = i >= 0 && i < doc_.layerCount() ? doc_.layer(i).smart.get() : nullptr;
    if (!now || !now->filtersEnabled || (next && next->filters.empty())) return {};
    const img::SmartFilter* stays = nullptr;
    bool removed = false;
    for (const img::SmartFilter& f : now->filters) {
        if (!f.visible || f.command != "psd.unsupportedFilter") continue;
        if (&f - now->filters.data() == replaced ||
            (next && std::ranges::none_of(next->filters, [&](const img::SmartFilter& o) { return o.command == f.command && o.name == f.name && o.values == f.values; })))
            removed = true;
        else if (!stays) stays = &f;
    }
    if (!stays) return {};
    const QString name = QString::fromStdString(stays->name);
    // Supprimer l'un de plusieurs perdrait l'effet des autres : ils ne partent qu'ensemble
    return removed ? tr("Le filtre dynamique « %1 » n'est pas pris en charge : changer les filtres dynamiques perdrait son effet. Effacez plutôt tous les filtres dynamiques.").arg(name)
                   : tr("Le filtre dynamique « %1 » n'est pas pris en charge : changer les filtres dynamiques perdrait son effet. Supprimez-le d'abord.").arg(name);
}

bool Session::keptFilterStays(int i, const img::SmartObject* next, int replaced)
{
    const QString why = keptFilterRefusal(i, next, replaced);
    if (why.isEmpty()) return false;
    emit refused(why);
    emit layersChanged(); // l'œil du panneau revient
    return true;
}

bool Session::editSmartFilters(int i, const QString& label, const std::function<void(img::SmartObject&)>& edit)
{
    finishLate();
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).smart) return false;
    // La pile d'après n'est faite d'avance que pour un tel filtre : edit peut céder ses données
    if (std::ranges::any_of(doc_.layer(i).smart->filters, [](const img::SmartFilter& f) { return f.command == "psd.unsupportedFilter"; })) {
        img::SmartObject next = *doc_.layer(i).smart;
        edit(next);
        if (keptFilterStays(i, &next)) return false;
        // Celui qu'on rallume n'a plus d'effet dans les pixels, et ne peut pas en retrouver (PhotoCraft refuse_unrenderable_filters)
        if (const img::SmartFilter* f = img::keptFilter(next)) {
            emit refused(tr("Le filtre dynamique « %1 » n'est pas pris en charge : Imagine ne peut pas le rendre une fois activé.").arg(QString::fromStdString(f->name)));
            emit layersChanged();
            return false;
        }
    }
    syncFilterMask();
    if (later_) {
        auto late = std::make_unique<Late>();
        late->layer = doc_.layer(i).uid;
        late->render = smartEditRender(doc_.layer(i), edit);
        late->keep = [this, label](int at, const img::Layer& made) { keepSmartFilters(at, label, made); };
        late->again = [this, label, edit](int at) { editSmartFilters(at, label, edit); };
        if (late->render && startLate(std::move(late))) return true;
    }
    img::Layer made = doc_.layer(i);
    img::editSmartFilters(made, doc_.bounds(), edit);
    return keepSmartFilters(i, label, made);
}

bool Session::addFilterMask(int i)
{
    if (i < 0 || i >= doc_.layerCount()) return false;
    const img::Layer& l = doc_.layer(i);
    if (!l.smart || l.smart->filters.empty() || l.smart->filterMask || (l.allLocks() & img::LockAll) || keptFilterStays(i)) return false;
    finishLate();
    const img::LayerMask mask = doc_.hasSelection() ? img::maskFromSelection(doc_.selection(), true) : img::LayerMask(255);
    if (doc_.hasSelection()) {
        lastSelection_ = doc_.selection();
        doc_.clearSelection();
        emit selectionChanged();
    }
    return editSmartFilters(i, tr("Ajouter un masque filtrant"), [mask](img::SmartObject& sm) { sm.filterMask = mask; });
}

bool Session::moveSmartFilter(int i, int from, int to)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).smart || (doc_.layer(i).allLocks() & img::LockAll)) return false;
    const int n = static_cast<int>(doc_.layer(i).smart->filters.size());
    if (from == to || from < 0 || to < 0 || from >= n || to >= n) return false;
    return editSmartFilters(i, tr("Déplacer le filtre dynamique"), [from, to](img::SmartObject& sm) {
        const auto at = [&sm](int k) { return sm.filters.begin() + k; };
        if (from < to) std::rotate(at(from), at(from + 1), at(to + 1));
        else std::rotate(at(to), at(from), at(from + 1));
    });
}

bool Session::canTransferSmartFilters(int from, int filter, int to) const
{
    const auto open = [this](int i) { return i >= 0 && i < doc_.layerCount() && !(doc_.layer(i).allLocks() & img::LockAll); };
    if (from == to || !open(from) || !open(to) || !doc_.layer(from).smart) return false;
    // Des pixels, un texte, une forme ou un remplissage deviennent un objet dynamique en les recevant (PhotoCraft #12991)
    const img::Layer& target = doc_.layer(to);
    const img::ColorMode mode = doc_.color.format.mode;
    if (!target.smart && (target.group || target.adjustment || target.filterLayer || mode == img::ColorMode::Bitmap || mode == img::ColorMode::Indexed)) return false;
    const auto& filters = doc_.layer(from).smart->filters;
    if (filters.empty() || filter >= static_cast<int>(filters.size())) return false;
    // Une maquette et un filtre lu sans son calcul ne valent que pour leur objet ; un filtre non pris en charge garde ses réglages
    const auto movable = [](const img::SmartFilter& f) { return !f.mockup && (f.fn || f.displacement || f.command == "psd.unsupportedFilter"); };
    return filter >= 0 ? movable(filters[static_cast<size_t>(filter)]) : std::ranges::all_of(filters, movable);
}

bool Session::transferSmartFilters(int from, int filter, int to, bool copy)
{
    finishLate();
    if (!canTransferSmartFilters(from, filter, to) || keptFilterStays(to) || (!copy && keptFilterStays(from))) return false;
    // Montré ailleurs, un filtre non pris en charge n'aurait pas d'effet ; masqué, il se copie (PhotoCraft refuse_unrenderable_filters)
    if (const auto& there = doc_.layer(to).smart; !there || there->filtersEnabled) {
        img::SmartObject moved = *doc_.layer(from).smart;
        moved.filtersEnabled = true;
        if (filter >= 0) moved.filters = {moved.filters[static_cast<size_t>(filter)]};
        if (const img::SmartFilter* f = img::keptFilter(moved)) {
            emit refused(tr("Le filtre dynamique « %1 » n'est pas pris en charge : Imagine ne peut pas le rendre une fois activé.").arg(QString::fromStdString(f->name)));
            return false;
        }
    }
    // Un refus ne touche pas au document : une pièce qui flotte flotte encore
    if (!doc_.layer(to).smart) {
        const img::Layer& target = doc_.layer(to);
        if (target.text)
            for (const img::VariableDef& v : doc_.variables.defs)
                if (v.layer == target.uid && v.kind == img::VarKind::Text) {
                    emit refused(tr("La variable de remplacement de texte « %1 » ne marcherait plus sur un objet dynamique. Retirez-la d'abord.").arg(QString::fromStdString(v.name)));
                    return false;
                }
        const auto converted = [&]() -> std::optional<img::Document> {
            img::Document d = doc_;
            d.setActive(to);
            if (!img::convertToSmartObject(d, tr("Calque 0").toStdString(), true)) return std::nullopt;
            // Le même rang, et sa place parmi les calques choisis
            if (!doc_.hasActive()) d.deselectLayers();
            else d.setActive(doc_.active());
            for (const int i : doc_.selectedLayers()) d.setLayerSelected(i, true);
            return d;
        };
        auto d = converted();
        if (!d) {
            emit refused(tr("Le calque est vide."));
            return false;
        }
        const auto state = history_.stateId(history_.index());
        beforeTargetChange();
        syncFilterMask();
        if (state != history_.stateId(history_.index()) && (!canTransferSmartFilters(from, filter, to) || !(d = converted()))) return false; // un travail en cours vient de finir
        if (to == doc_.activeOrNone()) editingMask_ = false;
        doc_ = std::move(*d);
        emit pixelsChanged(docRect());
    }
    syncFilterMask();
    const img::SmartObject source = *doc_.layer(from).smart;
    img::Layer there = doc_.layer(to), here = doc_.layer(from);
    img::editSmartFilters(there, doc_.bounds(), [&](img::SmartObject& sm) {
        if (filter >= 0) sm.filters.push_back(source.filters[static_cast<size_t>(filter)]);
        else sm.filters.insert(sm.filters.end(), source.filters.begin(), source.filters.end());
        // Un premier filtre a toujours son masque : celui qui vient avec toute la pile, sinon blanc
        const auto untouched = [](const img::LayerMask& m) {
            return m.enabled && m.density == 1 && m.feather == 0 && !m.inverted && m.more.empty() && !m.dynamic && m.pixels.tiles().empty() && m.outside() == 255;
        };
        // Toute la pile remplace aussi un masque blanc que personne n'a touché (PhotoCraft)
        if (filter < 0 && source.filterMask && (!sm.filterMask || untouched(*sm.filterMask))) sm.filterMask = source.filterMask;
        if (!sm.filterMask) sm.filterMask = img::LayerMask(255);
    });
    if (!copy)
        img::editSmartFilters(here, doc_.bounds(), [filter](img::SmartObject& sm) {
            if (filter >= 0) sm.filters.erase(sm.filters.begin() + filter);
            else sm.filters.clear();
            if (sm.filters.empty()) sm.filterMask.reset();
        });
    showSmartFilters(to, there);
    if (!copy) showSmartFilters(from, here);
    emit layersChanged();
    commit(filter >= 0 ? (copy ? tr("Copier le filtre dynamique") : tr("Déplacer le filtre dynamique"))
                       : (copy ? tr("Copier les filtres dynamiques") : tr("Déplacer les filtres dynamiques")));
    return true;
}

void Session::showSmartFilters(int i, const img::Layer& made)
{
    img::Layer& l = doc_.layer(i);
    const img::Rect was = l.bounds();
    l.smart = made.smart;
    l.pixels = made.pixels;
    l.x = made.x;
    l.y = made.y;
    if (i == doc_.activeOrNone() && editingFilterMask_ && !l.smart->filterMask) {
        leaveFilterMask();
    }
    emit pixelsChanged(toQRect(was.united(l.bounds())));
}

bool Session::keepSmartFilters(int i, const QString& label, const img::Layer& made)
{
    if (i < 0 || i >= doc_.layerCount() || !doc_.layer(i).smart || !made.smart || keptFilterStays(i, made.smart.get())) return false;
    showSmartFilters(i, made);
    emit layersChanged();
    commit(label);
    return true;
}

std::optional<img::Layer> Session::resolvedForLate(img::Layer l) const
{
    // Un filtre lu dans un fichier est reconstruit par les boîtes de l'interface : jamais depuis un autre fil
    auto sm = std::make_shared<img::SmartObject>(*l.smart);
    if (!img::resolveSmartFilters(*sm)) return std::nullopt;
    l.smart = std::move(sm);
    return l;
}

std::function<img::Layer()> Session::smartEditRender(img::Layer changed, const std::function<void(img::SmartObject&)>& edit) const
{
    if (!img::changeSmartFilters(changed, doc_.bounds(), edit)) return {};
    auto l = resolvedForLate(std::move(changed));
    if (!l) return {};
    return [l = std::move(*l)] {
        img::Layer made = l;
        img::renderSmartObject(made);
        return made;
    };
}

bool Session::bigEnoughForLate() const
{
    constexpr int64_t kSmallArea = 1 << 18; // comme LivePreview : en dessous, le calcul ne se sent pas
    return static_cast<int64_t>(doc_.width()) * doc_.height() > kSmallArea;
}

bool Session::startLate(std::unique_ptr<Late> late)
{
    int layer = -1;
    for (int i = 0; i < doc_.layerCount(); ++i)
        if (doc_.layer(i).uid == late->layer) layer = i;
    if (late_ || layer < 0 || !bigEnoughForLate()) return false;
    late->before = doc_.layer(layer).smart;
    launchLate(std::move(late));
    return true;
}

void Session::launchLate(std::unique_ptr<Late> late)
{
    Late* const job = late.get();
    job->id = ++lateId_;
    late_ = std::move(late);
    watchGestures();
    job->thread = std::thread(img::withColorSettings([this, job] {
        try {
            const img::CancelScope scope(&job->cancel);
            if (job->whole) {
                job->whole->changed = job->whole->work(job->whole->made);
                job->whole->done = true;
            } else {
                job->made = job->render();
            }
        } catch (const img::Cancelled&) {
        } catch (const std::bad_alloc&) {
        }
        QMetaObject::invokeMethod(this, [this, id = job->id] {
            if (late_ && late_->id == id) finishLate();
        }, Qt::QueuedConnection);
        job->ended.set_value();
    }));
    emit titleChanged(); // il y a de quoi enregistrer
}

void Session::finishLate()
{
    finishHistory();
    finishHeals();
    if (!late_) return;
    const std::unique_ptr<Late> late = std::move(late_);
    watchGestures();
    late->thread.join();
    if (late->whole) {
        Late::Whole& whole = *late->whole;
        if (late->cancel) return;
        if (whole.shown) emit wholeEnded();
        // L'état a changé entre-temps, ou la mémoire a manqué avec les deux documents : tout refaire sur place
        const QScopedValueRollback here(later_, false);
        if (!whole.done || whole.state != history_.stateId(history_.index())) changeWhole(whole.label, whole.work, whole.keep);
        else if (whole.changed) whole.keep(std::move(whole.made));
        return;
    }
    if (late->linked) {
        if (late->linkedDone) keepLinks(*late->linkedBefore, *late->linked);
        else refreshLinks(); // la mémoire a manqué, avec l'autre document en plus
        return;
    }
    const QScopedValueRollback here(later_, false);
    for (int i = 0; i < doc_.layerCount(); ++i) {
        if (doc_.layer(i).uid != late->layer || !doc_.layer(i).smart) continue;
        if (late->made && doc_.layer(i).smart == late->before) late->keep(i, *late->made);
        else late->again(i);
        return;
    }
}

bool Session::readyApart(img::Document& doc) const
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.layer(i).smart || doc.layer(i).smart->filters.empty()) continue;
        auto l = resolvedForLate(doc.layer(i));
        if (!l) return false;
        doc.layer(i) = std::move(*l);
    }
    return true;
}

void Session::changeWhole(const QString& label, WholeWork work, std::function<void(img::Document)> keep)
{
    finishLate();
    img::Document made = doc_;
    if (!later_ && waitAside && bigEnoughForLate() && readyApart(made)) {
        const QPointer<Session> alive(this);
        const uint64_t state = history_.stateId(history_.index());
        bool changed = false;
        const std::optional<bool> done = waitAside(label, [&] { changed = work(made); });
        if (!alive) return;
        if (done) {
            stopped_ = !*done;
            if (stopped_ || !changed) return;
            if (state == history_.stateId(history_.index())) return keep(std::move(made));
        }
        made = doc_; // rien n'est fait, ou l'état a changé entre-temps
    }
    if (!later_ || !bigEnoughForLate() || !readyApart(made)) {
        if (work(made)) keep(std::move(made));
        return;
    }
    auto late = std::make_unique<Late>();
    late->whole = std::make_unique<Late::Whole>();
    late->whole->label = label;
    late->whole->work = std::move(work);
    late->whole->keep = std::move(keep);
    late->whole->made = std::move(made);
    late->whole->state = history_.stateId(history_.index());
    const std::future<void> ended = late->ended.get_future();
    launchLate(std::move(late));
    // Un calcul court se finit ici, comme avant
    if (ended.wait_for(std::chrono::milliseconds(wholeWaitMs)) == std::future_status::ready) return finishLate();
    late_->whole->shown = true;
    emit wholeStarted(label);
}

void Session::cancelLate()
{
    if (!late_ || !late_->whole || late_->cancel) return;
    late_->cancel = true; // son fil s'arrête au prochain point d'arrêt ; finishLate le ramasse
    emit wholeEnded();
}

void Session::dropLate()
{
    stopLive();
    if (historyLoad_) {
        historyLoad_->cancel = true;
        historyLoad_->thread.join();
        historyLoad_.reset();
        watchGestures();
    }
    heals_.reset();
    if (!late_) return;
    late_->cancel = true;
    if (filterRender_) filterRender_->cancel = true; // il l'attend peut-être
    late_->thread.join();
    late_.reset();
    watchGestures();
    filterRender_.reset();
}

Session::~Session()
{
    dropLate();
    livePool_.waitForDone();
    if (qApp) QTimer::singleShot(0, qApp, [] { img::forgetSmartStages(true); }); // une fois ses objets dynamiques partis
}

// Un geste, une touche, une fermeture : le document qu'ils trouvent est celui d'après le rendu. Regarder l'image ou les menus
// n'attend pas
bool Session::eventFilter(QObject* watched, QEvent* event)
{
    // La boîte qui dit l'avancement d'un calcul du document entier est la seule à recevoir des gestes : son bouton ne l'attend pas
    if (late_ && late_->whole && event->type() != QEvent::Quit)
        if (const QWidget* modal = QApplication::activeModalWidget()) {
            const auto* widget = qobject_cast<QWidget*>(watched);
            if (!widget || widget->window() == modal) return QObject::eventFilter(watched, event);
        }
    // La fenêtre reçoit l'appui avant le widget qu'il vise, et lui seul sait s'il commence un autre trait
    if (heals_ && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick || event->type() == QEvent::TabletPress) &&
        (!watched->isWidgetType() || (healChains && healChains(watched, event))))
        return QObject::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        if (static_cast<const QMouseEvent*>(event)->button() == Qt::MiddleButton || qobject_cast<QMenuBar*>(watched) || qobject_cast<QScrollBar*>(watched)) break;
        finishLate();
        break;
    case QEvent::MouseButtonRelease: // la ligne d'un menu, choisie en relâchant
        if (qobject_cast<QMenu*>(watched)) finishLate();
        break;
    case QEvent::KeyPress:
    case QEvent::ShortcutOverride:
        switch (static_cast<const QKeyEvent*>(event)->key()) {
        case Qt::Key_Shift:
        case Qt::Key_Control:
        case Qt::Key_Alt:
        case Qt::Key_AltGr:
        case Qt::Key_Meta: break;
        default: finishLate();
        }
        break;
    case QEvent::Shortcut:
    case QEvent::TabletPress:
    case QEvent::TouchBegin:
    case QEvent::Drop:
    case QEvent::ContextMenu:
    case QEvent::Quit: finishLate(); break;
    case QEvent::Close: // une boîte déjà fermée en envoie encore un quand elle est détruite
        if (const auto* widget = qobject_cast<QWidget*>(watched); !widget || widget->isVisible()) finishLate();
        break;
    default: break;
    }
    return QObject::eventFilter(watched, event);
}

bool Session::editingFilterMask() const
{
    const img::Layer* l = doc_.activeLayer();
    return editingFilterMask_ && filterMaskWork_ && l && l->smart && l->uid == filterMaskLayer_ && alphaTarget_ < 0;
}

void Session::setEditingFilterMask(bool on)
{
    const img::Layer* l = doc_.activeLayer();
    on = on && l && l->smart && l->smart->filterMask;
    if (on == editingFilterMask_) return;
    beforeTargetChange();
    l = doc_.activeLayer();
    if (on && (!l || !l->smart || !l->smart->filterMask)) return;
    syncFilterMask();
    editingFilterMask_ = on;
    if (on) {
        editingMask_ = false;
        filterMaskWork_ = img::placedFilterMask(*l);
        filterMaskLayer_ = l->uid;
        if (bigEnoughForLate()) filterRenderFor(doc_.active()); // prêt, le plus souvent, avant la fin du premier trait
    } else {
        leaveFilterMask();
    }
    filterMaskDirty_ = false;
    emit layersChanged();
}

void Session::leaveFilterMask()
{
    endLiveFilterMask();
    editingFilterMask_ = false;
    filterMaskWork_.reset();
    filterRender_.reset();
}

const std::shared_ptr<Session::FilterRender>& Session::filterRenderFor(int i)
{
    if (filterRender_ && filterRender_->render.fits(doc_.layer(i), doc_.bounds())) return filterRender_;
    filterRender_.reset();
    const auto resolved = resolvedForLate(doc_.layer(i));
    filterRender_ = std::make_shared<FilterRender>(resolved ? *resolved : doc_.layer(i), doc_.bounds());
    filterRender_->anywhere = resolved.has_value();
    // Un filtre que seule l'interface sait reconstruire se calcule ici, à la première demande
    filterRender_->ready = std::async(resolved && bigEnoughForLate() ? std::launch::async : std::launch::deferred, img::withColorSettings([r = filterRender_.get()] {
        const img::CancelScope scope(&r->cancel);
        r->render.prepare();
    })).share();
    return filterRender_;
}

img::LayerMask Session::takeFilterMask(const img::Layer& l)
{
    img::LayerMask m = *filterMaskWork_;
    img::fitCoverage(m.pixels, doc_.color.format.sample, &l.smart->filterMask->pixels);
    *filterMaskWork_ = m;
    return m;
}

void Session::applyFilterMask(int i, img::LayerMask m)
{
    img::Layer made = doc_.layer(i);
    try {
        const std::shared_ptr<FilterRender> filters = filterRenderFor(i);
        filters->ready.get();
        made = filters->render.render(std::move(made), m);
    } catch (const std::bad_alloc&) { // sans rien garder
        filterRender_.reset();
        made = doc_.layer(i);
        img::editSmartFilters(made, doc_.bounds(), [&m](img::SmartObject& sm) { sm.filterMask = std::move(m); });
    }
    showFilterMask(i, made);
}

void Session::showFilterMask(int i, const img::Layer& made)
{
    img::Layer& l = doc_.layer(i);
    // Seules les tuiles que le masque a changées sont à recomposer
    img::Rect area;
    if (l.x == made.x && l.y == made.y) {
        const auto missing = [&](const img::TileBuffer& from, const img::TileBuffer& in) {
            for (const auto& [key, tile] : from.tiles())
                if (const int x = img::tileKeyX(key), y = img::tileKeyY(key); in.tile(x, y) != tile.get())
                    area = area.united(img::Rect{l.x + x * img::kTile, l.y + y * img::kTile, img::kTile, img::kTile});
        };
        missing(l.pixels, made.pixels);
        missing(made.pixels, l.pixels);
    } else {
        area = l.bounds().united(made.bounds());
    }
    l.smart = made.smart;
    l.pixels = made.pixels;
    l.x = made.x;
    l.y = made.y;
    if (!area.empty()) emit pixelsChanged(toQRect(area));
    emit layersChanged();
}

void Session::notifyPixels(const QRect& r)
{
    if (!liveFilterMask_ || liveFilterMaskWaits_) emit pixelsChanged(r);
    if (!liveFilterMask_) return;
    // Les points reçus entre deux images se dosent ensemble
    if (liveFilterMaskArea_.isEmpty()) liveFilterMaskClock_.start();
    liveFilterMaskArea_ = liveFilterMaskArea_.united(r);
    if (liveFilterMaskArea_.isEmpty()) return;
    if (liveFilterMaskClock_.elapsed() >= 2 * liveFilterMaskTimer_.interval()) showLiveFilterMask(); // la souris ne laisse pas passer le minuteur
    else if (!liveFilterMaskTimer_.isActive()) liveFilterMaskTimer_.start();
}

void Session::beginLiveFilterMask()
{
    endLiveFilterMask();
    if (!editingFilterMask() || late_ || !filterMaskWork_->enabled) return;
    try {
        const std::shared_ptr<FilterRender> filters = filterRenderFor(doc_.active());
        // Un petit document calcule ses filtres ici ; un grand, jamais : il ferait attendre le début du trait
        if (!bigEnoughForLate()) filters->ready.get();
        const std::future_status status = filters->ready.wait_for(std::chrono::seconds(0));
        liveFilterMask_ = status != std::future_status::deferred;
        liveFilterMaskWaits_ = status == std::future_status::timeout;
    } catch (const std::bad_alloc&) {
        filterRender_.reset();
    }
    liveFilterMaskSlow_ = 0;
}

std::optional<img::LayerMask> Session::filterMaskPainted() const
{
    if (!editingFilterMask()) return std::nullopt;
    img::LayerMask m = *filterMaskWork_;
    m.pixels.setColor(img::coverageColor(doc_.color.format.sample));
    return m;
}

Session::FilterMaskFilters Session::filterMaskFilters()
{
    if (!editingFilterMask() || late_ || !filterMaskWork_->enabled) return {};
    const std::shared_ptr<FilterRender>& filters = filterRenderFor(doc_.active());
    const std::future_status status = filters->ready.wait_for(std::chrono::seconds(0));
    if (status == std::future_status::timeout || (status == std::future_status::deferred && !filters->anywhere)) return {};
    return {std::shared_ptr<const img::FilterMaskRender>(filters, &filters->render), filters->ready};
}

void Session::endLiveFilterMask()
{
    liveFilterMask_ = liveFilterMaskWaits_ = false;
    liveFilterMaskArea_ = liveFilterMaskBehind_ = {};
    liveFilterMaskTimer_.stop();
}

void Session::showLiveFilterMask()
{
    liveFilterMaskTimer_.stop();
    if (!liveFilterMask_ || late_ || !editingFilterMask() || !filterRender_) return endLiveFilterMask();
    if (liveFilterMaskWaits_) {
        // Le calcul est à lui seul dans son fil : on ne lit son résultat qu'une fois rendu par ready
        if (filterRender_->ready.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return liveFilterMaskTimer_.start();
        liveFilterMaskWaits_ = false;
        liveFilterMaskBehind_ = std::exchange(liveFilterMaskArea_, {});
    }
    const auto show = [this](const QRect& part) {
        try {
            filterRender_->render.show(doc_.layer(doc_.active()), *filterMaskWork_, {part.x(), part.y(), part.width(), part.height()});
        } catch (const std::bad_alloc&) { // la suite au relâchement
            endLiveFilterMask();
        }
        if (!part.isEmpty()) emit pixelsChanged(part);
    };
    const QRect r = std::exchange(liveFilterMaskArea_, {});
    QElapsedTimer clock;
    clock.start();
    show(r);
    // Trop long pour une image, trois fois de suite : le reste du trait paraît au relâchement
    constexpr int kFrameMs = 16;
    liveFilterMaskSlow_ = clock.elapsed() > kFrameMs ? liveFilterMaskSlow_ + 1 : 0;
    if (liveFilterMaskSlow_ == 3) endLiveFilterMask();
    // Le retard se rattrape par bandes, dans le temps qui reste à cette image
    while (!liveFilterMaskBehind_.isEmpty() && clock.elapsed() < kFrameMs / 2) {
        const QRect band(liveFilterMaskBehind_.topLeft(), QSize(liveFilterMaskBehind_.width(), std::min(img::kTile, liveFilterMaskBehind_.height())));
        liveFilterMaskBehind_.setTop(band.bottom() + 1);
        show(band);
    }
    if (!liveFilterMaskBehind_.isEmpty()) liveFilterMaskTimer_.start();
}

void Session::commitStroke(const QString& label)
{
    finishLate();
    if (!commitFilterMaskLate(label, img::History::Change::PixelEdit)) commit(label, img::History::Change::PixelEdit);
}

bool Session::commitFilterMaskLate(const QString& label, img::History::Change change)
{
    if (!filterMaskDirty_ || !editingFilterMask() || nudge_ != Nudge::None || placement_ || resumed_) return false;
    const int i = doc_.active();
    const img::Layer& l = doc_.layer(i);
    if (!l.smart->filterMask) return false;
    const std::shared_ptr<FilterRender> filters = filterRenderFor(i);
    if (filters->ready.wait_for(std::chrono::seconds(0)) != std::future_status::timeout) return false; // filtres déjà calculés : le dosage est immédiat
    endLiveFilterMask();
    const img::LayerMask m = takeFilterMask(l);
    auto late = std::make_unique<Late>();
    late->layer = l.uid;
    late->render = [l, m, filters] {
        filters->ready.get();
        return filters->render.render(l, m);
    };
    const auto keep = [this, label, change](const std::function<void()>& show) {
        const bool more = std::exchange(filterMaskDirty_, false); // cet état n'a que ce trait
        show();
        commit(label, change);
        filterMaskDirty_ = more;
    };
    late->keep = [this, keep](int at, const img::Layer& made) { keep([&] { showFilterMask(at, made); }); };
    late->again = [this, keep, m](int at) {
        keep([&] {
            if (doc_.layer(at).smart->filterMask) applyFilterMask(at, m);
        });
    };
    if (!startLate(std::move(late))) return false;
    filterMaskDirty_ = false;
    return true;
}

// La copie peinte du masque filtrant remise dans l'objet dynamique, qui refait son rendu
void Session::syncFilterMask()
{
    endLiveFilterMask();
    if (!filterMaskDirty_ || !filterMaskWork_) return;
    filterMaskDirty_ = false;
    for (int i = 0; i < doc_.layerCount(); ++i) {
        const img::Layer& l = doc_.layer(i);
        if (l.uid != filterMaskLayer_ || !l.smart || !l.smart->filterMask) continue;
        applyFilterMask(i, takeFilterMask(l));
        return;
    }
}

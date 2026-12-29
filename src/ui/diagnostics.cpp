#include "diagnostics.h"
#include "appfolders.h"

#include "crashcapture.h"
#include "glview.h"
#include "imageio.h"
#include "session.h"
#include "toolstate.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFontDatabase>
#include <QLocale>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QHash>
#include <QRegularExpression>
#include <QTabWidget>
#include <QTreeWidget>
#include <QLockFile>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSaveFile>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>
#include <QUuid>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <memory>
#include <map>

namespace diagnostics {
namespace {
constexpr int limit = 100, keepReports = 10, slotBytes = 8192;
constexpr auto privateFile = QFile::ReadOwner | QFile::WriteOwner;
constexpr int maxSize = 2 * 1024 * 1024;

QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
QString root(const QString& directory = {})
{
    if (!directory.isEmpty()) return directory;
    const auto location = appfolders::writable(QStandardPaths::AppLocalDataLocation);
    return location.isEmpty() ? QString() : location + QStringLiteral("/diagnostics");
}

QByteArray readFile(const QString& file, int maximum = maxSize)
{
    QFile f(file);
    if (QFileInfo(file).isSymLink() || !f.open(QIODevice::ReadOnly) || f.size() > maximum) return {};
    return f.read(maximum);
}

bool save(const QString& file, const QByteArray& data)
{
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(privateFile);
    return f.write(data) == data.size() && f.commit();
}

QJsonObject document(const Session& s)
{
    const img::Document& d = s.doc();
    const auto* l = d.activeLayer();
    const char* type = !l ? "none" : l->artboard ? "artboard" : l->frame ? "frame" : l->group ? "group"
                       : l->adjustment ? "adjustment" : l->filterLayer ? "filter" : l->fill ? "fill"
                       : l->smart ? "smart" : l->text ? "text" : l->shape ? "shape" : l->background ? "background" : "pixels";
    const char* target = s.alphaTarget() >= 0 ? (s.inQuickMask() ? "quickMask" : "alpha") : s.editingFilterMask() ? "filterMask"
                         : s.editingMask() ? "layerMask" : l && l->hasPixels() ? "pixels" : "none";
    const char* modes[] = {"bitmap", "gray", "indexed", "rgb", "cmyk", "lab", "multichannel", "duotone"};
    const auto fmt = d.color.format;
    QJsonObject layer{{"index", d.activeOrNone()}, {"type", type}, {"target", target}, {"alpha", s.alphaTarget()},
                      {"colorChannels", int(s.colorTarget())}, {"locked", s.targetLocked()}};
    if (l) {
        layer["id"] = qint64(l->uid);
        layer["visible"] = d.shown(d.active());
        layer["mask"] = bool(l->mask);
        layer["vectorMask"] = bool(l->vmask);
        layer["locks"] = int(l->allLocks());
        layer["opacity"] = int(l->opacity);
        layer["blend"] = int(l->blend);
        layer["depth"] = l->depth;
        if (l->hasPixels()) {
            layer["tiles"] = qint64(l->pixels.allocatedTiles());
            layer["empty"] = l->pixels.allocatedTiles() == 0 && l->pixels.fillValue().a == 0;
        }
        if (l->mask) {
            layer["maskEnabled"] = l->mask->enabled;
            layer["maskLinked"] = l->mask->linked;
            if (l->mask->count() > 1) layer["maskCount"] = l->mask->count();
            if (l->mask->any([](const img::LayerMask& m) { return m.dynamic != nullptr; })) layer["dynamicMask"] = true;
        }
        if (l->adjustment) layer["adjustment"] = int(l->adjustment->kind);
    }
    return {{"width", d.width()}, {"height", d.height()}, {"mode", modes[int(fmt.mode)]},
            {"bits", fmt.sample == img::SampleType::U8 ? 8 : fmt.sample == img::SampleType::U16 ? 16 : 32},
            {"layers", d.layerCount()}, {"channels", int(d.channels.size())}, {"active", layer},
            {"selection", d.hasSelection()}, {"historyIndex", s.history().index()}, {"historyCount", s.history().count()},
            {"preview", s.previewing()}, {"transform", s.isTransforming()}};
}

QJsonObject options(ToolState& t, const Session* s)
{
    QJsonObject o{{"id", QString::fromLatin1(toolFileKey(t.tool))}, {"name", toolShortName(t.tool)}};
    if (t.hasBrush()) {
        const auto& b = t.activeBrush();
        o["brush"] = QJsonObject{{"size", b.size}, {"hardness", b.hardness}, {"flow", b.flow}, {"opacity", b.opacity},
                                 {"blend", int(b.mode)}, {"spacing", b.spacing}, {"sampled", bool(b.tip)}, {"pressureSize", b.pressureSize}};
    }
    if (t.tool == Tool::CloneStamp || t.tool == Tool::Healing) {
        const bool heal = t.tool == Tool::Healing;
        const auto& slot = t.clone.slot();
        const auto* owner = qobject_cast<Session*>(slot.owner.data());
        const auto sample = heal ? t.heal.sample : t.clone.sample;
        o["sample"] = sample == CloneSample::Current ? "current" : sample == CloneSample::All ? "all" : "currentAndBelow";
        o["aligned"] = heal ? t.heal.aligned : t.clone.aligned;
        o["ignoreAdjustments"] = heal ? t.heal.ignoreAdjustments : t.clone.ignoreAdjustments;
        o["overlay"] = t.clone.overlay.show;
        o["clipped"] = t.clone.overlay.clipped;
        o["sourceSlot"] = t.clone.active;
        o["sourceSet"] = bool(slot.source);
        o["sourceOpen"] = bool(owner);
        o["sourceTransformed"] = !slot.identity();
        if (!slot.identity()) o["sourceTransform"] = QJsonObject{{"width", slot.width}, {"height", slot.height},
                                    {"rotation", slot.rotation}, {"flipH", slot.flipH}, {"flipV", slot.flipV}};
        if (owner && owner != s) o["sourceDocument"] = document(*owner);
        if (heal) o["pattern"] = t.heal.usePattern;
    } else if (t.tool == Tool::Patch || t.tool == Tool::ContentAwareMove) {
        o["contentAware"] = t.patch.contentAware;
        o["allLayers"] = t.tool == Tool::Patch ? t.patch.patchAllLayers : t.patch.moveAllLayers;
        o["transformOnDrop"] = t.patch.transformOnDrop;
        o["destination"] = t.patch.destination;
    } else if (t.tool == Tool::Remove) {
        o["allLayers"] = t.remove.allLayers;
        o["newLayer"] = t.remove.newLayer;
        o["afterEach"] = t.remove.afterEach;
    } else if (t.tool == Tool::SpotHealing) o["allLayers"] = t.spotHeal.allLayers;
    else if (t.tool == Tool::PaintBucket) {
        o["allLayers"] = t.bucket.allLayers;
        o["tolerance"] = t.bucket.tolerance;
        o["antialias"] = t.bucket.antialias;
    } else if (t.tool == Tool::Gradient) o["classic"] = t.gradient.classic;
    return o;
}

struct Recorder {
    QDir dir;
    std::unique_ptr<QLockFile> lock;
    QFile native, journal;
    QJsonObject metadata;
    QElapsedTimer clock;
    QJsonObject lastTarget, memory;
    qint64 sampledMs = -1000;
    int lastDocument = -1;
    QList<QPointer<const Session>> documents;
    qint64 sequence = 0;
    bool failed = false;

    bool writeMetadata() const
    {
        return save(dir.filePath("session.json"), QJsonDocument(metadata).toJson(QJsonDocument::Compact));
    }

    bool append(const QJsonObject& event)
    {
        // Fichier circulaire à emplacements fixes. On ne réécrit jamais les 99 autres événements,
        // et un arrêt au milieu d'une écriture ne les rend pas illisibles.
        const auto line = QJsonDocument(event).toJson(QJsonDocument::Compact);
        if (line.size() >= slotBytes || !journal.seek((sequence % limit) * slotBytes)) return false;
        if (journal.write(line.leftJustified(slotBytes, ' ')) != slotBytes || !journal.flush()) return false;
        ++sequence;
        return true;
    }
};
std::unique_ptr<Recorder> live;
std::atomic_bool recording = false;

void clearSession(const QDir& dir, QLockFile& lock)
{
    for (const char* f : {"session.json", "events.bin", "fault.bin"}) QFile::remove(dir.filePath(f));
    lock.unlock();
    QDir().rmdir(dir.absolutePath());
}

QJsonObject report(const QDir& dir, bool running)
{
    QJsonObject data = QJsonDocument::fromJson(readFile(dir.filePath("session.json"))).object();
    if (data.value("schema").toInt() != 1) return {};
    const auto journal = readFile(dir.filePath("events.bin"), limit * slotBytes);
    std::map<qint64, QJsonObject> ordered;
    for (qsizetype i = 0; i + slotBytes <= journal.size(); i += slotBytes) {
        const auto event = QJsonDocument::fromJson(journal.mid(i, slotBytes)).object();
        if (!event.isEmpty()) ordered.emplace(event.value("seq").toInteger(), event);
    }
    QJsonArray events;
    for (const auto& pair : ordered) events.append(pair.second);
    data["events"] = events;
    data["eventsRecorded"] = events.isEmpty() ? 0 : events.last().toObject().value("seq").toInteger();
    const auto fault = crashcapture::decode(readFile(dir.filePath("fault.bin"), 8192));
    data["status"] = running ? "running" : fault.isEmpty() ? "interrupted" : "crash";
    if (!fault.isEmpty()) data["fault"] = fault;
    return data;
}

QString label(const QString& key)
{
    static const QHash<QString, const char*> labels{
        {"session.start", QT_TRANSLATE_NOOP("Diagnostics", "Démarrage")},
        {"session.ready", QT_TRANSLATE_NOOP("Diagnostics", "Affichage prêt")},
        {"diagnostic.enabled", QT_TRANSLATE_NOOP("Diagnostics", "Diagnostic activé")},
        {"document.created", QT_TRANSLATE_NOOP("Diagnostics", "Création du document")},
        {"document.activated", QT_TRANSLATE_NOOP("Diagnostics", "Document actif")},
        {"command.begin", QT_TRANSLATE_NOOP("Diagnostics", "Début de commande")},
        {"command.end", QT_TRANSLATE_NOOP("Diagnostics", "Fin de commande")},
        {"file.open.begin", QT_TRANSLATE_NOOP("Diagnostics", "Ouverture")},
        {"file.open.end", QT_TRANSLATE_NOOP("Diagnostics", "Fin de l’ouverture")},
        {"file.save.begin", QT_TRANSLATE_NOOP("Diagnostics", "Enregistrement")},
        {"file.save.end", QT_TRANSLATE_NOOP("Diagnostics", "Fin de l’enregistrement")},
        {"tool.selected", QT_TRANSLATE_NOOP("Diagnostics", "Outil sélectionné")},
        {"tool.refused", QT_TRANSLATE_NOOP("Diagnostics", "Outil indisponible")},
        {"history.commit", QT_TRANSLATE_NOOP("Diagnostics", "Ajout à l’historique")},
        {"filter.apply", QT_TRANSLATE_NOOP("Diagnostics", "Application du filtre")},
        {"filter.preview", QT_TRANSLATE_NOOP("Diagnostics", "Aperçu du filtre")},
        {"adjustment.preview", QT_TRANSLATE_NOOP("Diagnostics", "Aperçu du réglage")},
        {"adjustment.apply", QT_TRANSLATE_NOOP("Diagnostics", "Application du réglage")},
        {"target.changed", QT_TRANSLATE_NOOP("Diagnostics", "Cible modifiée")},
        {"target.leaving", QT_TRANSLATE_NOOP("Diagnostics", "Changement de cible")},
        {"preview.accept", QT_TRANSLATE_NOOP("Diagnostics", "Aperçu validé")},
        {"preview.cancel", QT_TRANSLATE_NOOP("Diagnostics", "Aperçu annulé")},
        {"pointer.press", QT_TRANSLATE_NOOP("Diagnostics", "Clic")},
        {"pointer.release", QT_TRANSLATE_NOOP("Diagnostics", "Relâchement")},
        {"paint.begin", QT_TRANSLATE_NOOP("Diagnostics", "Début du trait")},
        {"paint.finish", QT_TRANSLATE_NOOP("Diagnostics", "Validation du trait")},
        {"paint.end", QT_TRANSLATE_NOOP("Diagnostics", "Fin du trait")},
        {"clone.source.set", QT_TRANSLATE_NOOP("Diagnostics", "Source prélevée")},
        {"clone.source.refused", QT_TRANSLATE_NOOP("Diagnostics", "Prélèvement refusé")},
        {"clone.preview.begin", QT_TRANSLATE_NOOP("Diagnostics", "Calcul de l’incrustation")},
        {"clone.preview.ready", QT_TRANSLATE_NOOP("Diagnostics", "Incrustation prête")},
        {"clone.preview.unavailable", QT_TRANSLATE_NOOP("Diagnostics", "Incrustation indisponible")},
        {"none", QT_TRANSLATE_NOOP("Diagnostics", "Aucun")},
        {"group", QT_TRANSLATE_NOOP("Diagnostics", "Groupe")},
        {"background", QT_TRANSLATE_NOOP("Diagnostics", "Arrière-plan")},
        {"pixels", QT_TRANSLATE_NOOP("Diagnostics", "Pixels")},
        {"adjustment", QT_TRANSLATE_NOOP("Diagnostics", "Réglage")},
        {"fill", QT_TRANSLATE_NOOP("Diagnostics", "Remplissage")},
        {"smart", QT_TRANSLATE_NOOP("Diagnostics", "Objet dynamique")},
        {"shape", QT_TRANSLATE_NOOP("Diagnostics", "Forme")},
        {"text", QT_TRANSLATE_NOOP("Diagnostics", "Texte")},
        {"artboard", QT_TRANSLATE_NOOP("Diagnostics", "Plan de travail")},
        {"frame", QT_TRANSLATE_NOOP("Diagnostics", "Cadre")},
        {"filter", QT_TRANSLATE_NOOP("Diagnostics", "Filtre")},
        {"quickMask", QT_TRANSLATE_NOOP("Diagnostics", "Masque rapide")},
        {"alpha", QT_TRANSLATE_NOOP("Diagnostics", "Couche alpha")},
        {"filterMask", QT_TRANSLATE_NOOP("Diagnostics", "Masque filtrant")},
        {"layerMask", QT_TRANSLATE_NOOP("Diagnostics", "Masque de fusion")},
        {"empty", QT_TRANSLATE_NOOP("Diagnostics", "Calque vide")},
        {"right", QT_TRANSLATE_NOOP("Diagnostics", "Clic droit")},
        {"middle", QT_TRANSLATE_NOOP("Diagnostics", "Clic central")},
        {"shift", QT_TRANSLATE_NOOP("Diagnostics", "Maj")},
        {"noTarget", QT_TRANSLATE_NOOP("Diagnostics", "Aucune")},
    };
    const char* text = labels.value(key);
    return text ? QCoreApplication::translate("Diagnostics", text) : key;
}

QString stepName(const QJsonObject& event)
{
    const auto step = event.value("step").toString();
    if (step != "pointer.press") return label(step);
    const auto details = event.value("details").toObject();
    QStringList gesture;
    if (details.value("ctrl").toBool()) gesture << "Ctrl";
    if (details.value("alt").toBool()) gesture << "Alt";
    if (details.value("shift").toBool()) gesture << label("shift");
    if (details.value("meta").toBool()) gesture << "Meta";
    const int button = details.value("button").toInt();
    gesture << label(button == Qt::RightButton ? "right" : button == Qt::MiddleButton ? "middle" : step);
    return gesture.join(" + ");
}

void fillTimeline(QTreeWidget* timeline, const QJsonArray& events)
{
    timeline->clear();
    for (qsizetype i = events.size(); i > 0; --i) {
        const auto event = events[i - 1].toObject();
        const auto time = QDateTime::fromString(event.value("utc").toString(), Qt::ISODateWithMs).toLocalTime();
        const auto active = event.value("document").toObject().value("active").toObject();
        const auto type = active.value("type").toString();
        QString layer = label(type == "pixels" && active.value("empty").toBool() ? "empty" : type);
        if (active.value("index").toInt(-1) >= 0) layer += QStringLiteral(" · %1").arg(active.value("index").toInt() + 1);
        const auto target = active.value("target").toString();
        const auto tool = event.value("tool").toObject().value("name").toString();
        const auto action = event.value("details").toObject().value("id").toString(tool);
        auto* row = new QTreeWidgetItem(timeline, {time.toString("HH:mm:ss.zzz"), stepName(event), action, layer,
                                                  label(target == "none" ? "noTarget" : target)});
        row->setToolTip(1, event.value("step").toString());
        row->setToolTip(2, action);
    }
    for (int column = 0; column < 4; ++column) timeline->resizeColumnToContents(column);
    timeline->setColumnWidth(2, std::min(250, timeline->columnWidth(2)));
}
} // namespace

bool enabled() { return recording.load(std::memory_order_relaxed) && QThread::currentThread() == qApp->thread(); }

QString fileType(const QString& path)
{
    // N'inscrire que des extensions de formats pris en charge, jamais un suffixe arbitraire.
    static const auto types = imageio::readableSuffixes() + imageio::writableSuffixes() +
        QStringList{"imagine", "psd", "psb", "pdf", "af", "afphoto", "afdesign", "afpub", "dng", "cr2", "cr3", "nef", "arw", "raf", "orf", "rw2"};
    const auto type = QFileInfo(path).suffix().toLower();
    return types.contains(type) ? type : QStringLiteral("other");
}

QJsonObject adjustment(const img::Adjustment& a)
{
    // Les paramètres numériques suffisent. Ne pas sérialiser de table, de nom de préréglage ou de chemin.
    QJsonObject values{{"kind", int(a.kind)}, {"fullFrame", a.needsFullFrame()}};
    using enum img::Adjustment::Kind;
    switch (a.kind) {
    case Posterize: values["levels"] = a.levels; break;
    case Threshold: values["threshold"] = a.threshold; break;
    case BrightnessContrast: values["brightness"] = a.brightness; values["contrast"] = a.contrast; values["legacy"] = a.legacy; break;
    case Exposure: values["exposure"] = a.exposure; values["offset"] = a.offset; values["gamma"] = a.gamma; break;
    case ReplaceColor: values["fuzziness"] = a.fuzziness; [[fallthrough]];
    case HueSaturation: values["hue"] = a.hue; values["saturation"] = a.saturation; values["lightness"] = a.lightness; values["colorize"] = a.colorize; break;
    case Curves: values["points"] = int(a.curveMaster.size()); values["pencil"] = a.curvePencil; break;
    case Levels: values["gamma"] = a.levelsMaster.gamma; values["black"] = a.levelsMaster.inBlack; values["white"] = a.levelsMaster.inWhite; break;
    case Vibrance: values["vibrance"] = a.vibrance; values["saturation"] = a.vibranceSaturation; break;
    case GradientMap: values["stops"] = int(a.gradientStops.size()); values["reverse"] = a.reverse; values["dither"] = a.dither; break;
    case ColorLookup: values["lutSize"] = a.lutSize; values["tetrahedral"] = a.tetrahedral; break;
    case ClarityDehaze: values["clarity"] = a.clarity; values["dehaze"] = a.dehaze; break;
    case Grain: values["grain"] = a.grainAmount; values["size"] = a.grainSize; values["roughness"] = a.grainRoughness; break;
    case Light: values["highlights"] = a.highlights; values["shadows"] = a.shadows; values["whites"] = a.whites; values["blacks"] = a.blacks; break;
    default: break;
    }
    return values;
}

bool start(const QString& directory)
{
    if (live) return true;
    const QString path = root(directory);
    if (path.isEmpty() || !QDir().mkpath(path)) return false;
    QFile::setPermissions(path, privateFile | QFile::ExeOwner);
    auto r = std::make_unique<Recorder>();
    r->clock.start();
    r->dir = QDir(QDir(path).filePath("pending-" + QUuid::createUuid().toString(QUuid::WithoutBraces)));
    if (!QDir().mkdir(r->dir.absolutePath())) return false;
    QFile::setPermissions(r->dir.absolutePath(), privateFile | QFile::ExeOwner);
    r->lock = std::make_unique<QLockFile>(r->dir.filePath("owner.lock"));
    r->lock->setStaleLockTime(0);
    if (!r->lock->tryLock()) return false;
    r->native.setFileName(r->dir.filePath("fault.bin"));
    if (!r->native.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Unbuffered)) {
        clearSession(r->dir, *r->lock);
        return false;
    }
    r->native.setPermissions(privateFile);
    r->journal.setFileName(r->dir.filePath("events.bin"));
    if (!r->journal.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        r->native.close();
        clearSession(r->dir, *r->lock);
        return false;
    }
    r->journal.setPermissions(privateFile);
    QJsonObject platform{{"os", QSysInfo::prettyProductName()}, {"kernel", QSysInfo::kernelVersion()},
                         {"architecture", QSysInfo::currentCpuArchitecture()}, {"threads", QThread::idealThreadCount()},
                         {"qt", qVersion()}, {"qtBuild", QT_VERSION_STR}, {"platform", QGuiApplication::platformName()},
                         {"language", QLocale().name()}, {"screens", int(QGuiApplication::screens().size())}};
    if (const auto* screen = QGuiApplication::primaryScreen()) platform["displayScale"] = screen->devicePixelRatio();
    const auto native = crashcapture::install(r->native);
    QJsonObject build{{"version", QCoreApplication::applicationVersion()}, {"abi", QSysInfo::buildAbi()}};
#ifdef IMAGINE_REVISION
    build["revision"] = IMAGINE_REVISION;
#endif
    if (native.value("buildId").toString().isEmpty()) {
        QFile exe(QCoreApplication::applicationFilePath());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (exe.open(QIODevice::ReadOnly) && hash.addData(&exe)) build["sha256"] = QString::fromLatin1(hash.result().toHex());
    }
    r->metadata = {{"schema", 1}, {"startedUtc", now()}, {"pid", QCoreApplication::applicationPid()},
                   {"build", build}, {"system", platform}, {"native", native}};
    live = std::move(r);
    recording = true;
    record("session.start");
    if (live->failed || !live->writeMetadata()) {
        stop();
        return false;
    }
    return true;
}

void graphicsReady()
{
    if (!live) return;
    const QSettings prefs;
    live->metadata["performance"] = QJsonObject{{"historyStates", prefs.value("prefs/historyStates", 50).toInt()},
                                                {"cacheLevels", prefs.value("prefs/cacheLevels", 4).toInt()}};
    live->metadata["graphics"] = QJsonObject{{"accelerated", GlView::available()},
                                              {"renderer", GlView::available() ? GlView::description() : QStringLiteral("QPainter")},
                                              {"gpuRequested", prefs.value("prefs/useGpu", true).toBool()}};
    if (!live->writeMetadata()) live->failed = true;
    record("session.ready");
}

void stop()
{
    if (!live) return;
    recording = false;
    crashcapture::uninstall();
    live->native.close();
    live->journal.close();
    clearSession(live->dir, *live->lock);
    live.reset();
}

void record(const char* step, const Session* session, ToolState* tools, const QJsonObject& details)
{
    if (!enabled() || live->failed) return;
    QJsonObject event{{"seq", live->sequence + 1}, {"utc", now()}, {"elapsedMs", live->clock.elapsed()}, {"step", step}};
    if (session) {
        int index = live->documents.indexOf(session);
        if (index < 0) {
            index = live->documents.size();
            live->documents.append(session);
        }
        event["documentId"] = index + 1;
        const auto state = document(*session);
        if (qstrcmp(step, "target.changed") == 0 && live->lastDocument == index && live->lastTarget == state) return;
        live->lastDocument = index;
        live->lastTarget = state;
        event["document"] = state;
    }
    if (tools) event["tool"] = options(*tools, session);
    if (!details.isEmpty()) event["details"] = details;
    const qint64 elapsed = live->clock.elapsed();
    if (elapsed - live->sampledMs >= 1000) {
        live->memory = crashcapture::memory();
        live->sampledMs = elapsed;
    }
    if (!live->memory.isEmpty()) event["memoryMiB"] = live->memory;
    if (!live->append(event)) {
        live->failed = true;
        live->metadata["journalWriteFailed"] = true;
        live->writeMetadata();
    }
}

void input(const char* step, const Session* session, ToolState* tools, Qt::MouseButton button,
           Qt::KeyboardModifiers mods, bool eraser, double zoom, bool tablet)
{
    if (!enabled()) return;
    record(step, session, tools, {{"button", int(button)}, {"alt", mods.testFlag(Qt::AltModifier)},
                                   {"shift", mods.testFlag(Qt::ShiftModifier)}, {"ctrl", mods.testFlag(Qt::ControlModifier)},
                                   {"meta", mods.testFlag(Qt::MetaModifier)}, {"eraser", eraser}, {"tablet", tablet}, {"zoom", zoom}});
}

QStringList reports(const QString& directory)
{
    const QString path = root(directory);
    if (path.isEmpty()) return {};
    // La rotation ne doit jamais toucher un export personnel enregistré dans le même dossier.
    static const QRegularExpression names(R"(^report-[0-9]{8}-[0-9]{9}-[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}[.]json$)");
    return QDir(path).entryList({"report-*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::Reversed).filter(names);
}

QStringList recover(const QString& directory)
{
    const auto path = root(directory);
    if (path.isEmpty() || !QDir(path).exists()) return {};
    const QDir storage(path);
    QStringList added;
    const auto pending = storage.entryList({"pending-*"}, QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot);
    for (const auto& folder : pending) {
        if (QUuid::fromString(folder.mid(8)).isNull()) continue;
        const QDir dir(storage.filePath(folder));
        if (live && live->dir == dir) continue;
        QLockFile lock(dir.filePath("owner.lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock()) continue;
        auto data = report(dir, false);
        if (data.isEmpty()) continue;
        data["recoveredUtc"] = now();
        auto stamp = QDateTime::fromString(data.value("startedUtc").toString(), Qt::ISODateWithMs).toUTC().toString("yyyyMMdd-HHmmsszzz");
        if (stamp.isEmpty()) continue;
        const QString file = "report-" + stamp + "-" + folder.mid(8) + ".json";
        if (!save(storage.filePath(file), QJsonDocument(data).toJson(QJsonDocument::Compact))) continue;
        added.append(file);
        clearSession(dir, lock);
    }
    const QStringList all = reports(path);
    for (int i = keepReports; i < all.size(); ++i) QFile::remove(storage.filePath(all[i]));
    added.sort();
    return added;
}

QJsonObject current()
{
    if (!live) return {};
    auto data = report(live->dir, true);
    data["exportedUtc"] = now();
    if (live->failed) data["journalWriteFailed"] = true;
    return data;
}

void showReports(QWidget* parent, const QString& recovered)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("diagnosticReports"));
    dlg.setWindowTitle(QCoreApplication::translate("Diagnostics", "Rapports de plantage"));
    dlg.resize(780, 600);
    auto* layout = new QVBoxLayout(&dlg);
    auto* intro = new QLabel(enabled() ? QCoreApplication::translate("Diagnostics", "Diagnostic actif. Les 100 derniers événements restent sur cet ordinateur. Rien n’est envoyé automatiquement.")
                                       : QCoreApplication::translate("Diagnostics", "Diagnostic désactivé. Activez-le dans Édition › Préférences › Performances avant de reproduire un problème."));
    intro->setWordWrap(true);
    layout->addWidget(intro);
    auto* list = new QComboBox;
    list->setObjectName(QStringLiteral("diagnosticList"));
    layout->addWidget(list);
    const QDir storage(root());
    for (const auto& file : reports()) {
        const auto data = QJsonDocument::fromJson(readFile(storage.filePath(file))).object();
        const auto date = QDateTime::fromString(data.value("startedUtc").toString(), Qt::ISODateWithMs).toLocalTime();
        const auto reason = data.value("fault").toObject().value("reason").toString(QCoreApplication::translate("Diagnostics", "Session interrompue"));
        list->addItem(QLocale().toString(date, QLocale::ShortFormat) + "   ·   " + reason + "   ·   " + data.value("build").toObject().value("version").toString(), file);
    }
    if (enabled()) list->addItem(QCoreApplication::translate("Diagnostics", "Session en cours"), QString());
    if (!recovered.isEmpty() && list->findData(recovered) >= 0) list->setCurrentIndex(list->findData(recovered));
    auto* summary = new QLabel;
    summary->setWordWrap(true);
    summary->setTextFormat(Qt::PlainText);
    layout->addWidget(summary);
    auto* tabs = new QTabWidget;
    auto* timeline = new QTreeWidget;
    timeline->setObjectName(QStringLiteral("diagnosticTimeline"));
    timeline->setRootIsDecorated(false);
    timeline->setAlternatingRowColors(true);
    timeline->setHeaderLabels({QCoreApplication::translate("Diagnostics", "Heure"), QCoreApplication::translate("Diagnostics", "Étape"),
                               QCoreApplication::translate("Diagnostics", "Outil ou commande"), QCoreApplication::translate("Diagnostics", "Calque"),
                               QCoreApplication::translate("Diagnostics", "Cible")});
    tabs->addTab(timeline, QCoreApplication::translate("Diagnostics", "Chronologie"));
    auto* text = new QPlainTextEdit;
    text->setObjectName(QStringLiteral("diagnosticJson"));
    text->setReadOnly(true);
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    tabs->addTab(text, QCoreApplication::translate("Diagnostics", "Rapport JSON"));
    layout->addWidget(tabs, 1);
    auto* note = new QLabel(QCoreApplication::translate("Diagnostics", "Vérifiez le rapport avant de le partager. Il contient la configuration, les outils, les réglages techniques et, si possible, la pile d’appels. Les dix derniers rapports sont conservés."));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* copy = buttons->addButton(QCoreApplication::translate("Diagnostics", "Copier le JSON"), QDialogButtonBox::ActionRole);
    copy->setObjectName(QStringLiteral("diagnosticCopy"));
    auto* download = buttons->addButton(QCoreApplication::translate("Diagnostics", "Enregistrer sous…"), QDialogButtonBox::ActionRole);
    auto* remove = buttons->addButton(QCoreApplication::translate("Diagnostics", "Supprimer…"), QDialogButtonBox::ActionRole);
    layout->addWidget(buttons);
    const auto refresh = [&] {
        const auto file = list->currentData().toString();
        const auto data = file.isEmpty() ? current() : QJsonDocument::fromJson(readFile(storage.filePath(file))).object();
        copy->setEnabled(!data.isEmpty());
        download->setEnabled(!data.isEmpty());
        remove->setEnabled(!file.isEmpty());
        list->setEnabled(list->count() > 0);
        text->setPlainText(data.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(data).toJson()));
        fillTimeline(timeline, data.value("events").toArray());
        if (data.isEmpty()) {
            summary->setText(list->count() ? QCoreApplication::translate("Diagnostics", "Ce rapport est illisible.") : QCoreApplication::translate("Diagnostics", "Aucun rapport enregistré."));
            return;
        }
        const auto fault = data.value("fault").toObject();
        QString caption = file.isEmpty() ? QCoreApplication::translate("Diagnostics", "État actuel de la session.")
                          : fault.isEmpty() ? QCoreApplication::translate("Diagnostics", "La session s’est arrêtée sans fermeture normale. La cause n’a pas pu être déterminée.")
                                            : QCoreApplication::translate("Diagnostics", "Plantage détecté (%1) dans le fil %2.").arg(fault.value("reason").toString()).arg(fault.value("thread").toInteger());
        const auto events = data.value("events").toArray();
        if (!events.isEmpty()) {
            const auto last = events.last().toObject();
            const auto tool = last.value("tool").toObject().value("name").toString();
            caption += " " + QCoreApplication::translate("Diagnostics", "La dernière étape enregistrée est « %1 ».").arg(stepName(last) + (tool.isEmpty() ? QString() : " · " + tool));
        }
        if (data.value("journalWriteFailed").toBool()) caption += " " + QCoreApplication::translate("Diagnostics", "Écriture du journal interrompue. Le rapport est incomplet.");
        summary->setText(caption);
    };
    QObject::connect(list, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(copy, &QPushButton::clicked, &dlg, [&] { QApplication::clipboard()->setText(text->toPlainText()); });
    QObject::connect(download, &QPushButton::clicked, &dlg, [&] {
        const QString file = QFileDialog::getSaveFileName(&dlg, QCoreApplication::translate("Diagnostics", "Enregistrer le rapport"), QStringLiteral("Imagine-diagnostic.json"), QCoreApplication::translate("Diagnostics", "Rapport JSON (*.json)"));
        if (!file.isEmpty() && !save(file, text->toPlainText().toUtf8()))
            QMessageBox::warning(&dlg, QCoreApplication::translate("Diagnostics", "Rapports de plantage"), QCoreApplication::translate("Diagnostics", "Impossible d’enregistrer ce rapport."));
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [&] {
        const QString file = list->currentData().toString();
        if (file.isEmpty() || QMessageBox::question(&dlg, QCoreApplication::translate("Diagnostics", "Rapports de plantage"), QCoreApplication::translate("Diagnostics", "Supprimer définitivement ce rapport de cet ordinateur ?"),
                                                   QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        if (QFile::remove(storage.filePath(file))) list->removeItem(list->currentIndex());
        else QMessageBox::warning(&dlg, QCoreApplication::translate("Diagnostics", "Rapports de plantage"), QCoreApplication::translate("Diagnostics", "Impossible de supprimer ce rapport."));
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    refresh();
    dlg.exec();
}
} // namespace diagnostics

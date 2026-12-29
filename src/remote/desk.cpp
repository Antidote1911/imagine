#include "desk.h"

#include "actionspanel.h"
#include "affinityfile.h"
#include "args.h"
#include "canvaswidget.h"
#include "commandhints.h"
#include "documentio.h"
#include "files.h"
#include "imageio.h"
#include "info.h"
#include "newdocdialog.h"
#include "orafile.h"
#include "policy.h"
#include "scratchdisk.h"
#include "session.h"
#include "wire.h"

#include <QApplication>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTabWidget>
#include <QTemporaryDir>

namespace remote {

using cli::text;

namespace {

constexpr const char* kWriteBack = "remoteWriteBack"; // le document vient du dossier où l'on écrit
constexpr const char* kReplaced = "remoteReplaced";   // un autre document a pris son fichier

std::string utf8(const QString& s) { return s.toStdString(); }
Value strings(const QStringList& list)
{
    Value v = Value::array();
    for (const QString& s : list) v.items().push_back(Value(utf8(s)));
    return v;
}
Refusal noDocument() { return {kNoDocument, text(QT_TRANSLATE_NOOP("cli", "aucun document ouvert"))}; }

// Les options d'enregistrement, nommées comme celles de la ligne de commande
cli::Args saveArgs(const Fields& f)
{
    cli::Args a;
    const auto choice = [&](const char* name, const char* option, std::initializer_list<const char*> values) {
        const QString v = f.string(name);
        if (v.isNull()) return;
        if (std::ranges::none_of(values, [&](const char* x) { return v == QLatin1String(x); })) {
            QStringList all;
            for (const char* x : values) all << QLatin1String(x);
            throw Fields::wrong(name, all.join(QStringLiteral(", ")));
        }
        a.values.insert(QLatin1String(option), v);
    };
    const auto bits = [&](const char* name, const char* option, std::initializer_list<int> values) {
        const auto v = f.whole(name, 0, 64);
        if (!v) return;
        if (std::ranges::find(values, *v) == values.end()) throw Fields::wrong(name, QStringLiteral("8, 10, 12, 16, 24, 32"));
        a.values.insert(QLatin1String(option), QString::number(*v));
    };
    if (const auto q = f.whole("quality", 1, 100)) a.values.insert(QStringLiteral("quality"), QString::number(*q));
    choice("tiffCompression", "tiff-compression", {"none", "lzw", "zip"});
    choice("ddsCompression", "dds-compression", {"none", "bc1", "bc2", "bc3"});
    choice("jpegFormat", "jpeg-format", {"baseline", "optimized", "progressive"});
    bits("tgaBits", "tga-bits", {24, 32});
    bits("dpxBits", "dpx-bits", {8, 10, 12, 16});
    if (f.flag("tiffLayers", false)) a.values.insert(QStringLiteral("tiff-layers"), {});
    if (f.flag("tiffPyramid", false)) a.values.insert(QStringLiteral("tiff-pyramid"), {});
    if (f.flag("ddsMipmaps", false)) a.values.insert(QStringLiteral("dds-mipmaps"), {});
    if (f.get("tiffTransparency")) a.values.insert(QStringLiteral("tiff-transparency"), f.flag("tiffTransparency", true) ? QStringLiteral("on") : QStringLiteral("off"));
    if (!f.flag("maximizeCompatibility", true)) a.values.insert(QStringLiteral("no-maximize-compatibility"), {});
    return a;
}

bool layered(const QString& suffix) { return suffix == QLatin1String("imagine") || suffix == QLatin1String("psd") || suffix == QLatin1String("psb") || orafile::isSuffix(suffix); }

// Écrit doc dans le fichier déjà autorisé path ; rend ce que le fichier ne garde pas. folder : l'avis du dossier non mis sur disque
QStringList written(const img::Document& doc, const QString& path, const QString& format, const cli::Args& args, QString& folder)
{
    try {
        return cli::save(doc, path, format, args, &folder);
    } catch (const cli::Error& e) {
        throw Refusal{cli::canWrite(cli::writeSuffix(path, format)) ? kInternal : kInvalid, e.message};
    }
}

// Les fichiers d'une exportation : jamais par-dessus un fichier, et retirés si elle échoue
class Sequence {
public:
    Sequence(QString dir, QString shown) : dir_(std::move(dir)), shown_(std::move(shown)) {}
    ~Sequence()
    {
        if (kept_) return;
        for (const QString& name : std::as_const(names_)) QFile::remove(path(name));
    }
    void write(const QString& name, const img::Document& doc, const cli::Args& args)
    {
        const QFileInfo there(path(name));
        if (name.contains(u'/') || name.contains(u'\\')) throw Refusal{kPath, text(QT_TRANSLATE_NOOP("cli", "« %1 » n'est pas un nom de fichier")).arg(name)};
        if (there.exists() || there.isSymLink()) throw Refusal{kPath, text(QT_TRANSLATE_NOOP("cli", "« %1 » existe déjà : une exportation ne remplace aucun fichier")).arg(name)};
        names_ << name;
        QString folder;
        written(doc, path(name), {}, args, folder);
        if (!folder.isEmpty()) folder_ = folder;
    }
    Value done()
    {
        kept_ = true;
        Value v = Value::object(), files = Value::array();
        for (const QString& name : std::as_const(names_)) files.items().push_back(Value(utf8(shown_ + u'/' + name)));
        v.set("files", files);
        v.set("count", static_cast<double>(names_.size()));
        if (!folder_.isEmpty()) v.set("warnings", strings({folder_}));
        return v;
    }

private:
    QString path(const QString& name) const { return dir_ + u'/' + name; }
    QString dir_, shown_, folder_;
    QStringList names_;
    bool kept_ = false;
};

} // namespace

// ---------------------------------------------------------------- les paramètres

Fields::Fields(const Value& v, std::initializer_list<const char*> names) : v_(v)
{
    if (v.isNull()) return;
    if (!v.isObject()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "les paramètres sont un objet JSON"))};
    for (const auto& [k, value] : v.members())
        if (std::ranges::none_of(names, [&](const char* n) { return k == n; })) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "paramètre inconnu « %1 »")).arg(QString::fromStdString(k))};
}
Refusal Fields::wrong(const char* name, const QString& expected)
{
    return {kInvalid, text(QT_TRANSLATE_NOOP("cli", "« %1 » refusé ; attendu : %2")).arg(QLatin1String(name), expected)};
}
const Value* Fields::get(const char* name) const
{
    const Value* v = v_.find(name);
    return v && !v->isNull() ? v : nullptr;
}
QString Fields::string(const char* name) const
{
    const Value* v = get(name);
    if (!v) return {};
    if (!v->isString()) throw wrong(name, text(QT_TRANSLATE_NOOP("cli", "un texte")));
    const QString s = QString::fromStdString(v->toString());
    return s.isNull() ? QStringLiteral("") : s;
}
QString Fields::needed(const char* name) const
{
    const QString s = string(name);
    if (s.isNull()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "le paramètre « %1 » manque")).arg(QLatin1String(name))};
    return s;
}
bool Fields::flag(const char* name, bool other) const
{
    const Value* v = get(name);
    if (!v) return other;
    if (!v->isBool()) throw wrong(name, QStringLiteral("true, false"));
    return v->toBool();
}
std::optional<double> Fields::number(const char* name) const
{
    const Value* v = get(name);
    if (!v) return std::nullopt;
    if (!v->isNumber() || !std::isfinite(v->toNumber())) throw wrong(name, text(QT_TRANSLATE_NOOP("cli", "un nombre")));
    return v->toNumber();
}
std::optional<int> Fields::whole(const char* name, int lo, int hi) const
{
    const Value* v = get(name);
    if (!v) return std::nullopt;
    if (!v->isNumber() || !(v->toNumber() >= lo && v->toNumber() <= hi) || v->toNumber() != std::floor(v->toNumber()))
        throw wrong(name, text(QT_TRANSLATE_NOOP("cli", "un nombre entier de %1 à %2")).arg(lo).arg(hi));
    return static_cast<int>(v->toNumber());
}

// ---------------------------------------------------------------- les documents

Desk::Desk(cli::Player& player, Workspace files, bool live) : player_(player), files_(std::move(files)), live_(live)
{
    player_.allow = [this](const img::ActionStep& step) { return stepRefusal(player_.window(), step); };
    // Sans écran, les fichiers liés d'un document ne sont pas suivis : leurs chemins sont des données du document
    if (live_) return;
    player_.window().setProperty("linksNotWatched", true);
    closed_.emplace();
}

const std::vector<std::string>& Desk::methods()
{
    static const std::vector<std::string> all{"engine.execute", "jobs.list", "jobs.cancel", "engine.commands", "session.list", "doc.open", "doc.place", "doc.replaceSmartObject", "doc.new", "doc.save",
                                              "doc.exportLayers", "doc.exportDataSets", "doc.importDataSets", "doc.inspect", "doc.render", "doc.select", "doc.close", "batch", "methods"};
    return all;
}

CanvasWidget* Desk::canvas(const Value& params) const
{
    MainWindow& w = player_.window();
    const Value* index = params.find("index");
    CanvasWidget* c = nullptr;
    if (!index || index->isNull()) {
        if (!(c = w.currentCanvas())) throw noDocument();
        return c;
    }
    const double i = index->isNumber() ? index->toNumber() : -1;
    if (i < 0 || i != std::floor(i)) throw Fields::wrong("index", text(QT_TRANSLATE_NOOP("cli", "un nombre entier positif ou nul")));
    if (i >= w.documentArea()->count()) throw Refusal{kNoDocument, text(QT_TRANSLATE_NOOP("cli", "aucun document n° %1")).arg(i)};
    return w.canvasAt(static_cast<int>(i));
}

template <class Work> Value Desk::onDocument(const Value& params, Work work)
{
    MainWindow& w = player_.window();
    const QPointer<CanvasWidget> target = canvas(params), before = w.currentCanvas();
    const auto show = [&](CanvasWidget* c) {
        if (c && c != w.currentCanvas()) w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c));
    };
    show(target);
    const auto back = qScopeGuard([&] { show(before); });
    return work(w.currentSession());
}

Value Desk::sessions() const
{
    MainWindow& w = player_.window();
    Value v = Value::object(), list = Value::array();
    const int current = w.documentArea()->indexOf(w.currentCanvas());
    v.set("active", w.currentCanvas() ? Value(current) : Value());
    for (int i = 0; i < w.documentArea()->count(); ++i) {
        const CanvasWidget* c = w.canvasAt(i);
        const Session* s = c->session();
        Value d = Value::object();
        d.set("index", i);
        d.set("name", utf8(s->title()));
        d.set("path", s->path().isEmpty() ? Value() : Value(utf8(s->path())));
        d.set("width", s->doc().width());
        d.set("height", s->doc().height());
        d.set("dirty", s->isModified());
        list.items().push_back(d);
    }
    v.set("documents", list);
    return v;
}

Value Desk::inspect(const Value& params) const
{
    const Session* s = canvas(params)->session();
    Value v = cli::describe(s->doc(), s->path(), false, s->title());
    v.set("dirty", s->isModified());
    return v;
}

Value Desk::open(const Value& params)
{
    const Fields f(params, {"path"});
    const QString asked = f.needed("path");
    bool writeBack = false;
    const QString file = files_.readable(asked, &writeBack);
    MainWindow& w = player_.window();
    Value v = Value::object();
    const auto tell = [&](const QStringList& warnings) {
        const Session* s = w.currentSession();
        v.set("index", w.documentArea()->indexOf(w.currentCanvas()));
        v.set("name", utf8(s->title()));
        v.set("width", s->doc().width());
        v.set("height", s->doc().height());
        v.set("layers", s->doc().layerCount());
        v.set("warnings", strings(warnings));
        return v;
    };
    const bool model = cli::suffixOf(file) == QLatin1String("psdt"); // un modèle s'ouvre chaque fois comme un document neuf
    for (int i = 0; !model && i < w.documentArea()->count(); ++i) {
        const Session* s = w.canvasAt(i)->session();
        if (s->path().isEmpty() || s->property(kReplaced).toBool() || !cli::sameFile(s->path(), file)) continue;
        w.documentArea()->tabs()->setCurrentIndex(i);
        tell({});
        v.set("alreadyOpen", true);
        return v;
    }
    QStringList warnings;
    img::Document doc;
    try {
        doc = cli::open(file, warnings);
    } catch (const cli::Error& e) {
        throw Refusal{kInvalid, e.message};
    }
    warnings << cli::missingFontWarnings(doc);
    // Ses liens ne sont pas suivis, même dans la fenêtre ouverte : leurs chemins sont des données du document
    w.setProperty("linksNotWatched", true);
    const auto watch = qScopeGuard([&] { w.setProperty("linksNotWatched", !live_); });
    const bool native = cli::suffixOf(file) == QLatin1String("imagine");
    std::optional<img::Document> read;
    if (native) read = doc;
    CanvasWidget* c = w.addDocument(std::move(doc), model ? QString() : file, QFileInfo(file).completeBaseName());
    c->session()->setProperty(kWriteBack, writeBack);
    if (read) c->session()->loadHistory(file, std::move(*read), w.scratch() ? w.scratch()->shared() : nullptr); // le fichier réécrit le garde
    return tell(warnings);
}

Value Desk::save(const Value& params)
{
    const Fields f(params, {"path", "format", "index", "quality", "tiffLayers", "tiffCompression", "tiffTransparency", "tiffPyramid", "tgaBits", "dpxBits", "ddsCompression", "ddsMipmaps",
                            "jpegFormat", "maximizeCompatibility"});
    const cli::Args args = saveArgs(f);
    const QString path = f.string("path"), format = f.string("format").toLower();
    player_.window().waitForSave();
    CanvasWidget* c = canvas(params);
    Session* s = c->session();
    if (s->isTransforming() || c->isEditingText() || c->isStroking()) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "une transformation, un texte ou un trait est en cours dans ce document"))};
    QString target = path;
    if (path.isNull()) {
        // Sans chemin, seul un fichier qui garde tout le document est réécrit, dans son format : jamais une copie aplatie
        // sur l'original, ni un fichier lu dans un autre dossier
        const QString own = s->path(), suffix = cli::suffixOf(own);
        if (own.isEmpty()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "ce document n'a pas de fichier : donnez « path »"))};
        if (!live_ && !s->property(kWriteBack).toBool()) throw Refusal{kPath, text(QT_TRANSLATE_NOOP("cli", "ce document ne vient pas du dossier d'écriture : donnez « path »"))};
        target = files_.writable(own);
        QStringList lost;
        if (layered(suffix) && suffix != QLatin1String("imagine")) {
            const QTemporaryDir trial;
            QString none;
            lost = written(s->doc(), trial.filePath(QStringLiteral("essai.") + suffix), {}, args, none);
        }
        if (!layered(suffix) || !lost.isEmpty() || (!format.isEmpty() && cli::writeSuffix({}, format) != suffix))
            throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "donnez « path » : sans lui, seul un document Imagine, PSD, PSB ou OpenRaster qui garde tout est réécrit dans son format")) +
                                        (lost.isEmpty() ? QString() : QStringLiteral(" (") + lost.join(QStringLiteral(" ; ")) + u')')};
    } else {
        target = files_.writable(path);
    }
    QString why;
    MainWindow& w = player_.window();
    if (w.refuseMockupExport(s, target, &why)) throw Refusal{kInvalid, why};
    const QString suffix = cli::writeSuffix(target, format);
    QStringList warnings;
    QString folder; // le document est écrit, son dossier peut-être pas sur disque (PhotoCraft #5420)
    QString note; // de l'historique enregistré avec le document ; le document, lui, est entier
    if (suffix == QLatin1String("imagine") && s->historyStored()) {
        if (!s->writeNative(target, why, std::nullopt, &note)) throw Refusal{kInternal, why};
        folder = why;
    } else warnings = written(s->doc(), target, format, args, folder);
    const bool whole = layered(suffix) && warnings.isEmpty();
    // Un autre document lu dans ce fichier n'est plus celui du disque
    for (int i = 0; i < w.documentArea()->count(); ++i)
        if (Session* other = w.canvasAt(i)->session(); other != s && !other->path().isEmpty() && cli::sameFile(other->path(), target)) {
            other->setProperty(kReplaced, true);
            other->setFileReplaced();
        }
    if (whole) {
        s->markSaved(target);
        s->setProperty(kWriteBack, true);
        s->setProperty(kReplaced, false);
    }
    for (const QString& more : {note, folder})
        if (!more.isEmpty()) warnings << more;
    warnings << cli::missingFontWarnings(s->doc());
    Value v = Value::object();
    v.set("path", utf8(path.isNull() ? target : path));
    v.set("warnings", strings(warnings));
    return v;
}

QByteArray Desk::preview(const Value& params, const char* sideName) const
{
    const Fields f(params, {"index", "path", sideName});
    const int asked = f.whole(sideName, 0, std::numeric_limits<int>::max()).value_or(1024);
    const img::Document& doc = canvas(params)->session()->doc();
    if (qint64(doc.width()) * doc.height() > kMaxPreviewSource) throw Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "le document a plus de %1 pixels : trop pour un aperçu")).arg(kMaxPreviewSource)};
    const int side = asked == 0 ? std::max(doc.width(), doc.height()) : asked;
    if (side > kMaxPreviewSide) throw Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "le côté d'un aperçu ne dépasse pas %1 pixels")).arg(kMaxPreviewSide)};
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    if (!imageio::filePreview(doc, side).save(&buffer, "PNG")) throw Refusal{kInternal, text(QT_TRANSLATE_NOOP("cli", "l'aperçu n'a pas pu être dessiné"))};
    if (png.size() > kMaxPng) throw Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "l'aperçu dépasse %1 octets : demandez un côté plus petit")).arg(kMaxPng)};
    return png;
}

void Desk::writePng(const QString& path, const QByteArray& png, Value& answer) const
{
    QString error;
    if (!documentio::writeBytes(files_.writable(path), png, error)) throw Refusal{kInternal, error};
    answer.set("path", utf8(path));
    answer.set("bytes", static_cast<double>(png.size()));
    if (!error.isEmpty()) answer.set("warnings", strings({error})); // le dossier n'est pas sur disque
}

Value Desk::close(const Value& params)
{
    Fields(params, {"index"});
    CanvasWidget* c = canvas(params);
    const cli::Outcome o = player_.guarded([&] { player_.window().closeDocumentView(c); });
    if (!o.ok) throw Refusal{kDisabled, o.why};
    return sessions();
}

Value Desk::placed(const Value& params, bool replace)
{
    const Fields f(params, {"path", "index"});
    const QString file = files_.readable(f.needed("path"));
    return onDocument(params, [&](Session* s) {
        const img::Document& doc = s->doc();
        if (replace && (!doc.hasActive() || !doc.layer(doc.active()).smart)) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "le calque actif n'est pas un objet dynamique"))};
        if (replace && !doc.layer(doc.active()).smart->linkedPath.empty()) throw Refusal{kPath, text(QT_TRANSLATE_NOOP("cli", "cet objet dynamique est lié à un fichier : seul un objet incorporé se remplace ici"))};
        MainWindow& w = player_.window();
        const cli::Outcome o = player_.guarded([&] {
            if (replace) {
                w.replaceSmartContents(file);
                return;
            }
            w.placeFile(false, file);
            if (s->isTransforming()) w.currentCanvas()->commitTransform();
        });
        if (!o.ok) throw Refusal{kInvalid, o.why};
        Value v = Value::object();
        v.set("layer", static_cast<double>(s->doc().layer(s->doc().active()).uid));
        v.set("name", s->doc().layer(s->doc().active()).name);
        v.set("warnings", strings(o.warnings));
        return v;
    });
}

Value Desk::exportLayers(const Value& params)
{
    const Fields f(params, {"dir", "index", "format", "prefix", "visibleOnly", "quality"});
    const QString shown = f.needed("dir"), format = f.get("format") ? cli::writeSuffix({}, f.string("format")) : QStringLiteral("png");
    const bool visibleOnly = f.flag("visibleOnly", true);
    cli::Args args;
    if (const auto q = f.whole("quality", 0, 12)) args.values.insert(QStringLiteral("quality"), QString::number(std::max(1, img::jpegQualityPercent(*q))));
    if (!cli::canWrite(format)) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "le format « %1 » ne s'écrit pas")).arg(format)};
    const Session* s = canvas(params)->session();
    const QString prefix = f.get("prefix") ? f.string("prefix") : QFileInfo(s->title()).completeBaseName();
    Sequence out(files_.exportDir(shown), shown);
    Value skipped = Value::array();
    const auto files = s->layerFileNames(prefix, false), seen = s->layerFileNames(prefix, true);
    for (const Session::LayerFile& file : files) {
        const img::Layer& l = s->doc().layer(file.layer);
        const char* why = l.adjustment ? QT_TRANSLATE_NOOP("cli", "calque de réglage")
                        : visibleOnly && std::ranges::none_of(seen, [&](const auto& x) { return x.layer == file.layer; }) ? QT_TRANSLATE_NOOP("cli", "calque masqué")
                                                                                                                       : nullptr;
        const QImage image = why ? QImage() : s->renderLayerAlone(file.layer, false);
        if (!why && image.isNull()) why = QT_TRANSLATE_NOOP("cli", "calque vide");
        if (why) {
            Value v = Value::object();
            v.set("layer", static_cast<double>(l.uid));
            v.set("name", l.name);
            v.set("reason", utf8(text(why)));
            skipped.items().push_back(v);
            continue;
        }
        img::Document one = Session::documentFromImage(image);
        one.resolution = s->doc().resolution;
        out.write(file.name + u'.' + format, one, args);
    }
    Value v = out.done();
    v.set("skipped", skipped);
    return v;
}

Value Desk::exportDataSets(const Value& params)
{
    const Fields f(params, {"dir", "index", "naming"});
    const QString shown = f.needed("dir");
    Session* s = canvas(params)->session();
    const img::Variables vars = s->doc().variables;
    if (vars.dataSets.empty()) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "ce document n'a pas d'ensemble de données"))};
    img::DataExportNaming naming;
    if (f.get("naming")) naming.pattern = utf8(f.string("naming"));
    std::vector<std::string> names;
    std::pair<std::string, std::string> clash;
    // Tous les noms avant le premier fichier
    if (!img::dataSetFileNames(vars, utf8(s->title()), naming, names, clash))
        throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "les ensembles « %1 » et « %2 » donneraient le même fichier")).arg(QString::fromStdString(clash.first), QString::fromStdString(clash.second))};
    // Une image de remplacement est lue comme les autres fichiers : sous un dossier accordé
    const img::ImageLoader load = [this](const std::string& path) {
        img::LoadedImage got;
        const auto refused = attempt([&] {
            QStringList notes;
            img::Document doc = cli::open(files_.readable(QString::fromStdString(path)), notes);
            if (doc.previewOnly) throw Refusal{kInvalid, affinityfile::previewRefusal()};
            got.doc = std::make_shared<const img::Document>(std::move(doc));
        });
        if (refused) got.error = utf8(refused->message);
        return got;
    };
    Sequence out(files_.exportDir(shown), shown);
    for (size_t i = 0; i < names.size(); ++i) {
        QString error;
        if (!s->previewDataSet(static_cast<int>(i), load, error)) throw Refusal{kPath, error.isEmpty() ? text(QT_TRANSLATE_NOOP("cli", "l'ensemble « %1 » n'a pas pu être appliqué")).arg(QString::fromStdString(vars.dataSets[i].name)) : error};
        const auto end = qScopeGuard([&] { s->endDataSetPreview(); });
        out.write(QString::fromStdString(names[i]), s->doc(), {});
    }
    return out.done();
}

Value Desk::importDataSets(const Value& params)
{
    const Fields f(params, {"path", "index", "delimiter", "replace", "firstColumnNames"});
    const QString file = files_.readable(f.needed("path")), delimiter = f.string("delimiter");
    Session* s = canvas(params)->session();
    if (s->doc().variables.defs.empty()) throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "ce document n'a pas de variable"))};
    img::DataImportOptions options;
    options.replace = f.flag("replace", true);
    options.firstColumnNames = f.flag("firstColumnNames", false);
    if (!delimiter.isEmpty()) {
        if (delimiter.size() != 1 || delimiter[0].unicode() > 127) throw Fields::wrong("delimiter", text(QT_TRANSLATE_NOOP("cli", "un seul caractère")));
        options.delimiter = delimiter[0].toLatin1();
    }
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) throw Refusal{kInternal, in.errorString()};
    const QByteArray raw = in.read((qint64{64} << 20) + 1);
    if (raw.size() > (qint64{64} << 20)) throw Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "ce fichier d'ensembles de données dépasse 64 Mo"))};
    std::string content, error;
    std::vector<img::DataSet> sets;
    img::DataImportProblem problem{};
    if (!img::decodeDataSets({raw.begin(), raw.end()}, img::DataEncoding::Automatic, content, error)) throw Refusal{kInvalid, QString::fromStdString(error)};
    if (!img::readDataSets(s->doc().variables, content, options, sets, problem))
        throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "ce fichier ne convient pas aux variables du document (%1)")).arg(problem.name.empty() ? QString::number(problem.set) : QString::fromStdString(problem.name))};
    const size_t count = sets.size();
    s->importDataSets(std::move(sets), options.replace);
    Value v = Value::object();
    v.set("imported", static_cast<double>(count));
    v.set("dataSets", static_cast<double>(s->doc().variables.dataSets.size()));
    return v;
}

// ---------------------------------------------------------------- les commandes

Value Desk::execute(const QString& id, const Value& params)
{
    if (!commandAllowed(id) && player_.knows(id)) throw Refusal{kPath, commandRefusal(id)};
    if (id == QLatin1String("file.new")) {
        // Un profil se nomme : un fichier .icc serait lu hors des dossiers accordés
        const Value* profile = params.find("profile");
        const QString name = profile && profile->isString() ? QString::fromStdString(profile->toString()) : QString();
        if (name.contains(u'/') || name.contains(u'\\') || name.contains(u':') || name.endsWith(QLatin1String(".icc"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".icm"), Qt::CaseInsensitive))
            throw Refusal{kPath, commandRefusal(id)};
        // Sans suffixe, il se lirait dans le dossier courant : seuls les noms des profils fournis passent, la réponse ne dit pas si un fichier est là
        if (!name.isEmpty() && name != QLatin1String("working") && name != QLatin1String("none") && !img::IccProfile::builtin(name.toStdString()))
            throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "valeur refusée pour « %1 »")).arg(QLatin1String("profile"))};
        cli::newDocument(player_, params.isNull() ? Value::object() : params);
        return sessions();
    }
    if (std::ranges::find(methods(), id.toStdString()) != methods().end())
        throw Refusal{kUnknownCommand, text(QT_TRANSLATE_NOOP("cli", "« %1 » est une méthode, pas une commande : appelez-la directement")).arg(id)};
    if (const QString why = paramsRefusal(id, params); !why.isEmpty()) throw Refusal{kPath, why};
    const img::ActionStep step = cli::stepFor(id, params, player_.place());
    const QString command = QString::fromStdString(step.command);
    if (!player_.knows(command)) {
        QStringList ids;
        for (const auto& c : player_.commands())
            if (commandAllowed(c.id)) ids << c.id;
        throw Refusal{kUnknownCommand, text(QT_TRANSLATE_NOOP("cli", "commande inconnue `%1`")).arg(id) + cli::unknownCommandHint(id, ids)};
    }
    if (const QString why = stepRefusal(player_.window(), step); !why.isEmpty()) throw Refusal{kPath, why};
    const ActionsPanel* panel = player_.window().actionsPanel();
    if (QApplication::activeModalWidget() || panel->playing() || panel->recording())
        throw Refusal{kDisabled, text(QT_TRANSLATE_NOOP("cli", "une boîte de dialogue, une action ou un enregistrement est en cours dans la fenêtre"))};
    if (const QString why = player_.window().waitingRefusal(command); !why.isEmpty()) throw Refusal{kDisabled, why};
    const auto usable = [&] {
        const QAction* a = player_.window().command(id);
        return !a || a->isEnabled();
    };
    const bool before = usable(), empty = !player_.document();
    // Une étape refusée à l'intérieur d'une action garde sa raison
    bool closed = false;
    const auto check = player_.allow;
    player_.allow = [&](const img::ActionStep& s) {
        const QString why = check(s);
        closed = closed || !why.isEmpty();
        return why;
    };
    const auto restore = qScopeGuard([&] { player_.allow = check; });
    const cli::Outcome o = player_.play(step);
    if (o.nothing) return {};
    if (!o.ok) throw Refusal{closed ? kPath : before ? kInvalid : empty ? kNoDocument : kDisabled, o.why};
    Value v = o.result;
    if (!o.warnings.isEmpty()) v.set("warnings", strings(o.warnings));
    return v;
}

Value Desk::commands(const QString& filter, const QString& id, bool compact, bool enabledOnly)
{
    Value list = Value::array();
    for (const MainWindow::CommandInfo& c : player_.window().commandList()) {
        if (!commandAllowed(c.id) || (!id.isNull() && c.id != id) || (enabledOnly && !c.enabled)) continue;
        if (!filter.isEmpty() && !c.id.contains(filter, Qt::CaseInsensitive) && !c.label.contains(filter, Qt::CaseInsensitive)) continue;
        Value v = cli::commandEntry(c);
        if (compact) {
            v = Value::object();
            v.set("id", utf8(c.id));
            v.set("label", utf8(c.label));
            v.set("enabled", c.enabled);
        } else if (!id.isNull()) {
            // Les réglages : les champs de sa boîte, ouverte puis refermée sans rien changer. Pas dans la fenêtre de l'utilisateur
            Value values;
            const bool menu = c.id.startsWith(QLatin1String("filter.")) || c.id.startsWith(QLatin1String("image.")) || c.id.startsWith(QLatin1String("layer.")) || c.id.startsWith(QLatin1String("select."));
            const bool asks = c.label.endsWith(QChar(0x2026)) || c.label.endsWith(QLatin1String("..."));
            if (const auto fields = !live_ && c.enabled && menu && asks ? player_.fields(c.id) : std::nullopt) {
                values = Value::object();
                Value given = Value::array(), labels = Value::array();
                for (const std::string& x : fields->values) given.items().push_back(Value(x));
                for (const std::string& x : fields->details) labels.items().push_back(Value(x));
                values.set("values", given);
                values.set("fields", labels);
            }
            v.set("params", values);
        }
        list.items().push_back(v);
    }
    return list;
}

Value Desk::jobs(const std::string& method, const Value& params) const
{
    // Une commande d'Imagine rend la main quand elle a fini : il n'y a jamais de tâche en cours
    const Fields f(params, {"job"});
    const auto job = f.whole("job", 0, std::numeric_limits<int>::max());
    if (method == "jobs.list") return Value::array();
    if (job) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "aucune tâche n° %1")).arg(*job)};
    Value v = Value::object();
    v.set("cancelled", 0);
    return v;
}

Value Desk::batch(const Value& params, const std::function<Value(const Value&)>& one, bool escaped)
{
    const Fields f(params, {"steps", "stopOnError", "stop_on_error"});
    const Value* steps = f.get("steps");
    if (!steps || !steps->isArray()) throw Fields::wrong("steps", text(QT_TRANSLATE_NOOP("cli", "une liste d'étapes")));
    if (steps->items().size() > kMaxSteps) throw Refusal{kBudget, text(QT_TRANSLATE_NOOP("cli", "%1 étapes : un lot en a au plus %2")).arg(steps->items().size()).arg(kMaxSteps)};
    const bool stop = f.flag("stopOnError", true) && f.flag("stop_on_error", true);
    Value results = Value::array();
    int completed = 0, failed = 0;
    Budget budget(escaped);
    for (const Value& step : steps->items()) {
        Value r = Value::object();
        r.set("ok", true);
        const auto refused = attempt([&] { r.set("result", one(step)); });
        if (refused) {
            r = Value::object();
            r.set("ok", false);
            r.set("error", utf8(refused->message));
            r.set("errorCode", refused->code);
        }
        const bool fits = budget.charge(r);
        if (!fits) {
            r = Value::object();
            r.set("ok", false);
            r.set("error", "batch response budget exceeded; current step may have completed");
            r.set("errorCode", kBudget);
        }
        results.items().push_back(r);
        ++(refused || !fits ? failed : completed);
        if (!fits || (refused && stop)) break;
    }
    Value v = Value::object();
    v.set("completed", completed);
    v.set("failed", failed);
    v.set("results", results);
    return v;
}

Value Desk::handle(const std::string& method, const Value& given)
{
    const Value params = given.isNull() ? Value::object() : given;
    if (!params.isObject()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "les paramètres sont un objet JSON"))};
    if (method == "engine.execute") {
        const Fields f(params, {"command", "params", "wait"});
        f.flag("wait", true); // admis, et sans effet : la réponse vient toujours à la fin de la commande
        const Value* values = f.get("params");
        return execute(f.needed("command"), values ? *values : Value());
    }
    if (method == "engine.commands") return commands(Fields(params, {"filter"}).string("filter"));
    if (method == "jobs.list" || method == "jobs.cancel") return jobs(method, params);
    if (method == "session.list") return Fields(params, {}), sessions();
    if (method == "doc.open") return open(params);
    if (method == "doc.place") return placed(params, false);
    if (method == "doc.replaceSmartObject") return placed(params, true);
    if (method == "doc.new") return execute(QStringLiteral("file.new"), params);
    if (method == "doc.save") return save(params);
    if (method == "doc.exportLayers") return exportLayers(params);
    if (method == "doc.exportDataSets") return exportDataSets(params);
    if (method == "doc.importDataSets") return importDataSets(params);
    if (method == "doc.inspect") return Fields(params, {"index"}), inspect(params);
    if (method == "doc.render") {
        const QString path = Fields(params, {"index", "path", "maxSide"}).string("path");
        const QByteArray png = preview(params);
        Value v = Value::object();
        if (path.isNull()) {
            v.set("mime", "image/png");
            v.set("base64", png.toBase64().toStdString());
        } else {
            writePng(path, png, v);
        }
        return v;
    }
    if (method == "doc.select") {
        if (!Fields(params, {"index"}).get("index")) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "le paramètre « %1 » manque")).arg(QStringLiteral("index"))};
        MainWindow& w = player_.window();
        w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(canvas(params)));
        return sessions();
    }
    if (method == "doc.close") return close(params);
    if (method == "batch")
        return batch(params, [this](const Value& step) {
            const Fields f(step, {"command", "method", "params", "wait"});
            const Value* values = f.get("params");
            if (f.get("command")) return execute(f.string("command"), values ? *values : Value());
            const std::string name = utf8(f.needed("method"));
            if (name == "batch") throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "un lot ne peut pas en contenir un autre"))};
            return handle(name, values ? *values : Value());
        });
    if (method == "methods") {
        Value v = Value::array();
        for (const std::string& m : methods()) v.items().push_back(Value(m));
        return v;
    }
    QStringList names;
    for (const std::string& m : methods()) names << QString::fromStdString(m);
    const QString name = QString::fromStdString(method);
    throw Refusal{kUnknownCommand, text(QT_TRANSLATE_NOOP("cli", "méthode inconnue `%1`")).arg(name) + cli::didYouMean(cli::nearMatches(name, names))};
}

} // namespace remote

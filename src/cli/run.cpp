#include "tasks.h"

#include "aligndialogs.h"
#include "canvaswidget.h"
#include "core/colormanage.h"
#include "core/textpath.h"
#include "commandhints.h"
#include "files.h"
#include "info.h"
#include "mergehdr.h"
#include "namedparams.h"
#include "newdocdialog.h"
#include "player.h"
#include "session.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

#include <map>

namespace cli {

namespace {

using img::json::Value;

QString str(const std::string& s) { return QString::fromStdString(s); }

// Lit les paramètres nommés des quelques commandes que run joue sans boîte ; un nom inconnu est refusé
class Params {
public:
    Params(const Value& v, std::initializer_list<const char*> names) : v_(v)
    {
        if (!v.isObject()) throw Error{text(QT_TRANSLATE_NOOP("cli", "les paramètres sont un objet JSON"))};
        for (const auto& [k, value] : v.members())
            if (std::ranges::none_of(names, [&](const char* n) { return k == n; })) throw Error{text(QT_TRANSLATE_NOOP("cli", "paramètre inconnu « %1 »")).arg(str(k))};
    }
    const Value* get(const char* name) const
    {
        const Value* v = v_.find(name);
        return v && !v->isNull() ? v : nullptr;
    }
    QString string(const char* name, const QString& other = {}) const
    {
        const Value* v = get(name);
        if (!v) return other;
        if (!v->isString()) throw wrong(name);
        return str(v->toString());
    }
    double number(const char* name, double other, double lo, double hi) const
    {
        const Value* v = get(name);
        if (!v) return other;
        if (!v->isNumber()) throw wrong(name);
        if (!(v->toNumber() >= lo && v->toNumber() <= hi)) throw Error{text(QT_TRANSLATE_NOOP("cli", "« %1 » doit être entre %2 et %3")).arg(QLatin1String(name)).arg(lo).arg(hi)};
        return v->toNumber();
    }
    bool flag(const char* name, bool other) const
    {
        const Value* v = get(name);
        if (!v) return other;
        if (!v->isBool()) throw wrong(name);
        return v->toBool();
    }
    // Des fichiers : une liste, ou un dossier dont les images sont prises dans l'ordre de leurs noms
    QStringList files(const char* name) const
    {
        QStringList out;
        const Value* v = get(name);
        if (!v) return out;
        if (v->isString()) {
            const QDir dir(str(v->toString()));
            if (!dir.exists()) throw Error{text(QT_TRANSLATE_NOOP("cli", "le dossier « %1 » n'existe pas")).arg(str(v->toString()))};
            for (const QString& path : imagesIn(dir.path())) out << path;
            return out;
        }
        if (!v->isArray()) throw wrong(name);
        for (const Value& f : v->items()) {
            if (!f.isString()) throw wrong(name);
            out << str(f.toString());
        }
        return out;
    }
    static Error wrong(const char* name) { return {text(QT_TRANSLATE_NOOP("cli", "valeur refusée pour « %1 »")).arg(QLatin1String(name))}; }

private:
    const Value& v_;
};

QColor hexColor(const QString& s)
{
    const QColor c(s);
    return s.startsWith(QLatin1Char('#')) && s.size() == 7 ? c : QColor();
}

} // namespace

void newDocument(Player& player, const Value& params)
{
    const Params p(params, {"width", "height", "mode", "depth", "background", "backgroundColor", "resolution", "name", "artboard", "profile"});
    NewDocumentSpec spec;
    spec.width = static_cast<int>(p.number("width", 1920, 1, 300000));
    spec.height = static_cast<int>(p.number("height", 1080, 1, 300000));
    spec.resolution = p.number("resolution", 72, 1, 30000);
    spec.artboard = p.flag("artboard", false);
    spec.name = p.string("name", text(QT_TRANSLATE_NOOP("cli", "Sans titre")));
    const QString mode = p.string("mode", QStringLiteral("rgb")).toLower();
    using M = img::ColorMode;
    if (mode == QLatin1String("rgb")) spec.mode = M::Rgb;
    else if (mode == QLatin1String("gray") || mode == QLatin1String("grayscale")) spec.mode = M::Grayscale;
    else if (mode == QLatin1String("cmyk")) spec.mode = M::Cmyk;
    else if (mode == QLatin1String("lab")) spec.mode = M::Lab;
    else if (mode == QLatin1String("bitmap")) spec.mode = M::Bitmap;
    else throw Params::wrong("mode");
    const double depth = p.number("depth", spec.mode == M::Bitmap ? 1 : 8, 1, 32);
    if (spec.mode == M::Bitmap ? depth != 1 : depth != 8 && depth != 16 && depth != 32) throw Params::wrong("depth");
    if (depth == 32 && spec.mode != M::Rgb && spec.mode != M::Grayscale) throw Error{text(QT_TRANSLATE_NOOP("cli", "le 32 bits demande le mode rgb ou gray"))};
    spec.depth = depth == 32 ? img::SampleType::F32 : depth == 16 ? img::SampleType::U16 : img::SampleType::U8;
    const QString ground = p.string("background", QStringLiteral("white"));
    if (ground == QLatin1String("white")) spec.background = QColor(Qt::white);
    else if (ground == QLatin1String("black")) spec.background = QColor(Qt::black);
    else if (ground == QLatin1String("backgroundColor")) {
        spec.background = QColor(Qt::white);
        if (const Value* c = p.get("backgroundColor")) {
            if (!c->isArray() || c->items().size() < 3) throw Params::wrong("backgroundColor");
            const auto part = [&](size_t i) { return static_cast<int>(std::clamp(c->items()[i].toNumber(), 0.0, 255.0)); };
            spec.background = QColor(part(0), part(1), part(2));
        }
    } else if (ground != QLatin1String("transparent")) {
        spec.background = hexColor(ground);
        if (!spec.background->isValid()) throw Params::wrong("background");
    }
    const QString profile = p.string("profile", QStringLiteral("working"));
    if (profile != QLatin1String("working") && profile != QLatin1String("none")) {
        if (!img::resolveProfile(profile.toStdString())) throw Params::wrong("profile");
        spec.profile = profile;
    }
    player.window().addDocument(MainWindow::documentFor(spec), {}, spec.name);
}

namespace {

struct Context {
    const Args& args;
    Player& player;
    Warnings& warnings;
    QString input, output; // le fichier donné, --out (vides sans eux)
};

void openInto(Context& c, const QString& path)
{
    QStringList notes;
    const Stamp read = Session::fileStampOf(path);
    img::Document doc = open(path, notes);
    c.warnings.say(notes);
    c.player.window().addDocument(std::move(doc), path)->session()->setFileStamp(read);
}

Value described(Context& c)
{
    const img::Document* doc = c.player.document();
    if (!doc) throw Error{text(QT_TRANSLATE_NOOP("cli", "aucun document ouvert"))};
    return describe(*doc, c.player.path(), false, c.player.window().currentSession()->title());
}

void keepSources(const Context& c, const QStringList& sources)
{
    if (!c.output.isEmpty())
        for (const QString& s : sources) refuseOverwriting(c.args, s, c.output);
}

Value answered(const Outcome& o, Context& c)
{
    c.warnings.say(o.warnings);
    if (!o.ok) throw Error{o.why};
    return o.result;
}

// Ce que répond select.rect (PhotoCraft) : rien de choisi par une ellipse, une ligne (#33061) ou une intersection, ou aucun contour à montrer
Value selected(const img::Mask& mask, const Value& params)
{
    const Value *ellipse = params.find("ellipse"), *mode = params.find("mode");
    const bool round = ellipse && ellipse->toBool();
    int most = 0;
    const img::Rect r = mask.bounds();
    for (int y = r.y; y < r.bottom() && most < 128; ++y)
        for (int x = r.x; x < r.right(); ++x) most = std::max<int>(most, mask.at(x, y));
    Value out = Value::object();
    if (most == 0 && (round || params.find("line") || (mode && mode->toString() == "intersect"))) out.set("noPixels", true);
    else if (most > 0 && most < 128 && round) out.set("noPixelsAbove50Percent", true);
    else return {};
    return out;
}

// Ce que répond type.setPathPlacement (PhotoCraft) : la place du texte actif, et ce qui reste sans effet
Value textPlacement(const img::Document& doc)
{
    const img::TextContent& t = *doc.layer(doc.active()).text;
    Value out = Value::object();
    out.set("start", t.shape->start);
    out.set("end", t.shape->end ? Value(*t.shape->end) : Value());
    out.set("flip", t.shape->flip);
    out.set("lowerHalf", t.shape->lowerHalf);
    if (const std::string note = img::lowerHalfNote(t); !note.empty()) out.set("note", note);
    return out;
}

// Les commandes que run joue avec des paramètres nommés, celles de PhotoCraft : elles demanderaient sinon un fichier à
// choisir dans une boîte. Vide : la commande se joue comme une étape d'action
std::optional<Value> direct(Context& c, const QString& id, const Value& params)
{
    MainWindow& w = c.player.window();
    if (id == QLatin1String("document.inspect")) {
        Params(params, {});
        return described(c);
    }
    if (id == QLatin1String("command.list")) {
        Params(params, {});
        Value list = Value::array();
        for (const auto& known : w.commandList()) list.items().push_back(commandEntry(known));
        for (const auto& known : c.player.commands()) // sans commande dans la fenêtre
            if (known.id == QLatin1String("select.rect") || known.id == QLatin1String("type.setPathPlacement") || known.id.startsWith(QLatin1String("filter.gallery.")) || known.id == id)
                list.items().push_back(commandEntry(known));
        return list;
    }
    if (id == QLatin1String("filter.filterGallery"))
        if (const Value* list = params.find("list"); list && list->isBool() && list->toBool()) return galleryCatalogue();
    if (id == QLatin1String("file.new")) {
        newDocument(c.player, params);
        return Value::object();
    }
    const bool saveAs = id == QLatin1String("file.saveAs"), copy = id == QLatin1String("file.saveACopy");
    const bool place = id == QLatin1String("file.placeEmbedded"), link = id == QLatin1String("file.placeLinked");
    if (id == QLatin1String("file.open") || saveAs || copy || place || link) {
        const Params p(params, saveAs || copy ? std::initializer_list<const char*>{"path", "format"} : std::initializer_list<const char*>{"path"});
        const QString path = p.string("path");
        if (path.isEmpty()) throw Error{text(QT_TRANSLATE_NOOP("cli", "donnez {\"path\": fichier}"))};
        if (saveAs || copy) {
            const img::Document* doc = c.player.document();
            if (!doc) throw Error{text(QT_TRANSLATE_NOOP("cli", "aucun document ouvert"))};
            if (!c.input.isEmpty()) refuseOverwriting(c.args, c.input, path);
            if (saveAs && !c.args.has("allow-loss") && !keepsAll(*doc, path, p.string("format")))
                throw Error{text(QT_TRANSLATE_NOOP("cli", "le format « %1 » ne garde pas tout ce document : employez file.saveACopy, ou ajoutez --allow-loss")).arg(writeSuffix(path, p.string("format")))};
            c.warnings.say(save(*doc, path, p.string("format"), c.args, nullptr, c.player.known(path)));
            if (saveAs) w.currentSession()->markSaved(path);
        } else {
            if (!QFileInfo(path).isFile()) throw Error{text(QT_TRANSLATE_NOOP("cli", "« %1 » n'est pas un fichier")).arg(QDir::toNativeSeparators(path))};
            if (place || link) return answered(c.player.guarded([&] { w.placeFile(link, path); }), c);
            openInto(c, path);
        }
        return Value::object();
    }
    if (id == QLatin1String("file.save")) {
        if (!c.args.has("in-place"))
            if (const QString path = c.player.path(); !path.isEmpty() && !c.input.isEmpty() && sameFile(path, c.input))
                throw Error{text(QT_TRANSLATE_NOOP("cli", "« file.save » remplacerait le fichier source : ajoutez --in-place, ou enregistrez avec --out"))};
        return std::nullopt;
    }
    if (id == QLatin1String("file.automate.photomerge")) {
        const Params p(params, {"paths", "input", "layout", "blend", "vignetteRemoval", "geometricCorrection", "contentAwareFill", "useOpenDocuments"});
        PhotomergeChoice choice;
        static const char* const layouts[] = {"auto", "perspective", "collage", "cylindrical", "spherical", "reposition"};
        const QString layout = p.string("layout", QStringLiteral("auto"));
        const auto at = std::ranges::find_if(layouts, [&](const char* l) { return layout == QLatin1String(l); });
        if (at == std::end(layouts)) throw Params::wrong("layout");
        choice.options.layout = static_cast<img::pano::Layout>(at - std::begin(layouts));
        choice.options.blend = p.flag("blend", true);
        choice.options.vignette = p.flag("vignetteRemoval", false);
        choice.options.geometric = p.flag("geometricCorrection", false);
        choice.options.fill = p.flag("contentAwareFill", false);
        choice.useOpen = p.flag("useOpenDocuments", false);
        choice.paths = p.files(p.get("paths") ? "paths" : "input");
        if (!choice.useOpen && choice.paths.size() < 2) throw Error{text(QT_TRANSLATE_NOOP("cli", "Photomerge demande au moins deux images dans « paths »"))};
        for (const QString& path : choice.paths)
            if (!QFileInfo(path).isFile()) throw Error{text(QT_TRANSLATE_NOOP("cli", "« %1 » n'est pas un fichier")).arg(QDir::toNativeSeparators(path))};
        keepSources(c, choice.paths);
        QString error, warning;
        bool ok = false;
        const Outcome o = c.player.guarded([&] { ok = w.photomerge(choice, error, &warning) != nullptr; });
        if (!warning.isEmpty()) c.warnings.say({warning});
        if (!ok) throw Error{error};
        return answered(o, c);
    }
    if (id == QLatin1String("file.automate.mergeToHdrPro")) {
        const Params p(params, {"paths", "input", "exposures", "align", "removeGhosts", "mode"});
        const QStringList paths = p.files(p.get("paths") ? "paths" : "input");
        keepSources(c, paths);
        mergehdr::Settings settings;
        settings.removeGhosts = p.flag("removeGhosts", false);
        const Value* mode = p.get("mode");
        settings.mode = !mode ? 16 : mode->isString() ? str(mode->toString()).toInt() : static_cast<int>(mode->toNumber());
        if (settings.mode != 8 && settings.mode != 16 && settings.mode != 32) throw Params::wrong("mode");
        std::optional<std::vector<double>> evs;
        if (const Value* e = p.get("exposures")) { // des expositions, comme PhotoCraft ; la fusion compte en IL
            evs.emplace();
            for (const Value& x : e->items()) {
                if (!x.isNumber() || !(x.toNumber() > 0)) throw Params::wrong("exposures");
                evs->push_back(std::log2(x.toNumber()));
            }
        }
        QString error;
        bool ok = false;
        const Outcome o = c.player.guarded([&] {
            std::vector<MainWindow::HdrSourceImage> sources;
            ok = w.loadHdrSources(paths, sources, error) && w.mergeToHdr(std::move(sources), p.flag("align", true), evs, settings, error);
        });
        if (!ok) throw Error{error};
        return answered(o, c);
    }
    return std::nullopt;
}

// « --cmd id {…} » d'un seul tenant : ce qu'il fallait écrire
QString inlineParams(const QString& cmd)
{
    const QString s = cmd.trimmed();
    qsizetype cut = 0;
    while (cut < s.size() && s[cut] != QLatin1Char('{') && !s[cut].isSpace()) ++cut;
    if (cut == s.size()) return {};
    QString id = s.left(cut), params = s.mid(cut).trimmed();
    if (id.isEmpty() || !(params.startsWith(QLatin1Char('{')) || params.startsWith(QLatin1Char('[')))) return {};
    const auto shorten = [](const QString& t) { return t.size() > 80 ? t.left(80) + QChar(0x2026) : t; };
    params = shorten(params);
    params.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return text(QT_TRANSLATE_NOOP("cli", "--cmd ne prend que l'identifiant d'une commande ; donnez ses réglages avec --params : --cmd %1 --params '%2'")).arg(shorten(id), params);
}

} // namespace

void runCommands(const Args& args)
{
    struct Step {
        QString id;
        Value params = Value::object();
    };
    std::vector<Step> steps;
    for (const auto& [kind, value] : args.steps) {
        if (kind == QLatin1String("cmd")) {
            if (const QString hint = inlineParams(value); !hint.isEmpty()) throw Error{hint};
            steps.push_back({value.trimmed(), Value::object()});
        } else {
            steps.back().params = *img::json::parse(value.toStdString());
        }
    }
    const QString input = args.positionals.value(0), output = args.value("out");
    if (!input.isEmpty() && !output.isEmpty()) refuseOverwriting(args, input, output);
    Warnings warnings;
    Player player;
    Context c{args, player, warnings, input, output};
    if (args.has("new")) {
        try {
            newDocument(player, *img::json::parse(args.value("new").toStdString()));
        } catch (const Error& e) {
            throw Error{QStringLiteral("--new: ") + e.message};
        }
    } else if (!input.isEmpty()) {
        openInto(c, input);
    }
    const auto fonts = [&] { return player.document() ? missingFontWarnings(*player.document()) : QStringList(); };
    warnings.say(fonts());
    for (const Step& s : steps) {
        Value line = Value::object();
        line.set("command", s.id.toStdString());
        QStringList cut;
        try {
            std::optional<Value> result = direct(c, s.id, s.params);
            if (!result) {
                const img::ActionStep step = stepFor(s.id, s.params, player.place());
                if (!player.knows(QString::fromStdString(step.command))) {
                    QStringList ids;
                    for (const auto& known : player.commands()) ids << known.id;
                    throw Error{text(QT_TRANSLATE_NOOP("cli", "commande inconnue")) + unknownCommandHint(s.id, ids)};
                }
                const Outcome o = player.play(step);
                result = o.nothing ? Value() : answered(o, c);
                if (s.id == QLatin1String("select.rect")) result = selected(player.document()->selection(), s.params);
                if (s.id == QLatin1String("type.setPathPlacement")) *result = textPlacement(*player.document());
            }
            // Une commande de texte dit quels calques leur cadre coupe : le premier en détail, tous par un avertissement
            if (s.id.startsWith(QLatin1String("type.")) && result->isObject() && player.document()) {
                const img::Document& doc = *player.document();
                for (int i : player.window().currentSession()->selectedTextLayers()) {
                    const QString w = cutTextWarning(doc.layer(i));
                    if (w.isEmpty()) continue;
                    if (cut.isEmpty()) result->set("textCut", cutTextReport(*doc.layer(i).text));
                    cut << w;
                }
            }
            line.set("result", *result);
        } catch (const Error& e) {
            throw Error{QStringLiteral("`%1`: %2").arg(s.id, e.message)};
        }
        const QStringList missing = warnings.fresh(fonts() + cut);
        for (const QString& w : missing) complain(QStringLiteral("warning: ") + w);
        if (!missing.isEmpty()) {
            Value list = Value::array();
            for (const QString& w : missing) list.items().push_back(Value(w.toStdString()));
            line.set("warnings", list);
        }
        print(str(line.dump()));
    }
    if (output.isEmpty()) return;
    const img::Document* doc = player.document();
    if (!doc) throw Error{text(QT_TRANSLATE_NOOP("cli", "aucun document à enregistrer"))};
    QStringList notes = save(*doc, output, args.value("format"), args, nullptr, player.known(output));
    // Choisir le JPEG dit déjà que la compression perd des détails
    if (writeSuffix(output, args.value("format")) == QLatin1String("jpg")) notes.removeAll(lossyNotice());
    warnings.say(notes);
}

namespace {

// Les identifiants que « commands » montre pour chaque groupe : ceux qu'un script cherche d'abord (PhotoCraft MOST_USED, dans les
// commandes d'Imagine). Un groupe absent d'ici montre ses premiers.
constexpr const char* kMostUsed[] = {
    "edit.fill", "edit.stroke", "edit.undo", "edit.copy", "edit.paste", "edit.freeTransform",
    "file.new", "file.placeEmbedded", "file.openAs", "file.export.quickExportAsPng", "file.export.layersToFiles", "file.close",
    "filter.blur.gaussianBlur", "filter.sharpen.unsharpMask", "filter.noise.addNoise", "filter.convertForSmartFilters",
    "image.imageSize", "image.canvasSize", "image.crop", "image.trim", "image.adjustments.levels", "image.adjustments.hueSaturation",
    "layer.new.layer", "layer.duplicate", "layer.groupLayers", "layer.flattenImage", "layer.layerMask.revealAll", "layer.layerStyle.dropShadow", "layer.newFillLayer.solidColor",
    "panel.actions.play", "panel.actions.load", "panel.swatches.import",
    "select.rect", "select.all", "select.deselect", "select.inverse", "select.subject", "select.colorRange", "select.modify.feather",
    "type.warpText", "type.convertToShape", "type.rasterizeTypeLayer", "type.matchFont",
    "view.newGuide", "view.newGuideLayout", "view.clearGuides",
};
constexpr size_t kShownUnranked = 3;

// La partie d'un identifiant avant son premier point
QString groupOf(const QString& id) { return id.section(QLatin1Char('.'), 0, 0); }

// Le nom n'apprend rien quand tous ses mots sont déjà dans l'identifiant
bool labelInId(const QString& label, const QString& id)
{
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}]+"));
    const QStringList words = label.split(between, Qt::SkipEmptyParts);
    return std::ranges::all_of(words, [&](const QString& w) { return id.contains(w, Qt::CaseInsensitive); });
}

// Sans argument : chaque groupe, sa taille et ses commandes les plus employées, puis comment continuer
void overview(const std::vector<MainWindow::CommandInfo>& all)
{
    std::map<QString, QStringList> groups;
    for (const auto& c : all) groups[groupOf(c.id)] << c.id;
    for (const auto& [group, ids] : groups) {
        QStringList shown;
        for (const char* id : kMostUsed)
            if (groupOf(QLatin1String(id)) == group && ids.contains(QLatin1String(id))) shown << QLatin1String(id);
        if (shown.isEmpty()) shown = ids.mid(0, kShownUnranked);
        print(QStringLiteral("%1 (%2): %3%4").arg(group).arg(ids.size()).arg(shown.join(QStringLiteral(", ")), ids.size() > shown.size() ? QStringLiteral(", …") : QString()));
    }
    print(QLatin1Char('\n') + text(QT_TRANSLATE_NOOP("cli", "%1 commandes dans %2 groupes. `imagine-cli commands GROUP` liste un groupe, `commands ID...` montre les réglages, `--filter TEXT` cherche, `--all` liste toutes les commandes, `--json` pour les programmes."))
                                  .arg(all.size()).arg(groups.size()));
}

} // namespace

Value commandEntry(const MainWindow::CommandInfo& c)
{
    Value v = Value::object(), menu = Value::array();
    for (const QString& m : c.menu) menu.items().push_back(Value(m.toStdString()));
    v.set("id", c.id.toStdString());
    v.set("label", c.label.toStdString());
    v.set("menu", menu);
    v.set("shortcut", c.shortcut.isEmpty() ? Value() : Value(c.shortcut.toStdString()));
    v.set("enabled", c.enabled);
    v.set("disabledReason", c.enabled ? Value() : Value((c.needsDocument ? text(QT_TRANSLATE_NOOP("cli", "aucun document ouvert")) : text(QT_TRANSLATE_NOOP("cli", "indisponible actuellement"))).toStdString()));
    v.set("needsDocument", c.needsDocument);
    return v;
}

void listCommands(const Args& args)
{
    Player player;
    const std::vector<MainWindow::CommandInfo>& all = player.commands();
    // Les champs de sa boîte, lus sur un petit document ; les commandes qui sortent du document ne sont pas ouvertes
    const auto fieldsOf = [&](const MainWindow::CommandInfo& c) -> std::optional<Player::Fields> {
        const bool safe = c.id.startsWith(QLatin1String("filter.")) || c.id.startsWith(QLatin1String("image.")) || c.id.startsWith(QLatin1String("layer.")) || c.id.startsWith(QLatin1String("select."));
        if (!safe || !(c.label.endsWith(QChar(0x2026)) || c.label.endsWith(QLatin1String("...")))) return std::nullopt;
        NewDocumentSpec spec;
        spec.width = spec.height = 64;
        spec.background = QColor(Qt::gray);
        img::Document doc = MainWindow::documentFor(spec);
        doc.layer(0).background = false;
        if (c.id.startsWith(QLatin1String("select."))) doc.setSelection(img::Mask::rect(64, 64, {16, 16, 32, 32}));
        player.window().dropDocuments(); // chaque commande sur un document neuf
        player.window().addDocument(std::move(doc), {}, QStringLiteral("commands"));
        return player.fields(c.id);
    };
    const auto detailed = [&](const MainWindow::CommandInfo& c) {
        Value v = commandEntry(c), params;
        if (const QString named = namedSchema(c.id); !named.isEmpty()) v.set("named", named.toStdString());
        if (const auto fields = fieldsOf(c)) {
            params = Value::object();
            Value values = Value::array(), labels = Value::array();
            for (const std::string& x : fields->values) values.items().push_back(Value(x));
            for (const std::string& x : fields->details) labels.items().push_back(Value(x));
            params.set("values", values);
            params.set("fields", labels);
        }
        v.set("params", params);
        return v;
    };
    const bool json = args.has("json");
    if (!args.positionals.isEmpty()) {
        // Tous les noms sont cherchés avant d'écrire quoi que ce soit
        struct Named {
            const MainWindow::CommandInfo* command = nullptr;
            std::vector<const MainWindow::CommandInfo*> group;
        };
        std::vector<Named> found;
        for (const QString& name : args.positionals) {
            Named n;
            for (const auto& c : all)
                if (c.id.contains(QLatin1Char('.')) && groupOf(c.id) == name) n.group.push_back(&c);
            if (n.group.empty() && !(n.command = player.command(name))) {
                QStringList ids;
                for (const auto& c : all) ids << c.id;
                if (name.contains(QLatin1Char('.'))) throw Error{text(QT_TRANSLATE_NOOP("cli", "commande inconnue `%1`")).arg(name) + unknownCommandHint(name, ids)};
                QStringList names = ids;
                for (const QString& id : ids) names << groupOf(id);
                names.removeDuplicates();
                const QStringList near = nearMatches(name, names);
                throw Error{text(QT_TRANSLATE_NOOP("cli", "commande ou groupe inconnu `%1`")).arg(name) + (near.isEmpty() ? QStringLiteral(";") : didYouMean(near)) + QLatin1Char(' ') +
                            text(QT_TRANSLATE_NOOP("cli", "`imagine-cli commands` liste les groupes"))};
            }
            found.push_back(std::move(n));
        }
        if (json) {
            if (found.size() == 1 && found[0].command) return print(pretty(detailed(*found[0].command)));
            Value list = Value::array();
            for (const Named& n : found) {
                if (n.command) list.items().push_back(detailed(*n.command));
                for (const auto* c : n.group) list.items().push_back(commandEntry(*c));
            }
            return print(pretty(list));
        }
        for (size_t at = 0; at < found.size(); ++at) {
            if (at) print(QString());
            for (const auto* c : found[at].group) print(labelInId(c->label, c->id) ? c->id : c->id + QStringLiteral("  ") + c->label);
            const MainWindow::CommandInfo* c = found[at].command;
            if (!c) continue;
            print(c->id + QStringLiteral("  ") + c->label);
            if (!c->menu.isEmpty()) print(c->menu.join(QStringLiteral(" > ")));
            const QString named = namedSchema(c->id);
            if (!named.isEmpty()) print(QStringLiteral("\n%1\n%2").arg(text(QT_TRANSLATE_NOOP("cli", "Réglages nommés (--params) : plage ou choix, puis =valeur de départ")), named));
            if (const auto fields = fieldsOf(*c); fields && !fields->values.empty()) {
                Value values = Value::array();
                for (const std::string& x : fields->values) values.items().push_back(Value(x));
                print(QStringLiteral("\n%1\n%2").arg(text(QT_TRANSLATE_NOOP("cli", "Champs de la boîte (--params), avec leurs valeurs de départ :")), str(values.dump())));
                for (const std::string& x : fields->details) print(QStringLiteral("  ") + str(x));
            }
        }
        return;
    }
    if (!json && !args.has("all") && !args.has("filter")) return overview(all);
    const QString needle = args.value("filter");
    Value list = Value::array();
    for (const MainWindow::CommandInfo& c : all) {
        if (!needle.isEmpty() && !c.id.contains(needle, Qt::CaseInsensitive) && !c.label.contains(needle, Qt::CaseInsensitive)) continue;
        if (json) list.items().push_back(commandEntry(c));
        else print(QStringLiteral("%1 %2 %3").arg(c.id, -44).arg(c.label, -32).arg(c.menu.join(QStringLiteral(" > "))));
    }
    if (json) print(pretty(list));
}

} // namespace cli

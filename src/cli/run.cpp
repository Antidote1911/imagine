#include "tasks.h"

#include "aligndialogs.h"
#include "canvaswidget.h"
#include "core/colormanage.h"
#include "files.h"
#include "info.h"
#include "mergehdr.h"
#include "newdocdialog.h"
#include "player.h"
#include "session.h"

#include <QColor>
#include <QDir>
#include <QFileInfo>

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

struct Context {
    const Args& args;
    Player& player;
    Warnings& warnings;
    QString input, output; // le fichier donné, --out (vides sans eux)
};

void openInto(Context& c, const QString& path)
{
    QStringList notes;
    img::Document doc = open(path, notes);
    c.warnings.say(notes);
    c.player.window().addDocument(std::move(doc), path);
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

// Les commandes que run joue avec des paramètres nommés, celles de PhotoCraft : elles demanderaient sinon un fichier à
// choisir dans une boîte. Vide : la commande se joue comme une étape d'action
std::optional<Value> direct(Context& c, const QString& id, const Value& params)
{
    MainWindow& w = c.player.window();
    if (id == QLatin1String("document.inspect")) {
        Params(params, {});
        return described(c);
    }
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
            c.warnings.say(save(*doc, path, p.string("format"), c.args));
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
        try {
            std::optional<Value> result = direct(c, s.id, s.params);
            if (!result) {
                const img::ActionStep step = stepFor(s.id, s.params);
                if (!player.knows(QString::fromStdString(step.command))) throw Error{text(QT_TRANSLATE_NOOP("cli", "commande inconnue"))};
                const Outcome o = player.play(step);
                result = o.nothing ? Value() : answered(o, c);
            }
            line.set("result", *result);
        } catch (const Error& e) {
            throw Error{QStringLiteral("`%1`: %2").arg(s.id, e.message)};
        }
        const QStringList missing = warnings.fresh(fonts());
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
    QStringList notes = save(*doc, output, args.value("format"), args);
    // Choisir le JPEG dit déjà que la compression perd des détails
    if (writeSuffix(output, args.value("format")) == QLatin1String("jpg")) notes.removeAll(lossyNotice());
    warnings.say(notes);
}

void listCommands(const Args& args)
{
    Player player;
    const QString wanted = args.positionals.value(0);
    const auto entry = [&](const MainWindow::CommandInfo& c) {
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
    };
    if (!wanted.isEmpty()) {
        const MainWindow::CommandInfo* c = player.command(wanted);
        if (!c) throw Error{text(QT_TRANSLATE_NOOP("cli", "commande inconnue : %1")).arg(wanted)};
        // Les champs de sa boîte, lus sur un petit document ; les commandes qui sortent du document ne sont pas ouvertes
        std::optional<Player::Fields> fields;
        const bool safe = wanted.startsWith(QLatin1String("filter.")) || wanted.startsWith(QLatin1String("image.")) || wanted.startsWith(QLatin1String("layer.")) || wanted.startsWith(QLatin1String("select."));
        if (safe && (c->label.endsWith(QChar(0x2026)) || c->label.endsWith(QLatin1String("...")))) {
            NewDocumentSpec spec;
            spec.width = spec.height = 64;
            spec.background = QColor(Qt::gray);
            img::Document doc = MainWindow::documentFor(spec);
            doc.layer(0).background = false;
            player.window().addDocument(std::move(doc), {}, QStringLiteral("commands"));
            fields = player.fields(wanted);
        }
        if (args.has("json")) {
            Value v = entry(*c), params;
            if (fields) {
                params = Value::object();
                Value values = Value::array(), labels = Value::array();
                for (const std::string& x : fields->values) values.items().push_back(Value(x));
                for (const std::string& x : fields->details) labels.items().push_back(Value(x));
                params.set("values", values);
                params.set("fields", labels);
            }
            v.set("params", params);
            print(pretty(v));
            return;
        }
        print(c->id + QStringLiteral("  ") + c->label);
        if (!c->menu.isEmpty()) print(c->menu.join(QStringLiteral(" > ")));
        if (fields && !fields->values.empty()) {
            Value values = Value::array();
            for (const std::string& x : fields->values) values.items().push_back(Value(x));
            print(QStringLiteral("\n%1\n%2").arg(text(QT_TRANSLATE_NOOP("cli", "Réglages (--params), avec leurs valeurs de départ :")), str(values.dump())));
            for (const std::string& x : fields->details) print(QStringLiteral("  ") + str(x));
        }
        return;
    }
    const QString needle = args.value("filter");
    Value all = Value::array();
    for (const MainWindow::CommandInfo& c : player.commands()) {
        if (!needle.isEmpty() && !c.id.contains(needle, Qt::CaseInsensitive) && !c.label.contains(needle, Qt::CaseInsensitive)) continue;
        if (args.has("json")) all.items().push_back(entry(c));
        else print(QStringLiteral("%1 %2 %3").arg(c.id, -44).arg(c.label, -32).arg(c.menu.join(QStringLiteral(" > "))));
    }
    if (args.has("json")) print(pretty(all));
}

} // namespace cli

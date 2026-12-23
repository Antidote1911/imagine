// « imagine-cli mcp » : le protocole MCP (JSON-RPC 2.0, une ligne par message) sur l'entrée et la sortie standard, pour un assistant.
// --headless : les documents d'une fenêtre cachée (Desk) ; --bridge : la fenêtre ouverte par « imagine --control » (Bridge).
#include "commands.h"
#include "desk.h"
#include "files.h"
#include "policy.h"
#include "wire.h"

#include <QCoreApplication>

namespace remote {

using cli::text;

namespace {

constexpr const char* kVersions[] = {"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};

Value object(std::initializer_list<std::pair<const char*, Value>> members)
{
    Value v = Value::object();
    for (const auto& [k, x] : members) v.set(k, x);
    return v;
}

enum In { Text, Whole, Bool, Number, Any, Steps, Object, Items };
struct Argument {
    const char* name;
    In type;
    const char* help;
    bool required = false;
};
enum { ReadOnly = 1, Safe = 2, HeadlessOnly = 4, BridgeOnly = 8 }; // Safe : ajoute sans rien perdre
struct Tool {
    const char* name;
    const char* help;
    int flags;
    std::vector<Argument> arguments;
};

const std::vector<Tool>& tools()
{
    static const Argument index{"index", Whole, QT_TRANSLATE_NOOP("cli", "Rang du document dans session_list (sinon : celui au premier plan)")};
    static const std::vector<Argument> saving{
        {"path", Text, QT_TRANSLATE_NOOP("cli", "Fichier sous le dossier d'écriture : relatif, avec des « / », ou absolu. Son extension donne le format")},
        {"format", Text, QT_TRANSLATE_NOOP("cli", "Format, à la place de celui de l'extension")},
        index,
        {"quality", Whole, QT_TRANSLATE_NOOP("cli", "Qualité JPEG ou WebP, de 1 à 100")},
        {"tiffLayers", Bool, QT_TRANSLATE_NOOP("cli", "Garde les calques dans un TIFF")},
        {"tiffCompression", Text, "none, lzw, zip"},
        {"tiffTransparency", Bool, QT_TRANSLATE_NOOP("cli", "Garde la transparence d'un TIFF")},
        {"tiffPyramid", Bool, QT_TRANSLATE_NOOP("cli", "Écrit la pyramide d'un TIFF")},
        {"tgaBits", Whole, "24, 32"},
        {"dpxBits", Whole, "8, 10, 12, 16"},
        {"ddsCompression", Text, "none, bc1, bc2, bc3"},
        {"ddsMipmaps", Bool, QT_TRANSLATE_NOOP("cli", "Écrit les mipmaps d'un DDS")},
        {"jpegFormat", Text, "baseline, optimized, progressive"},
        {"maximizeCompatibility", Bool, QT_TRANSLATE_NOOP("cli", "Faux : un PSD sans son image fusionnée")},
    };
    static const std::vector<Tool> all{
        {"session_list", QT_TRANSLATE_NOOP("cli", "Les documents ouverts (rang, nom, taille, modifié) et celui au premier plan."), ReadOnly, {}},
        {"agent_folders", QT_TRANSLATE_NOOP("cli", "Les dossiers où les fichiers sont lus et écrits. Les chemins des autres outils peuvent leur être relatifs ; null : aucun."), ReadOnly | HeadlessOnly, {}},
        {"doc_open", QT_TRANSLATE_NOOP("cli", "Ouvre une image ou un document au premier plan. Rend son rang, sa taille et les avertissements de lecture. Un fichier déjà ouvert n'est pas relu : alreadyOpen vaut true."), Safe,
         {{"path", Text, QT_TRANSLATE_NOOP("cli", "Fichier sous un dossier de lecture : relatif, avec des « / », ou absolu"), true}}},
        {"doc_new", QT_TRANSLATE_NOOP("cli", "Crée un document (sinon : 1920 × 1080, RVB 8 bits, blanc, 72 ppp)."), Safe | HeadlessOnly,
         {{"width", Whole, QT_TRANSLATE_NOOP("cli", "Largeur en pixels")}, {"height", Whole, QT_TRANSLATE_NOOP("cli", "Hauteur en pixels")}, {"mode", Text, "rgb, gray, cmyk, lab, bitmap"}, {"depth", Whole, "8, 16, 32"},
          {"background", Text, "white, black, transparent, #rrggbb"}, {"resolution", Number, QT_TRANSLATE_NOOP("cli", "Résolution en points par pouce")}, {"name", Text, QT_TRANSLATE_NOOP("cli", "Nom du document")},
          {"artboard", Bool, QT_TRANSLATE_NOOP("cli", "Pose un plan de travail")}, {"profile", Text, QT_TRANSLATE_NOOP("cli", "Profil de couleur, par son nom")}}},
        {"doc_save", QT_TRANSLATE_NOOP("cli", "Enregistre le document. .imagine garde tout ; une autre extension exporte (psd, png, jpg, tif, webp, exr…). Sans path, seul un document Imagine, PSD, PSB ou OpenRaster qui garde tout est réécrit. Rend ce que le format ne garde pas."), 0, saving},
        {"doc_export", QT_TRANSLATE_NOOP("cli", "Exporte le document dans le fichier path, dont l'extension donne le format."), 0, saving},
        {"doc_inspect", QT_TRANSLATE_NOOP("cli", "L'état du document en JSON : arbre des calques de haut en bas, sélection, calque actif."), ReadOnly, {index}},
        {"render_preview", QT_TRANSLATE_NOOP("cli", "L'image du document aplati, en PNG (avec --bridge : la fenêtre)."), ReadOnly,
         {index, {"max_side", Whole, QT_TRANSLATE_NOOP("cli", "Plus grand côté en pixels, 2048 au plus (0 : taille réelle ; sinon 1024)")}}},
        {"doc_select", QT_TRANSLATE_NOOP("cli", "Met le document de rang index au premier plan."), Safe, {{"index", Whole, QT_TRANSLATE_NOOP("cli", "Rang du document dans session_list"), true}}},
        {"doc_close", QT_TRANSLATE_NOOP("cli", "Ferme un document sans l'enregistrer (avec --bridge : refusé s'il a des modifications)."), 0, {index}},
        {"doc_place", QT_TRANSLATE_NOOP("cli", "Importe et incorpore un fichier dans le document, en objet dynamique."), Safe | HeadlessOnly,
         {{"path", Text, QT_TRANSLATE_NOOP("cli", "Fichier sous un dossier de lecture : relatif, avec des « / », ou absolu"), true}, index}},
        {"doc_replace_smart_object", QT_TRANSLATE_NOOP("cli", "Remplace le contenu de l'objet dynamique actif par un fichier."), HeadlessOnly,
         {{"path", Text, QT_TRANSLATE_NOOP("cli", "Fichier sous un dossier de lecture : relatif, avec des « / », ou absolu"), true}, index}},
        {"doc_export_layers", QT_TRANSLATE_NOOP("cli", "Exporte chaque calque dans son fichier. Un fichier déjà là n'est jamais remplacé. Rend files, count et skipped."), Safe | HeadlessOnly,
         {{"dir", Text, QT_TRANSLATE_NOOP("cli", "Dossier sous le dossier d'écriture, créé s'il manque"), true}, index, {"format", Text, QT_TRANSLATE_NOOP("cli", "Format (sinon png)")}, {"prefix", Text, QT_TRANSLATE_NOOP("cli", "Début des noms (sinon le nom du document)")},
          {"visible_only", Bool, QT_TRANSLATE_NOOP("cli", "Seulement les calques affichés (sinon true)")}, {"quality", Whole, QT_TRANSLATE_NOOP("cli", "Qualité, de 0 à 12")}}},
        {"doc_export_data_sets", QT_TRANSLATE_NOOP("cli", "Exporte chaque ensemble de données dans son PSD. Deux noms égaux sont refusés avant le premier fichier."), Safe | HeadlessOnly,
         {{"dir", Text, QT_TRANSLATE_NOOP("cli", "Dossier sous le dossier d'écriture, créé s'il manque"), true}, index, {"naming", Text, QT_TRANSLATE_NOOP("cli", "Modèle de nom : {name}, {index}, {number}, {document}")}}},
        {"doc_import_data_sets", QT_TRANSLATE_NOOP("cli", "Importe les ensembles de données d'un fichier CSV."), HeadlessOnly,
         {{"path", Text, QT_TRANSLATE_NOOP("cli", "Fichier sous un dossier de lecture : relatif, avec des « / », ou absolu"), true}, index, {"delimiter", Text, QT_TRANSLATE_NOOP("cli", "Séparateur (sinon reconnu)")},
          {"replace", Bool, QT_TRANSLATE_NOOP("cli", "Remplace les ensembles du document (sinon true)")}, {"firstColumnNames", Bool, QT_TRANSLATE_NOOP("cli", "La première colonne nomme les ensembles")}}},
        {"command_list", QT_TRANSLATE_NOOP("cli", "Les commandes du programme. {\"compact\": true} : id, label et enabled ; {\"id\": …} : une seule, avec les réglages de sa boîte (params.values, à rendre à command_run dans le même ordre). Commencez par filter ou compact."), ReadOnly,
         {{"id", Text, QT_TRANSLATE_NOOP("cli", "Une commande exacte")}, {"filter", Text, QT_TRANSLATE_NOOP("cli", "Un texte de l'identifiant ou du nom")}, {"compact", Bool, QT_TRANSLATE_NOOP("cli", "Des lignes courtes")}, {"enabled_only", Bool, QT_TRANSLATE_NOOP("cli", "Seulement celles disponibles maintenant")}}},
        {"command_run", QT_TRANSLATE_NOOP("cli", "Joue une commande par son identifiant. params : la liste des valeurs de sa boîte, ou {\"values\": […]} (voir command_list) ; pour file.new, des paramètres nommés."), 0,
         {{"id", Text, QT_TRANSLATE_NOOP("cli", "Identifiant de la commande"), true}, {"params", Any, QT_TRANSLATE_NOOP("cli", "Réglages de la commande")}, {"wait", Bool, QT_TRANSLATE_NOOP("cli", "Admis : la réponse vient toujours à la fin")}}},
        {"command_batch", QT_TRANSLATE_NOOP("cli", "Joue plusieurs commandes à la suite et s'arrête à la première erreur, sauf stop_on_error faux. Les étapes déjà faites restent faites."), 0,
         {{"steps", Steps, QT_TRANSLATE_NOOP("cli", "Les étapes {id, params}, 256 au plus"), true}, {"stop_on_error", Bool, QT_TRANSLATE_NOOP("cli", "Faux : continue après une erreur")}}},
        {"jobs_list", QT_TRANSLATE_NOOP("cli", "Les tâches en cours : toujours vide, une commande d'Imagine finit avant de répondre."), ReadOnly, {}},
        {"jobs_cancel", QT_TRANSLATE_NOOP("cli", "Annule une tâche."), 0, {{"job", Whole, QT_TRANSLATE_NOOP("cli", "Numéro de la tâche")}}},
        {"ui_inspect", QT_TRANSLATE_NOOP("cli", "L'état de la fenêtre : outil, zoom, documents, boîte ouverte."), ReadOnly | BridgeOnly, {}},
        {"ui_screenshot", QT_TRANSLATE_NOOP("cli", "La fenêtre, en PNG."), ReadOnly | BridgeOnly, {{"max_side", Whole, QT_TRANSLATE_NOOP("cli", "Plus grand côté en pixels, 2048 au plus (0 : taille réelle ; sinon 1024)")}}},
        {"ui_pointer", QT_TRANSLATE_NOOP("cli", "Des gestes de souris avec l'outil choisi, en pixels du document."), BridgeOnly,
         {{"events", Items, QT_TRANSLATE_NOOP("cli", "Les gestes {kind: down, move, up ou wait, x, y, wait: secondes}"), true}, {"modifiers", Object, "{shift, alt, ctrl}"}, {"button", Text, "left"}}},
        {"ui_menu_invoke", QT_TRANSLATE_NOOP("cli", "Choisit une commande de menu, comme un clic : une boîte attend l'utilisateur."), BridgeOnly, {{"id", Text, QT_TRANSLATE_NOOP("cli", "Identifiant de la commande"), true}}},
        {"ui_set", QT_TRANSLATE_NOOP("cli", "Change la fenêtre : outil, zoom, panneau, espace de travail."), BridgeOnly, {{"fields", Object, "{tool, zoom, fit, panel, workspace}", true}}},
        {"control_call", QT_TRANSLATE_NOOP("cli", "Appelle une méthode du port de contrôle (voir methods)."), BridgeOnly, {{"method", Text, QT_TRANSLATE_NOOP("cli", "La méthode"), true}, {"params", Object, QT_TRANSLATE_NOOP("cli", "Ses paramètres")}}},
    };
    return all;
}

struct RpcError {
    int code;
    QString message;
    const char* reason = nullptr;
};

const char* typeName(In t) { return t == Text ? "string" : t == Whole ? "integer" : t == Bool ? "boolean" : t == Number ? "number" : t == Object ? "object" : "array"; }

Value described(const Tool& t)
{
    QString title = QString::fromLatin1(t.name).replace(u'_', u' ');
    title[0] = title[0].toUpper();
    Value properties = Value::object(), required = Value::array();
    for (const Argument& a : t.arguments) {
        Value p = object({{"description", text(a.help).toStdString()}});
        if (a.type != Any) p.set("type", typeName(a.type));
        if (a.type == Whole) p.set("minimum", 0);
        if (a.type == Steps || a.type == Items) p.set("items", object({{"type", "object"}}));
        if (a.type == Steps) p.set("maxItems", static_cast<double>(kMaxSteps));
        properties.set(a.name, p);
        if (a.required) required.items().push_back(Value(a.name));
    }
    Value schema = object({{"type", "object"}, {"properties", properties}, {"additionalProperties", false}});
    if (!required.items().empty()) schema.set("required", required);
    const bool reads = t.flags & ReadOnly;
    return object({{"name", t.name}, {"title", title.toStdString()}, {"description", text(t.help).toStdString()}, {"inputSchema", schema},
                   {"annotations", object({{"title", title.toStdString()}, {"readOnlyHint", reads}, {"destructiveHint", !reads && !(t.flags & Safe)}, {"idempotentHint", reads}, {"openWorldHint", false}})}});
}

void check(const Tool& t, const Value& given)
{
    const auto bad = [&](const QString& why) { return RpcError{-32602, QStringLiteral("%1: %2").arg(QLatin1String(t.name), why), kInvalid}; };
    if (!given.isObject()) throw bad(text(QT_TRANSLATE_NOOP("cli", "les paramètres sont un objet JSON")));
    for (const auto& [k, v] : given.members()) {
        const auto a = std::ranges::find_if(t.arguments, [&](const Argument& x) { return k == x.name; });
        if (a == t.arguments.end()) throw bad(text(QT_TRANSLATE_NOOP("cli", "paramètre inconnu « %1 »")).arg(QString::fromStdString(k)));
        if (v.isNull()) continue;
        const bool fits = a->type == Any || (a->type == Text && v.isString()) || (a->type == Bool && v.isBool()) || (a->type == Number && v.isNumber()) || (a->type == Object && v.isObject()) ||
                          ((a->type == Steps || a->type == Items) && v.isArray()) || (a->type == Whole && v.isNumber() && v.toNumber() >= 0 && v.toNumber() == std::floor(v.toNumber()));
        if (!fits) throw bad(text(QT_TRANSLATE_NOOP("cli", "« %1 » refusé ; attendu : %2")).arg(QString::fromStdString(k), QLatin1String(typeName(a->type))));
    }
    for (const Argument& a : t.arguments)
        if (const Value* v = given.find(a.name); a.required && (!v || v->isNull())) throw bad(text(QT_TRANSLATE_NOOP("cli", "le paramètre « %1 » manque")).arg(QLatin1String(a.name)));
}

class Mcp {
public:
    explicit Mcp(Desk* desk, Bridge* bridge) : desk_(desk), bridge_(bridge) {}

    // La réponse à une ligne ; vide : une notification n'en a pas
    QByteArray answer(const QByteArray& line)
    {
        const auto request = img::json::parse(std::string_view(line.constData(), static_cast<size_t>(line.size())));
        if (!request) return error({}, {-32700, QStringLiteral("Parse error")});
        const Value *id = request->find("id"), *method = request->find("method"), *params = request->find("params");
        const Value own = id && (id->isString() || id->isNumber()) ? *id : Value();
        if (!request->isObject() || !method || !method->isString()) {
            if (request->isObject() && id && (request->find("result") || request->find("error"))) return {}; // une réponse : rien n'a été demandé
            return error(own, {-32600, QStringLiteral("Invalid Request")});
        }
        if (!id) return {};
        try {
            Value reply = object({{"jsonrpc", "2.0"}, {"id", own}, {"result", dispatch(method->toString(), params && !params->isNull() ? *params : Value::object())}});
            const QByteArray bytes = QByteArray::fromStdString(reply.dump()) + '\n';
            if (bytes.size() <= kMaxResponse) return bytes;
            const QString why = QStringLiteral("response exceeds %1 bytes; operation may have completed").arg(kMaxResponse);
            if (method->toString() != "tools/call") return error(own, {-32603, why, kBudget});
            reply.set("result", failed({kBudget, why}));
            return QByteArray::fromStdString(reply.dump()) + '\n';
        } catch (const RpcError& e) {
            return error(own, e);
        }
    }

    static QByteArray error(const Value& id, const RpcError& e)
    {
        Value v = object({{"code", e.code}, {"message", e.message.toStdString()}});
        if (e.reason) v.set("data", object({{"code", e.reason}}));
        return QByteArray::fromStdString(object({{"jsonrpc", "2.0"}, {"id", id}, {"error", v}}).dump()) + '\n';
    }

private:
    bool offered(const Tool& t) const { return !(t.flags & (desk_ ? BridgeOnly : HeadlessOnly)); }

    Value dispatch(const std::string& method, const Value& params)
    {
        if (method == "initialize") {
            const Value* asked = params.find("protocolVersion");
            std::string version = kVersions[0];
            for (const char* v : kVersions)
                if (asked && asked->isString() && asked->toString() == v) version = v;
            return object({{"protocolVersion", version},
                           {"capabilities", object({{"tools", Value::object()}, {"resources", Value::object()}})},
                           {"serverInfo", object({{"name", "imagine"}, {"title", "Imagine"}, {"version", QCoreApplication::applicationVersion().toStdString()}})},
                           {"instructions", text(QT_TRANSLATE_NOOP("cli", "Imagine modifie des images à calques. Ouvrez ou créez un document (doc_open, doc_new), cherchez une commande avec command_list, jouez-la avec command_run, regardez le résultat avec render_preview, puis enregistrez avec doc_save.")).toStdString()}});
        }
        if (method == "ping") return Value::object();
        if (method == "tools/list") {
            Value list = Value::array();
            for (const Tool& t : tools())
                if (offered(t)) list.items().push_back(described(t));
            return object({{"tools", list}});
        }
        if (method == "tools/call") return call(params);
        if (method == "resources/list") {
            Value list = Value::array();
            const auto add = [&](const char* uri, const char* name, const QString& about) {
                list.items().push_back(object({{"uri", uri}, {"name", name}, {"description", about.toStdString()}, {"mimeType", "application/json"}}));
            };
            add("imagine://document", "document", text(QT_TRANSLATE_NOOP("cli", "Le document au premier plan")));
            add("imagine://commands", "commands", text(QT_TRANSLATE_NOOP("cli", "Les commandes du programme")));
            return object({{"resources", list}});
        }
        if (method == "resources/templates/list")
            return object({{"resourceTemplates", Value::array({object({{"uriTemplate", "imagine://document/{index}"}, {"name", "document"}, {"mimeType", "application/json"}})})}});
        if (method == "resources/read") return resource(params);
        throw RpcError{-32601, QStringLiteral("Method not found: ") + QString::fromStdString(method)};
    }

    Value resource(const Value& params)
    {
        const Value* asked = params.find("uri");
        const std::string uri = asked && asked->isString() ? asked->toString() : std::string();
        const QString s = QString::fromStdString(uri), prefix = QStringLiteral("imagine://document/");
        Value found;
        const auto refused = attempt([&] {
            if (s == QLatin1String("imagine://commands")) found = run("command_list", object({{"compact", true}}));
            else if (s == QLatin1String("imagine://document")) found = run("doc_inspect", Value::object());
            else {
                bool ok = false;
                const uint index = s.startsWith(prefix) ? s.mid(prefix.size()).toUInt(&ok) : 0;
                if (!ok) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "ressource inconnue « %1 »")).arg(s)};
                found = run("doc_inspect", object({{"index", static_cast<double>(index)}}));
            }
        });
        if (refused) throw RpcError{-32002, refused->message, refused->code};
        return object({{"contents", Value::array({object({{"uri", uri}, {"mimeType", "application/json"}, {"text", found.dump()}})})}});
    }

    static Value failed(const Refusal& r)
    {
        const std::string message = r.message.toStdString();
        return object({{"content", Value::array({object({{"type", "text"}, {"text", object({{"error", message}}).dump()}})})}, {"structuredContent", object({{"code", r.code}, {"error", message}})}, {"isError", true}});
    }

    Value call(const Value& params)
    {
        const Value *name = params.find("name"), *given = params.find("arguments");
        const std::string asked = name && name->isString() ? name->toString() : std::string();
        const std::string known = asked == "doc_render_preview" ? "render_preview" : asked; // l'ancien nom
        const auto t = std::ranges::find_if(tools(), [&](const Tool& x) { return known == x.name && offered(x); });
        if (t == tools().end()) throw RpcError{-32602, text(QT_TRANSLATE_NOOP("cli", "outil inconnu « %1 »")).arg(QString::fromStdString(asked)), kUnknownCommand};
        const Value arguments = given && !given->isNull() ? *given : Value::object();
        check(*t, arguments);
        Value result;
        if (const auto refused = attempt([&] { result = run(known, arguments); })) return failed(*refused);
        if (known == "render_preview" || known == "ui_screenshot")
            return object({{"content", Value::array({object({{"type", "image"}, {"mimeType", "image/png"}, {"data", *result.find("base64")}})})}, {"isError", false}});
        Value v = object({{"content", Value::array({object({{"type", "text"}, {"text", result.dump()}})})}, {"isError", false}});
        if (result.isObject()) v.set("structuredContent", result);
        return v;
    }

    // Une étape de command_batch : {id, params, wait}
    static Value step(const Value& given, const char* idName)
    {
        const Fields f(given, {"id", "params", "wait"});
        Value v = object({{idName, f.needed("id").toStdString()}, {"wait", f.flag("wait", true)}});
        if (const Value* p = f.get("params")) v.set("params", *p);
        return v;
    }

    Value run(const std::string& tool, const Value& given)
    {
        const auto ask = [&](const char* method, const Value& params) { return desk_ ? desk_->handle(method, params) : bridge_->call(method, params); };
        const auto renamed = [&](std::initializer_list<std::pair<const char*, const char*>> names) {
            Value v = Value::object();
            for (const auto& [k, x] : given.members()) {
                std::string key = k;
                for (const auto& [from, to] : names)
                    if (k == from) key = to;
                v.set(key, x);
            }
            return v;
        };
        if (tool == "session_list") return ask("session.list", {});
        if (tool == "agent_folders") {
            const Workspace& w = desk_->files();
            Value all = Value::array();
            for (const QString& r : w.readRoots()) all.items().push_back(Value(r.toStdString()));
            return object({{"read_folder", w.readRoots().isEmpty() ? Value() : all.items().front()}, {"write_folder", w.writeRoot().isEmpty() ? Value() : Value(w.writeRoot().toStdString())}, {"read_folders", all}});
        }
        if (tool == "doc_open") return ask(desk_ ? "doc.open" : "app.open", given);
        if (tool == "doc_new") return ask("doc.new", given);
        if (tool == "doc_export")
            if (const Value* p = given.find("path"); !p || p->isNull()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "le paramètre « %1 » manque")).arg(QStringLiteral("path"))};
        if (tool == "doc_save" || tool == "doc_export") return ask(desk_ ? "doc.save" : "app.save", given);
        if (tool == "doc_inspect") {
            if (const Value* i = given.find("index"); !i || i->isNull()) {
                const Value session = ask("session.list", {});
                if (session.find("active")->isNull()) return object({{"document", Value()}, {"session", session}});
            }
            return ask("doc.inspect", given);
        }
        if (tool == "render_preview" || tool == "ui_screenshot") {
            Value v = renamed({{"max_side", "maxSide"}});
            if (!v.find("maxSide")) v.set("maxSide", 1024);
            if (desk_) return ask("doc.render", v);
            if (const Value* i = v.find("index"); i && !i->isNull()) throw Refusal{kInvalid, text(QT_TRANSLATE_NOOP("cli", "« index » n'est pas admis avec --bridge : la fenêtre montre le document au premier plan"))};
            v = object({{"maxSide", *v.find("maxSide")}});
            return ask("ui.screenshot", v);
        }
        if (tool == "doc_select") return ask("doc.select", given);
        if (tool == "doc_close") {
            if (desk_) return ask("doc.close", given);
            if (const Value* i = given.find("index"); i && !i->isNull()) ask("doc.select", given);
            ask("engine.execute", object({{"command", "file.close"}}));
            return ask("session.list", {});
        }
        if (tool == "doc_place") return ask("doc.place", given);
        if (tool == "doc_replace_smart_object") return ask("doc.replaceSmartObject", given);
        if (tool == "doc_export_layers") return ask("doc.exportLayers", renamed({{"visible_only", "visibleOnly"}}));
        if (tool == "doc_export_data_sets") return ask("doc.exportDataSets", given);
        if (tool == "doc_import_data_sets") return ask("doc.importDataSets", given);
        if (tool == "command_list") {
            const Fields f(given, {"id", "filter", "compact", "enabled_only"});
            const QString id = f.string("id"), filter = f.string("filter");
            const bool compact = f.flag("compact", false), only = f.flag("enabled_only", false);
            if (desk_) return desk_->commands(filter, id, compact, only);
            Value list = Value::array();
            const Value all = ask("engine.commands", object({{"filter", filter.toStdString()}}));
            for (const Value& c : all.items()) {
                if ((!id.isNull() && c.find("id")->toString() != id.toStdString()) || (only && !c.find("enabled")->toBool())) continue;
                list.items().push_back(compact ? object({{"id", *c.find("id")}, {"label", *c.find("label")}, {"enabled", *c.find("enabled")}}) : c);
            }
            return list;
        }
        if (tool == "command_run") return ask("engine.execute", step(given, "command"));
        if (tool == "command_batch") {
            if (desk_)
                return desk_->batch(given, [&](const Value& s) { return ask("engine.execute", step(s, "command")); }, true);
            Value v = renamed({{"stop_on_error", "stopOnError"}}), steps = Value::array();
            for (const Value& s : given.find("steps")->items()) steps.items().push_back(step(s, "command"));
            v.set("steps", steps);
            return ask("batch", v);
        }
        if (tool == "jobs_list") return ask("jobs.list", {});
        if (tool == "jobs_cancel") return ask("jobs.cancel", given);
        if (tool == "ui_inspect") return ask("ui.inspect", {});
        if (tool == "ui_pointer") return ask("ui.pointer", given);
        if (tool == "ui_menu_invoke") return ask("ui.menu.invoke", given);
        if (tool == "ui_set") return ask("ui.set", *given.find("fields"));
        const Value* params = given.find("params");
        return ask(given.find("method")->toString().c_str(), params ? *params : Value());
    }

    Desk* desk_;
    Bridge* bridge_;
};

int usage(const cli::Args& args, const QString& message)
{
    std::fputs(cli::usageError(args.command, message).toUtf8().constData(), stderr);
    return 2;
}

int talk(Mcp& mcp)
{
    QByteArray line;
    for (;;) {
        const Line got = readLine(stdin, line);
        if (got == Line::End) return 0;
        if (got == Line::TooLong) throw cli::Error{QStringLiteral("request exceeds %1 bytes").arg(kMaxRequest)}; // la session finit, rien n'est joué
        if (got == Line::Read && line.trimmed().isEmpty()) continue;
        QCoreApplication::processEvents();
        const QByteArray reply = got == Line::Read ? mcp.answer(line) : Mcp::error({}, {-32700, QStringLiteral("Parse error")});
        std::fwrite(reply.constData(), 1, static_cast<size_t>(reply.size()), stdout);
        if (std::fflush(stdout) != 0) return 1;
    }
}

} // namespace

int mcp(const cli::Args& args)
{
    const Access a = access(args);
    QString error;
    const bool bridged = args.has("bridge"), roots = !a.readRoots.isEmpty() || !a.writeRoot.isNull();
    if (bridged && args.has("headless")) return usage(args, text(QT_TRANSLATE_NOOP("cli", "--headless et --bridge ne vont pas ensemble")));
    if (bridged && roots) return usage(args, text(QT_TRANSLATE_NOOP("cli", "avec --bridge, les dossiers sont ceux du programme ouvert : donnez-les à « imagine --control »")));
    if (bridged) {
        const auto port = Bridge::address(args.value("bridge"));
        if (!port) return usage(args, text(QT_TRANSLATE_NOOP("cli", "--bridge attend un port, ou 127.0.0.1:port")));
        const QString token = a.clientToken(error);
        if (token.isEmpty()) return usage(args, error);
        Bridge bridge(*port, token);
        Mcp server(nullptr, &bridge);
        return talk(server);
    }
    if (args.has("control-token") || args.has("control-token-file")) return usage(args, text(QT_TRANSLATE_NOOP("cli", "un jeton demande --bridge")));
    if (a.readRoots.isEmpty() || a.writeRoot.isNull()) return usage(args, text(QT_TRANSLATE_NOOP("cli", "donnez --automation-read-root et --automation-write-root, ou --bridge")));
    Workspace files;
    if (!files.setRoots(a.readRoots, a.writeRoot, error)) throw cli::Error{error};
    cli::Player player;
    Desk desk(player, files);
    Mcp server(&desk, nullptr);
    return talk(server);
}

} // namespace remote

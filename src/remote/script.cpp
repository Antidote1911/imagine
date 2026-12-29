#include "script.h"

#include "commands.h"
#include "files.h"

#include <QFile>

#include <algorithm>
#include <cstdio>

namespace remote {

using cli::text;

namespace {

constexpr int kLongCallMs = 60 * 60 * 1000; // une commande d'Imagine répond quand elle a fini

cli::Error at(int line, const QString& why) { return {text(QT_TRANSLATE_NOOP("cli", "ligne %1 du script : %2")).arg(line).arg(why)}; }
cli::Error tooDeep() { return {text(QT_TRANSLATE_NOOP("cli", "les paramètres ont plus de %1 niveaux")).arg(kScriptDepth)}; }

bool validName(std::string_view s)
{
    return !s.empty() && s.size() <= 64 && std::ranges::all_of(s, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; });
}

struct Reference {
    std::string name, pointer;
};
std::optional<Reference> reference(const std::string& s)
{
    if (!s.starts_with('$') || s.starts_with("$$")) return std::nullopt;
    const size_t cut = std::min(s.find('/'), s.size());
    Reference r{s.substr(1, cut - 1), s.substr(cut)};
    if (!validName(r.name)) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "une référence s'écrit $nom ou $nom/champ ; $$ donne un dollar"))};
    for (size_t i = 0; i < r.pointer.size(); ++i)
        if (r.pointer[i] == '~' && (++i == r.pointer.size() || (r.pointer[i] != '0' && r.pointer[i] != '1')))
            throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "dans un champ de référence, ~ s'écrit ~0 et / s'écrit ~1"))};
    return r;
}

// Un pointeur JSON (RFC 6901)
const Value* pointed(const Value* v, std::string_view pointer)
{
    while (v && !pointer.empty()) {
        pointer.remove_prefix(1);
        const std::string_view part = pointer.substr(0, pointer.find('/'));
        pointer.remove_prefix(part.size());
        std::string key;
        for (size_t i = 0; i < part.size(); ++i) key += part[i] == '~' ? (part[++i] == '1' ? '/' : '~') : part[i];
        if (v->isArray()) {
            if (key.empty() || key.size() > 9 || (key.size() > 1 && key[0] == '0') || !std::ranges::all_of(key, [](char c) { return c >= '0' && c <= '9'; })) return nullptr;
            const size_t i = std::stoul(key);
            v = i < v->items().size() ? &v->items()[i] : nullptr;
        } else v = v->find(key);
    }
    return v;
}

void checkDepth(const Value& v, int depth)
{
    if (depth > kScriptDepth) throw tooDeep();
    for (const Value& item : v.items()) checkDepth(item, depth + 1);
    for (const auto& [key, item] : v.members()) checkDepth(item, depth + 1);
}

} // namespace

Value filled(const Value& v, const Captures& captures, bool resolve, qint64& left, int depth)
{
    if (depth > kScriptDepth) throw tooDeep();
    if (v.isString()) {
        const auto r = reference(v.toString());
        if (!r) return resolve && v.toString().starts_with("$$") ? Value(v.toString().substr(1)) : v;
        const auto kept = captures.find(r->name);
        const QString shown = QLatin1Char('$') + QString::fromStdString(r->name);
        if (kept == captures.end()) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "aucune ligne précédente ne garde %1")).arg(shown)};
        if (!resolve) return v;
        const Value* found = pointed(&kept->second, r->pointer);
        if (!found) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "le résultat gardé dans %1 n'a pas ce champ")).arg(shown)};
        checkDepth(*found, depth);
        left -= static_cast<qint64>(found->dump().size()); // compté avant d'être copié
        if (left < 0) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "les valeurs mises dans cette commande dépassent 8 Mio"))};
        return *found;
    }
    if (v.isArray()) {
        Value out = Value::array();
        for (const Value& item : v.items()) out.items().push_back(filled(item, captures, resolve, left, depth + 1));
        return out;
    }
    if (v.isObject()) {
        Value out = Value::object();
        for (const auto& [key, item] : v.members()) out.members().emplace_back(key, filled(item, captures, resolve, left, depth + 1));
        return out;
    }
    return v;
}

std::vector<ScriptStep> readScript(const QByteArray& bytes)
{
    if (bytes.size() > kScriptBytes) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "le fichier de commandes dépasse 8 Mio"))};
    if (!validUtf8(bytes)) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "le fichier de commandes n'est pas en UTF-8"))};
    std::vector<ScriptStep> steps;
    Captures captures;
    int number = 0;
    for (qsizetype from = 0; from < bytes.size();) {
        qsizetype end = bytes.indexOf('\n', from);
        if (end < 0) end = bytes.size();
        QByteArray line = bytes.mid(from, end - from);
        from = end + 1;
        if (line.endsWith('\r')) line.chop(1);
        if (++number > kScriptLines) throw at(number, text(QT_TRANSLATE_NOOP("cli", "un fichier de commandes a au plus %1 lignes")).arg(kScriptLines));
        if (line.size() > kScriptLine) throw at(number, text(QT_TRANSLATE_NOOP("cli", "la ligne dépasse 256 Kio")));
        if (line.trimmed().isEmpty()) throw at(number, text(QT_TRANSLATE_NOOP("cli", "la ligne est vide")));
        std::string why;
        const auto v = img::json::parse(line.toStdString(), &why);
        if (!v) throw at(number, text(QT_TRANSLATE_NOOP("cli", "JSON illisible : %1")).arg(QString::fromStdString(why)));
        if (!v->isObject() || std::ranges::any_of(v->members(), [](const auto& m) { return m.first != "command" && m.first != "params" && m.first != "saveAs"; }))
            throw at(number, text(QT_TRANSLATE_NOOP("cli", "une ligne est un objet avec « command », « params » et « saveAs » seulement")));
        ScriptStep step{.line = number, .params = Value::object()};
        const Value *command = v->find("command"), *params = v->find("params"), *saveAs = v->find("saveAs");
        if (!command || !command->isString() || QString::fromStdString(command->toString()).trimmed().isEmpty())
            throw at(number, text(QT_TRANSLATE_NOOP("cli", "« command » est l'identifiant d'une commande")));
        step.command = command->toString();
        if (params) {
            if (!params->isObject()) throw at(number, text(QT_TRANSLATE_NOOP("cli", "« params » est un objet")));
            step.params = *params;
        }
        qint64 left = kScriptBytes;
        try {
            filled(step.params, captures, false, left);
        } catch (const cli::Error& e) {
            throw at(number, e.message);
        }
        if (saveAs) {
            if (!saveAs->isString() || !validName(saveAs->toString())) throw at(number, text(QT_TRANSLATE_NOOP("cli", "« saveAs » est un nom de 1 à 64 lettres sans accent, chiffres ou « _ »")));
            step.saveAs = saveAs->toString();
            if (captures.contains(step.saveAs)) throw at(number, text(QT_TRANSLATE_NOOP("cli", "%1 est déjà gardé par une ligne précédente")).arg(QLatin1Char('$') + QString::fromStdString(step.saveAs)));
            if (captures.size() >= size_t(kScriptCaptures)) throw at(number, text(QT_TRANSLATE_NOOP("cli", "un script garde au plus %1 résultats")).arg(kScriptCaptures));
            captures.emplace(step.saveAs, Value());
        }
        steps.push_back(std::move(step));
    }
    if (steps.empty()) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "le fichier de commandes est vide"))};
    return steps;
}

int runScript(const cli::Args& args)
{
    const auto usage = [&](const QString& message) {
        std::fputs(cli::usageError(args.command, message).toUtf8().constData(), stderr);
        return 2;
    };
    // Le jeton et son fichier ensemble sont une erreur, même quand l'un d'eux vient d'une variable
    Access a;
    const auto variable = [](const char* name) {
        const QString v = qEnvironmentVariable(name).trimmed();
        return v.isEmpty() ? QString() : v;
    };
    a.token = variable("IMAGINE_CONTROL_TOKEN");
    a.tokenPath = args.has("control-token-file") ? args.value("control-token-file") : args.has("token-file") ? args.value("token-file") : variable("IMAGINE_CONTROL_TOKEN_FILE");
    if (!a.token.isNull() && !a.tokenPath.isNull()) return usage(text(QT_TRANSLATE_NOOP("cli", "la variable IMAGINE_CONTROL_TOKEN et un fichier de jeton ne vont pas ensemble")));
    if (a.token.isNull() && a.tokenPath.isNull()) return usage(text(QT_TRANSLATE_NOOP("cli", "donnez --control-token-file, ou la variable IMAGINE_CONTROL_TOKEN")));

    QFile file(args.positionals[0]);
    if (!file.open(QIODevice::ReadOnly)) throw cli::Error{text(QT_TRANSLATE_NOOP("cli", "le fichier de commandes ne s'ouvre pas : %1")).arg(file.errorString())};
    const std::vector<ScriptStep> steps = readScript(file.read(kScriptBytes + 1));
    file.close();
    QString error;
    const QString token = a.clientToken(error);
    if (token.isEmpty()) throw cli::Error{error};

    Bridge bridge(static_cast<quint16>(args.value("control").toUInt()), token);
    bridge.callMs = kLongCallMs;
    Captures captures;
    qint64 room = kScriptBytes;
    for (const ScriptStep& step : steps) {
        Value request = Value::object();
        request.set("command", step.command);
        qint64 left = kScriptBytes;
        try {
            request.set("params", filled(step.params, captures, true, left));
        } catch (const cli::Error& e) {
            throw at(step.line, e.message);
        }
        Value result;
        try {
            result = bridge.call("engine.execute", request); // envoyée une seule fois
        } catch (const Refusal& r) {
            switch (bridge.fate()) {
            case Bridge::Fate::TokenRefused:
                if (step.line > 1) throw at(step.line, r.message);
                throw cli::Error{r.message + QLatin1Char('\n') + text(QT_TRANSLATE_NOOP("cli", "Aucune commande n'a été envoyée."))};
            case Bridge::Fate::Unsent: throw at(step.line, r.message + QLatin1Char('\n') + text(QT_TRANSLATE_NOOP("cli", "Cette commande n'a pas été envoyée.")));
            case Bridge::Fate::Uncertain:
                throw at(step.line, r.message + QLatin1Char('\n') + text(QT_TRANSLATE_NOOP("cli", "La commande a peut-être été exécutée : regardez l'état du document avant de relancer le script.")));
            case Bridge::Fate::Answered: break;
            }
            // Le texte du programme peut répéter la demande : il n'est pas montré, seul son code l'est
            throw at(step.line, text(QT_TRANSLATE_NOOP("cli", "Imagine a refusé la commande (%1). Elle a peut-être fait une partie de son travail : regardez l'état du document avant de relancer le script.")).arg(QLatin1String(r.code)));
        }
        bool full = false;
        if (!step.saveAs.empty()) {
            room -= static_cast<qint64>(result.dump().size());
            full = room < 0;
            if (!full) captures[step.saveAs] = result;
        }
        Value line = Value::object();
        line.set("command", step.command);
        line.set("result", std::move(result));
        cli::print(QString::fromStdString(line.dump()));
        std::fflush(stdout);
        if (full) throw at(step.line, text(QT_TRANSLATE_NOOP("cli", "les résultats gardés dépassent 8 Mio ; la commande de cette ligne est faite, et son résultat est écrit ci-dessus")));
    }
    return 0;
}

} // namespace remote

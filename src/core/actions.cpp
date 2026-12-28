#include "actions.h"

#include "document.h"
#include "json.h"
#include "translate.h"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace img {

bool nothingToDo(const Document& doc, const ActionStep& step)
{
    if (step.command == "select.deselect") return !doc.hasSelection();
    const std::string arrange = "layer.arrange.";
    if (!step.command.starts_with(arrange) || !doc.hasActive()) return false;
    const std::string move = step.command.substr(arrange.size());
    if (doc.selectedLayers().size() > 1 || doc.layer(doc.active()).background) return false;
    const int parent = doc.parentOf(doc.active());
    const std::vector<int> siblings = doc.childrenOf(parent);
    const auto at = std::ranges::find(siblings, doc.active()) - siblings.begin();
    if (move == "bringForward" || move == "bringToFront") return at + 1 == static_cast<std::ptrdiff_t>(siblings.size());
    if (move == "sendBackward" || move == "sendToBack") return at <= (parent < 0 && doc.hasBackground() ? 1 : 0);
    return false;
}

std::string actionsToJson(const std::vector<ActionSet>& sets)
{
    using json::Value;
    Value::Array out;
    for (const ActionSet& set : sets) {
        Value::Array actions;
        for (const Action& a : set.actions) {
            Value::Array steps;
            for (const ActionStep& s : a.steps) {
                Value::Array values;
                for (const std::string& v : s.values) values.emplace_back(v);
                Value::Array details;
                for (const std::string& v : s.details) details.emplace_back(v);
                Value step = Value::object();
                step.set("command", s.command);
                step.set("label", s.label);
                step.set("enabled", s.enabled);
                step.set("dialog", s.dialog);
                step.set("hasDialog", s.hasDialog);
                step.set("values", Value::array(std::move(values)));
                step.set("details", Value::array(std::move(details)));
                if (!s.photoshop.empty()) step.set("photoshop", s.photoshop);
                steps.push_back(std::move(step));
            }
            Value action = Value::object();
            action.set("name", a.name);
            action.set("functionKey", a.functionKey);
            action.set("shift", a.shift);
            action.set("ctrl", a.ctrl);
            action.set("color", a.color);
            action.set("steps", Value::array(std::move(steps)));
            actions.push_back(std::move(action));
        }
        Value v = Value::object();
        v.set("name", set.name);
        v.set("actions", Value::array(std::move(actions)));
        out.push_back(std::move(v));
    }
    Value root = Value::object();
    root.set("imagineActions", 1);
    root.set("sets", Value::array(std::move(out)));
    return root.dump();
}

std::optional<std::vector<ActionSet>> actionsFromJson(const std::string& text)
{
    using json::Value;
    const auto root = json::parse(text);
    if (!root || !root->isObject()) return std::nullopt;
    const Value* version = root->find("imagineActions");
    const Value* sets = root->find("sets");
    if (!version || !sets || !sets->isArray()) return std::nullopt;
    if (version->isNumber() && version->toNumber() > 1) return std::nullopt; // une version plus récente : des étapes se perdraient
    const auto str = [](const Value& o, const char* key) {
        const Value* v = o.find(key);
        return v && v->isString() ? v->toString() : std::string();
    };
    const auto flag = [](const Value& o, const char* key, bool def) {
        const Value* v = o.find(key);
        return v && v->isBool() ? v->toBool() : def;
    };
    const auto num = [](const Value& o, const char* key) {
        const Value* v = o.find(key);
        return v && v->isNumber() ? static_cast<int>(v->toNumber()) : 0;
    };
    std::vector<ActionSet> out;
    for (const Value& s : sets->items()) {
        if (!s.isObject()) return std::nullopt;
        ActionSet set{str(s, "name"), {}};
        if (const Value* actions = s.find("actions"); actions && actions->isArray())
            for (const Value& a : actions->items()) {
                if (!a.isObject()) return std::nullopt;
                Action action;
                action.name = str(a, "name");
                action.functionKey = std::clamp(num(a, "functionKey"), 0, 15);
                action.shift = flag(a, "shift", false);
                action.ctrl = flag(a, "ctrl", false);
                action.color = std::clamp(num(a, "color"), 0, 7);
                if (const Value* steps = a.find("steps"); steps && steps->isArray())
                    for (const Value& st : steps->items()) {
                        if (!st.isObject()) return std::nullopt;
                        ActionStep step;
                        step.command = str(st, "command");
                        step.label = str(st, "label");
                        step.enabled = flag(st, "enabled", true);
                        step.dialog = flag(st, "dialog", false);
                        step.hasDialog = flag(st, "hasDialog", false);
                        if (const Value* values = st.find("values"); values && values->isArray())
                            for (const Value& v : values->items()) step.values.push_back(v.isString() ? v.toString() : std::string());
                        if (const Value* details = st.find("details"); details && details->isArray())
                            for (const Value& v : details->items()) step.details.push_back(v.isString() ? v.toString() : std::string());
                        step.photoshop = str(st, "photoshop");
                        if (step.command.empty()) return std::nullopt;
                        action.steps.push_back(std::move(step));
                    }
                set.actions.push_back(std::move(action));
            }
        out.push_back(std::move(set));
    }
    return out;
}

namespace {
// Les réglages d'une étape : une liste de textes (un nombre ou un booléen est écrit tel quel)
bool scriptValues(const json::Value& v, ActionStep& step, std::string& error)
{
    if (!v.isArray()) {
        error = translate("core", "Les réglages d'une étape sont une liste, dans l'ordre des champs de sa boîte.");
        return false;
    }
    for (const json::Value& x : v.items())
        step.values.push_back(x.isString() ? x.toString() : x.isBool() ? (x.toBool() ? "1" : "0") : x.dump());
    step.hasDialog = !step.values.empty();
    return true;
}
} // namespace

bool parseScript(const std::string& source, std::vector<ActionStep>& out, std::string& error)
{
    using json::Value;
    out.clear();
    std::string_view t(source);
    if (t.starts_with("\xEF\xBB\xBF")) t.remove_prefix(3);
    const auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!t.empty() && space(t.front())) t.remove_prefix(1);
    while (!t.empty() && space(t.back())) t.remove_suffix(1);
    if (!t.empty() && (t.front() == '[' || t.front() == '{')) {
        const auto root = json::parse(std::string(t));
        if (!root) {
            error = translate("core", "Script JSON illisible.");
            return false;
        }
        const Value* steps = &*root;
        if (root->isObject()) {
            steps = root->find("steps");
            if (!steps)
                if (const Value* a = root->find("action")) steps = a->isObject() && a->find("steps") ? a->find("steps") : a;
            if (!steps) {
                error = translate("core", "Un objet d'action demande « steps ».");
                return false;
            }
        }
        if (!steps->isArray()) {
            error = translate("core", "Les étapes doivent être une liste.");
            return false;
        }
        for (const Value& st : steps->items()) {
            ActionStep step;
            if (st.isString()) {
                step.command = st.toString();
            } else if (st.isArray() && !st.items().empty() && st.items()[0].isString()) {
                step.command = st.items()[0].toString();
                if (st.items().size() > 1 && !scriptValues(st.items()[1], step, error)) return false;
            } else if (st.isObject()) {
                const Value* id = st.find("command");
                if (!id) id = st.find("id");
                if (!id || !id->isString()) {
                    error = translate("core", "Une étape demande « command ».");
                    return false;
                }
                step.command = id->toString();
                if (const Value* v = st.find("values"); v && !scriptValues(*v, step, error)) return false;
            } else {
                error = translate("core", "Chaque étape est un identifiant, [id, réglages] ou { \"command\", \"values\" }.");
                return false;
            }
            step.label = step.command;
            out.push_back(std::move(step));
        }
        return true;
    }
    int n = 0;
    while (!t.empty()) {
        const size_t end = t.find('\n');
        std::string_view line = t.substr(0, end);
        t.remove_prefix(end == std::string_view::npos ? t.size() : end + 1);
        ++n;
        while (!line.empty() && space(line.front())) line.remove_prefix(1);
        while (!line.empty() && space(line.back())) line.remove_suffix(1);
        if (line.empty() || line.starts_with('#') || line.starts_with("//")) continue;
        ActionStep step;
        size_t cut = 0;
        while (cut < line.size() && !space(line[cut])) ++cut;
        step.command = std::string(line.substr(0, cut));
        std::string_view rest = line.substr(cut);
        while (!rest.empty() && space(rest.front())) rest.remove_prefix(1);
        if (!rest.empty()) {
            const auto v = json::parse(std::string(rest));
            if (!v) {
                error = arg(translate("core", "Ligne %1 : réglages JSON illisibles."), std::to_string(n));
                return false;
            }
            if (!scriptValues(*v, step, error)) {
                error = arg(translate("core", "Ligne %1 : "), std::to_string(n)) + error;
                return false;
            }
        }
        step.label = step.command;
        out.push_back(std::move(step));
    }
    return true;
}

bool isExtendScript(const std::string& path)
{
    const size_t slash = path.find_last_of("/\\");
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext == "js" || ext == "jsx" || ext == "jsxbin" || ext == "psjs" || ext == "ccjs";
}

std::string nextActionName(const std::vector<std::string>& names, const std::string& base)
{
    for (int n = 1;; ++n) {
        const std::string name = base + " " + std::to_string(n);
        if (std::find(names.begin(), names.end(), name) == names.end()) return name;
    }
}

std::string batchFileName(const std::vector<BatchNamePart>& parts, const std::string& stem, const std::string& extension, int serial, BatchDate date,
                          BatchCompat compat)
{
    const auto two = [](int v) {
        v = ((v % 100) + 100) % 100;
        return std::string(1, static_cast<char>('0' + v / 10)) + static_cast<char>('0' + v % 10);
    };
    const auto padded = [](int v, int digits) {
        std::string s = std::to_string(std::max(v, 0));
        while (static_cast<int>(s.size()) < digits) s.insert(s.begin(), '0');
        return s;
    };
    // Lettres de série : a, b… z, puis aa, ab… (comme les colonnes d'un tableur)
    const auto letters = [](int v, char base) {
        std::string s;
        for (int n = std::max(v, 1); n > 0; n = (n - 1) / 26) s.insert(s.begin(), static_cast<char>(base + (n - 1) % 26));
        return s;
    };
    const auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    const auto upper = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return s;
    };
    std::string out;
    for (const BatchNamePart& p : parts) switch (p.kind) {
        case BatchName::DocName: out += stem; break;
        case BatchName::DocNameLower: out += lower(stem); break;
        case BatchName::DocNameUpper: out += upper(stem); break;
        case BatchName::Serial1: out += padded(serial, 1); break;
        case BatchName::Serial2: out += padded(serial, 2); break;
        case BatchName::Serial3: out += padded(serial, 3); break;
        case BatchName::Serial4: out += padded(serial, 4); break;
        case BatchName::LetterLower: out += letters(serial, 'a'); break;
        case BatchName::LetterUpper: out += letters(serial, 'A'); break;
        case BatchName::DDMMYY: out += two(date.day) + two(date.month) + two(date.year); break;
        case BatchName::MMDD: out += two(date.month) + two(date.day); break;
        case BatchName::MMDDYY: out += two(date.month) + two(date.day) + two(date.year); break;
        case BatchName::YYMMDD: out += two(date.year) + two(date.month) + two(date.day); break;
        case BatchName::YYYYMMDD: out += padded(date.year, 4) + two(date.month) + two(date.day); break;
        case BatchName::YYDDMM: out += two(date.year) + two(date.day) + two(date.month); break;
        case BatchName::DDMM: out += two(date.day) + two(date.month); break;
        case BatchName::Extension: out += lower(extension); break;
        case BatchName::ExtensionUpper: out += upper(extension); break;
        case BatchName::None: break;
        case BatchName::Text: out += p.text; break;
        }
    for (char& c : out) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (u < 32 || (compat.windows && std::string_view("\\/:*?\"<>|").find(c) != std::string_view::npos) || (compat.mac && c == ':') ||
            (compat.unixLike && c == '/') || c == '/')
            c = '_';
    }
    return out;
}

} // namespace img

#include "actions.h"

#include "json.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace img {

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
                        if (step.command.empty()) return std::nullopt;
                        action.steps.push_back(std::move(step));
                    }
                set.actions.push_back(std::move(action));
            }
        out.push_back(std::move(set));
    }
    return out;
}

std::string nextActionName(const std::vector<std::string>& names, const std::string& base)
{
    for (int n = 1;; ++n) {
        const std::string name = base + " " + std::to_string(n);
        if (std::find(names.begin(), names.end(), name) == names.end()) return name;
    }
}

std::vector<std::string> batchFiles(const std::string& folder, bool recursive, const std::vector<std::string>& extensions)
{
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    std::error_code ec;
    const auto take = [&](const fs::directory_entry& e) {
        if (!e.is_regular_file(ec)) return;
        std::string ext = e.path().extension().string();
        if (!ext.empty()) ext.erase(0, 1);
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (std::find(extensions.begin(), extensions.end(), ext) != extensions.end()) out.push_back(e.path().string());
    };
    if (recursive) {
        for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
            take(*it);
    } else {
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) take(*it);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string batchFileName(const std::string& stem, int serial, const std::string& extension)
{
    // Les règles de nom de Photoshop se réduisent ici au nom du document, suivi d'un numéro de série s'il est donné
    std::string name = stem;
    if (serial > 0) name += "_" + std::to_string(serial);
    return name + "." + extension;
}

} // namespace img

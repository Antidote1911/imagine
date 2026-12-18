#include "presetfolders.h"

#include "descriptor.h"

#include <algorithm>
#include <cstdio>

namespace img::psd {

// Nombre de caractères d'un texte UTF-8
size_t utf8Length(const std::string& s)
{
    return static_cast<size_t>(std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xc0) != 0x80; }));
}

std::string trim(const std::string& s)
{
    const auto a = s.find_first_not_of(" \t\r\n\v\f");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r\n\v\f");
    return s.substr(a, b - a + 1);
}

// Les premiers n caractères d'un texte UTF-8
std::string utf8Prefix(const std::string& s, size_t n)
{
    size_t chars = 0;
    for (size_t i = 0; i < s.size(); ++i)
        if ((static_cast<unsigned char>(s[i]) & 0xc0) != 0x80 && chars++ == n) return s.substr(0, i);
    return s;
}

// Hiérarchie « phry » dans l'ordre des préréglages : chaque marqueur compte contre presets, retained chemins au
// plus sont gardés ; nullopt si elle est illisible ou si une remarque la rend douteuse
std::optional<std::vector<std::vector<std::string>>> readPhry(View data, size_t presets, size_t retained)
{
    Descriptor d;
    try {
        psd::Reader r(data);
        d = psd::readVersioned(r);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    const Value* h = d.get("hierarchy");
    if (!h || h->type != Value::Type::List) return std::nullopt;
    std::vector<std::string> stack;
    size_t overflow = 0, listed = 0, bytes = 0;
    bool warned = false, tooBig = false;
    retained = std::min(retained, presets);
    std::vector<std::vector<std::string>> out;
    for (const Value& v : h->list) {
        const Descriptor* e = v.type == Value::Type::Object || v.type == Value::Type::GlobalObject ? v.desc() : nullptr;
        if (!e) continue;
        if (e->classId == "Grup") {
            if (stack.size() >= kMaxFolderDepth) {
                ++overflow;
                warned = true;
                continue;
            }
            std::string name;
            if (const Value* n = e->get("Nm  "); n && n->type == Value::Type::Text) name = n->text;
            name = utf8Prefix(trim(name), kMaxFolderName);
            stack.push_back(name.empty() ? "Group" : name);
        } else if (e->classId == "groupEnd") {
            if (overflow > 0) --overflow;
            else if (stack.empty()) warned = true;
            else stack.pop_back();
        } else if (e->classId == "preset") {
            ++listed;
            if (out.size() >= retained) continue;
            size_t size = 0;
            for (const auto& n : stack) size += n.size() + kFolderNameOverhead;
            if (!tooBig && bytes + size <= kMaxFolderBytes) {
                bytes += size;
                out.push_back(stack);
            } else {
                tooBig = true;
                out.emplace_back();
            }
        }
    }
    if (tooBig || listed != presets) warned = true;
    if (warned) return std::nullopt;
    return out;
}

// Identifiant de dossier (zuid) en forme d'UUID, tiré du chemin et du rang : FNV-1a à deux graines
static std::string folderUuid(const std::vector<std::string>& path, size_t seq)
{
    auto hash = [&](uint64_t seed) {
        uint64_t h = 0xcbf29ce484222325ull ^ seed;
        auto mix = [&](uint8_t b) {
            h ^= b;
            h *= 0x00000100000001b3ull;
        };
        for (const auto& s : path) {
            for (char c : s) mix(static_cast<uint8_t>(c));
            mix(0);
        }
        const uint64_t s = seq;
        for (int i = 0; i < 8; ++i) mix(static_cast<uint8_t>(s >> (8 * i)));
        return h;
    };
    const uint64_t a = hash(1), b = hash(2);
    char buf[40];
    std::snprintf(buf, sizeof buf, "%08llx-%04llx-%04llx-%04llx-%012llx", static_cast<unsigned long long>(a >> 32),
                  static_cast<unsigned long long>((a >> 16) & 0xffff), static_cast<unsigned long long>(a & 0xffff),
                  static_cast<unsigned long long>(b >> 48), static_cast<unsigned long long>(b & 0xffffffffffffull));
    return buf;
}

// Descripteur « phry » : un chemin par préréglage, dans leur ordre ; un dossier dont les préréglages ne se suivent
// pas est rouvert (le lecteur les regroupe par chemin)
Descriptor hierarchyDescriptor(const std::vector<std::vector<std::string>>& folders)
{
    std::vector<Value> items;
    std::vector<std::string> open;
    size_t seq = 0;
    for (const auto& full : folders) {
        const std::vector<std::string> path(full.begin(), full.begin() + static_cast<std::ptrdiff_t>(std::min(full.size(), kMaxFolderDepth)));
        size_t common = 0;
        while (common < open.size() && common < path.size() && open[common] == path[common]) ++common;
        while (open.size() > common) {
            open.pop_back();
            items.push_back(Value::obj(Descriptor("groupEnd")));
        }
        for (size_t i = common; i < path.size(); ++i) {
            open.push_back(path[i]);
            ++seq;
            items.push_back(Value::obj(Descriptor("Grup").with("Nm  ", Value::str(path[i])).with("zuid", Value::str(folderUuid(open, seq)))));
        }
        items.push_back(Value::obj(Descriptor("preset")));
    }
    for (size_t i = 0; i < open.size(); ++i) items.push_back(Value::obj(Descriptor("groupEnd")));
    return Descriptor("null").with("hierarchy", Value::listOf(std::move(items)));
}

} // namespace img::psd

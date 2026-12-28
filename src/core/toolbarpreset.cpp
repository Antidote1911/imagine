#include "toolbarpreset.h"

#include <utility>
#include <algorithm>
#include <string_view>

namespace img {

namespace {

constexpr uint32_t kMaxItems = 64, kMaxList = 256;

struct Writer {
    std::vector<uint8_t> out;
    void u32(uint32_t v)
    {
        for (int s = 24; s >= 0; s -= 8) out.push_back(static_cast<uint8_t>(v >> s));
    }
    void raw(std::string_view s) { out.insert(out.end(), s.begin(), s.end()); }
    void id(std::string_view s) // quatre caractères : longueur 0
    {
        u32(s.size() == 4 ? 0 : static_cast<uint32_t>(s.size()));
        raw(s);
    }
    void text(std::string_view s) // UTF-16 fini par un zéro ; les lettres sont en ASCII
    {
        u32(static_cast<uint32_t>(s.size()) + 1);
        for (char c : s) {
            out.push_back(0);
            out.push_back(static_cast<uint8_t>(c));
        }
        out.push_back(0);
        out.push_back(0);
    }
    void object(uint32_t items)
    {
        text({});
        id("null");
        u32(items);
    }
    void integer(std::string_view key, uint32_t v)
    {
        id(key);
        raw("long");
        u32(v);
    }
    void flag(std::string_view key, bool v)
    {
        id(key);
        raw("bool");
        out.push_back(v);
    }
    void groups(std::string_view key, const std::vector<std::vector<ToolbarPreset::Tool>>& list)
    {
        id(key);
        raw("VlLs");
        u32(static_cast<uint32_t>(list.size()));
        for (const auto& group : list) {
            raw("VlLs");
            u32(static_cast<uint32_t>(group.size()));
            for (const ToolbarPreset::Tool& t : group) {
                raw("Objc");
                object(t.letter ? 2 : 1);
                id("toolKey");
                raw("long");
                raw({t.key.data(), 4});
                if (!t.letter) continue;
                id("keyboardShortcut");
                raw("TEXT");
                text(*t.letter);
            }
        }
    }
};

struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool ok = true;

    bool need(size_t n)
    {
        if (ok && static_cast<size_t>(end - p) >= n) return true;
        ok = false;
        return false;
    }
    uint32_t u32()
    {
        if (!need(4)) return 0;
        const uint32_t v = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
        p += 4;
        return v;
    }
    std::string raw(size_t n)
    {
        if (!need(n)) return {};
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    }
    std::string id()
    {
        const uint32_t n = u32();
        return raw(n ? n : 4);
    }
    std::string text() // hors ASCII : « ? »
    {
        const uint32_t n = u32();
        if (!need(size_t(n) * 2)) return {};
        std::string s;
        for (uint32_t i = 0; i < n; ++i, p += 2) s += p[0] == 0 && p[1] < 128 ? static_cast<char>(p[1]) : '?';
        while (!s.empty() && s.back() == '\0') s.pop_back();
        return s;
    }
    uint32_t count(uint32_t most)
    {
        const uint32_t n = u32();
        if (n > most) ok = false;
        return ok ? n : 0;
    }

    // Une valeur dont on ne se sert pas
    void skip(const std::string& type, int depth)
    {
        if (depth > 16) ok = false;
        if (!ok) return;
        if (type == "long") raw(4);
        else if (type == "bool") raw(1);
        else if (type == "doub" || type == "comp") raw(8);
        else if (type == "UntF") raw(12);
        else if (type == "TEXT") text();
        else if (type == "enum") {
            id();
            id();
        } else if (type == "tdta" || type == "alis") raw(u32());
        else if (type == "Objc" || type == "GlbO") {
            text();
            id();
            for (uint32_t n = count(kMaxItems); ok && n > 0; --n) {
                id();
                skip(raw(4), depth + 1);
            }
        } else if (type == "VlLs") {
            for (uint32_t n = count(kMaxList); ok && n > 0; --n) skip(raw(4), depth + 1);
        } else ok = false;
    }

    bool groups(std::vector<std::vector<ToolbarPreset::Tool>>& out)
    {
        if (raw(4) != "VlLs") return ok = false;
        for (uint32_t n = count(kMaxList); ok && n > 0; --n) {
            if (raw(4) != "VlLs") return ok = false;
            std::vector<ToolbarPreset::Tool> group;
            for (uint32_t k = count(kMaxList); ok && k > 0; --k) {
                const std::string type = raw(4);
                if (type != "Objc") { // une entrée qui n'est pas un outil est passée
                    skip(type, 2);
                    continue;
                }
                text();
                id();
                ToolbarPreset::Tool t;
                bool known = false;
                for (uint32_t m = count(kMaxItems); ok && m > 0; --m) {
                    const std::string key = id(), kind = raw(4);
                    if (key == "toolKey" && kind == "long") {
                        const std::string k4 = raw(4);
                        if (ok) std::copy(k4.begin(), k4.end(), t.key.begin());
                        known = ok;
                    } else if (key == "keyboardShortcut" && kind == "TEXT") {
                        t.letter = text();
                    } else {
                        if (key == "keyboardShortcut") t.letter = "?";
                        skip(kind, 3);
                    }
                }
                if (known) group.push_back(std::move(t));
            }
            out.push_back(std::move(group));
        }
        return ok;
    }
};

} // namespace

std::vector<uint8_t> encodeToolbarPreset(const ToolbarPreset& preset)
{
    Writer w;
    w.object(11);
    w.integer("tver", 1);
    w.integer("tpad", 0);
    w.flag("fgbg", preset.showColors);
    w.flag("qkmm", preset.showQuickMask);
    w.flag("sImI", true);
    w.flag("scmd", preset.showScreenMode);
    w.flag("shov", preset.showMore);
    w.flag("nana", false);
    w.flag("ddkb", preset.extrasKeysOff);
    w.groups("tlst", preset.toolbar);
    w.groups("oflt", preset.extras);
    return std::move(w.out);
}

bool decodeToolbarPreset(const uint8_t* data, size_t size, ToolbarPreset& out)
{
    if (size > kToolbarPresetMax) return false;
    Reader r{data, data + size};
    ToolbarPreset preset;
    bool bar = false, extras = false;
    r.text();
    r.id();
    for (uint32_t n = r.count(kMaxItems); r.ok && n > 0; --n) {
        const std::string key = r.id();
        if (key == "tlst") bar = r.groups(preset.toolbar);
        else if (key == "oflt") extras = r.groups(preset.extras);
        else {
            const std::string type = r.raw(4);
            const std::pair<const char*, bool*> flags[] = {{"ddkb", &preset.extrasKeysOff}, {"fgbg", &preset.showColors}, {"qkmm", &preset.showQuickMask},
                                                           {"scmd", &preset.showScreenMode}, {"shov", &preset.showMore}};
            for (const auto& [name, flag] : flags)
                if (key == name && type == "bool" && r.need(1)) *flag = *r.p;
            r.skip(type, 0);
        }
    }
    if (!r.ok || r.p != r.end || !bar || !extras) return false;
    out = std::move(preset);
    return true;
}

} // namespace img

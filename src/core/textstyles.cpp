#include "textstyles.h"

#include "document.h"

#include <algorithm>
#include <cstring>

namespace img {

namespace {

std::vector<TextStyle>& listOf(TextStyles& s, bool paragraph) { return paragraph ? s.paragraph : s.character; }
const std::vector<TextStyle>& listOf(const TextStyles& s, bool paragraph) { return paragraph ? s.paragraph : s.character; }

// Réglages d'un style de caractère, avec son nom
CharPatch sheetPatch(const TextStyle& s)
{
    CharPatch p = CharPatch::all(s.settings);
    p.value.charStyle = s.name;
    return p;
}

// Les calques qui utilisent le style name reprennent ses réglages (et son nouveau nom)
void reapply(Document& doc, bool paragraph, const std::string& oldName, const std::string& newName)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.text) continue;
        if (paragraph) {
            if (l.text->paraStyle == oldName) l.text = std::make_shared<const TextContent>(withTextStyle(doc.textStyles, *l.text, true, newName));
            continue;
        }
        const TextStyle* s = findTextStyle(doc.textStyles, false, newName);
        TextContent t = *l.text;
        bool used = false;
        t.restyle([&](CharStyle& c) {
            if (c.charStyle != oldName) return;
            if (s) sheetPatch(*s).apply(c);
            else c.charStyle = newName;
            used = true;
        });
        if (!used) continue;
        if (s) t.antialias = s->settings.antialias;
        l.text = std::make_shared<const TextContent>(std::move(t));
    }
}

} // namespace

const TextStyle* findTextStyle(const TextStyles& styles, bool paragraph, const std::string& name)
{
    for (const TextStyle& s : listOf(styles, paragraph))
        if (s.name == name) return &s;
    return nullptr;
}

TextContent withTextStyle(const TextStyles& styles, const TextContent& t, bool paragraph, const std::string& name)
{
    TextContent out = t;
    if (paragraph) {
        out.paraStyle = name;
        const TextStyle* s = findTextStyle(styles, true, name);
        if (s) out.takeParagraph(s->settings);
        else if (name.empty()) out.takeParagraph(styles.basicParagraph);
        return out;
    }
    const TextStyle* s = findTextStyle(styles, false, name);
    if (s) out.antialias = s->settings.antialias;
    return withCharacterStyle(styles, out, name, 0, t.text.size());
}

TextContent withCharacterStyle(const TextStyles& styles, const TextContent& t, const std::string& name, size_t from, size_t to)
{
    TextContent out = t;
    const TextStyle* s = findTextStyle(styles, false, name);
    out.restyle(from, to, [&](CharStyle& c) {
        if (s) sheetPatch(*s).apply(c);
        else c.charStyle = name;
    });
    return out;
}

bool textStyleOverridden(const TextStyles& styles, const TextContent& t, bool paragraph)
{
    const std::string& name = paragraph ? t.paraStyle : t.charStyle;
    if (!paragraph && name.empty()) return false; // Aucun : rien à remplacer
    if (!name.empty() && !findTextStyle(styles, paragraph, name)) return false;
    return !(withTextStyle(styles, t, paragraph, name) == t);
}

std::string nextTextStyleName(const TextStyles& styles, bool paragraph, const std::string& base)
{
    for (int n = 1;; ++n) {
        const std::string name = base + " " + std::to_string(n);
        if (!findTextStyle(styles, paragraph, name)) return name;
    }
}

bool createTextStyle(Document& doc, bool paragraph, const std::string& name, const TextContent& from)
{
    if (name.empty() || findTextStyle(doc.textStyles, paragraph, name)) return false;
    TextStyle s{name, {}};
    if (paragraph) s.settings.takeParagraph(from);
    else s.settings.takeCharacter(from);
    listOf(doc.textStyles, paragraph).push_back(std::move(s));
    return true;
}

bool applyTextStyle(Document& doc, bool paragraph, const std::string& name, const std::vector<int>& layers)
{
    bool changed = false;
    for (int i : layers) {
        if (i < 0 || i >= doc.layerCount() || !doc.layer(i).text) continue;
        Layer& l = doc.layer(i);
        const TextContent t = withTextStyle(doc.textStyles, *l.text, paragraph, name);
        if (t == *l.text) continue;
        l.text = std::make_shared<const TextContent>(t);
        changed = true;
    }
    return changed;
}

bool redefineTextStyle(Document& doc, bool paragraph, const std::string& name, const TextContent& from)
{
    TextContent settings;
    if (paragraph) settings.takeParagraph(from);
    else settings.takeCharacter(from);
    if (paragraph && name.empty()) {
        if (doc.textStyles.basicParagraph == settings) return false;
        doc.textStyles.basicParagraph = settings;
    } else {
        auto& list = listOf(doc.textStyles, paragraph);
        const auto it = std::find_if(list.begin(), list.end(), [&](const TextStyle& s) { return s.name == name; });
        if (it == list.end() || it->settings == settings) return false;
        it->settings = settings;
    }
    reapply(doc, paragraph, name, name);
    return true;
}

bool setTextStyle(Document& doc, bool paragraph, const std::string& name, const TextStyle& style)
{
    if (paragraph && name.empty()) { // le style de paragraphe de base garde son nom
        TextContent settings;
        settings.takeParagraph(style.settings);
        if (doc.textStyles.basicParagraph == settings) return false;
        doc.textStyles.basicParagraph = settings;
        reapply(doc, true, name, name);
        return true;
    }
    auto& list = listOf(doc.textStyles, paragraph);
    const auto it = std::find_if(list.begin(), list.end(), [&](const TextStyle& s) { return s.name == name; });
    if (it == list.end() || style.name.empty()) return false;
    if (style.name != name && findTextStyle(doc.textStyles, paragraph, style.name)) return false;
    TextStyle next{style.name, {}};
    if (paragraph) next.settings.takeParagraph(style.settings);
    else next.settings.takeCharacter(style.settings);
    if (*it == next) return false;
    *it = next;
    reapply(doc, paragraph, name, style.name);
    return true;
}

bool deleteTextStyle(Document& doc, bool paragraph, const std::string& name)
{
    auto& list = listOf(doc.textStyles, paragraph);
    const auto it = std::find_if(list.begin(), list.end(), [&](const TextStyle& s) { return s.name == name; });
    if (it == list.end()) return false;
    list.erase(it);
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.text) continue;
        TextContent t = *l.text;
        if (!paragraph) t.restyle([&](CharStyle& c) {
            if (c.charStyle == name) c.charStyle.clear();
        });
        else if (t.paraStyle == name) t.paraStyle.clear();
        if (!(t == *l.text)) l.text = std::make_shared<const TextContent>(std::move(t));
    }
    return true;
}

std::string duplicateTextStyle(Document& doc, bool paragraph, const std::string& name, const std::string& copyName)
{
    auto& list = listOf(doc.textStyles, paragraph);
    TextStyle copy;
    auto at = list.begin();
    if (name.empty() && paragraph) {
        copy.settings.takeParagraph(doc.textStyles.basicParagraph);
    } else {
        const auto it = std::find_if(list.begin(), list.end(), [&](const TextStyle& s) { return s.name == name; });
        if (it == list.end()) return {};
        copy.settings = it->settings;
        at = it + 1;
    }
    copy.name = findTextStyle(doc.textStyles, paragraph, copyName) ? nextTextStyleName(doc.textStyles, paragraph, copyName) : copyName;
    const std::string made = copy.name;
    list.insert(at, std::move(copy));
    return made;
}

std::vector<uint8_t> encodeTextStyles(const TextStyles& styles)
{
    std::vector<uint8_t> o;
    const auto put32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) o.push_back(static_cast<uint8_t>(v >> (8 * i)));
    };
    const auto putBytes = [&](const std::vector<uint8_t>& b) {
        put32(static_cast<uint32_t>(b.size()));
        o.insert(o.end(), b.begin(), b.end());
    };
    put32(1); // version
    for (const auto* list : {&styles.character, &styles.paragraph}) {
        put32(static_cast<uint32_t>(list->size()));
        for (const TextStyle& s : *list) {
            put32(static_cast<uint32_t>(s.name.size()));
            o.insert(o.end(), s.name.begin(), s.name.end());
            putBytes(encodeText(s.settings));
        }
    }
    putBytes(encodeText(styles.basicParagraph));
    return o;
}

std::optional<TextStyles> decodeTextStyles(const uint8_t* p, size_t size)
{
    const uint8_t* end = p + size;
    bool ok = p != nullptr;
    const auto u32 = [&]() -> uint32_t {
        if (!ok || end - p < 4) {
            ok = false;
            return 0;
        }
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
        p += 4;
        return v;
    };
    const auto bytes = [&](uint32_t n) -> const uint8_t* {
        if (!ok || static_cast<size_t>(end - p) < n) {
            ok = false;
            return nullptr;
        }
        const uint8_t* b = p;
        p += n;
        return b;
    };
    const auto text = [&]() -> std::optional<TextContent> {
        const uint32_t n = u32();
        const uint8_t* b = bytes(n);
        return b ? decodeText(b, n) : std::nullopt;
    };
    if (u32() != 1) return std::nullopt;
    TextStyles styles;
    for (auto* list : {&styles.character, &styles.paragraph}) {
        const uint32_t n = u32();
        if (!ok || n > size) return std::nullopt;
        for (uint32_t k = 0; k < n; ++k) {
            const uint32_t len = u32();
            const uint8_t* name = bytes(len);
            const auto settings = text();
            if (!name || !settings) return std::nullopt;
            list->push_back({std::string(reinterpret_cast<const char*>(name), len), *settings});
        }
    }
    const auto basic = text();
    if (!basic || !ok) return std::nullopt;
    styles.basicParagraph = *basic;
    return styles;
}

} // namespace img

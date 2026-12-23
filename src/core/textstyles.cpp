#include "textstyles.h"

#include "document.h"

#include <algorithm>
#include <cstring>
#include <iterator>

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

// Le paragraphe prend le nom du style et ses réglages (style de base : le nom vide)
void applySheet(const TextStyles& styles, ParaStyle& p, const std::string& name)
{
    const TextStyle* s = findTextStyle(styles, true, name);
    if (s) ParaPatch::all(s->settings.firstPara()).apply(p);
    else if (name.empty()) ParaPatch::all(styles.basicParagraph.firstPara()).apply(p);
    p.paraStyle = name;
}

// Les calques qui utilisent le style name reprennent ses réglages (et son nouveau nom)
void reapply(Document& doc, bool paragraph, const std::string& oldName, const std::string& newName)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.text) continue;
        if (paragraph) {
            TextContent t = *l.text;
            t.restyleParagraphs([&](ParaStyle& p) {
                if (p.paraStyle == oldName) applySheet(doc.textStyles, p, newName);
            });
            if (t != *l.text) l.text = std::make_shared<const TextContent>(std::move(t));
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
    if (paragraph) return withParagraphStyle(styles, t, name, 0, t.text.size());
    TextContent out = t;
    const TextStyle* s = findTextStyle(styles, false, name);
    if (s) out.antialias = s->settings.antialias;
    return withCharacterStyle(styles, out, name, 0, t.text.size());
}

TextContent withParagraphStyle(const TextStyles& styles, const TextContent& t, const std::string& name, size_t from, size_t to)
{
    TextContent out = t;
    out.restyleParagraphs(from, to, [&](ParaStyle& p) { applySheet(styles, p, name); });
    return out;
}

TextContent withoutParagraphOverrides(const TextStyles& styles, const TextContent& t)
{
    TextContent out = t;
    out.restyleParagraphs([&](ParaStyle& p) {
        const std::string name = p.paraStyle;
        applySheet(styles, p, name);
    });
    return out;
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

TextStyles missingTextStyles(const TextStyles& own, const TextStyles& from)
{
    TextStyles out;
    for (const TextStyle& s : from.character)
        if (!findTextStyle(own, false, s.name)) out.character.push_back(s);
    for (const TextStyle& s : from.paragraph)
        if (!findTextStyle(own, true, s.name)) out.paragraph.push_back(s);
    return out;
}

void addMissingTextStyles(TextStyles& to, const TextStyles& from)
{
    TextStyles added = missingTextStyles(to, from);
    std::ranges::move(added.character, std::back_inserter(to.character));
    std::ranges::move(added.paragraph, std::back_inserter(to.paragraph));
}

bool textStyleOverridden(const TextStyles& styles, const TextContent& t, bool paragraph)
{
    if (paragraph) return withoutParagraphOverrides(styles, t) != t;
    const std::string& name = t.charStyle;
    if (name.empty() || !findTextStyle(styles, false, name)) return false; // Aucun : rien à remplacer
    return !(withTextStyle(styles, t, false, name) == t);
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

bool clearParagraphOverrides(Document& doc, const std::vector<int>& layers)
{
    bool changed = false;
    for (int i : layers) {
        if (i < 0 || i >= doc.layerCount() || !doc.layer(i).text) continue;
        Layer& l = doc.layer(i);
        TextContent t = withoutParagraphOverrides(doc.textStyles, *l.text);
        if (t == *l.text) continue;
        l.text = std::make_shared<const TextContent>(std::move(t));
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
        else t.restyleParagraphs([&](ParaStyle& p) {
            if (p.paraStyle == name) p.paraStyle.clear();
        });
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

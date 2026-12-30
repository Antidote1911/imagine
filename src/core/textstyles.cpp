#include "textstyles.h"

#include "document.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <set>

namespace img {

namespace {

std::vector<TextStyle>& listOf(TextStyles& s, bool paragraph) { return paragraph ? s.paragraph : s.character; }
const std::vector<TextStyle>& listOf(const TextStyles& s, bool paragraph) { return paragraph ? s.paragraph : s.character; }

// name vide en paragraphe : le style de paragraphe de base
TextStyle* styleIn(TextStyles& s, bool paragraph, const std::string& name)
{
    if (paragraph && name.empty()) return &s.basic;
    auto& list = listOf(s, paragraph);
    const auto it = std::ranges::find(list, name, &TextStyle::name);
    return it == list.end() ? nullptr : &*it;
}

// Paragraphe ou plage visés, et ce qu'on y change
struct Restyle {
    size_t from = 0, to = 0;
    bool whole = false;
    const std::string *character = nullptr, *paragraph = nullptr;
    bool clearCharacter = false, clearParagraph = false;
};

// Chaque caractère et chaque paragraphe repris d'après now, avec les remplacements qu'il avait sur old
TextContent restyled(const TextContent& t, const TextStyles& old, const TextStyles& now, const Restyle& op)
{
    TextContent out = t;
    std::vector<ParaStyle> paras = t.paraStyles();
    std::vector<std::string> before; // style d'avant, par paragraphe
    const auto [first, last] = op.whole ? std::pair<size_t, size_t>{0, paras.size() - 1} : t.paragraphsIn(op.from, op.to);
    for (size_t i = 0; i < paras.size(); ++i) {
        ParaStyle& p = paras[i];
        const bool touched = i >= first && i <= last;
        before.push_back(p.paraStyle);
        const std::string name = op.paragraph && touched ? *op.paragraph : p.paraStyle;
        ParaStyle next = resolvedParagraph(now, name);
        if (!(op.clearParagraph && touched)) paragraphOverrides(old, p).apply(next);
        next.paraStyle = name;
        p = std::move(next);
    }
    const std::vector<CharRun> runs = t.charRuns();
    std::vector<CharRun> made;
    size_t paragraph = 0;
    for (size_t i = 0; i < runs.size(); ++i) {
        const size_t end = i + 1 < runs.size() ? runs[i + 1].start : t.text.size();
        for (size_t at = runs[i].start;;) {
            // Jusqu'au bout de la plage, du paragraphe ou de la sélection
            size_t stop = std::min(end, t.text.find('\n', at) == std::string::npos ? end : t.text.find('\n', at) + 1);
            for (const size_t cut : {op.from, op.to})
                if (!op.whole && cut > at && cut < stop) stop = cut;
            const bool inside = op.whole || (op.from < op.to && at >= op.from && stop <= op.to);
            const CharStyle& c = runs[i].style;
            const std::string name = op.character && inside ? *op.character : c.charStyle;
            CharStyle next = resolvedCharacter(now, paras[paragraph].paraStyle, name);
            if (!(op.clearCharacter && inside)) characterOverrides(old, c, before[paragraph]).apply(next);
            next.charStyle = name;
            made.push_back({at, std::move(next)});
            if (stop > at && t.text[stop - 1] == '\n' && paragraph + 1 < paras.size()) ++paragraph;
            at = stop;
            if (at >= end) break;
        }
    }
    out.setParaStyles(std::move(paras));
    out.setCharRuns(std::move(made));
    return out;
}

// Les textes du document suivent ses nouveaux styles
void setStyles(Document& doc, TextStyles now)
{
    const TextStyles before = std::exchange(doc.textStyles, std::move(now));
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.text) continue;
        TextContent t = followingTextStyles(*l.text, before, doc.textStyles);
        if (t != *l.text) l.text = std::make_shared<const TextContent>(std::move(t));
    }
}

bool changeLayers(Document& doc, const std::vector<int>& layers, const std::function<TextContent(const TextContent&)>& f)
{
    bool changed = false;
    for (int i : layers) {
        if (i < 0 || i >= doc.layerCount() || !doc.layer(i).text) continue;
        Layer& l = doc.layer(i);
        TextContent t = f(*l.text);
        if (t == *l.text) continue;
        l.text = std::make_shared<const TextContent>(std::move(t));
        changed = true;
    }
    return changed;
}

} // namespace

const TextStyle* findTextStyle(const TextStyles& styles, bool paragraph, const std::string& name)
{
    for (const TextStyle& s : listOf(styles, paragraph))
        if (s.name == name) return &s;
    return nullptr;
}

ParaStyle resolvedParagraph(const TextStyles& styles, const std::string& paragraph)
{
    ParaStyle p;
    styles.basic.paras.apply(p);
    if (const TextStyle* s = paragraph.empty() ? nullptr : findTextStyle(styles, true, paragraph)) {
        s->paras.apply(p);
        p.paraStyle = paragraph;
    }
    return p;
}

CharStyle resolvedCharacter(const TextStyles& styles, const std::string& paragraph, const std::string& character)
{
    CharStyle c;
    styles.basic.chars.apply(c);
    if (const TextStyle* s = paragraph.empty() ? nullptr : findTextStyle(styles, true, paragraph)) s->chars.apply(c);
    if (const TextStyle* s = character.empty() ? nullptr : findTextStyle(styles, false, character)) {
        s->chars.apply(c);
        c.charStyle = character;
    }
    return c;
}

namespace {

// Ce qu'un style prend du texte choisi : une variante de glyphe ne vaut que pour son caractère
CharPatch styleOverrides(const TextStyles& styles, CharStyle c, const std::string& paragraph)
{
    c.alternate.reset();
    return characterOverrides(styles, c, paragraph);
}

} // namespace

CharPatch characterOverrides(const TextStyles& styles, const CharStyle& c, const std::string& paragraph)
{
    CharStyle base = resolvedCharacter(styles, paragraph, c.charStyle);
    base.charStyle = c.charStyle;
    CharPatch p = CharPatch::between(base, c);
    // Sans nom, le style de police est Regular
    const auto plain = [](const std::string& style) { return style.empty() || style == "Regular"; };
    if (plain(base.style) && plain(c.style)) p.fields &= ~CharPatch::FontStyle;
    return p;
}

ParaPatch paragraphOverrides(const TextStyles& styles, const ParaStyle& p)
{
    ParaStyle base = resolvedParagraph(styles, p.paraStyle);
    base.paraStyle = p.paraStyle;
    return ParaPatch::between(base, p);
}

TextContent withTextStyle(const TextStyles& styles, const TextContent& t, bool paragraph, const std::string& name, size_t from, size_t to, bool clear)
{
    Restyle op{.from = std::min(from, t.text.size()), .to = std::min(to, t.text.size()), .whole = t.text.empty()};
    (paragraph ? op.paragraph : op.character) = &name;
    op.clearCharacter = clear;
    op.clearParagraph = clear && paragraph;
    return restyled(t, styles, styles, op);
}

TextContent withTextStyle(const TextStyles& styles, const TextContent& t, bool paragraph, const std::string& name, bool clear)
{
    return withTextStyle(styles, t, paragraph, name, 0, t.text.size(), clear);
}

TextContent withoutTextOverrides(const TextStyles& styles, const TextContent& t, bool paragraph, size_t from, size_t to)
{
    return restyled(t, styles, styles, {.from = std::min(from, t.text.size()), .to = std::min(to, t.text.size()), .whole = t.text.empty(),
                                        .clearCharacter = true, .clearParagraph = paragraph});
}

TextContent withoutTextOverrides(const TextStyles& styles, const TextContent& t, bool paragraph)
{
    return withoutTextOverrides(styles, t, paragraph, 0, t.text.size());
}

TextContent followingTextStyles(const TextContent& t, const TextStyles& before, const TextStyles& now)
{
    // Un nom changé à sa place est un style renommé ; un nom disparu, un style supprimé
    TextStyles old = before;
    TextContent out = t;
    for (const bool paragraph : {false, true}) {
        auto& was = listOf(old, paragraph);
        const auto& is = listOf(now, paragraph);
        for (size_t i = 0; i < was.size(); ++i) {
            const std::string name = was[i].name;
            if (findTextStyle(now, paragraph, name)) continue;
            const std::string next = was.size() == is.size() ? is[i].name : std::string();
            if (!next.empty()) was[i].name = next;
            if (paragraph) out.restyleParagraphs([&](ParaStyle& p) { if (p.paraStyle == name) p.paraStyle = next; });
            else out.restyle([&](CharStyle& c) { if (c.charStyle == name) c.charStyle = next; });
        }
    }
    return restyled(out, old, now, {});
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

TextStyles usedTextStyles(const TextStyles& styles, std::span<const Layer> layers)
{
    std::set<std::string> character, paragraph;
    for (const Layer& l : layers) {
        if (!l.text) continue;
        for (const CharRun& r : l.text->charRuns()) character.insert(r.style.charStyle);
        for (const ParaStyle& p : l.text->paraStyles()) paragraph.insert(p.paraStyle);
    }
    TextStyles out = styles;
    std::erase_if(out.character, [&](const TextStyle& s) { return !character.contains(s.name); });
    std::erase_if(out.paragraph, [&](const TextStyle& s) { return !paragraph.contains(s.name); });
    return out;
}

bool textStyleOverridden(const TextStyles& styles, const TextContent& t, bool paragraph)
{
    const std::vector<ParaStyle> paras = t.paraStyles();
    if (paragraph) return std::ranges::any_of(paras, [&](const ParaStyle& p) { return paragraphOverrides(styles, p).fields != 0; });
    // Une suite de caractères peut couvrir des paragraphes de styles différents : chacun compare la sienne (PhotoCraft #31484)
    const std::vector<CharRun> runs = t.charRuns();
    for (size_t i = 0; i < runs.size(); ++i) {
        const size_t end = i + 1 < runs.size() ? runs[i + 1].start : t.text.size();
        const size_t last = t.paragraphAt(end > runs[i].start ? end - 1 : runs[i].start);
        for (size_t p = t.paragraphAt(runs[i].start); p <= last; ++p)
            if (!characterOverrides(styles, runs[i].style, paras[p].paraStyle).empty()) return true;
    }
    return false;
}

std::optional<std::string> textStyleOf(const TextContent& t, bool paragraph)
{
    const std::string& name = paragraph ? t.paraStyle : t.charStyle;
    const bool one = paragraph ? std::ranges::all_of(t.paras, [&](const ParaStyle& p) { return p.paraStyle == name; })
                               : std::ranges::all_of(t.runs, [&](const CharRun& r) { return r.style.charStyle == name; });
    return one ? std::optional(name) : std::nullopt;
}

std::string nextTextStyleName(const TextStyles& styles, bool paragraph, const std::string& base)
{
    for (int n = 1;; ++n) {
        const std::string name = base + " " + std::to_string(n);
        if (!findTextStyle(styles, paragraph, name)) return name;
    }
}

bool createTextStyle(Document& doc, bool paragraph, const std::string& name, const std::optional<TextContent>& from)
{
    if (name.empty() || findTextStyle(doc.textStyles, paragraph, name)) return false;
    TextStyle s{name, {}, {}};
    if (from) {
        CharStyle c = from->firstStyle();
        ParaStyle p = from->firstPara();
        const std::string under = paragraph ? std::string() : p.paraStyle;
        c.charStyle.clear();
        p.paraStyle.clear();
        s.chars.add(styleOverrides(doc.textStyles, c, under));
        if (paragraph) s.paras.add(paragraphOverrides(doc.textStyles, p));
    }
    listOf(doc.textStyles, paragraph).push_back(std::move(s));
    return true;
}

bool applyTextStyle(Document& doc, bool paragraph, const std::string& name, const std::vector<int>& layers, bool clear)
{
    return changeLayers(doc, layers, [&](const TextContent& t) { return withTextStyle(doc.textStyles, t, paragraph, name, clear); });
}

bool clearTextOverrides(Document& doc, bool paragraph, const std::vector<int>& layers)
{
    return changeLayers(doc, layers, [&](const TextContent& t) { return withoutTextOverrides(doc.textStyles, t, paragraph); });
}

bool redefineTextStyle(Document& doc, bool paragraph, const std::string& name, const TextContent& from)
{
    TextStyles now = doc.textStyles;
    TextStyle* s = styleIn(now, paragraph, name);
    if (!s) return false;
    CharStyle c = from.firstStyle();
    ParaStyle p = from.firstPara();
    if (paragraph) {
        // Les réglages du style de caractère n'entrent pas dans celui du paragraphe
        CharPatch over = styleOverrides(doc.textStyles, c, name);
        if (const TextStyle* own = findTextStyle(doc.textStyles, false, c.charStyle)) over.remove(own->chars);
        s->chars.add(over);
        p.paraStyle = name;
        s->paras.add(paragraphOverrides(doc.textStyles, p));
    } else {
        c.charStyle = name;
        CharPatch over = styleOverrides(doc.textStyles, c, p.paraStyle);
        // Un texte aux caractères tous pareils donne aussi au style ses réglages de base, même ceux qu'il tient du paragraphe
        // (PhotoCraft #27586) ; un style qui ne change rien n'en prend aucun
        const auto runs = from.charRuns();
        if (!over.empty() && std::ranges::all_of(runs, [&](const CharRun& r) { return r.style == runs.front().style; })) {
            CharPatch stated;
            stated.fields = CharPatch::Family | CharPatch::FontStyle | CharPatch::Size | CharPatch::Leading | CharPatch::Kern | CharPatch::Tracking | CharPatch::Color;
            stated.value = c;
            s->chars.add(stated);
        }
        s->chars.add(over);
    }
    if (now == doc.textStyles) return false;
    setStyles(doc, std::move(now));
    return true;
}

bool setTextStyle(Document& doc, bool paragraph, const std::string& name, const TextStyle& style)
{
    TextStyles now = doc.textStyles;
    TextStyle* s = styleIn(now, paragraph, name);
    if (!s) return false;
    const bool basic = s == &now.basic; // il garde son nom
    if (!basic && (style.name.empty() || (style.name != name && findTextStyle(now, paragraph, style.name)))) return false;
    *s = style;
    if (basic) s->name.clear();
    if (!paragraph) s->paras = {};
    if (now == doc.textStyles) return false;
    setStyles(doc, std::move(now));
    return true;
}

bool deleteTextStyle(Document& doc, bool paragraph, const std::string& name)
{
    TextStyles now = doc.textStyles;
    if (!std::erase_if(listOf(now, paragraph), [&](const TextStyle& s) { return s.name == name; })) return false;
    setStyles(doc, std::move(now));
    return true;
}

std::string duplicateTextStyle(Document& doc, bool paragraph, const std::string& name, const std::string& copyName, const std::string& suffix)
{
    auto& list = listOf(doc.textStyles, paragraph);
    TextStyle copy;
    auto at = list.end();
    if (name.empty() && paragraph) {
        copy = doc.textStyles.basic;
    } else {
        const auto it = std::find_if(list.begin(), list.end(), [&](const TextStyle& s) { return s.name == name; });
        if (it == list.end()) return {};
        copy = *it;
        if (!paragraph) at = it + 1;
    }
    copy.name = copyName;
    if (paragraph) {
        int n = 0;
        do copy.name += suffix + std::to_string(++n);
        while (findTextStyle(doc.textStyles, paragraph, copy.name));
    } else if (findTextStyle(doc.textStyles, paragraph, copyName)) {
        copy.name = nextTextStyleName(doc.textStyles, paragraph, copyName);
    }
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
    const auto putStyle = [&](const TextStyle& s) {
        for (const uint32_t v : {s.chars.fields, uint32_t{s.chars.styles}, s.chars.openType, s.chars.stylisticSets, uint32_t{s.chars.everyAxis}, ParaPatch::stored(s.paras.fields)}) put32(v);
        put32(static_cast<uint32_t>(s.chars.axes.size()));
        for (const std::string& tag : s.chars.axes) putBytes({tag.begin(), tag.end()});
        TextContent values;
        values.firstStyle() = s.chars.value;
        values.firstPara() = s.paras.value;
        putBytes(encodeText(values));
    };
    put32(2); // version ; la première gardait des réglages complets
    for (const auto* list : {&styles.character, &styles.paragraph}) {
        put32(static_cast<uint32_t>(list->size()));
        for (const TextStyle& s : *list) {
            putBytes({s.name.begin(), s.name.end()});
            putStyle(s);
        }
    }
    putStyle(styles.basic);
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
    const uint32_t version = u32();
    if (version != 1 && version != 2) return std::nullopt;
    // Les réglages complets d'un fichier de la version 1 : tous ceux du style, et pour celui de base ce qui diffère du départ
    const auto whole = [&](TextStyle& s, bool paragraph, bool basic) {
        const auto t = text();
        if (!t) return false;
        if (basic) s.paras.add(ParaPatch::between({}, t->firstPara()));
        else if (paragraph) s.paras = ParaPatch::all(t->firstPara());
        else {
            s.chars = CharPatch::all(t->firstStyle());
            s.chars.fields &= ~CharPatch::Sheet;
            s.chars.value.charStyle.clear();
        }
        s.paras.value.paraStyle.clear();
        return true;
    };
    const auto style = [&](TextStyle& s) {
        s.chars.fields = u32() & ((2 * CharPatch::Digits - 1) | CharPatch::Tsume) & ~CharPatch::Sheet;
        s.chars.styles = static_cast<uint8_t>(u32());
        s.chars.openType = u32();
        s.chars.stylisticSets = u32();
        s.chars.everyAxis = u32() != 0;
        s.paras.fields = ParaPatch::read(u32());
        const uint32_t axes = u32();
        if (!ok || axes > size) return false;
        for (uint32_t i = 0; i < axes; ++i) {
            const uint32_t n = u32();
            const uint8_t* tag = bytes(n);
            if (!tag) return false;
            s.chars.addAxis({reinterpret_cast<const char*>(tag), n});
        }
        const auto t = text();
        if (!t) return false;
        s.chars.value = t->firstStyle();
        s.paras.value = t->firstPara();
        return true;
    };
    TextStyles styles;
    for (auto* list : {&styles.character, &styles.paragraph}) {
        const uint32_t n = u32();
        if (!ok || n > size) return std::nullopt;
        for (uint32_t k = 0; k < n; ++k) {
            const uint32_t len = u32();
            const uint8_t* name = bytes(len);
            if (!name) return std::nullopt;
            TextStyle s{std::string(reinterpret_cast<const char*>(name), len), {}, {}};
            if (!(version == 1 ? whole(s, list == &styles.paragraph, false) : style(s))) return std::nullopt;
            list->push_back(std::move(s));
        }
    }
    if (!(version == 1 ? whole(styles.basic, true, true) : style(styles.basic)) || !ok) return std::nullopt;
    return styles;
}

} // namespace img

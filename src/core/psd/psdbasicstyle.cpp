#include "psdbasicstyle.h"
#include "psd.h"

#include "psdstyle.h"

#include "../base64.h"
#include "../json.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string_view>

namespace img::psd {

namespace {

using Json = json::Value;
using Dict = std::vector<std::pair<std::string, EngineValue>>;
constexpr const char* kExact = "Imagine";

// Graisses des noms de style, comme fontOfPostScript les écrit
constexpr std::pair<std::string_view, int> kWeights[] = {{"Thin", 100}, {"ExtraLight", 200}, {"Light", 300}, {"Regular", 400}, {"Medium", 500}, {"SemiBold", 600}, {"Bold", 700}, {"ExtraBold", 800}, {"Black", 900}};
constexpr std::string_view kDigits[] = {"AsTyped", "Western", "Contextual", "Devanagari", "Bengali", "Gurmukhi", "Gujarati", "Odia", "Tamil", "Telugu", "Kannada", "Malayalam", "ArabicIndic", "Persian"};
constexpr std::string_view kKernings[] = {"Metrics", "Optical", "Off"};
constexpr std::string_view kDirections[] = {"Auto", "Ltr", "Rtl"};
constexpr std::pair<std::string_view, uint32_t> kFeatures[] = {
    {"calt", CharStyle::Calt}, {"swsh", CharStyle::Swsh}, {"onum", CharStyle::Onum}, {"salt", CharStyle::Salt}, {"titl", CharStyle::Titl}, {"ornm", CharStyle::Ornm}, {"ordn", CharStyle::Ordn},
    {"frac", CharStyle::Frac}, {"lnum", CharStyle::Lnum}, {"pnum", CharStyle::Pnum}, {"tnum", CharStyle::Tnum}, {"jalt", CharStyle::Jalt}, {"hkna", CharStyle::Hkna}, {"ital", CharStyle::Ital},
    {"jp78", CharStyle::Jp78}, {"expt", CharStyle::Expt}, {"trad", CharStyle::Trad}};

constexpr std::pair<std::string_view, uint8_t> kButtons[] = {{"faux_bold", CharStyle::FauxBold}, {"faux_italic", CharStyle::FauxItalic}, {"underline", CharStyle::Underline}, {"strikethrough", CharStyle::Strikethrough}};
constexpr std::pair<std::string_view, uint32_t> kOpenType[] = {{"ligatures", CharStyle::Liga}, {"discretionary_ligatures", CharStyle::Dlig}, {"rotate_roman", CharStyle::RotateRoman}};

struct CountKey {
    const char* name;
    uint32_t field;
    int ParaStyle::Hyphenation::*value;
};
constexpr CountKey kCounts[] = {{"hyphenate_word_size", ParaPatch::HyphenWordSize, &ParaStyle::Hyphenation::wordSize},
                                {"hyphenate_after_first", ParaPatch::HyphenAfterFirst, &ParaStyle::Hyphenation::afterFirst},
                                {"hyphenate_before_last", ParaPatch::HyphenBeforeLast, &ParaStyle::Hyphenation::beforeLast},
                                {"hyphenate_limit", ParaPatch::HyphenLimit, &ParaStyle::Hyphenation::limit}};
struct LengthKey {
    const char* name;
    uint32_t field;
    float ParaStyle::*value;
};
constexpr LengthKey kLengths[] = {{"first_line_indent_pt", ParaPatch::IndentFirst, &ParaStyle::indentFirst}, {"start_indent_pt", ParaPatch::IndentLeft, &ParaStyle::indentLeft},
                                  {"end_indent_pt", ParaPatch::IndentRight, &ParaStyle::indentRight},       {"space_before_pt", ParaPatch::SpaceBefore, &ParaStyle::spaceBefore},
                                  {"space_after_pt", ParaPatch::SpaceAfter, &ParaStyle::spaceAfter}};
struct RangeKey {
    const char* name;
    ParaStyle::Spacing::Range ParaStyle::Spacing::*range;
};
constexpr RangeKey kRanges[] = {{"word_spacing", &ParaStyle::Spacing::word}, {"letter_spacing", &ParaStyle::Spacing::letter}, {"glyph_scaling", &ParaStyle::Spacing::glyph}};

std::string feature(std::string_view tag, bool on) { return "{\"tag\":\"" + std::string(tag) + "\",\"value\":" + (on ? "1}" : "0}"); }

std::string_view alignName(const ParaStyle& p)
{
    using J = ParaStyle::Justify;
    switch (p.justify) {
    case J::LastLeft: return "JustifyLeft";
    case J::LastCenter: return "JustifyCenter";
    case J::LastRight: return "JustifyRight";
    case J::All: return "JustifyAll";
    case J::None: break;
    }
    return p.align == ParaStyle::Align::Center ? "Center" : p.align == ParaStyle::Align::Right ? "Right" : "Left";
}

template <size_t N>
std::optional<size_t> indexOf(const std::string_view (&names)[N], const Json& v)
{
    const auto it = v.isString() ? std::ranges::find(names, std::string_view(v.toString())) : std::end(names);
    return it == std::end(names) ? std::nullopt : std::optional(static_cast<size_t>(it - std::begin(names)));
}

} // namespace

std::optional<EngineValue> basicParagraphEntry(const TextStyle& basic, double dpi)
{
    const CharPatch& c = basic.chars;
    const ParaPatch& p = basic.paras;
    if (c.empty() && !p.fields) return std::nullopt;
    const double points = dpi > 0 ? 72 / dpi : 1; // un corps est en pixels du document
    Dict chars, paras;
    const auto put = [](Dict& to, std::string_view name, const Json& v) { to.emplace_back(std::string(name), EngineValue::string(v.dump())); };
    const auto number = [](double v) { return Json(double{static_cast<float>(v)}); };
    const CharStyle& s = c.value;
    if (c.fields & CharPatch::Family) put(chars, "font_family", s.family);
    if (c.fields & CharPatch::FontStyle) {
        const std::string style = fontOfPostScript("X-" + s.style).second;
        const std::string_view first = std::string_view(style).substr(0, style.find(' '));
        int weight = 400;
        for (const auto& [name, w] : kWeights)
            if (first == name) weight = w;
        put(chars, "font_style", s.style);
        put(chars, "weight", weight);
        put(chars, "italic", style.ends_with("Italic"));
    }
    if (c.fields & CharPatch::Size) put(chars, "size_pt", number(s.size * points));
    if (c.fields & CharPatch::Color) {
        const auto* inks = s.exactInks();
        std::vector<Json> list;
        for (size_t i = 0; i < 4; ++i) list.push_back(double{inks ? (*inks)[i] : i < 3 ? s.color[i] : 0.f});
        put(chars, "color", Json::object({{"mode", inks ? "Cmyk" : "Rgb"}, {"c", Json::array(std::move(list))}, {"alpha", 1}}));
    }
    if (c.fields & CharPatch::Leading) put(chars, "leading_pt", s.leading > 0 ? number(s.leading * points) : Json());
    if (c.fields & CharPatch::Tracking) put(chars, "tracking", s.tracking);
    if (c.fields & CharPatch::Tsume) put(chars, "tsume", number(s.tsume));
    if (c.fields & CharPatch::Kern) {
        put(chars, "kerning", std::string(kKernings[static_cast<size_t>(s.kerning)]));
        put(chars, "kern", s.kern);
    }
    if (c.fields & CharPatch::HScale) put(chars, "horizontal_scale", number(s.hscale / 100.0));
    if (c.fields & CharPatch::VScale) put(chars, "vertical_scale", number(s.vscale / 100.0));
    if (c.fields & CharPatch::Shift) put(chars, "baseline_shift_pt", number(s.baselineShift * points));
    if (c.fields & CharPatch::Language) put(chars, "language", s.language.empty() ? Json() : Json(s.language));
    if (c.fields & CharPatch::Digits) put(chars, "digits", std::string(kDigits[static_cast<size_t>(s.digits)]));
    for (const auto& [name, bit] : kButtons)
        if (c.styles & bit) put(chars, name, (s.styles & bit) != 0);
    if (c.styles & (CharStyle::AllCaps | CharStyle::SmallCaps)) put(chars, "caps", s.has(CharStyle::AllCaps) ? "AllCaps" : s.has(CharStyle::SmallCaps) ? "SmallCaps" : "Normal");
    if (c.styles & (CharStyle::Superscript | CharStyle::Subscript)) put(chars, "baseline", s.has(CharStyle::Superscript) ? "Superscript" : s.has(CharStyle::Subscript) ? "Subscript" : "Normal");
    for (const auto& [name, bit] : kOpenType)
        if (c.openType & bit) put(chars, name, (s.openType & bit) != 0);
    // Les autres fonctions n'ont qu'un réglage pour toutes : celles qui s'écartent du départ
    if ((c.openType & ~uint32_t(CharStyle::Liga | CharStyle::Dlig | CharStyle::RotateRoman)) || c.stylisticSets) {
        std::string all;
        const auto add = [&all](const std::string& f) { all += (all.empty() ? "" : ",") + f; };
        for (const auto& [tag, bit] : kFeatures)
            if ((c.openType & bit) && ((s.openType & bit) != 0) != (bit == CharStyle::Calt)) add(feature(tag, bit != CharStyle::Calt));
        for (int n = 1; n <= 20; ++n)
            if (c.stylisticSets & s.stylisticSets & (1u << (n - 1))) add(feature((n < 10 ? "ss0" : "ss") + std::to_string(n), true));
        chars.emplace_back("features", EngineValue::string("[" + all + "]"));
    }
    if (c.everyAxis || !c.axes.empty()) {
        std::vector<Json> list;
        for (const FontVariation& v : s.variations) list.push_back(Json::object({{"axis", v.axis}, {"value", double{v.value}}}));
        put(chars, "variations", Json::array(std::move(list)));
    }

    const ParaStyle& a = p.value;
    if (p.fields & ParaPatch::Alignment) put(paras, "align", std::string(alignName(a)));
    for (const LengthKey& k : kLengths)
        if (p.fields & k.field) put(paras, k.name, number(a.*k.value * points));
    if (p.fields & ParaPatch::AutoLeading) put(paras, "auto_leading", number(a.autoLeading / 100.0));
    if (p.fields & ParaPatch::Direction) put(paras, "direction", std::string(kDirections[static_cast<size_t>(a.direction)]));
    if (p.fields & ParaPatch::Hyphenate) put(paras, "hyphenate", a.hyphenate);
    if (p.fields & ParaPatch::Hanging) put(paras, "hanging_punctuation", a.hangingPunctuation);
    for (const CountKey& k : kCounts)
        if (p.fields & k.field) put(paras, k.name, a.hyphenation.*k.value);
    if (p.fields & ParaPatch::HyphenZone) put(paras, "hyphenation_zone", number(a.hyphenation.zone));
    if (p.fields & ParaPatch::HyphenCapitalized) put(paras, "hyphenate_capitalized", a.hyphenation.capitalized);
    if (p.fields & ParaPatch::Spacings)
        for (const RangeKey& k : kRanges) {
            const auto& r = a.spacing.*k.range;
            put(paras, k.name, Json::object({{"minimum", number(r.least)}, {"desired", number(r.ideal)}, {"maximum", number(r.most)}}));
        }
    TextStyles exact;
    exact.basic = basic;
    return EngineValue::dict({{"Paragraph", EngineValue::dict(std::move(paras))},
                              {"Character", EngineValue::dict(std::move(chars))},
                              {kExact, EngineValue::string(base64Encode(encodeTextStyles(exact)))}});
}

TextStyle readBasicParagraph(const EngineValue& entry, double dpi, const CmykSpace* cmyk)
{
    if (const EngineValue* e = entry.get(kExact); e && e->str() && e->str()->size() < 1'000'000)
        if (const auto bytes = base64Decode(*e->str()))
            if (auto styles = decodeTextStyles(bytes->data(), bytes->size())) return std::move(styles->basic);

    const double pixels = dpi > 0 ? dpi / 72 : 1;
    const auto each = [&entry](const char* set, const auto& take) {
        const EngineValue* d = entry.get(set);
        if (!d || !d->isDict()) return;
        for (const auto& [name, text] : d->items)
            if (const std::string* t = text.str(); t && t->size() < 65536)
                if (const auto v = json::parse(*t)) take(std::string_view(name), *v);
    };
    const auto number = [](const Json* v, double limit = 1e6) -> std::optional<float> {
        return v && v->isNumber() && std::abs(v->toNumber()) <= limit ? std::optional(static_cast<float>(v->toNumber())) : std::nullopt;
    };
    TextStyle out;
    CharPatch c;
    CharStyle& s = c.value;
    std::string family, style;
    int weight = 400;
    bool italic = false;
    each("Character", [&](std::string_view name, const Json& v) {
        const auto n = number(&v);
        if (name == "font_family" && v.isString()) s.family = v.toString(), c.fields |= CharPatch::Family;
        else if (name == "font_style" && v.isString()) style = v.toString(), c.fields |= style.empty() ? 0u : CharPatch::FontStyle;
        else if (name == "weight" && n) weight = static_cast<int>(*n), c.fields |= CharPatch::FontStyle;
        else if (name == "italic" && v.isBool()) italic = v.toBool(), c.fields |= CharPatch::FontStyle;
        else if (name == "postscript_name" && v.isString()) family = v.toString();
        else if (name == "size_pt" && n && *n > 0) s.size = std::max(static_cast<float>(*n * pixels), 0.01f), c.fields |= CharPatch::Size;
        else if (name == "leading_pt" && (v.isNull() || (n && *n >= 0))) s.leading = n ? static_cast<float>(*n * pixels) : 0, c.fields |= CharPatch::Leading;
        else if (name == "tracking" && n) s.tracking = static_cast<int>(std::lround(*n)), c.fields |= CharPatch::Tracking;
        else if (name == "tsume" && n) s.tsume = std::clamp(static_cast<float>(*n), 0.f, 1.f), c.fields |= CharPatch::Tsume;
        else if (name == "kern" && n) s.kern = static_cast<int>(std::lround(*n)), c.fields |= CharPatch::Kern;
        else if (name == "horizontal_scale" && n) s.hscale = *n * 100, c.fields |= CharPatch::HScale;
        else if (name == "vertical_scale" && n) s.vscale = *n * 100, c.fields |= CharPatch::VScale;
        else if (name == "baseline_shift_pt" && n) s.baselineShift = static_cast<float>(*n * pixels), c.fields |= CharPatch::Shift;
        else if (name == "language" && (v.isNull() || v.isString())) s.language = v.toString(), c.fields |= CharPatch::Language;
        else if (name == "kerning") {
            if (const auto k = indexOf(kKernings, v)) s.kerning = static_cast<CharStyle::Kerning>(*k), c.fields |= CharPatch::Kern;
        } else if (name == "digits") {
            if (const auto k = indexOf(kDigits, v)) s.digits = static_cast<CharStyle::Digits>(*k), c.fields |= CharPatch::Digits;
        } else if (name == "color") {
            const Json *mode = v.find("mode"), *list = v.find("c");
            if (!mode || !mode->isString() || !list || !list->isArray() || list->items().size() != 4) return;
            std::array<float, 4> k{};
            for (size_t i = 0; i < 4; ++i) {
                const auto part = number(&list->items()[i], 1000);
                if (!part) return;
                k[i] = *part;
            }
            if (mode->toString() == "Rgb") s.color = {k[0], k[1], k[2]};
            else if (mode->toString() == "Grayscale") s.color = {k[0], k[0], k[0]};
            else if (mode->toString() == "Cmyk") {
                const auto rgb = colorFromDesc(
                    Descriptor("CMYC").with("Cyn ", Value::dbl(k[0] * 100)).with("Mgnt", Value::dbl(k[1] * 100)).with("Ylw ", Value::dbl(k[2] * 100)).with("Blck", Value::dbl(k[3] * 100)), cmyk);
                if (!rgb) return;
                for (size_t i = 0; i < 3; ++i) s.color[i] = fromPsdComponent((*rgb)[i]);
                s.setInks(k);
            } else return;
            c.fields |= CharPatch::Color;
        } else if (name == "caps" || name == "baseline") {
            const bool caps = name == "caps";
            const int on = v.isString() ? v.toString() == (caps ? "AllCaps" : "Superscript") ? 1 : v.toString() == (caps ? "SmallCaps" : "Subscript") ? 2 : v.toString() == "Normal" ? 0 : -1 : -1;
            if (on < 0) return;
            const uint8_t first = caps ? CharStyle::AllCaps : CharStyle::Superscript, second = caps ? CharStyle::SmallCaps : CharStyle::Subscript;
            c.styles |= first | second;
            s.styles |= on == 1 ? first : on == 2 ? second : 0;
        } else if (name == "features" && v.isArray()) {
            for (const auto& [tag, bit] : kFeatures) c.openType |= bit;
            c.stylisticSets = (1u << 20) - 1;
            for (const Json& f : v.items()) {
                const Json *tag = f.find("tag"), *value = f.find("value");
                if (!tag || !tag->isString() || !value || !value->isNumber()) continue;
                const std::string& t = tag->toString();
                const bool on = value->toNumber() != 0;
                for (const auto& [known, bit] : kFeatures)
                    if (t == known) s.openType = on ? s.openType | bit : s.openType & ~bit;
                if (t.size() == 4 && t.starts_with("ss") && std::isdigit(static_cast<unsigned char>(t[2])) && std::isdigit(static_cast<unsigned char>(t[3])))
                    if (const int set = (t[2] - '0') * 10 + t[3] - '0'; on && set >= 1 && set <= 20) s.stylisticSets |= 1u << (set - 1);
            }
        } else if (name == "variations" && v.isArray()) {
            c.everyAxis = true;
            for (const Json& a : v.items())
                if (const Json* axis = a.find("axis"); axis && axis->isString() && axis->toString().size() == 4)
                    if (const auto at = number(a.find("value"))) s.setAxis(axis->toString(), *at);
        } else if (v.isBool()) {
            for (const auto& [known, bit] : kButtons)
                if (name == known) c.styles |= bit, s.styles |= v.toBool() ? bit : 0;
            for (const auto& [known, bit] : kOpenType)
                if (name == known) c.openType |= bit, s.openType = v.toBool() ? s.openType | bit : s.openType & ~uint32_t(bit);
        }
    });
    if (!family.empty()) { // le nom exact d'une police, sans sa famille
        const auto face = fontOfPostScript(family);
        if (!(c.fields & CharPatch::Family)) s.family = face.first, c.fields |= CharPatch::Family;
        if (!(c.fields & CharPatch::FontStyle)) style = face.second, c.fields |= CharPatch::FontStyle;
    }
    if (c.fields & CharPatch::FontStyle) {
        if (style.empty()) {
            const auto* near = std::begin(kWeights);
            for (const auto& w : kWeights)
                if (std::abs(w.second - weight) < std::abs(near->second - weight)) near = &w;
            style = std::string(near->first);
            if (italic) style = style == "Regular" ? "Italic" : style + " Italic";
        }
        s.style = style;
    }
    out.chars.add(c);

    ParaPatch p;
    ParaStyle& a = p.value;
    each("Paragraph", [&](std::string_view name, const Json& v) {
        const auto n = number(&v);
        for (const LengthKey& k : kLengths)
            if (name == k.name && n) a.*k.value = static_cast<float>(*n * pixels), p.fields |= k.field;
        for (const CountKey& k : kCounts)
            if (name == k.name && n && *n >= 0) a.hyphenation.*k.value = static_cast<int>(std::min(*n, float(ParaStyle::Hyphenation::kMost))), p.fields |= k.field;
        for (const RangeKey& k : kRanges)
            if (name == k.name) {
                const auto least = number(v.find("minimum")), ideal = number(v.find("desired")), most = number(v.find("maximum"));
                if (least && ideal && most) a.spacing.*k.range = {*least, *ideal, *most}, p.fields |= ParaPatch::Spacings;
            }
        if (name == "align" && v.isString()) {
            using J = ParaStyle::Justify;
            for (const ParaStyle::Align al : {ParaStyle::Align::Left, ParaStyle::Align::Center, ParaStyle::Align::Right})
                for (const J j : {J::None, J::LastLeft, J::LastCenter, J::LastRight, J::All}) {
                    ParaStyle test;
                    test.align = al, test.justify = j;
                    if ((j == J::None || al == ParaStyle::Align::Left) && v.toString() == alignName(test)) a.align = al, a.justify = j, p.fields |= ParaPatch::Alignment;
                }
        } else if (name == "auto_leading" && n && *n >= 0) a.autoLeading = std::min(*n * 100, ParaStyle::kMaxAutoLeading), p.fields |= ParaPatch::AutoLeading;
        else if (name == "hyphenation_zone" && n && *n >= 0) a.hyphenation.zone = *n, p.fields |= ParaPatch::HyphenZone;
        else if (name == "direction") {
            if (const auto k = indexOf(kDirections, v)) a.direction = static_cast<ParaStyle::Direction>(*k), p.fields |= ParaPatch::Direction;
        } else if (v.isBool()) {
            if (name == "hyphenate") a.hyphenate = v.toBool(), p.fields |= ParaPatch::Hyphenate;
            if (name == "hanging_punctuation") a.hangingPunctuation = v.toBool(), p.fields |= ParaPatch::Hanging;
            if (name == "hyphenate_capitalized") a.hyphenation.capitalized = v.toBool(), p.fields |= ParaPatch::HyphenCapitalized;
        }
    });
    out.paras.add(p);
    return out;
}

} // namespace img::psd

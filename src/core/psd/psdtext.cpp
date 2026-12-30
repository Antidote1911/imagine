// Calques de texte : TySh (descripteur et EngineData) et Txt2 (textes du document entier), d'après PhotoCraft
// (crates/text/src/psd). Le bloc d'origine reste tel quel tant que le texte n'a pas changé ; un simple déplacement n'en
// change que la matrice.
#include "psdmap.h"
#include "enginedata.h"
#include "psdbasicstyle.h"
#include "psdtextpath.h"

#include "../geometry.h"
#include "../textstyles.h"
#include "../translate.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace img::psd {

namespace {

using E = EngineValue;
using Matrix = std::array<double, 6>;

constexpr size_t kMaxTySh = 8 * 1024 * 1024, kMaxTxt2 = 256 * 1024 * 1024;
constexpr size_t kMaxRuns = 65536;
constexpr size_t kMaxTextIndex = 0xFFFF;

constexpr std::string_view kWarps[] = {"warpNone", "warpCustom", "warpArc", "warpArcLower", "warpArcUpper", "warpArch", "warpBulge", "warpShellLower", "warpShellUpper",
                                       "warpFlag", "warpWave", "warpFish", "warpRise", "warpFisheye", "warpInflate", "warpSqueeze", "warpTwist", "warpCylinder"};

// Fonctions OpenType qu'EngineData nomme, et celles que seul Txt2 connaît (clés numérotées)
constexpr std::pair<std::string_view, uint32_t> kEngineFeatures[] = {{"ContextualLigatures", CharStyle::Calt}, {"Swash", CharStyle::Swsh}, {"OldStyle", CharStyle::Onum},
                                                                     {"StylisticAlternates", CharStyle::Salt}, {"Titling", CharStyle::Titl}, {"Ornaments", CharStyle::Ornm},
                                                                     {"Ordinals", CharStyle::Ordn}, {"Fractions", CharStyle::Frac}};
constexpr std::pair<std::string_view, uint32_t> kTxt2Features[] = {{"20", CharStyle::Calt}, {"23", CharStyle::Frac}, {"24", CharStyle::Ordn}, {"25", CharStyle::Swsh},
                                                                    {"26", CharStyle::Titl}, {"28", CharStyle::Salt}, {"29", CharStyle::Ornm}};

Matrix multiply(const Matrix& a, const Matrix& b) // b d'abord
{
    return {a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1], a[0] * b[2] + a[2] * b[3], a[1] * b[2] + a[3] * b[3], a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5]};
}

bool safe(const Matrix& m)
{
    return std::all_of(m.begin(), m.end(), [](double v) { return std::isfinite(v) && std::abs(v) <= 2147483647.0; });
}

std::optional<Matrix> inverse(const Matrix& m)
{
    const double det = m[0] * m[3] - m[1] * m[2];
    if (!std::isfinite(det) || std::abs(det) < 1e-12) return std::nullopt;
    return Matrix{m[3] / det, -m[1] / det, -m[2] / det, m[0] / det, (m[2] * m[5] - m[3] * m[4]) / det, (m[1] * m[4] - m[0] * m[5]) / det};
}

// ---------------------------------------------------------------- enveloppe TySh

struct TySh {
    Matrix m{1, 0, 0, 1, 0, 0};
    Descriptor text{"TxLr"};
    std::optional<Descriptor> warp;
    std::array<float, 4> bounds{};
};

std::optional<TySh> parseTySh(View data)
{
    if (data.size() > kMaxTySh) return std::nullopt;
    try {
        TySh t;
        Reader r(data);
        r.u16();
        for (double& v : t.m) v = r.f64();
        if (!safe(t.m)) return std::nullopt;
        r.u16();
        t.text = readVersioned(r);
        const size_t at = r.pos();
        try {
            r.u16();
            t.warp = readVersioned(r);
            for (float& v : t.bounds) v = r.f32();
        } catch (const PsdError&) {
            r.seek(at);
        }
        return t;
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

Bytes writeTySh(const TySh& t)
{
    Writer w;
    w.u16(1);
    for (const double v : t.m) w.f64(v);
    w.u16(50);
    writeVersioned(w, t.text);
    w.u16(1);
    if (t.warp) {
        writeVersioned(w, *t.warp);
    } else {
        writeVersioned(w, Descriptor("warp")
                              .with("warpStyle", Value::enumeration("warpStyle", "warpNone"))
                              .with("warpValue", Value::dbl(0))
                              .with("warpPerspective", Value::dbl(0))
                              .with("warpPerspectiveOther", Value::dbl(0))
                              .with("warpRotate", Value::enumeration("Ornt", "Hrzn")));
    }
    for (const float v : t.bounds) w.f32(std::isfinite(v) ? v : 0);
    return std::move(w.out);
}

std::optional<E> engineOf(const TySh& t)
{
    const Value* v = t.text.get("EngineData");
    if (!v || v->type != Value::Type::Raw) return std::nullopt;
    try {
        return parseEngine(v->raw);
    } catch (const PsdError&) {
        return std::nullopt;
    }
}

std::optional<size_t> textIndex(const TySh& t)
{
    const auto v = t.text.number("TextIndex");
    return v && *v >= 0 && *v <= kMaxTextIndex ? std::optional(static_cast<size_t>(*v)) : std::nullopt;
}

std::optional<std::array<double, 4>> rectOf(const Descriptor& d, const char* key)
{
    const Descriptor* r = d.obj(key);
    if (!r) return std::nullopt;
    std::array<double, 4> b{};
    size_t i = 0;
    for (const char* side : {"Left", "Top ", "Rght", "Btom"}) {
        const auto v = r->number(side);
        if (!v || !std::isfinite(*v)) return std::nullopt;
        b[i++] = *v;
    }
    return b[2] > b[0] && b[3] > b[1] ? std::optional(b) : std::nullopt;
}

// ---------------------------------------------------------------- polices

bool endsWith(std::string_view s, std::string_view end) { return s.size() > end.size() && s.ends_with(end); }

// NotoSansCJKjp-Regular : les deux dernières lettres sont la région, « JP » dans le nom de famille.
bool notoCjkRegion(std::string_view name)
{
    return name.starts_with("Noto") && name.size() > 5 && name.substr(name.size() - 5, 3) == "CJK";
}

// « TimesNewRoman » : des mots séparés
std::string spacedName(std::string_view f)
{
    std::string spaced;
    const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
    for (size_t i = 0; i < f.size(); ++i) {
        if (i && upper(f[i]) && (lower(f[i - 1]) || (i + 1 < f.size() && lower(f[i + 1]) && upper(f[i - 1])))) spaced.push_back(' ');
        spaced.push_back(f[i]);
    }
    return spaced;
}

// « MyriadPro-BoldIt » : Myriad Pro, Bold Italic. Le fichier ne donne que le nom PostScript.
std::pair<std::string, std::string> fontFromPostScript(const std::string& name)
{
    std::string family = name, style;
    if (const size_t dash = name.rfind('-'); dash != std::string::npos) {
        family = name.substr(0, dash);
        style = name.substr(dash + 1);
    } else {
        std::string_view base = name;
        for (const std::string_view s : {"MT", "PS"})
            while (endsWith(base, s)) base.remove_suffix(s.size());
        std::string_view f = base;
        for (const std::string_view s : {"Italic", "Oblique"})
            if (endsWith(f, s)) {
                f.remove_suffix(s.size());
                break;
            }
        for (const std::string_view s : {"ExtraLight", "UltraLight", "ExtraBold", "UltraBold", "SemiBold", "DemiBold", "Hairline", "Regular", "Medium", "Normal", "Heavy", "Black",
                                         "Light", "Thin", "Bold", "Demi"})
            if (endsWith(f, s)) {
                f.remove_suffix(s.size());
                break;
            }
        // « ArialRoundedMTBold » : un style après la marque MT fait partie du nom de la famille (PhotoCraft #608)
        if (f.size() < base.size() && endsWith(f, "MT")) return {spacedName(name), "Regular"};
        if (f.size() < base.size()) {
            style = name.substr(f.size());
            family = std::string(f);
        }
    }
    std::string_view f = family;
    for (const std::string_view s : {"MT", "PS", "Std", "Pro"})
        while (endsWith(f, s)) f.remove_suffix(s.size());
    const std::string suffix = family.ends_with("Pro") ? " Pro" : family.ends_with("Std") ? " Std" : "";
    std::string_view region;
    if (notoCjkRegion(f)) {
        region = f.substr(f.size() - 2);
        f.remove_suffix(2);
    }
    std::string spaced = spacedName(f);
    const auto upper = [](char c) { return c >= 'A' && c <= 'Z'; };
    const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
    if (!region.empty()) {
        spaced.push_back(' ');
        for (char c : region) spaced.push_back(lower(c) ? static_cast<char>(c - 32) : c);
    }
    spaced += suffix;
    std::string s = style;
    for (char& c : s)
        if (upper(c)) c = static_cast<char>(c + 32);
    const auto has = [&](std::initializer_list<const char*> words) { return std::any_of(words.begin(), words.end(), [&](const char* w) { return s.find(w) != std::string::npos; }); };
    std::string weight = has({"thin", "hairline"})             ? "Thin"
                         : has({"extralight", "ultralight"})   ? "ExtraLight"
                         : has({"light"})                      ? "Light"
                         : has({"medium"})                     ? "Medium"
                         : has({"semibold", "demi"})           ? "SemiBold"
                         : has({"extrabold", "ultrabold", "heavy"}) ? "ExtraBold"
                         : has({"black"})                      ? "Black"
                         : has({"bold"})                       ? "Bold"
                                                               : "Regular";
    if (has({"italic", "oblique"}) || s.ends_with("it")) weight = weight == "Regular" ? "Italic" : weight + " Italic";
    return {spaced, weight};
}

// setPostScriptNames ; dans une fonction, pour être prêt quel que soit l'ordre des initialisations
std::function<std::string(const std::string&, const std::string&)>& installedNames()
{
    static std::function<std::string(const std::string&, const std::string&)> names;
    return names;
}

std::string postScriptName(const CharStyle& s, const std::vector<std::string>& known)
{
    const std::string style = s.style.empty() ? "Regular" : s.style;
    for (const std::string& k : known)
        if (fontFromPostScript(k) == std::pair(s.family, style)) return k;
    // L'instance droite d'une police variable, ouverte sous sa famille : « JosefinSansRoman-Bold » (PhotoCraft #11527)
    for (const std::string& k : known)
        if (fontFromPostScript(k) == std::pair(s.family + " Roman", style)) return k;
    // Photoshop cherche une police sous ce nom : celui du fichier de police, pas un nom composé (PhotoCraft #3556)
    if (installedNames())
        if (std::string name = installedNames()(s.family, s.style); !name.empty()) return name;
    std::string out;
    for (const char c : s.family.empty() ? std::string("Inter") : s.family)
        if (c != ' ') out.push_back(c);
    if (notoCjkRegion(out))
        for (size_t i = out.size() - 2; i < out.size(); ++i)
            if (out[i] >= 'A' && out[i] <= 'Z') out[i] = static_cast<char>(out[i] + 32);
    out.push_back('-');
    for (const char c : style)
        if (c != ' ') out.push_back(c);
    return out;
}

// ---------------------------------------------------------------- lecture d'EngineData

using Bases = std::array<const E*, 3>;

const E* lookup(const E* run, const Bases& bases, std::string_view key)
{
    if (run)
        if (const E* v = run->get(key)) return v;
    for (const E* b : bases)
        if (b)
            if (const E* v = b->get(key)) return v;
    return nullptr;
}

std::optional<Rgb> paintColor(const E* values, const CmykSpace* cmyk)
{
    const auto* v = values ? values->list() : nullptr;
    if (!v || v->size() > 5) return std::nullopt;
    std::vector<float> c;
    for (const E& x : *v) {
        const auto n = x.number();
        if (!n) return std::nullopt;
        c.push_back(static_cast<float>(*n));
    }
    if (c.size() == 4) return Rgb{c[1], c[2], c[3]};
    if (c.size() == 2) return Rgb{c[1], c[1], c[1]};
    if (c.size() == 5)
        return colorFromDesc(Descriptor("CMYC").with("Cyn ", Value::dbl(c[1] * 100)).with("Mgnt", Value::dbl(c[2] * 100)).with("Ylw ", Value::dbl(c[3] * 100)).with("Blck", Value::dbl(c[4] * 100)), cmyk);
    return std::nullopt;
}

struct Sheet {
    CharStyle style;
    bool autoKern = true;
    int kern = 0;
};

Sheet charSheet(const E* run, const Bases& bases, const std::vector<std::string>& fonts, const CmykSpace* cmyk)
{
    Sheet out;
    CharStyle& s = out.style;
    const auto num = [&](std::string_view key, double fallback, double limit = 1e6) {
        const E* v = lookup(run, bases, key);
        const auto n = v ? v->number() : std::nullopt;
        return static_cast<float>(n && std::abs(*n) <= limit ? *n : fallback);
    };
    const auto flag = [&](std::string_view key, bool fallback) {
        const E* v = lookup(run, bases, key);
        return (v ? v->flag() : std::nullopt).value_or(fallback);
    };
    const auto whole = [&](std::string_view key) {
        const E* v = lookup(run, bases, key);
        return (v ? v->whole() : std::nullopt).value_or(-1);
    };
    if (const int64_t f = whole("Font"); f >= 0 && static_cast<size_t>(f) < fonts.size() && !fonts[static_cast<size_t>(f)].empty())
        std::tie(s.family, s.style) = fontFromPostScript(fonts[static_cast<size_t>(f)]);
    s.size = std::max(num("FontSize", 12), 0.01f);
    if (!flag("AutoLeading", true)) s.leading = std::max(num("Leading", 0), 0.f);
    s.tracking = static_cast<int>(std::lround(num("Tracking", 0)));
    s.tsume = std::clamp(num("Tsume", 0), 0.f, 1.f); // (PhotoCraft #32330)
    s.baselineShift = num("BaselineShift", 0);
    s.hscale = num("HorizontalScale", 1) * 100;
    s.vscale = num("VerticalScale", 1) * 100;
    const auto button = [&](bool on, CharStyle::Style bit) {
        if (on) s.styles |= bit;
    };
    button(flag("FauxBold", false), CharStyle::FauxBold);
    button(flag("FauxItalic", false), CharStyle::FauxItalic);
    button(flag("Underline", false), CharStyle::Underline);
    button(flag("Strikethrough", false), CharStyle::Strikethrough);
    button(whole("FontCaps") == 1, CharStyle::SmallCaps);
    button(whole("FontCaps") == 2, CharStyle::AllCaps);
    button(whole("FontBaseline") == 1, CharStyle::Superscript);
    button(whole("FontBaseline") == 2, CharStyle::Subscript);
    s.openType = (flag("Ligatures", true) ? CharStyle::Liga : 0u) | (flag("DLigatures", false) ? CharStyle::Dlig : 0u);
    for (const auto& [key, bit] : kEngineFeatures)
        if (flag(key, bit == CharStyle::Calt)) s.openType |= bit; // les variantes contextuelles : allumées sans leur clé
    if (whole("BaselineDirection") == 2) s.openType |= CharStyle::RotateRoman; // romain tourné le long des colonnes
    out.autoKern = flag("AutoKerning", true);
    out.kern = static_cast<int>(std::lround(num("Kerning", 0, 10000)));
    if (const E* c = lookup(run, bases, "FillColor"))
        if (const auto rgb = paintColor(c->get("Values"), cmyk))
            for (size_t i = 0; i < 3; ++i) s.color[i] = std::isfinite((*rgb)[i]) ? fromPsdComponent((*rgb)[i]) : 0.f;
    if (const E* c = lookup(run, bases, "FillColor")) // les encres du fichier restent celles du texte (PhotoCraft)
        if (const E* list = c->get("Values"); list && list->list() && list->list()->size() == 5) {
            std::array<float, 4> k{};
            bool all = true;
            for (size_t i = 0; i < 4; ++i) {
                const auto n = (*list->list())[i + 1].number();
                all = all && n && std::isfinite(*n);
                if (all) k[i] = std::clamp(static_cast<float>(*n), 0.f, 1.f);
            }
            if (all) s.setInks(k);
        }
    return out;
}

// Entrée des feuilles de caractères nommées : les réglages que fixe le style, sous les noms de PhotoCraft, qui la lit et
// l'écrit aussi. Les données ne le disent pas : un nom de police tient la famille, la graisse et la pente (PhotoCraft #27571)
constexpr const char* kSetAttrs = "PhotoCraftSetAttributes";
// Une feuille de caractères qui ne porte que les formats de caractères d'un style de paragraphe, désignée par la feuille de
// celui-ci : elle n'est pas un style de caractère du document (PhotoCraft #31481)
constexpr const char* kParagraphSheet = "PhotoCraftParagraphStyleSheet";
// Les réglages de paragraphe sous les mêmes noms
constexpr std::pair<std::string_view, uint32_t> kParaAttrs[] = {
    {"align", ParaPatch::Alignment}, {"first_line_indent_pt", ParaPatch::IndentFirst}, {"start_indent_pt", ParaPatch::IndentLeft}, {"end_indent_pt", ParaPatch::IndentRight},
    {"space_before_pt", ParaPatch::SpaceBefore}, {"space_after_pt", ParaPatch::SpaceAfter}, {"auto_leading", ParaPatch::AutoLeading}, {"hyphenate", ParaPatch::Hyphenate},
    {"hanging_punctuation", ParaPatch::Hanging}, {"hyphenate_word_size", ParaPatch::HyphenWordSize}, {"hyphenate_after_first", ParaPatch::HyphenAfterFirst},
    {"hyphenate_before_last", ParaPatch::HyphenBeforeLast}, {"hyphenate_limit", ParaPatch::HyphenLimit}, {"hyphenation_zone", ParaPatch::HyphenZone},
    {"hyphenate_capitalized", ParaPatch::HyphenCapitalized}, {"word_spacing", ParaPatch::Spacings}, {"letter_spacing", ParaPatch::Spacings}, {"glyph_scaling", ParaPatch::Spacings}};

// Ce que fixe une feuille qui le nomme ; rien pour celle d'une autre application ou d'une version antérieure
std::optional<CharPatch> namedAttrs(const E* sheet, const std::vector<std::string>& fonts, const CmykSpace* cmyk)
{
    const E* named = sheet ? sheet->get(kSetAttrs) : nullptr;
    const E* data = sheet ? sheet->get("StyleSheetData") : nullptr;
    if (!named || !named->list() || !data) return std::nullopt;
    const Sheet read = charSheet(data, {nullptr, nullptr, nullptr}, fonts, cmyk);
    CharPatch p;
    p.value = read.style;
    p.value.kerning = read.autoKern ? CharStyle::Kerning::Metrics : CharStyle::Kerning::Zero;
    p.value.kern = read.kern;
    static constexpr std::pair<std::string_view, uint32_t> kFields[] = {
        {"font_family", CharPatch::Family}, {"weight", CharPatch::FontStyle}, {"italic", CharPatch::FontStyle}, {"size_pt", CharPatch::Size}, {"color", CharPatch::Color},
        {"leading_pt", CharPatch::Leading}, {"tracking", CharPatch::Tracking}, {"tsume", CharPatch::Tsume}, {"kerning", CharPatch::Kern}, {"kern", CharPatch::Kern}, {"horizontal_scale", CharPatch::HScale},
        {"vertical_scale", CharPatch::VScale}, {"baseline_shift_pt", CharPatch::Shift}};
    static constexpr std::pair<std::string_view, int> kButtons[] = {
        {"faux_bold", CharStyle::FauxBold}, {"faux_italic", CharStyle::FauxItalic}, {"underline", CharStyle::Underline}, {"strikethrough", CharStyle::Strikethrough},
        {"caps", CharStyle::AllCaps | CharStyle::SmallCaps}, {"baseline", CharStyle::Superscript | CharStyle::Subscript}};
    static constexpr std::pair<std::string_view, uint32_t> kOpenType[] = {
        {"ligatures", CharStyle::Liga}, {"discretionary_ligatures", CharStyle::Dlig}, {"rotate_roman", CharStyle::RotateRoman}};
    for (const E& e : *named->list()) {
        if (!e.str()) continue;
        const std::string& a = *e.str();
        for (const auto& [name, field] : kFields)
            if (a == name) p.fields |= field;
        for (const auto& [name, bits] : kButtons)
            if (a == name) p.styles = static_cast<uint8_t>(p.styles | bits);
        for (const auto& [name, bit] : kOpenType)
            if (a == name) p.openType |= bit;
        if (a == "features")
            for (const auto& [key, bit] : kEngineFeatures)
                if (data->get(key)) p.openType |= bit;
    }
    return p;
}

// Interlignage automatique d'une feuille de paragraphe : un multiple du corps (1,2 sans valeur lisible)
float autoLeadingOf(const E* v)
{
    const auto n = v ? v->number() : std::nullopt;
    return n && std::isfinite(*n) ? static_cast<float>(std::clamp(*n * 100, 0.0, double{ParaStyle::kMaxAutoLeading})) : ParaStyle::kAutoLeading;
}

// Limites de la césure ; une valeur absente ou fausse laisse celle d'avant
void readCount(int& to, const E* v)
{
    if (const auto n = v ? v->whole() : std::nullopt; n && *n >= 0) to = static_cast<int>(std::min<int64_t>(*n, ParaStyle::Hyphenation::kMost));
}
void readZone(float& to, const E* v)
{
    if (const auto n = v ? v->number() : std::nullopt; n && *n >= 0 && std::isfinite(static_cast<float>(*n))) to = static_cast<float>(*n);
}

// Espacements des mots, des lettres et des glyphes : EngineData, Txt2 et le réglage
struct SpacingKey {
    const char *engine, *txt2;
    ParaStyle::Spacing::Range ParaStyle::Spacing::*range;
};
constexpr SpacingKey kSpacings[] = {{"WordSpacing", "17", &ParaStyle::Spacing::word}, {"LetterSpacing", "18", &ParaStyle::Spacing::letter}, {"GlyphSpacing", "19", &ParaStyle::Spacing::glyph}};

// Trois nombres : le moins, l'idéal, le plus ; une valeur illisible laisse celle d'avant
void readSpacing(ParaStyle::Spacing::Range& to, const E* v)
{
    const auto* list = v ? v->list() : nullptr;
    if (!list || list->size() != 3) return;
    std::array<float, 3> r{};
    for (size_t i = 0; i < 3; ++i) {
        const auto n = (*list)[i].number();
        if (!n || !(std::abs(*n) <= 1e6)) return;
        r[i] = static_cast<float>(*n);
    }
    to = {r[0], r[1], r[2]};
}

E spacingData(const ParaStyle::Spacing::Range& r)
{
    const auto real = [](float v) { return E::of(std::round(double{v} * 1e6) / 1e6); };
    return E::list({real(r.least), real(r.ideal), real(r.most)});
}

void paragraphSheet(ParaStyle& t, const E* run, const Bases& bases)
{
    const auto num = [&](std::string_view key) {
        const E* v = lookup(run, bases, key);
        const auto n = v ? v->number() : std::nullopt;
        return static_cast<float>(n && std::abs(*n) <= 1e6 ? *n : 0);
    };
    t.align = TextContent::Align::Left;
    t.justify = TextContent::Justify::None;
    switch (static_cast<int>(num("Justification"))) {
    case 1: t.align = TextContent::Align::Right; break;
    case 2: t.align = TextContent::Align::Center; break;
    case 3: t.justify = TextContent::Justify::LastLeft; break;
    case 4: t.justify = TextContent::Justify::LastRight; break;
    case 5: t.justify = TextContent::Justify::LastCenter; break;
    case 6: t.justify = TextContent::Justify::All; break;
    default: break;
    }
    t.indentFirst = num("FirstLineIndent");
    t.indentLeft = num("StartIndent");
    t.indentRight = num("EndIndent");
    t.spaceBefore = num("SpaceBefore");
    t.spaceAfter = num("SpaceAfter");
    const E* a = lookup(run, bases, "AutoLeading");
    t.autoLeading = autoLeadingOf(a);
    const E* h = lookup(run, bases, "AutoHyphenate");
    t.hyphenate = (h ? h->flag() : std::nullopt).value_or(false);
    ParaStyle::Hyphenation limits;
    readCount(limits.wordSize, lookup(run, bases, "HyphenatedWordSize"));
    readCount(limits.afterFirst, lookup(run, bases, "PreHyphen"));
    readCount(limits.beforeLast, lookup(run, bases, "PostHyphen"));
    readCount(limits.limit, lookup(run, bases, "ConsecutiveHyphens"));
    readZone(limits.zone, lookup(run, bases, "Zone"));
    t.hyphenation = limits;
    t.spacing = {};
    for (const SpacingKey& k : kSpacings) readSpacing(t.spacing.*k.range, lookup(run, bases, k.engine));
    const E* hanging = lookup(run, bases, "Hanging");
    t.hangingPunctuation = (hanging ? hanging->flag() : std::nullopt).value_or(false);
}

struct Character {
    size_t at;
    int units; // UTF-16
};

std::vector<Character> characters(const std::string& text)
{
    std::vector<Character> out;
    for (size_t i = 0; i < text.size();) {
        const auto c = static_cast<uint8_t>(text[i]);
        const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        out.push_back({i, n == 4 ? 2 : 1});
        i += n;
    }
    return out;
}

// À quelle plage (longueurs UTF-16) appartient chaque caractère ; la dernière va jusqu'au bout
std::vector<uint32_t> owners(const std::vector<Character>& chars, const std::vector<double>& lengths)
{
    std::vector<uint32_t> out(chars.size(), 0);
    if (lengths.empty()) return out;
    size_t run = 0;
    double end = std::max(lengths[0], 0.0), at = 0;
    for (size_t i = 0; i < chars.size(); ++i) {
        while (at >= end && run + 1 < lengths.size()) end += std::max(lengths[++run], 0.0);
        out[i] = static_cast<uint32_t>(run);
        at += chars[i].units;
    }
    return out;
}

std::vector<double> numbers(const E* v, size_t limit = kMaxRuns)
{
    std::vector<double> out;
    if (const auto* l = v ? v->list() : nullptr)
        for (const E& x : *l) {
            if (out.size() >= limit) break;
            if (const auto n = x.number()) out.push_back(*n);
        }
    return out;
}

const std::vector<E>& listOf(const E* v)
{
    static const std::vector<E> none;
    const auto* l = v ? v->list() : nullptr;
    return l ? *l : none;
}

const E* at(const std::vector<E>& l, std::optional<int64_t> i) { return i && *i >= 0 && static_cast<size_t>(*i) < l.size() ? &l[static_cast<size_t>(*i)] : nullptr; }

// Les feuilles de style d'un texte, et celle dont part une plage
struct Sheets {
    std::vector<std::string> fonts;
    const std::vector<E>*chars, *paragraphs;
    const E *normalChar, *normalParagraph;

    explicit Sheets(const E& engine)
    {
        const E* res = engine.get("ResourceDict");
        if (!res) res = engine.get("DocumentResources");
        const auto entry = [&](std::string_view key) { return res ? res->get(key) : nullptr; };
        for (const E& f : listOf(entry("FontSet"))) {
            const E* n = f.get("Name");
            fonts.push_back(n && n->str() && n->str()->size() <= 1024 ? *n->str() : std::string());
        }
        chars = &listOf(entry("StyleSheetSet"));
        paragraphs = &listOf(entry("ParagraphSheetSet"));
        const auto normal = [&](const std::vector<E>& set, const char* key) {
            const E* i = entry(key);
            const E* s = at(set, i ? i->whole() : std::nullopt);
            return s ? s : at(set, 0);
        };
        normalChar = normal(*chars, "TheNormalStyleSheet");
        normalParagraph = normal(*paragraphs, "TheNormalParagraphSheet");
    }
    static const E* parent(const std::vector<E>& set, const E& sheet)
    {
        const E* p = sheet.get("Parent");
        if (const E* s = at(set, p ? p->whole() : std::nullopt)) return s;
        const E* n = sheet.get("Name");
        if (!n || !n->str()) return nullptr;
        for (const E& s : set)
            if (const E* m = s.get("Name"); m && m->str() && *m->str() == *n->str()) return &s;
        return nullptr;
    }
    static std::string nameOf(const E* sheet, const E* normal)
    {
        if (!sheet || sheet == normal) return {};
        const E* n = sheet->get("Name");
        return n && n->str() ? *n->str() : std::string();
    }
};

constexpr std::string_view kForcedBreak = "\u2028"; // retour forcé (Maj + Entrée) ; U+0003 dans un PSD (PhotoCraft #644)

std::string withBreaks(const std::string& s) // « \r » de Photoshop → « \n »
{
    std::string out;
    for (const char c : s) {
        if (c == '\x03') out += kForcedBreak;
        else out += c == '\r' ? '\n' : c;
    }
    return out;
}

std::string photoshopBreaks(std::string s) // l'inverse ; chaque marque garde sa longueur UTF-16
{
    std::replace(s.begin(), s.end(), '\n', '\r');
    for (size_t i = 0; (i = s.find(kForcedBreak, i)) != std::string::npos; ++i) s.replace(i, kForcedBreak.size(), 1, '\x03');
    return s;
}

struct CharacterRun {
    uint32_t sheet = 0, txt2 = 0, pick = 0;
    bool off = false;
    int kern = 0;
    bool operator==(const CharacterRun&) const = default;
};

// L'objet d'un texte dans Txt2, s'il décrit bien le même texte
const E* txt2Object(const E* txt2, std::optional<size_t> index, const std::string& text)
{
    if (!txt2 || !index) return nullptr;
    const E* o = at(listOf(txt2->path({"1", "1"})), static_cast<int64_t>(*index));
    const E* s = o ? o->path({"0", "0"}) : nullptr;
    if (!s || !s->str()) return nullptr;
    std::string t = *s->str();
    if (t.ends_with('\r')) t.pop_back();
    return withBreaks(t) == text ? o : nullptr;
}

// Les limites de la césure dans l'objet Txt2 d'un texte, « /5 /0 » : des plages « << /0 << /0 << /0 () /5 << … >> >> >> /1 longueur
// UTF-16 >> ». Photoshop les lit là ; lui seul dit si les mots à majuscule se coupent (/15), et son « sans limite » (/13 à 0) est
// 8 dans EngineData. La case Césure elle-même (/9) reste celle d'EngineData (PhotoCraft #29151). Les espacements (/17 à /19) s'y
// lisent aussi avant ceux d'EngineData (#29156)
void readTxt2Paragraphs(TextContent& c, const E* object)
{
    const std::vector<E>& runs = listOf(object ? object->path({"0", "5", "0"}) : nullptr);
    if (runs.empty()) return;
    std::vector<ParaStyle> styles = c.paraStyles();
    size_t run = 0, paragraph = 0;
    double at = 0;
    const auto lengthOf = [&](size_t i) {
        const E* n = runs[i].get("1");
        return std::max((n ? n->number() : std::nullopt).value_or(0), 0.0);
    };
    double end = lengthOf(0);
    const auto apply = [&] {
        while (at >= end && run + 1 < std::min(runs.size(), kMaxRuns)) end += lengthOf(++run);
        const E* p = at < end ? runs[run].path({"0", "0", "5"}) : nullptr;
        if (!p || paragraph >= styles.size()) return;
        ParaStyle::Hyphenation& h = styles[paragraph].hyphenation;
        readCount(h.wordSize, p->get("10"));
        readCount(h.afterFirst, p->get("11"));
        readCount(h.beforeLast, p->get("12"));
        readCount(h.limit, p->get("13"));
        readZone(h.zone, p->get("14"));
        if (const E* on = p->get("15")) h.capitalized = on->flag().value_or(h.capitalized);
        for (const SpacingKey& k : kSpacings) readSpacing(styles[paragraph].spacing.*k.range, p->get(k.txt2));
    };
    apply();
    for (const Character& ch : characters(c.text)) {
        at += ch.units;
        if (c.text[ch.at] != '\n') continue;
        ++paragraph;
        apply();
    }
    c.setParaStyles(std::move(styles));
}

// Les variantes que Photoshop pose sur des caractères (panneau Glyphes, ou celles proposées sous la sélection) ne sont que dans
// Txt2, « /9 /0 » du texte : des plages « << /0 << /0 << /0 glyphe /1 (salt) /2 [ 2 ] >> >> /1 longueur UTF-16 >> », « /0 » vide
// sans variante. Le numéro du glyphe n'est que ce que cela donnait dans la police du fichier (PhotoCraft, txt2_alternate).
// Rend une variante, ou rien, pour chaque caractère
std::vector<std::optional<GlyphAlternate>> alternatesOf(const E* object, const std::vector<Character>& chars)
{
    std::vector<std::optional<GlyphAlternate>> out(chars.size()), picks;
    std::vector<double> lengths;
    for (const E& r : listOf(object ? object->path({"0", "9", "0"}) : nullptr)) {
        if (picks.size() >= kMaxRuns) break;
        const E* length = r.get("1");
        lengths.push_back((length ? length->number() : std::nullopt).value_or(0));
        picks.emplace_back();
        const E* pick = r.path({"0", "0"});
        const E *tag = pick ? pick->get("1") : nullptr, *value = pick ? at(listOf(pick->get("2")), 0) : nullptr;
        if (!tag || !tag->str() || tag->str()->size() != 4 || !std::ranges::all_of(*tag->str(), [](char c) { return c >= ' ' && c <= '~'; })) continue;
        if (value && value->whole() && *value->whole() > 0 && *value->whole() <= 65535) picks.back() = GlyphAlternate{*tag->str(), static_cast<int>(*value->whole())};
    }
    if (picks.empty()) return out;
    lengths.push_back(0); // après la dernière plage : rien
    picks.emplace_back();
    const std::vector<uint32_t> run = owners(chars, lengths);
    for (size_t i = 0; i < chars.size(); ++i) out[i] = picks[run[i]];
    return out;
}

// Les variantes du texte sont encore celles de son objet Txt2 : le fichier peut les garder
bool sameAlternates(const TextContent& t, const E* object)
{
    if (!object) return false;
    const std::vector<Character> chars = characters(t.text);
    const auto was = alternatesOf(object, chars);
    for (size_t i = 0; i < chars.size(); ++i)
        if (t.styleAt(chars[i].at).alternate != was[i]) return false;
    return true;
}

std::optional<size_t> frameOf(const E& object)
{
    const E* parts = object.path({"1", "2"});
    const E* first = at(listOf(parts), 0);
    for (const E& f : listOf(first ? first->get("6") : nullptr))
        if (const E* n = f.get("10"); n && n->whole() && *n->whole() >= 0) return static_cast<size_t>(*n->whole());
    const E* view = at(listOf(object.path({"1", "0"})), 0);
    const E* n = view ? view->get("0") : nullptr;
    return n && n->whole() && *n->whole() >= 0 ? std::optional(static_cast<size_t>(*n->whole())) : std::nullopt;
}

// Clés textDynamic… du descripteur (PhotoCraft #17426, #16203)
constexpr std::string_view kDynamic = "textDynamic";
constexpr const char* kDynamicLayouts[] = {"textDynamicToBlockType", "textDynamicToCircle", "textDynamicToSemiCircleUp", "textDynamicToSemiCircleDown"};
constexpr std::string_view kDynamicAlignment = "textDynamicPathAlignment";
constexpr std::pair<const char*, const char*> kDynamicPositions[] = {
    {"textDynamicPathAlignmentHorizontalOrCenter", "Top"}, {"textDynamicPathAlignmentEmboxCenter", "Center"}, {"textDynamicPathAlignmentCapHeight", "Bottom"}};

// Rien pour un texte ordinaire, une disposition éteinte (textDynamicMagicPath faux) et des clés mal formées
std::optional<DynamicText> readDynamic(const Descriptor& text)
{
    bool ok = true;
    const auto chosen = [&](const char* key) -> std::optional<std::string> {
        const Value* v = text.get(key);
        if (!v) return std::nullopt;
        if (v->type != Value::Type::Enum) ok = false;
        return v->id;
    };
    const auto spacing = [&](const char* key, double fallback, double min, double max) {
        const Value* v = text.get(key);
        if (!v) return fallback;
        if (!v->isNumber() || !(v->number >= min && v->number <= max)) ok = false;
        return v->number;
    };
    const auto convert = chosen("textDynamicConvert");
    const auto layout = std::ranges::find_if(kDynamicLayouts, [&](const char* v) { return convert == v; });
    const Value* on = text.get("textDynamicMagicPath");
    if (!ok || layout == std::end(kDynamicLayouts) || (on && (on->type != Value::Type::Boolean || on->number == 0))) return std::nullopt;
    DynamicText d = DynamicText::of(static_cast<DynamicText::Layout>(layout - std::begin(kDynamicLayouts)));
    if (d.layout == DynamicText::Layout::Block) {
        d.wordSpacing = spacing("textDynamicWordGapV2", d.wordSpacing, 0, DynamicText::kMaxWord);
        // Des fichiers ont des intervalles jusqu'à -50 % : ils s'ouvrent à 0
        d.lineSpacing = std::max(0.0, spacing("textDynamicLineGap", d.lineSpacing, -0.5, DynamicText::kMaxLine));
        return ok ? std::optional(d) : std::nullopt;
    }
    const auto alignment = chosen("textDynamicPathAlignment"), to = chosen("textDynamicPathAlignTo"), direction = chosen("textDynamicPathDirection");
    if (alignment || to) {
        const auto position = std::ranges::find_if(kDynamicPositions, [&](const auto& p) {
            return alignment && to && *to == p.second && (*alignment == p.first || *alignment == std::string_view(p.first).substr(kDynamicAlignment.size()));
        });
        if (position == std::end(kDynamicPositions)) return std::nullopt;
        d.position = static_cast<DynamicText::Position>(position - std::begin(kDynamicPositions));
    }
    if (direction && *direction != "Clockwise" && *direction != "CounterClockwise") return std::nullopt;
    d.reverse = direction == "CounterClockwise";
    for (const char* key : {"textDynamicPathStartOffset", "textDynamicPathEndOffset"})
        if (const Value* v = text.get(key); v && !v->isNumber()) ok = false;
    return ok ? std::optional(d) : std::nullopt;
}

// Les clés qui disent déjà cette disposition restent telles quelles, de même des clés mal formées d'un texte ordinaire ; une
// disposition éteinte ne laisse que textDynamicMagicPath faux
void writeDynamic(Descriptor& text, std::optional<DynamicText> dynamic)
{
    if (dynamic) dynamic = dynamic->normalized();
    const auto read = readDynamic(text);
    if (read == dynamic) return;
    std::vector<std::pair<std::string, Value>> items;
    if (dynamic) {
        const DynamicText& d = *dynamic;
        const bool same = read && read->layout == d.layout;
        const auto kept = [&](const char* key, double fallback) {
            const Value* v = same ? text.get(key) : nullptr;
            return v ? *v : Value::dbl(fallback);
        };
        const auto number = [](double v) { return std::round(v * 1e6) / 1e6; };
        items.emplace_back("textDynamicConvert", Value::enumeration("textDynamicConvert", kDynamicLayouts[static_cast<size_t>(d.layout)]));
        if (d.layout == DynamicText::Layout::Block) {
            // Un intervalle négatif lu comme 0 reste celui du fichier tant que l'interligne ne change pas
            items.emplace_back("textDynamicLineGap", same && read->lineSpacing == d.lineSpacing ? kept("textDynamicLineGap", number(d.lineSpacing)) : Value::dbl(number(d.lineSpacing)));
            items.emplace_back("textDynamicWordGapV2", Value::dbl(number(d.wordSpacing)));
        } else {
            const auto& [alignment, to] = kDynamicPositions[static_cast<size_t>(d.position)];
            items.emplace_back("textDynamicPathAlignment", Value::enumeration("textDynamicPathAlignment", alignment));
            items.emplace_back("textDynamicPathDirection", Value::enumeration("textDynamicPathDirection", d.reverse ? "CounterClockwise" : "Clockwise"));
            items.emplace_back("textDynamicPathAlignTo", Value::enumeration("textDynamicPathAlignTo", to));
            items.emplace_back("textDynamicPathStartOffset", kept("textDynamicPathStartOffset", 0));
            items.emplace_back("textDynamicPathEndOffset", kept("textDynamicPathEndOffset", d.layout == DynamicText::Layout::Circle ? 3.94 : 2));
        }
        items.emplace_back("textDynamicMagicPath", Value::boolean(true));
    } else {
        items.emplace_back("textDynamicMagicPath", Value::boolean(false));
    }
    std::erase_if(text.items, [](const auto& i) { return i.first.starts_with(kDynamic); });
    std::ranges::move(items, std::back_inserter(text.items));
}

struct Parsed {
    TextContent text;
    std::vector<TextStyle> charStyles, paragraphStyles; // feuilles nommées
    TextStyle basic; // le style de paragraphe de base, s'il fixe quelque chose
    std::optional<size_t> pathFrame;
};

std::optional<Parsed> parseText(View data, const E* txt2, const CmykSpace* cmyk, double dpi)
{
    const auto t = parseTySh(data);
    if (!t) return std::nullopt;
    Parsed out;
    TextContent& c = out.text;
    c.m = t->m;
    const auto direct = t->text.text("Txt ");
    if (direct) c.text = withBreaks(*direct);
    const std::string orientation = t->text.enumValue("Ornt");
    c.vertical = orientation == "Vrtc";
    c.dynamic = readDynamic(t->text);

    const auto engine = engineOf(*t);
    using AA = TextContent::AntiAlias;
    const std::string aa = t->text.enumValue("AntA");
    c.antialias = aa == "Anno" || aa == "antiAliasNone"      ? AA::None
                  : aa == "AnSh" || aa == "antiAliasSharp"   ? AA::Sharp
                  : aa == "AnCr" || aa == "antiAliasCrisp"   ? AA::Crisp
                  : aa == "AnSt" || aa == "antiAliasStrong"  ? AA::Strong
                  : aa == "antiAliasPlatformGray"            ? AA::Windows
                  : aa == "antiAliasPlatformLCD"             ? AA::WindowsLcd
                                                             : AA::Smooth;
    if (engine)
        if (const E* widths = engine->path({"EngineDict", "UseFractionalGlyphWidths"})) c.fractionalWidths = widths->flag().value_or(true);
    if (aa.empty() && engine)
        if (const E* n = engine->path({"EngineDict", "AntiAlias"}); n && n->whole()) {
            constexpr AA kCodes[] = {AA::None, AA::Crisp, AA::Strong, AA::Smooth, AA::Sharp};
            if (const int64_t v = *n->whole(); v >= 0 && v < 5) c.antialias = kCodes[v];
        }

    std::string shown; // texte selon EngineData, d'où viennent les longueurs des plages
    if (engine) {
        if (orientation.empty())
            if (const E* w = engine->path({"EngineDict", "Rendered", "Shapes", "WritingDirection"}); w && w->whole() == 2) c.vertical = true;
        if (const E* s = engine->path({"EngineDict", "Editor", "Text"}); s && s->str()) shown = *s->str();
        if (!direct) {
            c.text = shown;
            if (c.text.ends_with('\r')) c.text.pop_back();
            c.text = withBreaks(c.text);
        }
        const Sheets sheets(*engine);

        // Paragraphes : chacun prend la feuille de la plage où il commence
        const E* paragraphs = engine->path({"EngineDict", "ParagraphRun"});
        std::vector<const E*> paraRuns;
        for (const E& r : listOf(paragraphs ? paragraphs->get("RunArray") : nullptr))
            if (const E* s = r.get("ParagraphSheet"); s && paraRuns.size() < kMaxRuns) paraRuns.push_back(s);
        const std::vector<double> paraLengths = numbers(paragraphs ? paragraphs->get("RunLengthArray") : nullptr);
        const auto paragraph = [&](const E* sheet) {
            ParaStyle to;
            const E* own = sheet ? Sheets::parent(*sheets.paragraphs, *sheet) : nullptr;
            paragraphSheet(to, sheet ? sheet->get("Properties") : nullptr, {own ? own->get("Properties") : nullptr, sheets.normalParagraph ? sheets.normalParagraph->get("Properties") : nullptr, nullptr});
            to.paraStyle = Sheets::nameOf(own, sheets.normalParagraph);
            return to;
        };
        const std::vector<Character> chars = characters(c.text);
        if (!paraRuns.empty()) {
            std::vector<ParaStyle> sheetStyles;
            for (const E* r : paraRuns) sheetStyles.push_back(paragraph(r));
            std::vector<double> l = paraLengths;
            l.resize(std::min(l.size(), sheetStyles.size()));
            // Une marque de plus que les caractères : le paragraphe vide après un dernier retour a sa propre plage
            std::vector<Character> marks = chars;
            marks.push_back({c.text.size(), 1});
            const std::vector<uint32_t> runOf = owners(marks, l);
            std::vector<ParaStyle> all{sheetStyles.front()};
            for (size_t i = 0; i < chars.size(); ++i)
                if (c.text[chars[i].at] == '\n') all.push_back(sheetStyles[runOf[i + 1]]);
            c.setParaStyles(std::move(all));
        }

        // Caractères
        const E* styles = engine->path({"EngineDict", "StyleRun"});
        std::vector<double> lengths = numbers(styles ? styles->get("RunLengthArray") : nullptr);
        std::vector<const E*> runs;
        for (const E& r : listOf(styles ? styles->get("RunArray") : nullptr))
            if (const E* s = r.get("StyleSheet"); s && runs.size() < std::max<size_t>(lengths.size(), 1)) runs.push_back(s);
        lengths.resize(std::min(lengths.size(), runs.size()));
        const auto defaultStyle = [&](double from) -> const E* { // feuille de caractères du paragraphe
            double end = 0;
            size_t p = 0;
            while (p + 1 < std::min(paraRuns.size(), paraLengths.size()) && (end += std::max(paraLengths[p], 0.0)) <= from) ++p;
            if (p >= paraRuns.size()) return nullptr;
            for (const E* s : {paraRuns[p], Sheets::parent(*sheets.paragraphs, *paraRuns[p])})
                if (const E* d = s ? s->get("DefaultStyleSheet") : nullptr)
                    if (const E* sheet = at(*sheets.chars, d->whole())) return sheet;
            return nullptr;
        };
        const auto dataOf = [](const E* s) { return s ? s->get("StyleSheetData") : nullptr; };
        std::vector<Sheet> resolved;
        double from = 0;
        const size_t paragraphCost = paraRuns.size();
        for (size_t i = 0; i < std::max<size_t>(runs.size(), 1); ++i) {
            const E* sheet = i < runs.size() ? runs[i] : nullptr;
            const E* own = sheet ? Sheets::parent(*sheets.chars, *sheet) : nullptr;
            // Un fichier malveillant ne peut pas multiplier plages par paragraphes
            const E* para = paragraphCost * runs.size() <= 50'000'000 ? defaultStyle(from) : nullptr;
            resolved.push_back(charSheet(dataOf(sheet), {dataOf(own), dataOf(para), dataOf(sheets.normalChar)}, sheets.fonts, cmyk));
            resolved.back().style.charStyle = Sheets::nameOf(own, sheets.normalChar);
            if (i < lengths.size()) from += std::max(lengths[i], 0.0);
        }
        std::vector<CharacterRun> per(chars.size());
        const std::vector<uint32_t> sheetOf = owners(chars, lengths);
        for (size_t i = 0; i < chars.size(); ++i) per[i].sheet = sheetOf[i];
        // Crénage : Photoshop range celui d'une paire sur la plage du second caractère, et « pas de crénage automatique »
        // deux caractères plus loin ; ici, les deux sont au premier
        for (size_t i = 0; i <= chars.size(); ++i) {
            const Sheet& s = resolved[std::min<size_t>(i < chars.size() ? sheetOf[i] : resolved.size() - 1, resolved.size() - 1)];
            if (i >= 1 && s.kern != 0) per[i - 1].kern = s.kern, per[i - 1].off = true;
            if (i >= 2 && !s.autoKern) per[i - 2].off = true;
        }
        // Txt2 : crénage optique et fonctions OpenType récentes
        const E* object = txt2Object(txt2, textIndex(*t), c.text);
        readTxt2Paragraphs(c, object);
        const std::vector<E>& txt2Runs = listOf(object ? object->path({"0", "6", "0"}) : nullptr);
        if (!txt2Runs.empty()) {
            std::vector<double> l;
            for (const E& r : txt2Runs) {
                const E* n = r.get("1");
                if (l.size() >= kMaxRuns) break;
                l.push_back((n ? n->number() : std::nullopt).value_or(0));
            }
            const std::vector<uint32_t> o = owners(chars, l);
            for (size_t i = 0; i < chars.size(); ++i) per[i].txt2 = o[i];
        }
        const auto alternates = alternatesOf(object, chars);
        for (size_t i = 1; i < chars.size(); ++i) per[i].pick = per[i - 1].pick + (alternates[i] != alternates[i - 1]);
        const auto styleFor = [&](const CharacterRun& r) {
            CharStyle s = resolved[std::min<size_t>(r.sheet, resolved.size() - 1)].style;
            s.kern = r.kern;
            s.kerning = r.off && r.kern == 0 ? CharStyle::Kerning::Zero : CharStyle::Kerning::Metrics;
            const E* x = r.txt2 < txt2Runs.size() ? txt2Runs[r.txt2].path({"0", "0", "6"}) : nullptr;
            if (x) {
                if (const E* k = x->get("11"); k && k->whole()) {
                    if (*k->whole() == 0 && s.kern == 0) s.kerning = CharStyle::Kerning::Zero;
                    if (*k->whole() == 1) s.kerning = CharStyle::Kerning::Metrics;
                    if (*k->whole() == 2) s.kerning = CharStyle::Kerning::Optical;
                }
                for (const auto& [key, bit] : kTxt2Features)
                    if (const auto on = x->get(key) ? x->get(key)->flag() : std::nullopt) {
                        if (*on) s.openType |= bit;
                        else if (bit == CharStyle::Calt) s.openType &= ~uint32_t{bit}; // l'arrêt est dit là (PhotoCraft #32338)
                    }
                if (const auto n = x->get("36") ? x->get("36")->number() : std::nullopt; n && std::isfinite(*n)) s.tsume = static_cast<float>(std::clamp(*n, 0., 1.)); // Tsume
                if (const E* n = x->get("85"); n && n->whole() && *n->whole() >= 0 && *n->whole() < (1 << 20)) s.stylisticSets = static_cast<uint32_t>(*n->whole());
            }
            return s;
        };
        std::vector<CharRun> charRuns;
        for (size_t i = 0; i < per.size(); ++i)
            if (i == 0 || !(per[i] == per[i - 1])) {
                charRuns.push_back({chars[i].at, styleFor(per[i])});
                charRuns.back().style.alternate = alternates[i];
            }
        if (charRuns.empty()) charRuns.push_back({0, styleFor({})});
        c.setCharRuns(std::move(charRuns));

        // Cadre d'un texte de paragraphe : l'origine d'un cadre est ici son coin
        const E* child = at(listOf(engine->path({"EngineDict", "Rendered", "Shapes", "Children"})), 0);
        if (child)
            if (const E* k = child->get("ShapeType"); k && k->whole() == 1)
                if (const std::vector<double> b = numbers(child->path({"Cookie", "Photoshop", "BoxBounds"})); b.size() == 4 && b[2] - b[0] > 0 && b[3] - b[1] > 0) {
                    c.box = true;
                    c.boxW = b[2] - b[0];
                    c.boxH = b[3] - b[1];
                    c.m = multiply(c.m, {1, 0, 0, 1, b[0], b[1]});
                }

        // Vieux textes dont l'origine n'est que dans leur boîte (règle de PhotoCraft)
        if (const E* p = child ? child->path({"Cookie", "Photoshop", "PointBase"}) : nullptr; p && !c.box && numbers(p) == std::vector<double>{0, 0})
            if (const auto b = rectOf(t->text, "boundingBox")) {
                const Matrix moved = multiply(t->m, {1, 0, 0, 1, (*b)[0], (*b)[1]});
                const double here = std::max(std::abs(t->m[4]), std::abs(t->m[5])), there = std::max(std::abs(moved[4]), std::abs(moved[5]));
                const auto l = rectOf(t->text, "bounds");
                const bool sameBoxes = l && std::equal(l->begin(), l->end(), b->begin(), [](double x, double y) { return std::abs(x - y) < 0.01; });
                if (std::max(std::abs((*b)[0]), std::abs((*b)[1])) > 1024 && here > 4096 && there < here && !sameBoxes && safe(moved)) c.m = moved;
            }

        // Certaines générations de Photoshop ne donnent que le rang TextIndex dans TextFrameSet.
        // N'utiliser ce repli que pour une courbe avec de vrais points de contrôle.
        const auto ref = object ? frameOf(*object) : std::nullopt;
        if (txt2)
            if (const auto f = ref ? ref : textIndex(*t)) {
                const E* entry = at(listOf(txt2->path({"0", "8", "0"})), static_cast<int64_t>(*f));
                const E* frame = entry ? entry->get("0") : nullptr;
                if (const E* kind = frame ? frame->path({"2", "0"}) : nullptr; kind && kind->whole() == 2 &&
                    (ref || !listOf(frame->path({"1", "0"})).empty())) {
                    out.pathFrame = f;
                    if (auto shape = readTextPath(*frame)) { // EngineData décrit alors un cadre de la taille du tracé
                        c.shape = std::move(*shape);
                        c.box = false;
                        c.boxW = c.boxH = 0;
                        c.m = t->m;
                    }
                }
                const std::vector<double> m = numbers(frame ? frame->path({"2", "2"}) : nullptr);
                Matrix local = m.size() == 6 ? Matrix{m[0], m[1], m[2], m[3], m[4], m[5]} : Matrix{1, 0, 0, 1, 0, 0};
                if (const std::vector<double> p = numbers(frame ? frame->get("0") : nullptr); !c.box && p.size() == 2) local = multiply(local, {1, 0, 0, 1, p[0], p[1]});
                const auto b = rectOf(t->text, "bounds");
                const double det = local[0] * local[3] - local[1] * local[2];
                if (b && local != Matrix{1, 0, 0, 1, 0, 0} && std::abs(det) > 1e-9 && ref && !out.pathFrame) {
                    const std::vector<double> bb = c.box ? numbers(child->path({"Cookie", "Photoshop", "BoxBounds"})) : std::vector<double>{0, 0};
                    const auto inside = [&](double x, double y) { return x >= (*b)[0] - 1 && x <= (*b)[2] + 1 && y >= (*b)[1] - 1 && y <= (*b)[3] + 1; };
                    const double x = bb[0], y = bb[1];
                    const Matrix moved = multiply(t->m, local);
                    if (!inside(x, y) && inside(local[0] * x + local[2] * y + local[4], local[1] * x + local[3] * y + local[5]) && safe(moved)) {
                        c.m = multiply(moved, {1, 0, 0, 1, x, y});
                        // L'échelle du cadre, la même sur les deux axes, le place sans agrandir le texte : EngineData dit le
                        // corps montré (PhotoCraft #8314). Un cadre garde sa taille dans le document
                        const double scale = std::sqrt(std::abs(det));
                        const auto even = [scale](double a, double b) { return std::abs(std::hypot(a, b) - scale) <= 1e-6 * scale; };
                        if (std::abs(scale - 1) > 1e-9 && !c.shape && even(local[0], local[1]) && even(local[2], local[3])) {
                            for (size_t k = 0; k < 4; ++k) c.m[k] /= scale;
                            if (c.box) c.boxW *= scale, c.boxH *= scale;
                        }
                    }
                }
            }

        // Feuilles de style nommées
        const auto named = [&](const std::vector<E>& set, const E* normal, bool paragraphStyle, std::vector<TextStyle>& to) {
            for (const E& s : set) {
                if (&s == normal || to.size() >= 1000 || (!paragraphStyle && s.get(kParagraphSheet))) continue;
                TextStyle style{Sheets::nameOf(&s, normal), {}, {}};
                if (style.name.empty()) continue;
                // Le style fixe ce qui y diffère de la feuille de base ; un style de paragraphe, aussi la feuille de caractères
                // qu'il nomme (PhotoCraft, text_styles_map.rs)
                const auto chars = [&](const E* sheet) {
                    const auto read = [&](const E* data, const E* under) { return charSheet(data, {under, nullptr, nullptr}, sheets.fonts, cmyk).style; };
                    style.chars.add(CharPatch::between(read(dataOf(sheets.normalChar), nullptr), read(dataOf(sheet), dataOf(sheets.normalChar))));
                };
                if (paragraphStyle) {
                    ParaStyle base, own;
                    paragraphSheet(base, normal ? normal->get("Properties") : nullptr, {nullptr, nullptr, nullptr});
                    paragraphSheet(own, s.get("Properties"), {normal ? normal->get("Properties") : nullptr, nullptr, nullptr});
                    // Ce que la feuille dit fixer, sinon ce qui diffère (PhotoCraft #31481)
                    if (const E* set = s.get(kSetAttrs); set && set->list()) {
                        ParaPatch p;
                        p.value = own;
                        for (const E& e : *set->list())
                            for (const auto& [name, field] : kParaAttrs)
                                if (e.str() && *e.str() == name) p.fields |= field;
                        style.paras.add(p);
                    } else style.paras.add(ParaPatch::between(base, own));
                    const E* under = s.get("DefaultStyleSheet");
                    if (const E* sheet = under ? at(*sheets.chars, under->whole()) : nullptr; sheet && sheet != sheets.normalChar) {
                        if (const auto set = namedAttrs(sheet, sheets.fonts, cmyk)) style.chars.add(*set);
                        else chars(sheet);
                    }
                } else if (const auto set = namedAttrs(&s, sheets.fonts, cmyk)) style.chars.add(*set);
                else chars(&s);
                to.push_back(std::move(style));
            }
        };
        named(*sheets.chars, sheets.normalChar, false, out.charStyles);
        named(*sheets.paragraphs, sheets.normalParagraph, true, out.paragraphStyles);
        if (const E* basic = engine->path({"ResourceDict", kBasicParagraph})) out.basic = readBasicParagraph(*basic, dpi, cmyk);
    }

    if (t->warp) {
        const std::string style = t->warp->enumValue("warpStyle");
        for (size_t i = 2; i < std::size(kWarps); ++i)
            if (kWarps[i] == style) c.warpStyle = static_cast<uint8_t>(i);
        if (c.warpStyle) {
            const auto percent = [&](const char* key) {
                const double v = t->warp->number(key, 0);
                return static_cast<float>(std::isfinite(v) ? std::clamp(v, -100., 100.) : 0);
            };
            c.warpBend = percent("warpValue");
            c.warpHDistort = percent("warpPerspective");
            c.warpVDistort = percent("warpPerspectiveOther");
            c.warpVertical = t->warp->enumValue("warpRotate") == "Vrtc";
            if (const auto* list = c.cylindrical() ? t->warp->list("warpValues") : nullptr; list && list->size() == 7) { // (PhotoCraft #28577)
                std::array<double, 7> v{};
                bool good = true;
                for (size_t i = 0; i < 7; ++i) {
                    v[i] = (*list)[i].number;
                    good = good && (*list)[i].isNumber() && std::isfinite(v[i]);
                }
                if (good) c.cylinder = v;
            }
        }
    }
    if (!safe(c.m)) return std::nullopt;
    return out;
}

std::shared_ptr<const E> parseTxt2(const std::vector<Block>& blocks)
{
    for (const Block& b : blocks)
        if (b.key == "Txt2" && b.data->size() <= kMaxTxt2) {
            try {
                return std::make_shared<const E>(parseEngine(*b.data, true));
            } catch (const PsdError&) {
                return nullptr;
            }
        }
    return nullptr;
}

// ---------------------------------------------------------------- écriture

// Type et valeurs de la couleur, alpha d'abord : 2 pour des encres, 1 pour du RVB (PhotoCraft fill_color)
std::pair<E, E> fillColor(const CharStyle& s)
{
    const auto& c = s.color;
    if (const auto* k = s.exactInks()) return {E::of(2), E::list({E::of(1.0), E::of(double{(*k)[0]}), E::of(double{(*k)[1]}), E::of(double{(*k)[2]}), E::of(double{(*k)[3]})})};
    return {E::of(1), E::list({E::of(1.0), E::of(double{toPsdComponent(c[0])}), E::of(double{toPsdComponent(c[1])}), E::of(double{toPsdComponent(c[2])})})};
}

E styleData(const CharStyle& s, int64_t font)
{
    const auto [kind, values] = fillColor(s);
    E d = E::dict({{"Font", E::of(font)},
                   {"FontSize", E::of(double{s.size})},
                   {"FauxBold", E::of(s.has(CharStyle::FauxBold))},
                   {"FauxItalic", E::of(s.has(CharStyle::FauxItalic))},
                   {"AutoLeading", E::of(s.leading <= 0)},
                   {"Leading", E::of(double{s.leading})},
                   {"HorizontalScale", E::of(s.hscale / 100.0)},
                   {"VerticalScale", E::of(s.vscale / 100.0)},
                   {"Tracking", E::of(s.tracking)},
                   {"Tsume", E::of(double{s.tsume})},
                   {"AutoKerning", E::of(s.kerning != CharStyle::Kerning::Zero)},
                   {"Kerning", E::of(s.kern)},
                   {"BaselineShift", E::of(double{s.baselineShift})},
                   {"FontCaps", E::of(s.has(CharStyle::AllCaps) ? 2 : s.has(CharStyle::SmallCaps) ? 1 : 0)},
                   {"FontBaseline", E::of(s.has(CharStyle::Superscript) ? 1 : s.has(CharStyle::Subscript) ? 2 : 0)},
                   {"BaselineDirection", E::of(s.hasFeature(CharStyle::RotateRoman) ? 2 : 1)},
                   {"Underline", E::of(s.has(CharStyle::Underline))},
                   {"Strikethrough", E::of(s.has(CharStyle::Strikethrough))},
                   {"Ligatures", E::of(s.hasFeature(CharStyle::Liga))},
                   {"DLigatures", E::of(s.hasFeature(CharStyle::Dlig))},
                   {"FillFlag", E::of(true)},
                   {"FillColor", E::dict({{"Type", kind}, {"Values", values}})}});
    for (const auto& [key, bit] : kEngineFeatures)
        if (s.openType & bit) {
            if (bit != CharStyle::Calt) d.set(key, E::of(true));
        } else if (bit == CharStyle::Calt) d.set(key, E::of(false));
    return d;
}

// La feuille du style de caractères s, dont les réglages complets sont c : seulement ce qu'il fixe, et les noms de ces
// réglages. Une valeur remplie d'après les réglages par défaut se relirait comme fixée par le style (PhotoCraft #27571)
template <typename FontIndex>
E namedCharSheet(const TextStyle& s, const CharStyle& c, const FontIndex& fontIndex)
{
    const CharPatch& p = s.chars;
    E data = E::dict();
    std::vector<E> names;
    const auto name = [&](const char* n) { names.push_back(E::string(n)); };
    const bool font = p.fields & (CharPatch::Family | CharPatch::FontStyle);
    const E all = styleData(c, font ? fontIndex(c) : 0);
    const auto take = [&](bool set, std::initializer_list<const char*> keys, std::initializer_list<const char*> attrs) {
        if (!set) return;
        for (const char* key : keys)
            if (const E* v = all.get(key)) data.set(key, *v);
        for (const char* a : attrs) name(a);
    };
    take(font, {"Font"}, {});
    take(p.fields & CharPatch::Family, {}, {"font_family"});
    take(p.fields & CharPatch::FontStyle, {}, {"weight", "italic"});
    take(p.fields & CharPatch::Size, {"FontSize"}, {"size_pt"});
    take(p.styles & CharStyle::FauxBold, {"FauxBold"}, {"faux_bold"});
    take(p.styles & CharStyle::FauxItalic, {"FauxItalic"}, {"faux_italic"});
    take(p.fields & CharPatch::Leading, {"AutoLeading", "Leading"}, {"leading_pt"});
    take(p.fields & CharPatch::HScale, {"HorizontalScale"}, {"horizontal_scale"});
    take(p.fields & CharPatch::VScale, {"VerticalScale"}, {"vertical_scale"});
    take(p.fields & CharPatch::Tracking, {"Tracking"}, {"tracking"});
    take(p.fields & CharPatch::Tsume, {"Tsume"}, {"tsume"});
    // Le crénage optique n'a pas de valeur dans une feuille : le nommer fixerait Métrique
    const bool optical = c.kerning == CharStyle::Kerning::Optical;
    take((p.fields & CharPatch::Kern) && !optical, {"AutoKerning", "Kerning"}, {"kerning", "kern"});
    take(p.fields & CharPatch::Shift, {"BaselineShift"}, {"baseline_shift_pt"});
    take(p.styles & (CharStyle::AllCaps | CharStyle::SmallCaps), {"FontCaps"}, {"caps"});
    take(p.styles & (CharStyle::Superscript | CharStyle::Subscript), {"FontBaseline"}, {"baseline"});
    take(p.openType & CharStyle::RotateRoman, {"BaselineDirection"}, {"rotate_roman"});
    take(p.styles & CharStyle::Underline, {"Underline"}, {"underline"});
    take(p.styles & CharStyle::Strikethrough, {"Strikethrough"}, {"strikethrough"});
    take(p.openType & CharStyle::Liga, {"Ligatures"}, {"ligatures"});
    take(p.openType & CharStyle::Dlig, {"DLigatures"}, {"discretionary_ligatures"});
    take(p.fields & CharPatch::Color, {"FillFlag", "FillColor"}, {"color"});
    bool features = false;
    for (const auto& [key, bit] : kEngineFeatures)
        if (p.openType & bit) {
            data.set(key, E::of((c.openType & bit) != 0));
            features = true;
        }
    if (features) name("features");
    return E::dict({{"Name", E::string(s.name)}, {"Parent", E::of(0)}, {"StyleSheetData", std::move(data)}, {kSetAttrs, E::list(std::move(names))}});
}

E paragraphData(const ParaStyle& t)
{
    using J = TextContent::Justify;
    const int j = t.justify == J::LastLeft     ? 3
                  : t.justify == J::LastRight  ? 4
                  : t.justify == J::LastCenter ? 5
                  : t.justify == J::All        ? 6
                  : t.align == TextContent::Align::Right  ? 1
                  : t.align == TextContent::Align::Center ? 2
                                                          : 0;
    E data = E::dict({{"Justification", E::of(j)},
                    {"FirstLineIndent", E::of(double{t.indentFirst})},
                    {"StartIndent", E::of(double{t.indentLeft})},
                    {"EndIndent", E::of(double{t.indentRight})},
                    {"SpaceBefore", E::of(double{t.spaceBefore})},
                    {"SpaceAfter", E::of(double{t.spaceAfter})},
                    {"AutoHyphenate", E::of(t.hyphenate)},
                    {"HyphenatedWordSize", E::of(t.hyphenation.wordSize)},
                    {"PreHyphen", E::of(t.hyphenation.afterFirst)},
                    {"PostHyphen", E::of(t.hyphenation.beforeLast)},
                    {"ConsecutiveHyphens", E::of(t.hyphenation.limit)},
                    {"Zone", E::of(double{t.hyphenation.zone})}, // dans l'espace du texte, comme les retraits
                    {"AutoLeading", E::of(t.autoLeading / 100.0)},
                    {"Hanging", E::of(t.hangingPunctuation)},
                    {"LeadingType", E::of(0)}});
    for (const SpacingKey& k : kSpacings) data.set(k.engine, spacingData(t.spacing.*k.range));
    return data;
}

size_t weight(const E& v)
{
    size_t n = 1 + v.text.size() / 64;
    for (const auto& i : v.items) n += weight(i.second);
    for (const E& x : v.array) n += weight(x);
    return n;
}

// old, recouvert par ce que nous écrivons : ce que nous ne comprenons pas reste
E over(const E* old, E fresh)
{
    if (!old || !old->isDict()) return fresh;
    E out = *old;
    for (const auto& [key, bit] : kEngineFeatures) out.erase(key);
    for (auto& [k, v] : fresh.items) out.set(k, std::move(v));
    return out;
}

// Plages d'un ancien texte, et où y tombe une position du nouveau
struct OldRuns {
    std::vector<std::pair<int64_t, const E*>> runs;
    int64_t prefix = 0, suffix = 0, oldLength = 0, newLength = 0;
    size_t heaviest = 0;

    OldRuns(const E& engine, const char* key, const std::vector<uint16_t>& text)
    {
        const E* old = engine.path({"EngineDict", "Editor", "Text"});
        if (!old || !old->str()) return;
        const std::vector<uint16_t> before = toUtf16(*old->str());
        const size_t both = std::min(before.size(), text.size());
        size_t p = 0, s = 0;
        while (p < both && before[p] == text[p]) ++p;
        while (s < both - p && before[before.size() - 1 - s] == text[text.size() - 1 - s]) ++s;
        prefix = static_cast<int64_t>(p);
        suffix = static_cast<int64_t>(s);
        oldLength = static_cast<int64_t>(before.size());
        newLength = static_cast<int64_t>(text.size());
        const std::vector<E>& list = listOf(engine.path({"EngineDict", key, "RunArray"}));
        const std::vector<double> lengths = numbers(engine.path({"EngineDict", key, "RunLengthArray"}));
        if (lengths.size() != list.size()) return;
        int64_t at = 0;
        for (size_t i = 0; i < list.size(); ++i) {
            runs.emplace_back(at, &list[i]);
            at += static_cast<int64_t>(std::clamp(lengths[i], 0.0, 1e9));
            heaviest = std::max(heaviest, weight(list[i]));
        }
    }
    const E* run(int64_t at) const
    {
        if (at >= newLength - suffix) at += oldLength - newLength;
        else if (at > prefix) at = prefix + std::min(at - prefix, oldLength - prefix - suffix);
        const E* found = runs.empty() ? nullptr : runs.front().second;
        const auto it = std::upper_bound(runs.begin(), runs.end(), at, [](int64_t v, const auto& r) { return v < r.first; });
        if (it != runs.begin()) found = std::prev(it)->second;
        return found;
    }
};

E fontEntry(const std::string& name)
{
    return E::dict({{"Name", E::string(name)}, {"Script", E::of(0)}, {"FontType", E::of(1)}, {"Synthetic", E::of(0)}});
}

E buildEngine(const TextContent& t, const std::optional<E>& old, const TextStyles& styles, double dpi, bool onPath)
{
    E e = old && old->isDict() ? *old : E::dict();
    for (const char* key : {"EngineDict", "ResourceDict"})
        if (const E* d = e.get(key); !d || !d->isDict()) e.set(key, E::dict());

    const std::string text = photoshopBreaks(t.text) + '\r';
    const std::vector<uint16_t> units = toUtf16(text);
    const std::vector<Character> chars = characters(t.text + '\n'); // aux octets de t.text, comme les plages

    std::vector<std::string> fonts;
    const E* oldFonts = e.path({"ResourceDict", "FontSet"});
    for (const E& f : listOf(oldFonts)) {
        const E* n = f.get("Name");
        fonts.push_back(n && n->str() ? *n->str() : std::string());
    }
    const auto fontIndex = [&](const CharStyle& s) {
        const std::string name = postScriptName(s, fonts);
        const auto it = std::find(fonts.begin(), fonts.end(), name);
        if (it == fonts.end()) return fonts.push_back(name), static_cast<int64_t>(fonts.size()) - 1;
        return static_cast<int64_t>(it - fonts.begin());
    };

    // Plages, coupées aussi où change le crénage d'une paire (voir la lecture)
    const std::vector<CharRun> runs = t.charRuns();
    std::vector<uint32_t> runOf(chars.size());
    for (size_t i = 0, r = 0; i < chars.size(); ++i) {
        while (r + 1 < runs.size() && runs[r + 1].start <= chars[i].at) ++r;
        runOf[i] = static_cast<uint32_t>(r);
    }
    const auto manual = [](const CharStyle& s) { return s.kerning == CharStyle::Kerning::Zero || s.kern != 0; };
    struct Piece {
        uint32_t run;
        bool automatic;
        int kern;
        int64_t at, units;
    };
    std::vector<Piece> pieces;
    int64_t at16 = 0;
    for (size_t i = 0; i < chars.size(); ++i) {
        const int kern = i >= 1 ? runs[runOf[i - 1]].style.kern : 0;
        const CharStyle* before = i >= 2 ? &runs[runOf[i - 2]].style : nullptr;
        const bool off = before ? manual(*before) && (before->kern == 0 || kern != 0) : kern != 0;
        if (!pieces.empty() && pieces.back().run == runOf[i] && pieces.back().automatic == !off && pieces.back().kern == kern) pieces.back().units += chars[i].units;
        else pieces.push_back({runOf[i], !off, kern, at16, chars[i].units});
        at16 += chars[i].units;
    }
    if (pieces.size() > kMaxRuns) throw PsdError(translate("core", "texte trop découpé"));
    const auto index = [](const std::vector<TextStyle>& list, const std::string& name) -> int64_t {
        for (size_t i = 0; i < list.size() && !name.empty(); ++i)
            if (list[i].name == name) return static_cast<int64_t>(i) + 1;
        return 0;
    };
    const bool named = !styles.character.empty() || !styles.paragraph.empty();
    // La feuille de caractères de chaque style de paragraphe, après celles des styles de caractères ; 0 : celle de base
    std::vector<int64_t> paragraphChars;
    for (int64_t next = static_cast<int64_t>(styles.character.size()) + 1; const TextStyle& s : styles.paragraph) paragraphChars.push_back(s.chars.empty() ? 0 : next++);
    std::vector<E> sheets, lengths;
    {
        const OldRuns before(e, "StyleRun", units);
        const bool keep = before.heaviest * pieces.size() < 4'000'000;
        for (const Piece& p : pieces) {
            const CharStyle& s = runs[p.run].style;
            E data = styleData(s, fontIndex(s));
            data.set("AutoKerning", E::of(p.automatic));
            data.set("Kerning", E::of(p.kern));
            const E* was = keep ? before.run(p.at) : nullptr;
            E sheet = E::dict({{"StyleSheetData", over(was ? was->path({"StyleSheet", "StyleSheetData"}) : nullptr, std::move(data))}});
            if (const int64_t i = index(styles.character, s.charStyle)) sheet.set("Parent", E::of(i));
            sheets.push_back(E::dict({{"StyleSheet", std::move(sheet)}}));
            lengths.push_back(E::of(p.units));
        }
    }
    std::vector<E> paragraphs, paragraphLengths;
    {
        const OldRuns before(e, "ParagraphRun", units);
        const size_t count = static_cast<size_t>(std::count(text.begin(), text.end(), '\r'));
        const bool keep = before.heaviest * count < 4'000'000;
        int64_t from = 0;
        for (size_t i = 0; i < units.size(); ++i) {
            if (units[i] != '\r') continue;
            const ParaStyle& style = t.paraAt(paragraphs.size());
            const E* was = keep ? before.run(from) : nullptr;
            const E* properties = was ? was->path({"ParagraphSheet", "Properties"}) : nullptr;
            E data = paragraphData(style);
            // LeadingType n'est pas dans le modèle : celui du fichier reste (PhotoCraft), comme sa valeur exacte d'interlignage si elle vaut encore
            if (properties && properties->get("LeadingType")) data.erase("LeadingType");
            if (const E* a = properties ? properties->get("AutoLeading") : nullptr; a && autoLeadingOf(a) == style.autoLeading) data.erase("AutoLeading");
            for (const SpacingKey& k : kSpacings) {
                ParaStyle::Spacing::Range kept = style.spacing.*k.range;
                if (const E* v = properties ? properties->get(k.engine) : nullptr) readSpacing(kept, v);
                else continue;
                if (kept == style.spacing.*k.range) data.erase(k.engine);
            }
            const int64_t k = index(styles.paragraph, style.paraStyle);
            E sheet = E::dict({{"DefaultStyleSheet", E::of(k ? paragraphChars[static_cast<size_t>(k) - 1] : 0)}, {"Properties", over(properties, std::move(data))}});
            if (k) sheet.set("Parent", E::of(k));
            paragraphs.push_back(E::dict({{"ParagraphSheet", std::move(sheet)}}));
            paragraphLengths.push_back(E::of(static_cast<int64_t>(i) + 1 - from));
            from = static_cast<int64_t>(i) + 1;
        }
    }

    E& dict = *e.get("EngineDict");
    const auto part = [&dict](const char* key) -> E& {
        if (const E* d = dict.get(key); !d || !d->isDict()) dict.set(key, E::dict());
        return *dict.get(key);
    };
    part("Editor").set("Text", E::string(text));
    const auto runArray = [&](const char* key, std::vector<E> values, std::vector<E> sizes, int joinable) {
        E& r = part(key);
        r.set("RunArray", E::list(std::move(values)));
        r.set("RunLengthArray", E::list(std::move(sizes)));
        if (!r.get("IsJoinable")) r.set("IsJoinable", E::of(joinable));
    };
    runArray("ParagraphRun", std::move(paragraphs), std::move(paragraphLengths), 1);
    runArray("StyleRun", std::move(sheets), std::move(lengths), 2);
    using AA = TextContent::AntiAlias;
    dict.set("AntiAlias", E::of(t.antialias == AA::None ? 0 : t.antialias == AA::Crisp ? 1 : t.antialias == AA::Strong ? 2 : t.antialias == AA::Sharp ? 4 : 3));
    dict.set("UseFractionalGlyphWidths", E::of(t.fractionalWidths));
    const int shape = t.box ? 1 : 0, writing = t.vertical ? 2 : 0;
    E photoshop = E::dict({{"ShapeType", E::of(shape)}});
    if (t.box) photoshop.set("BoxBounds", E::list({E::of(0.0), E::of(0.0), E::of(t.boxW), E::of(t.boxH)}));
    else photoshop.set("PointBase", E::list({E::of(0.0), E::of(0.0)}));
    photoshop.set("Base", E::dict({{"ShapeType", E::of(shape)},
                                   {"TransformPoint0", E::list({E::of(1.0), E::of(0.0)})},
                                   {"TransformPoint1", E::list({E::of(0.0), E::of(1.0)})},
                                   {"TransformPoint2", E::list({E::of(0.0), E::of(0.0)})}}));
    E child = E::dict({{"ShapeType", E::of(shape)},
                       {"Procession", E::of(t.vertical ? 1 : 0)},
                       {"Lines", E::dict({{"WritingDirection", E::of(writing)}, {"Children", E::list({})}})},
                       {"Cookie", E::dict({{"Photoshop", std::move(photoshop)}})}});
    if (onPath && old) {
        const auto* previous = at(listOf(old->path({"EngineDict", "Rendered", "Shapes", "Children"})), 0);
        if (previous)
            for (const char* key : {"ShapeType", "Cookie"})
                if (const E* value = previous->get(key)) child.set(key, *value);
    }
    dict.set("Rendered", E::dict({{"Version", E::of(1)}, {"Shapes", E::dict({{"WritingDirection", E::of(writing)}, {"Children", E::list({std::move(child)})}})}}));

    // Feuilles : celle de base du fichier (ou le premier style), puis les styles nommés du document
    E& res = *e.get("ResourceDict");
    const auto normalOf = [&](const char* set, const char* key) -> std::optional<E> {
        const std::vector<E>& l = listOf(res.get(set));
        const E* i = res.get(key);
        const E* s = at(l, i ? i->whole() : std::nullopt);
        if (!s) s = at(l, 0);
        return s ? std::optional(*s) : std::nullopt;
    };
    const auto normalChar = normalOf("StyleSheetSet", "TheNormalStyleSheet"), normalParagraph = normalOf("ParagraphSheetSet", "TheNormalParagraphSheet");
    if (named || !normalChar || !normalParagraph || listOf(res.get("StyleSheetSet")).size() > 1 || listOf(res.get("ParagraphSheetSet")).size() > 1) {
        std::vector<E> set{normalChar ? *normalChar : E::dict({{"Name", E::string("Normal RGB")}, {"StyleSheetData", styleData(runs.front().style, 0)}})};
        for (const TextStyle& s : styles.character) set.push_back(namedCharSheet(s, resolvedCharacter(styles, {}, s.name), fontIndex));
        for (const TextStyle& s : styles.paragraph)
            if (!s.chars.empty()) {
                E sheet = namedCharSheet(s, resolvedCharacter(styles, s.name, {}), fontIndex);
                sheet.set(kParagraphSheet, E::of(true));
                set.push_back(std::move(sheet));
            }
        // Une plage ne dit que les fonctions OpenType qui s'écartent du départ : les autres viendraient de ces feuilles
        if (const E* list = dict.path({"StyleRun", "RunArray"}); list && list->list()) {
            std::vector<E> filled = *list->list();
            for (const auto& [key, bit] : kEngineFeatures) {
                const auto holds = [&, key = key](const E& s) {
                    const E* data = s.get("StyleSheetData");
                    return data && data->get(key);
                };
                if (std::ranges::none_of(set, holds)) continue;
                for (E& run : filled) {
                    const E* data = run.path({"StyleSheet", "StyleSheetData"});
                    if (!data || data->get(key)) continue;
                    E whole = *data, sheet = *run.get("StyleSheet");
                    whole.set(key, E::of(bit == CharStyle::Calt));
                    sheet.set("StyleSheetData", std::move(whole));
                    run.set("StyleSheet", std::move(sheet));
                }
            }
            part("StyleRun").set("RunArray", E::list(std::move(filled)));
        }
        res.set("StyleSheetSet", E::list(std::move(set)));
        std::vector<E> pset{normalParagraph ? *normalParagraph : E::dict({{"Name", E::string("Normal RGB")}, {"DefaultStyleSheet", E::of(0)}, {"Properties", paragraphData(ParaStyle{})}})};
        if (pset.front().get("DefaultStyleSheet")) pset.front().set("DefaultStyleSheet", E::of(0)); // les feuilles ont changé de rang
        for (size_t i = 0; i < styles.paragraph.size(); ++i) {
            const TextStyle& s = styles.paragraph[i];
            std::vector<E> names;
            for (const auto& [name, field] : kParaAttrs)
                if (s.paras.fields & field) names.push_back(E::string(std::string(name)));
            pset.push_back(E::dict({{"Name", E::string(s.name)}, {"DefaultStyleSheet", E::of(paragraphChars[i])}, {"Parent", E::of(0)},
                                    {"Properties", paragraphData(resolvedParagraph(styles, s.name))}, {kSetAttrs, E::list(std::move(names))}}));
        }
        res.set("ParagraphSheetSet", E::list(std::move(pset)));
        res.set("TheNormalStyleSheet", E::of(0));
        res.set("TheNormalParagraphSheet", E::of(0));
    }
    if (auto basic = basicParagraphEntry(styles.basic, dpi)) res.set(kBasicParagraph, std::move(*basic));
    else res.erase(kBasicParagraph);
    std::vector<E> fontSet;
    const std::vector<E> kept = listOf(res.get("FontSet"));
    for (size_t i = 0; i < fonts.size(); ++i) fontSet.push_back(i < kept.size() ? kept[i] : fontEntry(fonts[i]));
    res.set("FontSet", E::list(std::move(fontSet)));
    e.set("DocumentResources", E(res));
    return e;
}

TySh buildText(const TextContent& t, const std::optional<TySh>& old, const TextStyles& styles, double dpi, std::array<double, 4> ink, bool onPath)
{
    TySh out;
    if (old) out.text = old->text;
    out.m = t.m;
    out.text.set("Txt ", Value::str(photoshopBreaks(t.text)));
    if (!out.text.get("textGridding")) out.text.set("textGridding", Value::enumeration("textGridding", "None"));
    out.text.set("Ornt", Value::enumeration("Ornt", t.vertical ? "Vrtc" : "Hrzn"));
    using AA = TextContent::AntiAlias;
    out.text.set("AntA", Value::enumeration("Annt", t.antialias == AA::None         ? "Anno"
                                                    : t.antialias == AA::Sharp      ? "antiAliasSharp"
                                                    : t.antialias == AA::Crisp      ? "AnCr"
                                                    : t.antialias == AA::Strong     ? "AnSt"
                                                    : t.antialias == AA::Windows    ? "antiAliasPlatformGray"
                                                    : t.antialias == AA::WindowsLcd ? "antiAliasPlatformLCD"
                                                                                    : "AnSm"));
    const std::array<double, 4> box = t.box ? std::array<double, 4>{0, 0, t.boxW, t.boxH} : ink;
    for (const char* key : {"bounds", "boundingBox"}) {
        Descriptor d(key);
        size_t i = 0;
        for (const char* side : {"Left", "Top ", "Rght", "Btom"}) d.with(side, Value::unit("#Pnt", box[i++]));
        out.text.set(key, Value::obj(std::move(d)));
    }
    out.text.set("EngineData", Value::rawData(writeEngine(buildEngine(t, old ? engineOf(*old) : std::nullopt, styles, dpi, onPath))));
    writeDynamic(out.text, t.dynamic);
    if (t.warped()) {
        out.warp = Descriptor("warp")
                       .with("warpStyle", Value::enumeration("warpStyle", kWarps[t.warpStyle]));
        if (t.cylindrical() && t.cylinder) { // ses sept valeurs à la place de l'inflexion
            std::vector<Value> values;
            for (const double v : *t.cylinder) values.push_back(Value::dbl(v));
            out.warp->with("warpValues", Value::listOf(std::move(values)));
        } else out.warp->with("warpValue", Value::dbl(t.warpBend));
        out.warp->with("warpPerspective", Value::dbl(t.warpHDistort))
                       .with("warpPerspectiveOther", Value::dbl(t.warpVDistort))
                       .with("warpRotate", Value::enumeration("Ornt", t.warpVertical ? "Vrtc" : "Hrzn"));
        for (size_t i = 0; i < 4; ++i) out.bounds[i] = static_cast<float>(box[i]);
    }
    return out;
}

void setIndex(Descriptor& d, size_t index)
{
    const Value v = Value::integer(static_cast<int32_t>(index));
    if (d.get("TextIndex")) return d.set("TextIndex", v);
    // Photoshop le range juste avant EngineData
    auto it = std::find_if(d.items.begin(), d.items.end(), [](const auto& i) { return i.first == "EngineData"; });
    d.items.emplace(it, "TextIndex", v);
}

// Ce que seul Txt2 sait dire
bool needsTxt2(const TextContent& t)
{
    constexpr uint32_t only = CharStyle::Frac | CharStyle::Ordn | CharStyle::Swsh | CharStyle::Titl | CharStyle::Salt | CharStyle::Ornm;
    const std::vector<CharRun> runs = t.charRuns();
    const std::vector<ParaStyle> paragraphs = t.paraStyles();
    if (std::any_of(paragraphs.begin(), paragraphs.end(), [](const ParaStyle& p) { return !p.hyphenation.capitalized; })) return true;
    return t.onPath() || std::any_of(runs.begin(), runs.end(), [](const CharRun& r) { return r.style.kerning == CharStyle::Kerning::Optical || (r.style.openType & only) || !(r.style.openType & CharStyle::Calt) || r.style.stylisticSets; });
}

// Césure et espacements d'un paragraphe dans Txt2
E txt2Paragraph(const ParaStyle& p)
{
    const ParaStyle::Hyphenation& h = p.hyphenation;
    E data = E::dict({{"9", E::of(p.hyphenate)}, {"10", E::of(h.wordSize)}, {"11", E::of(h.afterFirst)}, {"12", E::of(h.beforeLast)},
                    {"13", E::of(h.limit)}, {"14", E::of(double{h.zone})}, {"15", E::of(h.capitalized)}});
    for (const SpacingKey& k : kSpacings) data.set(k.txt2, spacingData(p.spacing.*k.range));
    return data;
}

// La feuille de paragraphe d'un bloc neuf (« /0 /6 /0 ») : Photoshop refuse un fichier dont le bloc n'en a pas, et se ferme devant
// une feuille incomplète (mesures de PhotoCraft #29151)
E txt2ParagraphSheet()
{
    E p = txt2Paragraph({});
    const auto all = [&p](std::initializer_list<const char*> keys, const E& v) {
        for (const char* k : keys) p.set(k, v);
    };
    all({"0", "8", "22", "24", "25", "33", "37", "39", "41"}, E::of(0));
    all({"1", "2", "3", "4", "5"}, E::of(0.0));
    all({"6", "35"}, E::of(1));
    p.set("7", E::of(ParaStyle::kAutoLeading / 100.0));
    p.set("16", E::of(0.5));
    p.set("20", E::of(6));
    p.set("31", E::of(36.0));
    p.set("34", E::of(7));
    p.set("40", E::of(2));
    p.set("23", E::of(true));
    all({"21", "26", "29", "38", "47"}, E::of(false));
    all({"27", "28", "36", "48"}, E::name("nil"));
    all({"30", "32"}, E::dict());
    p.set("50", E::dict({{"99", E::name("SimpleCustomFeature")}}));
    return E::dict({{"0", E::dict({{"0", E::string("Paragraph")}, {"5", std::move(p)}})}});
}

// Objet Txt2 d'un texte réécrit (texte de point, comme PhotoCraft) ; fonts : la liste des polices du bloc
E txt2ObjectFor(const TextContent& t, size_t frame, std::vector<E>& fonts)
{
    std::string text = t.text;
    std::replace(text.begin(), text.end(), '\n', '\r');
    text.push_back('\r');
    std::vector<std::string> names;
    for (const E& f : fonts) {
        const E* n = f.path({"0", "0", "0"});
        names.push_back(n && n->str() ? *n->str() : std::string());
    }
    const std::vector<CharRun> runs = t.charRuns();
    std::vector<E> styles, paragraphs;
    for (size_t i = 0; i < runs.size(); ++i) {
        const CharStyle& s = runs[i].style;
        const std::string name = postScriptName(s, names);
        auto it = std::find(names.begin(), names.end(), name);
        const int64_t font = it - names.begin();
        if (it == names.end()) {
            names.push_back(name);
            fonts.push_back(E::dict({{"0", E::dict({{"99", E::name("CoolTypeFont")}, {"0", E::dict({{"0", E::string(name)}, {"2", E::of(0)}})}})}}));
        }
        const size_t end = i + 1 < runs.size() ? runs[i + 1].start : text.size();
        E style = E::dict({{"0", E::of(font)},
                           {"1", E::of(double{s.size})},
                           {"2", E::of(s.has(CharStyle::FauxBold))},
                           {"3", E::of(s.has(CharStyle::FauxItalic))},
                           {"4", E::of(s.leading <= 0)},
                           {"5", E::of(double{s.leading})},
                           {"6", E::of(s.hscale / 100.0)},
                           {"7", E::of(s.vscale / 100.0)},
                           {"8", E::of(s.tracking)},
                           {"11", E::of(s.kerning == CharStyle::Kerning::Zero || s.kern ? 0 : s.kerning == CharStyle::Kerning::Optical ? 2 : 1)}});
        for (const auto& [key, bit] : kTxt2Features) style.set(key, E::of((s.openType & bit) != 0));
        const auto [kind, values] = fillColor(s);
        style.set("53", E::dict({{"99", E::name("SimplePaint")}, {"0", E::dict({{"0", kind}, {"1", values}})}}));
        style.set("36", E::of(double{s.tsume}));
        style.set("85", E::of(static_cast<int64_t>(s.stylisticSets)));
        const auto length = static_cast<int64_t>(toUtf16(std::string_view(text).substr(runs[i].start, end - runs[i].start)).size());
        styles.push_back(E::dict({{"0", E::dict({{"0", E::dict({{"0", E::string("")}, {"6", std::move(style)}})}})}, {"1", E::of(length)}}));
    }
    const std::vector<ParaStyle> own = t.paraStyles();
    for (size_t from = 0; from < text.size();) {
        const size_t to = text.find('\r', from) + 1;
        E sheet = E::dict({{"0", E::dict({{"0", E::string("")}, {"5", txt2Paragraph(own[std::min(paragraphs.size(), own.size() - 1)])}})}});
        paragraphs.push_back(E::dict({{"0", std::move(sheet)}, {"1", E::of(static_cast<int64_t>(toUtf16(std::string_view(text).substr(from, to - from)).size()))}}));
        from = to;
    }
    return E::dict({{"0", E::dict({{"0", E::string(photoshopBreaks(text))}, {"5", E::dict({{"0", E::list(std::move(paragraphs))}})}, {"6", E::dict({{"0", E::list(std::move(styles))}})}})},
                    {"1", E::dict({{"0", E::list({E::dict({{"0", E::of(static_cast<int64_t>(frame))}})})}})}});
}

const Block* typeBlock(const std::vector<Block>& blocks)
{
    for (const Block& b : blocks)
        if (b.key == "TySh") return &b;
    return nullptr;
}

} // namespace

// Les styles d'un calque rejoignent ceux du document : pour chaque nom, le premier lu compte, comme pour le style de base
static void adoptStyles(TextStyles& to, Parsed& p)
{
    for (const bool paragraph : {false, true}) {
        auto& list = paragraph ? to.paragraph : to.character;
        for (TextStyle& s : paragraph ? p.paragraphStyles : p.charStyles)
            if (!findTextStyle(to, paragraph, s.name)) list.push_back(std::move(s));
    }
    if (to.basic == TextStyle{}) to.basic = std::move(p.basic);
}

// Les textes du document, écrits calque après calque, puis leur bloc commun
struct TextState {
    std::shared_ptr<const E> txt2;
    std::set<size_t> used;
    size_t next = 0;
    struct Entry {
        size_t index;
        std::shared_ptr<const TextContent> text;
        std::optional<size_t> pathFrame;
        std::optional<size_t> from; // copie de cet objet de Txt2 (calque dupliqué)
        E alternates;               // ses variantes de glyphes, telles que dans le fichier
    };
    std::vector<Entry> changed;
    bool any = false;
    bool restyled = false; // les styles du document ne sont plus ceux que ses calques gardent

    explicit TextState(const Export& out)
    {
        if (out.doc.psd) txt2 = parseTxt2(out.doc.psd->blocks);
        if (txt2) next = listOf(txt2->path({"1", "1"})).size();
        TextStyles kept;
        for (const Layer& l : out.doc.layers())
            if (const Block* b = l.text && l.psd ? typeBlock(l.psd->blocks) : nullptr) {
                if (const auto t = parseTySh(*b->data))
                    if (const auto i = textIndex(*t)) next = std::max(next, *i + 1);
                if (auto p = parseText(*b->data, txt2.get(), out.ctx.cmyk.get(), out.ctx.dpi)) adoptStyles(kept, *p);
            }
        // Leur ordre ne compte pas : celui des calques lus n'est pas toujours celui de l'ouverture
        const TextStyles& now = out.doc.textStyles;
        const auto same = [](const std::vector<TextStyle>& a, const std::vector<TextStyle>& b) {
            return a.size() == b.size() && std::ranges::all_of(a, [&b](const TextStyle& s) { return std::ranges::find(b, s) != b.end(); });
        };
        restyled = kept.basic != now.basic || !same(kept.character, now.character) || !same(kept.paragraph, now.paragraph);
    }
};

std::shared_ptr<const TextContent> readText(Import& in, View tysh, const std::string& layer)
{
    if (!in.txt2Read) {
        in.txt2Read = true;
        in.txt2 = parseTxt2(in.file.blocks);
    }
    auto p = parseText(tysh, in.txt2.get(), in.ctx.cmyk.get(), in.ctx.dpi);
    if (!p) return nullptr;
    p->text.tabs = TextContent::TabStop::at(in.ctx.dpi);
    if (p->pathFrame && !p->text.onPath())
        in.warn(layerNote(layer, translate("core", "texte sur un tracé illisible, conservé dans le PSD. L’édition dans Imagine affiche le texte à plat")));
    adoptStyles(in.doc.textStyles, *p);
    return std::make_shared<const TextContent>(std::move(p->text));
}

// Des lignes suivent la moitié opposée d'un tracé fermé (TextShape::lowerHalf) : le PSD n'a pas ce réglage, elles reviendront
// à la suite de la première
bool linesOnLowerHalf(const TextContent& t)
{
    if (!t.onPath() || !t.shape->lowerHalf || t.vertical || t.shape->path.subpaths.empty() || !t.shape->path.subpaths.front().closed) return false;
    const std::string forced = "\u2028";
    const size_t cut = std::min(t.text.find('\n'), t.text.find(forced));
    if (cut == std::string::npos) return false;
    for (size_t i = cut; i < t.text.size(); ++i) {
        if (t.text.compare(i, forced.size(), forced) == 0) i += forced.size() - 1;
        else if (!std::isspace(static_cast<unsigned char>(t.text[i]))) return true;
    }
    return false;
}

bool writeText(Export& out, const Layer& l, std::vector<Block>& raw)
{
    if (!out.texts) out.texts = std::make_shared<TextState>(out);
    TextState& state = *out.texts;
    const Block* block = typeBlock(raw);
    const auto old = block ? parseTySh(*block->data) : std::nullopt;
    // Les variantes venues du fichier y restent. Une autre demande le numéro d'un glyphe de la police de Photoshop : elle n'a pas
    // de place, sauf celle d'une fonction qu'il sait allumer
    const E* const object = old ? txt2Object(state.txt2.get(), textIndex(*old), l.text->text) : nullptr;
    const bool keepsAlternates = sameAlternates(*l.text, object);
    bool lost = false;
    const std::shared_ptr<const TextContent> text =
        !keepsAlternates && (l.text->alternate || std::any_of(l.text->runs.begin(), l.text->runs.end(), [](const CharRun& r) { return r.style.alternate.has_value(); }))
            ? std::make_shared<const TextContent>(l.text->withoutAlternates(lost)) : l.text;
    if (lost) out.warn(layerNote(l.name, translate("core", "des variantes de glyphes ne tiennent pas dans un PSD : elles restent dessinées, et leur caractère d'origine revient si le texte y est modifié")));
    if (linesOnLowerHalf(*text)) out.warn(layerNote(l.name, translate("core", "texte sur un tracé enregistré sans la moitié opposée : ses lignes suivantes reviendront à la suite de la première")));
    const auto was = block ? parseText(*block->data, state.txt2.get(), out.ctx.cmyk.get(), out.ctx.dpi) : std::nullopt;
    const auto pathFrame = was && was->text.box == text->box && was->text.onPath() == text->onPath() ? was->pathFrame : std::nullopt;
    std::optional<TySh> made;
    bool changed = true;
    if (was && old) {
        TextContent a = was->text;
        a.m = text->m;
        if (a == *text) {
            changed = false;
            if (was->text.m != text->m) {
                // Déplacé ou transformé : la matrice du fichier suit
                const auto back = inverse(was->text.m);
                const Matrix m = back ? multiply(multiply(text->m, *back), old->m) : text->m;
                if (safe(m)) {
                    made = *old;
                    made->m = m;
                } else {
                    changed = true;
                }
            }
        }
    }
    if (changed) {
        // La boîte des pixels, dans l'espace du texte
        std::array<double, 4> ink{};
        if (const Rect r = contentBounds(l); !r.empty())
            if (const auto back = inverse(text->m)) {
                bool first = true;
                for (const double x : {double(r.x), double(r.right())})
                    for (const double y : {double(r.y), double(r.bottom())}) {
                        const double u = (*back)[0] * x + (*back)[2] * y + (*back)[4], v = (*back)[1] * x + (*back)[3] * y + (*back)[5];
                        ink = first ? std::array<double, 4>{u, v, u, v} : std::array<double, 4>{std::min(ink[0], u), std::min(ink[1], v), std::max(ink[2], u), std::max(ink[3], v)};
                        first = false;
                    }
            }
        if (!safe(text->m)) return false;
        if (text->inArea()) out.warn(layerNote(l.name, translate("core", "texte dans une forme enregistré comme texte de paragraphe, dans le cadre de la forme")));
        made = buildText(*text, old, out.doc.textStyles, out.ctx.dpi, ink, pathFrame.has_value());
    } else if (state.restyled) { // le texte n'a pas changé, ses feuilles de style si
        if (!made) made = *old;
        made->text.set("EngineData", Value::rawData(writeEngine(buildEngine(*text, engineOf(*old), out.doc.textStyles, out.ctx.dpi, pathFrame.has_value()))));
    }
    // Chaque texte a son propre rang dans Txt2
    const auto had = old ? textIndex(*old) : std::nullopt;
    const bool own = had && state.used.insert(*had).second;
    const size_t index = own ? *had : state.next++;
    if (!own) state.used.insert(index);
    if (index > kMaxTextIndex) return false;
    if (!had || index != *had) {
        if (!made) made = *old;
        setIndex(made->text, index);
    }
    if (changed || !own) state.changed.push_back({index, text, pathFrame, changed ? std::nullopt : had, keepsAlternates && object->path({"0", "9"}) ? *object->path({"0", "9"}) : E()});
    state.any = true;
    if (made) {
        Bytes data = writeTySh(*made);
        if (data.size() > kMaxTySh) return false;
        putBlock(raw, "TySh", std::move(data));
    }
    return true;
}

void finishText(Export& out)
{
    if (!out.texts || !out.texts->any) {
        std::erase_if(out.globals, [](const Block& b) { return b.key == "Txt2"; });
        return;
    }
    TextState& state = *out.texts;
    if (state.changed.empty()) return;
    if (!state.txt2) {
        // Un bloc illisible ne décrit plus ces textes ; sans lui, EngineData suffit, sauf pour les réglages récents
        std::erase_if(out.globals, [](const Block& b) { return b.key == "Txt2"; });
        if (std::none_of(state.changed.begin(), state.changed.end(), [](const auto& e) { return needsTxt2(*e.text); })) return;
    }
    E root = state.txt2 ? *state.txt2 : E::dict({{"98", E::dict({{"0", E::of(14)}})}});
    const auto dict = [](E& parent, const char* key) -> E& {
        if (const E* d = parent.get(key); !d || !d->isDict()) parent.set(key, E::dict());
        return *parent.get(key);
    };
    const auto list = [](E& parent, const char* key) -> std::vector<E>& {
        if (const E* d = parent.get(key); !d || d->type != E::Type::Array) parent.set(key, E::list({}));
        return parent.get(key)->array;
    };
    dict(root, "0");
    dict(root, "1");
    E& resources = *root.get("0");
    dict(resources, "1");
    dict(resources, "8");
    if (!state.txt2) {
        resources.set("6", E::dict({{"0", E::list({txt2ParagraphSheet()})}}));
        root.get("1")->set("0", E::dict({{"2", E::of(0)}})); // les réglages du document, avant ses textes
    }
    std::vector<E>& fonts = list(*resources.get("1"), "0");
    std::vector<E>& frames = list(*resources.get("8"), "0");
    std::vector<E>& objects = list(*root.get("1"), "1");
    const E point = E::dict({{"0", E::dict({{"2", E::dict({{"6", E::list({E::of(-1.0), E::of(-1.0)})}, {"11", E::dict({{"4", E::of(-1)}, {"7", E::of(false)}})}})}})}});
    for (const auto& e : state.changed) {
        if (objects.size() <= e.index) objects.resize(e.index + 1);
        std::optional<E> copy;
        if (e.from && *e.from < objects.size()) copy = objects[*e.from];
        if (copy) {
            objects[e.index] = std::move(*copy);
            continue;
        }
        // Le contour du texte sur tracé appartient à la ressource de cadre du document.
        const size_t frame = e.pathFrame && *e.pathFrame < frames.size() ? *e.pathFrame : frames.size();
        if (frame == frames.size()) frames.push_back(point);
        if (e.text->onPath()) writeTextPath(frames[frame], *e.text->shape);
        objects[e.index] = txt2ObjectFor(*e.text, frame, fonts);
        if (!e.alternates.items.empty()) objects[e.index].get("0")->set("9", e.alternates);
    }
    // La mise en page gardée ailleurs pour d'anciennes versions ne vaut plus pour ces textes
    root.erase("DocumentObjects");
    root.erase("DocumentResources");
    Bytes data = writeEngine(root, true);
    while (data.size() % 4) data.push_back(0);
    putBlock(out.globals, "Txt2", std::move(data));
}

// Un document enregistré avant les limites de la césure les retrouve dans les données gardées de son PSD (PhotoCraft
// legacy_hyphenation.rs) ; sans elles, l'export prendrait celles de départ pour une modification
void restoreHyphenation(Document& doc, const std::map<size_t, int>& settled)
{
    std::shared_ptr<const E> txt2;
    bool read = false;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layers()[static_cast<size_t>(i)];
        const auto known = settled.find(static_cast<size_t>(i));
        const Block* block = l.text && l.psd && (known == settled.end() || known->second < 1) ? typeBlock(l.psd->blocks) : nullptr;
        if (!block) continue;
        const std::vector<CharRun> runs = l.text->charRuns();
        const bool tight = std::ranges::all_of(runs, [](const CharRun& r) { return r.style.tsume == 0; }), plain = l.text->warpStyle == 0;
        std::vector<ParaStyle> styles = l.text->paraStyles();
        const auto unset = [&styles](auto member) { return std::ranges::all_of(styles, [&](const ParaStyle& p) { return p.*member == ParaStyle{}.*member; }); };
        const bool older = known == settled.end(), limits = older && unset(&ParaStyle::hyphenation), spacings = older && unset(&ParaStyle::spacing);
        if (!limits && !spacings && !tight && !plain) continue;
        if (!std::exchange(read, true) && doc.psd) txt2 = parseTxt2(doc.psd->blocks);
        const auto was = parseText(*block->data, txt2.get(), nullptr, doc.resolution);
        if (!was) continue;
        const std::vector<ParaStyle> found = was->text.paraStyles();
        const bool same = was->text.text == l.text->text && found.size() == styles.size();
        const auto take = [&](auto member) {
            // Un texte modifié depuis ne garde que ce que tous ses paragraphes avaient en commun
            if (!same && std::ranges::any_of(found, [&](const ParaStyle& p) { return p.*member != found.front().*member; })) return false;
            if (std::ranges::all_of(found, [&](const ParaStyle& p) { return p.*member == ParaStyle{}.*member; })) return false;
            for (size_t k = 0; k < styles.size(); ++k) styles[k].*member = (same ? found[k] : found.front()).*member;
            return true;
        };
        const bool tookLimits = limits && take(&ParaStyle::hyphenation), tookSpacings = spacings && take(&ParaStyle::spacing);
        const std::vector<CharRun> from = was->text.charRuns();
        const bool tookTsume = tight && std::ranges::any_of(from, [](const CharRun& r) { return r.style.tsume != 0; }) &&
                               (was->text.text == l.text->text || std::ranges::all_of(from, [&](const CharRun& r) { return r.style.tsume == from.front().style.tsume; }));
        const bool tookCylinder = plain && was->text.cylindrical();
        if (!tookLimits && !tookSpacings && !tookTsume && !tookCylinder) continue;
        auto text = std::make_shared<TextContent>(*l.text);
        if (tookLimits || tookSpacings) text->setParaStyles(std::move(styles));
        if (tookTsume)
            for (size_t k = 0; k < from.size(); ++k) {
                const size_t to = k + 1 < from.size() ? from[k + 1].start : std::max(text->text.size(), from[k].start);
                text->restyle(from[k].start, to, [&](CharStyle& s) { s.tsume = from[k].style.tsume; });
            }
        if (tookCylinder) {
            text->warpStyle = was->text.warpStyle;
            text->warpVertical = was->text.warpVertical;
            text->warpBend = was->text.warpBend;
            text->warpHDistort = was->text.warpHDistort;
            text->warpVDistort = was->text.warpVDistort;
            text->cylinder = was->text.cylinder;
        }
        doc.layer(i).text = std::move(text);
    }
}

} // namespace img::psd

std::pair<std::string, std::string> img::fontOfPostScript(const std::string& name) { return psd::fontFromPostScript(name); }
void img::setPostScriptNames(std::function<std::string(const std::string&, const std::string&)> names) { psd::installedNames() = std::move(names); }

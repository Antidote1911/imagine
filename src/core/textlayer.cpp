#include "textlayer.h"
#include "textblock.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace img {

namespace {

// Les n premiers caractères (UTF-8 : on ne coupe pas un caractère)
std::string firstChars(const std::string& s, size_t n)
{
    size_t i = 0;
    for (; i < s.size() && n > 0; --n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        i += c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    }
    return s.substr(0, i);
}

constexpr CharPatch::Field kAllFields[] = {CharPatch::Family, CharPatch::FontStyle, CharPatch::Size, CharPatch::Color, CharPatch::Leading, CharPatch::Tracking,
                                           CharPatch::Kern, CharPatch::HScale, CharPatch::VScale, CharPatch::Shift, CharPatch::Sheet,
                                           CharPatch::Language, CharPatch::Digits, CharPatch::Alternate, CharPatch::Tsume};

bool sameField(const CharStyle& a, const CharStyle& b, CharPatch::Field f)
{
    switch (f) {
    case CharPatch::Family: return a.family == b.family;
    case CharPatch::FontStyle: return a.style == b.style;
    case CharPatch::Size: return a.size == b.size;
    case CharPatch::Color: return a.color == b.color && a.inks == b.inks;
    case CharPatch::Leading: return a.leading == b.leading;
    case CharPatch::Tracking: return a.tracking == b.tracking;
    case CharPatch::Kern: return a.kerning == b.kerning && a.kern == b.kern;
    case CharPatch::HScale: return a.hscale == b.hscale;
    case CharPatch::VScale: return a.vscale == b.vscale;
    case CharPatch::Shift: return a.baselineShift == b.baselineShift;
    case CharPatch::Sheet: return a.charStyle == b.charStyle;
    case CharPatch::Language: return a.language == b.language;
    case CharPatch::Digits: return a.digits == b.digits;
    case CharPatch::Alternate: return a.alternate == b.alternate;
    case CharPatch::Tsume: return a.tsume == b.tsume;
    }
    return true;
}

} // namespace

bool CharStyle::japanese() const
{
    return (language.size() == 2 || (language.size() > 2 && (language[2] == '-' || language[2] == '_'))) && (language[0] == 'j' || language[0] == 'J') &&
           (language[1] == 'a' || language[1] == 'A');
}

std::optional<float> CharStyle::axis(std::string_view tag) const
{
    for (const FontVariation& v : variations)
        if (v.axis == tag) return v.value;
    return std::nullopt;
}

void CharStyle::setAxis(std::string_view tag, std::optional<float> value)
{
    std::erase_if(variations, [&](const FontVariation& v) { return v.axis == tag; });
    if (!value || tag.empty() || !std::isfinite(*value)) return;
    const auto at = std::ranges::find_if(variations, [&](const FontVariation& v) { return v.axis > tag; });
    variations.insert(at, {std::string(tag), *value});
}

void CharPatch::addAxis(std::string_view tag)
{
    if (std::ranges::find(axes, tag) == axes.end()) axes.emplace_back(tag);
}

// Une valeur inchangée à l'affichage garde celle du texte, sans l'arrondi des deux conversions
static float fromShown(float v, float before, double scale) { return v == static_cast<float>(before * scale) ? before : static_cast<float>(v / scale); }

CharStyle CharStyle::shown(double scale, double points) const
{
    CharStyle c = *this;
    c.size = static_cast<float>(size * (scale * points));
    c.leading = static_cast<float>(leading * (scale * points));
    c.baselineShift = static_cast<float>(baselineShift * points);
    return c;
}

void CharPatch::apply(CharStyle& to, double scale, double points) const
{
    if (fields & Family) to.family = value.family;
    if (fields & FontStyle) to.style = value.style;
    if (fields & Size) to.size = fromShown(value.size, to.size, scale * points);
    if (fields & Color) to.color = value.color, to.inks = value.inks;
    if (fields & Leading) to.leading = fromShown(value.leading, to.leading, scale * points);
    if (fields & Tracking) to.tracking = value.tracking;
    if (fields & Kern) {
        to.kerning = value.kerning;
        to.kern = value.kern;
    }
    if (fields & HScale) to.hscale = value.hscale;
    if (fields & VScale) to.vscale = value.vscale;
    if (fields & Shift) to.baselineShift = fromShown(value.baselineShift, to.baselineShift, points);
    if (fields & Sheet) to.charStyle = value.charStyle;
    if (fields & Language) to.language = value.language;
    if (fields & Digits) to.digits = value.digits;
    if (fields & Tsume) to.tsume = value.tsume;
    if (everyAxis) to.variations = value.variations;
    for (const std::string& tag : axes) to.setAxis(tag, value.axis(tag));
    to.styles = static_cast<uint8_t>((to.styles & ~styles) | (value.styles & styles));
    // Kana et Italiques romains ne s'écrivent que dans le texte japonais (PhotoCraft #18312)
    const uint32_t ot = to.japanese() ? openType : openType & ~(CharStyle::Hkna | CharStyle::Ital);
    to.openType = (to.openType & ~ot) | (value.openType & ot);
    to.stylisticSets = (to.stylisticSets & ~stylisticSets) | (value.stylisticSets & stylisticSets);
    if ((openType & CharStyle::Salt) || stylisticSets) to.alternate.reset();
    if (fields & Alternate) to.alternate = value.alternate;
}

CharPatch CharPatch::all(const CharStyle& value)
{
    CharPatch p;
    p.fields = 2 * Tsume - 1;
    p.styles = 0xff;
    p.openType = p.stylisticSets = ~0u;
    p.everyAxis = true;
    p.value = value;
    return p;
}

CharPatch CharPatch::between(const CharStyle& before, const CharStyle& after)
{
    CharPatch p;
    for (const Field f : kAllFields)
        if (!sameField(before, after, f)) p.fields |= f;
    p.styles = before.styles ^ after.styles;
    p.openType = before.openType ^ after.openType;
    p.stylisticSets = before.stylisticSets ^ after.stylisticSets;
    for (const CharStyle* s : {&before, &after})
        for (const FontVariation& v : s->variations)
            if (before.axis(v.axis) != after.axis(v.axis)) p.addAxis(v.axis);
    p.value = after;
    return p;
}

void CharPatch::add(const CharPatch& o)
{
    o.apply(value);
    fields |= o.fields;
    styles |= o.styles;
    openType |= o.openType;
    stylisticSets |= o.stylisticSets;
    everyAxis |= o.everyAxis;
    for (const std::string& tag : o.axes) addAxis(tag);
}

void CharPatch::remove(const CharPatch& o)
{
    fields &= ~o.fields;
    styles = static_cast<uint8_t>(styles & ~o.styles);
    openType &= ~o.openType;
    stylisticSets &= ~o.stylisticSets;
    everyAxis = everyAxis && !o.everyAxis;
    if (o.everyAxis) axes.clear();
    std::erase_if(axes, [&](const std::string& tag) { return std::ranges::find(o.axes, tag) != o.axes.end(); });
    // Kana et Italiques romains attendent le japonais : la langue d'abord, puis leurs bits tels quels
    CharStyle kept;
    apply(kept);
    kept.openType = (kept.openType & ~openType) | (value.openType & openType);
    value = std::move(kept);
}

std::vector<CharRun> TextContent::charRuns() const
{
    std::vector<CharRun> out{{0, firstStyle()}};
    for (const CharRun& r : runs)
        if (r.start > out.back().start && r.start < text.size()) out.push_back(r);
    return out;
}

void TextContent::setCharRuns(std::vector<CharRun> all)
{
    runs.clear();
    if (all.empty()) return;
    firstStyle() = all.front().style;
    for (size_t i = 1; i < all.size(); ++i) {
        if (all[i].start >= text.size()) break;
        if (all[i].style != (runs.empty() ? firstStyle() : runs.back().style)) runs.push_back(std::move(all[i]));
    }
}

const CharStyle& TextContent::styleAt(size_t at) const
{
    const CharStyle* s = &firstStyle();
    for (const CharRun& r : runs) {
        if (r.start > at || r.start >= text.size()) break;
        s = &r.style;
    }
    return *s;
}

void TextContent::restyle(size_t from, size_t to, const std::function<void(CharStyle&)>& fn)
{
    if (text.empty()) {
        runs.clear();
        fn(firstStyle());
        return;
    }
    to = std::min(to, text.size());
    if (from >= to) return;
    const std::vector<CharRun> old = charRuns();
    std::vector<CharRun> out;
    for (size_t i = 0; i < old.size(); ++i) {
        const size_t a = old[i].start, b = i + 1 < old.size() ? old[i + 1].start : text.size();
        const size_t ca = std::clamp(from, a, b), cb = std::clamp(to, a, b);
        if (ca > a) out.push_back(old[i]);
        if (cb > ca) {
            out.push_back({ca, old[i].style});
            fn(out.back().style);
        }
        if (b > cb) out.push_back({cb, old[i].style});
    }
    setCharRuns(std::move(out));
}

size_t TextContent::paragraphAt(size_t byte) const
{
    return static_cast<size_t>(std::count(text.begin(), text.begin() + std::min(byte, text.size()), '\n'));
}

void TextContent::setList(size_t paragraph, List type)
{
    if (listAt(paragraph) == type || paragraph > paragraphAt(text.size())) return;
    if (paragraph >= lists.size()) lists.resize(paragraph + 1);
    lists[paragraph] = type;
    while (!lists.empty() && lists.back() == List::None) lists.pop_back();
}

std::vector<std::string> TextContent::listMarkers() const
{
    std::vector<std::string> markers(lists.size());
    size_t number = 0;
    for (size_t i = 0; i < lists.size(); ++i) {
        const auto type = lists[i];
        if (type == List::Decimal || type == List::LowerAlpha) ++number;
        else number = 0;
        switch (type) {
        case List::None: break;
        case List::Star: markers[i] = "*"; break;
        case List::Dash: markers[i] = "-"; break;
        case List::Bullet: markers[i] = "\xe2\x80\xa2"; break;
        case List::Decimal: markers[i] = std::to_string(number) + "."; break;
        case List::LowerAlpha:
            for (size_t n = number; n; n = (n - 1) / 26) markers[i].push_back(static_cast<char>('a' + (n - 1) % 26));
            std::reverse(markers[i].begin(), markers[i].end());
            markers[i] += ')';
            break;
        }
    }
    return markers;
}

TextContent TextContent::withoutAlternates(bool& lost) const
{
    lost = false;
    TextContent t = *this;
    t.restyle([&](CharStyle& c) {
        if (!c.alternate) return;
        const GlyphAlternate a = *c.alternate;
        c.alternate.reset();
        const int set = a.tag.size() == 4 && a.tag.starts_with("ss") ? (a.tag[2] - '0') * 10 + a.tag[3] - '0' : 0;
        c.stylisticSets = 0;
        c.openType &= ~CharStyle::Salt;
        if (a.value == 1 && a.tag == "salt") c.openType |= CharStyle::Salt;
        else if (a.value == 1 && set >= 1 && set <= 20) c.stylisticSets = 1u << (set - 1);
        else lost = true;
    });
    return t;
}

void TextContent::replaceText(size_t from, size_t to, std::string_view with)
{
    from = std::min(from, text.size());
    to = std::clamp(to, from, text.size());
    const std::vector<CharRun> old = charRuns();
    // La plage qui reçoit le nouveau texte
    CharStyle host = styleAt(from < to || from == 0 ? from : from - 1);
    host.alternate.reset();
    const size_t end = text.size();
    if (!lists.empty()) {
        // Un retour prolonge la liste. Une fusion conserve le style du premier paragraphe.
        const size_t paragraph = paragraphAt(from);
        if (paragraph < lists.size()) {
            const size_t removed = static_cast<size_t>(std::count(text.begin() + from, text.begin() + to, '\n'));
            const size_t added = static_cast<size_t>(std::count(with.begin(), with.end(), '\n'));
            const auto type = lists[paragraph];
            lists.erase(lists.begin() + paragraph + 1, lists.begin() + std::min(lists.size(), paragraph + 1 + removed));
            lists.insert(lists.begin() + paragraph + 1, added, type);
            while (!lists.empty() && lists.back() == List::None) lists.pop_back();
        }
    }
    std::vector<ParaStyle> styles;
    if (!paras.empty()) {
        // De même pour les réglages ; un paragraphe effacé depuis son début laisse les siens à celui qui reste (PhotoCraft)
        styles = paraStyles();
        const size_t paragraph = paragraphAt(from);
        const auto removed = std::count(text.begin() + from, text.begin() + to, '\n'), added = std::count(with.begin(), with.end(), '\n');
        if (removed > 0 && with.empty() && (from == 0 || text[from - 1] == '\n')) styles[paragraph] = styles[paragraph + removed];
        const ParaStyle host = styles[paragraph];
        styles.erase(styles.begin() + paragraph + 1, styles.begin() + paragraph + 1 + removed);
        styles.insert(styles.begin() + paragraph + 1, added, host);
    }
    text.replace(from, to - from, with);
    if (!styles.empty()) setParaStyles(std::move(styles));
    std::vector<CharRun> out;
    for (const CharRun& r : old)
        if (r.start < from) out.push_back(r);
    if (!with.empty()) out.push_back({from, host});
    if (to < end) { // la suite garde ses styles
        const CharStyle* last = &old.front().style;
        for (const CharRun& r : old)
            if (r.start <= to) last = &r.style;
        out.push_back({from + with.size(), *last});
        for (const CharRun& r : old)
            if (r.start > to) out.push_back({r.start - to + from + with.size(), r.style});
    }
    if (out.empty()) out.push_back({0, host}); // tout effacé : le style reste pour la frappe suivante
    out.front().start = 0;
    setCharRuns(std::move(out));
}

CharPatch TextContent::mixed(size_t from, size_t to) const
{
    CharPatch p;
    const CharStyle& first = styleAt(from);
    for (const CharRun& r : runs)
        if (r.start > from && r.start < std::min(to, text.size())) p.add(CharPatch::between(first, r.style));
    return p;
}

void TextContent::takeCharacter(const TextContent& o)
{
    const std::string sheet = charStyle;
    firstStyle() = o.firstStyle();
    charStyle = sheet;
    runs.clear();
    antialias = o.antialias;
}

void TextContent::takeParagraph(const TextContent& o)
{
    restyleParagraphs([p = ParaPatch::all(o.firstPara())](ParaStyle& s) { p.apply(s); });
}

void TextContent::resetParagraphs(size_t from, size_t to)
{
    restyleParagraphs(from, to, [p = ParaPatch{ParaPatch::kSettings & ~uint32_t{ParaPatch::AutoLeading}, {}}](ParaStyle& s) { p.apply(s); });
    const auto [a, b] = paragraphsIn(from, to);
    for (size_t i = a; i <= b && i < lists.size(); ++i) lists[i] = List::None;
    while (!lists.empty() && lists.back() == List::None) lists.pop_back();
}

std::vector<ParaStyle> TextContent::paraStyles() const
{
    const size_t count = paragraphAt(text.size()) + 1;
    std::vector<ParaStyle> out;
    out.reserve(count);
    for (size_t i = 0; i < count; ++i) out.push_back(paraAt(i));
    return out;
}

void TextContent::setParaStyles(std::vector<ParaStyle> all)
{
    paras.clear();
    if (all.empty()) return;
    firstPara() = all.front();
    if (std::all_of(all.begin(), all.end(), [&](const ParaStyle& p) { return p == all.front(); })) return;
    paras.assign(std::make_move_iterator(all.begin() + 1), std::make_move_iterator(all.end()));
}

std::pair<size_t, size_t> TextContent::paragraphsIn(size_t from, size_t to) const
{
    from = std::min(from, text.size());
    to = std::clamp(to, from, text.size());
    if (from == to) return {paragraphAt(from), paragraphAt(from)};
    // Tout le texte : aussi le paragraphe vide après un dernier retour (PhotoCraft #26175)
    return {paragraphAt(from), paragraphAt(from == 0 && to == text.size() ? to : to - 1)};
}

void TextContent::restyleParagraphs(size_t from, size_t to, const std::function<void(ParaStyle&)>& fn)
{
    std::vector<ParaStyle> all = paraStyles();
    const auto [a, b] = paragraphsIn(from, to);
    for (size_t i = a; i <= b; ++i) fn(all[i]);
    setParaStyles(std::move(all));
}

uint32_t TextContent::mixedParagraphs(size_t from, size_t to) const
{
    uint32_t fields = 0;
    if (paras.empty()) return fields;
    const auto [a, b] = paragraphsIn(from, to);
    for (size_t i = a + 1; i <= b; ++i) fields |= ParaPatch::between(paraAt(a), paraAt(i)).fields;
    return fields;
}

ParaStyle ParaStyle::scaled(double k) const
{
    ParaStyle p = *this;
    for (float* v : {&p.indentLeft, &p.indentRight, &p.indentFirst, &p.spaceBefore, &p.spaceAfter}) *v = static_cast<float>(*v * k);
    return p;
}

void ParaPatch::apply(ParaStyle& to, double points) const
{
    if (fields & Alignment) {
        to.align = value.align;
        to.justify = value.justify;
    }
    if (fields & IndentLeft) to.indentLeft = fromShown(value.indentLeft, to.indentLeft, points);
    if (fields & IndentRight) to.indentRight = fromShown(value.indentRight, to.indentRight, points);
    if (fields & IndentFirst) to.indentFirst = fromShown(value.indentFirst, to.indentFirst, points);
    if (fields & SpaceBefore) to.spaceBefore = fromShown(value.spaceBefore, to.spaceBefore, points);
    if (fields & SpaceAfter) to.spaceAfter = fromShown(value.spaceAfter, to.spaceAfter, points);
    if (fields & Hyphenate) to.hyphenate = value.hyphenate;
    if (fields & Direction) to.direction = value.direction;
    if (fields & AutoLeading) to.autoLeading = value.autoLeading;
    if (fields & HyphenWordSize) to.hyphenation.wordSize = value.hyphenation.wordSize;
    if (fields & HyphenAfterFirst) to.hyphenation.afterFirst = value.hyphenation.afterFirst;
    if (fields & HyphenBeforeLast) to.hyphenation.beforeLast = value.hyphenation.beforeLast;
    if (fields & HyphenLimit) to.hyphenation.limit = value.hyphenation.limit;
    if (fields & HyphenZone) to.hyphenation.zone = value.hyphenation.zone;
    if (fields & HyphenCapitalized) to.hyphenation.capitalized = value.hyphenation.capitalized;
    if (fields & Spacings) to.spacing = value.spacing;
    if (fields & Hanging) to.hangingPunctuation = value.hangingPunctuation;
    if (fields & Sheet) to.paraStyle = value.paraStyle;
}

ParaPatch ParaPatch::between(const ParaStyle& a, const ParaStyle& b)
{
    ParaPatch p;
    p.value = b;
    if (a.align != b.align || a.justify != b.justify) p.fields |= Alignment;
    if (a.indentLeft != b.indentLeft) p.fields |= IndentLeft;
    if (a.indentRight != b.indentRight) p.fields |= IndentRight;
    if (a.indentFirst != b.indentFirst) p.fields |= IndentFirst;
    if (a.spaceBefore != b.spaceBefore) p.fields |= SpaceBefore;
    if (a.spaceAfter != b.spaceAfter) p.fields |= SpaceAfter;
    if (a.hyphenate != b.hyphenate) p.fields |= Hyphenate;
    if (a.direction != b.direction) p.fields |= Direction;
    if (a.autoLeading != b.autoLeading) p.fields |= AutoLeading;
    if (a.hyphenation.wordSize != b.hyphenation.wordSize) p.fields |= HyphenWordSize;
    if (a.hyphenation.afterFirst != b.hyphenation.afterFirst) p.fields |= HyphenAfterFirst;
    if (a.hyphenation.beforeLast != b.hyphenation.beforeLast) p.fields |= HyphenBeforeLast;
    if (a.hyphenation.limit != b.hyphenation.limit) p.fields |= HyphenLimit;
    if (a.hyphenation.zone != b.hyphenation.zone) p.fields |= HyphenZone;
    if (a.hyphenation.capitalized != b.hyphenation.capitalized) p.fields |= HyphenCapitalized;
    if (a.spacing != b.spacing) p.fields |= Spacings;
    if (a.hangingPunctuation != b.hangingPunctuation) p.fields |= Hanging;
    if (a.paraStyle != b.paraStyle) p.fields |= Sheet;
    return p;
}

void ParaPatch::add(const ParaPatch& o)
{
    o.apply(value);
    fields |= o.fields;
}

void ParaPatch::remove(uint32_t gone)
{
    fields &= ~gone;
    ParaStyle kept;
    apply(kept);
    value = std::move(kept);
}

ParaPatch ParaPatch::all(const ParaStyle& value) { return {kSettings, value}; }

// Les lignes du texte sans leurs blancs, les vides sautées, réunies par separator ; 63 caractères au plus
static std::string joinedLines(const std::string& text, const char* separator)
{
    std::string all;
    const std::string forced = "\u2028"; // retour forcé
    for (size_t at = 0; at <= text.size();) {
        size_t end = std::min(text.find('\n', at), text.size()), skip = 1;
        if (const size_t f = text.find(forced, at); f < end) {
            end = f;
            skip = forced.size();
        }
        const char* blanks = " \t\r";
        const size_t a = text.find_first_not_of(blanks, at);
        if (a < end) {
            if (!all.empty()) all += separator;
            all += text.substr(a, text.find_last_not_of(blanks, end - 1) + 1 - a);
        }
        at = end + skip;
    }
    return firstChars(all, 63);
}

// Une espace à la place de chaque fin de ligne (PhotoCraft #32910)
std::string TextContent::layerName() const
{
    const std::string name = joinedLines(text, " ");
    return name.empty() ? "Calque de texte" : name;
}

bool TextContent::namedByText(const std::string& name) const
{
    // Et les règles d'avant : les lignes collées, la première seule. Un nom tiré d'elles suit encore le texte
    return name == layerName() || (!name.empty() && name == joinedLines(text, "")) || name == firstChars(text.substr(0, text.find('\n')), 30);
}

double TextContent::shownScale() const
{
    const double s = std::hypot(m[2], m[3]);
    return std::isfinite(s) && s > 1e-3 ? s : 1;
}

void TextContent::showCharacterOf(const TextContent& layer)
{
    const double s = layer.shownScale();
    takeCharacter(layer);
    size = static_cast<float>(layer.size * s);
    leading = static_cast<float>(layer.leading * s);
}

void TextContent::takeShownCharacter(const TextContent& shown)
{
    CharPatch p = CharPatch::all(shown);
    p.fields &= ~CharPatch::Sheet;
    restyle([&, s = shownScale()](CharStyle& c) { p.apply(c, s); });
    antialias = shown.antialias;
}

void TextContent::scaleLengths(double k)
{
    if (k == 1) return;
    restyle([k](CharStyle& c) { c = c.shown(1, k); });
    restyleParagraphs([k](ParaStyle& p) { p = p.scaled(k); });
}

void TextContent::transform(const std::array<double, 6>& b)
{
    const std::array<double, 6> a = m;
    m = {b[0] * a[0] + b[2] * a[1], b[1] * a[0] + b[3] * a[1], b[0] * a[2] + b[2] * a[3], b[1] * a[2] + b[3] * a[3],
         b[0] * a[4] + b[2] * a[5] + b[4], b[1] * a[4] + b[3] * a[5] + b[5]};
}

std::optional<std::pair<double, double>> TextContent::unmap(double x, double y) const
{
    const double det = m[0] * m[3] - m[2] * m[1];
    if (std::abs(det) < 1e-12) return std::nullopt;
    const double dx = x - m[4], dy = y - m[5];
    return std::pair{(m[3] * dx - m[2] * dy) / det, (-m[1] * dx + m[0] * dy) / det};
}

namespace {

void put32(std::vector<uint8_t>& o, uint32_t v)
{
    for (int i = 0; i < 4; ++i) o.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

void putF(std::vector<uint8_t>& o, float v)
{
    uint32_t b;
    std::memcpy(&b, &v, 4);
    put32(o, b);
}

void putD(std::vector<uint8_t>& o, double v)
{
    uint64_t b;
    std::memcpy(&b, &v, 8);
    for (int i = 0; i < 8; ++i) o.push_back(static_cast<uint8_t>(b >> (8 * i)));
}

void putS(std::vector<uint8_t>& o, const std::string& s)
{
    put32(o, static_cast<uint32_t>(s.size()));
    o.insert(o.end(), s.begin(), s.end());
}

} // namespace

DynamicText DynamicText::normalized() const
{
    DynamicText d = of(layout);
    if (layout != Layout::Block) {
        d.position = position;
        d.reverse = reverse;
        return d;
    }
    if (std::isfinite(wordSpacing)) d.wordSpacing = std::clamp(wordSpacing, 0.0, kMaxWord);
    if (std::isfinite(lineSpacing)) d.lineSpacing = std::clamp(lineSpacing, 0.0, kMaxLine);
    return d;
}

bool TextContent::drawsCylinder() const
{
    return cylindrical() && cylinder && (*cylinder)[2] > (*cylinder)[0] &&
           std::ranges::all_of(*cylinder, [](double v) { return std::abs(v) <= 1e7; });
}

bool TextContent::drawsBlock() const
{
    if (!dynamic || dynamic->layout != DynamicText::Layout::Block || !box || onPath() || text.empty() || text.size() > block::kMaxText) return false;
    // Fins de paragraphe et retours dans un paragraphe
    size_t lines = 1;
    for (size_t i = 0; i < text.size(); ++i) {
        const std::string_view at = std::string_view(text).substr(i, 3);
        lines += text[i] == '\n' || text[i] == '\v' || text[i] == '\f' || at == "\xE2\x80\xA8" || at == "\xE2\x80\xA9" || at.starts_with("\xC2\x85");
    }
    return lines <= block::kMaxLines;
}

// Un fichier d'avant n'a pas dit que les variantes contextuelles étaient éteintes : sans ce bit, elles sont allumées
constexpr uint32_t kCaltOff = 1u << 20;
static uint32_t storedOpenType(uint32_t bits) { return bits & CharStyle::Calt ? bits : bits | kCaltOff; }
static uint32_t readOpenType(uint32_t v) { return v & kCaltOff ? v & 0xfffff & ~uint32_t{CharStyle::Calt} : (v & 0xfffff) | CharStyle::Calt; }

std::vector<uint8_t> encodeText(const TextContent& t)
{
    std::vector<uint8_t> o;
    // version (2 : réglages du panneau Caractère à la fin ; 3 : puis ceux du panneau Paragraphe ; 4 : OpenType ; 5 : déformation ; 6 : styles ;
    // 7 : crénage manuel et plages ; 8 : langues ; 9 : chiffres). La 7, la 8 ou la 9 seulement quand il le faut : un texte
    // d'un seul style sans langue reste lisible partout
    const std::vector<CharRun> all = t.charRuns();
    const bool digits = std::any_of(all.begin(), all.end(), [](const CharRun& r) { return r.style.digits != CharStyle::Digits::AsTyped; });
    const bool languages = digits || std::any_of(all.begin(), all.end(), [](const CharRun& r) { return !r.style.language.empty(); });
    const bool ranges = all.size() > 1 || t.kern != 0 || languages;
    const bool variations = std::any_of(all.begin(), all.end(), [](const CharRun& r) { return !r.style.variations.empty(); });
    const std::vector<ParaStyle> styles = t.paraStyles();
    const bool directions = std::any_of(styles.begin(), styles.end(), [](const ParaStyle& p) { return p.direction != ParaStyle::Direction::Auto; });
    put32(o, digits ? 9 : languages ? 8 : ranges ? 7 : 6);
    putS(o, t.text);
    putS(o, t.family);
    putS(o, t.style);
    putF(o, t.size);
    for (float v : t.color) putF(o, v);
    o.push_back(static_cast<uint8_t>(t.align));
    o.push_back(static_cast<uint8_t>(t.antialias));
    o.push_back(static_cast<uint8_t>((t.vertical ? 1 : 0) | (t.box ? 2 : 0) | (t.fractionalWidths ? 0 : 4) | (t.lists.empty() ? 0 : 8) | (variations ? 16 : 0) | (t.paras.empty() ? 0 : 32) | (directions ? 64 : 0) | (t.shape ? 128 : 0)));
    putD(o, t.boxW);
    putD(o, t.boxH);
    for (double v : t.m) putD(o, v);
    putF(o, t.leading);
    put32(o, static_cast<uint32_t>(t.tracking));
    o.push_back(static_cast<uint8_t>(t.kerning));
    putF(o, t.hscale);
    putF(o, t.vscale);
    putF(o, t.baselineShift);
    o.push_back(t.styles);
    o.push_back(static_cast<uint8_t>(t.justify));
    for (float v : {t.indentLeft, t.indentRight, t.indentFirst, t.spaceBefore, t.spaceAfter}) putF(o, v);
    o.push_back(t.hyphenate ? 1 : 0);
    put32(o, storedOpenType(t.openType));
    put32(o, t.stylisticSets);
    o.push_back(t.warpStyle);
    o.push_back(t.warpVertical ? 1 : 0);
    for (float v : {t.warpBend, t.warpHDistort, t.warpVDistort}) putF(o, v);
    putS(o, t.charStyle);
    putS(o, t.paraStyle);
    if (ranges) {
        put32(o, static_cast<uint32_t>(t.kern));
        put32(o, static_cast<uint32_t>(all.size() - 1));
        for (size_t i = 1; i < all.size(); ++i) {
            const CharStyle& c = all[i].style;
            put32(o, static_cast<uint32_t>(all[i].start));
            putS(o, c.family);
            putS(o, c.style);
            for (float v : {c.size, c.color[0], c.color[1], c.color[2], c.leading, c.hscale, c.vscale, c.baselineShift}) putF(o, v);
            put32(o, static_cast<uint32_t>(c.tracking));
            o.push_back(static_cast<uint8_t>(c.kerning));
            put32(o, static_cast<uint32_t>(c.kern));
            o.push_back(c.styles);
            put32(o, storedOpenType(c.openType));
            put32(o, c.stylisticSets);
            putS(o, c.charStyle);
        }
        if (languages)
            for (const CharRun& r : all) putS(o, r.style.language);
        if (digits)
            for (const CharRun& r : all) o.push_back(static_cast<uint8_t>(r.style.digits));
    }
    // Extension facultative après les attributs des caractères. Les anciens lecteurs ignorent cette fin de bloc.
    if (!t.lists.empty()) {
        put32(o, static_cast<uint32_t>(t.lists.size()));
        for (auto list : t.lists) o.push_back(static_cast<uint8_t>(list));
    }
    // De même pour les axes des polices variables, plage par plage
    if (variations)
        for (const CharRun& r : all) {
            put32(o, static_cast<uint32_t>(r.style.variations.size()));
            for (const FontVariation& v : r.style.variations) {
                putS(o, v.axis);
                putF(o, v.value);
            }
        }
    // Et pour les réglages du deuxième paragraphe et des suivants
    if (!t.paras.empty()) {
        put32(o, static_cast<uint32_t>(styles.size() - 1));
        for (size_t i = 1; i < styles.size(); ++i) {
            const ParaStyle& p = styles[i];
            o.push_back(static_cast<uint8_t>(p.align));
            o.push_back(static_cast<uint8_t>(p.justify));
            for (float v : {p.indentLeft, p.indentRight, p.indentFirst, p.spaceBefore, p.spaceAfter}) putF(o, v);
            o.push_back(p.hyphenate ? 1 : 0);
            putS(o, p.paraStyle);
        }
    }
    if (directions) // un sens par paragraphe, ou un seul s'ils sont tous pareils
        for (size_t i = 0; i < (t.paras.empty() ? 1 : styles.size()); ++i) o.push_back(static_cast<uint8_t>(styles[i].direction));
    // Et pour le tracé ou la forme
    if (t.shape) {
        const TextShape& s = *t.shape;
        o.push_back(static_cast<uint8_t>((s.area ? 1 : 0) | (s.end ? 2 : 0) | (s.flip ? 4 : 0) | (s.path.rule == FillRule::EvenOdd ? 8 : 0) | (s.lowerHalf ? 16 : 0)));
        putD(o, s.start);
        if (s.end) putD(o, *s.end);
        put32(o, static_cast<uint32_t>(s.path.subpaths.size()));
        for (const Subpath& p : s.path.subpaths) {
            o.push_back(p.closed ? 1 : 0);
            o.push_back(static_cast<uint8_t>(p.op));
            put32(o, static_cast<uint32_t>(p.knots.size()));
            for (const Knot& k : p.knots) {
                for (const PathPoint& q : {k.anchor, k.in, k.out}) putD(o, q.x), putD(o, q.y);
                o.push_back(k.smooth ? 1 : 0);
            }
        }
    }
    // Texte dynamique : sa présence au bout suffit, les anciens lecteurs l'ignorent. Les encres le suivent ; sans texte
    // dynamique, une disposition inconnue (255), que tous les lecteurs écartent, tient sa place. Les variantes viennent après les encres,
    // toutes absentes s'il le faut, puis l'interlignage automatique des paragraphes s'il n'est pas de 120 %, et les limites de
    // leur césure si elles ne sont pas celles de départ, leurs espacements et leur ponctuation marginale, et l'écart des tabulations
    // d'un texte qui en a, de même
    const bool inks = std::any_of(all.begin(), all.end(), [](const CharRun& r) { return r.style.exactInks() != nullptr; });
    const bool alternates = std::any_of(all.begin(), all.end(), [](const CharRun& r) { return r.style.alternate.has_value(); });
    const bool leadings = std::any_of(styles.begin(), styles.end(), [](const ParaStyle& p) { return p.autoLeading != ParaStyle::kAutoLeading; });
    // Puis le Tsume des caractères, et les valeurs d'un texte en Cylindre ; l'écart des tabulations, nul s'il n'y a rien à dire
    const bool cylinder = t.cylindrical() && t.cylinder;
    const bool tight = cylinder || std::any_of(all.begin(), all.end(), [](const CharRun& r) { return r.style.tsume != 0; });
    const bool spread = t.text.find('\t') != std::string::npos && t.tabs.every != TextContent::TabStop::kBefore, tabs = spread || tight;
    const bool hanging = tabs || std::any_of(styles.begin(), styles.end(), [](const ParaStyle& p) { return p.hangingPunctuation; });
    const bool spacings = hanging || std::any_of(styles.begin(), styles.end(), [](const ParaStyle& p) { return p.spacing != ParaStyle::Spacing{}; });
    const bool limits = spacings || std::any_of(styles.begin(), styles.end(), [](const ParaStyle& p) { return p.hyphenation != ParaStyle::Hyphenation{}; });
    if (t.dynamic || inks || alternates || leadings || limits) {
        const DynamicText d = t.dynamic.value_or(DynamicText{});
        o.push_back(t.dynamic ? static_cast<uint8_t>(d.layout) : 255);
        o.push_back(static_cast<uint8_t>(d.position));
        o.push_back(d.reverse ? 1 : 0);
        putD(o, d.wordSpacing);
        putD(o, d.lineSpacing);
    }
    if (inks || alternates || leadings || limits)
        for (const CharRun& r : all) {
            const auto* k = r.style.exactInks();
            o.push_back(k ? 1 : 0);
            for (size_t i = 0; k && i < 4; ++i) putF(o, (*k)[i]);
        }
    if (alternates || leadings || limits)
        for (const CharRun& r : all) {
            o.push_back(r.style.alternate ? 1 : 0);
            if (!r.style.alternate) continue;
            putS(o, r.style.alternate->tag);
            put32(o, static_cast<uint32_t>(r.style.alternate->value));
        }
    if (leadings || limits)
        for (size_t i = 0; i < (t.paras.empty() ? 1 : styles.size()); ++i) putF(o, styles[i].autoLeading);
    if (limits)
        for (size_t i = 0; i < (t.paras.empty() ? 1 : styles.size()); ++i) {
            const ParaStyle::Hyphenation& h = styles[i].hyphenation;
            for (const int v : {h.wordSize, h.afterFirst, h.beforeLast, h.limit}) put32(o, static_cast<uint32_t>(v));
            putF(o, h.zone);
            o.push_back(h.capitalized ? 1 : 0);
        }
    if (spacings)
        for (size_t i = 0; i < (t.paras.empty() ? 1 : styles.size()); ++i)
            for (const auto& r : {styles[i].spacing.word, styles[i].spacing.letter, styles[i].spacing.glyph})
                for (const float v : {r.least, r.ideal, r.most}) putF(o, v);
    if (hanging)
        for (size_t i = 0; i < (t.paras.empty() ? 1 : styles.size()); ++i) o.push_back(styles[i].hangingPunctuation ? 1 : 0);
    if (tabs) putF(o, spread ? t.tabs.every : 0);
    if (tight)
        for (const CharRun& r : all) putF(o, r.style.tsume);
    if (cylinder)
        for (const double v : *t.cylinder) putD(o, v);
    return o;
}

std::optional<TextContent> decodeText(const uint8_t* p, size_t size)
{
    const uint8_t* end = p + size;
    bool ok = true;
    const auto u8 = [&]() -> uint8_t {
        if (p >= end) {
            ok = false;
            return 0;
        }
        return *p++;
    };
    const auto u32 = [&]() -> uint32_t {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(u8()) << (8 * i);
        return v;
    };
    const auto f32 = [&]() {
        const uint32_t b = u32();
        float v;
        std::memcpy(&v, &b, 4);
        return std::isfinite(v) ? v : 0.f;
    };
    const auto f64 = [&]() {
        uint64_t b = 0;
        for (int i = 0; i < 8; ++i) b |= static_cast<uint64_t>(u8()) << (8 * i);
        double v;
        std::memcpy(&v, &b, 8);
        return std::isfinite(v) ? v : 0.0;
    };
    const auto str = [&]() {
        const uint32_t n = u32();
        if (!ok || n > static_cast<size_t>(end - p)) {
            ok = false;
            return std::string();
        }
        std::string s(reinterpret_cast<const char*>(p), n);
        p += n;
        return s;
    };
    const auto spacing = [&](ParaStyle& s) { // retraits, espaces et césure
        for (float* v : {&s.indentLeft, &s.indentRight, &s.indentFirst, &s.spaceBefore, &s.spaceAfter}) *v = std::clamp(f32(), -10000.f, 10000.f);
        s.hyphenate = u8() != 0;
    };
    const uint32_t version = u32();
    if (version < 1 || version > 9) return std::nullopt;
    TextContent t;
    t.text = str();
    t.family = str();
    t.style = str();
    t.size = f32();
    for (float& v : t.color) v = f32();
    t.align = static_cast<TextContent::Align>(std::min<uint8_t>(u8(), 2));
    t.antialias = static_cast<TextContent::AntiAlias>(std::min<uint8_t>(u8(), 6));
    const uint8_t flags = u8();
    t.vertical = flags & 1;
    t.box = flags & 2;
    t.fractionalWidths = !(flags & 4); // le bit était libre, les anciens fichiers gardent les avances exactes
    t.boxW = f64();
    t.boxH = f64();
    for (double& v : t.m) v = f64();
    if (version >= 2) {
        t.leading = std::clamp(f32(), 0.f, 10000.f);
        t.tracking = std::clamp(static_cast<int32_t>(u32()), -1000, 10000);
        t.kerning = static_cast<TextContent::Kerning>(std::min<uint8_t>(u8(), 2));
        t.hscale = std::clamp(f32(), 0.f, 1000.f);
        t.vscale = std::clamp(f32(), 0.f, 1000.f);
        t.baselineShift = std::clamp(f32(), -10000.f, 10000.f);
        t.styles = u8();
        if (t.vscale <= 0) t.vscale = 100;
    }
    if (version >= 3) {
        t.justify = static_cast<TextContent::Justify>(std::min<uint8_t>(u8(), 4));
        spacing(t);
    }
    if (version >= 4) {
        t.openType = readOpenType(u32());
        t.stylisticSets = u32() & 0xfffff;
    }
    if (version >= 5) {
        t.warpStyle = u8();
        if (t.warpStyle == 1 || t.warpStyle > TextContent::kCylinder) t.warpStyle = 0; // pas de déformation personnalisée sur un texte
        t.warpVertical = u8() != 0;
        for (float* v : {&t.warpBend, &t.warpHDistort, &t.warpVDistort}) *v = std::clamp(f32(), -100.f, 100.f);
    }
    if (version >= 6) {
        t.charStyle = str();
        t.paraStyle = str();
    }
    if (version >= 7) {
        const auto kern = [&] { return std::clamp(static_cast<int32_t>(u32()), -1000, 10000); };
        t.kern = kern();
        const uint32_t count = u32();
        if (!ok || count > static_cast<size_t>(end - p)) return std::nullopt;
        for (uint32_t i = 0; i < count; ++i) {
            CharRun r;
            CharStyle& c = r.style;
            r.start = u32();
            c.family = str();
            c.style = str();
            c.size = f32();
            for (float& v : c.color) v = f32();
            c.leading = std::clamp(f32(), 0.f, 10000.f);
            c.hscale = std::clamp(f32(), 0.f, 1000.f);
            c.vscale = std::clamp(f32(), 0.f, 1000.f);
            if (c.vscale <= 0) c.vscale = 100;
            c.baselineShift = std::clamp(f32(), -10000.f, 10000.f);
            c.tracking = kern();
            c.kerning = static_cast<CharStyle::Kerning>(std::min<uint8_t>(u8(), 2));
            c.kern = kern();
            c.styles = u8();
            c.openType = readOpenType(u32());
            c.stylisticSets = u32() & 0xfffff;
            c.charStyle = str();
            const size_t before = t.runs.empty() ? 0 : t.runs.back().start;
            if (!ok || c.size <= 0 || c.size > 10000 || r.start <= before || r.start >= t.text.size()) return std::nullopt;
            t.runs.push_back(std::move(r));
        }
    }
    if (version >= 8) {
        t.language = str();
        for (CharRun& r : t.runs) r.style.language = str();
    }
    if (version >= 9) {
        const auto digit = [&] { return static_cast<CharStyle::Digits>(std::min<uint8_t>(u8(), static_cast<uint8_t>(CharStyle::Digits::Persian))); };
        t.digits = digit();
        for (CharRun& r : t.runs) r.style.digits = digit();
    }
    if (flags & 8) {
        const size_t count = u32();
        if (!ok || count > static_cast<size_t>(end - p) || count > t.paragraphAt(t.text.size()) + 1) return std::nullopt;
        t.lists.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            const uint8_t list = u8();
            if (list > static_cast<uint8_t>(TextContent::List::Bullet)) return std::nullopt;
            t.lists.push_back(static_cast<TextContent::List>(list));
        }
    }
    if (flags & 16) {
        const auto axes = [&](CharStyle& c) {
            const uint32_t count = u32();
            if (!ok || count > static_cast<size_t>(end - p) / 8) return ok = false;
            for (uint32_t i = 0; i < count && ok; ++i) {
                const std::string tag = str();
                c.setAxis(tag, f32());
            }
            return ok;
        };
        if (!axes(t.firstStyle())) return std::nullopt;
        for (CharRun& r : t.runs)
            if (!axes(r.style)) return std::nullopt;
    }
    if (flags & 32) {
        const size_t count = u32();
        if (!ok || count > static_cast<size_t>(end - p) / 27 || count != t.paragraphAt(t.text.size())) return std::nullopt;
        t.paras.reserve(count);
        for (size_t i = 0; i < count; ++i) {
            ParaStyle s;
            s.align = static_cast<ParaStyle::Align>(std::min<uint8_t>(u8(), 2));
            s.justify = static_cast<ParaStyle::Justify>(std::min<uint8_t>(u8(), 4));
            spacing(s);
            s.paraStyle = str();
            t.paras.push_back(std::move(s));
        }
    }
    if (flags & 64) {
        const auto direction = [&] { return static_cast<ParaStyle::Direction>(std::min<uint8_t>(u8(), 2)); };
        t.direction = direction();
        for (ParaStyle& s : t.paras) s.direction = direction();
    }
    if (flags & 128) {
        TextShape s;
        const uint8_t bits = u8();
        s.area = bits & 1;
        s.flip = bits & 4;
        s.lowerHalf = bits & 16;
        s.path.rule = bits & 8 ? FillRule::EvenOdd : FillRule::NonZero;
        s.start = f64();
        if (bits & 2) s.end = f64();
        const uint32_t subpaths = u32();
        if (!ok || subpaths == 0 || subpaths > static_cast<size_t>(end - p) / 6) return std::nullopt;
        for (uint32_t i = 0; i < subpaths; ++i) {
            Subpath sub;
            sub.closed = u8() != 0;
            sub.op = static_cast<PathOp>(std::min<uint8_t>(u8(), 4));
            const uint32_t knots = u32();
            if (!ok || knots > static_cast<size_t>(end - p) / 49) return std::nullopt;
            sub.knots.reserve(knots);
            for (uint32_t k = 0; k < knots; ++k) {
                Knot q;
                for (PathPoint* v : {&q.anchor, &q.in, &q.out}) v->x = f64(), v->y = f64();
                q.smooth = u8() != 0;
                sub.knots.push_back(q);
            }
            s.path.subpaths.push_back(std::move(sub));
        }
        if (s.area != t.box) return std::nullopt;
        t.shape = std::move(s);
    }
    float tabs = TextContent::TabStop::kBefore;
    if (ok && end - p >= 19) {
        DynamicText d;
        const uint8_t layout = u8(), position = u8();
        d.reverse = u8() != 0;
        d.wordSpacing = f64();
        d.lineSpacing = f64();
        d.layout = static_cast<DynamicText::Layout>(layout);
        d.position = static_cast<DynamicText::Position>(position);
        if (layout <= static_cast<uint8_t>(DynamicText::Layout::Bow) && position <= static_cast<uint8_t>(DynamicText::Position::Below)) t.dynamic = d;
        const auto inks = [&](CharStyle& c) {
            if (!u8()) return;
            std::array<float, 4> k{};
            for (float& v : k) v = std::clamp(f32(), 0.f, 1.f);
            c.setInks(k);
        };
        if (p < end) {
            inks(t);
            for (CharRun& r : t.runs) inks(r.style);
        }
        const auto alternate = [&](CharStyle& c) {
            if (!u8()) return;
            GlyphAlternate a;
            a.tag = str();
            const uint32_t value = u32();
            const bool known = a.tag.size() == 4 && std::ranges::all_of(a.tag, [](char ch) { return ch >= ' ' && ch <= '~'; });
            if (!known || value < 1 || value > 65535) ok = false;
            else a.value = static_cast<int>(value), c.alternate = std::move(a);
        };
        if (ok && p < end) {
            alternate(t);
            for (CharRun& r : t.runs) alternate(r.style);
        }
        const auto automatic = [&](ParaStyle& s) { s.autoLeading = std::clamp(f32(), 0.f, ParaStyle::kMaxAutoLeading); };
        if (ok && p < end) {
            automatic(t);
            for (ParaStyle& s : t.paras) automatic(s);
        }
        const auto limits = [&](ParaStyle& s) {
            ParaStyle::Hyphenation& h = s.hyphenation;
            for (int* v : {&h.wordSize, &h.afterFirst, &h.beforeLast, &h.limit}) *v = static_cast<int>(std::min<uint32_t>(u32(), ParaStyle::Hyphenation::kMost));
            h.zone = std::max(f32(), 0.f);
            h.capitalized = u8() != 0;
        };
        if (ok && p < end) {
            limits(t);
            for (ParaStyle& s : t.paras) limits(s);
        }
        const auto spacing = [&](ParaStyle& s) {
            for (auto* r : {&s.spacing.word, &s.spacing.letter, &s.spacing.glyph})
                for (float* v : {&r->least, &r->ideal, &r->most}) *v = f32();
        };
        if (ok && p < end) {
            spacing(t);
            for (ParaStyle& s : t.paras) spacing(s);
        }
        if (ok && p < end) {
            t.hangingPunctuation = u8() != 0;
            for (ParaStyle& s : t.paras) s.hangingPunctuation = u8() != 0;
        }
        if (const float every = ok && p < end ? f32() : 0; every > 0) tabs = every;
        if (ok && p < end) {
            t.tsume = std::clamp(f32(), 0.f, 1.f);
            for (CharRun& r : t.runs) r.style.tsume = std::clamp(f32(), 0.f, 1.f);
        }
        if (ok && p < end && t.cylindrical()) {
            t.cylinder.emplace();
            for (double& v : *t.cylinder) v = f64();
        }
    }
    if (!ok || t.size <= 0 || t.size > 10000) return std::nullopt;
    if (t.text.find('\t') != std::string::npos) t.tabs.every = tabs;
    return t;
}

} // namespace img

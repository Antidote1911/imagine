#include "textrender.h"
#include "hyphenation.h"
#include "opentype.h"
#include "toolcolor.h"

#include "core/nativepixels.h"
#include "core/paintnative.h"
#include "core/parallel.h"
#include "core/textblock.h"
#include "core/warp.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QImage>
#include <QGlyphRun>
#include <QHash>
#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QtEndian>
#include <QTextBoundaryFinder>
#include <QTransform>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <tuple>

Q_GUI_EXPORT int qt_defaultDpiY(); // résolution par défaut des polices de Qt (sans surface)

namespace {

using Span = TextLayoutInfo::Span;

// Surface de 72 ppp : une taille en points y vaut autant de pixels, comme dans Photoshop à 72 ppp
QPaintDevice* device72()
{
    // Le rendu des aperçus de police se fait aussi sur un fil de travail.
    thread_local QImage im = [] {
        QImage i(1, 1, QImage::Format_ARGB32_Premultiplied);
        i.setDotsPerMeterX(2835);
        i.setDotsPerMeterY(2835);
        return i;
    }();
    return &im;
}

// Qt n'applique pas l'espacement absolu des lettres quand la mise en page reçoit une surface : avec une approche, la
// mise en page se fait sans surface, à la résolution par défaut de Qt, avec un corps converti pour donner les mêmes
// pixels qu'à 72 ppp
QFont layoutFont(const QFont& f)
{
    QFont g(f);
    g.setPointSizeF(f.pointSizeF() * 72.0 / qt_defaultDpiY());
    return g;
}

QTransform matrixOf(const img::TextContent& t) { return QTransform(t.m[0], t.m[1], t.m[2], t.m[3], t.m[4], t.m[5]); }

// Exposant et indice de Photoshop (préférences par défaut) : corps à 58,3 %, ligne de base décalée de 33,3 % du corps
constexpr double kScriptSize = 0.583, kScriptShift = 0.333;

// Décalage de la ligne de base : celui du panneau, plus celui de l'exposant ou de l'indice
double shiftOf(const img::CharStyle& t)
{
    double s = t.baselineShift;
    if (t.has(img::TextContent::Superscript)) s += kScriptShift * t.size;
    else if (t.has(img::TextContent::Subscript)) s -= kScriptShift * t.size;
    return s;
}

// Encre du faux gras (règle de PhotoCraft ; QFont::setBold prendrait la graisse de la famille) : le contour s'épaissit de chaque côté de corps / 72, un peu plus en petit
double fauxBoldWidth(const QFont& f)
{
    const double size = f.pointSizeF();
    return 2 * std::max(size / 72, std::min(size / 40, 0.45));
}

// Ce que le faux gras ajoute à l'avance de chaque caractère, en cadratins (mesures de PhotoCraft sur Photoshop) ; pas
// de référence pour un texte vertical
double fauxBoldSpacing(const img::CharStyle& t)
{
    if (!t.has(img::TextContent::FauxBold)) return 0;
    return (t.has(img::TextContent::FauxItalic) ? 59.0 : 55.0) / 2048.0;
}

bool scripted(const img::CharStyle& t) { return t.has(img::TextContent::Superscript) || t.has(img::TextContent::Subscript); }

// Échelle horizontale à 0 % : les caractères disparaissent, le texte reste modifiable
bool vanished(const img::CharStyle& t) { return t.hscale <= 0; }
bool vanished(const TextLayoutInfo& info)
{
    return std::all_of(info.spans.begin(), info.spans.end(), [](const TextLayoutInfo::Span& s) { return vanished(s.style); });
}

double largestSize(const TextLayoutInfo& info)
{
    double s = 0;
    for (const auto& span : info.spans) s = std::max<double>(s, span.style.size);
    return s;
}

// Hauteur de capitale que la police déclare (table OS/2, à partir de la version 2), en part du corps ; 0 : non déclarée
double statedCapHeight(const QFont& font)
{
    const QRawFont raw = QRawFont::fromFont(font);
    const QByteArray os2 = raw.fontTable("OS/2");
    const auto at = [&](qsizetype i) { return static_cast<int16_t>(static_cast<uint8_t>(os2[i]) << 8 | static_cast<uint8_t>(os2[i + 1])); };
    if (os2.size() < 90 || at(0) < 2 || raw.unitsPerEm() <= 0) return 0;
    return std::max<double>(at(88), 0) / raw.unitsPerEm();
}

// Hauteur du haut du « d » au-dessus de la ligne de base : la première ligne d'un cadre le pose contre le bord du haut
// (PhotoCraft), l'échelle verticale ne comptant pas. Une police sans « d » prend la moitié du corps et de sa hauteur de
// capitale, ou 0,88 corps si elle n'en donne pas (#27108)
double firstAscent(const img::CharStyle& t, const QFont& font)
{
    QFont plain(font);
    const QFontMetricsF fm(font, device72());
    plain.setCapitalization(QFont::MixedCase);
    const double scale = std::max(0.01, t.vscale / 100.0);
    const double h = -QFontMetricsF(plain, device72()).tightBoundingRect(QStringLiteral("d")).top();
    // Une police sans « d » (symboles) : la moitié du corps et de sa hauteur de capitale déclarée, ou 0,88 corps (PhotoCraft #27108)
    if (!QRawFont::fromFont(font).supportsCharacter(QLatin1Char('d'))) {
        const double size = plain.pointSizeF();
        return firstLineWithoutD(size, statedCapHeight(font) * size) / scale;
    }
    return (h > 0 ? h : fm.ascent() * 0.75) / scale;
}

constexpr QChar kForcedBreak = QChar(0x2028); // Maj + Entrée : nouvelle ligne dans le même paragraphe

// En texte vertical, un caractère que le romain tourné couche le long de la colonne : tout sauf les écritures chinoise,
// japonaise et coréenne, leurs ponctuations et formes pleine largeur, et les emoji, qui restent debout (règle de
// l'orientation verticale d'Unicode, comme PhotoCraft)
bool turnsInColumn(const QString& ch)
{
    if (ch.isEmpty()) return false;
    const char32_t c = ch.at(0).isHighSurrogate() && ch.size() > 1 ? QChar::surrogateToUcs4(ch.at(0), ch.at(1)) : ch.at(0).unicode();
    const auto in = [c](char32_t a, char32_t b) { return c >= a && c <= b; };
    if (in(0x1100, 0x11FF) || in(0x2E80, 0x2FFF) || in(0x3000, 0x9FFF) || in(0xA960, 0xA97F) || in(0xAC00, 0xD7FF) || in(0xF900, 0xFAFF) ||
        in(0xFE10, 0xFE1F) || in(0xFE30, 0xFE4F) || in(0xFF01, 0xFF60) || in(0xFFE0, 0xFFE6) || in(0x1F000, 0x1FAFF) || in(0x20000, 0x3FFFF))
        return false;
    return true;
}

} // namespace

int nextCharacter(const QString& s, int i)
{
    // Entre deux lettres latines, kana ou idéogrammes, la coupure est sûre ; QTextBoundaryFinder relit tout le texte à chaque appel
    const auto alone = [](QChar c) {
        const char16_t u = c.unicode();
        return (u >= 0x20 && u < 0x300) || (u >= 0x3001 && u < 0x302a) || (u >= 0x3041 && u < 0x3097) || (u >= 0x309b && u < 0x3100) || (u >= 0x4e00 && u < 0xa000);
    };
    if (i >= 0 && i + 1 < s.size() && alone(s[i]) && alone(s[i + 1])) return i + 1;
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, s);
    f.setPosition(i);
    const int n = static_cast<int>(f.toNextBoundary());
    return n > i ? n : std::min(i + 1, static_cast<int>(s.size()));
}

int previousCharacter(const QString& s, int i)
{
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, s);
    f.setPosition(i);
    const int n = static_cast<int>(f.toPreviousBoundary());
    return n >= 0 && n < i ? n : std::max(i - 1, 0);
}

std::vector<TextLayoutInfo::Glyph> TextLayoutInfo::shownGlyphs() const
{
    const int end = shownLines < static_cast<int>(lines.size()) ? lines[static_cast<size_t>(shownLines)].start : static_cast<int>(text.size());
    std::vector<Glyph> out;
    std::copy_if(glyphs.begin(), glyphs.end(), std::back_inserter(out), [end](const Glyph& g) { return g.start < end; });
    return out;
}

int pairKerning(const TextLayoutInfo& info, const QString& s, int start)
{
    const TextLayoutInfo::Span& span = info.spanAt(start);
    if (span.style.kern != 0 || span.style.kerning == img::CharStyle::Kerning::Zero) return span.style.kern;
    // Celui de la police : la largeur de la paire, avec et sans crénage
    const QString pair = s.mid(start, nextCharacter(s, nextCharacter(s, start)) - start);
    QFont font = span.font;
    font.setKerning(true);
    const double with = QFontMetricsF(font).horizontalAdvance(pair);
    font.setKerning(false);
    const double without = QFontMetricsF(font).horizontalAdvance(pair), em = font.pixelSize() > 0 ? font.pixelSize() : span.style.size;
    return static_cast<int>(std::lround((with - without) * 1000 / em));
}

QString defaultFontFamily()
{
    return QFontInfo(QFontDatabase::systemFont(QFontDatabase::GeneralFont)).family();
}

namespace {

// Graisse et inclinaison que dit un nom de style ; sans mot de graisse, la normale
std::pair<int, bool> styleFace(const QString& style)
{
    QString s = style.toLower();
    s.remove(QLatin1Char(' ')).remove(QLatin1Char('-'));
    static constexpr std::pair<const char*, int> words[] = {{"thin", 100}, {"hairline", 100}, {"extralight", 200}, {"ultralight", 200}, {"light", 300},
                                                            {"medium", 500}, {"semibold", 600}, {"demi", 600}, {"extrabold", 800}, {"ultrabold", 800},
                                                            {"heavy", 800}, {"black", 900}, {"bold", 700}};
    int weight = 400;
    for (const auto& [word, w] : words)
        if (s.contains(QLatin1String(word))) {
            weight = w;
            break;
        }
    return {weight, s.contains(QLatin1String("italic")) || s.contains(QLatin1String("oblique"))};
}

// Chasse de la face fixe, en pourcentage de la normale (usWidthClass de la table OS/2).
float faceWidth(const QRawFont& font)
{
    const QByteArray os2 = font.fontTable("OS/2");
    const int width = os2.size() >= 8 ? qFromBigEndian<quint16>(os2.constData() + 6) : 0;
    constexpr float widths[] = {50, 62.5f, 75, 87.5f, 100, 112.5f, 125, 150, 200};
    return width >= 1 && width <= 9 ? widths[width - 1] : 100;
}

struct VariableFace {
    QFont font;
    float width;
    std::vector<FontAxisRange> axes;

    const FontAxisRange* axis(std::string_view tag) const
    {
        const auto it = std::ranges::find(axes, tag, &FontAxisRange::tag);
        return it == axes.end() ? nullptr : &*it;
    }

    bool reaches(std::string_view tag, float value) const
    {
        const auto* a = axis(tag);
        return a && a->minimum <= value && value <= a->maximum;
    }
};

// Les aperçus de police se composent aussi sur un fil de travail. Ne relire les tables que si les polices changent.
const std::vector<VariableFace>& variableFaces(const QString& family, const QString& style)
{
    static std::atomic_uint generation = 0;
    static const auto watch = QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, [] { ++generation; });
    thread_local unsigned seen = 0;
    thread_local QHash<std::pair<QString, QString>, std::vector<VariableFace>> known;
    const unsigned now = generation.load();
    if (now != seen || known.size() >= 128) known.clear();
    seen = now;
    const auto key = std::pair(family, style);
    if (auto it = known.constFind(key); it != known.constEnd()) return it.value();
    auto& out = known[key];
    for (const QString& name : QFontDatabase::styles(family)) {
        const QFont font = QFontDatabase::font(family, name, 12);
        const QRawFont raw = QRawFont::fromFont(font);
        auto axes = fontAxisRanges(raw, style);
        if (!axes.empty()) out.push_back({font, faceWidth(raw), std::move(axes)});
    }
    // Partir de la graisse normale quand c'est possible : sur une face grasse Qt peut encore épaissir les caractères.
    std::ranges::stable_sort(out, {}, [](const VariableFace& f) {
        return std::pair(!f.axes.front().instance, std::abs(int(f.font.weight()) - int(QFont::Normal)));
    });
    return out;
}

// Une face fixe ne répond pas à setVariableAxis. Chercher une face variable qui respecte la graisse,
// la chasse et l'inclinaison du style, avec les axes choisis (PhotoCraft #27104).
QFont textFace(const QString& family, const QString& style, const img::CharStyle* text)
{
    QFont font = style.isEmpty() ? QFont(family) : QFontDatabase::font(family, style, 12);
    if (font.family().isEmpty()) font = QFont(family);
    const bool exact = style.isEmpty() || style.compare(font.styleName(), Qt::CaseInsensitive) == 0;
    const auto weight = text ? text->axis("wght") : std::nullopt;
    const auto width = text ? text->axis("wdth") : std::nullopt;
    const auto slant = text ? text->axis("slnt") : std::nullopt;
    const auto ital = text ? text->axis("ital") : std::nullopt;
    if (text && exact && !weight && !width && !slant && !ital) return font;
    const auto& faces = variableFaces(family, style);
    if (faces.empty()) return font;
    const auto [styleWeight, italic] = exact ? std::pair(int(font.weight()), font.italic()) : styleFace(style);
    const QRawFont original = QRawFont::fromFont(font);
    const float normalWidth = faceWidth(original);
    const bool fixed = exact && original.fontTable("fvar").isEmpty();
    if (text && fixed && weight.value_or(float(styleWeight)) == float(styleWeight) && width.value_or(normalWidth) == normalWidth &&
        slant.value_or(0) == 0 && ital.value_or(float(italic)) == float(italic)) return font;
    std::optional<QFont> slanted;
    for (const auto& face : faces) {
        const auto* wght = face.axis("wght");
        const auto* wdth = face.axis("wdth");
        const float w = weight.value_or(!fixed && wght && wght->instance ? *wght->instance : float(styleWeight));
        const float d = width.value_or(!fixed && wdth && wdth->instance ? *wdth->instance : normalWidth);
        if ((wght ? !face.reaches("wght", w) : float(face.font.weight()) != w) ||
            (wdth ? !face.reaches("wdth", d) : face.width != d)) continue;
        if (slant && *slant != 0 && !face.reaches("slnt", *slant)) continue;
        if (ital && *ital != float(face.font.italic()) && !face.reaches("ital", *ital)) continue;
        const bool wantItalic = ital ? *ital >= 0.5f : italic;
        if (!wantItalic && face.font.italic()) continue;
        QFont selected = face.font;
        for (const auto& a : face.axes)
            if (a.instance)
                if (const auto tag = QFont::Tag::fromString(QLatin1String(a.tag))) selected.setVariableAxis(*tag, *a.instance);
        if (wght) selected.setVariableAxis("wght", w);
        if (wdth) selected.setVariableAxis("wdth", d);
        // À défaut d'une face italique, une face droite peut la dessiner par son axe. Une instance
        // nommée ou une valeur explicite garde son angle. Une inclinaison vers la droite est négative.
        if (wantItalic && !face.font.italic()) {
            if (slanted) continue;
            if (!ital && !slant && selected.variableAxisValue("ital") == 0 && selected.variableAxisValue("slnt") == 0) {
                if (face.reaches("ital", 1)) selected.setVariableAxis("ital", 1);
                else if (const auto* a = face.axis("slnt"); a && a->minimum < 0) selected.setVariableAxis("slnt", std::max(-14.f, a->minimum));
                else continue;
            }
            slanted = selected;
            continue;
        }
        return selected;
    }
    return slanted.value_or(font);
}

bool drawsStyle(const QString& family, const QString& style)
{
    const QStringList styles = QFontDatabase::styles(family);
    if (styles.isEmpty()) return true;
    const auto key = [](QString s) { return s.remove(QLatin1Char(' ')).toLower(); };
    const auto [weight, italic] = styleFace(style);
    return std::ranges::any_of(styles, [&](const QString& s) {
        return key(s) == key(style) || (QFontDatabase::weight(family, s) == weight && QFontDatabase::italic(family, s) == italic);
    }) || textFace(family, style, nullptr).isVariableAxisSet("wght");
}

} // namespace

std::string toggledFontStyle(const QStringList& styles, const std::string& style, bool bold)
{
    QString weight = style.empty() ? QStringLiteral("regular") : QString::fromStdString(style).trimmed().toLower();
    bool italic = false;
    if (weight == u"italic") weight = QStringLiteral("regular"), italic = true;
    else if (weight.endsWith(u" italic")) weight.chop(7), italic = true;
    if (!bold) italic = !italic;
    else if (weight == u"bold") weight = QStringLiteral("regular");
    else if (weight == u"regular" || weight == u"light" || weight == u"semilight") weight = QStringLiteral("bold");
    else return {};
    const QString wanted = !italic ? weight : weight == u"regular" ? QStringLiteral("italic") : weight + QStringLiteral(" italic");
    const auto it = std::ranges::find_if(styles, [&](const QString& s) { return s.trimmed().toLower() == wanted; });
    return it == styles.end() ? std::string() : it->toStdString();
}

double firstLineWithoutD(double size, double cap) { return cap > 0 ? (size + cap) / 2 : size * 0.88; }

QString missingTextFont(const img::CharStyle& style)
{
    const QString family = QString::fromStdString(style.family), face = QString::fromStdString(style.style);
    if (family.isEmpty()) return {};
    // Le panneau Calques le demande à chaque changement : la réponse est gardée jusqu'à ce que les polices changent
    static QHash<std::pair<QString, QString>, QString> known;
    static const bool watched = qGuiApp && QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, qGuiApp, [] { known.clear(); });
    if (const auto it = known.constFind({family, face}); watched && it != known.constEnd()) return *it;
    const QString missing = !QFontDatabase::hasFamily(family) ? family : face.isEmpty() || drawsStyle(family, face) ? QString() : family + QLatin1Char(' ') + face;
    known.insert({family, face}, missing);
    return missing;
}

QStringList missingTextFonts(const img::TextContent& text)
{
    QStringList missing;
    for (const img::CharRun& r : text.charRuns())
        // Une graisse choisie sur l'axe d'une police variable ne vient pas du style
        if (const QString name = missingTextFont(r.style); !name.isEmpty() && !missing.contains(name) && !(r.style.axis("wght") && QFontDatabase::hasFamily(QString::fromStdString(r.style.family))))
            missing << name;
    return missing;
}

void replaceTextFamily(img::CharStyle& style, const std::string& family)
{
    // Le style Regular de la nouvelle police (PhotoCraft), sinon celui que Qt lui donne.
    style.family = family;
    style.style = QFontDatabase::styles(QString::fromStdString(family)).contains(QStringLiteral("Regular")) ? "Regular" : "";
    for (const char* tag : {"wdth", "slnt"}) style.setAxis(tag, std::nullopt); // la largeur et l'inclinaison de l'ancienne
}

QFont textAxisFont(const QString& family, const QString& style) { return textFace(family, style, nullptr); }

QFont textFont(const img::CharStyle& t, img::TextContent::AntiAlias antialias, bool vertical)
{
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    QFont f = textFace(family, QString::fromStdString(t.style), &t);
    for (const img::FontVariation& v : t.variations)
        if (const auto tag = QFont::Tag::fromString(QLatin1String(v.axis))) f.setVariableAxis(*tag, v.value);
    // Corps : échelle verticale, exposant ou indice ; l'échelle horizontale par l'étirement de la police
    double size = t.size * std::max(0.01, t.vscale / 100.0);
    if (scripted(t)) size *= kScriptSize;
    f.setPointSizeF(std::max(0.1, size));
    if (std::abs(t.hscale - t.vscale) > 1e-3) f.setStretch(std::clamp(static_cast<int>(std::lround(100.0 * t.hscale / std::max(0.01f, t.vscale))), 1, 4000));
    // Approche et crénage manuel en millièmes de cadratin, plus l'élargissement du faux gras, avant l'échelle horizontale
    f.setLetterSpacing(QFont::AbsoluteSpacing,
                       ((t.tracking + t.kern) / 1000.0 + (vertical ? 0 : fauxBoldSpacing(t))) * t.size * (scripted(t) ? kScriptSize : 1.0) * t.hscale / 100.0);
    f.setKerning(t.kerning != img::TextContent::Kerning::Zero);
    if (t.has(img::TextContent::AllCaps)) f.setCapitalization(QFont::AllUppercase);
    else if (t.has(img::TextContent::SmallCaps)) { // celles de la police, sinon des capitales réduites (PhotoCraft #1644)
        if (hasSmallCaps(f)) f.setFeature("smcp", 1);
        else f.setCapitalization(QFont::SmallCaps);
    }
    f.setUnderline(t.has(img::TextContent::Underline));
    f.setStrikeOut(t.has(img::TextContent::Strikethrough));
    // OpenType : les fonctions choisies ; les ligatures standard et les variantes contextuelles éteintes sont coupées
    static constexpr QFont::Tag tags[13] = {"liga", "calt", "dlig", "swsh", "onum", "salt", "titl", "ornm", "ordn", "frac", "lnum", "pnum", "tnum"};
    for (int i = 0; i < 13; ++i)
        if (i != 1 && (t.openType & (1u << i))) f.setFeature(tags[i], 1);
    if (!t.hasFeature(img::TextContent::Liga)) f.setFeature(tags[0], 0);
    if (!t.hasFeature(img::TextContent::Calt)) f.setFeature(tags[1], 0); // allumées, elles n'ont rien à demander
    for (const auto& [bit, tag] : {std::pair{img::TextContent::Jalt, "jalt"}, {img::TextContent::Hkna, "hkna"}, {img::TextContent::Ital, "ital"},
                                   {img::TextContent::Jp78, "jp78"}, {img::TextContent::Expt, "expt"}, {img::TextContent::Trad, "trad"}})
        if (t.hasFeature(bit)) f.setFeature(*QFont::Tag::fromString(QLatin1String(tag)), 1);
    // Crénage Métrique : les caractères chinois et japonais prennent leur largeur proportionnelle (pas en vertical)
    if (t.kerning == img::TextContent::Kerning::Metrics && !vertical) f.setFeature(QFont::Tag("palt"), 1);
    const auto stylistic = [](int n) { return QFont::Tag::fromString(QStringLiteral("ss%1").arg(n + 1, 2, 10, QLatin1Char('0'))).value_or(QFont::Tag()); };
    if (t.alternate) { // seule la fonction de la variante est allumée
        f.setFeature("aalt", 0);
        f.setFeature("salt", 0);
        for (int n = 0; n < 20; ++n) f.setFeature(stylistic(n), 0);
        if (const auto tag = QFont::Tag::fromString(QLatin1String(t.alternate->tag))) f.setFeature(*tag, static_cast<quint32>(std::max(0, t.alternate->value)));
    } else for (int n = 0; n < 20; ++n)
        if (t.stylisticSets & (1u << n)) f.setFeature(stylistic(n), 1);
    f.setStyleStrategy(antialias == img::TextContent::AntiAlias::None ? QFont::NoAntialias : QFont::PreferAntialias);
    using AA = img::TextContent::AntiAlias;
    f.setHintingPreference(antialias == AA::Windows || antialias == AA::WindowsLcd ? QFont::PreferFullHinting
                           : antialias == AA::Crisp || antialias == AA::Sharp  ? QFont::PreferVerticalHinting
                                                                                   : QFont::PreferNoHinting);
    return f;
}

const TextLayoutInfo::Span& TextLayoutInfo::spanAt(int index) const
{
    const Span* s = &spans.front();
    for (const Span& next : spans) {
        if (next.start > index) break;
        s = &next;
    }
    return *s;
}

double TextLayoutInfo::shiftOver(int from, int to) const
{
    // Au début d'une ligne ajustée, le caractère d'avant est à l'échelle d'une autre : le premier de la ligne compte
    if (from >= to) return spanAt(fitted && std::ranges::any_of(lines, [from](const Line& l) { return l.start == from; }) ? from : std::max(0, from - 1)).shift;
    const double shift = spanAt(from).shift;
    for (const Span& s : spans)
        if (s.start > from && s.start < to && s.shift != shift) return 0;
    return shift;
}

namespace {

bool bitmapFont(const QRawFont& font);

// Ce caractère est une image dans la police qui le dessine (emoji)
bool pictured(const QFont& font, const QString& ch)
{
    if (ch[0].unicode() < 0x00A9) return false;
    QTextLayout probe(ch, font, device72());
    probe.beginLayout();
    probe.createLine();
    probe.endLayout();
    const QList<QGlyphRun> runs = probe.glyphRuns();
    return !runs.isEmpty() && bitmapFont(runs.first().rawFont());
}

// Deux plages voisines que Qt peut mettre en page ensemble
bool sameFormat(const Span& a, const Span& b)
{
    return a.font == b.font && a.font.wordSpacing() == b.font.wordSpacing() && a.shift == b.shift && !((a.style.styles ^ b.style.styles) & img::CharStyle::FauxBold);
}

// Ce qui tient la place du point de « l·l », dessiné avec le premier « l »
constexpr QChar kGeminateRoom(0x200C);

// Styles du paragraphe [offset, offset + longueur[ en formats de Qt ; cuts : les endroits, dans le paragraphe, où un mot se
// coupe au milieu d'une ligature, que Qt sépare entre deux formats
// squeezed : les morceaux que le Tsume resserre, chacun avec son écart entre les lettres
struct Squeeze {
    int start = 0, end = 0;
    double spacing = 0;
};
QList<QTextLayout::FormatRange> formatsOf(const TextLayoutInfo& info, const QString& para, int offset, bool spaced, bool aliased, const std::set<int>& cuts,
                                          const std::vector<Squeeze>& squeezed = {})
{
    QList<QTextLayout::FormatRange> out;
    const int size = static_cast<int>(para.size());
    for (size_t k = 0; k < info.spans.size(); ++k) {
        const auto& s = info.spans[k];
        const int a = std::max(0, s.start - offset);
        // Qt coupe le crénage entre deux formats : des plages de même police n'en font qu'un, paintText() les sépare
        while (k + 1 < info.spans.size() && sameFormat(s, info.spans[k + 1])) ++k;
        const int b = std::min(size, info.spans[k].end - offset);
        if (a >= b) continue;
        const QColor c = QColor::fromRgbF(s.style.color[0], s.style.color[1], s.style.color[2]);
        QTextCharFormat f;
        f.setFont(spaced ? layoutFont(s.font) : QFont(s.font, device72()));
        f.setForeground(c);
        // Décalage propre à la plage, en pourcentage de la hauteur de la police
        if (s.shift != 0) f.setBaselineOffset(100 * s.shift / QFontMetricsF(s.font, device72()).height());
        out.push_back({a, b - a, f});
        const bool bold = s.style.has(img::CharStyle::FauxBold);
        if (!bold && !aliased) continue;
        // Faux gras : le contour des caractères épaissi. Qt efface les emoji qui ont un contour, ou sans lissage : ils
        // gardent un format simple
        QTextCharFormat thick = f;
        if (bold) thick.setTextOutline(QPen(c, fauxBoldWidth(s.font), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        QTextCharFormat plain = f;
        QFont smooth = f.font();
        smooth.setStyleStrategy(QFont::PreferAntialias);
        plain.setFont(smooth);
        out.pop_back();
        for (int i = a; i < b;) {
            const int next = std::min(b, nextCharacter(para, i));
            const QTextCharFormat& g = pictured(s.font, para.mid(i, next - i)) ? plain : thick;
            if (!out.isEmpty() && out.back().start + out.back().length == i && i > a && out.back().format == g) out.back().length += next - i;
            else out.push_back({i, next - i, g});
            i = next;
        }
    }
    // Qt n'ajoute l'espacement des mots qu'une fois à des espaces de suite : un format par espace, et chacune le reçoit
    std::set<int> parts = cuts;
    const auto blank = [&](int i) { return para[i] == u' ' || para[i] == QChar::Nbsp; };
    for (int i = 1; i < size; ++i)
        if (blank(i) && blank(i - 1) && info.spanAt(offset + i).font.wordSpacing() != 0) parts.insert(i);
    // La place vide d'un « ŀl » catalan ne s'écarte pas
    const auto hollow = [&](int i) { return i > 0 && para[i] == kGeminateRoom && (para[i - 1] == QChar(0x140) || para[i - 1] == QChar(0x13F)) && (!squeezed.empty() || info.spanAt(offset + i).font.letterSpacing() != 0); };
    for (int i = 1; i < size; ++i)
        if (hollow(i)) parts.insert({i, i + 1});
    for (const Squeeze& q : squeezed) parts.insert({q.start, q.end});
    if (!parts.empty()) {
        QList<QTextLayout::FormatRange> cut;
        cut.reserve(out.size() + static_cast<qsizetype>(parts.size()));
        auto at = parts.begin();
        for (QTextLayout::FormatRange& f : out) {
            while (at != parts.end() && *at <= f.start) ++at;
            for (; at != parts.end() && *at < f.start + f.length; ++at) {
                QTextLayout::FormatRange head = f;
                head.length = *at - f.start;
                cut.push_back(std::move(head));
                f.length -= *at - f.start;
                f.start = *at;
                f.format.setProperty(QTextFormat::UserProperty, *at); // deux formats égaux se rejoindraient
            }
            cut.push_back(std::move(f));
        }
        out = std::move(cut);
    }
    for (auto q = squeezed.begin(); auto& f : out) {
        while (q != squeezed.end() && q->end <= f.start) ++q;
        if (q == squeezed.end()) break;
        if (q->start > f.start) continue;
        QFont font = f.format.font();
        font.setLetterSpacing(QFont::AbsoluteSpacing, q->spacing);
        f.format.setFont(font);
    }
    for (auto& f : out)
        if (hollow(f.start)) {
            QFont font = f.format.font();
            font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
            f.format.setFont(font);
        }
    return out;
}

} // namespace

namespace {

// Chiffres (PhotoCraft crates/text/src/digits.rs) : les blocs indiens U+0900–U+0D7F ont 128 points de code chacun, leurs
// chiffres à +0x66 ; chiffres arabes-indiens U+0660, persans (arabes-indiens étendus) U+06F0
constexpr char16_t kIndicFirst = 0x0900, kIndicEnd = 0x0D80, kDigitsAt = 0x66, kArabicIndicZero = 0x0660, kPersianZero = 0x06F0;

int arabicDigitValue(char16_t c)
{
    for (char16_t zero : {kArabicIndicZero, kPersianZero})
        if (c >= zero && c < zero + 10) return c - zero;
    return -1;
}

int digitValue(char16_t c)
{
    if (c >= u'0' && c <= u'9') return c - u'0';
    if (const int v = arabicDigitValue(c); v >= 0) return v;
    const int off = (c - kIndicFirst) % 0x80;
    return c >= kIndicFirst && c < kIndicEnd && off >= kDigitsAt && off < kDigitsAt + 10 ? off - kDigitsAt : -1;
}

// Une lettre : son bloc indien (0 pour une autre écriture) ; -1 pour un autre caractère, qui laisse le contexte
int letterBlock(QChar ch)
{
    if (!ch.isLetter()) return -1;
    const char16_t c = ch.unicode();
    if (c >= 0xA8E0 && c < 0xA900) return 0x0900; // dévanagari étendu
    return c >= kIndicFirst && c < kIndicEnd ? (c & ~0x7F) : 0;
}

int blockOf(img::CharStyle::Digits d)
{
    using D = img::CharStyle::Digits;
    switch (d) {
    case D::Devanagari: return 0x0900;
    case D::Bengali: return 0x0980;
    case D::Gurmukhi: return 0x0A00;
    case D::Gujarati: return 0x0A80;
    case D::Odia: return 0x0B00;
    case D::Tamil: return 0x0B80;
    case D::Telugu: return 0x0C00;
    case D::Kannada: return 0x0C80;
    case D::Malayalam: return 0x0D00;
    default: return 0;
    }
}

} // namespace

QChar styledDigit(QChar ch, img::CharStyle::Digits d, int context)
{
    using D = img::CharStyle::Digits;
    const int v = d == D::AsTyped ? -1 : digitValue(ch.unicode());
    if (v < 0) return ch;
    int zero = u'0';
    switch (d) {
    case D::Western: break;
    case D::ArabicIndic: zero = kArabicIndicZero; break;
    case D::Persian: zero = kPersianZero; break;
    case D::Contextual:
        if (context > 0) zero = context + kDigitsAt;
        else if (arabicDigitValue(ch.unicode()) >= 0) return ch; // sans lettre indienne avant : l'arabe et le persan restent
        break;
    default: zero = blockOf(d) + kDigitsAt;
    }
    return QChar(static_cast<char16_t>(zero + v));
}

bool startsRightToLeft(QStringView text)
{
    // La première lettre : hébreu, arabe et leurs voisines (PhotoCraft digits::starts_rtl)
    for (const char32_t c : text.toUcs4()) {
        if (!QChar::isLetter(c)) continue;
        return (c >= 0x0590 && c < 0x0900) || (c >= 0xFB1D && c < 0xFE00) || (c >= 0xFE70 && c < 0xFF00) || (c >= 0x10800 && c < 0x11000) ||
               (c >= 0x1E800 && c < 0x1F000);
    }
    return false;
}

// Catalan : « l·l » se dessine « ŀl » dans une police qui le demande, le point prenant une place vide
static void joinGeminates(TextLayoutInfo& info)
{
    for (qsizetype i = info.text.indexOf(QChar(0xB7)) - 1; i >= -1; i = info.text.indexOf(QChar(0xB7), i + 2) - 1) {
        if (i < 0) continue;
        const int at = static_cast<int>(i);
        const Span& s = info.spanAt(at);
        if (s.end < at + 3 || !geminate(QRawFont::fromFont(s.font), info.text, at, s.style.language)) continue;
        info.text[i] = QChar(info.text[i] == u'l' ? 0x140 : 0x13F);
        info.text[i + 1] = kGeminateRoom;
    }
}

QString exportedText(QString drawn)
{
    drawn.replace(QChar(0x140) + QString(kGeminateRoom), QStringLiteral("l·"));
    drawn.replace(QChar(0x13F) + QString(kGeminateRoom), QStringLiteral("L·"));
    return drawn;
}

QString drawnDigits(const TextLayoutInfo& info)
{
    QString out = info.text;
    if (std::none_of(info.spans.begin(), info.spans.end(), [](const auto& s) { return s.style.digits != img::CharStyle::Digits::AsTyped; })) return out;
    int context = 0;
    size_t span = 0;
    for (int i = 0; i < out.size(); ++i) {
        const QChar ch = info.text[i];
        if (ch == QLatin1Char('\n')) {
            context = 0; // le contexte suit le paragraphe
            continue;
        }
        while (span + 1 < info.spans.size() && info.spans[span].end <= i) ++span;
        if (!info.spans.empty()) out[i] = styledDigit(ch, info.spans[span].style.digits, context);
        if (const int b = letterBlock(ch); b >= 0) context = b;
    }
    return out;
}

namespace {

// Un pixel le long de la ligne dans le document, exprimé dans l'espace du calque (#5608).
double documentPixel(const img::TextContent& t)
{
    const int axis = t.vertical ? 2 : 0;
    const double px = 1.0 / std::hypot(t.m[axis], t.m[axis + 1]);
    return std::isfinite(px) && px > 0 ? px : 1;
}

// Les dessins d'une ligne, chacun avec l'indice de son caractère. De droite à gauche, Qt se trompe d'indice quand une police
// de remplacement dessine une partie du texte : il est repris caractère par caractère.
QList<QGlyphRun> runsOf(const QTextLine& line, int from = -1, int length = -1)
{
    const auto flags = QTextLayout::DefaultRetrievalFlags | QTextLayout::RetrieveStringIndexes;
    QList<QGlyphRun> runs = line.glyphRuns(from, length, flags);
    if (std::none_of(runs.begin(), runs.end(), [](const QGlyphRun& r) { return r.isRightToLeft(); })) return runs;
    if (from < 0) from = line.textStart();
    if (length < 0) length = line.textStart() + line.textLength() - from;
    const auto key = [](quint32 glyph, QPointF at) { return std::pair(glyph, std::llround(at.x() * 64)); };
    std::map<std::pair<quint32, long long>, int> owner;
    for (int i = from; i < from + length; ++i)
        for (const QGlyphRun& one : line.glyphRuns(i, 1, flags))
            for (qsizetype g = 0; g < one.glyphIndexes().size(); ++g) owner.try_emplace(key(one.glyphIndexes()[g], one.positions()[g]), i);
    for (QGlyphRun& run : runs) {
        auto indices = run.stringIndexes();
        for (qsizetype g = 0; g < std::min(indices.size(), run.positions().size()); ++g)
            if (const auto at = owner.find(key(run.glyphIndexes()[g], run.positions()[g])); at != owner.end()) indices[g] = at->second;
        run.setStringIndexes(indices);
    }
    return runs;
}

QList<QGlyphRun> runsOf(const QTextLayout& layout)
{
    QList<QGlyphRun> runs = layout.glyphRuns(-1, -1, QTextLayout::DefaultRetrievalFlags | QTextLayout::RetrieveStringIndexes);
    if (std::none_of(runs.begin(), runs.end(), [](const QGlyphRun& r) { return r.isRightToLeft(); })) return runs;
    runs.clear();
    for (int i = 0; i < layout.lineCount(); ++i) runs += runsOf(layout.lineAt(i));
    return runs;
}

QList<QGlyphRun> lineRunsOf(const QTextLayout& layout) // chacun d'une seule ligne
{
    QList<QGlyphRun> runs;
    for (int i = 0; i < layout.lineCount(); ++i) runs += runsOf(layout.lineAt(i));
    return runs;
}

// Les caractères où commence un dessin : dans une ligature, le premier seul. Indices du texte du paragraphe.
std::vector<bool> clusterStarts(const QTextLine& line, qsizetype size)
{
    std::vector<bool> starts(static_cast<size_t>(size) + 1);
    for (const QGlyphRun& run : runsOf(line))
        for (const qsizetype i : run.stringIndexes())
            if (i >= 0 && i <= size) starts[static_cast<size_t>(i)] = true;
    return starts;
}

// Place d'un caractère sur sa ligne, de gauche à droite quel que soit son sens
struct Cell {
    double left = 0, right = 0;
    bool back = false; // écrit de droite à gauche
};

// Celles d'une ligne qui mélange les sens, prises aux dessins : au changement de sens, le point d'insertion de Qt est à
// l'autre bout de la plage, et une espace de fin les décale. Les lettres d'une ligature s'en partagent la largeur.
// Les espaces de fin d'un paragraphe de droite à gauche (rtl) sont à gauche de l'encre.
std::vector<Cell> cellsOf(const QTextLine& line, const QString& text, bool rtl)
{
    const int from = line.textStart(), count = line.textLength();
    std::vector<Cell> out(static_cast<size_t>(count));
    std::vector<int> kind(out.size()); // 0 : sans dessin ; 1 : de gauche à droite ; 2 : de droite à gauche
    std::vector<double> edges, ends;
    for (const QGlyphRun& run : runsOf(line)) {
        const auto positions = run.positions();
        const auto indices = run.stringIndexes();
        for (qsizetype g = 0; g < std::min(positions.size(), indices.size()); ++g) {
            const auto i = static_cast<size_t>(indices[g] - from);
            if (i >= out.size()) continue;
            out[i].left = kind[i] ? std::min(out[i].left, positions[g].x()) : positions[g].x();
            kind[i] = run.isRightToLeft() ? 2 : 1;
            edges.push_back(out[i].left);
        }
        if (!positions.isEmpty()) { // le bout d'une plage
            const auto g = std::max_element(positions.begin(), positions.end(), [](QPointF a, QPointF b) { return a.x() < b.x(); }) - positions.begin();
            ends.push_back(positions[g].x() + run.rawFont().advancesForGlyphIndexes({run.glyphIndexes()[g]}, QRawFont::SeparateAdvances).first().x());
        }
    }
    for (size_t i = 0; i < out.size(); ++i) {
        const int at = from + static_cast<int>(i);
        if (kind[i] || !text[at].isSpace()) continue;
        const double a = line.cursorToX(at);
        double b = line.cursorToX(at, QTextLine::Trailing);
        if (text[at] == u'\t' && b == a) // Qt ne dit pas la largeur d'une tabulation : elle va jusqu'à ce qui la suit
            if (const double next = line.cursorToX(at + 1); rtl ? next < a : next > a) b = next;
        out[i] = {std::min(a, b), std::max(a, b)}; // une tabulation n'a pas de dessin
        if (text[at] == u'\t') edges.insert(edges.end(), {a, b});
    }
    if (!ends.empty()) edges.push_back(*std::max_element(ends.begin(), ends.end()));
    std::sort(edges.begin(), edges.end());
    for (size_t i = 0; i < out.size();) {
        size_t next = i + 1;
        if (!kind[i]) {
            i = next;
            continue;
        }
        while (next < out.size() && !kind[next] && !text[from + static_cast<int>(next)].isSpace()) ++next;
        const double left = out[i].left;
        const auto after = std::upper_bound(edges.begin(), edges.end(), left + 0.01);
        const double right = after == edges.end() ? left : *after;
        const double share = (right - left) / static_cast<double>(next - i);
        for (size_t k = i; k < next; ++k) {
            const auto nth = static_cast<double>(kind[i] == 2 ? next - 1 - k : k - i);
            out[k] = {left + nth * share, left + (nth + 1) * share, kind[i] == 2};
        }
        i = next;
    }
    if (rtl && !edges.empty()) {
        size_t trailing = out.size();
        while (trailing > 0 && !kind[trailing - 1] && text[from + static_cast<int>(trailing) - 1].isSpace()) --trailing;
        double x = edges.front();
        for (size_t k = trailing; k < out.size(); ++k) {
            const double w = std::max(1e-3, out[k].right - out[k].left); // Qt peut la donner sans largeur : elle reste à gauche
            out[k] = {x - w, x, true};
            x -= w;
        }
    }
    return out;
}

// La coupure des lignes et la composition des ligatures restent celles de Qt. On déplace ensuite ensemble
// les glyphes, points d'insertion et limites de sélection, dans l'ordre visuel de chaque ligne. cells : leurs places, d'une
// ligne de droite à gauche.
double wholePixelLine(TextLayoutInfo& info, TextLayoutInfo::Line& line, const QTextLine& qt, const std::vector<Cell>& cells, double px, double room, bool fills)
{
    const int count = line.end - line.start;
    int ink = count;
    while (ink > 0 && info.text[line.start + ink - 1].isSpace()) --ink;
    if (!ink) return 0;
    struct Stop {
        double x = 0, advance = 0, placed = 0;
        bool space = false, tab = false, trailing = false;
    };
    std::vector<double> positions = line.carets;
    std::vector<double> glyphStart(count);
    for (int i = 0; i < count; ++i) {
        if (!cells.empty()) {
            glyphStart[i] = cells[i].left;
            positions.insert(positions.end(), {cells[i].left, cells[i].right});
            continue;
        }
        const double a = line.carets[i], b = line.carets[i + 1];
        // Au changement de sens, le curseur suivant peut être à l'autre bout d'une plage bidirectionnelle.
        const double edge = qt.cursorToX(qt.textStart() + i, QTextLine::Trailing);
        const double end = std::abs(edge - a) < std::abs(b - a) && edge != a ? edge : b;
        glyphStart[i] = std::min(a, end);
        if (end != b) positions.push_back(end);
    }
    std::sort(positions.begin(), positions.end());
    positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
    const auto index = [&](double x) { return static_cast<size_t>(std::lower_bound(positions.begin(), positions.end(), x) - positions.begin()); };
    std::vector<Stop> stops(positions.size());
    for (size_t j = 0; j < stops.size(); ++j) {
        stops[j].x = positions[j];
        if (j + 1 < stops.size()) stops[j].advance = positions[j + 1] - positions[j];
    }
    for (int i = 0; i < count; ++i) {
        auto& s = stops[index(glyphStart[i])];
        s.space = info.text[line.start + i].isSpace();
        s.tab = info.text[line.start + i] == u'\t';
        s.trailing = i >= ink;
    }
    size_t first = 0, last = stops.size() - 1;
    while (first < last && stops[first].trailing) ++first;
    while (last > first && stops[last - 1].trailing) --last;
    const double start = stops[first].x;
    const double extent = stops[last].x - start;
    const auto snap = [px](double x) { return std::round(x / px) * px; };
    for (auto& s : stops) s.placed = s.x - start;
    // Si l'arrondi cumulé dépasserait la tabulation ou le cadre, arrondir les positions intermédiaires
    // et garder l'extrémité exacte. Une avance ne devient jamais négative.
    const auto byPosition = [&](size_t a, size_t b, double target) {
        const double orig = stops[a].x - start;
        const double extra = target - (stops[b].x - stops[a].x);
        for (size_t j = a + 1; j < b; ++j) {
            const double spread = extra * (j - a) / (b - a);
            stops[j].placed = orig + std::clamp(snap(stops[j].x - stops[a].x + spread), 0.0, target);
        }
        stops[b].placed = orig + target;
    };
    size_t a = first;
    while (a < last) {
        size_t b = a;
        while (b < last && !stops[b].tab) ++b;
        const bool justify = fills && b == last;
        const double origin = stops[a].x - start;
        const double target = justify ? std::max(0.0, room - origin) : stops[b].x - stops[a].x;
        size_t spaces = 0;
        double total = 0, narrowest = target;
        for (size_t j = a; j < b; ++j) {
            auto& s = stops[j];
            if (justify && s.space && j > first && j + 1 < last) {
                ++spaces;
                narrowest = std::min(narrowest, s.advance);
            } else {
                s.space = false;
                s.advance = snap(s.advance);
            }
            total += s.advance;
        }
        const double correction = spaces ? (target - total) / spaces : 0;
        const bool pastTab = b < last && total > stops[b + 1].x - stops[a].x;
        const bool pastBox = b == last && room > 0 && origin + total > room + 1e-3;
        if (justify ? !spaces || correction < -0.5 * narrowest : pastTab || pastBox) {
            byPosition(a, b, target);
        } else {
            for (size_t j = a; j < b; ++j)
                stops[j + 1].placed = stops[j].placed + stops[j].advance + (stops[j].space ? correction : 0);
        }
        a = b + 1;
    }
    const double width = stops[last].placed;
    for (size_t j = last + 1; j < stops.size(); ++j) stops[j].placed += width - extent;
    const auto place = [&](double x) { return stops[index(x)].placed; };
    for (int i = 0; i < count; ++i) info.glyphOffsets[line.start + i] = place(glyphStart[i]) - glyphStart[i];
    for (double& x : line.carets) x = place(x);
    return width;
}

// Points d'insertion d'une ligne, aux places de ses caractères : chacun au bord où commence le sien. Au début d'une plage
// écrite dans l'autre sens que le paragraphe, là où finit le caractère d'avant : une sélection couvre alors toute la plage.
void caretsAt(TextLayoutInfo::Line& l, const std::vector<Cell>& cells, bool rtl)
{
    const auto count = static_cast<size_t>(l.end - l.start);
    if (!count) return;
    const auto edge = [&](size_t i, bool end) { return cells[i].back != end ? cells[i].right : cells[i].left; };
    l.carets.assign(count + 1, 0);
    for (size_t i = 0; i < count; ++i) l.carets[i] = i && cells[i].back != rtl && cells[i - 1].back == rtl ? edge(i - 1, true) : edge(i, false);
    l.carets[count] = edge(count - 1, true);
}

// Un caractère sans largeur à lui : liants, marques de sens, sélecteurs de variante, étiquettes
bool unseen(char32_t c)
{
    return c == 0xAD || c == 0x34F || c == 0x61C || c == 0x17B4 || c == 0x17B5 || (c >= 0x180B && c <= 0x180F) || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) ||
           (c >= 0x2060 && c <= 0x206F) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || (c >= 0xE0000 && c <= 0xE0FFF);
}
bool invisibleJoiner(QChar c) { return c == QChar(0x200C) || c == QChar(0x200D) || c == QChar(0x2060); }

bool unseenAt(const QString& s, int i)
{
    if (s[i].isLowSurrogate() && i > 0) --i;
    return unseen(s[i].isHighSurrogate() && i + 1 < s.size() ? QChar::surrogateToUcs4(s[i], s[i + 1]) : s[i].unicode());
}

// La part de sa largeur dont le signe placé en i sort du bord du texte (PhotoCraft #31472, mesures de Photoshop) : tout, la
// moitié, ou rien pour les autres caractères
double hangShare(const QString& s, int i)
{
    if (i + 1 < s.size() && s[i + 1].isMark() && !unseenAt(s, i + 1)) return 0; // il porte un accent
    switch (s[i].unicode()) {
    case u'.': case u',': case u'-': case u'\'': case u'"': case 0x2018: case 0x2019: case 0x201A: case 0x201C: case 0x201D: case 0x201E: case 0xAB: case 0xBB: return 1;
    case u':': case u';': case u'*': case 0x2013: case 0x2014: case 0x2026: return 0.5;
    default: return 0;
    }
}

// Le premier caractère qui se voit de [from, to[, espaces comprises ; -1 : aucun
int firstSeen(const QString& s, int from, int to)
{
    while (from < to && unseenAt(s, from)) ++from;
    return from < to ? from : -1;
}
// Le dernier, espaces de fin ôtées
int lastSeen(const QString& s, int from, int to)
{
    while (to > from && (s[to - 1].isSpace() || unseenAt(s, to - 1))) --to;
    return to > from ? to - 1 : -1;
}

// Une ligne que Qt ne justifie pas comme PhotoCraft (#27105) : l'étire jusqu'à room par ses espaces entre deux mots, celles
// qui suivent la dernière tabulation s'il y en a, sinon celles d'avant. tail, la dernière ligne de Tout justifier : seul
// s'étire ce qui suit la dernière tabulation, par toutes ses espaces, insécables et collées à elle comprises, sinon par ses
// lettres, de la première à la dernière ; une seule lettre reste en place (PhotoCraft 4ae7d1f797). held : les signes qui sortent du
// cadre à gauche et à droite (-1 : aucun) restent contre leur lettre. Rend la largeur obtenue, et pose les points d'insertion, sans origine.
double stretchLine(TextLayoutInfo& info, TextLayoutInfo::Line& l, const std::vector<Cell>& cells, bool rtl, const std::vector<bool>& starts, double px, double room, bool tail,
                   std::pair<int, int> held = {-1, -1})
{
    const auto count = static_cast<size_t>(l.end - l.start);
    const auto ch = [&](size_t i) { return info.text[l.start + static_cast<int>(i)]; };
    size_t first = 0, ink = count;
    while (ink > 0 && ch(ink - 1).isSpace()) --ink;
    while (first < ink && ch(first).isSpace()) ++first;
    if (first == ink) return 0;
    if (info.glyphOffsets.empty()) info.glyphOffsets.resize(static_cast<size_t>(info.text.size()));
    const auto offset = [&](size_t i) -> double& { return info.glyphOffsets[static_cast<size_t>(l.start) + i]; };
    std::vector<size_t> order(count);
    std::vector<double> placed(count), shift(count);
    double left = 1e300, right = -1e300;
    for (size_t i = 0; i < count; ++i) {
        order[i] = i;
        placed[i] = cells[i].left + offset(i);
        if (i >= ink) continue;
        left = std::min(left, placed[i]);
        right = std::max(right, placed[i] + cells[i].right - cells[i].left);
    }
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return placed[a] < placed[b]; });
    size_t field = ink;
    while (field > first && ch(field - 1) != u'\t') --field;
    const size_t start = field > first ? field : 0; // le champ après la dernière tabulation, ou toute la ligne
    while (ch(field).isSpace()) ++field; // celles collées à la tabulation ne sont pas entre deux mots
    std::vector<bool> grows(count);
    size_t n = 0;
    if (tail) {
        for (size_t i = start; i < ink; ++i)
            if (ch(i) == u' ' || ch(i) == QChar::Nbsp) grows[i] = true, ++n;
    } else {
        for (const size_t from : {field, first})
            for (size_t i = n ? ink : from; i < ink; ++i)
                if (ch(i) == u' ') grows[i] = true, ++n;
    }
    const double slack = room - (right - left);
    if (!n && tail) {
        size_t end = 0; // la dernière à droite ne s'écarte de rien
        for (const size_t i : order)
            if (i >= start && i < ink && starts[i] && cells[i].right > cells[i].left && static_cast<int>(i) != held.first && static_cast<int>(i) != held.second) grows[i] = true, ++n, end = i;
        if (n) grows[end] = false, --n;
    }
    double grown = 0;
    size_t passed = 0;
    for (const size_t i : order) {
        shift[i] = px && passed < n ? std::min(slack, std::round(grown / px) * px) : grown;
        if (n && slack > 0 && grows[i]) grown = slack * static_cast<double>(++passed) / static_cast<double>(n);
    }
    std::vector<Cell> stretched = cells;
    for (size_t k = 0; k < count; ++k) {
        Cell& c = stretched[order[k]];
        c.left = placed[order[k]] + shift[order[k]] - left;
        c.right = (k + 1 < count ? placed[order[k + 1]] + shift[order[k + 1]] : right + grown) - left;
    }
    caretsAt(l, stretched, rtl);
    for (size_t i = 0; i < count; ++i) offset(i) += shift[i] - left;
    return right - left + grown;
}

// Ce que l'espacement d'une ligne justifiée peut perdre ou gagner autour de l'idéal pour remplir le cadre (PhotoCraft #29162) :
// les mots d'abord, les lettres ensuite, puis la largeur des glyphes. Une ligne serrée jusqu'au minimum prend un mot de plus
struct Reach {
    double word = 0, letter = 0; // parts de l'espace de la police
    double glyph = 0;            // part de la largeur de chaque caractère
    bool none() const { return word == 0 && letter == 0 && glyph == 0; }
};

Reach reachOf(const img::ParaStyle::Spacing& s, bool least)
{
    using S = img::ParaStyle::Spacing;
    const auto by = [least](const S::Range& r, double ideal, const std::array<float, 2>& limits) {
        const float end = least ? r.least : r.most;
        if (!std::isfinite(end)) return 0.;
        const double v = std::clamp(end, limits[0], limits[1]) - ideal;
        return least ? std::min(v, 0.) : std::max(v, 0.);
    };
    return {by(s.word, s.wordShare(), S::kWord), by(s.letter, s.letterShare(), S::kLetter), by(s.glyph, s.glyphScale(), S::kGlyph) / s.glyphScale()};
}

// La même, en pixels, pour chaque caractère d'une ligne : ses lettres, une fois passées les espaces du début. joined : dessiné
// d'un seul tenant avec le suivant
struct Room {
    double word = 0, letter = 0, glyph = 0;
};

std::vector<Room> roomsOf(const TextLayoutInfo& info, const Reach& reach, const std::vector<Cell>& cells, const std::vector<bool>& starts, int start, int count)
{
    std::vector<Room> out(static_cast<size_t>(count));
    bool started = false;
    const Span* of = nullptr;
    double space = 0;
    for (int i = 0; i < count; ++i) {
        const QChar ch = info.text[start + i];
        const bool blank = ch == u' ' || ch == QChar::Nbsp, hidden = !blank && unseenAt(info.text, start + i);
        started |= !ch.isSpace() && !hidden;
        if (!started) continue;
        if (const Span& s = info.spanAt(start + i); &s != of) {
            of = &s;
            QFont bare = s.font;
            bare.setLetterSpacing(QFont::AbsoluteSpacing, 0);
            bare.setWordSpacing(0);
            space = QFontMetricsF(bare, device72()).horizontalAdvance(QLatin1Char(' '));
        }
        const bool joined = static_cast<size_t>(i) + 1 < starts.size() && i + 1 < count && !starts[static_cast<size_t>(i) + 1] && !info.text[start + i + 1].isSpace();
        out[static_cast<size_t>(i)] = {blank ? reach.word * space : 0, hidden || joined ? 0 : reach.letter * space, reach.glyph * (cells[static_cast<size_t>(i)].right - cells[static_cast<size_t>(i)].left)};
    }
    return out;
}

// La largeur où couper une ligne pour qu'elle prenne ce qui tient dans room au minimum : room s'il n'y entre rien de plus.
// cells : le texte à venir, à l'idéal
double squeezedRoom(const TextLayoutInfo& info, const std::vector<Cell>& cells, const std::vector<Room>& rooms, int start, double room)
{
    double end = 0, given = 0;
    for (size_t i = 0; i < cells.size() && info.text[start + static_cast<int>(i)] != kForcedBreak; ++i) {
        const double next = end + cells[i].right - cells[i].left;
        const double least = next + given + rooms[i].word + rooms[i].glyph; // le dernier caractère garde ce qui suit sa lettre
        if (!info.text[start + static_cast<int>(i)].isSpace() && least > room + 0.01) return end > room ? (end + next) / 2 : room;
        given += rooms[i].word + rooms[i].letter + rooms[i].glyph;
        end = next;
    }
    return std::max(room, end + 1);
}

// Pose une ligne de gauche à droite sur la largeur room, par ses mots, ses lettres, puis ses glyphes, dans les bornes de rooms ; ce qui
// reste va à ses espaces. Rend la largeur obtenue, et pose les points d'insertion, sans origine
double fitLine(TextLayoutInfo& info, TextLayoutInfo::Line& l, const std::vector<Cell>& cells, const std::vector<Room>& rooms, double glyphReach, double px, double room)
{
    const auto count = static_cast<size_t>(l.end - l.start);
    size_t first = 0, ink = count;
    const auto ch = [&](size_t i) { return info.text[l.start + static_cast<int>(i)]; };
    while (ink > 0 && ch(ink - 1).isSpace()) --ink;
    while (first < ink && ch(first).isSpace()) ++first;
    if (first == ink) return 0;
    if (info.glyphOffsets.empty()) info.glyphOffsets.resize(static_cast<size_t>(info.text.size()));
    const auto offset = [&](size_t i) -> double& { return info.glyphOffsets[static_cast<size_t>(l.start) + i]; };
    const double left = cells[0].left + offset(0), width = cells[ink - 1].right + offset(ink - 1) - left;
    double words = 0, letters = 0, glyphs = 0;
    size_t spaces = 0;
    for (size_t i = first; i < ink; ++i) {
        words += rooms[i].word;
        if (i + 1 < ink) letters += rooms[i].letter;
        glyphs += rooms[i].glyph;
        spaces += ch(i) == u' ' || ch(i) == QChar::Nbsp;
    }
    double change = room - width;
    const auto share = [&change](double all) {
        if (all * change <= 0) return 0.;
        const double part = std::min(change / all, 1.);
        change -= part * all;
        return part;
    };
    const double word = share(words), letter = share(letters), glyph = share(glyphs), rest = spaces ? change / static_cast<double>(spaces) : 0;
    l.widen = 1 + glyph * glyphReach;
    std::vector<Cell> placed = cells;
    double grown = 0;
    for (size_t i = 0; i < count; ++i) {
        const double at = cells[i].left + offset(i), by = px ? std::round((at + grown) / px) * px - at : grown;
        const double to = i + 1 < count && i < ink ? by : grown;
        placed[i].left = at + to - left;
        offset(i) += to - left;
        if (i < first || i >= ink) continue;
        grown += word * rooms[i].word + (i + 1 < ink ? letter * rooms[i].letter : 0) + glyph * rooms[i].glyph;
        if (ch(i) == u' ' || ch(i) == QChar::Nbsp) grown += rest;
    }
    for (size_t i = 0; i < count; ++i) placed[i].right = i + 1 < count ? placed[i + 1].left : cells[i].right + offset(i) + (i < ink ? glyph * rooms[i].glyph : 0);
    caretsAt(l, placed, false);
    return width + grown;
}

// Les bords de l'encre d'une ligne, espaces de fin à part
Cell inkOf(const TextLayoutInfo& info, const TextLayoutInfo::Line& l, const std::vector<Cell>& cells)
{
    int ink = l.end - l.start;
    while (ink > 0 && info.text[l.start + ink - 1].isSpace()) --ink;
    if (!ink) return {};
    Cell out{1e300, -1e300};
    for (int i = 0; i < ink; ++i) {
        const Cell& c = cells[static_cast<size_t>(i)];
        const double by = info.glyphOffsets.empty() ? 0 : info.glyphOffsets[static_cast<size_t>(l.start + i)];
        out = {std::min(out.left, c.left + by), std::max(out.right, c.right + by)};
    }
    return out;
}

double glyphAdvance(const QRawFont& font, quint32 glyph) { return font.advancesForGlyphIndexes({glyph}).value(0).x(); }
// Contours de glyphes pris en grand. FreeType les arrondit au 1/64 de pixel de la taille de la police, et ses instructions d'ajustement
// gardent quelque chose de ce que la même police a dessiné avant : un bord bouge alors d'un millième de cadratin, ce qui se voyait
// sur un texte agrandi. Une police neuve à une autre taille repart de zéro : une GlyphOutlines par texte dessiné, jamais gardée
class GlyphOutlines {
public:
    QPainterPath path(const QRawFont& font, quint32 glyph)
    {
        const double k = font.pixelSize() > 0 ? kSize / font.pixelSize() : 1;
        if (!from_.isValid() || from_ != font) {
            from_ = large_ = font;
            large_.setPixelSize(kSize);
            known_.clear();
        }
        const auto [it, fresh] = known_.try_emplace(glyph);
        if (fresh) it->second = QTransform::fromScale(1 / k, 1 / k).map(large_.pathForGlyph(glyph));
        return it->second;
    }

private:
    static constexpr double kSize = 4096;
    QRawFont from_, large_;
    std::map<quint32, QPainterPath> known_; // une lettre revient : son contour se relit lentement
};

// Police d'un caractère vertical : Qt y mettrait un trait par caractère, en travers de la colonne
QFont undecorated(QFont f)
{
    f.setUnderline(false);
    f.setStrikeOut(false);
    return f;
}

// ---------------------------------------------------------------- Tsume
//
// La part du blanc de chaque côté d'un caractère que son style lui retire, le long de la ligne (PhotoCraft #32330, layout/tsume.rs) :
// à 100 % il ne prend que la largeur de son encre. Ce qui dépasse reste, une espace ou un emoji garde sa largeur, et approche, crénage
// et échelle horizontale s'appliquent à ce qui reste. Un écart propre à chaque lettre séparerait les formats de Qt, donc le crénage et
// les ligatures : chaque mot reçoit un seul écart, celui de ses lettres resserrées ensemble, d'après lequel les lignes se coupent ; ses
// lettres se posent ensuite à leur place.

// Un caractère dessiné d'un seul tenant : ses indices dans le paragraphe, et sa place sur la ligne de Qt
struct Drawn {
    int start = 0, end = 0;
    double left = 0, width = 0;
    bool space = false, back = false;
    QRawFont font;           // de ses glyphes qui ont une largeur
    quint32 head = 0, tail = 0; // le plus à gauche et le plus à droite
};

// Ceux d'une ligne, dans l'ordre où ils se voient. cells : cellsOf(line) ; after : l'écart que Qt ne montre pas après le dernier
std::vector<Drawn> drawnOf(const QTextLine& line, const QString& text, const std::vector<Cell>& cells, const std::function<double(int)>& after)
{
    const int from = line.textStart(), to = from + line.textLength();
    struct Found {
        double left = 0, headAt = 0, tailAt = 0;
        bool wide = false, back = false;
        QRawFont font;
        quint32 head = 0, tail = 0;
    };
    std::map<int, Found> found;
    double far = -1e300;
    for (const QGlyphRun& run : runsOf(line)) {
        const QRawFont font = run.rawFont();
        const auto glyphs = run.glyphIndexes();
        const auto positions = run.positions();
        const auto indices = run.stringIndexes();
        const auto advances = font.advancesForGlyphIndexes(glyphs, QRawFont::SeparateAdvances);
        for (qsizetype g = 0; g < std::min({glyphs.size(), positions.size(), indices.size(), advances.size()}); ++g) {
            const int i = static_cast<int>(indices[g]);
            if (i < from || i >= to || text[i].isSpace()) continue;
            const double x = positions[g].x(), w = advances[g].x();
            const auto [it, fresh] = found.try_emplace(i, Found{x, x, x, w > 0, run.isRightToLeft(), font, glyphs[g], glyphs[g]});
            Found& f = it->second;
            if (w > 0) far = std::max(far, x + w);
            if (fresh || (f.wide && w <= 0)) continue; // un accent suit sa lettre
            if (!f.wide) {
                f = {x, x, x, true, f.back, font, glyphs[g], glyphs[g]};
                continue;
            }
            f.left = std::min(f.left, x);
            if (x < f.headAt) f.headAt = x, f.head = glyphs[g];
            if (x >= f.tailAt) f.tailAt = x, f.tail = glyphs[g];
        }
    }
    std::vector<Drawn> out;
    for (auto it = found.begin(); it != found.end(); ++it) {
        int end = it->first + 1;
        while (end < to && !text[end].isSpace() && !found.contains(end)) ++end;
        const Found& f = it->second;
        out.push_back({it->first, end, f.left, 0, false, f.back, f.font, f.head, f.tail});
    }
    for (int i = from; i < to; ++i)
        if (text[i].isSpace()) {
            const Cell& c = cells[static_cast<size_t>(i - from)];
            out.push_back({i, i + 1, c.left, c.right - c.left, true, c.back, {}, 0, 0});
        }
    const auto hidden = [&text](const Drawn& d) { return !d.space && unseenAt(text, d.start); };
    std::stable_sort(out.begin(), out.end(), [&](const Drawn& a, const Drawn& b) { return a.left != b.left ? a.left < b.left : hidden(a) && !hidden(b); });
    for (size_t k = 0; k < out.size(); ++k)
        if (!out[k].space) out[k].width = k + 1 < out.size() ? out[k + 1].left - out[k].left : std::max(0.0, far - out[k].left) + after(out[k].start);
    return out;
}

// Les écritures aux lettres liées : elles ne se séparent pas, même d'un réglage à l'autre
bool joinsLetters(const QString& s, int i)
{
    const char32_t c = s[i].isHighSurrogate() && i + 1 < s.size() ? QChar::surrogateToUcs4(s[i], s[i + 1]) : s[i].unicode();
    static constexpr std::pair<char32_t, char32_t> ranges[] = {{0x600, 0x77F}, {0x7C0, 0x7FF}, {0x840, 0x8FF}, {0x1800, 0x18AF}, {0xA840, 0xA87F}, {0xFB50, 0xFDFF}, {0xFE70, 0xFEFE},
                                                               {0x10AC0, 0x10AFF}, {0x10B80, 0x10BAF}, {0x10D00, 0x10D3F}, {0x10F30, 0x10FDF}, {0x1E900, 0x1E95F}};
    return std::ranges::any_of(ranges, [c](const auto& r) { return c >= r.first && c <= r.second; });
}

double tsumeBold(const img::CharStyle& s) { return fauxBoldSpacing(s) * s.size * (scripted(s) ? kScriptSize : 1.0) * s.hscale / 100.0; }

struct Tightened {
    struct Unit {
        int start = 0, end = 0;
        double advance = 0, before = 0; // sa largeur resserrée, et ce dont ses glyphes reculent
    };
    std::vector<Unit> units; // par indice
    std::vector<Squeeze> pieces;
    const Unit* at(int i) const
    {
        const auto it = std::ranges::lower_bound(units, i, {}, &Unit::start);
        return it != units.end() && it->start == i ? &*it : nullptr;
    }
    // Les places d'une ligne une fois ses caractères resserrés ; shift : ce dont les glyphes de Qt bougent
    std::vector<Cell> cells(const QTextLine& line, const QString& text, std::vector<Cell> given, std::vector<double>* shift = nullptr) const
    {
        const int from = line.textStart();
        if (shift) shift->assign(given.size(), 0);
        double x = 0;
        bool first = true;
        for (const Drawn& d : drawnOf(line, text, given, [](int) { return 0.; })) {
            if (std::exchange(first, false)) x = d.left;
            const Unit* u = d.space ? nullptr : at(d.start);
            const double left = x, right = text[d.start] == u'\t' ? std::max(x, d.left + d.width) : x + (u ? u->advance : d.width);
            x = right;
            const double share = (right - left) / (d.end - d.start);
            for (int i = d.start; i < d.end; ++i) {
                const int nth = d.back ? d.end - 1 - i : i - d.start;
                const auto k = static_cast<size_t>(i - from);
                given[k] = {left + nth * share, left + (nth + 1) * share, d.back};
                if (shift) (*shift)[k] = left - d.left - (u ? u->before : 0);
            }
        }
        return given;
    }
};

// room : la place de la ligne la plus étroite, où un mot plus long se coupe n'importe où ; breaks : les coupures permises
Tightened tightenNow(const TextLayoutInfo& info, const QString& para, int offset, QTextOption opt, bool rtl, bool aliased, const std::set<int>& apart, double room, const std::vector<bool>& breaks)
{
    Tightened out;
    const auto styleAt = [&](int i) -> const Span& { return info.spanAt(offset + i); };
    bool any = false;
    for (int i = 0; i < para.size() && !any; ++i) any = styleAt(i).style.tsumeShare() > 0;
    if (!any) return out;
    opt.setWrapMode(QTextOption::NoWrap);
    opt.setAlignment(Qt::AlignLeft);
    QTextLayout probe(para, layoutFont(info.font));
    probe.setTextOption(opt);
    const auto lay = [&](const std::function<double(int)>& after, const std::function<void(const Drawn&)>& fn) {
        probe.setFormats(formatsOf(info, para, offset, true, aliased, apart, out.pieces));
        probe.beginLayout();
        for (QTextLine line = probe.createLine(); line.isValid(); line = probe.createLine()) line.setLineWidth(1e7);
        probe.endLayout();
        for (int n = 0; n < probe.lineCount(); ++n) {
            const QTextLine line = probe.lineAt(n);
            for (const Drawn& d : drawnOf(line, para, cellsOf(line, para, rtl), after))
                if (!d.space) fn(d);
        }
    };
    const auto base = [&](int i) { return styleAt(i).font.letterSpacing(); };
    GlyphOutlines outlines;
    std::vector<std::pair<QRawFont, std::map<quint32, QRectF>>> inks;
    const auto inkBox = [&](const QRawFont& font, quint32 glyph) {
        auto of = std::ranges::find(inks, font, &std::pair<QRawFont, std::map<quint32, QRectF>>::first);
        if (of == inks.end()) of = inks.insert(inks.end(), {font, {}});
        const auto [it, fresh] = of->second.try_emplace(glyph);
        if (fresh && !bitmapFont(font)) it->second = outlines.path(font, glyph).boundingRect();
        return it->second;
    };
    lay(base, [&](const Drawn& d) {
        const img::CharStyle& s = styleAt(d.start).style;
        Tightened::Unit u{d.start, d.end, d.width, 0};
        if (const double share = s.tsumeShare(); share > 0 && !vanished(s)) {
            const QRectF head = inkBox(d.font, d.head), tail = inkBox(d.font, d.tail);
            const double bold = tsumeBold(s) / 4; // une encre plus grasse laisse moins de blanc
            const double before = head.isEmpty() ? 0 : std::max(0.0, head.left() - bold), after = tail.isEmpty() ? 0 : std::max(0.0, glyphAdvance(d.font, d.tail) - tail.right() - bold);
            u.before = before * share;
            u.advance -= u.before + after * share;
        }
        out.units.push_back(u);
    });
    std::ranges::sort(out.units, {}, &Tightened::Unit::start);
    const auto& units = out.units;
    const auto word = [&](size_t k) { return k == 0 || units[k].start != units[k - 1].end || (static_cast<size_t>(units[k].start) < breaks.size() && breaks[static_cast<size_t>(units[k].start)]); };
    std::map<int, double> shown; // la largeur de Qt, par indice
    for (size_t a = 0; a < units.size();) {
        size_t b = a + 1;
        double wide = units[a].advance;
        for (; b < units.size() && !word(b); ++b) wide += units[b].advance;
        for (size_t k = a; k < b;) {
            const int start = units[k].start;
            size_t e = k + 1;
            const auto goesOn = [&] {
                const int i = units[e].start;
                return base(i) == base(start) && (joinsLetters(para, i) || (wide <= room && styleAt(i).style.tsume == styleAt(start).style.tsume));
            };
            while (e < b && goesOn()) ++e;
            out.pieces.push_back({start, units[e - 1].end, base(start)});
            k = e;
        }
        a = b;
    }
    // Un écart par morceau : ce qui lui manque, partagé entre ses lettres ; puis ce que Qt a perdu entre deux morceaux, le crénage
    const auto spacingAt = [&](int i) {
        const auto it = std::ranges::upper_bound(out.pieces, i, {}, &Squeeze::start);
        return it == out.pieces.begin() ? base(i) : std::prev(it)->spacing;
    };
    for (int turn = 0; turn < 3; ++turn) {
        shown.clear();
        lay(spacingAt, [&](const Drawn& d) { shown[d.start] = d.width; });
        bool changed = false;
        size_t k = 0;
        for (Squeeze& q : out.pieces) {
            double missing = 0;
            int count = 0;
            for (; k < units.size() && units[k].start < q.end; ++k, ++count) missing += units[k].advance - shown[units[k].start];
            if (!count || std::abs(missing) <= 0.01) continue;
            q.spacing += missing / count;
            changed = true;
        }
        if (!changed) break;
    }
    return out;
}

// Resserrer un paragraphe demande jusqu'à quatre mises en page : les autres paragraphes d'un long texte, que la frappe ne touche pas,
// gardent leur résultat.
Tightened tighten(const TextLayoutInfo& info, const QString& para, int offset, const QTextOption& opt, bool rtl, bool aliased, const std::set<int>& apart, double room, const std::vector<bool>& breaks)
{
    struct Known {
        QString para;
        std::vector<Span> spans; // dans le paragraphe
        QFont font;
        Qt::LayoutDirection direction = Qt::LeftToRight;
        bool rtl = false, aliased = false;
        std::set<int> apart;
        double room = 0;
        std::vector<bool> breaks;
        Tightened result;
    };
    Known key{para, {}, info.font, opt.textDirection(), rtl, aliased, apart, room, breaks, {}};
    const int size = static_cast<int>(para.size());
    bool any = false;
    for (const Span& s : info.spans) {
        const int a = std::max(0, s.start - offset), b = std::min(size, s.end - offset);
        if (a >= b) continue;
        any = any || s.style.tsumeShare() > 0;
        key.spans.push_back(s);
        key.spans.back().start = a;
        key.spans.back().end = b;
    }
    if (!any) return {};
    const auto sameSpan = [](const Span& a, const Span& b) {
        return a.start == b.start && a.end == b.end && a.style == b.style && a.font == b.font && a.shift == b.shift && a.letter == b.letter && a.word == b.word;
    };
    const auto same = [&](const Known& k) {
        return k.para == key.para && k.direction == key.direction && k.rtl == key.rtl && k.aliased == key.aliased && k.room == key.room && k.font == key.font && k.apart == key.apart &&
               k.breaks == key.breaks && std::ranges::equal(k.spans, key.spans, sameSpan);
    };
    constexpr qsizetype kMost = 100000; // caractères gardés
    static std::atomic<int> changes{0};
    static const bool watched = qGuiApp && QObject::connect(qGuiApp, &QGuiApplication::fontDatabaseChanged, [] { ++changes; });
    Q_UNUSED(watched)
    thread_local std::list<Known> known; // le dernier servi en tête ; un QFont ne se partage pas entre deux fils
    thread_local qsizetype kept = 0;
    thread_local int seen = 0;
    if (const int now = changes; std::exchange(seen, now) != now) {
        known.clear();
        kept = 0;
    }
    if (const auto it = std::ranges::find_if(known, same); it != known.end()) {
        known.splice(known.begin(), known, it);
        return it->result;
    }
    key.result = tightenNow(info, para, offset, opt, rtl, aliased, apart, room, breaks);
    kept += size;
    known.push_front(std::move(key));
    while (known.size() > 1 && kept > kMost) {
        kept -= known.back().para.size();
        known.pop_back();
    }
    return known.front().result;
}

// Les glyphes de la langue de chaque caractère, à la place de ceux de Qt
QGlyphRun localRun(const TextLayoutInfo& info, QGlyphRun run, int offset)
{
    if (info.localForms.empty()) return run;
    const auto glyphs = run.glyphIndexes();
    const auto places = run.positions();
    const auto indices = run.stringIndexes();
    const double em = run.rawFont().pixelSize();
    QList<quint32> outGlyphs;
    QList<QPointF> outPlaces;
    QList<qsizetype> outIndices;
    for (qsizetype i = 0; i < std::min(glyphs.size(), indices.size()); ++i) {
        const auto it = info.localForms.find({offset + static_cast<int>(indices[i]), glyphs[i]});
        const std::vector<LocalGlyph> own = it == info.localForms.end() ? std::vector<LocalGlyph>{{glyphs[i]}} : it->second;
        for (const LocalGlyph& g : own) {
            outGlyphs << g.glyph;
            outPlaces << places[i] + QPointF(g.x, g.y) * em;
            outIndices << indices[i];
        }
    }
    run.setGlyphIndexes(outGlyphs);
    run.setPositions(outPlaces);
    run.setStringIndexes(outIndices);
    return run;
}

// widen : la largeur de ses glyphes ; un accent suit alors celle de sa lettre
QGlyphRun positionedRun(const TextLayoutInfo& info, QGlyphRun run, int offset, double widen)
{
    run = localRun(info, std::move(run), offset);
    if (info.glyphOffsets.empty()) return run;
    auto positions = run.positions();
    const auto indices = run.stringIndexes();
    if (widen != 1)
        for (qsizetype i = 1, base = 0; i < std::min(positions.size(), indices.size()); ++i)
            if (indices[i] != indices[base]) base = i;
            else positions[i].rx() = run.positions()[base].x() + widen * (positions[i].x() - run.positions()[base].x());
    for (qsizetype i = 0; i < std::min(positions.size(), indices.size()); ++i) {
        const size_t index = static_cast<size_t>(offset + indices[i]);
        if (index < info.glyphOffsets.size()) positions[i].rx() += info.glyphOffsets[index];
    }
    run.setPositions(positions);
    return run;
}

} // namespace

namespace {

// Rangées d'un paragraphe dans une forme (PhotoCraft layout/area.rs) : des lignes de base à un interlignage l'une de
// l'autre au moins, chacune avec ses intervalles, de gauche à droite
class AreaRows {
public:
    using Slot = std::pair<size_t, size_t>; // rangée, intervalle
    AreaRows(const img::AreaShape& area, double from, double ascent, double descent, double leading, double least)
        : area_(area), next_(from), ascent_(ascent), descent_(descent), leading_(std::max(leading, 1.0)), least_(least) {}
    const std::pair<double, img::AreaShape::Spans>* row(size_t i)
    {
        while (rows_.size() <= i && !done_) {
            auto r = area_.nextRow(next_, ascent_, descent_, least_);
            if (!r || rows_.size() >= 4096) {
                done_ = true;
                break;
            }
            next_ = r->first + leading_;
            rows_.push_back(std::move(*r));
        }
        return i < rows_.size() ? &rows_[i] : nullptr;
    }
    // Premier intervalle à partir de s où width tient
    std::optional<Slot> fit(Slot s, double width)
    {
        for (; const auto* r = row(s.first); s = {s.first + 1, 0})
            for (; s.second < r->second.size(); ++s.second)
                if (r->second[s.second].second - r->second[s.second].first + 0.5 >= width) return s;
        return std::nullopt;
    }

private:
    const img::AreaShape& area_;
    double next_, ascent_, descent_, leading_, least_;
    std::deque<std::pair<double, img::AreaShape::Spans>> rows_;
    bool done_ = false;
};

// Coule les lignes d'un paragraphe dans une forme. Un mot trop large pour l'intervalle passe au premier qui le contient ;
// s'il ne tient que plus haut, la forme est pleine et la suite est masquée ; s'il ne tient nulle part, il déborde.
class AreaFlow {
public:
    AreaFlow(const img::AreaShape& area, double from, double ascent, double descent, double leading, double least)
        : rows_(area, from, ascent, descent, leading, least), all_(area, area.bounds()[1], ascent, descent, leading, least) {}
    struct Place {
        double base, x, width;
    };
    // L'intervalle de la prochaine ligne ; rien : la forme est pleine
    std::optional<Place> next(double width = 0)
    {
        const auto s = rows_.fit(at_, width);
        if (!s) return std::nullopt;
        at_ = *s;
        const auto* r = rows_.row(at_.first);
        const auto [x0, x1] = r->second[at_.second];
        return Place{r->first, x0, x1 - x0};
    }
    void used() { ++at_.second; } // la ligne posée, on passe à l'intervalle suivant
    bool fitsLater(double width) { return rows_.fit(at_, width).has_value(); }
    bool fitsSomewhere(double width) { return all_.fit({0, 0}, width).has_value(); }

private:
    AreaRows rows_, all_;
    AreaRows::Slot at_{0, 0};
};

} // namespace

static std::unique_ptr<TextLayoutInfo> layoutLines(const img::TextContent& t, const std::vector<std::string>& markers);

namespace {

// Une ligne finie par un trait d'union, au milieu d'un mot
struct HyphenBreak {
    int columns = 0;  // caractères (graphèmes) de la ligne
    double width = 0; // avance du trait d'union
    std::shared_ptr<TextLayoutInfo> hyphen;
    // Recompose la ligne sur ses caractères seuls ; w : la largeur que remplit une ligne justifiée
    void apply(QTextLayout& layout, QTextLine& line, double w, const QTextOption& normal) const
    {
        QTextOption anywhere = normal;
        anywhere.setWrapMode(QTextOption::WrapAnywhere);
        layout.setTextOption(anywhere);
        line.setNumColumns(columns, w);
        layout.setTextOption(normal);
    }
};

// Le coréen se coupe aux espaces, entre les mots : les règles d'Unicode, que Qt suit, le coupent entre deux syllabes (PhotoCraft #5959)
bool insideKoreanWord(const QString& s, int at)
{
    const auto hangul = [](char16_t c) {
        return (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) || (c >= 0xA960 && c <= 0xA97F) || (c >= 0xAC00 && c <= 0xD7FF);
    };
    return at > 0 && at < s.size() && hangul(s[at - 1].unicode()) && hangul(s[at].unicode());
}

// Les arrêts de tabulation d'une ligne qui commence à from du bord du cadre, ou de l'origine d'un texte de point : Qt les compte
// depuis le début de la ligne, et les met à l'échelle de la police : à 72 ppp, sauf d'une mise en page sans surface (spaced)
void setTabStops(QTextOption& opt, double every, double from, bool spaced)
{
    const double scale = spaced ? 1 : qt_defaultDpiY() / 72.0;
    opt.setTabStopDistance(every * scale);
    QList<QTextOption::Tab> stops;
    if (from != 0)
        for (double k = std::floor(from / every) + 1; stops.size() < 200; ++k) stops << QTextOption::Tab((k * every - from) * scale, QTextOption::LeftTab);
    opt.setTabs(stops);
}

int graphemes(const QString& s)
{
    QTextBoundaryFinder f(QTextBoundaryFinder::Grapheme, s);
    int n = 0;
    while (f.toNextBoundary() >= 0) ++n;
    return n;
}

// Avance de [from, to[, indices de la ligne : la somme de celles des caractères, qu'un mélange de sens ne change pas
double advanceOf(const std::vector<Cell>& cells, int from, int to)
{
    double sum = 0;
    for (int i = from; i < to; ++i) sum += cells[static_cast<size_t>(i)].right - cells[static_cast<size_t>(i)].left;
    return sum;
}

// Le trait d'union d'une ligne de droite à gauche finit sur un mot de gauche à droite : il suit sa dernière lettre, à droite,
// et ce qui est plus à droite lui laisse la place. Rend sa position ; l porte encore ses points d'insertion sans origine.
double openForHyphen(TextLayoutInfo& info, TextLayoutInfo::Line& l, const QTextLine& line, const std::vector<Cell>& cells, double hyphen)
{
    const int count = l.end - l.start;
    if (info.glyphOffsets.empty()) info.glyphOffsets.resize(static_cast<size_t>(info.text.size()));
    if (l.carets.empty())
        for (int i = 0; i <= count; ++i) l.carets.push_back(line.cursorToX(line.textStart() + i));
    const double edge = cells[static_cast<size_t>(count) - 1].right;
    double at = inkOf(info, l, cells).right;
    std::vector<size_t> after;
    for (int i = 0; i < count; ++i)
        if (const double left = cells[static_cast<size_t>(i)].left; left > edge - 0.01) {
            after.push_back(static_cast<size_t>(l.start + i));
            at = std::min(at, left + info.glyphOffsets[after.back()]);
        }
    for (const size_t i : after) info.glyphOffsets[i] += hyphen;
    for (double& c : l.carets)
        if (c > at + 0.01) c += hyphen;
    return at;
}

// La coupe la plus loin dans le mot où la ligne s'arrête, si ses lettres et leur trait d'union tiennent dans room (PhotoCraft
// layout/hyphen.rs) ; rien : la ligne garde sa coupe. La ligne passée est recomposée comme elle était.
// ps, inRow : les limites du paragraphe et les lignes d'avant finies par un trait d'union (PhotoCraft #29151)
// hangs : ce dont le caractère donné sort du bord s'il finit la ligne ; la zone n'en tient pas compte
// inside : reçoit une coupe qui tiendrait mais tombe dans une ligature, sauf si uncut l'a déjà ; le paragraphe est à refaire
std::optional<HyphenBreak> hyphenBreak(const img::TextContent& t, const TextLayoutInfo& info, QTextLayout& layout, QTextLine& line, const QString& para, const std::vector<int>& soft,
                                       int offset, double room, const QTextOption& opt, const img::ParaStyle& ps, int inRow, const std::set<int>& uncut, std::optional<int>& inside,
                                       const std::function<double(int)>& hangs = {})
{
    const int start = line.textStart(), end = start + line.textLength(), size = static_cast<int>(para.size());
    if (soft.empty() || end >= size || para[end - 1] == kForcedBreak) return std::nullopt;
    int word = end, next = end; // le mot coupé par la fin de la ligne, ou celui qui la suit
    while (word > start && !para[word - 1].isSpace()) --word;
    while (next < size && !para[next].isSpace()) ++next;
    int from = word; // une coupe après un trait d'union déjà tapé, par exemple, vaut mieux qu'une césure avant elle
    if (word < end) {
        QTextBoundaryFinder f(QTextBoundaryFinder::Line, para.mid(word, next - word));
        f.setPosition(end - word);
        if (f.isAtBoundary()) from = end;
        else if (const auto at = f.toPreviousBoundary(); at > 0) from = word + static_cast<int>(at);
    }
    auto it = std::lower_bound(soft.begin(), soft.end(), next);
    const auto first = std::upper_bound(soft.begin(), soft.end(), std::max(from, start));
    if (first >= it) return std::nullopt;
    // Au bout de ses traits d'union de suite, la ligne finit avant le mot, ou là où elle est pleine si le mot la remplit seul
    const bool over = ps.hyphenation.limit > 0 && inRow >= ps.hyphenation.limit;
    if (over) return std::nullopt;
    int kept = std::max(from, start); // le texte qui resterait sur la ligne sans le mot, espaces de fin ôtés
    while (kept > start && para[kept - 1].isSpace()) --kept;
    const double was = line.width();
    HyphenBreak out;
    const bool rtl = opt.textDirection() == Qt::RightToLeft || (opt.textDirection() == Qt::LayoutDirectionAuto && startsRightToLeft(para));
    // Les positions du mot sur une ligne assez longue, sans justification
    QTextOption plain = opt;
    plain.setAlignment(Qt::AlignLeft);
    out.columns = graphemes(para.mid(start, next - start));
    out.apply(layout, line, 1e7, plain);
    double before = 0;
    const auto measure = [&] {
        layout.setTextOption(plain);
        const double origin = line.cursorToX(start);
        const auto cells = rtl ? cellsOf(line, para, rtl) : std::vector<Cell>();
        before = rtl ? advanceOf(cells, 0, kept - start) : line.cursorToX(kept) - origin;
        if (const int mark = hangs ? lastSeen(para, start, kept) : -1; mark >= 0) before -= hangs(mark);
        std::vector<std::pair<int, double>> at;
        for (auto p = it; p != first;) {
            --p;
            at.emplace_back(*p, rtl ? advanceOf(cells, 0, *p - start) : line.cursorToX(*p) - origin);
        }
        layout.setTextOption(opt);
        return at;
    }();
    int styled = -1;
    const bool zoned = before > 0 && ps.justify == img::ParaStyle::Justify::None && room - before <= ps.hyphenation.zone;
    for (const auto& [at, x] : measure) {
        if (zoned) break; // il reste trop peu de place à remplir : le mot descend entier
        if (x > room) continue;
        const auto& span = info.spanAt(offset + at - 1);
        if (span.start != styled) { // le trait d'union prend le style de la lettre qui le précède
            styled = span.start;
            img::TextContent item;
            item.firstStyle() = span.style;
            item.tracking = 0;
            item.tsume = 0; // il garde son blanc (PhotoCraft #32330)
            item.text = "-";
            item.antialias = t.antialias;
            item.m = t.m;
            item.fractionalWidths = t.fractionalWidths;
            out.hyphen = layoutLines(item, {});
            const auto& c = out.hyphen->lines.front().carets;
            out.width = c.back() - c.front();
        }
        if (x + out.width > room + 0.01) continue;
        out.columns = graphemes(para.mid(start, at - start));
        out.apply(layout, line, room, plain);
        while (line.textStart() + line.textLength() > at && --out.columns > 0) out.apply(layout, line, room, plain); // une ligature ne compte que pour une colonne
        if (line.textStart() + line.textLength() == at) return out;
        if (!uncut.contains(at)) {
            inside = at;
            break;
        }
    }
    layout.setTextOption(opt);
    line.setLineWidth(was);
    return std::nullopt;
}

// La ligne s'arrête dans un mot coréen : elle finit avant lui, sauf s'il la remplit seul. Rend la coupe, sans trait d'union
std::optional<HyphenBreak> koreanBreak(QTextLayout& layout, QTextLine& line, const QString& para, double room, const QTextOption& opt)
{
    const int start = line.textStart(), end = start + line.textLength();
    if (!insideKoreanWord(para, end)) return std::nullopt;
    QTextBoundaryFinder f(QTextBoundaryFinder::Line, para);
    f.setPosition(end);
    int at = end;
    while (at > start && insideKoreanWord(para, at)) at = static_cast<int>(f.toPreviousBoundary());
    if (at <= start) return std::nullopt;
    const double was = line.width();
    HyphenBreak out;
    out.columns = graphemes(para.mid(start, at - start));
    out.apply(layout, line, room, opt);
    while (line.textStart() + line.textLength() > at && --out.columns > 0) out.apply(layout, line, room, opt); // une ligature ne compte que pour une colonne
    if (line.textStart() + line.textLength() == at) return out;
    line.setLineWidth(was);
    return std::nullopt;
}

} // namespace

// Le trait d'union d'une colonne : couché le long d'elle, dans le style de la lettre qui le précède. under : sous une lettre
// debout, le milieu de son trait est sur l'axe ; une lettre couchée partage sa ligne de base avec lui (PhotoCraft #29154).
// Rend la mise en page et son écart à l'axe
static std::pair<std::shared_ptr<TextLayoutInfo>, double> columnHyphen(const img::TextContent& t, const img::CharStyle& style, bool under)
{
    img::TextContent item;
    item.firstStyle() = style;
    item.tracking = 0;
    item.tsume = 0;
    item.firstStyle().openType |= img::CharStyle::RotateRoman;
    item.text = "-";
    item.antialias = t.antialias;
    item.vertical = true;
    item.m = t.m;
    item.fractionalWidths = t.fractionalWidths;
    std::shared_ptr<TextLayoutInfo> hyphen = layoutLines(item, {});
    if (!under) return {std::move(hyphen), 0};
    QFont font = hyphen->spans.front().font;
    font.setUnderline(false);
    font.setStrikeOut(false);
    const QFontMetricsF fm(font, device72());
    QPainterPath ink;
    ink.addText(QPointF(), layoutFont(font), hyphen->text);
    return {std::move(hyphen), ink.isEmpty() ? 0 : (fm.ascent() - fm.descent()) / 2 + ink.boundingRect().center().y()};
}

// Les espacements des paragraphes (PhotoCraft #29156) : les plages se coupent au début de chaque paragraphe, sa largeur des glyphes
// multiplie l'échelle horizontale, et ses mots et ses lettres s'écartent d'une part de l'espace de la plage
static void spaceParagraphs(TextLayoutInfo& info, const img::TextContent& t)
{
    const std::vector<img::ParaStyle> styles = t.paraStyles();
    if (std::ranges::all_of(styles, [](const img::ParaStyle& p) { return p.spacing.plain(); })) return;
    std::vector<Span> out;
    size_t k = 0;
    int from = 0;
    for (size_t p = 0; p < styles.size(); ++p) {
        const qsizetype end = info.text.indexOf(QLatin1Char('\n'), from);
        const int to = end < 0 ? static_cast<int>(info.text.size()) : static_cast<int>(end) + 1;
        const img::ParaStyle::Spacing& spacing = styles[p].spacing;
        const auto add = [&](const Span& s, int a, int b) {
            Span piece = s;
            piece.start = a;
            piece.end = b;
            if (spacing.plain()) return out.push_back(std::move(piece));
            if (spacing.glyphScale() != 1) {
                piece.style.hscale *= spacing.glyphScale();
                piece.font = textFont(piece.style, t.antialias, t.vertical);
            }
            QFont bare = piece.font;
            bare.setLetterSpacing(QFont::AbsoluteSpacing, 0);
            const QFontMetricsF fm(bare, device72());
            const bool upright = t.vertical && !piece.style.hasFeature(img::CharStyle::RotateRoman);
            const double space = vanished(piece.style) ? 0 : upright ? fm.height() : fm.horizontalAdvance(QLatin1Char(' '));
            const double letter = spacing.letterShare() * space, word = (spacing.wordShare() - 1) * space;
            if (t.vertical) {
                piece.letter = letter;
                piece.word = word;
            } else {
                piece.font.setLetterSpacing(QFont::AbsoluteSpacing, piece.font.letterSpacing() + letter);
                piece.font.setWordSpacing(word);
            }
            out.push_back(std::move(piece));
        };
        while (k + 1 < info.spans.size() && info.spans[k].end <= from) ++k;
        if (from == to) add(info.spans[k], from, to); // vide : son point d'insertion et sa puce
        for (int at = from; at < to;) {
            while (k + 1 < info.spans.size() && info.spans[k].end <= at) ++k;
            const int stop = k + 1 < info.spans.size() ? std::min(to, info.spans[k].end) : to;
            add(info.spans[k], at, stop);
            at = stop;
        }
        from = to;
    }
    info.spans = std::move(out);
    info.font = info.spans.front().font;
}

// Un texte ordinaire ; markers : les marqueurs de liste, par paragraphe
static std::unique_ptr<TextLayoutInfo> layoutLines(const img::TextContent& t, const std::vector<std::string>& markers)
{
    auto info = std::make_unique<TextLayoutInfo>();
    info->text = QString::fromStdString(t.text);
    info->font = textFont(t, t.antialias, t.vertical);
    info->vertical = t.vertical;
    const double px = t.fractionalWidths ? 0 : documentPixel(t);
    if (px && !t.vertical) info->glyphOffsets.resize(info->text.size());
    // Plages de style, en indices du QString ; un décalage partagé par tout le texte déplace ses lignes entières
    const std::vector<img::CharRun> runs = t.charRuns();
    const bool shifted = std::any_of(runs.begin(), runs.end(), [&t](const img::CharRun& r) { return shiftOf(r.style) != shiftOf(t); });
    const double shift = shifted ? 0 : shiftOf(t);
    for (size_t i = 0, at = 0; i < runs.size(); ++i) {
        const size_t end = i + 1 < runs.size() ? runs[i + 1].start : t.text.size();
        const int length = static_cast<int>(QString::fromUtf8(t.text.data() + runs[i].start, static_cast<qsizetype>(end - runs[i].start)).size());
        info->spans.push_back({static_cast<int>(at), static_cast<int>(at) + length, runs[i].style, i == 0 ? info->font : textFont(runs[i].style, t.antialias, t.vertical),
                               shifted ? shiftOf(runs[i].style) : 0});
        at += static_cast<size_t>(length);
    }
    spaceParagraphs(*info, t);
    const bool tight = std::ranges::any_of(info->spans, [](const auto& s) { return s.style.tsumeShare() > 0; }) && !vanished(*info);
    const bool spaced = tight || std::any_of(info->spans.begin(), info->spans.end(), [](const auto& s) { return s.font.letterSpacing() != 0 || s.font.wordSpacing() != 0; });
    // La plus grande valeur de fn parmi les styles de [from, to[ ; un paragraphe vide : celui d'avant
    const auto most = [&info](int from, int to, const auto& fn) {
        if (from >= to) return static_cast<double>(fn(info->spanAt(std::max(0, from - 1))));
        double v = -1e300;
        for (const auto& s : info->spans)
            if (s.start < to && s.end > from) v = std::max(v, static_cast<double>(fn(s)));
        return v;
    };
    // Interlignage : la valeur du panneau Caractère, ou (Auto) le pourcentage du corps choisi pour le paragraphe
    const auto leadingIn = [&](const img::ParaStyle& ps, int from, int to) { return most(from, to, [&ps](const Span& s) { return ps.leadingOf(s.style); }); };
    const QString typed = info->text;
    info->text = drawnDigits(*info); // même longueur : les chiffres changés sont tous du plan de base
    if (!t.vertical) joinGeminates(*info);
    const QStringList paragraphs = info->text.split(QLatin1Char('\n'));
    const QStringList typedParagraphs = typed.split(QLatin1Char('\n'));
    int offset = 0;
    QRectF bounds;
    // Sur un tracé, le texte se compose comme un texte de point, aligné dans la place choisie. Dans une forme, chaque
    // ligne prend un intervalle libre ; les lignes masquées continuent sous la forme.
    std::shared_ptr<img::PathFrame> frame;
    if (t.onPath())
        if (auto f = img::PathFrame::of(*t.shape)) frame = std::make_shared<img::PathFrame>(std::move(*f));
    const double pathRoom = frame ? frame->range().value_or(0) : 0;
    const std::optional<img::AreaShape> area = t.inArea() ? img::AreaShape::make(t.shape->path, t.vertical) : std::nullopt;
    std::optional<size_t> areaShown; // la forme est pleine après ces lignes
    // Le marqueur et son espace tabulaire insécable prennent leur place avant la coupure de la première ligne.
    // Les indices de Qt, de la sélection et des styles restent ceux du texte saisi.
    struct Marker {
        std::shared_ptr<TextLayoutInfo> layout;
        double gap = 0, advance = 0;
    };
    const auto markerFor = [&](size_t paragraph) -> Marker {
        if (paragraph >= markers.size() || markers[paragraph].empty()) return {};
        img::TextContent item;
        item.firstStyle() = info->spanAt(offset).style;
        item.tsume = 0;
        item.text = markers[paragraph];
        item.antialias = t.antialias;
        item.vertical = t.vertical;
        item.m = t.m;
        item.fractionalWidths = t.fractionalWidths;
        auto layout = layoutLines(item, {});
        const auto& c = layout->lines.front().carets;
        const QFontMetricsF fm(layout->font, device72());
        const double gap = t.vertical ? fm.height() : fm.horizontalAdvance(QChar(0x2007));
        const double advance = std::abs(c.back() - c.front()) + gap;
        return {std::move(layout), gap, advance};
    };
    if (!t.vertical) {
        double baseline = 0;
        // Ligne de base suivante : l'interlignage le plus grand de la ligne (PhotoCraft) ; la première d'un cadre, contre son haut
        const auto advance = [&](const img::ParaStyle& ps, int from, int to) {
            if (!info->lines.empty()) baseline += leadingIn(ps, from, to);
            else if (t.box) baseline = most(from, to, [](const Span& s) { return firstAscent(s.style, s.font); });
        };
        bool firstParagraph = true;
        // Un mot peut se couper au milieu d'une ligature (PhotoCraft) : le paragraphe est refait avec ses lettres séparées là,
        // et là seulement. Une coupe qui ne finit pas sa ligne, une fois les lettres séparées, est refusée : la ligature revient.
        std::set<int> cuts, uncut;
        for (qsizetype pi = 0; pi < paragraphs.size(); ++pi) {
            const QString& para = paragraphs[pi];
            const auto before = std::tuple(baseline, firstParagraph, info->lines.size(), areaShown, bounds);
            const img::ParaStyle& ps = t.paraAt(static_cast<size_t>(pi));
            auto marker = markerFor(static_cast<size_t>(pi));
            using D = img::ParaStyle::Direction;
            const bool rtl = ps.direction == D::Rtl || (ps.direction == D::Auto && startsRightToLeft(typedParagraphs[pi]));
            // Liste d'un cadre, alignée à gauche : le texte commence à une distance fixe du marqueur, 24/18 de cadratin après une puce,
            // 34/18 après un numéro, et les lignes suivantes se rangent sous lui (PhotoCraft #31460). Un marqueur plus large ou le
            // retrait négatif du paragraphe l'emporte ; s'il ne resterait pas un cadratin au texte, rien ne change.
            double under = 0;
            if (marker.layout && t.box && !area && !rtl && ps.align == img::TextContent::Align::Left && ps.justify == img::TextContent::Justify::None &&
                !startsRightToLeft(typedParagraphs[pi]) && !(ps.indentFirst < 0 && para.contains(u'\t'))) {
                const auto list = t.listAt(static_cast<size_t>(pi));
                const double em = info->spanAt(offset).style.size, share = img::TextContent::bulleted(list) ? 24.0 / 18 : 34.0 / 18;
                const double wide = std::max({share * em, marker.advance, -static_cast<double>(ps.indentFirst)});
                if (t.boxW - ps.indentLeft - ps.indentFirst - wide - ps.indentRight >= em) {
                    marker.advance = wide;
                    under = ps.indentFirst + wide;
                }
            }
            if (!firstParagraph) baseline += ps.spaceBefore; // espace avant, entre deux paragraphes
            firstParagraph = false;
            const auto fontMost = [&](const auto& fn) { return most(offset, offset + static_cast<int>(para.size()), [&](const Span& s) { return fn(s); }); };
            const double paraLeading = leadingIn(ps, offset, offset + static_cast<int>(para.size()));
            std::optional<AreaFlow> flow;
            if (area) {
                const double up = fontMost([](const Span& s) { return QFontMetricsF(s.font, device72()).ascent() + s.shift; });
                const double down = fontMost([](const Span& s) { return QFontMetricsF(s.font, device72()).descent() - s.shift; });
                flow.emplace(*area, info->lines.empty() ? area->bounds()[1] + up : baseline + paraLeading, up, down, paraLeading, info->spanAt(offset).style.size);
            }
            auto layout = spaced ? std::make_unique<QTextLayout>(para, layoutFont(info->font)) : std::make_unique<QTextLayout>(para, info->font, device72());
            std::set<int> apart = cuts;
            for (const Span& s : info->spans)
                if (!s.style.language.empty())
                    for (const int at : unboundLetters(QRawFont::fromFont(s.font), para, std::max(0, s.start - offset), std::min(static_cast<int>(para.size()), s.end - offset), s.style.language)) apart.insert(at);
            layout->setFormats(formatsOf(*info, para, offset, spaced, t.antialias == img::TextContent::AntiAlias::None, apart));
            QTextOption opt;
            opt.setWrapMode(area ? QTextOption::WordWrap : t.box ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
            const bool justified = t.box && ps.justify != img::TextContent::Justify::None;
            if (justified) opt.setAlignment(Qt::AlignJustify);
            // Des chiffres indiens dessinés compteraient pour la première lettre de gauche à droite : le sens reste celui
            // du texte tapé (PhotoCraft)
            if (ps.direction != D::Auto) opt.setTextDirection(rtl ? Qt::RightToLeft : Qt::LeftToRight);
            else if (rtl && para != typedParagraphs[pi]) opt.setTextDirection(Qt::RightToLeft);
            layout->setTextOption(opt);
            Tightened tsume;
            if (tight) {
                std::vector<bool> words;
                if (t.box) {
                    words.resize(static_cast<size_t>(para.size()) + 1);
                    for (QTextBoundaryFinder f(QTextBoundaryFinder::Line, para); f.position() >= 0 && f.position() <= para.size(); f.toNextBoundary())
                        words[static_cast<size_t>(f.position())] = f.boundaryReasons().testFlag(QTextBoundaryFinder::BreakOpportunity);
                }
                const double narrowest = t.box && !area ? std::max(1.0, t.boxW - ps.indentLeft - ps.indentRight - std::max<double>(0, ps.indentFirst) - marker.advance) : 1e300;
                tsume = tighten(*info, para, offset, opt, rtl, t.antialias == img::TextContent::AntiAlias::None, apart, narrowest, words);
                if (!tsume.pieces.empty()) {
                    layout->setFormats(formatsOf(*info, para, offset, spaced, t.antialias == img::TextContent::AntiAlias::None, apart, tsume.pieces));
                    if (info->glyphOffsets.empty()) info->glyphOffsets.resize(static_cast<size_t>(info->text.size()));
                }
            }
            const bool tightened = !tsume.pieces.empty();
            const auto cellsAt = [&](const QTextLine& line) {
                std::vector<Cell> cells = cellsOf(line, para, rtl);
                return tightened ? tsume.cells(line, para, std::move(cells)) : cells;
            };
            // Qt justifie ; il laisse la dernière ligne et celles à retour forcé, que Photoshop justifie aussi (sauf la
            // dernière selon le mode) : toutes sont forcées, et celle qui ne doit pas l'être reçoit la largeur de son texte
            if (justified) layout->setFlags(Qt::TextJustificationForced);
            // Césure (PhotoCraft #8942) : dans un cadre ou une forme ; de droite à gauche, celle des mots d'une langue qui en a
            const std::vector<int> soft = ps.hyphenate && (t.box || area)
                                              ? hyphenation::points(typedParagraphs[pi], [&](int i) { return info->spanAt(offset + i).style.language; }, ps.hyphenation)
                                              : std::vector<int>();
            const bool hangs = t.box && !area && ps.hangingPunctuation && !vanished(*info);
            std::vector<bool> breaks; // coupures de ligne permises
            if (hangs) {
                breaks.resize(static_cast<size_t>(para.size()) + 1);
                for (QTextBoundaryFinder f(QTextBoundaryFinder::Line, para); f.position() >= 0 && f.position() <= para.size(); f.toNextBoundary()) breaks[static_cast<size_t>(f.position())] = true;
            }
            // Les espacements mini et maxi d'une ligne justifiée (PhotoCraft #29162) : de gauche à droite, sans tabulation. Une ligne à
            // ponctuation marginale s'étire sans se serrer : elle est coupée d'après la place que ses signes laissent
            const bool limits = justified && !rtl && !vanished(*info) && !para.contains(u'\t') &&
                                std::ranges::none_of(para, [](QChar c) { return c.direction() == QChar::DirR || c.direction() == QChar::DirAL; });
            const Reach least = limits && !hangs ? reachOf(ps.spacing, true) : Reach{}, widest = limits ? reachOf(ps.spacing, false) : Reach{};
            const auto startsFrom = [&](const QTextLine& line) {
                auto starts = clusterStarts(line, para.size());
                starts.erase(starts.begin(), starts.begin() + line.textStart());
                return starts;
            };
            std::optional<int> inside;
            const bool tabbed = para.contains(u'\t') && t.tabs.every > 0;
            layout->beginLayout();
            int qtLine = 0, inRow = 0;
            while (!inside) {
                QTextLine line = layout->createLine();
                if (!line.isValid()) break;
                // Retraits : à gauche, à droite ; celui de première ligne, du côté où elle commence (PhotoCraft #11111)
                const double first = qtLine == 0 ? ps.indentFirst : under;
                const double lead = qtLine == 0 ? marker.advance : 0;
                const double inset = ps.indentLeft + first + ps.indentRight + lead;
                if (tabbed) {
                    setTabStops(opt, t.tabs.every, (rtl ? ps.indentRight : ps.indentLeft) + first + lead, spaced);
                    layout->setTextOption(opt);
                }
                AreaFlow::Place slot{0, 0, t.box ? t.boxW : pathRoom};
                std::optional<HyphenBreak> cut; // la ligne finit au milieu d'un mot
                std::optional<HyphenBreak> korean; // ou avant un mot coréen que Qt aurait coupé
                if (flow && !areaShown) {
                    auto place = flow->next();
                    if (place) {
                        line.setLineWidth(std::max(1.0, place->width - inset));
                        const double need = line.naturalTextWidth() + inset;
                        if (need > place->width + 0.5 && !hyphenBreak(t, *info, *layout, line, para, soft, offset, place->width - inset, opt, ps, inRow, uncut, inside)) {
                            if (flow->fitsLater(need)) place = flow->next(need);
                            else if (flow->fitsSomewhere(need)) place.reset();
                        }
                    }
                    if (place) {
                        slot = *place;
                        flow->used();
                    } else {
                        areaShown = info->lines.size();
                    }
                }
                const double left = slot.x + ps.indentLeft + (rtl ? 0 : first);
                const double edge = t.box ? std::max(1.0, slot.width - inset) : 0; // la place entre les bords
                double room = edge;                                               // avec ce qui en sort
                // Ponctuation marginale (PhotoCraft layout/hanging.rs) : les signes des deux bouts ne comptent pas dans la ligne
                const int start = line.textStart();
                int leading = -1, trailing = -1;
                double fitRoom = 0; // la largeur où la ligne s'est coupée, si elle peut se serrer
                const auto lineEnd = [&] { return start + line.textLength(); };
                if (hangs) {
                    // Les largeurs du reste du paragraphe, sans coupure ni justification
                    QTextOption plain = opt;
                    plain.setAlignment(Qt::AlignLeft);
                    layout->setTextOption(plain);
                    line.setLineWidth(1e7);
                    const std::vector<Cell> cells = cellsAt(line);
                    layout->setTextOption(opt);
                    const auto hangOf = [&](int i) {
                        const auto n = static_cast<size_t>(i - start);
                        return n < cells.size() && cells[n].back == rtl ? hangShare(para, i) * std::max(0.0, cells[n].right - cells[n].left) : 0;
                    };
                    // Un signe qui dépasse, mais tient une fois sorti, reste s'il finit bien la ligne
                    const auto breakAt = [&](double limit) {
                        double x = 0;
                        for (size_t i = 0; i < cells.size() && para[start + static_cast<int>(i)] != kForcedBreak; ++i) {
                            const int at = start + static_cast<int>(i);
                            x += cells[i].right - cells[i].left;
                            if (para[at].isSpace() || x <= limit) continue;
                            if (const double by = hangOf(at); by > 0 && x - by <= limit)
                                for (const double slack : {0.05, 0.5}) {
                                    line.setLineWidth(x + slack);
                                    if (lastSeen(para, start, lineEnd()) == at) return;
                                }
                            break;
                        }
                        line.setLineWidth(limit);
                    };
                    leading = (qtLine == 0 && marker.layout) || para.contains(u'\t') ? -1 : firstSeen(para, start, start + static_cast<int>(cells.size()));
                    double out = leading >= 0 ? hangOf(leading) : 0;
                    for (;;) {
                        breakAt(edge + out);
                        if (!soft.empty()) cut = hyphenBreak(t, *info, *layout, line, para, soft, offset, edge + out, opt, ps, inRow, uncut, inside, hangOf);
                        // Un mot coupé parce qu'il est plus large que le cadre garde son premier signe dedans
                        if (cut || inside || out <= 0 || breaks[static_cast<size_t>(lineEnd())] || para[lineEnd() - 1] == kForcedBreak) break;
                        out = 0;
                        leading = -1;
                    }
                    if (!cut && !inside) korean = koreanBreak(*layout, line, para, edge + out, opt);
                    trailing = cut ? -1 : lastSeen(para, start, lineEnd());
                    const double end = trailing >= 0 ? hangOf(trailing) : 0;
                    room = edge + (leading == trailing ? std::max(out, end) : out + end);
                } else {
                    if (!least.none()) { // un mot de plus, si la ligne le tient au minimum
                        QTextOption plain = opt;
                        plain.setAlignment(Qt::AlignLeft);
                        layout->setTextOption(plain);
                        line.setLineWidth(2 * room);
                        const std::vector<Cell> cells = cellsAt(line);
                        fitRoom = squeezedRoom(*info, cells, roomsOf(*info, least, cells, startsFrom(line), offset + start, line.textLength()), offset + start, room);
                        layout->setTextOption(opt);
                    }
                    const double breakRoom = std::max(room, fitRoom);
                    line.setLineWidth(t.box ? breakRoom : 1e7);
                    if (!soft.empty()) cut = hyphenBreak(t, *info, *layout, line, para, soft, offset, breakRoom, opt, ps, inRow, uncut, inside);
                    if (t.box && !cut && !inside) korean = koreanBreak(*layout, line, para, breakRoom, opt);
                }
                inRow = cut ? inRow + 1 : 0;
                const double hyphenWidth = cut ? cut->width : 0;
                const auto setWidth = [&](double w) {
                    if (cut || korean) (cut ? cut : korean)->apply(*layout, line, w, opt);
                    else line.setLineWidth(w);
                };
                if (cut) setWidth(std::max(room, fitRoom) - hyphenWidth);
                const bool last = line.textStart() + line.textLength() >= para.size();
                // Ligne justifiée : elle remplit la largeur ; la dernière suit le mode de justification
                const bool tail = last && ps.justify == img::TextContent::Justify::All;
                const bool fills = justified && (tail || (!last && para.mid(line.textStart(), line.textLength()).trimmed().contains(QLatin1Char(' '))));
                // Ces lignes-là ne laissent pas Qt les justifier : il élargit aussi les espaces d'avant une tabulation, étire les
                // lettres qui la suivent, et compte les espaces de fin d'une ligne de droite à gauche
                const bool own = fills && !vanished(*info) && (rtl || (tightened && widest.letter <= 0 && widest.glyph <= 0) || (hangs && widest.letter <= 0 && widest.glyph <= 0) || para.mid(line.textStart(), line.textLength()).trimmed().contains(u'\t'));
                const bool squeezed = fitRoom > room && line.naturalTextWidth() > room - hyphenWidth + 0.05;
                const bool fitted = squeezed || (fills && !own && (widest.letter > 0 || widest.glyph > 0) && para.mid(line.textStart(), line.textLength()).trimmed().contains(QLatin1Char(' ')));
                const bool stretched = fills && !own && !fitted;
                double width = stretched ? room - hyphenWidth : line.naturalTextWidth();
                if (stretched && fitRoom > room) setWidth(room - hyphenWidth); // coupée plus large, rien de plus n'y tient
                if (justified && !stretched) setWidth(squeezed ? width + 0.05 : std::min(room - hyphenWidth, width + 0.05));
                if (cut) { // Qt garde de la place au dépassement de la dernière lettre : le trait d'union la suit de près
                    const auto extent = [&] { return rtl ? advanceOf(cellsAt(line), 0, line.textLength()) : line.cursorToX(line.textStart() + line.textLength()) - line.cursorToX(line.textStart()); };
                    if (!stretched) width = extent();
                    else if (const double gap = width - extent(); std::abs(gap) > 0.01) setWidth(width + gap);
                }
                const int length = line.textLength() - (para.mid(line.textStart(), line.textLength()).endsWith(kForcedBreak) ? 1 : 0);
                img::TextContent::Align align = ps.align;
                if (justified && last && ps.justify != img::TextContent::Justify::All)
                    align = ps.justify == img::TextContent::Justify::LastCenter ? img::TextContent::Align::Center
                            : ps.justify == img::TextContent::Justify::LastRight ? img::TextContent::Align::Right
                            : rtl ? img::TextContent::Align::Right // une ligne qui ne remplit pas le cadre reste à son départ
                                  : img::TextContent::Align::Left;
                if (fills || (justified && !last)) align = rtl ? img::TextContent::Align::Right : img::TextContent::Align::Left;
                TextLayoutInfo::Line l;
                l.start = offset + line.textStart();
                l.end = offset + line.textStart() + length;
                if (tightened) {
                    const std::vector<Cell> cells = cellsAt(line);
                    const Cell ink = inkOf(*info, l, cells);
                    caretsAt(l, cells, rtl);
                    width = ink.right - ink.left;
                }
                if (px && !vanished(*info)) {
                    if (l.carets.empty())
                        for (int i = 0; i <= length; ++i) l.carets.push_back(line.cursorToX(line.textStart() + i));
                    width = wholePixelLine(*info, l, line, rtl || tightened ? cellsAt(line) : std::vector<Cell>(), px, squeezed ? 0 : room - hyphenWidth, stretched);
                }
                // Texte de point : les espaces de fin pendent hors de la ligne, avec les liants invisibles qui les suivent (PhotoCraft #12326)
                if (!t.box && !rtl && !vanished(*info)) {
                    int tail = length;
                    while (tail > 0 && (para[start + tail - 1].isSpace() || invisibleJoiner(para[start + tail - 1]))) --tail;
                    while (tail < length && !para[start + tail].isSpace()) ++tail; // un liant collé à une lettre reste avec elle
                    if (tail < length)
                        width = std::min(width, l.carets.empty() ? line.cursorToX(start + tail) - line.cursorToX(start) : l.carets[static_cast<size_t>(tail)] - l.carets.front());
                }
                // Ce qui sort, mesuré après les arrondis : du bord du signe à sa lettre
                double hangLeft = 0, hangRight = 0;
                std::pair<int, int> held{-1, -1};
                if (hangs) {
                    const std::vector<Cell> cells = cellsAt(line);
                    const Cell ink = inkOf(*info, l, cells);
                    const auto at = [&](size_t i) { return cells[i].left + (info->glyphOffsets.empty() ? 0 : info->glyphOffsets[static_cast<size_t>(l.start) + i]); };
                    const auto share = [&](int i) { return i >= start && i < start + length && cells[static_cast<size_t>(i - start)].back == rtl ? hangShare(para, i) : 0; };
                    const int west = rtl ? trailing : leading, east = rtl ? leading : trailing;
                    if (const double by = share(west); by > 0) {
                        const double from = at(static_cast<size_t>(west - start));
                        double next = ink.right;
                        for (size_t i = 0; i < static_cast<size_t>(length); ++i)
                            if (at(i) > from + 0.01 && !unseenAt(para, start + static_cast<int>(i))) next = std::min(next, at(i));
                        hangLeft = by * (next - ink.left);
                    }
                    const double inked = rtl ? ink.right - ink.left : width;
                    if (const double by = share(east); by > 0) hangRight = by * std::max(0.0, ink.left + inked - at(static_cast<size_t>(east - start)));
                    if (west == east) { // seul sur sa ligne, il sort du bord où elle est posée
                        if (align != img::TextContent::Align::Left) hangLeft = 0;
                        if (align != img::TextContent::Align::Right) hangRight = 0;
                    }
                    if (hangLeft > 0) held.first = west - start;
                    if (hangRight > 0) held.second = east - start;
                    room = edge + hangLeft + hangRight;
                }
                if (own) {
                    auto starts = clusterStarts(line, para.size());
                    starts.erase(starts.begin(), starts.begin() + line.textStart());
                    for (int i = 0; i < length; ++i)
                        if (para[line.textStart() + i] == u'\t') starts[static_cast<size_t>(i)] = true;
                    if (const double w = stretchLine(*info, l, cellsAt(line), rtl, starts, px, room - hyphenWidth, tail, held); w > 0) width = w;
                }
                if (fitted) {
                    const Reach& reach = squeezed ? least : widest;
                    const std::vector<Cell> cells = cellsAt(line);
                    const auto rooms = roomsOf(*info, reach, cells, startsFrom(line), l.start, length);
                    if (const double w = fitLine(*info, l, cells, rooms, reach.glyph, px, room - hyphenWidth); w > 0) width = w;
                }
                // Les espaces de fin d'une ligne de droite à gauche sortent du cadre ou de la ligne, à gauche
                double hung = 0;
                if (rtl && !own && !vanished(*info) && (t.box || (length > 0 && para[start + length - 1].isSpace()))) {
                    std::vector<Cell> cells = cellsAt(line);
                    const Cell ink = inkOf(*info, l, cells);
                    if (!info->glyphOffsets.empty())
                        for (int i = 0; i < length; ++i) {
                            const double by = info->glyphOffsets[static_cast<size_t>(l.start + i)];
                            cells[static_cast<size_t>(i)].left += by;
                            cells[static_cast<size_t>(i)].right += by;
                        }
                    hung = ink.left;
                    if (px && !t.box) width -= hung; // les points d'insertion sont déjà aux pixels entiers
                    else {
                        caretsAt(l, cells, rtl);
                        width = ink.right - ink.left;
                    }
                }
                const double hyphenAt = cut && rtl ? openForHyphen(*info, l, line, cellsAt(line), hyphenWidth) : width;
                width += hyphenWidth;
                const double total = width + lead;
                double x = 0;
                switch (align) {
                case img::TextContent::Align::Left: x = left; break;
                // Texte de point centré : la moitié du retrait de première ligne, comme dans un cadre (PhotoCraft #11111)
                case img::TextContent::Align::Center: x = t.box ? left + (room - width) / 2 : (pathRoom + (rtl ? -first : first) - total) / 2; break;
                case img::TextContent::Align::Right: x = slot.x + slot.width - ps.indentRight - (rtl ? first : 0) - total; break;
                }
                x -= hung + (align == img::TextContent::Align::Right ? 0 : hangLeft);
                if (align == img::TextContent::Align::Right) x += hangRight;
                l.hangLeft = hangLeft;
                l.hangRight = hangRight;
                if (!area) advance(ps, l.start, l.end);
                else if (areaShown) baseline = std::max(baseline, area->bounds()[3]) + paraLeading;
                else baseline = slot.base;
                if (qtLine == 0 && marker.layout) {
                    l.marker = marker.layout;
                    l.markerAt = QPointF(rtl ? x + width + marker.gap : x, baseline);
                    if (!rtl) x += lead;
                }
                if (cut) {
                    l.hyphen = cut->hyphen;
                    l.hyphenAt = QPointF(x + hyphenAt, baseline);
                }
                // Avant de poser la ligne : ensuite, dans un cadre, Qt ramène à 0 un point d'insertion sorti à gauche
                const bool gone = vanished(*info);
                if (tightened) { // chaque lettre d'un mot à sa place, son encre reculée du blanc retiré devant elle
                    std::vector<double> shift;
                    tsume.cells(line, para, cellsOf(line, para, rtl), &shift);
                    for (int i = 0; i < length; ++i) info->glyphOffsets[static_cast<size_t>(l.start + i)] += px ? std::round(shift[static_cast<size_t>(i)] / px) * px : shift[static_cast<size_t>(i)];
                }
                if (l.carets.empty())
                    for (int i = line.textStart(); i <= line.textStart() + length; ++i) l.carets.push_back(gone ? 0 : line.cursorToX(i));
                for (double& c : l.carets) c += x;
                line.setPosition(QPointF(x, baseline - shift - line.ascent()));
                l.base = baseline - shift;
                l.ascent = line.ascent();
                l.descent = line.descent();
                l.origin = x;
                l.layout = layout.get();
                l.qtLine = qtLine++;
                // Encre approchée : la hauteur des polices de la ligne, et leurs décalages
                const double up = most(l.start, l.end, [](const Span& s) { return QFontMetricsF(s.font, device72()).ascent() + s.shift; });
                const double down = most(l.start, l.end, [](const Span& s) { return QFontMetricsF(s.font, device72()).descent() - s.shift; });
                bounds = bounds.united(QRectF(x, l.base - up, gone ? 1.0 : std::max(width, 1.0), std::max(1.0, up + down)));
                info->lines.push_back(std::move(l));
            }
            layout->endLayout();
            bool again = false;
            if (inside) {
                again = true;
                if (!cuts.insert(*inside).second) {
                    uncut.insert(*inside);
                    cuts.erase(*inside);
                }
            } else {
                for (auto at = cuts.begin(); at != cuts.end();) {
                    const bool ends = std::any_of(info->lines.begin() + static_cast<std::ptrdiff_t>(std::get<2>(before)), info->lines.end(), [&](const auto& l) { return l.end == offset + *at; });
                    if (!ends) {
                        uncut.insert(*at);
                        again = true;
                    }
                    at = ends ? std::next(at) : cuts.erase(at);
                }
            }
            if (again) {
                std::tie(baseline, firstParagraph, std::ignore, areaShown, bounds) = before;
                info->lines.resize(std::get<2>(before));
                if (!info->glyphOffsets.empty()) std::fill_n(info->glyphOffsets.begin() + offset, para.size(), 0.0);
                --pi;
                continue;
            }
            cuts.clear();
            uncut.clear();
            if (layout->lineCount() == 0) { // paragraphe vide : une ligne vide pour le point d'insertion
                AreaFlow::Place slot{0, 0, t.box ? t.boxW : pathRoom};
                if (!area) {
                    advance(ps, offset, offset);
                } else {
                    if (!areaShown) {
                        if (const auto place = flow->next(marker.advance)) slot = *place;
                        else areaShown = info->lines.size();
                    }
                    baseline = areaShown ? std::max(baseline, area->bounds()[3]) + paraLeading : slot.base;
                }
                const QFontMetricsF fm(info->spanAt(std::max(0, offset - 1)).font, device72());
                TextLayoutInfo::Line l;
                l.start = l.end = offset;
                l.base = baseline - shift;
                l.ascent = fm.ascent();
                l.descent = fm.descent();
                const double room = slot.width - marker.advance;
                double x = slot.x;
                x += ps.align == img::TextContent::Align::Center ? room / 2 : ps.align == img::TextContent::Align::Right ? room : 0;
                if (marker.layout) {
                    l.marker = marker.layout;
                    l.markerAt = QPointF(x, baseline);
                    x += marker.advance;
                }
                l.origin = x;
                l.carets = {x};
                info->lines.push_back(std::move(l));
            }
            info->layouts.push_back(std::move(layout));
            info->layoutStarts.push_back(offset);
            offset += static_cast<int>(para.size()) + 1;
            baseline += ps.spaceAfter; // espace après
        }
    } else {
        // Qt n'écrit pas en colonnes : caractères debout, les uns sous les autres ; colonnes de droite à gauche
        double column = 0;
        for (qsizetype pi = 0; pi < paragraphs.size(); ++pi) {
            const QString& para = paragraphs[pi];
            const img::ParaStyle& ps = t.paraAt(static_cast<size_t>(pi));
            const auto marker = markerFor(static_cast<size_t>(pi));
            int i = 0;
            bool newColumn = false;
            if (pi > 0) column -= ps.spaceBefore; // espace avant, entre deux paragraphes
            const bool justified = t.box && ps.justify != img::TextContent::Justify::None;
            std::vector<bool> breaks(static_cast<size_t>(para.size()) + 1); // coupures de ligne permises
            if (t.box)
                for (QTextBoundaryFinder f(QTextBoundaryFinder::Line, para); f.position() >= 0 && f.position() < para.size(); f.toNextBoundary())
                    if (f.isAtBoundary() && f.boundaryReasons().testFlag(QTextBoundaryFinder::BreakOpportunity)) breaks[static_cast<size_t>(f.position())] = !insideKoreanWord(para, static_cast<int>(f.position()));
            const bool hangs = t.box && !area && ps.hangingPunctuation; // ponctuation marginale, comme en lignes
            const std::vector<int> soft = ps.hyphenate && t.box ? hyphenation::points(typedParagraphs[pi], [&](int i) { return info->spanAt(offset + i).style.language; }, ps.hyphenation)
                                                                : std::vector<int>();
            int inRow = 0; // colonnes de suite finies par un trait d'union
            const int paraEnd = offset + static_cast<int>(para.size());
            const double paraLeading = leadingIn(ps, offset, paraEnd), half = most(offset, paraEnd, [](const Span& s) { return s.style.size / 2.0; });
            std::optional<AreaFlow> flow; // les colonnes sont les rangées de la forme tournée
            if (area) flow.emplace(*area, info->lines.empty() ? area->bounds()[1] + half : paraLeading - column, half, half, paraLeading, info->spanAt(offset).style.size);
            // Tsume : le blanc retiré avant l'encre et après, le long de la colonne seulement ; un romain couché se resserre comme en ligne
            const auto blankOf = [&](const Span& span, const QString& ch, bool turned) {
                const double share = span.style.tsumeShare();
                if (share <= 0 || vanished(span.style) || ch[0].isSpace() || pictured(span.font, ch)) return std::pair{0., 0.};
                QPainterPath path;
                path.addText(QPointF(), layoutFont(undecorated(span.font)), ch);
                const QRectF ink = path.boundingRect();
                if (ink.isEmpty()) return std::pair{0., 0.};
                const QFontMetricsF fm(span.font, device72());
                const double bold = tsumeBold(span.style) / (turned ? 4 : 2);
                const double before = turned ? ink.left() : fm.ascent() + ink.top(), after = turned ? fm.horizontalAdvance(ch) - ink.right() : fm.descent() - ink.bottom();
                return std::pair{std::max(0.0, before - bold) * share, std::max(0.0, after - bold) * share};
            };
            const auto lengthOf = [&](int at) {
                const Span& span = info->spanAt(offset + at);
                const QString ch = para.mid(at, nextCharacter(para, at) - at);
                const bool turned = span.style.hasFeature(img::CharStyle::RotateRoman) && turnsInColumn(ch);
                const QFontMetricsF fm(span.font, device72());
                const bool space = ch == QLatin1String(" ") || ch == QChar(0xA0);
                const double extra = span.letter + (space ? span.word : 0);
                const auto [before, after] = blankOf(span, ch, turned);
                return std::tuple(turned, (turned ? fm.horizontalAdvance(ch) : fm.height()) - before - after + extra, extra, turned ? (after - before) / 2 : -before);
            };
            do {
                TextLayoutInfo::Line l;
                l.start = offset + i;
                const double lead = i == 0 ? marker.advance : 0, first = i == 0 ? ps.indentFirst : 0;
                const double inset = ps.indentLeft + ps.indentRight + first; // retraits du haut, du bas et de première ligne
                double y = lead, exactY = lead;
                AreaFlow::Place slot{0, 0, t.box ? t.boxH : pathRoom};
                if (flow && !areaShown) {
                    const double need = inset + lead + (i < para.size() && para[i] != kForcedBreak ? std::get<1>(lengthOf(i)) : 0);
                    const bool fits = flow->fitsLater(need);
                    if (const auto place = fits || !flow->fitsSomewhere(need) ? flow->next(fits ? need : 0) : std::nullopt) {
                        slot = *place;
                        flow->used();
                    } else {
                        areaShown = info->lines.size();
                    }
                }
                l.carets.push_back(y);
                const size_t firstCell = info->glyphs.size();
                const double edge = t.box ? std::max(1.0, slot.width - inset) : 0;
                double room = edge;
                const int from = i;
                const int paraSize = static_cast<int>(para.size());
                int headMark = hangs && !(i == 0 && marker.layout) && !para.contains(u'\t') ? firstSeen(para, i, paraSize) : -1;
                if (headMark >= 0) room += hangShare(para, headMark) * std::get<1>(lengthOf(headMark));
                newColumn = false;
                std::vector<double> exactAt{exactY}; // les points d'insertion, sans arrondi
                std::shared_ptr<TextLayoutInfo> hyphen; // le mot est coupé au bas de la colonne
                double hyphenAxis = 0, hyphenLength = 0;
                while (i < para.size() && para[i] != kForcedBreak) {
                    const int next = nextCharacter(para, i);
                    // Romain tourné : le caractère couché le long de la colonne avance de sa largeur (PhotoCraft #16375)
                    const auto [turned, exact, extra, back] = lengthOf(i);
                    // La coupure précède les arrondis : au dernier endroit permis, au milieu d'un mot trop long ; l'espace dépasse
                    // Un signe qui tient une fois sorti du cadre reste s'il finit la colonne
                    const double out = hangs ? hangShare(para, i) * exact : 0;
                    const bool stays = out > 0 && exactY + exact - out <= room && (next >= paraSize || para[next].isSpace() || breaks[static_cast<size_t>(next)]);
                    if (t.box && exactY + exact > room && !stays && info->glyphs.size() > firstCell && !para[i].isSpace()) {
                        int cut = i;
                        while (cut > from && !breaks[static_cast<size_t>(cut)]) --cut;
                        // Les limites du paragraphe valent comme en lignes : traits d'union de suite, et zone laissée sans le mot (PhotoCraft #29151)
                        int kept = cut;
                        while (kept > from && para[kept - 1].isSpace()) --kept;
                        const int mark = hangs ? lastSeen(para, from, kept) : -1;
                        const double markOut = mark >= 0 ? hangShare(para, mark) * (exactAt[static_cast<size_t>(mark - from) + 1] - exactAt[static_cast<size_t>(mark - from)]) : 0;
                        const bool whole = (ps.hyphenation.limit > 0 && inRow >= ps.hyphenation.limit) ||
                                           (kept > from && !justified && room - exactAt[static_cast<size_t>(kept - from)] + markOut <= ps.hyphenation.zone);
                        // Césure : la coupe la plus basse dans le mot, si le trait d'union tient sous elle (PhotoCraft #29154)
                        for (auto at = whole ? soft.begin() : std::upper_bound(soft.begin(), soft.end(), i); at != soft.begin() && *std::prev(at) > cut && !hyphen;) {
                            --at;
                            const Span& span = info->spanAt(offset + *at - 1);
                            const auto letter = std::find_if(info->glyphs.rbegin(), info->glyphs.rend(), [&](const auto& g) { return g.start < offset + *at; });
                            auto [made, axis] = columnHyphen(t, span.style, letter == info->glyphs.rend() || !letter->turned);
                            const auto& c = made->lines.front().carets;
                            const double length = std::abs(c.back() - c.front());
                            const auto n = static_cast<size_t>(*at - from); // au pixel entier, les arrondis des lettres comptent aussi
                            if (std::max(exactAt[n], l.carets[n]) + length > room + 0.01) continue;
                            hyphen = std::move(made);
                            hyphenAxis = axis;
                            hyphenLength = length;
                            cut = *at;
                        }
                        if (cut == from && room > edge) { // un mot trop long garde son premier signe dans le cadre
                            room = edge;
                            headMark = -1;
                            info->glyphs.erase(info->glyphs.begin() + static_cast<std::ptrdiff_t>(firstCell), info->glyphs.end());
                            l.carets.resize(1);
                            exactAt.resize(1);
                            y = exactY = lead;
                            i = from;
                            continue;
                        }
                        if (cut > from) {
                            i = cut;
                            while (info->glyphs.back().start >= offset + i) info->glyphs.pop_back();
                            l.carets.resize(static_cast<size_t>(i - from) + 1);
                        }
                        break;
                    }
                    exactY += exact;
                    double advance = px && !para[i].isSpace() ? std::round(exact / px) * px : exact;
                    if (px && t.box && exactY <= room) advance = std::min(advance, std::max(0.0, room - y));
                    info->glyphs.push_back({QRectF(0, y, 0, extra == 0 ? advance : std::max(0.0, advance - extra)), offset + i, next - i, turned, back});
                    for (; i < next - 1; ++i) { // au milieu d'un emoji : son début
                        l.carets.push_back(y);
                        exactAt.push_back(exactAt.back());
                    }
                    y += advance;
                    ++i;
                    l.carets.push_back(y);
                    exactAt.push_back(exactY);
                }
                l.end = offset + i;
                inRow = hyphen ? inRow + 1 : 0;
                // L'axe de la colonne : à l'interlignage de la précédente, au bord droit d'un cadre pour la première
                const double leading = leadingIn(ps, l.start, l.end);
                if (area) column = areaShown ? std::min(column, -area->bounds()[3]) - paraLeading : -slot.base;
                else if (!info->lines.empty()) column -= leading;
                else if (t.box) column = t.boxW - leading / 2;
                l.base = column + shift;
                l.ascent = l.descent = leading / 2;
                const double wide = std::max(1.0, leading); // un interlignage nul garde une colonne à dessiner
                if (i < para.size() && para[i] == kForcedBreak) {
                    ++i;
                    newColumn = true; // une colonne de plus, même vide
                }
                const bool last = i >= para.size() && !newColumn;
                // Le texte va jusqu'à la dernière lettre : les espaces de fin dépassent, et hors d'un cadre les liants invisibles
                // qui les suivent (PhotoCraft #12326)
                size_t cells = info->glyphs.size();
                for (size_t g = cells; g > firstCell; --g) {
                    const QChar c = para[info->glyphs[g - 1].start - offset];
                    if (c.isSpace()) cells = g - 1;
                    else if (t.box || !invisibleJoiner(c)) break;
                }
                const double extent = (cells > firstCell ? info->glyphs[cells - 1].cell.bottom() : t.box ? lead : y) + hyphenLength;
                using A = img::TextContent::Align;
                using J = img::TextContent::Justify;
                const A align = !justified ? ps.align : last && ps.justify == J::LastCenter ? A::Center : last && ps.justify == J::LastRight ? A::Right : A::Left;
                double hangTop = 0, hangBottom = 0;
                size_t heldTop = info->glyphs.size(), heldBottom = heldTop;
                if (hangs && cells > firstCell) {
                    const int trailing = hyphen ? -1 : lastSeen(para, from, l.end - offset);
                    const auto caret = [&](int at) { return l.carets[static_cast<size_t>(at - from)]; };
                    if (headMark >= from && headMark < l.end - offset) hangTop = hangShare(para, headMark) * (caret(headMark + 1) - caret(headMark));
                    if (trailing >= from) hangBottom = hangShare(para, trailing) * std::max(0.0, extent - caret(trailing));
                    if (headMark == trailing) { // seul, il sort du bord où la colonne est posée
                        if (align != A::Left) hangTop = 0;
                        if (align != A::Right) hangBottom = 0;
                    }
                    for (size_t g = firstCell; g < cells; ++g) {
                        if (hangTop > 0 && info->glyphs[g].start == offset + headMark) heldTop = g;
                        if (hangBottom > 0 && info->glyphs[g].start == offset + trailing) heldBottom = g;
                    }
                }
                room = edge + hangTop + hangBottom;
                // Colonne justifiée : les espaces entre les mots, celles d'après la dernière tabulation s'il y en a (PhotoCraft
                // #27105) ; la dernière, justifiée elle aussi, n'étire que ce champ, comme stretchLine
                if (const double slack = room - extent; justified && slack > 0 && cells > firstCell && (!last || ps.justify == img::TextContent::Justify::All)) {
                    const auto space = [&](size_t g) {
                        const QChar c = para[info->glyphs[g].start - offset];
                        return c == QLatin1Char(' ') || (last && c == QChar::Nbsp);
                    };
                    size_t inked = firstCell, spaces = 0;
                    while (inked < cells && para[info->glyphs[inked].start - offset].isSpace()) ++inked;
                    size_t field = cells;
                    while (field > inked && para[info->glyphs[field - 1].start - offset] != QLatin1Char('\t')) --field;
                    if (last) inked = field = field > inked ? field : firstCell;
                    else
                        while (para[info->glyphs[field].start - offset].isSpace()) ++field;
                    for (size_t g = field; g < cells; ++g) spaces += space(g);
                    if (spaces) inked = field;
                    else
                        for (size_t g = inked; g < field; ++g) spaces += space(g);
                    const bool letters = last && !spaces;
                    if (letters && heldTop >= inked && heldTop < cells) inked = heldTop + 1; // les signes sortis restent contre leur lettre
                    const size_t spread = letters && heldBottom < cells ? heldBottom : cells;
                    const double step = letters ? (spread > inked + 1 ? slack / static_cast<double>(spread - inked - 1) : 0) : spaces ? slack / static_cast<double>(spaces) : 0;
                    double grown = 0;
                    for (size_t g = firstCell; g < info->glyphs.size(); ++g) {
                        auto& glyph = info->glyphs[g];
                        const double by = letters && px && g + 1 < spread ? std::min(slack, std::round(grown / px) * px) : grown;
                        glyph.cell.translate(0, by);
                        for (int k = 0; k < glyph.length; ++k) l.carets[static_cast<size_t>(glyph.start + k - l.start)] += by;
                        if (g + 1 < spread && g >= inked && (letters || space(g))) grown += step;
                    }
                    l.carets.back() += grown;
                }
                // Alignement le long de la colonne : haut, centre, bas. La première colonne d'un paragraphe descend du retrait
                // de première ligne : tout en haut, la moitié au centre (PhotoCraft #11111)
                const double top = slot.x + (t.box || align == A::Left ? ps.indentLeft + first : align == A::Center ? first / 2 : 0);
                const double left = (t.box ? room : slot.width) - extent, along = top - hangTop + (align == A::Left ? 0 : align == A::Center ? left / 2 : left);
                for (double& c : l.carets) c += along;
                for (size_t g = firstCell; g < info->glyphs.size(); ++g) {
                    QRectF& cell = info->glyphs[g].cell;
                    cell = QRectF(l.base - wide / 2 + info->spanAt(info->glyphs[g].start).shift, cell.y() + along, wide, cell.height());
                    bounds = bounds.united(cell);
                }
                l.origin = along + lead;
                if (l.start == offset && marker.layout) {
                    l.marker = marker.layout;
                    l.markerAt = QPointF(column, along);
                }
                if (hyphen) {
                    l.hyphen = std::move(hyphen);
                    l.hyphenAt = QPointF(column + hyphenAxis, std::min(l.carets.back(), top + edge - hyphenLength)); // sous la lettre, dans le cadre
                }
                if (l.start == l.end)
                    bounds = bounds.united(QRectF(column - wide / 2, l.origin, wide, QFontMetricsF(info->spanAt(std::max(0, l.start - 1)).font, device72()).height()));
                info->lines.push_back(std::move(l));
            } while (i < para.size() || newColumn);
            column -= ps.spaceAfter; // espace après
            offset += static_cast<int>(para.size()) + 1;
        }
    }
    // Lignes qui tiennent dans le cadre
    info->shownLines = static_cast<int>(info->lines.size());
    if (t.box) {
        QRectF shown;
        int n = 0;
        for (const auto& l : info->lines) {
            // Une ligne reste tant que sa ligne de base est dans le cadre ; ses jambages peuvent en sortir (PhotoCraft)
            // La première aussi : un cadre trop petit pour elle ne montre rien
            if (t.vertical ? l.base - l.ascent < -0.5 : l.base + shift > t.boxH + 0.5) break;
            ++n;
        }
        // La plus éloignée n'est pas toujours la dernière : un espace négatif entre paragraphes ramène les suivantes
        for (const auto& l : info->lines) info->needed = std::max(info->needed, t.vertical ? t.boxW - l.base + l.ascent : l.base + shift);
        if (area) n = static_cast<int>(areaShown.value_or(info->lines.size()));
        info->shownLines = n;
        // L'encre visible : celle des lignes affichées
        if (!t.vertical) {
            for (int i = 0; i < n; ++i) {
                const auto& l = info->lines[static_cast<size_t>(i)];
                shown = shown.united(QRectF(-l.hangLeft, l.base - l.ascent, std::max(t.boxW, 1.0) + l.hangLeft + l.hangRight, l.ascent + l.descent));
            }
            bounds = shown;
        }
    }
    for (int i = 0; i < info->shownLines; ++i)
        info->lines[static_cast<size_t>(i)].forEachExtra([&](const TextLayoutInfo& extra, QPointF at) { bounds = bounds.united(extra.bounds.translated(at)); });
    info->bounds = bounds;
    if (frame) {
        double start = 1e300;
        for (const auto& l : info->lines) {
            for (double c : l.carets) start = std::min(start, c);
            if (l.marker) start = std::min(start, t.vertical ? l.markerAt.y() : l.markerAt.x());
        }
        const auto left = [&](size_t from, size_t to) {
            double x = 1e300;
            for (size_t i = from; i < to; ++i) {
                const auto& l = info->lines[i];
                for (double c : l.carets) x = std::min(x, c);
                if (l.marker) x = std::min(x, l.markerAt.x());
            }
            return x;
        };
        frame->setLayout(start, t.vertical);
        if (const size_t n = info->lines.size(); t.shape->lowerHalf && !t.vertical && n > 1) {
            frame->setLowerHalf(info->lines[0].base, info->lines[1].base, left(1, n));
            if (frame->onLowerHalf(info->lines[1].base)) frame->setLayout(left(0, 1), false); // la première ligne a l'autre moitié pour elle
        }
        info->onPath = frame;
        info->bounds = {};
        for (const auto& l : info->lines) {
            const auto [lo, hi] = std::minmax_element(l.carets.begin(), l.carets.end());
            const QRectF line = t.vertical ? QRectF(l.base - l.ascent, *lo, l.ascent + l.descent, *hi - *lo) : QRectF(*lo, l.base - l.ascent, *hi - *lo, l.ascent + l.descent);
            info->bounds = info->bounds.united(info->placed(line, l.base).boundingRect());
            if (!l.marker) continue;
            l.marker->onPath = frame;
            l.marker->at = l.markerAt;
            info->bounds = info->bounds.united(info->placed(l.marker->bounds.translated(l.markerAt), l.base).boundingRect());
        }
    }
    return info;
}

QPointF TextLayoutInfo::placed(QPointF flat, double base) const
{
    if (!onPath) return flat;
    const img::PathPoint p = onPath->map(flat.x(), flat.y(), base);
    return {p.x, p.y};
}

std::optional<QTransform> TextLayoutInfo::glyphPlace(double along, double base) const
{
    if (!onPath) return QTransform();
    const auto m = onPath->place(along + (vertical ? at.y() : at.x()), base + at.y());
    if (!m) return std::nullopt;
    return QTransform::fromTranslate(at.x(), at.y()) * QTransform((*m)[0], (*m)[1], (*m)[2], (*m)[3], (*m)[4], (*m)[5]);
}

QPolygonF TextLayoutInfo::placed(const QRectF& flat, double base) const
{
    if (!onPath) return QPolygonF({flat.topLeft(), flat.topRight(), flat.bottomRight(), flat.bottomLeft()});
    const QRectF r = flat.translated(at);
    base += at.y();
    const auto [from, to] = onPath->shown(base);
    const double a = std::max(from, vertical ? r.top() : r.left()), b = std::min(to, vertical ? r.bottom() : r.right());
    if (b <= a) return {};
    const int n = std::clamp(static_cast<int>(std::ceil((b - a) / 2)), 1, 4096);
    QPolygonF near, far;
    for (int i = 0; i <= n; ++i) {
        const double c = a + (b - a) * i / n;
        near << placed(vertical ? QPointF(r.left(), c) : QPointF(c, r.top()), base);
        far.prepend(placed(vertical ? QPointF(r.right(), c) : QPointF(c, r.bottom()), base));
    }
    return near + far;
}

double TextLayoutInfo::textEnd() const
{
    double end = -1e300;
    for (const auto& l : lines)
        for (double c : l.carets) end = std::max(end, c);
    return end;
}

QLineF caretLine(const TextLayoutInfo& info, int index)
{
    if (info.lines.empty()) return {};
    // La dernière ligne qui contient l'indice (fin de ligne : la ligne elle-même)
    const TextLayoutInfo::Line* best = &info.lines.front();
    for (const auto& l : info.lines)
        if (index >= l.start && index <= l.end) {
            best = &l;
            if (index < l.end) break;
        }
    const int k = std::clamp(index - best->start, 0, static_cast<int>(best->carets.size()) - 1);
    const double c = best->carets[static_cast<size_t>(k)];
    const double shift = info.shiftOver(index, index); // celui du caractère d'avant
    if (info.vertical) return {info.placed(QPointF(best->base - best->ascent + shift, c), best->base), info.placed(QPointF(best->base + best->descent + shift, c), best->base)};
    return {info.placed(QPointF(c, best->base - best->ascent - shift), best->base), info.placed(QPointF(c, best->base + best->descent - shift), best->base)};
}

std::vector<img::SvgTextLine> textLines(const img::TextContent& t)
{
    const std::unique_ptr<TextLayoutInfo> info = layoutText(t);
    std::vector<img::SvgTextLine> out;
    for (int i = 0; i < std::min(info->shownLines, static_cast<int>(info->lines.size())); ++i) {
        const TextLayoutInfo::Line& l = info->lines[static_cast<size_t>(i)];
        const double origin = !l.marker ? l.origin : std::min(l.origin, info->vertical ? l.markerAt.y() : l.markerAt.x());
        const auto [x, y] = info->vertical ? t.map(l.base, origin) : t.map(origin, l.base);
        QString text = info->text.mid(l.start, l.end - l.start);
        if (l.marker) text.prepend(l.marker->text + QChar(0x2007));
        if (l.hyphen) text += l.hyphen->text;
        out.push_back({exportedText(text).toStdString(), x, y});
    }
    return out;
}

int hitText(const TextLayoutInfo& info, QPointF p)
{
    if (info.lines.empty()) return 0;
    const auto nearestCaret = [](const TextLayoutInfo::Line& l, double along) {
        int k = 0;
        double kd = 1e300;
        for (size_t i = 0; i < l.carets.size(); ++i)
            if (const double d = std::abs(l.carets[i] - along); d < kd) {
                kd = d;
                k = static_cast<int>(i);
            }
        return l.start + k;
    };
    if (info.onPath) {
        std::vector<img::PathFrame::Line> lines;
        for (const auto& l : info.lines) {
            const auto [lo, hi] = std::minmax_element(l.carets.begin(), l.carets.end());
            lines.push_back({l.base, lo == l.carets.end() ? 0 : *lo, lo == l.carets.end() ? 0 : *hi, l.ascent, l.descent});
        }
        if (const auto hit = info.onPath->hitLine({p.x(), p.y()}, lines)) return nearestCaret(info.lines[hit->first], hit->second);
        const img::PathPoint q = info.onPath->unmap({p.x(), p.y()}, info.textEnd());
        p = {q.x, q.y};
    }
    // La ligne la plus proche (dans une forme découpée, plusieurs partagent une rangée), puis le point d'insertion le plus proche
    const double along = info.vertical ? p.y() : p.x();
    const TextLayoutInfo::Line* best = nullptr;
    double bestD = 1e300, bestSide = 1e300;
    for (const auto& l : info.lines) {
        double d = info.vertical ? std::abs(p.x() - l.base) : std::abs(p.y() - (l.base - (l.ascent - l.descent) / 2));
        if (info.fitted) {
            // Une grande ligne descend dans la petite d'en dessous : là où les deux sont, la plus proche pour sa hauteur
            const double height = std::max(1e-3, l.ascent + l.descent);
            d = 1000 * std::max(0.0, d - height / 2) + d / height;
        }
        const auto [lo, hi] = std::minmax_element(l.carets.begin(), l.carets.end());
        const double side = lo == l.carets.end() ? 0 : std::max({0.0, *lo - along, along - *hi});
        if (d < bestD - 1e-6 || (best && l.base == best->base && d < bestD + 1e-6 && side < bestSide)) {
            bestD = d;
            bestSide = side;
            best = &l;
        }
    }
    return nearestCaret(*best, along);
}

namespace {

// Chaque rectangle avec la ligne de base de sa ligne
void forEachRangeRect(const TextLayoutInfo& info, int from, int to, const std::function<void(const QRectF&, double)>& fn)
{
    if (from > to) std::swap(from, to);
    for (int n = 0; n < info.shownLines; ++n) { // les lignes masquées d'un cadre trop petit : rien
        const auto& l = info.lines[static_cast<size_t>(n)];
        const int a = std::max(from, l.start), b = std::min(to, l.end);
        if (a >= b) continue;
        const double c0 = l.carets[static_cast<size_t>(a - l.start)], c1 = l.carets[static_cast<size_t>(b - l.start)];
        const double shift = info.shiftOver(a, b);
        if (info.vertical) fn(QRectF(QPointF(l.base - l.ascent + shift, std::min(c0, c1)), QPointF(l.base + l.descent + shift, std::max(c0, c1))), l.base);
        else fn(QRectF(QPointF(std::min(c0, c1), l.base - l.ascent - shift), QPointF(std::max(c0, c1), l.base + l.descent - shift)), l.base);
    }
}

} // namespace

std::vector<QRectF> textRangeRects(const TextLayoutInfo& info, int from, int to)
{
    std::vector<QRectF> out;
    forEachRangeRect(info, from, to, [&](const QRectF& r, double) { out.push_back(r); });
    return out;
}

std::vector<QPolygonF> textRangeShapes(const TextLayoutInfo& info, int from, int to, const std::optional<img::Warp>& warp)
{
    std::vector<QPolygonF> out;
    forEachRangeRect(info, from, to, [&](const QRectF& r, double base) {
        if (warp) { // des morceaux de 4 px, comme PhotoCraft
            QPolygonF q;
            const auto side = [&](QPointF a, QPointF b) {
                const int n = static_cast<int>(std::clamp(std::ceil(QLineF(a, b).length() / 4), 1.0, 512.0));
                for (int i = 0; i < n; ++i) {
                    const QPointF p = a + (b - a) * i / n;
                    q << bentPoint(*warp, p);
                }
            };
            side(r.topLeft(), r.topRight());
            side(r.topRight(), r.bottomRight());
            side(r.bottomRight(), r.bottomLeft());
            side(r.bottomLeft(), r.topLeft());
            out.push_back(std::move(q));
            return;
        }
        if (QPolygonF q = info.placed(r, base); !q.isEmpty()) out.push_back(std::move(q));
    });
    return out;
}

namespace {

// Faux italique : les caractères penchés de 12° autour de leur ligne de base (PhotoCraft). L'oblique de Qt prendrait
// l'italique de la famille quand elle en a un
// Place d'un caractère vertical : centré dans sa case, ou couché (tourné d'un quart de tour vers la droite) le long de
// la colonne, centré sur son axe
QTransform verticalPlacement(const TextLayoutInfo::Glyph& g, const QFontMetricsF& fm, const QString& ch)
{
    const double advance = fm.horizontalAdvance(ch);
    if (!g.turned) return QTransform::fromTranslate(g.cell.center().x() - advance / 2, g.cell.top() + g.shift + fm.ascent());
    QTransform t;
    t.translate(g.cell.center().x(), g.cell.center().y() + g.shift);
    t.rotate(90);
    t.translate(-advance / 2, (fm.ascent() - fm.descent()) / 2);
    return t;
}

QTransform slantOf(const img::CharStyle& t) { return t.has(img::TextContent::FauxItalic) ? QTransform(1, 0, -std::tan(12 * M_PI / 180), 1, 0, 0) : QTransform(); }

// Police d'emoji en images (sans contours). Lui demander un contour laisse un glyphe vide dans le cache de Qt, qui ne
// dessine alors plus l'emoji : on le sait d'avance, par ses tables
bool bitmapFont(const QRawFont& font)
{
    thread_local QHash<QString, bool> known;
    const QString key = font.familyName();
    const auto it = known.constFind(key);
    if (it != known.constEnd()) return *it;
    return known[key] = !font.fontTable("CBLC").isEmpty() || !font.fontTable("sbix").isEmpty();
}

// Glyphes des lignes visibles d'un texte horizontal : police, numéro, position (décalage de la plage compris),
// caractère, style et largeur du dessin
void forEachRunGlyph(const TextLayoutInfo& info, const std::function<void(const QRawFont&, quint32, QPointF, const QString&, const Span&, double)>& fn)
{
    const double lastBase = info.shownLines > 0 ? info.lines[static_cast<size_t>(info.shownLines - 1)].base : -1e300;
    for (size_t n = 0; n < info.layouts.size(); ++n) {
        const auto& layout = info.layouts[n];
        const int offset = info.layoutStarts[n];
        const bool widened = std::ranges::any_of(info.lines, [&](const TextLayoutInfo::Line& l) { return l.layout == layout.get() && l.widen != 1; });
        const auto widthAt = [&](int i) {
            if (widened)
                for (const auto& l : info.lines)
                    if (l.layout == layout.get() && i >= l.start && i < l.end) return l.widen;
            return 1.;
        };
        for (const QGlyphRun& raw : widened ? lineRunsOf(*layout) : runsOf(*layout)) {
            const double widen = widthAt(offset + static_cast<int>(raw.stringIndexes().value(0)));
            const auto run = positionedRun(info, raw, offset, widen);
            const QRawFont font = run.rawFont();
            const QList<quint32> glyphs = run.glyphIndexes();
            const QList<QPointF> positions = run.positions();
            const QList<qsizetype> indexes = run.stringIndexes();
            for (qsizetype g = 0; g < glyphs.size(); ++g) {
                if (positions[g].y() > lastBase + 0.5) continue;
                const int i = g < indexes.size() ? static_cast<int>(indexes[g]) : 0;
                const Span& span = info.spanAt(offset + i);
                if (!vanished(span.style))
                    fn(font, glyphs[g], positions[g] - QPointF(0, span.shift), layout->text().mid(i, nextCharacter(layout->text(), i) - i), span, widen);
            }
        }
    }
}

QTransform widened(double by) { return by == 1 ? QTransform() : QTransform::fromScale(by, 1); }


// Contours des caractères des lignes visibles, dans l'espace du texte (un tracé par caractère)
void forEachLetter(const TextLayoutInfo& info, const std::function<void(const QPainterPath&, const Span&)>& fn)
{
    for (int n = 0; n < info.shownLines; ++n) {
        const auto& l = info.lines[static_cast<size_t>(n)];
        l.forEachExtra([&](const TextLayoutInfo& extra, QPointF at) {
            forEachLetter(extra, [&](const QPainterPath& p, const Span& s) { fn(info.onPath ? p : p.translated(at), s); });
        });
    }
    GlyphOutlines outlines;
    if (!info.vertical) {
        forEachRunGlyph(info, [&](const QRawFont& font, quint32 glyph, QPointF at, const QString&, const Span& span, double widen) {
            const QPainterPath p = bitmapFont(font) ? QPainterPath() : outlines.path(font, glyph);
            if (p.isEmpty()) return;
            if (const auto place = info.glyphPlace(at.x() + widen * glyphAdvance(font, glyph) / 2, at.y() + span.shift)) fn((widened(widen) * slantOf(span.style) * QTransform::fromTranslate(at.x(), at.y()) * *place).map(p), span);
        });
        return;
    }
    for (const auto& g : info.shownGlyphs()) {
        const Span& s = info.spanAt(g.start);
        if (vanished(s.style)) continue;
        const QFontMetricsF fm(s.font, device72());
        const QString ch = info.text.mid(g.start, g.length);
        // À la résolution de Qt, sans surface, et en grand pour des positions exactes ; chaque contour vient d'une police neuve
        QFont large = layoutFont(undecorated(s.font));
        const double k = std::max(1.0, 2048 / std::max(1.0, large.pointSizeF()));
        large.setPointSizeF(large.pointSizeF() * k);
        QTextLayout one(ch, large);
        one.beginLayout();
        const QTextLine line = one.createLine();
        one.endLayout();
        if (!line.isValid()) continue;
        QPainterPath p;
        for (const QGlyphRun& raw : runsOf(one)) {
            const QGlyphRun run = localRun(info, raw, g.start);
            const QRawFont font = run.rawFont();
            if (bitmapFont(font)) continue;
            const QList<quint32> glyphs = run.glyphIndexes();
            const QList<QPointF> positions = run.positions();
            for (qsizetype i = 0; i < glyphs.size(); ++i) {
                const QPainterPath outline = outlines.path(font, glyphs[i]);
                p.setFillRule(outline.fillRule());
                p.addPath(outline.translated(positions[i] - QPointF(0, line.ascent())));
            }
        }
        p = QTransform::fromScale(1 / k, 1 / k).map(p);
        if (p.isEmpty()) continue;
        if (const auto place = info.glyphPlace(g.cell.center().y(), 0)) fn((slantOf(s.style) * verticalPlacement(g, fm, ch) * *place).map(p), s);
    }
}

// Soulignés et barrés des lignes visibles, dans l'espace du texte : un tracé fermé par trait (PhotoCraft #27914).
// En vertical, le soulignement longe la colonne à sa droite et le barré suit son axe. markers : ceux des marqueurs aussi
void forEachDecoration(const TextLayoutInfo& info, const std::function<void(const QPainterPath&, const Span&)>& fn, bool markers = true)
{
    for (int n = 0; n < info.shownLines; ++n) {
        const auto& l = info.lines[static_cast<size_t>(n)];
        if (markers)
            l.forEachExtra([&](const TextLayoutInfo& extra, QPointF at) {
                forEachDecoration(extra, [&](const QPainterPath& p, const Span& s) { fn(info.onPath ? p : p.translated(at), s); });
            });
        for (const Span& s : info.spans) {
            const int a = std::max(l.start, s.start), b = std::min(l.end, s.end);
            if (a >= b || vanished(s.style)) continue;
            const QFontMetricsF fm(s.font, device72());
            const double from = l.carets[static_cast<size_t>(a - l.start)], to = l.carets[static_cast<size_t>(b - l.start)];
            const auto band = [&](const QRectF& r) {
                QPainterPath p;
                p.setFillRule(Qt::WindingFill);
                if (info.onPath) {
                    p.addPolygon(info.placed(r.normalized(), l.base));
                    p.closeSubpath();
                } else {
                    p.addRect(r.normalized());
                }
                if (!p.boundingRect().isEmpty()) fn(p, s);
            };
            const bool under = s.style.has(img::TextContent::Underline), strike = s.style.has(img::TextContent::Strikethrough);
            if (info.vertical) {
                const double w = std::max(1.0, fm.lineWidth());
                if (under) band({l.base + s.style.size / 2, from, w, to - from});
                if (strike) band({l.base - w / 2, from, w, to - from});
            } else {
                const double w = std::max(0.5, fm.lineWidth()), base = l.base - s.shift;
                // Là où Qt les peint dans un texte à plat : centrés, le soulignement calé sur un pixel et tenu dans la descente
                const double offset = fm.underlinePos(), snapped = std::ceil(offset) + 0.5;
                const double line = offset <= fm.descent() ? std::min(snapped, fm.descent() - 0.5) : snapped;
                if (under) band({from, base + line - w / 2, to - from, w});
                if (strike) band({from, base - fm.ascent() / 3 - w / 2, to - from, w});
            }
        }
    }
}

// Les caractères, puis tous les traits : le creux d'une lettre ne coupe ainsi aucun trait
void forEachGlyph(const TextLayoutInfo& info, const std::function<void(const QPainterPath&, const Span&)>& fn)
{
    forEachLetter(info, fn);
    forEachDecoration(info, fn);
}

// Case d'un glyphe sans contour (Qt ne sait pas toujours donner le cadre d'un glyphe en image)
QRectF glyphCell(const QRawFont& font, quint32 glyph)
{
    return QRectF(0, -font.ascent(), glyphAdvance(font, glyph), font.ascent() + font.descent());
}

// Emoji d'un texte déformé ou posé sur un tracé : des images sans contour, placées par l'image de trois de leurs coins
// (PhotoCraft)
void paintWarpedEmoji(QPainter& painter, const TextLayoutInfo& info, const std::optional<img::Warp>& warp)
{
    if (info.vertical) return;
    forEachRunGlyph(info, [&](const QRawFont& font, quint32 glyph, QPointF at, const QString& ch, const Span& span, double widen) {
        if (!bitmapFont(font)) return;
        const QRectF b = glyphCell(font, glyph);
        if (b.isEmpty()) return;
        const auto on = info.glyphPlace(at.x() + widen * b.width() / 2, at.y() + span.shift);
        if (!on) return;
        const QTransform place = widened(widen) * slantOf(span.style) * QTransform::fromTranslate(at.x(), at.y()) * *on;
        const auto corner = [&](QPointF p) {
            const QPointF q = place.map(p);
            if (!warp) return q;
            return bentPoint(*warp, q);
        };
        const QPointF o = corner(b.topLeft()), u = (corner(b.topRight()) - o) / b.width(), v = (corner(b.bottomLeft()) - o) / b.height();
        painter.save();
        painter.setFont(span.font);
        painter.setRenderHint(QPainter::TextAntialiasing); // sans lissage, Qt ne dessine pas les glyphes en image
        painter.setTransform(QTransform::fromTranslate(-b.left(), -b.top()) * QTransform(u.x(), u.y(), v.x(), v.y(), o.x(), o.y()), true);
        painter.drawText(QPointF(0, 0), ch);
        painter.restore();
    });
}

// Un Cylindre plus petit que ses lettres les courbe quand même en douceur (PhotoCraft #28577)
double cylinderStep(const img::Warp& w)
{
    return std::max(0.5, std::min(w.bounds[2] - w.bounds[0], w.bounds[3] - w.bounds[1]) / 32);
}

// Un contour passé par la déformation : aplati, ses segments recoupés (step au plus) pour que les droites se courbent
QPainterPath warpPath(const QPainterPath& path, const img::Warp& w, double step)
{
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    const auto map = [&w](QPointF p) { return bentPoint(w, p); };
    for (const QPolygonF& poly : path.toSubpathPolygons()) {
        if (poly.size() < 2) continue;
        QPolygonF q;
        q.reserve(poly.size() * 2);
        q << map(poly[0]);
        for (qsizetype i = 1; i < poly.size(); ++i) {
            const QPointF a = poly[i - 1], b = poly[i];
            const int n = std::clamp(static_cast<int>(std::ceil(QLineF(a, b).length() / step)), 1, 1000);
            for (int k = 1; k <= n; ++k) q << map(a + (b - a) * (double(k) / n));
        }
        out.addPolygon(q);
        out.closeSubpath();
    }
    return out;
}

QColor colorOf(const img::CharStyle& s)
{
    const auto v = [&](size_t i) { return std::clamp(s.color[i], 0.f, 1.f); };
    return QColor::fromRgbF(v(0), v(1), v(2));
}

// Contours d'un texte déformé ou posé sur un tracé, par plage, une lettre chacun : sa couleur et son faux gras
struct Outlines {
    std::map<const Span*, std::vector<QPainterPath>> letters;
    QRectF extent; // avec la place des emoji et le trait du faux gras
};

Outlines outlinesOf(const TextLayoutInfo& info, const std::optional<img::Warp>& warp)
{
    Outlines out;
    double step = 1e300, bold = 0;
    for (const Span& s : info.spans) step = std::min(step, std::max(0.25, s.style.size * 0.04));
    std::vector<QPainterPath*> bent;
    forEachGlyph(info, [&](const QPainterPath& g, const Span& s) { out.letters[&s].push_back(g); });
    if (warp) {
        if (warp->style == img::WarpStyle::Cylinder) step = std::min(step, cylinderStep(*warp));
        for (auto& [s, letters] : out.letters)
            for (QPainterPath& g : letters) bent.push_back(&g);
        img::parallelFor(bent.size(), [&](size_t i) { *bent[i] = warpPath(*bent[i], *warp, step); });
    }
    for (const auto& [s, letters] : out.letters) {
        for (const QPainterPath& g : letters) out.extent |= g.boundingRect();
        if (s->style.has(img::TextContent::FauxBold)) bold = std::max(bold, fauxBoldWidth(s->font));
    }
    if (!info.vertical)
        forEachRunGlyph(info, [&](const QRawFont& font, quint32 glyph, QPointF at, const QString&, const Span& span, double widen) {
            if (!bitmapFont(font)) return;
            QRectF cell = glyphCell(font, glyph);
            cell.setWidth(cell.width() * widen);
            const auto on = info.glyphPlace(at.x() + cell.width() / 2, at.y() + span.shift);
            if (!on) return;
            QPainterPath box;
            box.addRect(cell.translated(at));
            out.extent |= (warp ? warpPath(box, *warp, step) : on->map(box)).boundingRect();
        });
    out.extent.adjust(-bold, -bold, bold, bold);
    return out;
}

void fillOutlines(QPainter& painter, const TextLayoutInfo& info, const Outlines& outlines, const std::optional<img::Warp>& warp, const QColor* color)
{
    for (const auto& [s, letters] : outlines.letters) {
        QPainterPath all;
        all.setFillRule(Qt::WindingFill);
        for (const QPainterPath& g : letters) all.addPath(g);
        const QColor c = color ? *color : colorOf(s->style);
        painter.fillPath(all, c);
        if (s->style.has(img::TextContent::FauxBold)) painter.strokePath(all, QPen(c, fauxBoldWidth(s->font), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    }
    paintWarpedEmoji(painter, info, warp);
}

} // namespace

std::vector<TextGlyph> textGlyphs(const TextLayoutInfo& info)
{
    std::vector<TextGlyph> out;
    forEachGlyph(info, [&out](const QPainterPath& p, const Span& s) {
        const auto* inks = s.style.exactInks();
        out.push_back({p, s.style.color, inks ? std::optional(*inks) : std::nullopt});
    });
    return out;
}

void paintText(QPainter& painter, const img::TextContent& t, const TextLayoutInfo& info, const QColor* color)
{
    if (info.onPath) {
        painter.setRenderHint(QPainter::Antialiasing, t.antialias != img::TextContent::AntiAlias::None);
        return fillOutlines(painter, info, outlinesOf(info, std::nullopt), std::nullopt, color);
    }
    if (color) { // une seule couleur pour tout le texte
        img::TextContent one = t;
        one.restyle([color](img::CharStyle& s) { s.color = {static_cast<float>(color->redF()), static_cast<float>(color->greenF()), static_cast<float>(color->blueF())}; });
        return paintText(painter, one, *layoutText(one));
    }
    if (vanished(info)) return;
    for (int n = 0; n < info.shownLines; ++n) {
        const auto& l = info.lines[static_cast<size_t>(n)];
        l.forEachExtra([&](const TextLayoutInfo& extra, QPointF at) {
            painter.save();
            painter.translate(at);
            paintText(painter, t, extra);
            painter.restore();
        });
    }
    painter.setRenderHint(QPainter::TextAntialiasing, t.antialias != img::TextContent::AntiAlias::None);
    painter.setRenderHint(QPainter::Antialiasing, t.antialias != img::TextContent::AntiAlias::None);
    if (!info.vertical) {
        // Seules les lignes qui tiennent dans le cadre ; Qt dessine les formats de layoutText()
        for (int n = 0; n < info.shownLines; ++n) {
            const auto& l = info.lines[static_cast<size_t>(n)];
            if (!l.layout) continue;
            const QTextLine line = l.layout->lineAt(l.qtLine);
            std::vector<const Span*> parts;
            for (const Span& s : info.spans)
                if (s.start < std::max(l.end, l.start + 1) && s.end > l.start) parts.push_back(&s);
            const auto lean = [&l](const Span& s) {
                const double base = l.base - s.shift;
                return QTransform::fromTranslate(0, -base) * slantOf(s.style) * QTransform::fromTranslate(0, base);
            };
            // Les formats portent aussi la couleur ; une ligne penchée l'est en entier
            const int from = l.start - line.textStart(), to = from + static_cast<int>(l.layout->text().size());
            bool whole = true;
            const Span* before = nullptr;
            for (const Span& s : info.spans) {
                if (s.start >= to || s.end <= from) continue;
                whole = whole && !vanished(s.style) && (!before || (lean(*before) == lean(s) && (before->style.color == s.style.color || !sameFormat(*before, s))));
                before = &s;
            }
            if (whole && info.glyphOffsets.empty() && info.localForms.empty()) {
                painter.save();
                painter.setTransform(lean(info.spanAt(from)), true);
                line.draw(&painter, QPointF(0, 0));
                painter.restore();
                continue;
            }
            // Sinon plage par plage : Qt ne dessine que des lignes entières. Une ligature à cheval sur deux plages garde le
            // style de sa première lettre (PhotoCraft) au lieu d'être dessinée dans chacune
            const auto starts = clusterStarts(line, l.layout->text().size());
            const auto entire = [&](int i) {
                while (i < l.end && !starts[static_cast<size_t>(i - l.start + line.textStart())]) ++i;
                return i;
            };
            for (const Span* s : parts) {
                if (vanished(s->style)) continue;
                const int from = entire(std::max(l.start, s->start)), to = entire(std::min(l.end, s->end));
                if (from >= to) continue;
                painter.save();
                painter.setTransform(lean(*s), true);
                painter.setPen(colorOf(s->style));
                painter.setFont(s->font);
                for (const QGlyphRun& raw : runsOf(line, from - l.start + line.textStart(), to - from)) {
                    auto run = positionedRun(info, raw, l.start - line.textStart(), l.widen);
                    const QPointF at(0, -s->shift);
                    const QTransform widthBefore = painter.transform();
                    if (l.widen != 1) { // le dessin s'élargit, chacun à sa place
                        painter.scale(l.widen, 1);
                        auto positions = run.positions();
                        for (QPointF& p : positions) p.rx() /= l.widen;
                        run.setPositions(positions);
                    }
                    const bool emoji = bitmapFont(run.rawFont()); // drawGlyphRun() ne les dessine pas
                    QPainterPath thick;
                    for (qsizetype g = 0; g < run.glyphIndexes().size(); ++g) {
                        const QPointF place = run.positions()[g] + at;
                        if (emoji) {
                            const int i = static_cast<int>(run.stringIndexes()[g]);
                            painter.setRenderHint(QPainter::TextAntialiasing);
                            painter.drawText(place, l.layout->text().mid(i, nextCharacter(l.layout->text(), i) - i));
                        } else if (s->style.has(img::TextContent::FauxBold)) {
                            thick.addPath(run.rawFont().pathForGlyph(run.glyphIndexes()[g]).translated(place));
                        }
                    }
                    if (!emoji) painter.drawGlyphRun(at, run);
                    if (!thick.isEmpty()) painter.strokePath(thick, QPen(colorOf(s->style), fauxBoldWidth(s->font), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
                    if (l.widen != 1) painter.setTransform(widthBefore);
                }
                painter.restore();
            }
        }
        return;
    }
    // Vertical : chaque caractère centré dans sa case
    for (const auto& g : info.shownGlyphs()) {
        const Span& s = info.spanAt(g.start);
        if (vanished(s.style)) continue;
        const QFontMetricsF fm(s.font, device72());
        const QString ch = info.text.mid(g.start, g.length);
        painter.save();
        painter.setPen(colorOf(s.style));
        const QFont plain = undecorated(s.font); // ses traits longent la colonne, plus bas
        painter.setFont(plain);
        painter.setTransform(verticalPlacement(g, fm, ch), true);
        painter.setTransform(slantOf(s.style), true);
        QPainterPath p;
        if (const auto own = info.localForms.lower_bound({g.start, 0}); own != info.localForms.end() && own->first.first < g.start + g.length) {
            QTextLayout one(ch, plain, painter.device());
            one.beginLayout();
            const QTextLine line = one.createLine();
            one.endLayout();
            for (const QGlyphRun& raw : runsOf(one)) {
                const QGlyphRun run = localRun(info, raw, g.start);
                painter.drawGlyphRun(QPointF(0, -line.ascent()), run);
                for (qsizetype i = 0; i < run.glyphIndexes().size(); ++i) p.addPath(run.rawFont().pathForGlyph(run.glyphIndexes()[i]).translated(run.positions()[i] - QPointF(0, line.ascent())));
            }
        } else {
            painter.drawText(QPointF(0, 0), ch);
            if (s.style.has(img::TextContent::FauxBold)) p.addText(QPointF(0, 0), layoutFont(plain), ch);
        }
        if (s.style.has(img::TextContent::FauxBold)) {
            painter.strokePath(p, QPen(colorOf(s.style), fauxBoldWidth(s.font), Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        }
        painter.restore();
    }
    forEachDecoration(info, [&](const QPainterPath& p, const Span& s) { painter.fillPath(p, colorOf(s.style)); }, false);
}

namespace {

namespace blk = img::block;

// Une espace où une ligne peut se couper ; une insécable reste dans son mot
bool breakingSpace(QChar c) { return c.isSpace() && c != QChar(0xA0) && c != QChar(0x2007) && c != QChar(0x202F); }

// Fin de ligne dans un paragraphe : le retour forcé et ceux d'Unicode
bool hardBreak(QChar c) { return c == kForcedBreak || c == QChar(0x2029) || c == QChar(0x0B) || c == QChar(0x0C) || c == QChar(0x85); }

char32_t codeAt(const QString& s, qsizetype i)
{
    if (i > 0 && s[i].isLowSurrogate() && s[i - 1].isHighSurrogate()) return QChar::surrogateToUcs4(s[i - 1], s[i]);
    return i + 1 < s.size() && s[i].isHighSurrogate() ? QChar::surrogateToUcs4(s[i], s[i + 1]) : s[i].unicode();
}

// Idéogrammes et kanas (sans les petits), et pictogrammes : une ligne se coupe avant et après
bool ideographic(char32_t c)
{
    if ((c >= 0x1F000 && c <= 0x1FAFF && !(c >= 0x1F1E6 && c <= 0x1F1FF) && !(c >= 0x1F3FB && c <= 0x1F3FF)) || (c >= 0x20000 && c <= 0x3FFFD)) return true;
    static const QString small = QStringLiteral("ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶーゝゞヽヾ々〻");
    if (c > 0xFFFF || small.contains(QChar(static_cast<char16_t>(c)))) return false;
    if (!QChar::isLetter(c)) return false;
    const QChar::Script s = QChar::script(c);
    return s == QChar::Script_Han || s == QChar::Script_Hiragana || s == QChar::Script_Katakana || s == QChar::Script_Yi || s == QChar::Script_Bopomofo;
}

// Petits kanas et ponctuations fermantes, après lesquels une ligne se coupe devant une lettre, un chiffre ou une ouverture
bool closesIdeographs(char32_t c)
{
    static const QString marks = QStringLiteral("ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶーゝゞヽヾ々〻、。，．・：；！？」』】〕〉》｝］）}");
    return c <= 0xFFFF && marks.contains(QChar(static_cast<char16_t>(c)));
}

// La place d'un caractère d'une ligne : son bord de gauche (le haut dans une colonne) et son avance
struct Place {
    int start = 0, end = 0; // dans le texte
    double x = 0, advance = 0;
    bool reversed = false;  // de droite à gauche
};

std::vector<Place> placesOf(const TextLayoutInfo& info, const TextLayoutInfo::Line& line)
{
    std::vector<Place> out;
    QTextBoundaryFinder cut(QTextBoundaryFinder::Grapheme, info.text);
    for (int i = line.start; i < line.end;) {
        cut.setPosition(i);
        int next = static_cast<int>(cut.toNextBoundary());
        if (next <= i || next > line.end) next = line.end;
        const double a = line.carets[static_cast<size_t>(i - line.start)];
        double b = line.carets[static_cast<size_t>(next - line.start)];
        if (line.layout && info.glyphOffsets.empty() && !vanished(info)) {
            // Au changement de sens, le point d'insertion suivant est à l'autre bout de la plage
            const QTextLine qt = line.layout->lineAt(line.qtLine);
            b = qt.cursorToX(qt.textStart() + next - 1 - line.start, QTextLine::Trailing);
        }
        out.push_back({i, next, std::min(a, b), std::abs(b - a), b < a});
        i = next;
    }
    return out;
}

// Étendue de chaque glyphe, par la place de son caractère dans le texte (PhotoCraft, glyph_extents)
void forEachExtent(const TextLayoutInfo& info, const std::function<void(int, const blk::Extent&)>& fn)
{
    const auto shifted = [&](blk::Extent e, const Span& s) {
        const double shift = shiftOf(s.style);
        return blk::Extent{std::max(0.0, e.top + shift), info.vertical ? std::max(0.0, e.below - shift) : 0, std::max(0.0, e.bottom - shift), e.height};
    };
    if (info.vertical) {
        for (const auto& g : info.glyphs) {
            const Span& s = info.spanAt(g.start);
            const double em = s.style.size * (scripted(s.style) ? kScriptSize : 1) * (g.turned ? std::max(0.01, s.style.vscale / 100.0) : 1);
            fn(g.start, shifted({em / 2, em / 2, em / 2, em}, s));
        }
        return;
    }
    std::map<const Span*, blk::Extent> faces;
    for (const Span& s : info.spans) {
        const QFontMetricsF fm(s.font, device72());
        // L'échelle verticale étire les lettres, et la place qu'elles prennent
        faces[&s] = {firstAscent(s.style, s.font) * std::max(0.01, s.style.vscale / 100.0), 0, 0, fm.ascent() + fm.descent()};
    }
    for (size_t n = 0; n < info.layouts.size(); ++n) {
        const auto& layout = info.layouts[n];
        const int offset = info.layoutStarts[n];
        for (const QGlyphRun& run : runsOf(*layout)) {
            const QRawFont font = run.rawFont();
            const bool bitmap = bitmapFont(font);
            const QList<quint32> glyphs = run.glyphIndexes();
            const QList<qsizetype> indexes = run.stringIndexes();
            for (qsizetype g = 0; g < std::min(glyphs.size(), indexes.size()); ++g) {
                const int at = offset + static_cast<int>(indexes[g]);
                const Span& s = info.spanAt(at);
                blk::Extent e = faces[&s];
                e.bottom = std::max(0.0, bitmap ? font.descent() : font.boundingRect(glyphs[g]).bottom());
                fn(at, shifted(e, s));
            }
        }
    }
}

// Le cadre que la disposition Bloc remplit, dans l'espace des lignes : la boîte, ou le rectangle autour de la forme ; rien
// pour un autre calque, composé comme un texte ordinaire
std::optional<blk::Frame> blockFrame(const img::TextContent& t)
{
    if (!t.drawsBlock()) return std::nullopt;
    blk::Frame f = t.vertical ? blk::Frame{0, -t.boxW, t.boxH, t.boxW} : blk::Frame{0, 0, t.boxW, t.boxH};
    if (t.inArea()) {
        const auto area = img::AreaShape::make(t.shape->path, t.vertical);
        if (!area) return std::nullopt;
        const auto& b = area->bounds();
        f = {b[0], b[1], b[2] - b[0], b[3] - b[1]};
    }
    for (const double v : {f.x, f.y, f.width, f.height})
        if (!std::isfinite(v)) return std::nullopt;
    f.width = std::max(1.0, f.width);
    f.height = std::max(1.0, f.height);
    return f;
}

// Un texte de point avec les réglages communs à toutes les lignes de t
img::TextContent lineContent(const img::TextContent& t)
{
    img::TextContent r;
    r.antialias = t.antialias;
    r.vertical = t.vertical;
    r.fractionalWidths = t.fractionalWidths;
    r.m = t.m;
    return r;
}

struct BlockText {
    blk::Text text;
    std::unique_ptr<TextLayoutInfo> measured; // le texte sur des lignes sans fin, à ses propres corps
    std::vector<std::string> markers;         // par paragraphe
};

BlockText measureBlock(const img::TextContent& t)
{
    BlockText out;
    img::TextContent plain = lineContent(t);
    plain.text = t.text;
    std::vector<img::CharRun> runs = t.charRuns();
    for (img::CharRun& r : runs)
        r.style.size = std::isfinite(r.style.size) ? std::clamp(r.style.size, static_cast<float>(blk::kMinSize), static_cast<float>(blk::kMaxSize)) : 12.f;
    plain.setCharRuns(std::move(runs));
    std::vector<img::ParaStyle> spacings = t.paraStyles(); // rien d'autre du paragraphe ne vaut ici
    for (img::ParaStyle& p : spacings) p = {.spacing = p.spacing};
    plain.setParaStyles(std::move(spacings));
    out.measured = layoutLines(plain, {});
    const TextLayoutInfo& info = *out.measured;
    const QString& text = info.text; // chiffres tels que dessinés
    const QString typed = QString::fromStdString(t.text);
    out.text.dynamic = t.dynamic->normalized();
    out.text.vertical = t.vertical;
    out.markers = t.listMarkers();

    std::vector<Place> places;
    std::map<int, const TextLayoutInfo::Line*> lines; // par début
    for (const auto& l : info.lines) {
        std::vector<Place> more = placesOf(info, l);
        places.insert(places.end(), more.begin(), more.end());
        lines.emplace(l.start, &l);
    }
    std::map<int, blk::Extent> extents;
    forEachExtent(info, [&](int at, const blk::Extent& e) {
        const auto [it, fresh] = extents.emplace(at, e);
        if (!fresh) it->second = it->second.max(e);
    });
    std::vector<bool> breaks(static_cast<size_t>(text.size()) + 1);
    for (QTextBoundaryFinder f(QTextBoundaryFinder::Line, text); f.position() >= 0 && f.position() < text.size(); f.toNextBoundary())
        if (f.isAtBoundary() && f.boundaryReasons().testFlag(QTextBoundaryFinder::BreakOpportunity)) breaks[static_cast<size_t>(f.position())] = true;
    const auto splits = [&](int at) { // entre deux caractères sans espace
        if (at <= 0 || !breaks[static_cast<size_t>(at)]) return false;
        const char32_t a = codeAt(text, at - 1), b = codeAt(text, at);
        return ideographic(b) || ideographic(a) || closesIdeographs(a);
    };
    size_t next = 0;
    const auto segment = [&](int start, int end, size_t paragraph, bool first) {
        blk::Segment s{start, end, {}, paragraph, first, {}};
        const auto it = lines.upper_bound(start);
        const TextLayoutInfo::Line& l = *(it == lines.begin() ? it : std::prev(it))->second;
        if (t.vertical) {
            const double half = info.spanAt(std::max(0, start == end ? start - 1 : start)).style.size / 2.0;
            s.empty = {half, half, half, 2 * half};
        } else {
            s.empty = {std::max(0.0, l.ascent) * 0.8, 0, 0, std::max(0.0, l.ascent) + std::max(0.0, l.descent)};
        }
        double spaces = 0;
        bool open = false;
        while (next < places.size() && places[next].start < start) ++next;
        for (; next < places.size() && places[next].start < end; ++next) {
            const Place& p = places[next];
            const double advance = std::isfinite(p.advance) ? p.advance : 0;
            if (breakingSpace(text[p.start])) {
                spaces += advance;
                open = false;
                continue;
            }
            blk::Extent e;
            for (auto x = extents.lower_bound(p.start); x != extents.end() && x->first < p.end; ++x) e = e.max(x->second);
            const double size = info.spanAt(p.start).style.size;
            if (open && !splits(p.start)) {
                blk::Word& w = s.words.back();
                w.width += spaces + advance;
                w.extent = w.extent.max(e);
                w.size = std::max(w.size, size);
            } else {
                s.words.push_back({p.start, spaces, advance, e, size});
            }
            spaces = 0;
            open = true;
        }
        out.text.segments.push_back(std::move(s));
    };
    int offset = 0;
    size_t paragraph = 0;
    for (const QString& para : typed.split(QLatin1Char('\n'))) {
        using D = img::ParaStyle::Direction;
        const img::ParaStyle& ps = t.paraAt(paragraph);
        out.text.paragraphs.push_back({ps, ps.direction == D::Rtl || (ps.direction == D::Auto && !t.vertical && startsRightToLeft(para))});
        int start = 0;
        bool first = true;
        for (int i = 0; i <= para.size(); ++i)
            if (i == para.size() || hardBreak(para[i])) {
                segment(offset + start, offset + i, paragraph, first);
                first = false;
                start = i + 1;
            }
        offset += static_cast<int>(para.size()) + 1;
        ++paragraph;
    }
    return out;
}

// Une ligne composée seule, ses caractères à l'échelle scale
struct PlacedRow {
    std::unique_ptr<TextLayoutInfo> info;
    std::vector<Place> places;        // de ses caractères, comme posés
    double scale = 1, x0 = 0, x1 = 0; // étendue le long de la ligne, marqueur compris, sans les espaces du bout
    double width() const { return x1 - x0; }
};

// Pose les caractères de la ligne aux places to : leurs glyphes et les points d'insertion suivent
void movePlaces(PlacedRow& row, std::vector<Place> to)
{
    TextLayoutInfo& info = *row.info;
    TextLayoutInfo::Line& line = info.lines.front();
    if (!info.vertical && info.glyphOffsets.empty()) info.glyphOffsets.resize(static_cast<size_t>(info.text.size()));
    std::vector<double> carets = line.carets;
    std::map<int, std::pair<const Place*, const Place*>> starts;
    for (size_t k = 0; k < to.size(); ++k) {
        const Place &p = row.places[k], &q = to[k];
        for (int i = p.start; i < p.end; ++i) {
            if (!info.vertical) info.glyphOffsets[static_cast<size_t>(i)] += q.x - p.x;
            const double inner = std::abs(line.carets[static_cast<size_t>(i - line.start)] - (p.reversed ? p.x + p.advance : p.x));
            carets[static_cast<size_t>(i - line.start)] = q.reversed ? q.x + q.advance - inner : q.x + inner;
        }
        carets[static_cast<size_t>(p.end - line.start)] = q.reversed ? q.x : q.x + q.advance;
        starts[p.start] = {&p, &q};
    }
    for (auto& g : info.glyphs) {
        const auto it = starts.find(g.start);
        if (it == starts.end()) continue;
        const auto [p, q] = it->second;
        g.cell.translate(0, q->x - p->x);
        if (q->advance != p->advance) g.cell.setHeight(q->advance);
    }
    line.carets = std::move(carets);
    row.places = std::move(to);
}

// Élargit les espaces entre les mots de la ligne et pousse ce qui les suit
void widenSpaces(PlacedRow& row, double spacing)
{
    if (spacing == 1) return;
    const QString& text = row.info->text;
    double first = 1e300, last = -1e300;
    for (const Place& p : row.places)
        if (!text[p.start].isSpace()) {
            first = std::min(first, p.x);
            last = std::max(last, p.x);
        }
    const auto widens = [&](const Place& p) {
        const QChar c = text[p.start];
        return p.end == p.start + 1 && (c == QLatin1Char(' ') || c == QChar(0xA0)) && p.x > first && p.x < last;
    };
    std::vector<std::pair<double, double>> spaces; // milieu de chaque espace, et décalage de ce qui la suit
    for (const Place& p : row.places)
        if (widens(p)) spaces.emplace_back(p.x + p.advance / 2, p.advance * (spacing - 1));
    if (spaces.empty()) return;
    std::ranges::sort(spaces);
    double sum = 0;
    for (auto& s : spaces) s.second = sum += s.second;
    std::vector<Place> to = row.places;
    for (Place& p : to) {
        double by = 0;
        for (const auto& [middle, moved] : spaces) {
            if (middle >= p.x) break;
            by = moved;
        }
        if (widens(p)) p.advance *= spacing;
        p.x += by;
    }
    movePlaces(row, std::move(to));
    row.x1 += sum;
}

// Répartit entre les caractères ce qui manque à la ligne, ou la dépasse
void stretchRow(PlacedRow& row, double width)
{
    const double by = width / row.width();
    if (!std::isfinite(by) || by <= 0 || by == 1) return;
    std::vector<Place> to = row.places;
    for (Place& p : to) {
        p.x = row.x0 + (p.x - row.x0) * by;
        p.advance *= by;
    }
    movePlaces(row, std::move(to));
    row.x1 = row.x0 + width;
}

PlacedRow layRow(const img::TextContent& t, const BlockText& b, const blk::Row& row, double scale)
{
    const auto [from, to] = b.text.range(row);
    const TextLayoutInfo& m = *b.measured;
    img::TextContent one = lineContent(t);
    const QStringView text = QStringView(m.text).mid(from, to - from);
    one.text = text.toUtf8().toStdString();
    std::vector<img::CharRun> runs;
    const auto add = [&](size_t start, img::CharStyle s) {
        s.size = static_cast<float>(std::clamp(s.size * scale, blk::kMinSize / 100, blk::kMaxSize));
        s.leading = 0;
        s.baselineShift = std::isfinite(s.baselineShift * scale) ? static_cast<float>(s.baselineShift * scale) : 0.f;
        s.digits = img::CharStyle::Digits::AsTyped; // déjà choisis pour tout le paragraphe
        runs.push_back({start, std::move(s)});
    };
    for (const Span& s : m.spans)
        if (const int a = std::max(from, s.start); a < std::min(to, s.end)) add(static_cast<size_t>(text.left(a - from).toUtf8().size()), s.style);
    if (runs.empty()) add(0, m.spanAt(from).style);
    one.setCharRuns(std::move(runs));
    const blk::Paragraph& p = b.text.paragraph(row);
    one.direction = p.rtl ? img::ParaStyle::Direction::Rtl : img::ParaStyle::Direction::Ltr;
    one.spacing = t.paraAt(b.text.segments[row.segment].paragraph).spacing;
    one.spacing.glyph = {1, 1, 1}; // les plages mesurées ont déjà la largeur du paragraphe
    std::vector<std::string> marker;
    if (const size_t n = b.text.segments[row.segment].paragraph; b.text.startsParagraph(row) && n < b.markers.size()) marker = {b.markers[n]};
    PlacedRow out{layoutLines(one, marker), {}, scale, 1e300, -1e300};
    const TextLayoutInfo::Line& l = out.info->lines.front();
    out.places = placesOf(*out.info, l);
    for (const Place& place : out.places) {
        if (std::all_of(l.carets.begin(), l.carets.end(), [](double c) { return !std::isfinite(c); })) break;
        // Les espaces du bout ne comptent pas
        if (const auto rest = QStringView(out.info->text).mid(place.start, l.end - place.start); rest.trimmed().isEmpty()) break;
        out.x0 = std::min(out.x0, place.x);
        out.x1 = std::max(out.x1, place.x + place.advance);
    }
    if (out.x0 > out.x1) out.x0 = out.x1 = l.origin;
    else widenSpaces(out, b.text.dynamic.wordSpacing);
    if (l.marker) {
        const auto& c = l.marker->lines.front().carets;
        const double at = t.vertical ? l.markerAt.y() : l.markerAt.x();
        out.x0 = std::min(out.x0, at + std::min(c.front(), c.back()));
        out.x1 = std::max(out.x1, at + std::max(c.front(), c.back()));
    }
    return out;
}

// Compose les lignes aux corps qui remplissent le cadre, empilées depuis son haut ; rend aussi la hauteur du bloc
std::pair<std::unique_ptr<TextLayoutInfo>, double> placeRows(const img::TextContent& t, const BlockText& b, const std::vector<blk::Row>& rows, const blk::Frame& frame)
{
    const blk::Text& text = b.text;
    const auto extentOf = [&](size_t i, const PlacedRow& p) {
        std::optional<blk::Extent> e;
        forEachExtent(*p.info, [&](int, const blk::Extent& g) { e = e ? e->max(g) : g; });
        return e.value_or(text.extent(rows[i]).scaled(p.scale));
    };
    // Qt compose à un nombre entier de pixels par cadratin : chaque ligne se mesure à un corps entier proche du sien, puis
    // ses caractères se posent aux places que cette mesure donne à son corps exact
    std::vector<double> scales, widths; // widths : à l'échelle 1
    std::vector<blk::Extent> extents;
    for (size_t i = 0; i < rows.size(); ++i) {
        const double size = text.size(rows[i]), guess = text.scale(rows[i], text.width(rows[i], text.dynamic.wordSpacing), frame);
        const PlacedRow row = layRow(t, b, rows[i], std::clamp(std::round(size * guess), 1.0, blk::kMaxSize) / size);
        widths.push_back(row.width() / row.scale);
        scales.push_back(text.scale(rows[i], widths.back(), frame));
        extents.push_back(extentOf(i, row).scaled(scales.back() / row.scale));
    }
    const double shrink = text.shrink(rows, extents, frame);
    std::vector<PlacedRow> placed;
    for (size_t i = 0; i < rows.size(); ++i) {
        placed.push_back(layRow(t, b, rows[i], scales[i] * shrink));
        stretchRow(placed.back(), widths[i] * scales[i] * shrink);
        extents[i] = extents[i].scaled(shrink);
    }
    const auto [baselines, height] = text.stack(rows, extents, shrink);

    auto info = std::make_unique<TextLayoutInfo>();
    info->text = b.measured->text;
    info->vertical = t.vertical;
    info->fitted = true;
    info->font = placed.front().info->font;
    if (!t.vertical && std::ranges::any_of(placed, [](const PlacedRow& p) { return !p.info->glyphOffsets.empty(); }))
        info->glyphOffsets.resize(static_cast<size_t>(info->text.size()));
    for (size_t i = 0; i < rows.size(); ++i) {
        TextLayoutInfo& one = *placed[i].info;
        const int start = text.range(rows[i]).first;
        const auto [x, width] = text.span(rows[i], frame);
        // Une ligne moins large que sa place reste du côté où son paragraphe s'aligne
        const double free = width - placed[i].width();
        const blk::Paragraph& p = text.paragraph(rows[i]);
        using A = img::ParaStyle::Align;
        using J = img::ParaStyle::Justify;
        double at = x;
        if (p.style.justify == J::None ? p.style.align == A::Center : p.style.justify == J::LastCenter) at += free / 2;
        else if (p.style.justify == J::None ? p.style.align == A::Right : p.style.justify == J::LastRight || p.rtl) at += free;
        const double along = at - placed[i].x0, across = t.vertical ? -(frame.y + baselines[i]) : frame.y + baselines[i];
        const QPointF moved = t.vertical ? QPointF(across, along) : QPointF(along, across);
        TextLayoutInfo::Line l = std::move(one.lines.front());
        l.start += start;
        l.end += start;
        for (double& c : l.carets) c += along;
        l.base += across;
        l.origin += along;
        l.markerAt += moved;
        if (l.layout) {
            QTextLine qt = l.layout->lineAt(l.qtLine);
            qt.setPosition(qt.position() + moved);
        }
        for (Span& s : one.spans) {
            s.start += start;
            s.end += start;
            s.style.digits = b.measured->spanAt(s.start).style.digits;
            info->spans.push_back(std::move(s));
        }
        for (auto& g : one.glyphs) {
            g.start += start;
            g.cell.translate(moved);
            info->glyphs.push_back(g);
        }
        for (size_t k = 0; k < one.glyphOffsets.size(); ++k) info->glyphOffsets[static_cast<size_t>(start) + k] = one.glyphOffsets[k];
        for (auto& layout : one.layouts) {
            info->layouts.push_back(std::move(layout));
            info->layoutStarts.push_back(start);
        }
        info->bounds |= t.vertical ? one.bounds.translated(moved) : QRectF(frame.x, l.base - l.ascent, frame.width, l.ascent + l.descent);
        if (l.marker) info->bounds |= l.marker->bounds.translated(l.markerAt);
        info->lines.push_back(std::move(l));
    }
    info->shownLines = static_cast<int>(info->lines.size());
    return {std::move(info), height};
}

} // namespace

std::optional<double> blockExtent(const img::TextContent& t, const img::DynamicText& dynamic)
{
    auto frame = blockFrame(t);
    if (!frame) return std::nullopt;
    BlockText b = measureBlock(t);
    const std::vector<blk::Row> rows = b.text.chooseRows(*frame);
    b.text.dynamic = dynamic.normalized();
    frame->height = 1e30;
    return placeRows(t, b, rows, *frame).second;
}

static void findLocalForms(TextLayoutInfo& info);

static thread_local const KnownTextLayout* knownLayout = nullptr;

KnownTextLayout::KnownTextLayout(const img::TextContent& t, const TextLayoutInfo& info) : text_(t), info_(info), before_(std::exchange(knownLayout, this)) {}
KnownTextLayout::~KnownTextLayout() { knownLayout = before_; }

const TextLayoutInfo* KnownTextLayout::of(const img::TextContent& t)
{
    // Les arrêts de tabulation ne comptent pas dans l'égalité des textes, mais dans leur mise en page
    return knownLayout && knownLayout->text_.tabs.every == t.tabs.every && knownLayout->text_ == t ? &knownLayout->info_ : nullptr;
}

std::unique_ptr<TextLayoutInfo> layoutText(const img::TextContent& t)
{
    if (const auto frame = blockFrame(t)) {
        const BlockText b = measureBlock(t);
        auto info = placeRows(t, b, b.text.chooseRows(*frame), *frame).first;
        findLocalForms(*info);
        return info;
    }
    auto info = layoutLines(t, t.listMarkers());
    findLocalForms(*info);
    return info;
}

// La langue du panneau Caractère choisit des formes : ș et ț en roumain, б en serbe, les idéogrammes de chaque pays. Qt met tout en
// forme dans la langue du système et n'offre pas d'en changer : les glyphes qu'une autre remplace sont repris ici, à leur place
// (PhotoCraft donne la langue à sa mise en forme). layoutLines() a déjà séparé les lettres qu'elle ne lie pas
static void findLocalForms(TextLayoutInfo& info)
{
    std::vector<const Span*> asked; // plages dont la police, ou celles qui la remplacent pour ces langues, a des formes à elles
    for (const Span& s : info.spans) {
        const std::string& tag = s.style.language;
        if (tag.empty() || s.end <= s.start) continue;
        const bool ideographs = tag.starts_with("zh") || tag.starts_with("ja") || tag.starts_with("ko");
        if (ideographs || hasLocalForms(QRawFont::fromFont(s.font), tag)) asked.push_back(&s);
    }
    if (asked.empty()) return;
    if (info.vertical) { // chaque caractère se dessine seul
        std::map<std::pair<const Span*, QString>, std::vector<LocalForm>> known;
        for (const TextLayoutInfo::Glyph& g : info.glyphs) {
            const Span* const s = &info.spanAt(g.start);
            if (std::ranges::find(asked, s) == asked.end()) continue;
            const QString ch = info.text.mid(g.start, g.length);
            const auto [it, fresh] = known.try_emplace({s, ch});
            if (fresh) {
                QTextLayout one(ch, s->font, device72());
                one.beginLayout();
                one.createLine();
                one.endLayout();
                for (const QGlyphRun& run : runsOf(one))
                    for (LocalForm& f : localForms(run.rawFont(), ch, 0, static_cast<int>(ch.size()), s->style.language)) it->second.push_back(std::move(f));
            }
            for (const LocalForm& f : it->second) info.localForms[{g.start + f.index, f.glyph}] = f.local;
        }
        return;
    }
    for (size_t n = 0; n < info.layouts.size(); ++n) {
        const QString text = info.layouts[n]->text();
        const int offset = info.layoutStarts[n];
        const QList<QGlyphRun> runs = runsOf(*info.layouts[n]);
        std::set<int> parts; // Qt met en forme chaque format à part
        for (const auto& f : info.layouts[n]->formats()) parts.insert({f.start, f.start + f.length});
        for (const Span* s : asked) {
            const int from = std::max(0, s->start - offset), to = std::min(static_cast<int>(text.size()), s->end - offset);
            if (from >= to) continue;
            for (const QGlyphRun& run : runs) { // par police
                const auto indices = run.stringIndexes();
                if (indices.isEmpty()) continue;
                const auto [low, high] = std::ranges::minmax(indices);
                const int a = std::max(from, static_cast<int>(low)), b = std::min(to, nextCharacter(text, static_cast<int>(high)));
                for (int i = a; i < b;) {
                    const auto cut = parts.upper_bound(i);
                    const int e = cut == parts.end() ? b : std::min(b, *cut);
                    for (LocalForm& f : localForms(run.rawFont(), text, i, e, s->style.language)) info.localForms[{offset + f.index, f.glyph}] = std::move(f.local);
                    i = e;
                }
            }
        }
    }
}

static std::optional<QRectF> typeBox(const TextLayoutInfo& info);

static QRectF warpBox(const img::TextContent& t, const TextLayoutInfo& info)
{
    return t.box || t.shape || info.vertical ? info.bounds : typeBox(info).value_or(info.bounds);
}

// Déformation du texte (Texte › Déformer le texte) sur la boîte de ses lignes ; rien si elle ne change rien. Une seule ligne
// de texte de point : sur le cadre du texte, celui de Transformation manuelle (PhotoCraft #32423)
std::optional<img::Warp> textWarp(const img::TextContent& t, const TextLayoutInfo& info)
{
    if (!t.warped() || info.onPath || info.bounds.isEmpty()) return std::nullopt;
    if (t.cylindrical()) {
        const QRectF b = warpBox(t, info);
        return t.drawsCylinder() ? img::Warp::cylinder({t.cylinder->begin(), t.cylinder->end()}, {b.left(), b.top(), b.right(), b.bottom()}) : std::nullopt;
    }
    img::Warp w;
    w.style = static_cast<img::WarpStyle>(t.warpStyle);
    w.bend = t.warpBend;
    w.hDistort = t.warpHDistort;
    w.vDistort = t.warpVDistort;
    w.vertical = t.warpVertical;
    if (w.isIdentity()) return std::nullopt;
    const QRectF box = warpBox(t, info);
    w.bounds = {box.left(), box.top(), box.right(), box.bottom()};
    return w;
}

QPointF bentPoint(const img::Warp& w, QPointF p)
{
    if (w.style != img::WarpStyle::Cylinder) {
        const auto [x, y] = w.map(p.x(), p.y());
        return {x, y};
    }
    const double x = std::clamp(p.x(), w.bounds[0], w.bounds[2]), t = (p.y() - w.bounds[1]) / (w.bounds[3] - w.bounds[1]);
    const auto a = w.map(x, w.bounds[1]), b = w.map(x, w.bounds[3]);
    return {a.first + (b.first - a.first) * t, a.second + (b.second - a.second) * t};
}

std::optional<TypeWarpBox> typeWarpBox(const img::TextContent& t)
{
    const auto info = layoutText(t);
    if (info->onPath || info->bounds.isEmpty()) return std::nullopt;
    TypeWarpBox b;
    b.text = warpBox(t, *info);
    const QRectF r = matrixOf(t).mapRect(b.text);
    // Un cadre hors des entiers n'a pas de pixel où s'arrondir
    for (const double v : {r.left(), r.top(), r.right(), r.bottom()})
        if (!(std::abs(v) < 1e9)) return std::nullopt;
    const auto at = [](double v) { return static_cast<int>(std::lround(v)); };
    b.doc = QRect(QPoint(at(r.left()), at(r.top())), QSize(at(r.right()) - at(r.left()), at(r.bottom()) - at(r.top())));
    if (b.text.isEmpty() || b.doc.isEmpty()) return std::nullopt;
    const bool upright = t.m[1] == 0 && t.m[2] == 0;
    b.mirrorX = upright && t.m[0] < 0;
    b.mirrorY = upright && t.m[3] < 0;
    return b;
}

// Les profondeurs des ellipses sont en parts du demi-axe : elles suivent le changement de proportions. Un calque retourné échange
// les silhouettes ou les bords, ce qui laisse sa forme au cylindre
std::array<double, 7> TypeWarpBox::carried(const std::array<double, 7>& v, const QRectF& from, const QRectF& to) const
{
    const double sx = to.width() / from.width(), sy = to.height() / from.height(), k = sy / sx;
    const auto x = [&](double at) { return mirrorX ? to.right() - (at - from.left()) * sx : to.left() + (at - from.left()) * sx; };
    const auto y = [&](double at) { return mirrorY ? to.bottom() - (at - from.top()) * sy : to.top() + (at - from.top()) * sy; };
    const double left = x(v[mirrorX ? 2 : 0]), right = x(v[mirrorX ? 0 : 2]), bottom = y(v[mirrorY ? 3 : 1]), top = y(v[mirrorY ? 1 : 3]);
    return {left, bottom, right, top, mirrorY ? -v[5] * k : v[4] * k, mirrorY ? -v[4] * k : v[5] * k, v[6]};
}

namespace {

// Couverture des bords selon le lissage (courbes de PhotoCraft) : Léger tel quel, Fort plus épais, Précis et Net
// (et les deux lissages Windows) plus fins ; im est prémultipliée, d'une seule couleur
void applyCoverage(QImage& im, img::TextContent::AntiAlias mode)
{
    using AA = img::TextContent::AntiAlias;
    if (mode == AA::None || mode == AA::Smooth) return;
    const double gamma = mode == AA::Strong ? 0.55 : mode == AA::Crisp ? 1.35 : 2.2;
    uint8_t lut[256];
    for (int a = 0; a < 256; ++a) lut[a] = static_cast<uint8_t>(std::lround(255.0 * std::pow(a / 255.0, gamma)));
    uchar* const bits = im.bits();
    img::parallelFor(static_cast<size_t>(im.height()), [&](size_t y) {
        uchar* p = bits + static_cast<qsizetype>(y) * im.bytesPerLine();
        for (int x = 0; x < im.width(); ++x, p += 4) {
            const int a = p[3];
            if (a == 0 || a == 255) continue;
            const int b = lut[a];
            for (int k = 0; k < 3; ++k) p[k] = static_cast<uchar>(p[k] * b / a);
            p[3] = static_cast<uchar>(b);
        }
    });
}

// La même chose sur une image 16 bits par couche
void applyCoverage16(QImage& im, img::TextContent::AntiAlias mode)
{
    using AA = img::TextContent::AntiAlias;
    if (mode == AA::None || mode == AA::Smooth) return;
    const double gamma = mode == AA::Strong ? 0.55 : mode == AA::Crisp ? 1.35 : 2.2;
    uchar* const bits = im.bits();
    img::parallelFor(static_cast<size_t>(im.height()), [&](size_t y) {
        auto* p = reinterpret_cast<quint16*>(bits + static_cast<qsizetype>(y) * im.bytesPerLine());
        for (int x = 0; x < im.width(); ++x, p += 4) {
            if (p[3] == 0 || p[3] == 65535) continue;
            const double k = std::pow(p[3] / 65535.0, gamma - 1);
            for (int c = 0; c < 4; ++c) p[c] = static_cast<quint16>(std::clamp(std::lround(p[c] * k), 0L, 65535L));
        }
    });
}

// Une image vide : ses pages ne prennent de la mémoire qu'une fois écrites
QImage blankImage(QSize size, QImage::Format format)
{
    const qsizetype line = qsizetype(size.width()) * (QImage::toPixelFormat(format).bitsPerPixel() / 8);
    void* const bits = std::calloc(static_cast<size_t>(size.height()), static_cast<size_t>(line));
    return bits ? QImage(static_cast<uchar*>(bits), size.width(), size.height(), line, format, std::free, bits) : QImage();
}

// Un contour à remplir. Qt remplit d'un coup tous ceux d'une même plage (run), dans l'ordre : deux qui se touchent n'y font
// qu'une forme
struct Blot {
    QPainterPath path;
    QTransform place; // vers l'image
    QColor color;
    double bold = 0; // le trait du faux gras
    int run = 0;
};

// Remplit les contours au pixel près comme Qt le ferait plage par plage. Son temps grandit avec le carré de ce qu'une rangée
// traverse, et une longue ligne en gros corps prenait 50 ms : ceux qu'un pixel vide sépare se remplissent donc à part, dans
// plusieurs fils à la fois
void fillBlots(QImage& im, const std::vector<Blot>& blots, bool smooth)
{
    struct Box {
        double x0, y0, x1, y1;
    };
    std::vector<Box> boxes(blots.size());
    img::parallelFor(blots.size(), [&](size_t i) {
        const Blot& b = blots[i];
        const double reach = 2 + b.bold * 3 * std::max(std::hypot(b.place.m11(), b.place.m12()), std::hypot(b.place.m21(), b.place.m22()));
        const QRectF r = b.place.mapRect(b.path.controlPointRect()).adjusted(-reach, -reach, reach, reach);
        boxes[i] = {std::floor(r.left()), std::floor(r.top()), std::ceil(r.right()), std::ceil(r.bottom())};
    });
    // Les groupes de ceux qui se touchent
    std::vector<size_t> parent(blots.size()), order(blots.size());
    std::iota(parent.begin(), parent.end(), size_t(0));
    std::iota(order.begin(), order.end(), size_t(0));
    const auto root = [&](size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    std::ranges::sort(order, {}, [&](size_t i) { return boxes[i].y0; });
    std::vector<size_t> open;
    for (const size_t i : order) {
        const Box& a = boxes[i];
        std::erase_if(open, [&](size_t j) { return boxes[j].y1 < a.y0; });
        for (const size_t j : open)
            if (boxes[j].x0 <= a.x1 && boxes[j].x1 >= a.x0)
                if (const size_t p = root(i), q = root(j); p != q) parent[std::max(p, q)] = std::min(p, q);
        open.push_back(i);
    }
    std::vector<std::vector<size_t>> groups;
    std::vector<size_t> at(blots.size());
    for (size_t i = 0; i < blots.size(); ++i) { // la racine est le premier du groupe
        const size_t r = root(i);
        if (r == i) at[i] = groups.size(), groups.emplace_back();
        groups[at[r]].push_back(i);
    }
    uchar* const bits = im.bits();
    const auto fill = [&](size_t n) {
        QImage view(bits, im.width(), im.height(), im.bytesPerLine(), im.format());
        QPainter p(&view);
        p.setRenderHint(QPainter::Antialiasing, smooth);
        const std::vector<size_t>& group = groups[n];
        for (size_t k = 0; k < group.size();) {
            const Blot& first = blots[group[k]];
            QPainterPath all;
            all.setFillRule(Qt::WindingFill);
            for (; k < group.size() && blots[group[k]].run == first.run; ++k) all.addPath(blots[group[k]].path);
            p.setTransform(first.place);
            p.fillPath(all, first.color);
            if (first.bold > 0) p.strokePath(all, QPen(first.color, first.bold, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        }
    };
    img::parallelFor(groups.size(), fill);
}

// Les contours que line.draw() de paintText() remplirait, si Qt dessine tout ce texte par les contours (64 pixels et plus) et
// sans rien d'autre : ni trait, ni image, ni ligne dont les plages se dessinent une à une. Sinon faux
bool blotsOf(const TextLayoutInfo& info, const QTransform& place, std::vector<Blot>& out, int& run)
{
    constexpr double kCached = 64.5; // à 64 et en dessous, Qt garde des images de lettres
    if (info.vertical || info.onPath || !info.glyphOffsets.empty()) return false;
    if (vanished(info)) return true;
    const double grown = std::abs(place.determinant());
    for (const Span& s : info.spans)
        if (vanished(s.style) || s.style.styles & (img::CharStyle::FauxBold | img::TextContent::Underline | img::TextContent::Strikethrough)) return false;
    bool plain = true;
    for (int n = 0; n < info.shownLines; ++n)
        info.lines[static_cast<size_t>(n)].forEachExtra([&](const TextLayoutInfo& extra, QPointF at) { plain = plain && blotsOf(extra, QTransform::fromTranslate(at.x(), at.y()) * place, out, run); });
    if (!plain) return false;
    std::map<quint32, QPainterPath> known;
    QRawFont of;
    for (int n = 0; n < info.shownLines; ++n) {
        const auto& l = info.lines[static_cast<size_t>(n)];
        if (!l.layout) continue;
        const QTextLine line = l.layout->lineAt(l.qtLine);
        const int from = l.start - line.textStart(), to = from + static_cast<int>(l.layout->text().size());
        const auto lean = [&l](const Span& s) {
            const double base = l.base - s.shift;
            return QTransform::fromTranslate(0, -base) * slantOf(s.style) * QTransform::fromTranslate(0, base);
        };
        const Span* before = nullptr;
        for (const Span& s : info.spans) {
            if (s.start >= to || s.end <= from) continue;
            if (before && (lean(*before) != lean(s) || (before->style.color != s.style.color && sameFormat(*before, s)))) return false;
            before = &s;
        }
        const QTransform on = lean(info.spanAt(from)) * place;
        for (const QGlyphRun& raw : line.glyphRuns(-1, -1, QTextLayout::DefaultRetrievalFlags | QTextLayout::RetrieveStringIndexes)) {
            const QGlyphRun one = localRun(info, raw, from);
            const QRawFont font = one.rawFont();
            if (bitmapFont(font) || font.pixelSize() * font.pixelSize() * grown < kCached * kCached) return false;
            if (font != of) of = font, known.clear();
            const QList<quint32> glyphs = one.glyphIndexes();
            const QList<QPointF> positions = one.positions();
            const QColor color = colorOf(info.spanAt(from + static_cast<int>(one.stringIndexes().value(0))).style);
            ++run;
            for (qsizetype g = 0; g < glyphs.size(); ++g) {
                const auto [it, fresh] = known.try_emplace(glyphs[g]);
                if (fresh) it->second = font.pathForGlyph(glyphs[g]);
                if (!it->second.isEmpty()) out.push_back({it->second.translated(positions[g]), on, color, 0, run});
            }
        }
    }
    return true;
}

// Rendu de t sur une image qui couvre ses pixels dans le document ; origin : son coin ; deep : 16 bits par couche
QImage renderText(const img::TextContent& t, QPoint& origin, const QColor* color = nullptr, bool deep = false, qint64 most = 400'000'000, bool* over = nullptr)
{
    const auto large = [&](const QRect& area) {
        const bool much = static_cast<qint64>(area.width()) * area.height() > most;
        if (over) *over = much;
        return much;
    };
    const TextLayoutInfo* info = KnownTextLayout::of(t);
    const std::unique_ptr<TextLayoutInfo> made = info ? nullptr : layoutText(t);
    if (!info) info = made.get();
    if ((info->text.isEmpty() && t.lists.empty()) || vanished(*info)) return {};
    const QImage::Format format = deep ? QImage::Format_RGBA64_Premultiplied : QImage::Format_RGBA8888_Premultiplied;
    const auto shape = [&](QImage& im) { deep ? applyCoverage16(im, t.antialias) : applyCoverage(im, t.antialias); };
    const QTransform m = matrixOf(t);
    // Agrandi par sa matrice au-delà de 64 pixels, là où Qt dessine aussi par les contours : les nôtres, plus précis
    const double grown = std::abs(m.determinant()), body = largestSize(*info);
    const bool enlarged = grown > 1.0001 && body * body * grown >= 64 * 64;
    if (const auto w = textWarp(t, *info); w || info->onPath || enlarged) {
        // Texte déformé, sur un tracé ou agrandi : les contours des caractères, remplis
        const Outlines outlines = outlinesOf(*info, w);
        const QRect area = m.mapRect(outlines.extent.adjusted(-2, -2, 2, 2)).toAlignedRect();
        if (outlines.extent.isEmpty() || area.isEmpty() || large(area)) return {};
        QImage im = blankImage(area.size(), format);
        if (im.isNull()) return {};
        const QTransform place = m * QTransform::fromTranslate(-area.x(), -area.y());
        const bool smooth = t.antialias != img::TextContent::AntiAlias::None;
        std::vector<Blot> blots;
        for (int run = 0; const auto& [s, letters] : outlines.letters) {
            const double bold = s->style.has(img::TextContent::FauxBold) ? fauxBoldWidth(s->font) : 0;
            for (const QPainterPath& g : letters) blots.push_back({g, place, color ? *color : colorOf(s->style), bold, run});
            ++run;
        }
        fillBlots(im, blots, smooth);
        QPainter p(&im);
        p.setRenderHint(QPainter::Antialiasing, smooth);
        p.setTransform(place);
        paintWarpedEmoji(p, *info, w);
        p.end();
        shape(im);
        origin = area.topLeft();
        return im;
    }
    // Marge pour l'italique et les jambages
    const double size = largestSize(*info);
    const QRectF ink = info->bounds.adjusted(-size * 0.5, -size * 0.25, size * 0.5, size * 0.25);
    const QRect area = m.mapRect(ink).toAlignedRect();
    if (area.isEmpty() || large(area)) return {};
    QImage im = blankImage(area.size(), format);
    if (im.isNull()) return {};
    im.setDotsPerMeterX(2835);
    im.setDotsPerMeterY(2835);
    const QTransform place = m * QTransform::fromTranslate(-area.x(), -area.y());
    std::vector<Blot> blots;
    if (int run = 0; !color && t.antialias != img::TextContent::AntiAlias::None && blotsOf(*info, place, blots, run)) {
        fillBlots(im, blots, true);
    } else {
        QPainter p(&im);
        p.setTransform(place);
        paintText(p, t, *info, color);
    }
    shape(im);
    origin = area.topLeft();
    return im;
}

using TextColors = std::vector<std::array<float, 3>>;

// Une couleur du texte dans le document : ses encres exactes comptent en CMJN
struct TextInk {
    std::array<float, 3> color;
    std::optional<std::array<float, 4>> inks;
    TextInk(const img::CharStyle& s, bool cmyk) : color(s.color)
    {
        if (const auto* k = cmyk ? s.exactInks() : nullptr) inks = *k;
    }
    bool operator==(const TextInk&) const = default;
};

std::vector<TextInk> colorsOf(const img::TextContent& t, bool cmyk)
{
    std::vector<TextInk> colors{{t, cmyk}};
    for (const img::CharRun& r : t.runs)
        if (const TextInk k(r.style, cmyk); std::find(colors.begin(), colors.end(), k) == colors.end()) colors.push_back(k);
    return colors;
}

// Les couleurs que Qt peint pour celles-ci : les mêmes de 0 à 1. Une couleur au-delà du blanc prend celle qu'on en
// montre ou, si une autre couleur du texte la porte déjà, une couleur voisine : writeText les reconnaît ainsi une à une.
// De même pour des encres différentes qui se montrent pareilles
TextColors paintedColors(const std::vector<TextInk>& colors)
{
    TextColors keys(colors.size());
    std::vector<char> beyond(colors.size());
    const auto far = [&](const std::array<float, 3>& k, size_t self) {
        for (size_t j = 0; j < keys.size(); ++j) {
            if (j == self || (beyond[j] && j > self)) continue; // pas encore choisie
            const float d = std::max({std::abs(k[0] - keys[j][0]), std::abs(k[1] - keys[j][1]), std::abs(k[2] - keys[j][2])});
            if (d < 0.2f) return false;
        }
        return true;
    };
    for (size_t i = 0; i < colors.size(); ++i)
        for (size_t k = 0; k < 3; ++k) {
            keys[i][k] = std::clamp(colors[i].color[k], 0.f, 1.f);
            beyond[i] |= keys[i][k] != colors[i].color[k];
        }
    for (size_t i = 0; i < colors.size(); ++i)
        for (size_t j = 0; j < i; ++j) beyond[i] |= colors[i].inks != colors[j].inks && keys[i] == keys[j];
    for (size_t i = 0; i < colors.size(); ++i) {
        if (!beyond[i] || far(keys[i], i)) continue;
        const std::array<float, 3> shown = keys[i];
        float best = 10;
        for (int n = 0; n < 125; ++n) {
            const std::array<float, 3> k{static_cast<float>(n / 25) / 4, static_cast<float>(n / 5 % 5) / 4, static_cast<float>(n % 5) / 4};
            const float d = std::abs(k[0] - shown[0]) + std::abs(k[1] - shown[1]) + std::abs(k[2] - shown[2]);
            if (d < best && far(k, i)) best = d, keys[i] = k;
        }
    }
    return keys;
}

// Les pixels du texte dans le format du document : la couverture que Qt a peinte, dans la couleur exacte du caractère
// (PhotoCraft) ; un mélange de deux couleurs et les emoji gardent les 16 bits de l'image
void writeText(img::Layer& layer, const img::DocumentColor& c, const QImage& im, QPoint origin, const std::vector<TextInk>& real, const TextColors& colors)
{
    std::vector<img::PaintColor> inks;
    for (const TextInk& k : real) {
        inks.push_back(img::PaintColor::fromSrgb(c, {k.color[0], k.color[1], k.color[2], 1}));
        if (k.inks) std::copy(k.inks->begin(), k.inks->end(), inks.back().native.begin());
    }
    const auto n = static_cast<size_t>(c.format.channels());
    const int w = im.width();
    std::vector<float> px;
    for (int top = 0; top < im.height(); top += img::kTile) {
        const int rows = std::min(img::kTile, im.height() - top);
        px.assign(static_cast<size_t>(w) * static_cast<size_t>(rows) * n, 0.f);
        img::parallelFor(static_cast<size_t>(rows), [&](size_t row) {
            const auto* p = reinterpret_cast<const quint16*>(im.constScanLine(top + static_cast<int>(row)));
            float* out = &px[row * static_cast<size_t>(w) * n];
            for (int x = 0; x < w; ++x, p += 4, out += n) {
                if (!p[3]) continue;
                const float a = p[3], slack = 400 / a + 1e-3f; // Qt prémultiplie les lettres en 8 bits : son arrondi
                const std::array<float, 3> v{std::min(p[0] / a, 1.f), std::min(p[1] / a, 1.f), std::min(p[2] / a, 1.f)};
                size_t best = 0;
                float off = 2;
                for (size_t k = 0; k < colors.size(); ++k) {
                    float d = 0;
                    for (size_t i = 0; i < 3; ++i) d = std::max(d, std::abs(v[i] - colors[k][i]));
                    if (d < off) off = d, best = k;
                }
                if (off <= slack) std::copy_n(inks[best].native.begin(), n, out);
                else std::copy_n(img::PaintColor::fromSrgb(c, {v[0], v[1], v[2], 1}).native.begin(), n, out);
                out[n - 1] = a / 65535.f;
            }
        });
        img::writeNative(layer.pixels, c, {origin.x(), origin.y() + top, w, rows}, px.data());
    }
    layer.pixels.pruneEmpty();
}

} // namespace

bool renderTextLayer(img::Layer& layer, qint64 most)
{
    if (!layer.text) return true;
    const std::shared_ptr<const img::DocumentColor> c = layer.pixels.color();
    layer.pixels = img::TileBuffer();
    layer.pixels.setColor(c);
    layer.x = layer.y = 0;
    QPoint o;
    const bool cmyk = c && c->format.mode == img::ColorMode::Cmyk;
    std::vector<TextInk> real;
    TextColors shown;
    if (c) real = colorsOf(*layer.text, cmyk), shown = paintedColors(real);
    std::optional<img::TextContent> keyed;
    if (!std::equal(real.begin(), real.end(), shown.begin(), shown.end(), [](const TextInk& k, const auto& v) { return k.color == v; })) {
        keyed = *layer.text;
        const auto swap = [&](img::CharStyle& s) { s.color = shown[static_cast<size_t>(std::find(real.begin(), real.end(), TextInk(s, cmyk)) - real.begin())]; };
        swap(keyed->firstStyle());
        for (img::CharRun& r : keyed->runs) swap(r.style);
    }
    bool over = false;
    const QImage im = renderText(keyed ? *keyed : *layer.text, o, nullptr, c != nullptr, most, &over);
    if (im.isNull()) return !over;
    if (c) {
        writeText(layer, *c, im, o, real, shown);
        return true;
    }
    // Les tuiles qui ont des pixels, plusieurs à la fois
    const img::Rect whole{o.x(), o.y(), im.width(), im.height()};
    const int tx0 = img::floorDiv(whole.x, img::kTile), ty0 = img::floorDiv(whole.y, img::kTile), nx = img::floorDiv(whole.right() - 1, img::kTile) - tx0 + 1,
              ny = img::floorDiv(whole.bottom() - 1, img::kTile) - ty0 + 1;
    std::vector<std::shared_ptr<img::Tile>> tiles(static_cast<size_t>(nx) * static_cast<size_t>(ny));
    const uchar* const bits = im.constBits();
    img::parallelFor(tiles.size(), [&](size_t i) {
        const int x = (tx0 + static_cast<int>(i) % nx) * img::kTile, y = (ty0 + static_cast<int>(i) / nx) * img::kTile;
        const img::Rect part = whole.intersected({x, y, img::kTile, img::kTile});
        for (int row = part.y; row < part.bottom(); ++row) {
            const uchar* in = bits + (row - whole.y) * im.bytesPerLine() + static_cast<qsizetype>(part.x - whole.x) * 4;
            if (!tiles[i]) {
                int k = 0;
                while (k < part.w && in[k * 4 + 3] == 0) ++k;
                if (k == part.w) continue;
                tiles[i] = std::make_shared<img::Tile>();
            }
            std::memcpy(tiles[i]->at(part.x - x, row - y), in, static_cast<size_t>(part.w) * 4);
        }
    });
    for (size_t i = 0; i < tiles.size(); ++i)
        if (tiles[i]) layer.pixels.setTile(tx0 + static_cast<int>(i) % nx, ty0 + static_cast<int>(i) / nx, std::move(tiles[i]));
    return true;
}

img::Mask textMask(const img::TextContent& t, int width, int height, img::Mask* outside, QPoint* origin, QRect room)
{
    QPoint o;
    const QColor white(Qt::white);
    const QImage im = renderText(t, o, &white);
    const auto cut = [&](const QRect& r) { // les lettres dans r
        std::vector<uint8_t> v(static_cast<size_t>(r.width()) * static_cast<size_t>(r.height()), 0);
        const QRect shared = QRect(o, im.size()).intersected(r);
        for (int y = shared.top(); y <= shared.bottom(); ++y) {
            const uchar* line = im.constScanLine(y - o.y());
            uint8_t* out = &v[static_cast<size_t>(y - r.y()) * static_cast<size_t>(r.width())];
            for (int x = shared.left(); x <= shared.right(); ++x) out[x - r.x()] = line[(x - o.x()) * 4 + 3];
        }
        return img::Mask::fromBytes(r.width(), r.height(), v.data(), r.width());
    };
    const QRect image(0, 0, width, height);
    if (outside && origin) {
        *outside = {};
        if (const QRect area = QRect(o, im.size()).intersected(room); !im.isNull() && !area.isEmpty() && !image.contains(area)) {
            *outside = cut(area);
            *origin = area.topLeft();
        }
    }
    return cut(image);
}

namespace {

// Un QPainterPath (contours fermés) en sous-tracés ; first : opération du premier, les autres s'excluent
void appendOutline(const QPainterPath& path, const QTransform& m, img::Path& out)
{
    img::Subpath cur;
    bool firstOfGlyph = true;
    const auto flush = [&] {
        if (cur.knots.size() >= 2) {
            // Contour refermé sur son départ : le dernier point se confond avec le premier
            img::Knot& a = cur.knots.front();
            const img::Knot& z = cur.knots.back();
            if (std::abs(a.anchor.x - z.anchor.x) < 1e-6 && std::abs(a.anchor.y - z.anchor.y) < 1e-6) {
                a.in = z.in;
                cur.knots.pop_back();
            }
            cur.closed = true;
            cur.op = firstOfGlyph ? img::PathOp::Combine : img::PathOp::Exclude;
            firstOfGlyph = false;
            out.subpaths.push_back(std::move(cur));
        }
        cur = img::Subpath();
    };
    const auto pt = [&](double x, double y) {
        const QPointF q = m.map(QPointF(x, y));
        return img::PathPoint{q.x(), q.y()};
    };
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.isMoveTo()) {
            flush();
            const img::PathPoint p = pt(e.x, e.y);
            cur.knots.push_back({p, p, p});
        } else if (e.isLineTo()) {
            const img::PathPoint p = pt(e.x, e.y);
            cur.knots.push_back({p, p, p});
        } else if (e.isCurveTo() && i + 2 < path.elementCount()) {
            const QPainterPath::Element c2 = path.elementAt(i + 1), to = path.elementAt(i + 2);
            if (!cur.knots.empty()) cur.knots.back().out = pt(e.x, e.y);
            const img::PathPoint p = pt(to.x, to.y);
            cur.knots.push_back({pt(c2.x, c2.y), p, p});
            i += 2;
        }
    }
    flush();
}

} // namespace

img::Path textOutline(const img::TextContent& t)
{
    img::Path out;
    const auto info = layoutText(t);
    const QTransform m = matrixOf(t);
    if (const auto w = textWarp(t, *info)) {
        // Texte déformé : les contours déformés (en segments droits)
        double step = std::max(0.25, t.size * 0.04);
        if (t.cylindrical()) step = std::min(step, cylinderStep(*w));
        forEachGlyph(*info, [&](const QPainterPath& g, const Span&) { appendOutline(warpPath(g, *w, step), m, out); });
        return out;
    }
    forEachGlyph(*info, [&](const QPainterPath& g, const Span&) { appendOutline(g, m, out); });
    return out;
}

bool pathHidesText(const TextLayoutInfo& info)
{
    if (!info.onPath) return false;
    bool hidden = false;
    if (info.vertical) {
        for (const auto& g : info.glyphs) hidden = hidden || (!info.text[g.start].isSpace() && !info.glyphPlace(g.cell.center().y(), 0));
        return hidden;
    }
    forEachRunGlyph(info, [&](const QRawFont& font, quint32 glyph, QPointF at, const QString& ch, const Span& span, double) {
        hidden = hidden || (!ch.trimmed().isEmpty() && !info.glyphPlace(at.x() + glyphAdvance(font, glyph) / 2, at.y() + span.shift));
    });
    return hidden;
}

// Le même texte dans un autre espace : son Cylindre reste où il est dans le document (PhotoCraft #28577)
static img::TextContent cylinderFrom(const img::TextContent& was, img::TextContent now)
{
    if (!now.cylinder) return now;
    const auto at = was.unmap(now.m[4], now.m[5]);
    if (!at) return now;
    for (const size_t i : {0, 2}) (*now.cylinder)[i] -= at->first;
    for (const size_t i : {1, 3}) (*now.cylinder)[i] -= at->second;
    return now;
}

img::TextContent toParagraphText(const img::TextContent& t)
{
    if (t.box || t.shape) return t; // sur un tracé : à libérer d'abord
    const auto info = layoutText(t);
    img::TextContent r = t;
    const QFontMetricsF fm(info->font, device72());
    img::CharStyle tallest = t; // plus grand interlignage et plus haute première ligne
    double ascent = 0;
    for (const Span& s : info->spans) {
        if (t.leadingOf(s.style) > t.leadingOf(tallest)) tallest = s.style;
        if (info->lines.empty() || s.start <= info->lines.front().end) ascent = std::max(ascent, firstAscent(s.style, s.font));
    }
    const double slack = std::max(4.0, t.size * 0.5); // un peu de place pour que les lignes ne reviennent pas à la ligne
    const QRectF b = info->bounds.isEmpty() ? QRectF(0, -fm.ascent(), t.size, fm.height()) : info->bounds;
    r.box = true;
    if (t.vertical) {
        r.boxW = b.width() + t.size * 0.5;
        r.boxH = b.height() + slack;
        const QPointF o = matrixOf(t).map(QPointF(b.right() - r.boxW + t.size * 0.25, b.top()));
        r.m[4] = o.x();
        r.m[5] = o.y();
        return cylinderFrom(t, r);
    }
    // Largeur (règle de PhotoCraft) : la plus longue ligne, espaces de fin et retraits compris
    double sides = 0;
    for (const img::ParaStyle& p : t.paraStyles()) sides = std::max<double>(sides, p.indentLeft + p.indentRight);
    double width = std::max(1.0, b.width()) + sides;
    size_t paragraph = 0;
    for (const auto& l : info->lines) {
        const bool first = l.start == 0 || info->text[l.start - 1] == QLatin1Char('\n');
        if (first && l.start > 0) ++paragraph;
        const img::ParaStyle& p = t.paraAt(paragraph);
        if (l.carets.size() < 2 || p.justify != img::ParaStyle::Justify::None) continue;
        const double indents = std::max(0.f, p.indentLeft + p.indentRight + (first ? p.indentFirst : 0.f));
        width = std::max(width, std::abs(l.carets.back() - l.carets.front()) + indents);
    }
    r.boxW = width + slack;
    // Dans un cadre, le texte d'une liste commence plus loin de son marqueur : ses lignes gardent leur place (PhotoCraft #31460)
    if (!t.lists.empty() && t.align == img::TextContent::Align::Left) {
        img::TextContent wide = t;
        wide.box = true;
        wide.boxW = wide.boxH = 1e5;
        wide.dynamic.reset();
        const auto boxed = layoutText(wide);
        size_t at = 0;
        for (const auto& l : boxed->lines) {
            if (l.start > 0 && boxed->text[l.start - 1] == QLatin1Char('\n')) ++at;
            if (t.listAt(at) == img::TextContent::List::None || l.carets.empty() || t.paraAt(at).align != img::TextContent::Align::Left) continue;
            const double end = std::max(l.carets.front(), l.carets.back()) + t.paraAt(at).indentRight;
            r.boxW = std::max({r.boxW, static_cast<decltype(r.boxW)>(end + slack), static_cast<decltype(r.boxW)>(end + t.size)});
        }
    }
    r.boxH = info->text.isEmpty() ? b.height() + t.size * 0.5 : info->lines.size() == 1 ? std::max(b.height(), t.leadingOf(tallest)) : b.height();
    // Le bord d'alignement et la première ligne de base restent en place
    const double left = t.align == img::TextContent::Align::Center ? -r.boxW / 2 : t.align == img::TextContent::Align::Right ? -r.boxW : 0;
    const QPointF o = matrixOf(t).map(QPointF(left, -ascent));
    r.m[4] = o.x();
    r.m[5] = o.y();
    return cylinderFrom(t, r);
}

bool hidesText(const img::TextContent& t)
{
    if (!t.box || t.shape || t.vertical) return false; // en vertical, tout le texte est gardé à la conversion
    const auto info = layoutText(t);
    return info->shownLines < static_cast<int>(info->lines.size());
}

std::optional<CutText> cutText(const img::TextContent& t)
{
    if (!t.box || t.shape) return std::nullopt;
    const auto info = layoutText(t);
    if (info->shownLines >= static_cast<int>(info->lines.size())) return std::nullopt;
    const int end = info->shownLines > 0 ? info->lines[static_cast<size_t>(info->shownLines - 1)].end : 0;
    CutText cut{0, 0, static_cast<int>(std::ceil(info->needed - 1e-6)), t.vertical};
    bool lettersLeft = false;
    const QString text = QString::fromStdString(t.text);
    for (qsizetype i = 0; i < text.size();) {
        const bool pair = text[i].isHighSurrogate() && i + 1 < text.size();
        const char32_t c = pair ? QChar::surrogateToUcs4(text[i], text[i + 1]) : text[i].unicode();
        i += pair ? 2 : 1;
        ++cut.characters;
        if (i <= end) ++cut.drawn;
        // Espaces, fins de ligne, et caractères sans largeur
        else lettersLeft |= !QChar::isSpace(c) && QChar::category(c) != QChar::Other_Control && !(c >= 0x200B && c <= 0x200D) && c != 0x2060 && c != 0xFEFF;
    }
    return lettersLeft ? std::optional(cut) : std::nullopt;
}

img::TextContent toDynamicBlock(const img::TextContent& t)
{
    if (t.onPath() || (t.box && t.dynamic && t.dynamic->layout == img::DynamicText::Layout::Block)) return t;
    img::TextContent r = toParagraphText(t);
    if (!r.dynamic || r.dynamic->layout != img::DynamicText::Layout::Block) r.dynamic = img::DynamicText{};
    return r;
}

img::TextContent withDynamicSpacing(const img::TextContent& t, const img::DynamicText& next)
{
    img::TextContent r = t;
    // Le cadre devient aussi haut que le bloc ; en vertical aussi large, son bord droit restant en place. Une forme reste
    if (const auto extent = t.shape ? std::nullopt : blockExtent(t, next); extent && std::isfinite(*extent)) {
        double& size = t.vertical ? r.boxW : r.boxH;
        const double to = std::max(1.0, *extent);
        if (std::abs(size - to) > 0.01) {
            if (t.vertical) {
                const auto [x, y] = t.map(size - to, 0);
                r.m[4] = x;
                r.m[5] = y;
            }
            size = to;
        }
    }
    r.dynamic = next;
    return r;
}

img::TextContent toPointText(const img::TextContent& given)
{
    if (!given.box || given.shape) return given;
    // Le texte dynamique finit avec son cadre. Les lignes d'un bloc aussi : seuls restent les retours tapés, et tout le texte
    img::TextContent t = given;
    t.dynamic.reset();
    const bool block = given.drawsBlock();
    const auto info = layoutText(t);
    img::TextContent r = t;
    // Les retours à la ligne automatiques deviennent des retours forcés, à la place de l'espace où la ligne se coupe ; les
    // lignes qui sortaient du cadre sont supprimées (PhotoCraft), sauf en texte vertical
    const size_t kept = t.vertical ? info->lines.size() : static_cast<size_t>(info->shownLines);
    const QString typed = QString::fromStdString(t.text); // les chiffres tels que tapés, pas ceux dessinés
    QString text;
    std::vector<int> from; // pour chaque caractère gardé, sa place d'avant : il garde son style
    std::vector<img::ParaStyle> styles{t.firstPara()};
    for (size_t i = 0; i < kept && !block; ++i) {
        const auto& l = info->lines[i];
        if (i > 0) {
            const int end = info->lines[i - 1].end;
            if (l.start > end) text += typed[end]; // fin de paragraphe ou retour forcé : tel quel
            else {
                if (text.endsWith(QLatin1Char(' '))) {
                    text.chop(1);
                    from.pop_back();
                }
                // Le retour d'une ligne repliée de liste ne crée pas un nouvel élément.
                text += t.lists.empty() ? QLatin1Char('\n') : kForcedBreak;
            }
            from.push_back(std::max(0, l.start - 1));
            // Une ligne repliée devient un paragraphe aux réglages de celui d'où elle vient
            if (text.back() == QLatin1Char('\n')) styles.push_back(t.paraAt(static_cast<size_t>(QStringView(typed).left(l.start).count(QLatin1Char('\n')))));
        }
        text += QStringView(typed).mid(l.start, l.end - l.start);
        for (int k = l.start; k < l.end; ++k) from.push_back(k);
    }
    if (!block) r.text = text.toStdString();
    if (!block && !r.lists.empty()) {
        r.lists.resize(std::min(r.lists.size(), r.paragraphAt(r.text.size()) + 1));
        while (!r.lists.empty() && r.lists.back() == img::TextContent::List::None) r.lists.pop_back();
    }
    if (!block && !t.paras.empty()) r.setParaStyles(std::move(styles));
    if (!block && !t.runs.empty()) {
        std::vector<img::CharRun> runs;
        const Span* last = nullptr;
        for (qsizetype k = 0; k < text.size(); ++k)
            if (const Span* s = &info->spanAt(from[static_cast<size_t>(k)]); s != last) {
                runs.push_back({static_cast<size_t>(QStringView(text).left(k).toUtf8().size()), s->style});
                last = s;
            }
        r.setCharRuns(std::move(runs));
    }
    r.box = false;
    // Origine : début de la première ligne de base (texte horizontal) ou haut de la première colonne (vertical)
    QPointF o;
    if (info->lines.empty()) o = QPointF(0, 0);
    else if (t.vertical) o = QPointF(info->lines.front().base - shiftOf(t), 0);
    else {
        const bool centre = t.lastAlign() == img::ParaStyle::Align::Center, right = t.lastAlign() == img::ParaStyle::Align::Right;
        o = QPointF(centre ? t.boxW / 2 : right ? t.boxW : 0, info->lines.front().base + shiftOf(t));
    }
    const QPointF d = matrixOf(t).map(o);
    r.m[4] = d.x();
    r.m[5] = d.y();
    r.boxW = r.boxH = 0;
    return cylinderFrom(t, r);
}

// Ce qu'une plage de police font et de style s prend au-dessus et au-dessous de la ligne de base (PhotoCraft #20136) :
// un demi-cadratin plus la moitié de la hauteur des capitales, et la profondeur du cadre de la police. L'échelle
// verticale les étire ; les lettres, l'interligne, l'exposant et les petites capitales n'y changent rien.
static std::optional<std::pair<double, double>> runReach(const QRawFont& font, const Span& s)
{
    const auto s16 = [](const QByteArray& table, qsizetype at) { return static_cast<double>(qFromBigEndian<qint16>(table.constData() + at)); };
    const QByteArray head = font.fontTable("head"), os2 = font.fontTable("OS/2");
    const double pixels = font.pixelSize(), em = head.size() >= 44 ? qFromBigEndian<quint16>(head.constData() + 18) : 0;
    if (em <= 0 || pixels <= 0) return std::nullopt;
    double cap = os2.size() >= 90 && s16(os2, 0) >= 2 ? s16(os2, 88) / em : 0;
    if (cap <= 0)
        if (const QList<quint32> h = font.glyphIndexesForString(QStringLiteral("H")); !h.isEmpty() && h.front()) cap = -font.boundingRect(h.front()).top() / pixels;
    if (cap <= 0) cap = font.ascent() / pixels * 0.75;
    const double size = s.style.size * (s.style.vscale > 0 ? s.style.vscale / 100.0 : 1);
    const double up = (0.5 + cap / 2) * size + s.shift, down = -s16(head, 38) / em * size - s.shift;
    return std::isfinite(up) && std::isfinite(down) ? std::optional(std::pair{up, down}) : std::nullopt;
}

// Le cadre d'une seule ligne horizontale : l'étendue de ses avances et ce que prennent ses polices ; rien pour plusieurs lignes
static std::optional<QRectF> typeBox(const TextLayoutInfo& info)
{
    if (info.lines.size() != 1) return std::nullopt;
    const auto& l = info.lines.front();
    double right = l.origin;
    for (double c : l.carets) right = std::max(right, c);
    // La plage qui va le plus loin de chaque côté compte (#20136) ; sans mesure de police, la hauteur de la ligne
    std::optional<std::pair<double, double>> reach;
    std::pair<QString, const Span*> last;
    forEachRunGlyph(info, [&](const QRawFont& font, quint32, QPointF, const QString&, const Span& span, double) {
        std::pair<QString, const Span*> run{font.familyName() + font.styleName(), &span};
        if (run == last) return;
        last = std::move(run);
        if (const auto r = runReach(font, span)) reach = reach ? std::pair{std::max(reach->first, r->first), std::max(reach->second, r->second)} : *r;
    });
    const auto [up, down] = reach.value_or(std::pair{l.ascent, l.descent});
    QRectF box(l.origin, l.base - up, right - l.origin, up + down);
    l.forEachExtra([&](const TextLayoutInfo& extra, QPointF at) { box = box.united(extra.bounds.translated(at)); });
    return box.isEmpty() ? std::nullopt : std::optional(box);
}

namespace {
// Le cadre des lettres seules, sans souligné ni barré, et la première ligne de base ; vide sans encre
std::pair<QRectF, double> letterInk(img::TextContent plain)
{
    plain.restyle([](img::CharStyle& s) { s.styles &= static_cast<uint8_t>(~(img::CharStyle::Underline | img::CharStyle::Strikethrough)); });
    const auto info = layoutText(plain);
    if (info->lines.empty()) return {};
    QRectF ink;
    for (const TextGlyph& g : textGlyphs(*info))
        if (const QRectF r = g.path.boundingRect(); !r.isEmpty()) ink = ink.isNull() ? r : ink.united(r);
    return {ink, info->lines.front().base};
}
} // namespace

std::optional<img::CssInk> textCssInk(const img::TextContent& t)
{
    img::TextContent capital;
    capital.text = "H";
    capital.family = t.family;
    capital.size = t.size;
    const auto [ink, baseline] = letterInk(t);
    const auto [cap, capBaseline] = letterInk(capital);
    if (ink.isEmpty() || cap.isEmpty()) return std::nullopt;
    return img::CssInk{{ink.left(), ink.top(), ink.right(), ink.bottom()}, baseline, capBaseline - cap.top()};
}

std::optional<TypeGuides> typeGuides(const img::TextContent& t)
{
    if (t.box || t.shape || t.vertical || t.warped() || t.m[1] != 0 || t.m[2] != 0 || t.m[0] == 0 || t.m[3] == 0) return std::nullopt;
    const auto [ink, baseline] = letterInk(t);
    if (ink.isEmpty()) return std::nullopt;
    const QTransform m = matrixOf(t);
    return TypeGuides{m.mapRect(ink), m.map(QPointF(0, baseline))};
}

std::optional<QRectF> textFrame(const img::TextContent& t, bool alone)
{
    const QTransform m = matrixOf(t);
    if (t.vertical || !m.isInvertible()) return std::nullopt;
    if (t.box) return t.boxW > 0 && t.boxH > 0 ? std::optional(m.mapRect(QRectF(0, 0, t.boxW, t.boxH))) : std::nullopt;
    // Texte de point : une seule ligne, ni tournée, ni inclinée, ni déformée
    const bool upright = t.m[1] == 0 && t.m[2] == 0, quarter = t.m[0] == 0 && t.m[3] == 0;
    if (!alone || (t.text.empty() && t.lists.empty()) || t.warped() || t.shape || !(upright || quarter)) return std::nullopt;
    const auto box = typeBox(*layoutText(t));
    return box ? std::optional(m.mapRect(*box)) : std::nullopt;
}

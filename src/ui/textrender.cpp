#include "textrender.h"

#include "core/warp.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QImage>
#include <QGlyphRun>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>

Q_GUI_EXPORT int qt_defaultDpiY(); // résolution par défaut des polices de Qt (sans surface)

namespace {

// Surface de 72 ppp : une taille en points y vaut autant de pixels, comme dans Photoshop à 72 ppp
QPaintDevice* device72()
{
    static QImage im = [] {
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

// Interlignage : la valeur du panneau Caractère, ou (Auto) 120 % du corps, comme Photoshop
double leadingOf(const img::TextContent& t) { return t.leading > 0 ? t.leading : 1.2 * t.size; }

// Exposant et indice de Photoshop (préférences par défaut) : corps à 58,3 %, ligne de base décalée de 33,3 % du corps
constexpr double kScriptSize = 0.583, kScriptShift = 0.333;

// Décalage de la ligne de base : celui du panneau, plus celui de l'exposant ou de l'indice
double shiftOf(const img::TextContent& t)
{
    double s = t.baselineShift;
    if (t.has(img::TextContent::Superscript)) s += kScriptShift * t.size;
    else if (t.has(img::TextContent::Subscript)) s -= kScriptShift * t.size;
    return s;
}

} // namespace

QString defaultFontFamily()
{
    return QFontInfo(QFontDatabase::systemFont(QFontDatabase::GeneralFont)).family();
}

QFont textFont(const img::TextContent& t)
{
    const QString family = t.family.empty() ? defaultFontFamily() : QString::fromStdString(t.family);
    QFont f = t.style.empty() ? QFont(family) : QFontDatabase::font(family, QString::fromStdString(t.style), 12);
    if (f.family().isEmpty()) f = QFont(family);
    // Corps : échelle verticale, exposant ou indice ; l'échelle horizontale par l'étirement de la police
    double size = t.size * std::max(0.01, t.vscale / 100.0);
    if (t.has(img::TextContent::Superscript) || t.has(img::TextContent::Subscript)) size *= kScriptSize;
    f.setPointSizeF(std::max(0.1, size));
    if (std::abs(t.hscale - t.vscale) > 1e-3) f.setStretch(std::clamp(static_cast<int>(std::lround(100.0 * t.hscale / std::max(0.01f, t.vscale))), 1, 4000));
    f.setLetterSpacing(QFont::AbsoluteSpacing, t.tracking / 1000.0 * t.size); // approche en millièmes de cadratin
    f.setKerning(t.kerning != img::TextContent::Kerning::Zero);
    if (t.has(img::TextContent::AllCaps)) f.setCapitalization(QFont::AllUppercase);
    else if (t.has(img::TextContent::SmallCaps)) f.setCapitalization(QFont::SmallCaps);
    f.setUnderline(t.has(img::TextContent::Underline));
    f.setStrikeOut(t.has(img::TextContent::Strikethrough));
    if (t.has(img::TextContent::FauxItalic)) f.setStyle(QFont::StyleOblique); // penché synthétique si la police n'a pas d'oblique
    // OpenType : les fonctions choisies ; les ligatures standard éteintes sont coupées
    static constexpr QFont::Tag tags[13] = {"liga", "calt", "dlig", "swsh", "onum", "salt", "titl", "ornm", "ordn", "frac", "lnum", "pnum", "tnum"};
    for (int i = 0; i < 13; ++i)
        if (t.openType & (1u << i)) f.setFeature(tags[i], 1);
    if (!t.hasFeature(img::TextContent::Liga)) f.setFeature(tags[0], 0);
    for (int n = 0; n < 20; ++n)
        if (t.stylisticSets & (1u << n)) f.setFeature(QFont::Tag::fromString(QStringLiteral("ss%1").arg(n + 1, 2, 10, QLatin1Char('0'))).value_or(QFont::Tag()), 1);
    f.setStyleStrategy(t.antialias == img::TextContent::AntiAlias::None ? QFont::NoAntialias : QFont::PreferAntialias);
    using AA = img::TextContent::AntiAlias;
    f.setHintingPreference(t.antialias == AA::Windows || t.antialias == AA::WindowsLcd ? QFont::PreferFullHinting
                           : t.antialias == AA::Crisp || t.antialias == AA::Sharp  ? QFont::PreferVerticalHinting
                                                                                   : QFont::PreferNoHinting);
    return f;
}

std::unique_ptr<TextLayoutInfo> layoutText(const img::TextContent& t)
{
    auto info = std::make_unique<TextLayoutInfo>();
    info->text = QString::fromStdString(t.text);
    info->font = textFont(t);
    info->vertical = t.vertical;
    const QFontMetricsF fm(info->font, device72());
    const double leading = leadingOf(t);
    const double shift = shiftOf(t);
    const QStringList paragraphs = info->text.split(QLatin1Char('\n'));
    int offset = 0;
    QRectF bounds;
    if (!t.vertical) {
        double baseline = t.box ? fm.ascent() : 0;
        bool firstParagraph = true;
        for (const QString& para : paragraphs) {
            if (!firstParagraph) baseline += t.spaceBefore; // espace avant, entre deux paragraphes
            firstParagraph = false;
            auto layout = t.tracking != 0 ? std::make_unique<QTextLayout>(para, layoutFont(info->font)) : std::make_unique<QTextLayout>(para, info->font, device72());
            QTextOption opt;
            opt.setWrapMode(t.box ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
            const bool justified = t.box && t.justify != img::TextContent::Justify::None;
            if (justified) opt.setAlignment(Qt::AlignJustify);
            layout->setTextOption(opt);
            if (justified && t.justify == img::TextContent::Justify::All) layout->setFlags(Qt::TextJustificationForced); // dernière ligne comprise
            layout->beginLayout();
            int qtLine = 0;
            for (;;) {
                QTextLine line = layout->createLine();
                if (!line.isValid()) break;
                // Retraits : à gauche (plus celui de première ligne), à droite
                const double left = t.indentLeft + (qtLine == 0 ? t.indentFirst : 0);
                const double room = t.box ? std::max(1.0, t.boxW - left - t.indentRight) : 0;
                line.setLineWidth(t.box ? room : 1e7);
                const bool last = line.textStart() + line.textLength() >= para.size();
                // Ligne justifiée : elle remplit la largeur ; la dernière suit le mode de justification
                const bool fills = justified && (!last || t.justify == img::TextContent::Justify::All);
                const double width = fills ? room : line.naturalTextWidth();
                img::TextContent::Align align = t.align;
                if (justified && last && t.justify != img::TextContent::Justify::All)
                    align = t.justify == img::TextContent::Justify::LastCenter ? img::TextContent::Align::Center
                            : t.justify == img::TextContent::Justify::LastRight ? img::TextContent::Align::Right
                                                                                : img::TextContent::Align::Left;
                if (fills) align = img::TextContent::Align::Left;
                double x = 0;
                switch (align) {
                case img::TextContent::Align::Left: x = left; break;
                case img::TextContent::Align::Center: x = t.box ? left + (room - width) / 2 : -width / 2; break;
                case img::TextContent::Align::Right: x = t.box ? t.boxW - t.indentRight - width : -width - t.indentRight; break;
                }
                line.setPosition(QPointF(x, baseline - shift - line.ascent()));
                TextLayoutInfo::Line l;
                l.start = offset + line.textStart();
                l.end = offset + line.textStart() + line.textLength();
                l.base = baseline - shift;
                l.ascent = line.ascent();
                l.descent = line.descent();
                l.origin = x;
                l.layout = layout.get();
                l.qtLine = qtLine++;
                for (int i = line.textStart(); i <= line.textStart() + line.textLength(); ++i) l.carets.push_back(line.cursorToX(i));
                bounds = bounds.united(QRectF(x, baseline - shift - fm.ascent(), std::max(width, 1.0), fm.ascent() + fm.descent()));
                info->lines.push_back(std::move(l));
                baseline += leading;
            }
            layout->endLayout();
            if (layout->lineCount() == 0) { // paragraphe vide : une ligne vide pour le point d'insertion
                TextLayoutInfo::Line l;
                l.start = l.end = offset;
                l.base = baseline;
                l.ascent = fm.ascent();
                l.descent = fm.descent();
                const double x = t.box ? (t.align == img::TextContent::Align::Center ? t.boxW / 2 : t.align == img::TextContent::Align::Right ? t.boxW : 0) : 0;
                l.origin = x;
                l.carets = {x};
                info->lines.push_back(std::move(l));
                baseline += leading;
            }
            info->layouts.push_back(std::move(layout));
            offset += static_cast<int>(para.size()) + 1;
            baseline += t.spaceAfter; // espace après
        }
    } else {
        // Texte vertical : caractères debout, les uns sous les autres ; colonnes de droite à gauche
        const double advance = fm.height();
        double column = t.box ? t.boxW - leading / 2 : 0;
        for (const QString& para : paragraphs) {
            int i = 0;
            do {
                TextLayoutInfo::Line l;
                l.start = offset + i;
                l.base = column + shift;
                l.ascent = leading / 2;
                l.descent = leading / 2;
                const double top = t.box ? 0 : 0;
                double y = top;
                l.carets.push_back(y);
                while (i < para.size()) {
                    if (t.box && y + advance > t.boxH && y > top) break; // la colonne est pleine
                    const QRectF cell(column + shift - leading / 2, y, leading, advance);
                    info->glyphs.push_back(cell);
                    bounds = bounds.united(cell);
                    y += advance;
                    ++i;
                    l.carets.push_back(y);
                }
                l.end = offset + i;
                l.origin = top;
                // Alignement le long de la colonne : haut, centre, bas
                const double length = y - top, room = t.box ? t.boxH : 0;
                const double shift = t.align == img::TextContent::Align::Left ? 0
                                     : t.align == img::TextContent::Align::Center ? (t.box ? (room - length) / 2 : -length / 2)
                                                                                  : (t.box ? room - length : -length);
                for (double& c : l.carets) c += shift;
                for (size_t g = info->glyphs.size() - static_cast<size_t>(l.end - l.start); g < info->glyphs.size(); ++g) info->glyphs[g].translate(0, shift);
                l.origin += shift;
                if (l.start == l.end) bounds = bounds.united(QRectF(column - leading / 2, l.origin, leading, advance));
                info->lines.push_back(std::move(l));
                column -= leading;
            } while (i < para.size());
            offset += static_cast<int>(para.size()) + 1;
        }
    }
    // Lignes qui tiennent dans le cadre
    info->shownLines = static_cast<int>(info->lines.size());
    if (t.box) {
        QRectF shown;
        int n = 0;
        for (const auto& l : info->lines) {
            const bool fits = t.vertical ? l.base - l.ascent >= -1e-6 : l.base + l.descent <= t.boxH + 1e-6;
            if (!fits && n > 0) break;
            ++n;
        }
        info->shownLines = n;
        // L'encre visible : celle des lignes affichées
        if (!t.vertical) {
            for (int i = 0; i < n; ++i) {
                const auto& l = info->lines[static_cast<size_t>(i)];
                shown = shown.united(QRectF(0, l.base - l.ascent, std::max(t.boxW, 1.0), l.ascent + l.descent));
            }
            bounds = shown;
        }
    }
    info->bounds = bounds;
    return info;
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
    if (info.vertical) return {QPointF(best->base - best->ascent, c), QPointF(best->base + best->descent, c)};
    return {QPointF(c, best->base - best->ascent), QPointF(c, best->base + best->descent)};
}

int hitText(const TextLayoutInfo& info, QPointF p)
{
    if (info.lines.empty()) return 0;
    // La ligne la plus proche, puis le point d'insertion le plus proche
    const TextLayoutInfo::Line* best = nullptr;
    double bestD = 1e300;
    for (const auto& l : info.lines) {
        const double d = info.vertical ? std::abs(p.x() - l.base) : std::abs(p.y() - (l.base - (l.ascent - l.descent) / 2));
        if (d < bestD) {
            bestD = d;
            best = &l;
        }
    }
    const double along = info.vertical ? p.y() : p.x();
    int k = 0;
    double kd = 1e300;
    for (size_t i = 0; i < best->carets.size(); ++i)
        if (const double d = std::abs(best->carets[i] - along); d < kd) {
            kd = d;
            k = static_cast<int>(i);
        }
    return best->start + k;
}

std::vector<QRectF> textRangeRects(const TextLayoutInfo& info, int from, int to)
{
    std::vector<QRectF> out;
    if (from > to) std::swap(from, to);
    for (int n = 0; n < info.shownLines; ++n) { // les lignes masquées d'un cadre trop petit : rien
        const auto& l = info.lines[static_cast<size_t>(n)];
        const int a = std::max(from, l.start), b = std::min(to, l.end);
        if (a >= b) continue;
        const double c0 = l.carets[static_cast<size_t>(a - l.start)], c1 = l.carets[static_cast<size_t>(b - l.start)];
        if (info.vertical) out.emplace_back(QPointF(l.base - l.ascent, std::min(c0, c1)), QPointF(l.base + l.descent, std::max(c0, c1)));
        else out.emplace_back(QPointF(std::min(c0, c1), l.base - l.ascent), QPointF(std::max(c0, c1), l.base + l.descent));
    }
    return out;
}

void paintText(QPainter& painter, const img::TextContent& t, const TextLayoutInfo& info, const QColor* color)
{
    const QColor c = color ? *color : QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
    painter.setRenderHint(QPainter::TextAntialiasing, t.antialias != img::TextContent::AntiAlias::None);
    painter.setRenderHint(QPainter::Antialiasing, t.antialias != img::TextContent::AntiAlias::None);
    painter.setPen(c);
    painter.setFont(info.font);
    if (!info.vertical) {
        // Texte de paragraphe : seules les lignes qui tiennent dans le cadre
        const bool clip = info.shownLines < static_cast<int>(info.lines.size());
        if (clip) {
            painter.save();
            const auto& last = info.lines[static_cast<size_t>(std::max(0, info.shownLines - 1))];
            painter.setClipRect(QRectF(-1e6, -1e6, 2e6, 1e6 + (info.shownLines > 0 ? last.base + last.descent : 0)), Qt::IntersectClip);
        }
        for (const auto& layout : info.layouts) {
            QTextLayout::FormatRange all;
            all.start = 0;
            all.length = static_cast<int>(layout->text().size());
            all.format.setForeground(c);
            // Faux gras : le contour des caractères épaissi, comme Photoshop
            if (t.has(img::TextContent::FauxBold)) all.format.setTextOutline(QPen(c, std::max(0.5, t.size * 0.04)));
            layout->draw(&painter, QPointF(0, 0), {all});
        }
        if (clip) painter.restore();
        return;
    }
    // Vertical : chaque caractère centré dans sa case
    const QFontMetricsF fm(info.font, device72());
    size_t g = 0;
    int n = 0;
    for (const auto& l : info.lines) {
        if (n++ >= info.shownLines) break;
        for (int i = l.start; i < l.end && g < info.glyphs.size(); ++i, ++g) {
            const QRectF cell = info.glyphs[g];
            const QString ch = info.text.mid(i, 1);
            painter.drawText(QPointF(cell.center().x() - fm.horizontalAdvance(ch) / 2, cell.top() + fm.ascent()), ch);
        }
    }
}

namespace {

// Contours des caractères des lignes visibles, dans l'espace du texte (un tracé par caractère), puis soulignés et
// barrés
void forEachGlyph(const img::TextContent& t, const TextLayoutInfo& info, const std::function<void(const QPainterPath&)>& fn)
{
    const QFontMetricsF fm(info.font, device72());
    if (!info.vertical) {
        const double lastBase = info.shownLines > 0 ? info.lines[static_cast<size_t>(info.shownLines - 1)].base : -1e300;
        for (const auto& layout : info.layouts)
            for (const QGlyphRun& run : layout->glyphRuns()) {
                const QRawFont font = run.rawFont();
                const QList<quint32> glyphs = run.glyphIndexes();
                const QList<QPointF> positions = run.positions();
                for (qsizetype g = 0; g < glyphs.size(); ++g) {
                    if (positions[g].y() > lastBase + 0.5) continue;
                    QPainterPath p = font.pathForGlyph(glyphs[g]);
                    if (!p.isEmpty()) fn(p.translated(positions[g]));
                }
            }
        int n = 0;
        for (const auto& l : info.lines) {
            if (n++ >= info.shownLines || l.carets.size() < 2) break;
            const double x0 = l.carets.front(), x1 = l.carets.back(); // cursorToX compte déjà la position de la ligne
            const double w = std::max(0.5, fm.lineWidth());
            QPainterPath p;
            if (t.has(img::TextContent::Underline)) p.addRect(QRectF(x0, l.base + fm.underlinePos(), x1 - x0, w));
            if (t.has(img::TextContent::Strikethrough)) p.addRect(QRectF(x0, l.base - fm.strikeOutPos(), x1 - x0, w));
            if (!p.isEmpty()) fn(p);
        }
        return;
    }
    size_t g = 0;
    int n = 0;
    for (const auto& l : info.lines) {
        if (n++ >= info.shownLines) break;
        for (int i = l.start; i < l.end && g < info.glyphs.size(); ++i, ++g) {
            const QRectF cell = info.glyphs[g];
            const QString ch = info.text.mid(i, 1);
            QPainterPath p;
            p.addText(QPointF(cell.center().x() - fm.horizontalAdvance(ch) / 2, cell.top() + fm.ascent()), info.font, ch);
            if (!p.isEmpty()) fn(p);
        }
    }
}

// Déformation du texte (Texte › Déformer le texte) sur la boîte de ses lignes ; rien si elle ne change rien
std::optional<img::Warp> textWarp(const img::TextContent& t, const TextLayoutInfo& info)
{
    if (!t.warped() || info.bounds.isEmpty()) return std::nullopt;
    img::Warp w;
    w.style = static_cast<img::WarpStyle>(t.warpStyle);
    w.bend = t.warpBend;
    w.hDistort = t.warpHDistort;
    w.vDistort = t.warpVDistort;
    w.vertical = t.warpVertical;
    w.bounds = {info.bounds.left(), info.bounds.top(), info.bounds.right(), info.bounds.bottom()};
    if (w.isIdentity()) return std::nullopt;
    return w;
}

// Un contour passé par la déformation : aplati, ses segments recoupés (step au plus) pour que les droites se courbent
QPainterPath warpPath(const QPainterPath& path, const img::Warp& w, double step)
{
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    const auto map = [&w](QPointF p) {
        const auto [x, y] = w.map(p.x(), p.y());
        return QPointF(x, y);
    };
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

// Couverture des bords selon le lissage (courbes de PhotoCraft) : Léger tel quel, Fort plus épais, Précis et Net
// (et les deux lissages Windows) plus fins ; im est prémultipliée, d'une seule couleur
void applyCoverage(QImage& im, img::TextContent::AntiAlias mode)
{
    using AA = img::TextContent::AntiAlias;
    if (mode == AA::None || mode == AA::Smooth) return;
    const double gamma = mode == AA::Strong ? 0.55 : mode == AA::Crisp ? 1.35 : 2.2;
    uint8_t lut[256];
    for (int a = 0; a < 256; ++a) lut[a] = static_cast<uint8_t>(std::lround(255.0 * std::pow(a / 255.0, gamma)));
    for (int y = 0; y < im.height(); ++y) {
        uchar* p = im.scanLine(y);
        for (int x = 0; x < im.width(); ++x, p += 4) {
            const int a = p[3];
            if (a == 0 || a == 255) continue;
            const int b = lut[a];
            for (int k = 0; k < 3; ++k) p[k] = static_cast<uchar>(p[k] * b / a);
            p[3] = static_cast<uchar>(b);
        }
    }
}

// Rendu de t sur une image qui couvre ses pixels dans le document ; origin : son coin
QImage renderText(const img::TextContent& t, QPoint& origin, const QColor* color = nullptr)
{
    const auto info = layoutText(t);
    if (info->text.isEmpty()) return {};
    const QTransform m = matrixOf(t);
    if (const auto w = textWarp(t, *info)) {
        // Texte déformé : les contours des caractères déformés, remplis
        QPainterPath all;
        all.setFillRule(Qt::WindingFill);
        const double step = std::max(0.25, t.size * 0.04);
        forEachGlyph(t, *info, [&](const QPainterPath& g) { all.addPath(warpPath(g, *w, step)); });
        const double bold = t.has(img::TextContent::FauxBold) ? std::max(0.5, t.size * 0.04) : 0;
        const QRect area = m.mapRect(all.boundingRect().adjusted(-2 - bold, -2 - bold, 2 + bold, 2 + bold)).toAlignedRect();
        if (area.isEmpty() || static_cast<qint64>(area.width()) * area.height() > 400'000'000LL) return {};
        QImage im(area.size(), QImage::Format_RGBA8888_Premultiplied);
        im.fill(Qt::transparent);
        QPainter p(&im);
        p.setRenderHint(QPainter::Antialiasing, t.antialias != img::TextContent::AntiAlias::None);
        p.setTransform(m * QTransform::fromTranslate(-area.x(), -area.y()));
        const QColor c = color ? *color : QColor::fromRgbF(t.color[0], t.color[1], t.color[2]);
        p.fillPath(all, c);
        if (bold > 0) p.strokePath(all, QPen(c, bold));
        p.end();
        applyCoverage(im, t.antialias);
        origin = area.topLeft();
        return im;
    }
    // Marge pour l'italique et les jambages
    const QRectF ink = info->bounds.adjusted(-t.size * 0.5, -t.size * 0.25, t.size * 0.5, t.size * 0.25);
    const QRect area = m.mapRect(ink).toAlignedRect();
    if (area.isEmpty() || static_cast<qint64>(area.width()) * area.height() > 400'000'000LL) return {};
    QImage im(area.size(), QImage::Format_RGBA8888_Premultiplied);
    im.setDotsPerMeterX(2835);
    im.setDotsPerMeterY(2835);
    im.fill(Qt::transparent);
    QPainter p(&im);
    p.setTransform(m * QTransform::fromTranslate(-area.x(), -area.y()));
    paintText(p, t, *info, color);
    p.end();
    applyCoverage(im, t.antialias);
    origin = area.topLeft();
    return im;
}

} // namespace

void renderTextLayer(img::Layer& layer)
{
    if (!layer.text) return;
    layer.pixels = img::TileBuffer();
    layer.x = layer.y = 0;
    QPoint o;
    const QImage im = renderText(*layer.text, o);
    if (im.isNull()) return;
    layer.pixels.writeRect({o.x(), o.y(), im.width(), im.height()}, im.constBits(), im.bytesPerLine());
    layer.pixels.pruneEmpty();
}

img::Mask textMask(const img::TextContent& t, int width, int height)
{
    QPoint o;
    const QColor white(Qt::white);
    const QImage im = renderText(t, o, &white);
    std::vector<uint8_t> v(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    for (int y = 0; y < im.height(); ++y) {
        const int dy = o.y() + y;
        if (dy < 0 || dy >= height) continue;
        const uchar* line = im.constScanLine(y);
        for (int x = 0; x < im.width(); ++x) {
            const int dx = o.x() + x;
            if (dx >= 0 && dx < width) v[static_cast<size_t>(dy) * static_cast<size_t>(width) + static_cast<size_t>(dx)] = line[x * 4 + 3];
        }
    }
    return img::Mask::fromBytes(width, height, v.data(), width);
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
        const double step = std::max(0.25, t.size * 0.04);
        forEachGlyph(t, *info, [&](const QPainterPath& g) { appendOutline(warpPath(g, *w, step), m, out); });
        return out;
    }
    if (!info->vertical) {
        // Lignes masquées d'un cadre trop petit : pas de contours
        const double lastBase = info->shownLines > 0 ? info->lines[static_cast<size_t>(info->shownLines - 1)].base : -1e300;
        for (const auto& layout : info->layouts)
            for (const QGlyphRun& run : layout->glyphRuns()) {
                const QRawFont font = run.rawFont();
                const QList<quint32> glyphs = run.glyphIndexes();
                const QList<QPointF> positions = run.positions();
                for (qsizetype g = 0; g < glyphs.size(); ++g) {
                    if (positions[g].y() > lastBase + 0.5) continue;
                    QPainterPath p = font.pathForGlyph(glyphs[g]);
                    if (p.isEmpty()) continue;
                    appendOutline(p, QTransform::fromTranslate(positions[g].x(), positions[g].y()) * m, out);
                }
            }
        return out;
    }
    // Vertical : chaque caractère dans sa case
    const QFontMetricsF fm(info->font, device72());
    size_t g = 0;
    int n = 0;
    for (const auto& l : info->lines) {
        if (n++ >= info->shownLines) break;
        for (int i = l.start; i < l.end && g < info->glyphs.size(); ++i, ++g) {
            const QRectF cell = info->glyphs[g];
            const QString ch = info->text.mid(i, 1);
            QPainterPath p;
            p.addText(QPointF(cell.center().x() - fm.horizontalAdvance(ch) / 2, cell.top() + fm.ascent()), info->font, ch);
            appendOutline(p, m, out);
        }
    }
    return out;
}

img::TextContent toParagraphText(const img::TextContent& t)
{
    if (t.box) return t;
    const auto info = layoutText(t);
    img::TextContent r = t;
    const QFontMetricsF fm(info->font, device72());
    const QRectF b = info->bounds.isEmpty() ? QRectF(0, -fm.ascent(), t.size, fm.height()) : info->bounds;
    // Le cadre entoure le texte, avec un peu de place pour que les lignes ne reviennent pas à la ligne
    r.box = true;
    r.boxW = b.width() + t.size * 0.5;
    r.boxH = b.height() + t.size * 0.5;
    double left = b.left();
    if (!t.vertical && t.align == img::TextContent::Align::Center) left = b.center().x() - r.boxW / 2;
    else if (!t.vertical && t.align == img::TextContent::Align::Right) left = b.right() - r.boxW;
    const double top = t.vertical ? b.top() : -fm.ascent();
    const QPointF o = matrixOf(t).map(QPointF(t.vertical ? b.right() - r.boxW + t.size * 0.25 : left, top));
    r.m[4] = o.x();
    r.m[5] = o.y();
    return r;
}

img::TextContent toPointText(const img::TextContent& t)
{
    if (!t.box) return t;
    const auto info = layoutText(t);
    img::TextContent r = t;
    // Les retours à la ligne automatiques deviennent des retours forcés
    QString text;
    for (size_t i = 0; i < info->lines.size(); ++i) {
        const auto& l = info->lines[i];
        QString part = info->text.mid(l.start, l.end - l.start);
        while (part.endsWith(QLatin1Char('\n'))) part.chop(1);
        if (i > 0) text += QLatin1Char('\n');
        text += t.vertical ? part : part.trimmed().isEmpty() ? part : part.endsWith(QLatin1Char(' ')) ? part.chopped(1) : part;
    }
    r.text = text.toStdString();
    r.box = false;
    // Origine : début de la première ligne de base (texte horizontal) ou haut de la première colonne (vertical)
    QPointF o;
    if (info->lines.empty()) o = QPointF(0, 0);
    else if (t.vertical) o = QPointF(info->lines.front().base, 0);
    else {
        const double x = t.align == img::TextContent::Align::Left ? 0 : t.align == img::TextContent::Align::Center ? t.boxW / 2 : t.boxW;
        o = QPointF(x, info->lines.front().base);
    }
    const QPointF d = matrixOf(t).map(o);
    r.m[4] = d.x();
    r.m[5] = d.y();
    r.boxW = r.boxH = 0;
    return r;
}

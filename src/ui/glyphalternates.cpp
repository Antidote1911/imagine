#include "glyphalternates.h"

#include "opentype.h"
#include "textrender.h"

#include <QMouseEvent>
#include <QPainter>
#include <QRawFont>
#include <QTextLayout>

std::vector<GlyphForm> glyphAlternates(const img::CharStyle& style, const QString& ch)
{
    std::vector<GlyphForm> out;
    const QList<uint> codes = ch.toUcs4();
    if (codes.size() != 1) return out;
    img::CharStyle plain = style;
    plain.openType = img::CharStyle::Calt;
    plain.stylisticSets = 0;
    plain.styles = 0;
    plain.alternate.reset();
    const QRawFont font = QRawFont::fromFont(textFont(plain, img::TextContent::AntiAlias::Smooth, false));
    for (const FontGlyph& g : characterAlternates(font, codes.front())) {
        plain.alternate = g.alternate();
        QTextLayout layout(ch, textFont(plain, img::TextContent::AntiAlias::Smooth, false));
        layout.beginLayout();
        layout.createLine();
        layout.endLayout();
        const QList<QGlyphRun> runs = layout.glyphRuns();
        if (runs.size() != 1 || runs.first().glyphIndexes().isEmpty()) continue;
        if (!runs.first().rawFont().pathForGlyph(runs.first().glyphIndexes().first()).isEmpty()) out.push_back({runs.first(), *plain.alternate});
    }
    return out;
}

GlyphAlternatesFlyout::GlyphAlternatesFlyout(std::vector<GlyphForm> glyphs, bool picks, QWidget* parent) : QFrame(parent), glyphs_(std::move(glyphs)), picks_(picks)
{
    setObjectName(QStringLiteral("glyphAlternates"));
    setAccessibleName(tr("Variantes de glyphes"));
    setFocusPolicy(Qt::NoFocus); // le clavier reste au texte
    setCursor(picks ? Qt::PointingHandCursor : Qt::ArrowCursor);
    const int columns = std::min(count(), kColumns), rows = (count() + kColumns - 1) / kColumns;
    resize(columns * kCell + 8, rows * kCell + 8);
}

void GlyphAlternatesFlyout::mousePressEvent(QMouseEvent* e)
{
    e->accept(); // le texte dessous garde sa sélection
    if (!picks_ || e->button() != Qt::LeftButton) return;
    for (int i = 0; i < count(); ++i)
        if (cell(i).contains(e->position().toPoint())) return emit picked(glyphs_[static_cast<size_t>(i)].alternate);
}

void GlyphAlternatesFlyout::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor(0x45, 0x45, 0x4b));
    p.setBrush(QColor(0x2b, 0x2b, 0x2f));
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::white);
    for (int i = 0; i < count(); ++i) {
        const QRectF cell(this->cell(i));
        const QGlyphRun& run = glyphs_[static_cast<size_t>(i)].glyph;
        QPainterPath path;
        for (qsizetype k = 0; k < run.glyphIndexes().size(); ++k)
            path.addPath(run.rawFont().pathForGlyph(run.glyphIndexes()[k]).translated(run.positions()[k]));
        const QRectF ink = path.boundingRect();
        const double em = std::max({run.rawFont().pixelSize(), ink.width(), ink.height()}), scale = em > 0 ? (kCell - 14) / em : 1;
        p.save();
        p.translate(cell.center());
        p.scale(scale, scale);
        p.translate(-ink.center());
        p.drawPath(path);
        p.restore();
    }
}

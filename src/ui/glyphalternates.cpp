#include "glyphalternates.h"

#include "textrender.h"

#include <QPainter>
#include <QSet>
#include <QTextLayout>

std::vector<QGlyphRun> glyphAlternates(const img::CharStyle& style, const QString& ch)
{
    // Qt met le caractère en forme avec une fonction à la fois : un autre glyphe est une variante
    img::CharStyle plain = style;
    plain.openType = 0;
    plain.stylisticSets = 0;
    plain.styles = 0;
    const QFont base = textFont(plain, img::TextContent::AntiAlias::Smooth, false);
    const auto shape = [&ch](const QFont& font) {
        QTextLayout layout(ch, font);
        layout.beginLayout();
        layout.createLine();
        layout.endLayout();
        const QList<QGlyphRun> runs = layout.glyphRuns();
        return runs.size() == 1 ? runs.first() : QGlyphRun();
    };
    QSet<QList<quint32>> seen{shape(base).glyphIndexes()};
    std::vector<QGlyphRun> out;
    // Vrai si la fonction donne un glyphe de plus
    const auto take = [&](const char* tag, quint32 value) {
        QFont font = base;
        font.setFeature(*QFont::Tag::fromString(QLatin1String(tag)), value);
        const QGlyphRun run = shape(font);
        if (run.glyphIndexes().isEmpty() || seen.contains(run.glyphIndexes())) return false;
        seen.insert(run.glyphIndexes());
        if (!run.rawFont().pathForGlyph(run.glyphIndexes().first()).isEmpty()) out.push_back(run); // une espace n'a rien à montrer
        return true;
    };
    for (const char* tag : {"aalt", "salt"})
        for (quint32 value = 1; value <= 64 && take(tag, value); ++value) {}
    for (int n = 1; n <= 20; ++n) take(qPrintable(QStringLiteral("ss%1").arg(n, 2, 10, QLatin1Char('0'))), 1);
    return out;
}

GlyphAlternatesFlyout::GlyphAlternatesFlyout(std::vector<QGlyphRun> glyphs, QWidget* parent) : QFrame(parent), glyphs_(std::move(glyphs))
{
    setObjectName(QStringLiteral("glyphAlternates"));
    setAccessibleName(tr("Variantes de glyphes"));
    setFocusPolicy(Qt::NoFocus); // le clavier reste au texte
    setCursor(Qt::ArrowCursor);
    const int columns = std::min(count(), kColumns), rows = (count() + kColumns - 1) / kColumns;
    resize(columns * kCell + 8, rows * kCell + 8);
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
        const QRectF cell(4 + i % kColumns * kCell, 4 + i / kColumns * kCell, kCell, kCell);
        const QGlyphRun& run = glyphs_[static_cast<size_t>(i)];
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

// Affichage › Comparer avec l'original (PhotoCraft crates/ui-egui/src/canvas/compare_split.rs, #28252) : à gauche d'une ligne,
// l'image telle qu'elle a été ouverte ; à droite, l'image courante. La ligne garde sa place à l'écran quand la vue bouge.
// L'image d'origine suit les changements du canevas par l'homographie de Document::fromOpened, qu'annuler rend aussi.
#include "canvaswidget.h"

#include "session.h"
#include "core/colormanage.h"

#include <QPainter>
#include <QSettings>

#include <algorithm>
#include <cmath>
#include <functional>

QBrush checkerBrush();
void paintOverChecker(QPainter& p, const QRectF& visible, QPointF origin, const std::function<void(QPainter&)>& paint);

namespace {

constexpr double kReach = 8;               // de chaque côté de la ligne, en pixels d'écran
constexpr double kMostPixels = 64'000'000; // une image plus grande est gardée réduite

// Le document composé, réduit d'un facteur entier au besoin, par bandes
QImage picture(const img::Document& doc, const img::DisplayFilter& filter)
{
    const int k = std::max(1, static_cast<int>(std::ceil(std::sqrt(double(doc.width()) * doc.height() / kMostPixels))));
    const QSize size((doc.width() + k - 1) / k, (doc.height() + k - 1) / k);
    QImage out(size, QImage::Format_RGBA8888_Premultiplied);
    if (out.isNull()) return {};
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const int band = 512 * k;
    for (int y = 0; y < doc.height(); y += band) {
        const img::Rect r{0, y, doc.width(), std::min(band, doc.height() - y)};
        QImage part(r.w, r.h, QImage::Format_RGBA8888_Premultiplied);
        if (part.isNull()) return {};
        part.fill(Qt::transparent);
        doc.composite(r, part.bits(), part.bytesPerLine());
        if (filter) filter(part.bits(), part.width(), part.height(), part.bytesPerLine());
        if (k == 1) p.drawImage(0, y, part);
        else p.drawImage(QRectF(0, double(y) / k, double(r.w) / k, double(r.h) / k), part);
    }
    return out;
}

} // namespace

bool CanvasWidget::canCompare() const
{
    const img::Document& doc = session_->doc();
    return doc.fromOpened && session_->opened().width() > 0 && !hasUnfinishedEdit() && drag_ == Drag::None &&
           std::ranges::none_of(doc.layers(), [](const img::Layer& l) { return bool(l.artboard); });
}

bool CanvasWidget::startCompare()
{
    if (compare_ || !canCompare()) return false;
    Compare c;
    c.before = picture(session_->opened(), img::displayFilter(session_->opened().color, viewColor_));
    if (c.before.isNull()) return false;
    for (int y = 0; y < c.before.height() && !c.clear; ++y) {
        const uchar* line = c.before.constScanLine(y);
        for (int x = 0; x < c.before.width() && !c.clear; ++x) c.clear = line[4 * x + 3] != 255;
    }
    c.view = compareShown();
    c.at = compareCentre(c.view);
    compare_ = std::move(c);
    update();
    return true;
}

double CanvasWidget::compareCentre(CompareView view) const
{
    // Au milieu de l'image, si elle s'y voit
    const QPointF centre = viewRotation().map(fromDoc(QPointF(session_->doc().width(), session_->doc().height()) / 2));
    return std::clamp(view == CompareView::TopBottom ? centre.y() / std::max(height(), 1) : centre.x() / std::max(width(), 1), 0.0, 1.0);
}

CanvasWidget::CompareView CanvasWidget::compareView()
{
    return static_cast<CompareView>(std::clamp(QSettings().value(QStringLiteral("compare/view"), 0).toInt(), 0, 2));
}

bool CanvasWidget::compareConverted() const
{
    const img::PixelFormat &now = session_->doc().color.format, &was = session_->opened().color.format;
    return now.mode != was.mode || now.sample != was.sample;
}

bool CanvasWidget::compareSplits() const
{
    const img::ColorMode mode = session_->doc().color.format.mode;
    return !compareConverted() && mode != img::ColorMode::Indexed && mode != img::ColorMode::Bitmap;
}

void CanvasWidget::setCompareView(CompareView view)
{
    if (!compareSplits()) return; // sans choix, rien n'est retenu
    QSettings().setValue(QStringLiteral("compare/view"), static_cast<int>(view));
    if (!compare_ || compare_->view == view) return;
    compare_->view = view;
    compare_->at = compareCentre(view);
    updateCursorShape();
    update();
}

void CanvasWidget::endCompare()
{
    if (!compare_) return;
    compare_.reset();
    updateCursorShape();
    update();
}

void CanvasWidget::setComparePosition(double share)
{
    if (!compare_) return;
    compare_->at = std::clamp(share, 0.0, 1.0);
    update();
}

bool CanvasWidget::compareLineAt(QPointF widgetPos) const
{
    if (!compare_ || compare_->view == CompareView::Single) return false;
    return compare_->view == CompareView::TopBottom ? std::abs(widgetPos.y() - compare_->at * height()) <= kReach : std::abs(widgetPos.x() - compare_->at * width()) <= kReach;
}

void CanvasWidget::paintCompare(QPainter& p)
{
    if (!compare_) return;
    const img::Document& doc = session_->doc();
    if (doc.fromOpened) {
        const std::array<double, 9>& m = *doc.fromOpened;
        const QImage& before = compare_->before;
        const QTransform kept = QTransform::fromScale(double(session_->opened().width()) / before.width(), double(session_->opened().height()) / before.height());
        const QTransform toDocument(m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]);
        const QRectF frame(fromDoc(QPointF(0, 0)), fromDoc(QPointF(doc.width(), doc.height())));
        p.save();
        const bool level = compare_->view == CompareView::TopBottom;
        if (compare_->view != CompareView::Single) p.setClipRect(QRectF(0, 0, level ? width() : compare_->at * width(), level ? compare_->at * height() : height()), Qt::IntersectClip);
        p.setTransform(viewRotation(), true);
        p.setClipRect(frame, Qt::IntersectClip);
        p.setBrushOrigin(frame.topLeft());
        p.fillRect(frame, checkerBrush());
        p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 1 || !toDocument.isAffine() || toDocument.isRotating());
        const QPointF origin = fromDoc(QPointF(0, 0)), unit = fromDoc(QPointF(1, 1)) - origin;
        const auto paint = [&](QPainter& q) {
            q.setTransform(kept * toDocument * QTransform(unit.x(), 0, 0, unit.y(), origin.x(), origin.y()) * q.transform());
            q.drawImage(0, 0, before);
        };
        // Ses pixels transparents se mêlent au damier comme ceux du canevas (PhotoCraft #28255)
        const QRectF visible = frame.intersected(viewRotation().inverted().mapRect(QRectF(rect())));
        if (!compare_->clear) paint(p);
        else if (!visible.isEmpty()) paintOverChecker(p, visible, frame.topLeft(), paint);
        p.restore();
    }
    if (compare_->view == CompareView::Single) return;
    // La ligne de niveau est la ligne droite, tournée d'un quart de tour
    const bool level = compare_->view == CompareView::TopBottom;
    const double x = level ? 0 : std::round(compare_->at * width()), length = level ? width() : height();
    p.save();
    if (level) {
        p.translate(0, std::round(compare_->at * height()));
        p.rotate(-90);
    }
    p.fillRect(QRectF(x - 1.5, 0, 3, length), QColor(0, 0, 0, 110));
    p.fillRect(QRectF(x - 0.5, 0, 1, length), Qt::white);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    p.setBrush(Qt::white);
    const QPointF grip(x, length / 2.0);
    p.drawEllipse(grip, 9, 9);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(60, 60, 60));
    for (const double side : {-1.0, 1.0}) p.drawPolygon(QPolygonF{{grip + QPointF(side * 6, 0), grip + QPointF(side * 2, -3.5), grip + QPointF(side * 2, 3.5)}});
    p.restore();
}

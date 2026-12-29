// Affichage › Comparer avec l'original (PhotoCraft crates/ui-egui/src/canvas/compare_split.rs, #28252) : à gauche d'une ligne,
// l'image telle qu'elle a été ouverte ; à droite, l'image courante. La ligne garde sa place à l'écran quand la vue bouge.
// L'image d'origine suit les changements du canevas par l'homographie de Document::fromOpened, qu'annuler rend aussi.
#include "canvaswidget.h"

#include "session.h"
#include "core/channels.h"
#include "core/colormanage.h"
#include "core/geometry.h"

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
QImage picture(const img::Document& doc, const img::ViewColor& view)
{
    // Aperçu 32 bits : l'exposition se règle sur les valeurs exactes, comme dans la vue
    const bool exposed = doc.color.format.sample == img::SampleType::F32 && !view.hdr.identity() && img::viewIsPlain(doc);
    img::ViewColor plain = view;
    if (exposed) plain.hdr = {};
    const img::DisplayFilter filter = img::displayFilter(doc.color, plain);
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
        if (exposed) img::compositeExposed(doc, view.hdr, r, part.bits(), part.bytesPerLine());
        else img::compositeView(doc, r, part.bits(), part.bytesPerLine()); // les couches montrées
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
    c.view = compareShown();
    c.at = compareCentre(c.view);
    compare_ = std::move(c);
    refreshCompared();
    if (compare_->before.isNull()) {
        compare_.reset();
        return false;
    }
    update();
    return true;
}

// L'original, vu comme l'image courante : épreuve, couleurs non imprimables, aperçu 32 bits et couches montrées ; ses styles et ses
// textes sont refaits à la nouvelle taille (PhotoCraft #28255)
void CanvasWidget::refreshCompared()
{
    Compare& c = *compare_;
    const img::Document &now = session_->doc(), &was = session_->opened();
    std::vector<bool> alphas;
    if (!compareConverted())
        for (const auto& channel : now.channels) alphas.push_back(channel.visible);
    const auto colors = compareConverted() ? was.colorShown : now.colorShown;
    if (!c.before.isNull() && c.viewColor == viewColor_ && c.colors == colors && c.alphas == alphas) return;
    c.viewColor = viewColor_;
    c.colors = colors;
    c.alphas = alphas;
    img::Document doc = was;
    doc.colorShown = colors;
    doc.maskView = 0;
    for (size_t i = 0; i < doc.channels.size(); ++i) doc.channels[i].visible = i < alphas.size() && alphas[i];
    const auto& size = now.openedSize;
    const double w = std::round(was.width() * size.x), h = std::round(was.height() * size.y);
    if ((w != was.width() || h != was.height()) && w >= 1 && h >= 1 && w * h <= kMostPixels)
        img::resizeDocument(doc, static_cast<int>(w), static_cast<int>(h), static_cast<img::Resample>(size.method), size.scaleStyles, size.noise);
    c.before = picture(doc, viewColor_);
    c.clear = false;
    for (int y = 0; y < c.before.height() && !c.clear; ++y) {
        const uchar* line = c.before.constScanLine(y);
        for (int x = 0; x < c.before.width() && !c.clear; ++x) c.clear = line[4 * x + 3] != 255;
    }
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

// Les touches de la ligne, une fois saisie : flèches selon sa pose, 1 % de la vue, 10 % avec Maj ou Page ; Début et Fin aux bords
bool CanvasWidget::compareKey(const QKeyEvent& e)
{
    if (!compare_ || !compare_->focus || compareDrag_ || drag_ != Drag::None || compare_->view == CompareView::Single || (e.modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier))) return false;
    const bool level = compare_->view == CompareView::TopBottom;
    const double step = e.modifiers() & Qt::ShiftModifier ? 0.1 : 0.01, at = compare_->at;
    switch (e.key()) {
    case Qt::Key_Right: if (!level) setComparePosition(at + step); return true;
    case Qt::Key_Left: if (!level) setComparePosition(at - step); return true;
    case Qt::Key_Down: if (level) setComparePosition(at + step); return true;
    case Qt::Key_Up: if (level) setComparePosition(at - step); return true;
    case Qt::Key_PageDown: setComparePosition(level ? at + 0.1 : at - 0.1); return true;
    case Qt::Key_PageUp: setComparePosition(level ? at - 0.1 : at + 0.1); return true;
    case Qt::Key_Home: setComparePosition(0); return true;
    case Qt::Key_End: setComparePosition(1); return true;
    default: return false;
    }
}

void CanvasWidget::paintCompare(QPainter& p)
{
    if (!compare_) return;
    const img::Document& doc = session_->doc();
    refreshCompared();
    if (doc.fromOpened && !compare_->before.isNull()) {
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
        p.setRenderHint(QPainter::SmoothPixmapTransform, !fullPixels() || !toDocument.isAffine() || toDocument.isRotating());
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
    p.setPen(compare_->focus ? QPen(palette().color(QPalette::Highlight), 2) : QPen(QColor(0, 0, 0, 160), 1));
    p.setBrush(Qt::white);
    const QPointF grip(x, length / 2.0);
    p.drawEllipse(grip, 9, 9);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(60, 60, 60));
    for (const double side : {-1.0, 1.0}) p.drawPolygon(QPolygonF{{grip + QPointF(side * 6, 0), grip + QPointF(side * 2, -3.5), grip + QPointF(side * 2, 3.5)}});
    p.restore();
}

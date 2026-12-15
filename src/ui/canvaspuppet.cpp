// Edition › Déformation de la marionnette sur le canevas, comme dans Photoshop : un clic sur le maillage pose une
// épingle, glisser déplace les épingles choisies (Maj + clic en ajoute une au choix), Alt + clic sur une épingle la
// supprime, Alt + glisser près de l'épingle choisie la fait tourner (rotation fixe). Suppr retire les épingles
// choisies, les flèches les déplacent. Entrée valide, Échap annule ; Ctrl+Z et Ctrl+Maj+Z reprennent les épingles.
// La barre d'options règle le mode, la densité, l'extension, l'affichage du maillage, la profondeur et la rotation
// des épingles. Le calcul (maillage et ARAP) est celui du cœur, core/puppet.h.
#include "canvaswidget.h"

#include "icons.h"
#include "session.h"
#include "core/geometry.h"

#include <QPainter>
#include <QSettings>

#include <cmath>

namespace {

constexpr double kPinRadius = 5;   // rayon d'une épingle, en pixels d'écran
constexpr double kPinHit = 8;      // portée du clic sur une épingle
constexpr double kRotateReach = 60; // Alt : rotation dans ce rayon autour de l'épingle choisie
constexpr double kPi = 3.14159265358979323846;

std::array<double, 2> p2(QPointF p) { return {p.x(), p.y()}; }
QPointF qp(const std::array<double, 2>& p) { return {p[0], p[1]}; }

} // namespace

bool CanvasWidget::isPuppetWarping() const { return isTransforming() && tools_->transform.puppet.has_value(); }

bool CanvasWidget::beginPuppetWarp()
{
    if (isTransforming() || drag_ != Drag::None || stroke_ || !session_->canPuppetWarp()) return false;
    if (polygon_) cancelPolygon();
    if (!session_->beginTransform(false)) return false;
    TransformState& t = tools_->transform;
    t.start(QRectF(session_->floatingRect()));
    transformMode_ = TransformMode::Free;
    // Mode, densité, extension et affichage du maillage : ceux de la dernière fois (PhotoCraft)
    TransformState::Puppet p;
    const QSettings s;
    p.warp.mode = static_cast<img::PuppetMode>(std::clamp(s.value(QStringLiteral("puppet/mode"), 1).toInt(), 0, 2));
    p.warp.density = static_cast<img::PuppetDensity>(std::clamp(s.value(QStringLiteral("puppet/density"), 1).toInt(), 0, 2));
    p.warp.expansion = std::clamp(s.value(QStringLiteral("puppet/expansion"), 2.0).toDouble(), -200.0, 200.0);
    p.showMesh = s.value(QStringLiteral("puppet/showMesh"), true).toBool();
    t.puppet = std::move(p);
    puppetMeshKey_.reset();
    puppetSolver_.reset();
    puppetSolve();
    if (puppetMesh_.tris.empty()) { // aucun pixel assez opaque
        t.puppet.reset();
        cancelTransform();
        emit message(tr("Impossible d'utiliser la déformation de la marionnette : aucun pixel opaque à cette densité et à cette extension."));
        return false;
    }
    cropEdited_ = false;
    updateCursorShape();
    update();
    emit transformChanged();
    return true;
}

// Maillage (refait quand la densité ou l'extension change), résolution (préparée de nouveau quand les épingles
// posées ou leurs rotations fixes changent), puis sommets déformés et ordre de dessin
void CanvasWidget::puppetSolve()
{
    if (!isTransforming() || !tools_->transform.puppet) return;
    const img::PuppetWarp& w = tools_->transform.puppet->warp;
    const std::pair<int, double> key{static_cast<int>(w.density), w.expansion};
    if (puppetMeshKey_ != key) {
        puppetMesh_ = img::buildPuppetMesh(session_->floatingSource(), w.density, w.expansion);
        puppetMeshKey_ = key;
        puppetSolver_.reset();
    }
    std::vector<std::array<double, 2>> src, dst;
    std::vector<bool> fixed;
    std::vector<std::optional<double>> rot;
    std::vector<int> depths;
    for (const img::PuppetPin& p : w.pins) {
        src.push_back(p.src);
        dst.push_back(p.dst);
        fixed.push_back(p.rotate.has_value());
        rot.push_back(p.rotate);
        depths.push_back(p.depth);
    }
    if (!puppetSolver_ || puppetSolverSrc_ != src || puppetSolverFixed_ != fixed) {
        puppetSolver_.emplace(puppetMesh_, src, fixed);
        puppetSolverSrc_ = src;
        puppetSolverFixed_ = fixed;
    }
    puppetDeformed_ = puppetSolver_->solve(dst, rot, w.mode, img::kPuppetIterations);
    puppetOrder_ = puppetSolver_->drawOrder(depths, src);
    puppetPreview_ = QImage();
}

void CanvasWidget::puppetEdited(const std::vector<img::PuppetPin>& before)
{
    TransformState::Puppet& p = *tools_->transform.puppet;
    if (before != p.warp.pins) {
        p.undo.push_back(before);
        p.redo.clear();
    }
    puppetSolve();
    update();
    emit transformChanged();
}

void CanvasWidget::puppetOptionsChanged()
{
    if (!isPuppetWarping()) return;
    const TransformState::Puppet& p = *tools_->transform.puppet;
    QSettings s;
    s.setValue(QStringLiteral("puppet/mode"), static_cast<int>(p.warp.mode));
    s.setValue(QStringLiteral("puppet/density"), static_cast<int>(p.warp.density));
    s.setValue(QStringLiteral("puppet/expansion"), p.warp.expansion);
    s.setValue(QStringLiteral("puppet/showMesh"), p.showMesh);
    puppetSolve();
    if (puppetMesh_.tris.empty()) emit message(tr("Impossible d'utiliser la déformation de la marionnette : aucun pixel opaque à cette densité et à cette extension."));
    update();
    emit transformChanged();
}

void CanvasWidget::puppetSetPins(std::vector<img::PuppetPin> pins, std::vector<int> selected)
{
    if (!isPuppetWarping()) return;
    TransformState::Puppet& p = *tools_->transform.puppet;
    const std::vector<img::PuppetPin> before = p.warp.pins;
    p.warp.pins = std::move(pins);
    p.selected = std::move(selected);
    puppetEdited(before);
}

void CanvasWidget::puppetRemoveAll()
{
    if (isPuppetWarping()) puppetSetPins({}, {});
}

void CanvasWidget::puppetRemoveSelected()
{
    if (!isPuppetWarping()) return;
    const TransformState::Puppet& p = *tools_->transform.puppet;
    std::vector<img::PuppetPin> pins;
    for (size_t i = 0; i < p.warp.pins.size(); ++i)
        if (std::find(p.selected.begin(), p.selected.end(), static_cast<int>(i)) == p.selected.end()) pins.push_back(p.warp.pins[i]);
    puppetSetPins(std::move(pins), {});
}

void CanvasWidget::puppetDepth(int delta)
{
    if (!isPuppetWarping()) return;
    const TransformState::Puppet& p = *tools_->transform.puppet;
    std::vector<img::PuppetPin> pins = p.warp.pins;
    for (int i : p.selected)
        if (i >= 0 && static_cast<size_t>(i) < pins.size()) pins[static_cast<size_t>(i)].depth += delta;
    puppetSetPins(std::move(pins), p.selected);
}

void CanvasWidget::puppetSetRotation(std::optional<double> degrees)
{
    if (!isPuppetWarping()) return;
    const TransformState::Puppet& p = *tools_->transform.puppet;
    std::vector<img::PuppetPin> pins = p.warp.pins;
    for (int i : p.selected)
        if (i >= 0 && static_cast<size_t>(i) < pins.size()) pins[static_cast<size_t>(i)].rotate = degrees;
    puppetSetPins(std::move(pins), p.selected);
}

bool CanvasWidget::puppetUndo()
{
    if (!isPuppetWarping() || tools_->transform.puppet->undo.empty()) return false;
    TransformState::Puppet& p = *tools_->transform.puppet;
    p.redo.push_back(p.warp.pins);
    p.warp.pins = std::move(p.undo.back());
    p.undo.pop_back();
    std::erase_if(p.selected, [&](int i) { return i < 0 || static_cast<size_t>(i) >= p.warp.pins.size(); }); // le choix reste, s'il existe encore
    puppetSolve();
    update();
    emit transformChanged();
    return true;
}

bool CanvasWidget::puppetRedo()
{
    if (!isPuppetWarping() || tools_->transform.puppet->redo.empty()) return false;
    TransformState::Puppet& p = *tools_->transform.puppet;
    p.undo.push_back(p.warp.pins);
    p.warp.pins = std::move(p.redo.back());
    p.redo.pop_back();
    std::erase_if(p.selected, [&](int i) { return i < 0 || static_cast<size_t>(i) >= p.warp.pins.size(); }); // le choix reste, s'il existe encore
    puppetSolve();
    update();
    emit transformChanged();
    return true;
}

void CanvasWidget::puppetNudge(QPointF d)
{
    if (!isPuppetWarping()) return;
    const TransformState::Puppet& p = *tools_->transform.puppet;
    if (p.selected.empty()) return;
    std::vector<img::PuppetPin> pins = p.warp.pins;
    for (int i : p.selected)
        if (i >= 0 && static_cast<size_t>(i) < pins.size()) pins[static_cast<size_t>(i)].dst = {pins[static_cast<size_t>(i)].dst[0] + d.x(), pins[static_cast<size_t>(i)].dst[1] + d.y()};
    puppetSetPins(std::move(pins), p.selected);
}

int CanvasWidget::puppetPinAt(QPointF pos) const
{
    if (!isPuppetWarping()) return -1;
    const auto& pins = tools_->transform.puppet->warp.pins;
    int best = -1;
    double bestD = kPinHit;
    for (size_t i = 0; i < pins.size(); ++i)
        if (const double d = QLineF(fromDoc(qp(pins[i].dst)), pos).length(); d <= bestD) best = static_cast<int>(i), bestD = d;
    return best;
}

// Le point du maillage au repos sous un point du maillage déformé (rien hors du maillage)
std::optional<std::array<double, 2>> CanvasWidget::puppetRestPoint(QPointF doc) const
{
    const auto& m = puppetMesh_;
    if (puppetDeformed_.size() != m.verts.size()) return std::nullopt;
    // De l'avant vers l'arrière : le triangle dessiné par-dessus l'emporte
    for (auto it = puppetOrder_.rbegin(); it != puppetOrder_.rend(); ++it) {
        const auto& t = m.tris[static_cast<size_t>(*it)];
        const auto a = puppetDeformed_[static_cast<size_t>(t[0])], b = puppetDeformed_[static_cast<size_t>(t[1])], c = puppetDeformed_[static_cast<size_t>(t[2])];
        const double det = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
        if (std::abs(det) < 1e-12) continue;
        const double l1 = ((doc.x() - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (doc.y() - a[1])) / det;
        const double l2 = ((b[0] - a[0]) * (doc.y() - a[1]) - (doc.x() - a[0]) * (b[1] - a[1])) / det;
        const double l0 = 1 - l1 - l2;
        if (l0 < -1e-9 || l1 < -1e-9 || l2 < -1e-9) continue;
        const auto ra = m.verts[static_cast<size_t>(t[0])], rb = m.verts[static_cast<size_t>(t[1])], rc = m.verts[static_cast<size_t>(t[2])];
        return std::array<double, 2>{l0 * ra[0] + l1 * rb[0] + l2 * rc[0], l0 * ra[1] + l1 * rb[1] + l2 * rc[1]};
    }
    return std::nullopt;
}

bool CanvasWidget::puppetPress(QPointF pos, Qt::KeyboardModifiers mods)
{
    TransformState::Puppet& p = *tools_->transform.puppet;
    const QPointF doc = toDoc(pos);
    const int hit = puppetPinAt(pos);
    puppetDragStart_ = p.warp.pins;
    puppetDragFrom_ = doc;
    puppetRotating_ = false;
    if (hit >= 0 && (mods & Qt::AltModifier)) { // Alt + clic sur une épingle : la supprimer
        std::vector<img::PuppetPin> pins = p.warp.pins;
        pins.erase(pins.begin() + hit);
        puppetSetPins(std::move(pins), {});
        return false;
    }
    if (hit >= 0) {
        const bool chosen = std::find(p.selected.begin(), p.selected.end(), hit) != p.selected.end();
        if (mods & Qt::ShiftModifier) { // Maj : ajouter au choix, ou en retirer
            if (chosen) p.selected.erase(std::find(p.selected.begin(), p.selected.end(), hit));
            else p.selected.push_back(hit);
        } else if (!chosen) {
            p.selected = {hit};
        }
        update();
        emit transformChanged();
        return true; // glisser déplace les épingles choisies
    }
    // Alt près de l'épingle choisie : la faire tourner autour d'elle
    if ((mods & Qt::AltModifier) && p.selected.size() == 1) {
        const img::PuppetPin& pin = p.warp.pins[static_cast<size_t>(p.selected.front())];
        if (QLineF(fromDoc(qp(pin.dst)), pos).length() <= kRotateReach) {
            puppetRotating_ = true;
            puppetRotateFrom_ = std::atan2(doc.y() - pin.dst[1], doc.x() - pin.dst[0]) * 180 / kPi - pin.rotate.value_or(0);
            return true;
        }
    }
    // Sur le maillage : une nouvelle épingle, choisie seule
    if (const auto rest = puppetRestPoint(doc)) {
        std::vector<img::PuppetPin> pins = p.warp.pins;
        img::PuppetPin pin;
        pin.src = *rest;
        pin.dst = p2(doc);
        pins.push_back(pin);
        const int added = static_cast<int>(pins.size()) - 1;
        puppetSetPins(std::move(pins), {added});
        puppetDragStart_ = p.warp.pins;
        update();
        emit transformChanged();
        return true;
    }
    if (!(mods & Qt::ShiftModifier)) p.selected.clear(); // en dehors : plus d'épingle choisie
    update();
    emit transformChanged();
    return false;
}

void CanvasWidget::puppetMove(QPointF pos, Qt::KeyboardModifiers)
{
    TransformState::Puppet& p = *tools_->transform.puppet;
    const QPointF doc = toDoc(pos);
    if (puppetRotating_ && p.selected.size() == 1) {
        img::PuppetPin& pin = p.warp.pins[static_cast<size_t>(p.selected.front())];
        double a = std::atan2(doc.y() - pin.dst[1], doc.x() - pin.dst[0]) * 180 / kPi - puppetRotateFrom_;
        a = std::remainder(a, 360.0);
        pin.rotate = a;
    } else {
        const QPointF d = doc - puppetDragFrom_;
        for (int i : p.selected)
            if (i >= 0 && static_cast<size_t>(i) < p.warp.pins.size() && static_cast<size_t>(i) < puppetDragStart_.size())
                p.warp.pins[static_cast<size_t>(i)].dst = {puppetDragStart_[static_cast<size_t>(i)].dst[0] + d.x(), puppetDragStart_[static_cast<size_t>(i)].dst[1] + d.y()};
    }
    puppetSolve();
    update();
    emit transformChanged();
}

void CanvasWidget::puppetRelease()
{
    TransformState::Puppet& p = *tools_->transform.puppet;
    puppetRotating_ = false;
    if (puppetDragStart_ != p.warp.pins) {
        p.undo.push_back(puppetDragStart_);
        p.redo.clear();
    }
    update();
    emit transformChanged();
}

// Aperçu : les pixels flottants passés par le maillage déformé, calculés à la taille de l'affichage (au plus), puis
// le maillage et les épingles
void CanvasWidget::paintPuppet(QPainter& p, const QTransform& view)
{
    const TransformState::Puppet& pu = *tools_->transform.puppet;
    const img::Layer& layer = session_->floatingLayer();
    const QRect sr = session_->floatingRect();
    double k = std::min(1.0, zoom_);
    if (const double area = double(sr.width()) * sr.height() * k * k; area > 2e6) k *= std::sqrt(2e6 / area);
    k = std::max(k, 1e-3);
    if (puppetPreview_.isNull() || puppetPreviewScale_ != k) {
        puppetPreviewScale_ = k;
        puppetPreview_ = QImage();
        const QImage& src = session_->floatingImage();
        if (!src.isNull() && !puppetMesh_.tris.empty() && puppetDeformed_.size() == puppetMesh_.verts.size()) {
            const int sw = std::max(1, int(std::lround(sr.width() * k))), sh = std::max(1, int(std::lround(sr.height() * k)));
            const double kx = double(sw) / sr.width(), ky = double(sh) / sr.height();
            const QImage scaled = (k == 1.0 ? src : src.scaled(sw, sh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
            img::Layer l;
            l.pixels.writeRect({int(std::lround(sr.x() * kx)), int(std::lround(sr.y() * ky)), sw, sh}, scaled.constBits(), scaled.bytesPerLine());
            std::vector<std::array<double, 4>> v = img::puppetVertices(puppetMesh_, puppetDeformed_);
            for (auto& q : v) q = {q[0] * kx, q[1] * ky, q[2] * kx, q[3] * ky};
            const img::Layer out = img::meshWarpedLayer(l, v, img::puppetTriangles(puppetMesh_, puppetOrder_), img::Resample::Bilinear);
            const img::Rect b = out.bounds();
            if (!b.empty()) {
                puppetPreview_ = QImage(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
                out.pixels.readRect(b.translated(-out.x, -out.y), puppetPreview_.bits(), puppetPreview_.bytesPerLine());
                puppetPreviewRect_ = QRectF(b.x / kx, b.y / ky, b.w / kx, b.h / ky);
            }
        }
    }
    p.save();
    if (layer.visible && !puppetPreview_.isNull()) {
        p.setTransform(view);
        p.setOpacity(layer.opacity / 255.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(puppetPreviewRect_, displayed(puppetPreview_));
        p.resetTransform();
        p.setOpacity(1);
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    // Maillage : les arêtes des triangles déformés, en gris
    if (pu.showMesh && puppetDeformed_.size() == puppetMesh_.verts.size()) {
        QVector<QLineF> lines;
        lines.reserve(static_cast<qsizetype>(puppetMesh_.tris.size() * 3));
        for (const auto& t : puppetMesh_.tris)
            for (int k3 = 0; k3 < 3; ++k3) {
                const int a = t[static_cast<size_t>(k3)], b = t[static_cast<size_t>((k3 + 1) % 3)];
                lines.append(QLineF(fromDoc(qp(puppetDeformed_[static_cast<size_t>(a)])), fromDoc(qp(puppetDeformed_[static_cast<size_t>(b)]))));
            }
        p.setPen(QPen(QColor(0, 0, 0, 110), 1));
        p.drawLines(lines);
    }
    // Épingles : jaunes cerclées de noir ; une épingle choisie a le centre noir (Photoshop)
    const double pinR = kPinRadius;
    for (size_t i = 0; i < pu.warp.pins.size(); ++i) {
        const QPointF c = fromDoc(qp(pu.warp.pins[i].dst));
        const bool chosen = std::find(pu.selected.begin(), pu.selected.end(), static_cast<int>(i)) != pu.selected.end();
        p.setPen(QPen(Qt::black, 1.2));
        p.setBrush(QColor(255, 214, 0));
        p.drawEllipse(c, pinR, pinR);
        if (chosen) {
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::black);
            p.drawEllipse(c, pinR * 0.45, pinR * 0.45);
        }
        // Rotation fixe : un cercle et un trait vers l'angle choisi
        if (pu.warp.pins[i].rotate) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, 200), 1, Qt::DashLine));
            p.drawEllipse(c, kRotateReach * 0.5, kRotateReach * 0.5);
            const double a = *pu.warp.pins[i].rotate * kPi / 180;
            p.drawLine(c, c + QPointF(std::cos(a), std::sin(a)) * kRotateReach * 0.5);
        }
    }
    p.restore();
}

QCursor CanvasWidget::puppetCursor(QPointF pos) const
{
    const Qt::KeyboardModifiers held = mods_;
    const int hit = puppetPinAt(pos);
    if (hit >= 0 && (held & Qt::AltModifier)) return QCursor(icons::pixmap(QStringLiteral("scissors"), 22, Qt::white), 11, 11);
    if (hit >= 0) return QCursor(Qt::SizeAllCursor);
    const TransformState::Puppet& p = *tools_->transform.puppet;
    if ((held & Qt::AltModifier) && p.selected.size() == 1 &&
        QLineF(fromDoc(qp(p.warp.pins[static_cast<size_t>(p.selected.front())].dst)), pos).length() <= kRotateReach)
        return QCursor(icons::pixmap(QStringLiteral("rotate-cw"), 22, Qt::white), 11, 11);
    return QCursor(icons::pixmap(QStringLiteral("pin"), 22, Qt::white), 11, 21);
}

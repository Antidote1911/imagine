// Gestes du bouton droit avec Alt : taille et dureté de la forme (Alt + glisser droit, ou Ctrl + Alt + glisser), et
// sélecteur de couleurs sur l'image (Maj + Alt + clic droit maintenu). Règles de PhotoCraft (brush_resize.rs, color_hud.rs).
#include "canvaswidget.h"

#include "colorhud.h"

#include <QPainter>

// Ce que règle le mouvement vertical : la dureté, l'opacité pour la pointe échantillonnée du Pinceau (PhotoCraft #17617) ou si
// la préférence retire la dureté, la tolérance du Remplacement de couleur (#17760) ; rien pour un outil sans opacité
CanvasWidget::ResizeLevel CanvasWidget::resizeLevelFor(const img::BrushSettings& b) const
{
    const Tool t = tools_->tool;
    if (b.tip && t == Tool::MixerBrush) return ResizeLevel::None;
    if (tools_->hudVariesHardness && !(b.tip && t == Tool::Brush)) return ResizeLevel::Hardness;
    if (t == Tool::ColorReplacement) return ResizeLevel::Tolerance;
    const bool opacity = t == Tool::Brush || t == Tool::Pencil || t == Tool::Eraser || t == Tool::MixerBrush || t == Tool::CloneStamp || t == Tool::PatternStamp ||
                         t == Tool::HistoryBrush || t == Tool::ArtHistoryBrush || t == Tool::AdjustmentBrush;
    return opacity && !tools_->hudKeepsOpacity ? ResizeLevel::Opacity : ResizeLevel::None;
}

// Vrai : l'appui est pris (rien d'autre n'en est fait)
bool CanvasWidget::gesturePress(QPointF pos, Qt::MouseButton button, Qt::KeyboardModifiers mods)
{
    const bool alt = mods & Qt::AltModifier, shift = mods & Qt::ShiftModifier, ctrl = mods & Qt::ControlModifier;
    rightTaken_ = false;
    if (isTransforming() || isEditingText() || spaceDown_ || !alt) return false;
    const Tool t = tools_->tool;
    if ((button == Qt::RightButton && !shift) || (button == Qt::LeftButton && ctrl)) {
        if (!showsBrush()) return false;
        if (t == Tool::Remove && button == Qt::LeftButton) return false; // Alt y soustrait de la zone peinte, avec Ctrl aussi (PhotoCraft #25462)
        rightTaken_ = button == Qt::RightButton;
        if (t == Tool::Eraser && tools_->eraserMode == EraserMode::Block) return true; // un pavé n'a ni taille ni dureté
        const img::BrushSettings& b = tools_->activeBrush();
        resizeLevel_ = resizeLevelFor(b);
        resizeStart_ = {b.size, resizeLevel_ == ResizeLevel::Hardness ? b.hardness : resizeLevel_ == ResizeLevel::Tolerance ? tools_->retouchSettings(t).retouch.tolerance : b.opacity};
        resize_.emplace(b.size, resizeStart_.second, t == Tool::Brush);
        resizeAnchor_ = pos;
        resizeCtrl_ = button == Qt::LeftButton;
        drag_ = Drag::BrushResize;
        update();
        return true;
    }
    if (button != Qt::RightButton || !shift || ctrl) return false;
    const bool opens = tools_->painting() || t == Tool::Gradient || t == Tool::PaintBucket || t == Tool::Type || t == Tool::Eyedropper || t == Tool::Pen ||
                       t == Tool::Rectangle || t == Tool::Hand;
    const bool spends = t == Tool::Move || t == Tool::RectMarquee || t == Tool::Lasso || t == Tool::MagicWand || t == Tool::Zoom; // ni menu ni sélecteur
    if (!opens && !spends) return false;
    rightTaken_ = true;
    const QPointF d = toDoc(pos);
    if (!opens || d.x() < 0 || d.y() < 0 || d.x() >= session_->doc().width() || d.y() >= session_->doc().height()) return true;
    QWidget* top = window();
    hudAt_ = mapTo(top, viewRotation().map(pos));
    delete hud_;
    hud_ = new ColorHud(tools_->foreground, tools_->hudHue, static_cast<ColorHud::Shape>(tools_->hudColorPicker), hudAt_.toPoint(), top);
    tools_->hudHue = hud_->hue();
    drag_ = Drag::ColorHud;
    return true;
}

void CanvasWidget::resizeBrush(QPointF pos, Qt::KeyboardModifiers mods)
{
    if (!(mods & Qt::AltModifier) || (resizeCtrl_ && !(mods & Qt::ControlModifier))) { // touche relâchée : fini là
        pointerRelease();
        return;
    }
    const QPointF d = viewRotation().map(pos) - viewRotation().map(resizeAnchor_);
    resize_->move(d.x(), d.y(), zoom_);
    img::BrushSettings& b = tools_->activeBrush();
    b.resizeWithDual(static_cast<float>(resize_->diameter()));
    const float level = resize_->levelMoved() ? static_cast<float>(resize_->level()) : resizeStart_.second; // sinon la valeur exacte
    if (resizeLevel_ == ResizeLevel::Hardness) b.hardness = level;
    else if (resizeLevel_ == ResizeLevel::Opacity) b.opacity = level;
    else if (resizeLevel_ == ResizeLevel::Tolerance) tools_->retouchSettings(tools_->tool).retouch.tolerance = level;
    emit brushResized();
    update();
}

void CanvasWidget::pickHud(QPointF pos)
{
    hudPos_ = pos;
    if (!hud_ || spaceDown_) return; // Espace fige le sélecteur (PhotoCraft fc871606ab)
    const QPointF at = mapTo(window(), viewRotation().map(pos));
    const auto c = hud_->pick(at);
    tools_->hudHue = hud_->hue(); // gardée même quand la couleur reste noire (PhotoCraft #25923)
    if (c) emit colorPicked(*c, false);
}

// Fin du geste : les valeurs atteintes restent, même avec Échap
void CanvasWidget::gestureRelease()
{
    drag_ = Drag::None;
    resize_.reset();
    delete hud_;
    update();
}

// Aperçu : la forme teintée sur place, et ses valeurs à côté du pointeur
void CanvasWidget::paintBrushResize(QPainter& p)
{
    const img::BrushSettings& b = tools_->activeBrush();
    const double r = std::max(1.0, b.size * zoom_ / 2);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    // Alpha de la teinte selon l'opacité de la forme, comme Photoshop : pâle à 5 %, pleine à 100 % (PhotoCraft #23954,
    // #14058). Le Remplacement de couleur, réglé par sa tolérance, garde la teinte pleine
    const int alpha = tools_->tool == Tool::ColorReplacement ? 255 : static_cast<int>(std::lround(255 * std::clamp(b.opacity, 0.0f, 1.0f)));
    // La couleur est celle de Préférences › Curseurs › Aperçu de la forme, rouge au départ
    QColor tint = extras_.prefs.brushPreviewColor;
    tint.setAlpha(alpha);
    if (b.tip) {
        p.setBrush(Qt::NoBrush);
    } else {
        // Plein jusqu'au bord quand le geste ne règle pas la dureté (PhotoCraft #25341)
        const img::TipProfile profile(b.size / 2, resizeLevel_ == ResizeLevel::Hardness ? b.hardness : 1);
        const float reach = std::max(profile.reach, profile.core);
        QRadialGradient g(resizeAnchor_, std::max(1.0, reach * zoom_));
        for (int i = 0; i <= 32; ++i) {
            QColor c = tint;
            c.setAlphaF(static_cast<float>(tint.alphaF()) * std::clamp(profile.falloff(reach * static_cast<float>(i) / 32), 0.0f, 1.0f));
            g.setColorAt(i / 32.0, c);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(resizeAnchor_, reach * zoom_, reach * zoom_);
        p.setBrush(Qt::NoBrush);
    }
    p.setPen(QPen(QColor(0, 0, 0, 160), 1));
    p.drawEllipse(resizeAnchor_, r + 1, r + 1);
    p.setPen(QPen(QColor(255, 255, 255, 220), 1));
    p.drawEllipse(resizeAnchor_, r, r);
    const QString text = resizeText();
    const QRectF box = p.fontMetrics().boundingRect(QRect(0, 0, 400, 200), Qt::AlignLeft, text).adjusted(-6, -4, 6, 4);
    const QRectF at = box.translated(resizeAnchor_ + QPointF(22, 18) - box.topLeft());
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(30, 30, 30, 220));
    p.drawRoundedRect(at, 4, 4);
    p.setPen(Qt::white);
    p.drawText(at.adjusted(6, 4, -6, -4), Qt::AlignLeft, text);
    p.restore();
}

QString CanvasWidget::resizeText() const
{
    const img::BrushSettings& b = tools_->activeBrush();
    const auto percent = [](double v) { return tr("%1 %").arg(std::lround(v * 100)); };
    QString text = tr("Diamètre : %1 px").arg(std::lround(b.size));
    const Tool t = tools_->tool;
    if (resizeLevel_ == ResizeLevel::Tolerance) return text + QLatin1Char('\n') + tr("Opacité : %1").arg(percent(tools_->retouchSettings(t).retouch.tolerance));
    if (resizeLevel_ != ResizeLevel::Hardness) return text + QLatin1Char('\n') + tr("Opacité : %1").arg(percent(b.opacity));
    text += QLatin1Char('\n') + tr("Dureté : %1").arg(percent(b.hardness));
    // Troisième ligne de PhotoCraft : l'opacité, ou la tolérance des outils qui n'en ont pas
    if (t == Tool::Brush || t == Tool::ArtHistoryBrush || t == Tool::MixerBrush) text += QLatin1Char('\n') + tr("Opacité : %1").arg(percent(b.opacity));
    else if (t == Tool::BackgroundEraser || t == Tool::ColorReplacement)
        text += QLatin1Char('\n') + tr("Opacité : %1").arg(percent(tools_->retouchSettings(t).retouch.tolerance));
    return text;
}

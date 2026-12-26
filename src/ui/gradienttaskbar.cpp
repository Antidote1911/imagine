#include "gradienttaskbar.h"

#include "actionrecorder.h"
#include "canvaswidget.h"
#include "colorpicker.h"
#include "gradientpicker.h"
#include "optionsbar.h"
#include "toolcolor.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <cmath>

namespace {

// Un clic dans la glissière prend la valeur sous le pointeur et commence le même geste qu'un glisser.
class OpacitySlider : public QSlider {
public:
    OpacitySlider() : QSlider(Qt::Vertical) { setRange(0, 255); }

protected:
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return QSlider::mousePressEvent(e);
        setSliderDown(true);
        point(e->position().y());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (isSliderDown()) point(e->position().y());
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && isSliderDown()) {
            point(e->position().y());
            setSliderDown(false);
        }
    }

private:
    void point(qreal y)
    {
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        const int length = style()->pixelMetric(QStyle::PM_SliderLength, &opt, this);
        setValue(QStyle::sliderValueFromPosition(0, 255, qRound(y) - length / 2, std::max(1, height() - length), opt.upsideDown));
    }
};

std::array<float, 3> rgb(QColor c) { return {float(c.redF()), float(c.greenF()), float(c.blueF())}; }

} // namespace

bool GradientTaskBar::available(const CanvasWidget& canvas)
{
    const Session* s = canvas.session();
    const auto& d = s->doc();
    const img::Layer* l = d.activeLayer();
    return l && l->fill && !l->shape && l->fill->kind == img::FillContent::Kind::Gradient && d.shown(d.active()) &&
           !(l->allLocks() & img::LockAll) && !s->grayTarget() && !s->editingVectorMask() && !s->inQuickMask() && !canvas.isStroking();
}

const img::Layer* GradientTaskBar::target() const
{
    return available(*canvas_) ? canvas_->session()->doc().activeLayer() : nullptr;
}

GradientTaskBar::GradientTaskBar(CanvasWidget* canvas, ToolState* tools)
    : CommandTaskBar(QStringLiteral("gradientTaskBar"), canvas), canvas_(canvas), tools_(tools)
{
    const auto button = [this](const char* name, const char* icon, const QString& tip) {
        QToolButton* b = iconButton(icon, tip);
        b->setObjectName(QLatin1String(name));
        addWidget(b);
        return b;
    };
    swatch_ = button("gradientTaskPreset", "blend", tr("Dégradé prédéfini"));
    swatch_->setIconSize(QSize(72, 18));
    swatch_->setFixedWidth(96);
    auto* menu = new QMenu(swatch_);
    swatch_->setMenu(menu);
    swatch_->setPopupMode(QToolButton::InstantPopup);
    auto* content = new QWidget;
    auto* column = new QVBoxLayout(content);
    presets_ = new GradientPicker;
    presets_->setObjectName(QStringLiteral("gradientTaskPicker"));
    presets_->setMinimumSize(260, 260);
    column->addWidget(presets_);
    QToolButton* add = iconButton("plus", tr("Créer un dégradé prédéfini"));
    add->setObjectName(QStringLiteral("gradientTaskNew"));
    column->addWidget(add, 0, Qt::AlignRight);
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(content);
    menu->addAction(action);
    connect(menu, &QMenu::aboutToShow, this, [this] { presets_->setColors(tools_->foreground, tools_->background); });
    connect(add, &QToolButton::clicked, this, [this] {
        // Le nom d'abord : Annuler n'ajoute rien (PhotoCraft #23451)
        const auto* l = target();
        if (!l) return;
        const img::GradientPreset preset = img::fillGradientPreset(*l->fill);
        const auto picked = presets_->selectedPreset();
        QInputDialog dlg(window());
        dlg.setObjectName(QStringLiteral("gradientNameDialog"));
        dlg.setWindowTitle(tr("Nom du dégradé"));
        dlg.setLabelText(tr("Nom :"));
        dlg.setTextValue(picked ? QString::fromStdString(picked->first.name) : tr("Personnalisé"));
        const auto named = [&dlg] {
            if (auto* buttons = dlg.findChild<QDialogButtonBox*>()) buttons->button(QDialogButtonBox::Ok)->setEnabled(!dlg.textValue().trimmed().isEmpty());
        };
        connect(&dlg, &QInputDialog::textValueChanged, &dlg, named);
        const QPointer guard(this);
        if (dlg.exec() != QDialog::Accepted || dlg.textValue().trimmed().isEmpty()) return;
        const QString name = GradientStore::instance().add(preset, dlg.textValue());
        if (guard) presets_->showPreset(name);
    });
    connect(presets_, &GradientPicker::chosen, this, [this](const img::GradientPreset& preset) {
        const auto* l = target();
        if (!l) return;
        img::FillContent f = *l->fill;
        const bool light = img::linearLight(canvas_->session()->doc().color.format);
        img::setFillGradient(f, preset, toolRgb(tools_->foreground, light), toolRgb(tools_->background, light));
        canvas_->session()->selectGradientStop({});
        change(f, tr("Modifier le dégradé prédéfini"));
    });
    style_ = new QComboBox;
    style_->setObjectName(QStringLiteral("gradientTaskStyle"));
    style_->setAccessibleName(tr("Style de dégradé"));
    style_->setFixedWidth(116);
    const QStringList names{tr("Linéaire"), tr("Radial"), tr("Angulaire"), tr("Réfléchi"), tr("Losange")};
    for (int i = 0; i < names.size(); ++i) style_->addItem(gradientStyleIcon(static_cast<img::GradientType>(i), QSize(18, 18)), names[i]);
    addWidget(style_);
    connect(style_, &QComboBox::activated, this, [this](int i) {
        const auto* l = target();
        if (!l) return;
        img::FillContent f = *l->fill;
        const img::Rect frame = img::fillFrame(*l, canvas_->session()->doc().bounds());
        const auto line = img::gradientHandles(f, frame);
        f.style = static_cast<img::GradientType>(i);
        img::placeGradient(f, frame, line.start, line.end);
        change(f, tr("Modifier le style de dégradé"));
    });
    stop_ = button("gradientTaskStop", "circle", tr("Couleur de l'arrêt"));
    connect(stop_, &QToolButton::clicked, this, &GradientTaskBar::editStop);
    sliderMenu_ = new QMenu(stop_);
    sliderMenu_->setObjectName(QStringLiteral("gradientTaskOpacityPopup"));
    slider_ = new OpacitySlider;
    slider_->setObjectName(QStringLiteral("gradientTaskOpacitySlider"));
    slider_->setAccessibleName(tr("Opacité de l'arrêt"));
    slider_->setFixedSize(32, 180);
    auto* sliderAction = new QWidgetAction(sliderMenu_);
    sliderAction->setDefaultWidget(slider_);
    sliderMenu_->addAction(sliderAction);
    connect(slider_, &QSlider::valueChanged, this, &GradientTaskBar::setOpacity);
    connect(slider_, &QSlider::sliderReleased, this, &GradientTaskBar::finishOpacity);
    connect(sliderMenu_, &QMenu::aboutToHide, this, [this] {
        slider_->setSliderDown(false);
        finishOpacity();
    });
    reverse_ = button("gradientTaskReverse", "arrow-left-right", tr("Inverser"));
    reverse_->setCheckable(true);
    // Même aspect, activé ou non : l'échantillon et l'image montrent l'état (PhotoCraft #23451)
    reverse_->setStyleSheet(QStringLiteral("QToolButton:checked:!hover { background: transparent; border-color: transparent; }"));
    connect(reverse_, &QToolButton::clicked, this, [this](bool on) {
        const auto* l = target();
        if (!l) return;
        img::FillContent f = *l->fill;
        f.reverse = on;
        change(f, on ? tr("Inversion du dégradé activée") : tr("Inversion du dégradé désactivée"));
    });
    opacity_ = button("gradientTaskOpacity", "contrast", tr("Modifier les arrêts d'opacité"));
    opacity_->setCheckable(true);
    connect(opacity_, &QToolButton::clicked, this, [this](bool on) {
        canvas_->setGradientOpacityStops(on);
        refresh();
    });
    connect(button("gradientTaskProperties", "sliders-horizontal", tr("Propriétés")), &QToolButton::clicked, this, &GradientTaskBar::propertiesRequested);
    more();
}

QRectF GradientTaskBar::anchor()
{
    const img::Layer* l = target();
    if (!l) return {};
    // Hors de l'outil Dégradé, la barre reste sous la dernière ligne visible de ce calque.
    if (heldLayer_ != l->uid || canvas_->liveGradientMode()) {
        heldLayer_ = l->uid;
        heldLine_ = img::gradientHandles(*l->fill, img::fillFrame(*l, canvas_->session()->doc().bounds()));
        heldStyle_ = l->fill->style;
        heldRatio_ = l->fill->aspectRatio;
    }
    const auto point = [this](img::GradientPoint p) { return canvas_->viewRotation().map(canvas_->fromDoc({p[0], p[1]})); };
    const QPointF a = point(heldLine_.start), b = point(heldLine_.end), d = b - a;
    QRectF bounds(a, b);
    if (img::hasGradientRatio(heldStyle_) || heldStyle_ == img::GradientType::Angle) {
        const auto minor = point(img::gradientRatioHandle(heldLine_, img::hasGradientRatio(heldStyle_) ? heldRatio_ : 1.f)) - a;
        const QPointF r(std::hypot(d.x(), minor.x()), std::hypot(d.y(), minor.y()));
        bounds = QRectF(a - r, a + r);
    } else if (heldStyle_ == img::GradientType::Reflected) {
        bounds = QRectF(a - d, b);
    }
    // Garder la barre au bas de la vue quand il manque de la place sous le contrôle.
    bounds = bounds.normalized();
    return QRectF(bounds.left(), 0, bounds.width(), std::max(0., bounds.bottom() + 18));
}

void GradientTaskBar::refresh()
{
    const auto* l = target();
    if (!l) return;
    const auto& f = *l->fill;
    auto stops = img::resolveGradient(img::fillGradientPreset(f), {}, {}, f.method);
    if (f.reverse) {
        std::reverse(stops.begin(), stops.end());
        for (auto& s : stops) s.first = 1 - s.first;
    }
    swatch_->setIcon(gradientPresetIcon(stops, swatch_->iconSize()));
    style_->setCurrentIndex(static_cast<int>(f.style));
    reverse_->setChecked(f.reverse);
    const bool opacity = canvas_->gradientOpacityStops();
    opacity_->setChecked(opacity);
    const auto sel = canvas_->session()->gradientSelection();
    const bool show = sel.index >= 0 && !sel.midpoint && sel.opacity == opacity;
    stop_->setVisible(show);
    if (!show) return;
    const auto c = img::liveStops(f, opacity)[static_cast<size_t>(sel.index)].color;
    const QColor color = QColor::fromRgbF(std::clamp(c[0], 0.f, 1.f), std::clamp(c[1], 0.f, 1.f), std::clamp(c[2], 0.f, 1.f));
    QPixmap pm(20, 20);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QColor(160, 160, 160));
    p.setBrush(color);
    p.drawEllipse(QRectF(1, 1, 18, 18));
    p.end();
    stop_->setIcon(QIcon(pm));
    const QString tip = opacity ? tr("Opacité de l'arrêt") : tr("Couleur de l'arrêt");
    stop_->setToolTip(tip);
    stop_->setAccessibleName(tip);
    stop_->setAccessibleDescription(color.name());
}

void GradientTaskBar::change(const img::FillContent& fill, const QString& label)
{
    const auto* l = target();
    Session* s = canvas_->session();
    if (!l || img::encodeFill(*l->fill) == img::encodeFill(s->layerFill(s->doc().active(), fill))) return;
    const img::FillContent was = *l->fill;
    s->setLayerFill(s->doc().active(), fill);
    s->commit(label);
    recorder::gradient(was, fill, img::fillFrame(*s->doc().activeLayer(), s->doc().bounds()));
    emit s->layersChanged();
}

void GradientTaskBar::editStop()
{
    const auto* l = target();
    if (!l) return;
    const auto sel = canvas_->session()->gradientSelection();
    if (sel.midpoint || sel.index < 0 || sel.opacity != canvas_->gradientOpacityStops()) return;
    const auto stop = img::liveStops(*l->fill, sel.opacity)[static_cast<size_t>(sel.index)];
    if (sel.opacity) {
        const QSignalBlocker block(slider_);
        slider_->setValue(qRound(stop.opacity * 255));
        sliderMenu_->popup(stop_->mapToGlobal(QPoint(0, stop_->height())));
        slider_->setFocus();
        return;
    }
    const auto uid = l->uid;
    const auto c = stop.color;
    const QColor picked = ColorPickerDialog::getColor(codedColor(c), canvas_, tr("Sélecteur de couleurs"), ColorPickerDialog::Light::Bounded);
    l = target();
    if (!picked.isValid() || !l || l->uid != uid) return;
    auto f = *l->fill;
    if (img::setLiveStopColor(f, sel.index, toolRgb(picked, true))) change(f, tr("Modifier la couleur de l'arrêt de couleur"));
}

void GradientTaskBar::setOpacity(int value)
{
    const auto* l = target();
    if (!l) return;
    Session* s = canvas_->session();
    const auto sel = s->gradientSelection();
    if (sel.midpoint || !sel.opacity || sel.index < 0) return;
    if (!drag_) drag_ = Drag{l->uid, sel.index, *l->fill};
    if (drag_->uid != l->uid || drag_->index != sel.index) return;
    auto f = drag_->original;
    if (!img::setLiveStopOpacity(f, sel.index, value / 255.f)) return;
    s->setLayerFill(s->doc().active(), f);
    refresh();
    if (!slider_->isSliderDown()) finishOpacity();
}

void GradientTaskBar::finishOpacity()
{
    if (!drag_) return;
    const auto* l = target();
    const bool changed = l && l->uid == drag_->uid && img::encodeFill(*l->fill) != img::encodeFill(drag_->original);
    const img::FillContent was = drag_->original;
    drag_.reset();
    if (!changed) return;
    Session* s = canvas_->session();
    s->commit(tr("Modifier l'opacité de l'arrêt d'opacité"));
    recorder::gradient(was, *l->fill, img::fillFrame(*l, s->doc().bounds()));
    emit s->layersChanged();
}

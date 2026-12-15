#include "colorpanel.h"

#include "colorwell.h"
#include "icons.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRegularExpressionValidator>
#include <QSettings>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>

namespace {
constexpr int kHueWidth = 18, kGap = 8, kRampCellsX = 48, kRampCellsY = 8;

QColor rgb(const std::array<float, 3>& c)
{
    const auto u = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
    return QColor(u(c[0]), u(c[1]), u(c[2]));
}
std::array<float, 3> floats(const QColor& c) { return {c.redF(), c.greenF(), c.blueF()}; }

// Couches d'un modèle : lettre, bornes, unité
struct Channel {
    const char* label;
    int min, max;
    const char* unit;
};
constexpr Channel kGrayRow[] = {{QT_TRANSLATE_NOOP("ColorPanel", "N"), 0, 100, "%"}};
constexpr Channel kRgbRows[] = {{QT_TRANSLATE_NOOP("ColorPanel", "R"), 0, 255, ""}, {QT_TRANSLATE_NOOP("ColorPanel", "V"), 0, 255, ""}, {QT_TRANSLATE_NOOP("ColorPanel", "B"), 0, 255, ""}};
constexpr Channel kHsbRows[] = {{QT_TRANSLATE_NOOP("ColorPanel", "T"), 0, 360, "°"}, {QT_TRANSLATE_NOOP("ColorPanel", "S"), 0, 100, "%"}, {QT_TRANSLATE_NOOP("ColorPanel", "L"), 0, 100, "%"}};
constexpr Channel kCmykRows[] = {{"C", 0, 100, "%"}, {"M", 0, 100, "%"}, {QT_TRANSLATE_NOOP("ColorPanel", "J"), 0, 100, "%"}, {QT_TRANSLATE_NOOP("ColorPanel", "N"), 0, 100, "%"}};
constexpr Channel kLabRows[] = {{"L", 0, 100, ""}, {"a", -128, 127, ""}, {"b", -128, 127, ""}};

// Piste d'une couche et son repère ; glisser donne la valeur, de 0 à 1
class ChannelTrack : public QWidget {
public:
    std::function<QColor(double)> color;
    std::function<double()> position;
    std::function<void(double, bool)> moved; // valeur, Maj tenue
    std::function<void()> released;
    ChannelTrack()
    {
        setFixedHeight(18);
        setMinimumWidth(60);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QRect r(5, 2, width() - 10, 8);
        for (int x = 0; x < r.width(); ++x) p.fillRect(r.x() + x, r.y(), 1, r.height(), color(x / double(std::max(1, r.width() - 1))));
        p.setPen(QColor(0, 0, 0, 90));
        p.drawRect(r.adjusted(0, 0, -1, -1));
        const double x = r.x() + position() * (r.width() - 1) + 0.5;
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::WindowText));
        p.drawPolygon(QPolygonF{{x, 10.0}, {x - 5, 17.0}, {x + 5, 17.0}});
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) pick(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) pick(e);
    }
    void mouseReleaseEvent(QMouseEvent*) override { released(); }

private:
    void pick(QMouseEvent* e)
    {
        moved(std::clamp((e->position().x() - 5) / std::max(1, width() - 11), 0.0, 1.0), e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier));
    }
};
} // namespace

// Cube de teinte : saturation et luminosité, bande de teinte ; cube de luminosité : teinte et saturation, bande de
// luminosité
class ColorCubeView : public QWidget {
public:
    ColorCubeView(ColorPanel* panel, bool hue) : panel_(panel), hue_(hue) { setMinimumSize(90, 70); }
    QRect field() const { return {0, 0, std::max(20, width() - kGap - kHueWidth - 2), std::max(20, height())}; }
    QRect strip() const { return {width() - kHueWidth - 2, 0, kHueWidth, std::max(20, height())}; }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        const QRect f = field(), b = strip();
        const auto v = panel_->valuesOf(ColorPanel::Hsb, panel_->color());
        const double fixed = hue_ ? v[0] : v[2];
        if (image_.size() != f.size() || drawn_ != fixed) {
            image_ = QImage(f.size(), QImage::Format_RGB32);
            for (int y = 0; y < f.height(); ++y) {
                auto* line = reinterpret_cast<QRgb*>(image_.scanLine(y));
                const double up = 1.0 - y / double(f.height() - 1);
                for (int x = 0; x < f.width(); ++x) {
                    const double across = x / double(f.width() - 1);
                    line[x] = (hue_ ? hsb(v[0], across * 100, up * 100) : hsb(across * 360, up * 100, v[2])).rgb();
                }
            }
            drawn_ = fixed;
        }
        p.drawImage(f.topLeft(), image_);
        for (int y = 0; y < b.height(); ++y) {
            const double up = 1.0 - y / double(b.height());
            p.setPen(hue_ ? hsb(up * 360, 100, 100) : hsb(v[0], v[1], up * 100));
            p.drawLine(b.left(), b.top() + y, b.right(), b.top() + y);
        }
        // Repères : cercle dans le carré, trait sur la bande
        p.setRenderHint(QPainter::Antialiasing);
        const double mx = hue_ ? v[1] / 100 : v[0] / 360, my = hue_ ? v[2] / 100 : v[1] / 100, s = hue_ ? v[0] / 360 : v[2] / 100;
        const QPointF mark(f.left() + mx * (f.width() - 1), f.top() + (1 - my) * (f.height() - 1));
        p.setPen(QPen(Qt::black, 1));
        p.drawEllipse(mark, 6, 6);
        p.setPen(QPen(Qt::white, 1));
        p.drawEllipse(mark, 5, 5);
        const int hy = b.top() + static_cast<int>((1 - s) * (b.height() - 1));
        p.setPen(QPen(hue_ || v[2] < 60 ? Qt::white : Qt::black, 2));
        p.drawLine(b.left() - 2, hy, b.right() + 2, hy);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        const QPoint pos = e->position().toPoint();
        part_ = strip().adjusted(-3, 0, 3, 0).contains(pos) ? 2 : field().contains(pos) ? 1 : 0;
        pick(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override { pick(e->position()); }
    void mouseReleaseEvent(QMouseEvent*) override { part_ = 0; }

private:
    static QColor hsb(double h, double s, double b)
    {
        return QColor::fromHsvF(float(std::clamp(h, 0.0, 359.99) / 360), float(std::clamp(s / 100, 0.0, 1.0)), float(std::clamp(b / 100, 0.0, 1.0)));
    }
    void pick(QPointF pos)
    {
        if (!part_) return;
        auto v = panel_->valuesOf(ColorPanel::Hsb, panel_->color());
        const QRect r = part_ == 1 ? field() : strip();
        const double x = std::clamp((pos.x() - r.left()) / double(r.width() - 1), 0.0, 1.0);
        const double up = 1 - std::clamp((pos.y() - r.top()) / double(r.height() - 1), 0.0, 1.0);
        if (part_ == 2) v[hue_ ? 0 : 2] = float(hue_ ? up * 359.9 : up * 100);
        else if (hue_) v = {v[0], float(x * 100), float(up * 100), 0};
        else v = {float(x * 359.9), float(up * 100), v[2], 0};
        panel_->setValues(ColorPanel::Hsb, v);
    }
    ColorPanel* panel_;
    bool hue_;
    QImage image_;
    double drawn_ = -1;
    int part_ = 0; // 1 carré, 2 bande
};

// Roue : un anneau de teintes (rouge à droite, sens inverse des aiguilles) autour d'un triangle dont les coins sont la
// teinte pure, en haut, puis le blanc et le noir
class ColorWheelView : public QWidget {
public:
    explicit ColorWheelView(ColorPanel* panel) : panel_(panel) { setMinimumSize(110, 110); }
    QPointF center() const { return QRectF(rect()).center(); }
    double outer() const { return std::max(1.0, std::min(width(), height()) / 2.0 - 3); }
    double inner() const { return outer() - std::min(std::max(outer() * 0.09, 8.0), outer() * 0.5); }
    std::array<QPointF, 3> corners() const
    {
        std::array<QPointF, 3> c;
        for (size_t i = 0; i < 3; ++i) c[i] = at(90 + 120.0 * double(i), inner() - 4);
        return c;
    }
    QPointF at(double degrees, double radius) const
    {
        const double a = degrees * std::numbers::pi / 180;
        return center() + QPointF(std::cos(a), -std::sin(a)) * radius;
    }
    // Saturation et luminosité au point du triangle le plus proche de pos, et retour
    std::array<double, 2> colorAt(QPointF pos) const
    {
        auto w = weights(pos);
        for (double& v : w) v = std::max(v, 0.0);
        const double sum = w[0] + w[1] + w[2];
        const double b = 1 - w[2] / sum;
        return {b > 0 ? w[0] / sum / b : 0, b};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const auto v = panel_->valuesOf(ColorPanel::Hsb, panel_->color());
        const qreal dpr = devicePixelRatioF();
        QImage img(size() * dpr, QImage::Format_ARGB32_Premultiplied);
        img.setDevicePixelRatio(dpr);
        const double ro = outer(), ri = inner();
        for (int y = 0; y < img.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                const QPointF pos((x + 0.5) / dpr, (y + 0.5) / dpr), d = pos - center();
                const double r = std::hypot(d.x(), d.y());
                line[x] = 0;
                if (r > ro + 0.5) continue;
                if (r >= ri - 0.5) { // anneau, bords adoucis
                    const double cover = std::min(std::clamp(ro + 0.5 - r, 0.0, 1.0), std::clamp(r - ri + 0.5, 0.0, 1.0));
                    QColor c = QColor::fromHsvF(float(hue(d) / 360), 1, 1);
                    c.setAlphaF(float(cover));
                    line[x] = qPremultiply(c.rgba());
                    continue;
                }
                const auto w = weights(pos);
                const double edge = std::min({w[0], w[1], w[2]}) * (ri - 4) * 1.5 * dpr; // distance au bord, en pixels
                if (edge <= -0.5) continue;
                const auto sb = colorAt(pos);
                QColor c = QColor::fromHsvF(float(v[0] / 360.01), float(std::clamp(sb[0], 0.0, 1.0)), float(std::clamp(sb[1], 0.0, 1.0)));
                c.setAlphaF(float(std::clamp(edge + 0.5, 0.0, 1.0)));
                line[x] = qPremultiply(c.rgba());
            }
        }
        QPainter p(this);
        p.drawImage(0, 0, img);
        p.setRenderHint(QPainter::Antialiasing);
        const auto knob = [&](QPointF c) {
            p.setPen(QPen(Qt::black, 1));
            p.drawEllipse(c, 5, 5);
            p.setPen(QPen(Qt::white, 1));
            p.drawEllipse(c, 4, 4);
        };
        knob(at(v[0], (ro + ri) / 2));
        const auto c = corners();
        const double s = v[1] / 100, b = v[2] / 100;
        knob(c[0] * (s * b) + c[1] * ((1 - s) * b) + c[2] * (1 - b));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        const QPointF d = e->position() - center();
        const double r = std::hypot(d.x(), d.y());
        part_ = r > outer() + 4 ? 0 : r >= inner() - 2 ? 2 : 1;
        pick(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override { pick(e); }
    void mouseReleaseEvent(QMouseEvent*) override { part_ = 0; }

private:
    static double hue(QPointF d)
    {
        const double a = std::atan2(-d.y(), d.x()) * 180 / std::numbers::pi;
        return a < 0 ? a + 360 : a;
    }
    std::array<double, 3> weights(QPointF p) const
    {
        const auto c = corners();
        const QPointF u = c[0] - c[2], v = c[1] - c[2], q = p - c[2];
        const double det = u.x() * v.y() - u.y() * v.x();
        const double a = (q.x() * v.y() - q.y() * v.x()) / det, b = (u.x() * q.y() - u.y() * q.x()) / det;
        return {a, b, 1 - a - b};
    }
    void pick(QMouseEvent* e)
    {
        if (!part_) return;
        auto v = panel_->valuesOf(ColorPanel::Hsb, panel_->color());
        if (part_ == 2) {
            double h = std::round(hue(e->position() - center()));
            if (e->modifiers() & Qt::ShiftModifier) h = std::round(h / 45) * 45;
            v[0] = float(std::fmod(h, 360));
        } else {
            const auto sb = colorAt(e->position());
            v[1] = float(sb[0] * 100);
            v[2] = float(sb[1] * 100);
        }
        panel_->setValues(ColorPanel::Hsb, v);
    }
    ColorPanel* panel_;
    int part_ = 0; // 1 triangle, 2 anneau
};

// Rampe sous les curseurs : un clic prend la couleur (Alt : pour l'autre carré), Maj + clic passe à la rampe suivante
class ColorRampView : public QWidget {
public:
    explicit ColorRampView(ColorPanel* panel) : panel_(panel)
    {
        setMinimumHeight(16);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::CrossCursor);
    }
    void refresh()
    {
        stale_ = true;
        update();
    }

protected:
    void resizeEvent(QResizeEvent*) override { stale_ = true; }
    void paintEvent(QPaintEvent*) override
    {
        if (stale_) { // les conversions par profil ne se font que si la rampe change, sur une image réduite
            const bool web = panel_->webSafeRamp();
            image_ = QImage(std::clamp(width() / 2, 8, 200), std::clamp(height() / 2, 4, 60), QImage::Format_RGB32);
            for (int y = 0; y < image_.height(); ++y)
                for (int x = 0; x < image_.width(); ++x)
                    image_.setPixelColor(x, y, panel_->rampColor((x + 0.5) / image_.width(), (y + 0.5) / image_.height()));
            smooth_ = !web;
            stale_ = false;
        }
        QPainter p(this);
        p.setRenderHint(QPainter::SmoothPixmapTransform, smooth_);
        p.drawImage(rect(), image_);
        p.setPen(QColor(0, 0, 0, 90));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton) return;
        if (e->modifiers() & Qt::ShiftModifier) return panel_->setRamp((panel_->ramp() + 1) % ColorPanel::RampCount);
        ends_ = {panel_->tools_->foreground, panel_->tools_->background};
        drag_ = true;
        pick(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (drag_) pick(e);
    }
    void mouseReleaseEvent(QMouseEvent*) override
    {
        drag_ = false;
        refresh();
    }

public:
    // Un glisser sur « Couleurs actuelles » garde les bouts qu'il avait au départ
    std::optional<std::array<QColor, 2>> ends() const { return drag_ ? std::optional(ends_) : std::nullopt; }

private:
    void pick(QMouseEvent* e)
    {
        panel_->pickRamp(std::clamp(e->position().x() / width(), 0.0, 1.0), std::clamp(e->position().y() / height(), 0.0, 1.0), e->modifiers() & Qt::AltModifier);
    }
    ColorPanel* panel_;
    QImage image_;
    std::array<QColor, 2> ends_;
    bool stale_ = true, smooth_ = true, drag_ = false;
};

ColorPanel::ColorPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    const QSettings settings;
    mode_ = static_cast<Mode>(std::clamp(settings.value(QStringLiteral("colorPanel/mode")).toInt(), 0, ModeCount - 1));
    ramp_ = static_cast<Ramp>(std::clamp(settings.value(QStringLiteral("colorPanel/ramp")).toInt(), 0, RampCount - 1));
    webRamp_ = settings.value(QStringLiteral("colorPanel/webRamp")).toBool();
    auto* main = new QVBoxLayout(this);
    main->setContentsMargins(8, 8, 8, 8);
    main->setSpacing(6);
    auto* top = new QHBoxLayout;
    top->setSpacing(kGap);
    main->addLayout(top, 4);
    auto* left = new QVBoxLayout;
    left->setSpacing(4);
    top->addLayout(left);
    well_ = new ColorWell(tools, this);
    well_->editing = [this] { return background_; };
    connect(well_, &ColorWell::editRequested, this, &ColorPanel::editBackground);
    connect(well_, &ColorWell::changed, this, [this] {
        refresh();
        emit changed();
    });
    left->addWidget(well_);
    // Alertes : une icône, puis la couleur la plus proche qui passe ; un clic la prend
    const auto warning = [&](const char* name, const QString& tip, auto nearest) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1String(name));
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setIconSize({36, 16});
        b->setToolTip(tip);
        connect(b, &QToolButton::clicked, this, [this, nearest] {
            if (const auto c = nearest()) setColor(*c);
        });
        QSizePolicy keep = b->sizePolicy();
        keep.setRetainSizeWhenHidden(true); // les curseurs à côté ne bougent pas quand l'alerte va et vient
        b->setSizePolicy(keep);
        left->addWidget(b);
        return b;
    };
    gamut_ = warning("gamutWarning", tr("Non imprimable : cliquez pour la couleur imprimable la plus proche"), [this] { return printable(); });
    web_ = warning("webWarning", tr("Pas une couleur Web : cliquez pour la couleur Web la plus proche"), [this] { return webColor(); });
    left->addStretch();
    menu_ = new QToolButton;
    menu_->setObjectName(QStringLiteral("colorPanelMenu"));
    menu_->setText(QStringLiteral("\u2261"));
    menu_->setAutoRaise(true);
    menu_->setPopupMode(QToolButton::InstantPopup);
    menu_->setToolTip(tr("Menu du panneau Couleur"));
    auto* menu = new QMenu(menu_);
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        fillMenu(*menu, false);
    });
    menu_->setMenu(menu);
    menu_->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
    left->addWidget(menu_);
    rampView_ = new ColorRampView(this);
    rampView_->setObjectName(QStringLiteral("colorRamp"));
    main->addWidget(rampView_, 1);
    setMinimumSize(220, 150);
    rebuild();
}

QString ColorPanel::modeName(int mode)
{
    switch (mode) {
    case HueCube: return tr("Cube de teinte");
    case BrightnessCube: return tr("Cube de luminosité");
    case Wheel: return tr("Roue chromatique");
    case GrayscaleSlider: return tr("Curseur Niveaux de gris");
    case RgbSliders: return tr("Curseurs RVB");
    case HsbSliders: return tr("Curseurs TSL");
    case CmykSliders: return tr("Curseurs CMJN");
    case LabSliders: return tr("Curseurs Lab");
    case WebSliders: return tr("Curseurs Couleurs Web");
    default: return {};
    }
}

QString ColorPanel::rampName(int ramp)
{
    switch (ramp) {
    case RgbSpectrum: return tr("Spectre RVB");
    case CmykSpectrum: return tr("Spectre CMJN");
    case GrayscaleRamp: return tr("Rampe de gris");
    case CurrentColors: return tr("Couleurs actuelles");
    default: return {};
    }
}

void ColorPanel::setMode(int mode)
{
    mode_ = static_cast<Mode>(std::clamp(mode, 0, ModeCount - 1));
    QSettings().setValue(QStringLiteral("colorPanel/mode"), int(mode_));
    rebuild();
}

void ColorPanel::setRamp(int ramp)
{
    ramp_ = static_cast<Ramp>(std::clamp(ramp, 0, RampCount - 1));
    QSettings().setValue(QStringLiteral("colorPanel/ramp"), int(ramp_));
    rampView_->refresh();
}

void ColorPanel::setWebSafeRamp(bool on)
{
    webRamp_ = on;
    QSettings().setValue(QStringLiteral("colorPanel/webRamp"), on);
    rampView_->refresh();
}

void ColorPanel::setDocument(std::shared_ptr<const img::CmykSpace> space, bool alphaTarget)
{
    if (space == space_ && alphaTarget == alphaTarget_) return;
    if (space != space_)
        for (auto& k : kept_) k.erase(Cmyk); // d'autres encres pour la même couleur
    space_ = std::move(space);
    if (alphaTarget != alphaTarget_) {
        alphaTarget_ = alphaTarget;
        return rebuild();
    }
    refresh();
}

void ColorPanel::editBackground(bool on)
{
    background_ = on;
    refresh();
}

void ColorPanel::setColor(const QColor& c, bool other)
{
    (background_ != other ? tools_->background : tools_->foreground) = c;
    refresh();
    emit changed();
}

ColorPanel::Model ColorPanel::modelOf(Mode m)
{
    switch (m) {
    case GrayscaleSlider: return Gray;
    case RgbSliders:
    case WebSliders: return Rgb;
    case CmykSliders: return Cmyk;
    case LabSliders: return Lab;
    default: return Hsb;
    }
}

QColor ColorPanel::colorOf(Model m, const std::array<float, 4>& v) const
{
    switch (m) {
    case Gray: return rgb({1 - v[0] / 100, 1 - v[0] / 100, 1 - v[0] / 100});
    case Rgb: return rgb({v[0] / 255, v[1] / 255, v[2] / 255});
    case Cmyk: return rgb(img::cmykToRgb({v[0] / 100, v[1] / 100, v[2] / 100, v[3] / 100}, space_ ? space_.get() : img::workingCmyk()));
    case Lab: return rgb(img::labToSrgb({v[0], v[1], v[2]}));
    case Hsb: break;
    }
    return QColor::fromHsvF(float(std::fmod(double(v[0]), 360.0) / 360), std::clamp(v[1] / 100, 0.f, 1.f), std::clamp(v[2] / 100, 0.f, 1.f)).toRgb();
}

std::array<float, 4> ColorPanel::valuesOf(Model m, const QColor& c) const
{
    const auto& kept = kept_[background_];
    const auto old = kept.find(m);
    if (old != kept.end() && colorOf(m, old->second).rgb() == c.rgb()) return old->second; // telles que saisies
    const auto f = floats(c);
    switch (m) {
    case Gray: return {(1 - img::rgbToGray(f)) * 100, 0, 0, 0};
    case Rgb: return {f[0] * 255, f[1] * 255, f[2] * 255, 0};
    case Cmyk: {
        const auto k = img::rgbToCmyk(f, space_ ? space_.get() : img::workingCmyk());
        return {k[0] * 100, k[1] * 100, k[2] * 100, k[3] * 100};
    }
    case Lab: {
        const auto l = img::srgbToLab(f);
        return {l[0], l[1], l[2], 0};
    }
    case Hsb: break;
    }
    std::array<float, 4> v{std::max(0.f, c.hsvHueF()) * 360, c.hsvSaturationF() * 100, c.valueF() * 100, 0};
    if (old != kept.end()) { // un gris garde la teinte d'avant, un noir sa saturation aussi
        if (v[2] < 1) v[0] = old->second[0], v[1] = old->second[1];
        else if (v[1] < 1) v[0] = old->second[0];
    }
    return v;
}

std::array<float, 4> ColorPanel::values() const { return valuesOf(modelOf(mode()), color()); }

void ColorPanel::setValues(Model m, const std::array<float, 4>& v)
{
    auto& kept = kept_[background_];
    const QColor c = colorOf(m, v);
    kept[m] = v;
    if (m != Hsb && c.hsvHueF() >= 0 && c.hsvSaturationF() >= 0.01f && c.valueF() >= 0.01f) kept[Hsb] = {c.hsvHueF() * 360, c.hsvSaturationF() * 100, c.valueF() * 100, 0};
    setColor(c);
}

void ColorPanel::setChannel(int channel, double value, const std::array<float, 4>* anchor)
{
    const Model m = modelOf(mode());
    const bool web = mode() == WebSliders;
    const auto i = static_cast<size_t>(channel);
    if (web) value = std::round(value / 51) * 51;
    auto v = values();
    if (anchor) { // règle de PhotoCraft : en proportion, ou du même écart si l'une des deux est à zéro
        v = *anchor;
        const double from = v[i], top = m == Cmyk ? 100 : 255;
        if (static_cast<float>(value) != v[i])
            for (size_t k = 0; k < (m == Cmyk ? 4u : 3u); ++k) {
                if (k == i) continue;
                double x = from > 0 && v[k] > 0 ? v[k] * value / from : v[k] + value - from;
                if (web) x = std::round(x / 51) * 51;
                v[k] = static_cast<float>(std::clamp(x, 0.0, top));
            }
    }
    v[i] = static_cast<float>(value);
    setValues(m, v);
}

QColor ColorPanel::colorWith(int channel, double value) const
{
    const Model m = modelOf(mode());
    auto v = values();
    if (m == Hsb && channel == 0) v[1] = v[2] = 100; // la piste de la teinte montre les teintes pures
    v[static_cast<size_t>(channel)] = static_cast<float>(mode() == WebSliders ? std::round(value / 51) * 51 : value);
    return colorOf(m, v);
}

std::optional<QColor> ColorPanel::printable() const
{
    if (const auto near = img::printableWarning(floats(color()), space_ ? space_.get() : img::workingCmyk())) return rgb(*near);
    return std::nullopt;
}

std::optional<QColor> ColorPanel::webColor() const
{
    if (mode() != WebSliders) return std::nullopt;
    if (const auto near = img::notWebSafe(floats(color()))) return rgb(*near);
    return std::nullopt;
}

// Spectre : blanc en haut, teinte pleine au milieu, noir en bas ; le spectre CMJN passe ses couleurs par les encres, comme l'alerte
QColor ColorPanel::rampColor(double x, double y) const
{
    if (webRamp_) { // une grille de couleurs Web : le centre de la case
        x = (std::min(std::floor(x * kRampCellsX), kRampCellsX - 1.0) + 0.5) / kRampCellsX;
        y = (std::min(std::floor(y * kRampCellsY), kRampCellsY - 1.0) + 0.5) / kRampCellsY;
    }
    std::array<float, 3> c;
    switch (ramp()) {
    case GrayscaleRamp: c.fill(static_cast<float>(1 - x)); break;
    case CurrentColors: {
        const auto ends = rampView_->ends().value_or(std::array<QColor, 2>{tools_->foreground, tools_->background});
        const auto a = floats(ends[0]), b = floats(ends[1]);
        for (size_t i = 0; i < 3; ++i) c[i] = a[i] + (b[i] - a[i]) * static_cast<float>(x);
        break;
    }
    default:
        c = floats(QColor::fromHsvF(float(std::min(x, 0.9999)), float(y < 0.5 ? y * 2 : 1), float(y < 0.5 ? 1 : 1 - (y - 0.5) * 2)));
        if (ramp() == CmykSpectrum)
            if (const auto near = img::printableWarning(c, space_ ? space_.get() : img::workingCmyk())) c = *near;
    }
    return rgb(webRamp_ ? img::webSafe(c) : c);
}

void ColorPanel::pickRamp(double x, double y, bool other) { setColor(rampColor(x, y), other); }

// Les vues du mode : cube et lecture, roue, ou une rangée par couche
void ColorPanel::rebuild()
{
    spins_.clear();
    hex_ = nullptr;
    auto* old = body_;
    body_ = new QWidget;
    body_->setObjectName(QStringLiteral("colorBody"));
    auto* v = new QVBoxLayout(body_);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(4);
    const Mode m = mode();
    const auto spin = [this](int i, const Channel& c) {
        auto* s = new QSpinBox;
        s->setObjectName(QStringLiteral("colorChannel%1").arg(i));
        s->setRange(c.min, c.max);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons);
        s->setFixedWidth(42);
        s->setKeyboardTracking(false);
        spins_.push_back(s);
        return s;
    };
    // L, a et b de Lab ne se traduisent pas (le L de TSL devient B en anglais)
    const auto label = [m](const Channel& c) { return m == LabSliders ? QString::fromUtf8(c.label) : QCoreApplication::translate("ColorPanel", c.label); };
    if (m <= BrightnessCube) {
        auto* cube = new ColorCubeView(this, m == HueCube);
        cube->setObjectName(QStringLiteral("colorCube"));
        v->addWidget(cube, 1);
        // Lecture : code hexadécimal, puis R, V et B
        auto* row = new QHBoxLayout;
        row->setSpacing(3);
        hex_ = new QLineEdit;
        hex_->setObjectName(QStringLiteral("colorHex"));
        hex_->setMaxLength(7);
        hex_->setFixedWidth(hex_->fontMetrics().horizontalAdvance(QStringLiteral("#DDDDDD")) + 22);
        hex_->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("#?[0-9A-Fa-f]{0,6}")), hex_));
        hex_->setToolTip(tr("Code hexadécimal"));
        connect(hex_, &QLineEdit::editingFinished, this, [this] {
            const QString t = hex_->text().remove(QLatin1Char('#'));
            const QColor c(QLatin1Char('#') + t);
            if (t.size() == 6 && c.isValid() && c.rgb() != color().rgb()) setColor(c);
            else refresh();
        });
        row->addWidget(hex_);
        row->addStretch();
        for (int i = 0; i < 3; ++i) {
            auto* s = spin(i, kRgbRows[i]);
            s->setFixedWidth(34);
            s->setToolTip(label(kRgbRows[i]));
            connect(s, &QSpinBox::valueChanged, this, [this] {
                if (!syncing_) setColor(QColor(spins_[0]->value(), spins_[1]->value(), spins_[2]->value()));
            });
            row->addWidget(s);
        }
        v->addLayout(row);
    } else if (m == Wheel) {
        auto* wheel = new ColorWheelView(this);
        wheel->setObjectName(QStringLiteral("colorWheel"));
        v->addWidget(wheel, 1);
        auto* add = new QToolButton;
        add->setObjectName(QStringLiteral("addSwatch"));
        add->setText(QStringLiteral("+"));
        add->setAutoRaise(true);
        add->setToolTip(tr("Ajouter au nuancier"));
        connect(add, &QToolButton::clicked, this, [this] { SwatchStore::instance().add(color(), SwatchStore::instance().nextName()); });
        v->addWidget(add, 0, Qt::AlignRight);
    } else {
        auto* grid = new QGridLayout;
        grid->setHorizontalSpacing(4);
        grid->setVerticalSpacing(3);
        v->addLayout(grid);
        v->addStretch();
        const Model model = modelOf(m);
        const std::vector<Channel> rows = model == Gray  ? std::vector<Channel>(std::begin(kGrayRow), std::end(kGrayRow))
                                          : model == Rgb  ? std::vector<Channel>(std::begin(kRgbRows), std::end(kRgbRows))
                                          : model == Cmyk ? std::vector<Channel>(std::begin(kCmykRows), std::end(kCmykRows))
                                          : model == Lab  ? std::vector<Channel>(std::begin(kLabRows), std::end(kLabRows))
                                                          : std::vector<Channel>(std::begin(kHsbRows), std::end(kHsbRows));
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            const Channel c = rows[static_cast<size_t>(i)];
            grid->addWidget(new QLabel(label(c)), i, 0);
            auto* track = new ChannelTrack;
            track->setObjectName(QStringLiteral("colorTrack%1").arg(i));
            track->color = [this, i, c](double t) { return colorWith(i, c.min + t * (c.max - c.min)); };
            track->position = [this, i, c] { return std::clamp((double(values()[static_cast<size_t>(i)]) - c.min) / (c.max - c.min), 0.0, 1.0); };
            auto anchor = std::make_shared<std::optional<std::array<float, 4>>>();
            const bool tandem = model == Rgb || model == Cmyk;
            track->moved = [this, i, c, anchor, tandem](double t, bool together) {
                if (together && tandem && !*anchor) *anchor = values();
                if (!together) anchor->reset();
                setChannel(i, c.min + t * (c.max - c.min), *anchor ? &**anchor : nullptr);
            };
            track->released = [anchor] { anchor->reset(); };
            grid->addWidget(track, i, 1);
            auto* s = spin(i, c);
            if (m == WebSliders) s->setSingleStep(51);
            connect(s, &QSpinBox::valueChanged, this, [this, i](int value) {
                if (!syncing_) setChannel(i, value);
            });
            grid->addWidget(s, i, 2);
            grid->addWidget(new QLabel(QString::fromUtf8(c.unit)), i, 3);
        }
        grid->setColumnStretch(1, 1);
    }
    auto* top = static_cast<QHBoxLayout*>(layout()->itemAt(0)->layout());
    if (old) {
        top->removeWidget(old);
        old->hide();
        old->setParent(nullptr);
        old->deleteLater(); // son menu ou son curseur peut être en cours
    }
    top->addWidget(body_, 1);
    rampView_->setVisible(m >= GrayscaleSlider);
    refresh();
}

void ColorPanel::refresh()
{
    const QColor c = color();
    syncing_ = true;
    const bool cube = mode() <= BrightnessCube;
    const auto v = cube ? std::array<float, 4>{float(c.red()), float(c.green()), float(c.blue()), 0} : values();
    for (size_t i = 0; i < spins_.size(); ++i) spins_[i]->setValue(static_cast<int>(std::lround(v[i])));
    if (hex_) hex_->setText(c.name());
    syncing_ = false;
    const auto chip = [this](QToolButton* b, const QString& icon, const std::optional<QColor>& near) {
        b->setVisible(near.has_value());
        if (!near) return;
        QPixmap px(QSize(36, 16) * devicePixelRatioF());
        px.setDevicePixelRatio(devicePixelRatioF());
        px.fill(Qt::transparent);
        QPainter p(&px);
        p.drawPixmap(0, 0, icons::pixmap(icon, 16, palette().color(QPalette::WindowText)));
        p.fillRect(QRect(21, 1, 14, 14), Qt::black);
        p.fillRect(QRect(22, 2, 12, 12), *near);
        p.end();
        b->setIcon(px);
    };
    chip(gamut_, QStringLiteral("triangle-alert"), mode() == Wheel ? std::nullopt : printable());
    chip(web_, QStringLiteral("box"), webColor());
    well_->update();
    for (QWidget* w : body_->findChildren<QWidget*>()) w->update();
    if (ramp() == CurrentColors && !rampView_->ends()) rampView_->refresh();
    else rampView_->update();
}

// Menu du panneau : les neuf vues, les copies, puis les rampes ; celui de la rampe n'a que les dernières
void ColorPanel::fillMenu(QMenu& menu, bool rampOnly)
{
    const auto choice = [&](const QString& name, bool on, auto run) {
        QAction* a = menu.addAction(name, this, run);
        a->setCheckable(true);
        a->setChecked(on);
    };
    if (!rampOnly) {
        for (int m = 0; m < ModeCount; ++m) choice(modeName(m), m == mode(), [this, m] { setMode(m); });
        menu.addSeparator();
        menu.addAction(tr("Copier la couleur en HTML"), this, [this] { QApplication::clipboard()->setText(QStringLiteral("color=\"%1\"").arg(color().name())); });
        menu.addAction(tr("Copier le code hexadécimal de la couleur"), this, [this] { QApplication::clipboard()->setText(color().name().mid(1)); });
        menu.addSeparator();
    }
    for (int r = 0; r < RampCount; ++r) choice(rampName(r), r == ramp(), [this, r] { setRamp(r); });
    menu.addSeparator();
    choice(tr("Rampe en couleurs Web"), webRamp_, [this] { setWebSafeRamp(!webRamp_); });
}

void ColorPanel::contextMenuEvent(QContextMenuEvent* e)
{
    QMenu menu;
    fillMenu(menu, rampView_->isVisible() && rampView_->geometry().contains(e->pos()));
    menu.exec(e->globalPos());
}

// ---------------------------------------------------------------- nuancier

SwatchStore& SwatchStore::instance()
{
    static SwatchStore store;
    return store;
}

QList<QPair<QColor, QString>> SwatchStore::user() const
{
    QList<QPair<QColor, QString>> out;
    QSettings s;
    const int n = s.beginReadArray(QStringLiteral("swatches"));
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        const QColor c(s.value(QStringLiteral("color")).toString());
        if (c.isValid()) out.append({c, s.value(QStringLiteral("name")).toString()});
    }
    s.endArray();
    return out;
}

void SwatchStore::add(const QColor& color, const QString& name)
{
    QList<QPair<QColor, QString>> all = user();
    all.append({color, name});
    QSettings s;
    s.beginWriteArray(QStringLiteral("swatches"), static_cast<int>(all.size()));
    for (int i = 0; i < all.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue(QStringLiteral("color"), all[i].first.name());
        s.setValue(QStringLiteral("name"), all[i].second);
    }
    s.endArray();
    emit changed();
}

QString SwatchStore::nextName() const
{
    return tr("Nuancier %1").arg(user().size() + 1);
}

SwatchesPanel::SwatchesPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setMinimumSize(220, 100);
    setMouseTracking(true);
    reload();
    connect(&SwatchStore::instance(), &SwatchStore::changed, this, &SwatchesPanel::reload);
}

void SwatchesPanel::reload()
{
    colors_.clear();
    names_.clear();
    for (int g = 0; g <= 10; ++g) colors_ << QColor::fromHsvF(0, 0, float(1 - g / 10.0)); // gris
    // Teintes vives, claires, puis sombres
    for (const auto& [s, v] : {std::pair{1.0, 1.0}, std::pair{0.45, 1.0}, std::pair{1.0, 0.6}, std::pair{0.6, 0.35}})
        for (int h = 0; h < 12; ++h) colors_ << QColor::fromHsvF(float(h / 12.0), float(s), float(v));
    for (int i = 0; i < colors_.size(); ++i) names_ << QString();
    for (const auto& [c, name] : SwatchStore::instance().user()) { // les nuances de l'utilisateur, à la suite
        colors_ << c;
        names_ << name;
    }
    update();
}

void SwatchesPanel::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const int cols = columns();
    for (int i = 0; i < colors_.size(); ++i) {
        const QRect r(6 + (i % cols) * kCell, 6 + (i / cols) * kCell, kCell - 2, kCell - 2);
        p.fillRect(r, Qt::black);
        p.fillRect(r.adjusted(1, 1, -1, -1), colors_[i]);
    }
}

void SwatchesPanel::mousePressEvent(QMouseEvent* e)
{
    const QPoint pos = e->position().toPoint() - QPoint(6, 6);
    if (pos.x() < 0 || pos.y() < 0 || pos.x() / kCell >= columns()) return;
    const int i = (pos.y() / kCell) * columns() + pos.x() / kCell;
    if (i >= colors_.size()) return;
    if (!names_.value(i).isEmpty()) setToolTip(names_[i]);
    // Clic : couleur de premier plan ; Ctrl + clic : couleur d'arrière-plan
    (e->modifiers() & Qt::ControlModifier ? tools_->background : tools_->foreground) = colors_[i];
    emit changed();
}

#include "colorpanel.h"

#include "colorwell.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSettings>

namespace {
constexpr int kMargin = 8, kWell = 48, kHueWidth = 18, kGap = 8;
}

ColorPanel::ColorPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    well_ = new ColorWell(tools, this);
    well_->move(kMargin, kMargin);
    connect(well_, &ColorWell::changed, this, [this] {
        refresh();
        emit changed();
    });
    setMinimumSize(220, 150);
    refresh();
}

QRect ColorPanel::squareRect() const
{
    const int x = kMargin + kWell + kGap;
    return {x, kMargin, std::max(20, width() - x - kGap - kHueWidth - kMargin), std::max(20, height() - 2 * kMargin)};
}

QRect ColorPanel::hueRect() const
{
    return {width() - kMargin - kHueWidth, kMargin, kHueWidth, std::max(20, height() - 2 * kMargin)};
}

void ColorPanel::refresh()
{
    const QColor c = tools_->foreground;
    // Une couleur grise n'a pas de teinte : on garde celle qui est affichée.
    if (c.hsvHueF() >= 0) hue_ = c.hsvHueF();
    sat_ = c.hsvSaturationF();
    val_ = c.valueF();
    well_->update();
    update();
}

void ColorPanel::resizeEvent(QResizeEvent*)
{
    squareHue_ = -1;
}

void ColorPanel::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    const QRect sq = squareRect(), hr = hueRect();

    if (squareHue_ != hue_ || square_.size() != sq.size()) {
        square_ = QImage(sq.size(), QImage::Format_RGB32);
        for (int y = 0; y < sq.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(square_.scanLine(y));
            const double v = 1.0 - y / double(sq.height() - 1);
            for (int x = 0; x < sq.width(); ++x) line[x] = QColor::fromHsvF(float(hue_), float(x / double(sq.width() - 1)), float(v)).rgb();
        }
        squareHue_ = hue_;
    }
    p.drawImage(sq.topLeft(), square_);
    for (int y = 0; y < hr.height(); ++y) {
        p.setPen(QColor::fromHsvF(float(1.0 - y / double(hr.height())), 1, 1));
        p.drawLine(hr.left(), hr.top() + y, hr.right(), hr.top() + y);
    }

    // Repères : cercle dans le carré, curseur sur la bande de teinte
    p.setRenderHint(QPainter::Antialiasing);
    const QPointF mark(sq.left() + sat_ * (sq.width() - 1), sq.top() + (1 - val_) * (sq.height() - 1));
    p.setPen(QPen(Qt::black, 1));
    p.drawEllipse(mark, 6, 6);
    p.setPen(QPen(Qt::white, 1));
    p.drawEllipse(mark, 5, 5);
    const int hy = hr.top() + static_cast<int>((1 - hue_) * (hr.height() - 1));
    p.setPen(QPen(Qt::white, 2));
    p.drawLine(hr.left() - 2, hy, hr.right() + 2, hy);
}

void ColorPanel::pickAt(QPoint pos)
{
    const QRect sq = squareRect(), hr = hueRect();
    if (drag_ == Drag::Square) {
        sat_ = std::clamp((pos.x() - sq.left()) / double(sq.width() - 1), 0.0, 1.0);
        val_ = 1 - std::clamp((pos.y() - sq.top()) / double(sq.height() - 1), 0.0, 1.0);
    } else if (drag_ == Drag::Hue) {
        hue_ = std::clamp(1 - (pos.y() - hr.top()) / double(hr.height() - 1), 0.0, 0.999);
    } else {
        return;
    }
    tools_->foreground = QColor::fromHsvF(float(hue_), float(sat_), float(val_));
    well_->update();
    update();
    emit changed();
}

void ColorPanel::mousePressEvent(QMouseEvent* e)
{
    const QPoint pos = e->position().toPoint();
    drag_ = squareRect().contains(pos) ? Drag::Square : hueRect().adjusted(-3, 0, 3, 0).contains(pos) ? Drag::Hue : Drag::None;
    pickAt(pos);
}

void ColorPanel::mouseMoveEvent(QMouseEvent* e)
{
    pickAt(e->position().toPoint());
}

void ColorPanel::mouseReleaseEvent(QMouseEvent*)
{
    drag_ = Drag::None;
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

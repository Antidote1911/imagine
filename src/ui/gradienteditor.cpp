#include "gradienteditor.h"

#include "adjustdialogs.h"
#include "colorpicker.h"
#include "gradientpicker.h"
#include "toolcolor.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace {

constexpr int kMargin = 10;    // de part et d'autre de la barre : la place des repères des bouts
constexpr int kMarker = 12;    // hauteur d'une rangée de repères
constexpr int kBar = 26;       // hauteur de la barre
constexpr int kRemove = 24;    // tiré plus loin que ça de sa rangée, l'arrêt est supprimé

std::array<float, 3> rgbOf(const QColor& c) { return toolRgb(c, true); }

QColor colorOf(const img::GradientPreset::ColorStop& c, const QColor& fg, const QColor& bg)
{
    if (c.source == img::GradientPreset::Source::Foreground) return fg;
    if (c.source == img::GradientPreset::Source::Background) return bg;
    return codedColor(c.rgb);
}

} // namespace

GradientBar::GradientBar(img::GradientPreset gradient, QColor foreground, QColor background, QWidget* parent)
    : QWidget(parent), gradient_(std::move(gradient)), foreground_(std::move(foreground)), background_(std::move(background))
{
    setMinimumSize(360, kMarker * 2 + kBar + 4);
    setMouseTracking(false);
    if (gradient_.colors.empty()) gradient_.colors = {{0, img::GradientPreset::Source::Foreground, {}}, {1, img::GradientPreset::Source::Background, {}}};
    if (gradient_.opacity.empty()) gradient_.opacity = {{0, 1}, {1, 1}};
    fitMidpoints();
}

void GradientBar::setGradient(const img::GradientPreset& g)
{
    gradient_ = g;
    if (gradient_.colors.empty()) gradient_.colors = {{0, img::GradientPreset::Source::Foreground, {}}, {1, img::GradientPreset::Source::Background, {}}};
    if (gradient_.opacity.empty()) gradient_.opacity = {{0, 1}, {1, 1}};
    fitMidpoints();
    selection_ = {};
    update();
    emit selectionChanged();
    emit changed();
}

void GradientBar::setMethod(img::GradientMethod m)
{
    method_ = m;
    update();
}

void GradientBar::fitMidpoints()
{
    // Un milieu par segment (au milieu s'il manque)
    gradient_.colorMidpoints.resize(gradient_.colors.size() > 1 ? gradient_.colors.size() - 1 : 0, 0.5f);
    gradient_.opacityMidpoints.resize(gradient_.opacity.size() > 1 ? gradient_.opacity.size() - 1 : 0, 0.5f);
}

QRect GradientBar::barRect() const { return {kMargin, kMarker + 2, width() - 2 * kMargin, kBar}; }

float GradientBar::toT(int x) const { return std::clamp(static_cast<float>(x - kMargin) / std::max(1, width() - 2 * kMargin), 0.0f, 1.0f); }

int GradientBar::toX(float t) const { return kMargin + static_cast<int>(std::lround(t * static_cast<float>(width() - 2 * kMargin))); }

std::vector<float>& GradientBar::mids(Row r) { return r == Row::Color ? gradient_.colorMidpoints : gradient_.opacityMidpoints; }

int GradientBar::stopCount(Row r) const { return static_cast<int>(r == Row::Color ? gradient_.colors.size() : gradient_.opacity.size()); }

float GradientBar::stopAt(Row r, int i) const
{
    return r == Row::Color ? gradient_.colors[static_cast<size_t>(i)].location : gradient_.opacity[static_cast<size_t>(i)].first;
}

QPoint GradientBar::markerPoint(Selection s) const
{
    const QRect bar = barRect();
    const int y = s.row == Row::Opacity ? bar.top() - kMarker / 2 - 1 : bar.bottom() + kMarker / 2 + 2;
    float t = stopAt(s.row, s.index);
    if (s.midpoint && s.index + 1 < stopCount(s.row)) {
        const float a = stopAt(s.row, s.index), b = stopAt(s.row, s.index + 1);
        const auto& m = s.row == Row::Color ? gradient_.colorMidpoints : gradient_.opacityMidpoints;
        t = a + (b - a) * (static_cast<size_t>(s.index) < m.size() ? m[static_cast<size_t>(s.index)] : 0.5f);
    }
    return {toX(t), y};
}

std::optional<GradientBar::Selection> GradientBar::hit(QPoint p) const
{
    const QRect bar = barRect();
    Row row;
    if (p.y() < bar.top()) row = Row::Opacity;
    else if (p.y() > bar.bottom()) row = Row::Color;
    else return std::nullopt;
    // Les arrêts d'abord, puis les milieux de l'arrêt choisi
    int best = -1, bestDist = 7;
    for (int i = 0; i < stopCount(row); ++i)
        if (const int d = std::abs(toX(stopAt(row, i)) - p.x()); d < bestDist) best = i, bestDist = d;
    if (best >= 0) return Selection{row, best, false};
    if (selection_.row == row)
        for (int seg : {selection_.index - 1, selection_.index})
            if (seg >= 0 && seg + 1 < stopCount(row) && std::abs(markerPoint({row, seg, true}).x() - p.x()) < 5) return Selection{row, seg, true};
    return std::nullopt;
}

void GradientBar::select(Selection s)
{
    selection_ = s;
    update();
    emit selectionChanged();
}

float GradientBar::location() const
{
    if (selection_.index < 0) return 0;
    if (selection_.midpoint) {
        const auto& m = selection_.row == Row::Color ? gradient_.colorMidpoints : gradient_.opacityMidpoints;
        return static_cast<size_t>(selection_.index) < m.size() ? m[static_cast<size_t>(selection_.index)] : 0.5f;
    }
    return stopAt(selection_.row, selection_.index);
}

void GradientBar::setLocation(float v)
{
    if (selection_.index < 0) return;
    if (selection_.midpoint) {
        auto& m = mids(selection_.row);
        if (static_cast<size_t>(selection_.index) < m.size()) m[static_cast<size_t>(selection_.index)] = std::clamp(v, 0.05f, 0.95f);
    } else if (selection_.row == Row::Color) {
        gradient_.colors[static_cast<size_t>(selection_.index)].location = std::clamp(v, 0.0f, 1.0f);
    } else {
        gradient_.opacity[static_cast<size_t>(selection_.index)].first = std::clamp(v, 0.0f, 1.0f);
    }
    sortKeeping();
    update();
    emit changed();
}

float GradientBar::opacity() const
{
    if (selection_.index < 0 || selection_.row != Row::Opacity || selection_.midpoint) return 1;
    return gradient_.opacity[static_cast<size_t>(selection_.index)].second;
}

void GradientBar::setOpacity(float v)
{
    if (selection_.index < 0 || selection_.row != Row::Opacity || selection_.midpoint) return;
    gradient_.opacity[static_cast<size_t>(selection_.index)].second = std::clamp(v, 0.0f, 1.0f);
    update();
    emit changed();
}

img::GradientPreset::ColorStop GradientBar::color() const
{
    if (selection_.index < 0 || selection_.row != Row::Color || selection_.midpoint) return {};
    return gradient_.colors[static_cast<size_t>(selection_.index)];
}

void GradientBar::setColor(const img::GradientPreset::ColorStop& c)
{
    if (selection_.index < 0 || selection_.row != Row::Color || selection_.midpoint) return;
    auto& stop = gradient_.colors[static_cast<size_t>(selection_.index)];
    stop.source = c.source;
    stop.rgb = c.rgb;
    update();
    emit changed();
}

bool GradientBar::canDelete() const { return selection_.index >= 0 && !selection_.midpoint && stopCount(selection_.row) > 2; }

void GradientBar::deleteSelected()
{
    if (!canDelete()) return;
    const size_t i = static_cast<size_t>(selection_.index);
    auto& m = mids(selection_.row);
    // Le segment qui disparaît emporte son milieu
    if (!m.empty()) m.erase(m.begin() + static_cast<std::ptrdiff_t>(std::min(i, m.size() - 1)));
    if (selection_.row == Row::Color) gradient_.colors.erase(gradient_.colors.begin() + static_cast<std::ptrdiff_t>(i));
    else gradient_.opacity.erase(gradient_.opacity.begin() + static_cast<std::ptrdiff_t>(i));
    fitMidpoints();
    selection_.index = std::max(0, selection_.index - 1);
    update();
    emit selectionChanged();
    emit changed();
}

void GradientBar::sortKeeping()
{
    // Les arrêts restent triés ; l'arrêt choisi garde la sélection (les milieux suivent les segments)
    if (selection_.midpoint) return;
    if (selection_.row == Row::Color) {
        auto& v = gradient_.colors;
        const auto moved = v[static_cast<size_t>(selection_.index)];
        auto order = v;
        std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.location < b.location; });
        for (size_t k = 0; k < order.size(); ++k)
            if (order[k].location == moved.location && order[k].source == moved.source && order[k].rgb == moved.rgb) {
                selection_.index = static_cast<int>(k);
                break;
            }
        v = order;
    } else {
        auto& v = gradient_.opacity;
        const auto moved = v[static_cast<size_t>(selection_.index)];
        auto order = v;
        std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t k = 0; k < order.size(); ++k)
            if (order[k] == moved) {
                selection_.index = static_cast<int>(k);
                break;
            }
        v = order;
    }
}

void GradientBar::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRect bar = barRect();
    // Damier sous le dégradé, puis le dégradé lui-même
    const img::GradientStops stops = img::resolveGradient(gradient_, rgbOf(foreground_), rgbOf(background_), method_);
    QImage im(bar.size(), QImage::Format_RGB32);
    for (int x = 0; x < im.width(); ++x) {
        const auto c = img::sampleGradient(stops, im.width() > 1 ? static_cast<float>(x) / static_cast<float>(im.width() - 1) : 0.0f);
        for (int y = 0; y < im.height(); ++y) {
            const float checker = ((x / 5 + y / 5) % 2) ? 1.0f : 0.8f;
            const auto ch = [&](size_t k) { return std::clamp(c[k] * c[3] + checker * (1 - c[3]), 0.0f, 1.0f); };
            im.setPixelColor(x, y, QColor::fromRgbF(ch(0), ch(1), ch(2)));
        }
    }
    p.drawImage(bar.topLeft(), im);
    p.setPen(QColor(20, 20, 20));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(bar).adjusted(-0.5, -0.5, 0.5, 0.5));
    // Repères : une case et une pointe vers la barre ; pointe noire pour l'arrêt choisi
    const auto marker = [&](Row row, int i) {
        const QPoint c = markerPoint({row, i, false});
        const bool chosen = selection_.row == row && selection_.index == i && !selection_.midpoint;
        const int dir = row == Row::Opacity ? 1 : -1; // vers la barre
        QPainterPath tip;
        tip.moveTo(c.x(), c.y() + dir * (kMarker / 2 + 1));
        tip.lineTo(c.x() - 5, c.y() + dir * 1);
        tip.lineTo(c.x() + 5, c.y() + dir * 1);
        tip.closeSubpath();
        p.setPen(QColor(200, 200, 200));
        p.setBrush(chosen ? QColor(0, 0, 0) : QColor(235, 235, 235));
        p.drawPath(tip);
        const QRect box(c.x() - 5, row == Row::Opacity ? c.y() - 5 : c.y(), 10, 6);
        const QColor fill = row == Row::Color ? colorOf(gradient_.colors[static_cast<size_t>(i)], foreground_, background_)
                                              : QColor::fromRgbF(1 - gradient_.opacity[static_cast<size_t>(i)].second, 1 - gradient_.opacity[static_cast<size_t>(i)].second,
                                                                 1 - gradient_.opacity[static_cast<size_t>(i)].second);
        p.setPen(chosen ? QColor(255, 255, 255) : QColor(120, 120, 120));
        p.setBrush(fill);
        p.drawRect(box);
    };
    if (gradient_.noise) return; // ses arrêts sont calculés
    for (Row row : {Row::Opacity, Row::Color})
        for (int i = 0; i < stopCount(row); ++i) marker(row, i);
    // Milieux des segments de l'arrêt choisi
    for (int seg : {selection_.index - 1, selection_.index}) {
        if (seg < 0 || seg + 1 >= stopCount(selection_.row)) continue;
        const QPoint c = markerPoint({selection_.row, seg, true});
        const bool chosen = selection_.midpoint && selection_.index == seg;
        QPolygon diamond({QPoint(c.x(), c.y() - 4), QPoint(c.x() + 4, c.y()), QPoint(c.x(), c.y() + 4), QPoint(c.x() - 4, c.y())});
        p.setPen(QColor(200, 200, 200));
        p.setBrush(chosen ? QColor(0, 0, 0) : QColor(235, 235, 235));
        p.drawPolygon(diamond);
    }
}

void GradientBar::mousePressEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton || gradient_.noise) return;
    const QPoint pos = e->position().toPoint();
    if (const auto h = hit(pos)) {
        select(*h);
        dragging_ = true;
        return;
    }
    const QRect bar = barRect();
    if (pos.y() >= bar.top() && pos.y() <= bar.bottom()) return;
    // Un clic dans une rangée vide : un nouvel arrêt, de la couleur (ou de l'opacité) du dégradé à cet endroit
    const float t = toT(pos.x());
    const img::GradientStops stops = img::resolveGradient(gradient_, rgbOf(foreground_), rgbOf(background_));
    const auto c = img::sampleGradient(stops, t);
    if (pos.y() < bar.top()) {
        gradient_.opacity.emplace_back(t, c[3]);
        gradient_.opacityMidpoints.push_back(0.5f);
        selection_ = {Row::Opacity, static_cast<int>(gradient_.opacity.size()) - 1, false};
    } else {
        gradient_.colors.push_back({t, img::GradientPreset::Source::Rgb, {c[0], c[1], c[2]}});
        gradient_.colorMidpoints.push_back(0.5f);
        selection_ = {Row::Color, static_cast<int>(gradient_.colors.size()) - 1, false};
    }
    sortKeeping();
    fitMidpoints();
    dragging_ = true;
    update();
    emit selectionChanged();
    emit changed();
}

void GradientBar::mouseMoveEvent(QMouseEvent* e)
{
    if (!dragging_) return;
    const QPoint pos = e->position().toPoint();
    const QRect bar = barRect();
    // Tiré loin de la barre, au-dessus ou au-dessous : l'arrêt sera supprimé au relâchement (Photoshop le cache déjà ; PhotoCraft #10823)
    const int away = std::max(bar.top() - kMarker - pos.y(), pos.y() - (bar.bottom() + kMarker));
    removing_ = !selection_.midpoint && canDelete() && away > kRemove;
    if (selection_.midpoint) {
        const float a = stopAt(selection_.row, selection_.index), b = stopAt(selection_.row, selection_.index + 1);
        if (b > a) setLocation((toT(pos.x()) - a) / (b - a));
    } else {
        setLocation(toT(pos.x()));
    }
    emit selectionChanged();
}

void GradientBar::mouseReleaseEvent(QMouseEvent*)
{
    if (!dragging_) return;
    if (removing_) deleteSelected();
    dragging_ = removing_ = false;
    emit dragFinished();
}

void importGradientsFile(QWidget* parent)
{
    const QString path = QFileDialog::getOpenFileName(parent, QObject::tr("Importer des dégradés"), {}, QObject::tr("Dégradés (*.grd)"));
    if (path.isEmpty()) return;
    const auto result = GradientStore::instance().importFile(path, parent);
    if (!result.error.isEmpty())
        QMessageBox::warning(parent, QObject::tr("Importer des dégradés"), QObject::tr("Les dégradés n'ont pas pu être importés : %1").arg(result.error));
    else if (!result.notes.isEmpty())
        QMessageBox::information(parent, QObject::tr("Importer des dégradés"), result.notes.join(QLatin1Char('\n')));
}

void exportGradientsFile(QWidget* parent, const std::vector<std::pair<img::GradientPreset, std::vector<std::string>>>& items)
{
    if (items.empty()) return;
    // Nom proposé : celui du dégradé, sans les caractères interdits dans un nom de fichier
    QString stem = QString::fromStdString(items.front().first.name);
    stem.remove(QRegularExpression(QStringLiteral("[/\\\\:*?\"<>|]")));
    if (stem.trimmed().isEmpty()) stem = QObject::tr("Dégradés");
    const QString path = QFileDialog::getSaveFileName(parent, QObject::tr("Exporter les dégradés"), stem.trimmed() + QStringLiteral(".grd"),
                                                      QObject::tr("Dégradés (*.grd)"));
    if (path.isEmpty()) return;
    if (const QString error = GradientStore::exportFile(path, items); !error.isEmpty())
        QMessageBox::warning(parent, QObject::tr("Exporter les dégradés"), QObject::tr("Les dégradés n'ont pas pu être exportés : %1").arg(error));
}

std::optional<img::GradientPreset> editGradient(QWidget* parent, const img::GradientPreset& start, const QColor& foreground, const QColor& background,
                                                img::GradientMethod method, const std::function<void(const img::GradientPreset&)>& live)
{
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("gradientEditor"));
    dlg.setWindowTitle(QObject::tr("Éditeur de dégradé"));
    auto* root = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    root->addLayout(left, 1);
    // Paramètres prédéfinis
    auto* presetsBox = new QGroupBox(QObject::tr("Paramètres prédéfinis"));
    auto* pl = new QVBoxLayout(presetsBox);
    auto* picker = new GradientPicker;
    picker->setObjectName(QStringLiteral("gradientPresets"));
    picker->setColors(foreground, background);
    picker->setMinimumHeight(150);
    pl->addWidget(picker);
    left->addWidget(presetsBox);
    // Nom, Nouveau
    auto* nameRow = new QHBoxLayout;
    nameRow->addWidget(new QLabel(QObject::tr("Nom :")));
    auto* name = new QLineEdit(QString::fromStdString(start.name));
    name->setObjectName(QStringLiteral("gradientName"));
    nameRow->addWidget(name, 1);
    auto* add = new QPushButton(QObject::tr("Nouveau"));
    add->setObjectName(QStringLiteral("gradientNew"));
    nameRow->addWidget(add);
    left->addLayout(nameRow);
    // Type, Lissage
    auto* typeRow = new QHBoxLayout;
    typeRow->addWidget(new QLabel(QObject::tr("Type de dégradé :")));
    auto* type = new QComboBox;
    type->addItems({QObject::tr("Uniforme"), QObject::tr("Bruit")});
    type->setObjectName(QStringLiteral("gradientType"));
    type->setCurrentIndex(start.noise ? 1 : 0);
    typeRow->addWidget(type);
    typeRow->addSpacing(16);
    auto* smoothLabel = new QLabel(QObject::tr("Lissage :"));
    typeRow->addWidget(smoothLabel);
    auto* smooth = new QDoubleSpinBox;
    smooth->setObjectName(QStringLiteral("gradientSmoothness"));
    smooth->setRange(0, 100);
    smooth->setDecimals(0);
    smooth->setSuffix(QStringLiteral(" %"));
    smooth->setValue(start.smoothness * 100);
    typeRow->addWidget(smooth);
    typeRow->addStretch(1);
    left->addLayout(typeRow);
    // La barre
    auto* bar = new GradientBar(start, foreground, background);
    bar->setObjectName(QStringLiteral("gradientBar"));
    bar->setMethod(method);
    left->addWidget(bar);
    // Arrêts
    auto* stopsBox = new QGroupBox(QObject::tr("Arrêts"));
    auto* sg = new QGridLayout(stopsBox);
    const auto percent = [](double lo, double hi) {
        auto* f = new QDoubleSpinBox;
        f->setRange(lo, hi);
        f->setDecimals(0);
        f->setSuffix(QStringLiteral(" %"));
        return f;
    };
    QDoubleSpinBox* opacity = percent(0, 100);
    opacity->setObjectName(QStringLiteral("stopOpacity"));
    QDoubleSpinBox* opacityLocation = percent(0, 100);
    opacityLocation->setObjectName(QStringLiteral("opacityLocation"));
    auto* opacityDelete = new QPushButton(QObject::tr("Supprimer"));
    opacityDelete->setObjectName(QStringLiteral("opacityDelete"));
    // L'échantillon ouvre le sélecteur de couleurs : la couleur choisie devient une couleur utilisateur
    auto onSwatch = std::make_shared<std::function<void()>>();
    auto* swatch = new ColorSwatch(Qt::black, [onSwatch] {
        if (*onSwatch) (*onSwatch)();
    });
    swatch->setObjectName(QStringLiteral("stopColor"));
    swatch->setLight(ColorPickerDialog::Light::Bounded);
    auto* source = new QToolButton;
    source->setObjectName(QStringLiteral("stopColorSource"));
    source->setPopupMode(QToolButton::InstantPopup);
    source->setArrowType(Qt::RightArrow);
    source->setAutoRaise(true);
    auto* sourceMenu = new QMenu(source);
    QAction* useForeground = sourceMenu->addAction(QObject::tr("Premier plan"));
    QAction* useBackground = sourceMenu->addAction(QObject::tr("Arrière-plan"));
    QAction* useColor = sourceMenu->addAction(QObject::tr("Couleur utilisateur"));
    source->setMenu(sourceMenu);
    QDoubleSpinBox* colorLocation = percent(0, 100);
    colorLocation->setObjectName(QStringLiteral("colorLocation"));
    auto* colorDelete = new QPushButton(QObject::tr("Supprimer"));
    colorDelete->setObjectName(QStringLiteral("colorDelete"));
    sg->addWidget(new QLabel(QObject::tr("Opacité :")), 0, 0);
    sg->addWidget(opacity, 0, 1);
    sg->addWidget(new QLabel(QObject::tr("Emplacement :")), 0, 2);
    sg->addWidget(opacityLocation, 0, 3);
    sg->addWidget(opacityDelete, 0, 4);
    sg->addWidget(new QLabel(QObject::tr("Couleur :")), 1, 0);
    auto* colorCell = new QHBoxLayout;
    colorCell->setSpacing(0);
    colorCell->addWidget(swatch);
    colorCell->addWidget(source);
    colorCell->addStretch(1);
    sg->addLayout(colorCell, 1, 1);
    sg->addWidget(new QLabel(QObject::tr("Emplacement :")), 1, 2);
    sg->addWidget(colorLocation, 1, 3);
    sg->addWidget(colorDelete, 1, 4);
    left->addWidget(stopsBox);
    // Bruit : ses réglages prennent la place des arrêts
    auto* noiseBox = new QGroupBox(QObject::tr("Bruit"));
    noiseBox->setObjectName(QStringLiteral("gradientNoise"));
    auto* ng = new QGridLayout(noiseBox);
    QDoubleSpinBox* rough = percent(0, 100);
    rough->setObjectName(QStringLiteral("noiseRoughness"));
    auto* model = new QComboBox;
    model->setObjectName(QStringLiteral("noiseModel"));
    model->addItems({QObject::tr("RVB"), QObject::tr("TSL"), QObject::tr("Lab")});
    ng->addWidget(new QLabel(QObject::tr("Rugosité :")), 0, 0);
    ng->addWidget(rough, 0, 1);
    ng->addWidget(new QLabel(QObject::tr("Modèle de couleur :")), 1, 0);
    ng->addWidget(model, 1, 1, 1, 2);
    std::array<QLabel*, 3> channel{};
    std::array<QDoubleSpinBox*, 3> low{}, high{};
    for (int c = 0; c < 3; ++c) {
        const auto i = static_cast<size_t>(c);
        ng->addWidget(channel[i] = new QLabel, 2 + c, 0);
        ng->addWidget(low[i] = percent(0, 100), 2 + c, 1);
        ng->addWidget(high[i] = percent(0, 100), 2 + c, 2);
        low[i]->setObjectName(QStringLiteral("noiseLow%1").arg(c));
        high[i]->setObjectName(QStringLiteral("noiseHigh%1").arg(c));
        low[i]->setAccessibleName(QObject::tr("Minimum"));
        high[i]->setAccessibleName(QObject::tr("Maximum"));
    }
    auto* restrictColors = new QCheckBox(QObject::tr("Restreindre les couleurs"));
    restrictColors->setObjectName(QStringLiteral("noiseRestrict"));
    auto* transparency = new QCheckBox(QObject::tr("Ajouter de la transparence"));
    transparency->setObjectName(QStringLiteral("noiseTransparency"));
    auto* randomize = new QPushButton(QObject::tr("Aléatoire"));
    randomize->setObjectName(QStringLiteral("noiseRandomize"));
    ng->addWidget(restrictColors, 2, 3);
    ng->addWidget(transparency, 3, 3);
    ng->addWidget(randomize, 4, 3);
    left->addWidget(noiseBox);
    // À droite : OK, Annuler, Importer, Exporter
    auto* right = new QVBoxLayout;
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Vertical);
    right->addWidget(buttons);
    auto* importButton = new QPushButton(QObject::tr("Importer…"));
    importButton->setObjectName(QStringLiteral("gradientImport"));
    auto* exportButton = new QPushButton(QObject::tr("Exporter…"));
    exportButton->setObjectName(QStringLiteral("gradientExport"));
    exportButton->setEnabled(false); // le dégradé choisi dans la liste
    right->addWidget(importButton);
    right->addWidget(exportButton);
    right->addStretch(1);
    root->addLayout(right);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // Les champs suivent l'arrêt choisi : la rangée de l'autre sorte est grisée ; un milieu montre sa position
    // dans le segment (5 à 95 %)
    const auto showStop = [=] {
        const GradientBar::Selection s = bar->selection();
        const bool opacityRow = s.row == GradientBar::Row::Opacity;
        const QSignalBlocker b1(opacity), b2(opacityLocation), b3(colorLocation);
        for (QWidget* w : std::initializer_list<QWidget*>{opacity, opacityLocation, opacityDelete}) w->setEnabled(opacityRow);
        for (QWidget* w : std::initializer_list<QWidget*>{swatch, source, colorLocation, colorDelete}) w->setEnabled(!opacityRow);
        opacity->setEnabled(opacityRow && !s.midpoint);
        swatch->setEnabled(!opacityRow && !s.midpoint);
        source->setEnabled(!opacityRow && !s.midpoint);
        QDoubleSpinBox* location = opacityRow ? opacityLocation : colorLocation;
        location->setRange(s.midpoint ? 5 : 0, s.midpoint ? 95 : 100);
        location->setValue(bar->location() * 100);
        (opacityRow ? colorLocation : opacityLocation)->clear();
        if (opacityRow) opacity->setValue(bar->opacity() * 100);
        else opacity->clear();
        opacityDelete->setEnabled(opacityRow && bar->canDelete());
        colorDelete->setEnabled(!opacityRow && bar->canDelete());
        if (!opacityRow && !s.midpoint) swatch->setColorQuietly(colorOf(bar->color(), foreground, background));
    };
    // Le dégradé de la boîte : celui de la barre, avec le nom et le lissage
    const auto current = [=] {
        img::GradientPreset g = bar->gradient();
        g.name = name->text().toStdString();
        g.smoothness = static_cast<float>(smooth->value() / 100);
        return g;
    };
    const auto changed = [=] {
        if (live) live(current());
    };
    // Bruit et Uniforme gardent chacun les leurs tant que la boîte est ouverte
    struct Kept {
        img::GradientPreset uniform;
        img::NoiseGradient noise;
    };
    const auto kept = std::make_shared<Kept>();
    if (start.noise) kept->noise = *start.noise;
    else kept->uniform = start;
    const auto showType = [=] {
        const auto& n = bar->gradient().noise;
        const QSignalBlocker b1(type), b2(rough), b3(model), b4(restrictColors), b5(transparency);
        type->setCurrentIndex(n ? 1 : 0);
        stopsBox->setVisible(!n);
        noiseBox->setVisible(n.has_value());
        smooth->setEnabled(!n);
        smoothLabel->setEnabled(!n);
        if (!n) return;
        rough->setValue(n->roughness * 100);
        model->setCurrentIndex(static_cast<int>(n->model));
        restrictColors->setChecked(n->restrictColors);
        transparency->setChecked(n->transparency);
        const QStringList names[] = {{QObject::tr("R :"), QObject::tr("V :"), QObject::tr("B :")}, {QObject::tr("T :"), QObject::tr("S :"), QObject::tr("L :", "luminosité")}, {QStringLiteral("L :"), QStringLiteral("a :"), QStringLiteral("b :")}};
        for (size_t i = 0; i < 3; ++i) {
            const QSignalBlocker b6(low[i]), b7(high[i]);
            channel[i]->setText(names[static_cast<size_t>(n->model)][static_cast<qsizetype>(i)]);
            low[i]->setValue(n->low[i] * 100);
            high[i]->setValue(n->high[i] * 100);
        }
    };
    const auto drawn = [=](const img::NoiseGradient& n) {
        img::GradientPreset g = bar->gradient();
        g.noise = kept->noise = n;
        img::drawNoise(g);
        {
            const QSignalBlocker block(bar);
            bar->setGradient(g);
        }
        showType();
        changed();
    };
    QObject::connect(type, &QComboBox::activated, &dlg, [=](int i) {
        if ((i == 1) == bar->gradient().noise.has_value()) return;
        if (i == 1) {
            kept->uniform = current();
            return drawn(kept->noise);
        }
        {
            const QSignalBlocker block(bar);
            bar->setGradient(kept->uniform);
        }
        const QSignalBlocker block(smooth);
        smooth->setValue(kept->uniform.smoothness * 100);
        showType();
        showStop();
        changed();
    });
    const auto edited = [=] {
        img::NoiseGradient n = kept->noise;
        n.roughness = static_cast<float>(rough->value() / 100);
        n.model = static_cast<img::NoiseGradient::Model>(model->currentIndex());
        n.restrictColors = restrictColors->isChecked();
        n.transparency = transparency->isChecked();
        for (size_t i = 0; i < 3; ++i) n.low[i] = static_cast<float>(low[i]->value() / 100), n.high[i] = static_cast<float>(high[i]->value() / 100);
        drawn(n);
    };
    for (QDoubleSpinBox* f : {rough, low[0], low[1], low[2], high[0], high[1], high[2]}) QObject::connect(f, &QDoubleSpinBox::valueChanged, &dlg, edited);
    QObject::connect(model, &QComboBox::activated, &dlg, edited);
    for (QCheckBox* box : {restrictColors, transparency}) QObject::connect(box, &QCheckBox::toggled, &dlg, edited);
    QObject::connect(randomize, &QPushButton::clicked, &dlg, [=] {
        img::NoiseGradient n = kept->noise;
        n.seed = static_cast<int>(QRandomGenerator::global()->bounded(1, 1 << 30));
        drawn(n);
    });
    QObject::connect(bar, &GradientBar::selectionChanged, &dlg, showStop);
    QObject::connect(bar, &GradientBar::changed, &dlg, [=] {
        // Un arrêt changé à la main : ce n'est plus le dégradé prédéfini
        changed();
    });
    QObject::connect(smooth, &QDoubleSpinBox::valueChanged, &dlg, [=] {
        img::GradientPreset g = bar->gradient();
        g.smoothness = static_cast<float>(smooth->value() / 100);
        const QSignalBlocker block(bar);
        bar->setGradient(g);
        showStop();
        changed();
    });
    QObject::connect(opacity, &QDoubleSpinBox::valueChanged, &dlg, [=](double v) { bar->setOpacity(static_cast<float>(v / 100)); });
    for (QDoubleSpinBox* f : {opacityLocation, colorLocation})
        QObject::connect(f, &QDoubleSpinBox::valueChanged, &dlg, [=](double v) {
            bar->setLocation(static_cast<float>(v / 100));
            showStop();
        });
    QObject::connect(opacityDelete, &QPushButton::clicked, &dlg, [=] { bar->deleteSelected(); });
    QObject::connect(colorDelete, &QPushButton::clicked, &dlg, [=] { bar->deleteSelected(); });
    const auto setSource = [=](img::GradientPreset::Source src, const QColor& c) {
        bar->setColor({0, src, rgbOf(c)});
        showStop();
    };
    *onSwatch = [=] { setSource(img::GradientPreset::Source::Rgb, swatch->color()); };
    // L'arrêt montre la couleur du sélecteur ouvert, puis reprend la sienne ou sa source (PhotoCraft #9886)
    const auto trial = [=] {
        return [=, before = bar->color(), start = swatch->color()](const QColor& c) {
            if (c == start) bar->setColor(before);
            else bar->setColor({0, img::GradientPreset::Source::Rgb, rgbOf(c)});
            showStop();
        };
    };
    swatch->setTrial(trial);
    QObject::connect(useForeground, &QAction::triggered, &dlg, [=] { setSource(img::GradientPreset::Source::Foreground, foreground); });
    QObject::connect(useBackground, &QAction::triggered, &dlg, [=] { setSource(img::GradientPreset::Source::Background, background); });
    QObject::connect(useColor, &QAction::triggered, &dlg, [=, &dlg] {
        const QColor c = ColorPickerDialog::getColor(swatch->color(), &dlg, QObject::tr("Sélecteur de couleurs (couleur de l'arrêt)"), trial(), ColorPickerDialog::Light::Bounded);
        if (c.isValid()) setSource(img::GradientPreset::Source::Rgb, c);
    });
    QObject::connect(picker, &GradientPicker::chosen, &dlg, [=](const img::GradientPreset& g) {
        name->setText(QString::fromStdString(g.name));
        {
            const QSignalBlocker block(smooth);
            smooth->setValue(g.smoothness * 100);
        }
        if (g.noise) kept->noise = *g.noise;
        bar->setGradient(g);
        showType();
        showStop();
    });
    QObject::connect(picker, &QTreeWidget::currentItemChanged, &dlg, [=] { exportButton->setEnabled(picker->selectedPreset().has_value()); });
    // Nouveau : le dégradé de l'éditeur entre dans la bibliothèque sous le nom donné
    QObject::connect(add, &QPushButton::clicked, &dlg, [=] { name->setText(GradientStore::instance().add(current(), name->text())); });
    QObject::connect(importButton, &QPushButton::clicked, &dlg, [&dlg] { importGradientsFile(&dlg); });
    QObject::connect(exportButton, &QPushButton::clicked, &dlg, [=, &dlg] {
        if (const auto sel = picker->selectedPreset()) exportGradientsFile(&dlg, {*sel});
    });
    showType();
    showStop();
    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    return current();
}

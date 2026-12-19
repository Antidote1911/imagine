#include "filterdialogs.h"

#include "adjustdialogs.h"
#include "canvaswidget.h"
#include "imagepick.h"
#include "icons.h"
#include "pluginpreview.h"
#include "shapepicker.h"

#include "core/channels.h"
#include "core/layermask.h"
#include "core/nativepixels.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <memory>
#include <cmath>

namespace {

// Réglages retenus d'une ouverture à l'autre (groupe « filter »), comme Photoshop
double remembered(const QString& key, double fallback)
{
    return QSettings().value(QStringLiteral("filter/") + key, fallback).toDouble();
}

void remember(const QString& key, const QVariant& value)
{
    QSettings().setValue(QStringLiteral("filter/") + key, value);
}

using Fn = FilterFn;
constexpr img::FilterReach kLayer = img::FilterReach::Layer; // le filtre suit le calque hors du document
const img::FilterExact kChannels{img::FilterSamples::Channels, {}, {}}; // il se calcule sur les couches exactes du document
const img::FilterExact kRgb{img::FilterSamples::Rgb, {}, {}};           // ou sur ses couleurs exactes en RVB

using Px = img::FloatImage;
using DocColor = img::DocumentColor;

std::array<float, 3> rgbOf(const QColor& c) { return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; }

// Les mêmes champs servent à appliquer le filtre aux pixels ou à enregistrer ses
// paramètres. L'aperçu d'un calque porte toujours sur la pile à sa vraie résolution.
struct FilterLayerEdit {
    Session* session;
    const img::Document& before;
    img::Document& trial;
    int index;
    img::FilterLayer filter;
    bool creating;
    bool accepted = false;

    void run(AdjustDialog& dlg, std::initializer_list<QWidget*> controls)
    {
        if (!creating) {
            size_t i = 0;
            for (QWidget* w : controls) {
                const float v = filter.params.at(i++);
                if (auto* field = qobject_cast<QDoubleSpinBox*>(w)) field->setValue(v);
                else if (auto* combo = qobject_cast<QComboBox*>(w)) combo->setCurrentIndex(static_cast<int>(v));
                else if (auto* button = qobject_cast<QAbstractButton*>(w)) button->setChecked(v != 0);
            }
        }
        const auto read = [&] {
            size_t i = 0;
            for (QWidget* w : controls) {
                float& v = filter.params.at(i++);
                if (auto* field = qobject_cast<QDoubleSpinBox*>(w)) v = static_cast<float>(field->value());
                else if (auto* combo = qobject_cast<QComboBox*>(w)) v = static_cast<float>(combo->currentIndex());
                else if (auto* button = qobject_cast<QAbstractButton*>(w)) v = button->isChecked() ? 1.f : 0.f;
            }
            trial.layer(index).filterLayer = std::make_shared<const img::FilterLayer>(filter);
        };
        dlg.setOwnPreview(nullptr, [&](bool shown) {
            if (shown) read();
            session->previewDocument(shown ? trial : before);
        });
        accepted = dlg.run(QString());
        if (accepted) read(); // même si l'aperçu est décoché ou si le dernier changement est en attente
        session->previewDocument(before);
    }
};

// Ouvre la boîte (aperçu par fn()) ; à OK, rend le filtre appliqué
std::optional<LastFilter> runFilter(AdjustDialog& dlg, Session* session, const QString& name, const std::function<Fn()>& fn,
                                    FilterLayerEdit* layer = nullptr, std::initializer_list<QWidget*> controls = {})
{
    if (layer) {
        layer->run(dlg, controls);
        return std::nullopt;
    }
    dlg.setFilter([session, fn] { return makeFilter(session, fn()); });
    if (!dlg.run(name)) return std::nullopt;
    return LastFilter{name, fn()};
}

QDoubleSpinBox* field(AdjustDialog& dlg, const QString& label, double min, double max, double value, int decimals, const QString& unit)
{
    QDoubleSpinBox* f = dlg.addSlider(label, min, max, value, decimals);
    f->setSuffix(QStringLiteral(" ") + unit);
    return f;
}

} // namespace

namespace {
std::optional<uint32_t> seedOverride, seedLast;
}

uint32_t filterSeed()
{
    const uint32_t seed = seedOverride ? *seedOverride : QRandomGenerator::global()->generate();
    seedLast = seed;
    return seed;
}

void setFilterSeedOverride(std::optional<uint32_t> seed) { seedOverride = seed; }
std::optional<uint32_t> lastFilterSeed() { return seedLast; }
void clearFilterSeed() { seedLast.reset(); }

Session::Filter makeFilter(Session* session, FilterFn fn)
{
    const bool keepAlpha = session->filterKeepsAlpha();
    return [keepAlpha, fn = std::move(fn)](img::Plane& plane, const img::Rect& doc, const img::Mask& sel) {
        return img::applyFilter(plane, doc, sel, keepAlpha, fn.fn, false, fn.reach, fn.exact);
    };
}

static std::optional<LastFilter> configureGaussianBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou gaussien"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 1000, remembered(QStringLiteral("gaussianRadius"), 1), 1, QObject::tr("pixels"));
    const auto r = runFilter(dlg, session, QObject::tr("Flou gaussien"), [radius] {
        const float v = static_cast<float>(radius->value());
        return Fn([v](img::FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, v); }, kLayer, kChannels);
    }, layer, {radius});
    if (r) remember(QStringLiteral("gaussianRadius"), radius->value());
    return r;
}

std::optional<LastFilter> runGaussianBlur(QWidget* parent, Session* session)
{
    return configureGaussianBlur(parent, session, nullptr);
}

static std::optional<LastFilter> configureBoxBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou par moyenne"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 2000, remembered(QStringLiteral("boxRadius"), 1), 0, QObject::tr("pixels"));
    const auto r = runFilter(dlg, session, QObject::tr("Flou par moyenne"), [radius] {
        const int v = static_cast<int>(radius->value());
        return Fn([v](img::FloatImage& px, int w, int h, int, int) { img::boxBlur(px, w, h, v); }, kLayer, kChannels);
    }, layer, {radius});
    if (r) remember(QStringLiteral("boxRadius"), radius->value());
    return r;
}

std::optional<LastFilter> runBoxBlur(QWidget* parent, Session* session)
{
    return configureBoxBlur(parent, session, nullptr);
}

static std::optional<LastFilter> configureSurfaceBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou de surface"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 100, remembered(QStringLiteral("surfaceRadius"), 5), 0, QObject::tr("pixels"));
    QDoubleSpinBox* threshold = field(dlg, QObject::tr("Seuil :"), 2, 255, remembered(QStringLiteral("surfaceThreshold"), 15), 0, QObject::tr("niveaux"));
    const auto r = runFilter(dlg, session, QObject::tr("Flou de surface"), [radius, threshold] {
        const int rv = static_cast<int>(radius->value());
        const float t = static_cast<float>(threshold->value());
        return Fn([rv, t](img::FloatImage& px, int w, int h, int, int) { img::surfaceBlur(px, w, h, rv, t); }, kLayer,
                  {img::FilterSamples::Together, [rv, t](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                       for (img::FloatImage* p : {&px, &black})
                           if (!p->empty()) img::surfaceBlur(*p, w, h, rv, t, c.format.sample != img::SampleType::U8);
                   }});
    }, layer, {radius, threshold});
    if (r) {
        remember(QStringLiteral("surfaceRadius"), radius->value());
        remember(QStringLiteral("surfaceThreshold"), threshold->value());
    }
    return r;
}

std::optional<LastFilter> runSurfaceBlur(QWidget* parent, Session* session)
{
    return configureSurfaceBlur(parent, session, nullptr);
}

static std::optional<LastFilter> configureUnsharpMask(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Accentuation"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Gain :"), 1, 500, remembered(QStringLiteral("unsharpAmount"), 50), 0, QStringLiteral("%"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 1000, remembered(QStringLiteral("unsharpRadius"), 1), 1, QObject::tr("pixels"));
    QDoubleSpinBox* threshold = field(dlg, QObject::tr("Seuil :"), 0, 255, remembered(QStringLiteral("unsharpThreshold"), 0), 0, QObject::tr("niveaux"));
    const auto r = runFilter(dlg, session, QObject::tr("Accentuation"), [amount, radius, threshold] {
        const float a = static_cast<float>(amount->value()), rv = static_cast<float>(radius->value()), t = static_cast<float>(threshold->value());
        return Fn([a, rv, t](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, a, rv, t, true); }, kLayer, kChannels);
    }, layer, {amount, radius, threshold});
    if (r) {
        remember(QStringLiteral("unsharpAmount"), amount->value());
        remember(QStringLiteral("unsharpRadius"), radius->value());
        remember(QStringLiteral("unsharpThreshold"), threshold->value());
    }
    return r;
}

std::optional<LastFilter> runUnsharpMask(QWidget* parent, Session* session)
{
    return configureUnsharpMask(parent, session, nullptr);
}

static std::optional<LastFilter> configureAddNoise(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Ajout de bruit"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Quantité :"), 0.1, 400, remembered(QStringLiteral("noiseAmount"), 12.5), 2, QStringLiteral("%"));
    auto* group = new QGroupBox(QObject::tr("Répartition"));
    auto* uniform = new QRadioButton(QObject::tr("Uniforme"));
    auto* gaussian = new QRadioButton(QObject::tr("Gaussienne"));
    auto* box = new QVBoxLayout(group);
    box->addWidget(uniform);
    box->addWidget(gaussian);
    const bool normal = layer && !layer->creating ? layer->filter.params[1] != 0 : remembered(QStringLiteral("noiseGaussian"), 0) != 0;
    (normal ? gaussian : uniform)->setChecked(true);
    dlg.addRow(group);
    auto* mono = new QCheckBox(QObject::tr("Monochromatique"));
    mono->setChecked(remembered(QStringLiteral("noiseMono"), 0) != 0);
    dlg.addRow(mono);
    QObject::connect(gaussian, &QRadioButton::toggled, &dlg, &AdjustDialog::changed);
    QObject::connect(mono, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    // Un nouveau bruit à chaque application, stable pendant l'aperçu
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
    const auto r = runFilter(dlg, session, QObject::tr("Ajout de bruit"), [=] {
        const float a = static_cast<float>(amount->value());
        const bool g = gaussian->isChecked(), m = mono->isChecked();
        return Fn([a, g, m, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::addNoise(px, w, h, x0, y0, a, g, m, seed); }, kLayer,
                  img::perChannel([a, g, m, seed](Px& px, int w, int h, int x0, int y0, int first) { img::addNoise(px, w, h, x0, y0, a, g, m, seed, first); }, false));
    }, layer, {amount, gaussian, mono});
    if (r) {
        remember(QStringLiteral("noiseAmount"), amount->value());
        remember(QStringLiteral("noiseGaussian"), gaussian->isChecked() ? 1 : 0);
        remember(QStringLiteral("noiseMono"), mono->isChecked() ? 1 : 0);
    }
    return r;
}

std::optional<LastFilter> runAddNoise(QWidget* parent, Session* session)
{
    return configureAddNoise(parent, session, nullptr);
}

namespace {
// À la profondeur du document : sans arrondir à 256 niveaux au-delà de 8 bits
img::FilterExact exactMedian(int radius, float threshold)
{
    return {img::FilterSamples::Together, [radius, threshold](Px& px, Px& black, const DocColor& c, int w, int h, int, int) {
                for (Px* p : {&px, &black})
                    if (!p->empty()) img::median(*p, w, h, radius, threshold, c.format.sample != img::SampleType::U8);
            }, {}};
}
} // namespace

static std::optional<LastFilter> configureMedian(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Médiane"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 500, remembered(QStringLiteral("medianRadius"), 1), 0, QObject::tr("pixels"));
    const auto r = runFilter(dlg, session, QObject::tr("Médiane"), [radius] {
        const int v = static_cast<int>(radius->value());
        return Fn([v](img::FloatImage& px, int w, int h, int, int) { img::median(px, w, h, v); }, kLayer, exactMedian(v, -1));
    }, layer, {radius});
    if (r) remember(QStringLiteral("medianRadius"), radius->value());
    return r;
}

std::optional<LastFilter> runMedian(QWidget* parent, Session* session)
{
    return configureMedian(parent, session, nullptr);
}

static std::optional<LastFilter> configureDustAndScratches(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Antipoussière"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 500, remembered(QStringLiteral("dustRadius"), 1), 0, QObject::tr("pixels"));
    QDoubleSpinBox* threshold = field(dlg, QObject::tr("Seuil :"), 0, 255, remembered(QStringLiteral("dustThreshold"), 0), 0, QObject::tr("niveaux"));
    const auto r = runFilter(dlg, session, QObject::tr("Antipoussière"), [radius, threshold] {
        const int rv = static_cast<int>(radius->value());
        const float t = static_cast<float>(threshold->value());
        return Fn([rv, t](img::FloatImage& px, int w, int h, int, int) { img::median(px, w, h, rv, t); }, kLayer, exactMedian(rv, t));
    }, layer, {radius, threshold});
    if (r) {
        remember(QStringLiteral("dustRadius"), radius->value());
        remember(QStringLiteral("dustThreshold"), threshold->value());
    }
    return r;
}

std::optional<LastFilter> runDustAndScratches(QWidget* parent, Session* session)
{
    return configureDustAndScratches(parent, session, nullptr);
}

static std::optional<LastFilter> configureHighPass(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Passe-haut"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 1000, remembered(QStringLiteral("highPassRadius"), 10), 1, QObject::tr("pixels"));
    const auto r = runFilter(dlg, session, QObject::tr("Passe-haut"), [radius] {
        const float v = static_cast<float>(radius->value());
        return Fn([v](img::FloatImage& px, int w, int h, int, int) { img::highPass(px, w, h, v); }, kLayer, kChannels);
    }, layer, {radius});
    if (r) remember(QStringLiteral("highPassRadius"), radius->value());
    return r;
}

std::optional<LastFilter> runHighPass(QWidget* parent, Session* session)
{
    return configureHighPass(parent, session, nullptr);
}

namespace {

std::optional<LastFilter> configureMinMax(QWidget* parent, Session* session, bool maximum, FilterLayerEdit* layer)
{
    const QString name = maximum ? QObject::tr("Maximum") : QObject::tr("Minimum");
    const QString key = maximum ? QStringLiteral("maximum") : QStringLiteral("minimum");
    AdjustDialog dlg(parent, session, name);
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.2, 500, remembered(key + QStringLiteral("Radius"), 1), 1, QObject::tr("pixels"));
    auto* preserve = new QComboBox;
    preserve->addItems({QObject::tr("Équerrage"), QObject::tr("Arrondi")});
    preserve->setCurrentIndex(static_cast<int>(remembered(key + QStringLiteral("Round"), 0)));
    dlg.addRow(QObject::tr("Conserver :"), preserve);
    QObject::connect(preserve, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const auto r = runFilter(dlg, session, name, [radius, preserve, maximum] {
        const float v = static_cast<float>(radius->value());
        const bool round = preserve->currentIndex() == 1;
        return Fn([v, round, maximum](img::FloatImage& px, int w, int h, int, int) { img::minMax(px, w, h, v, maximum, round); }, kLayer,
                  img::perChannel([v, round, maximum](Px& px, int w, int h, int, int, int) { img::minMax(px, w, h, v, maximum, round); }, true));
    }, layer, {radius, preserve});
    if (r) {
        remember(key + QStringLiteral("Radius"), radius->value());
        remember(key + QStringLiteral("Round"), preserve->currentIndex());
    }
    return r;
}

} // namespace

std::optional<LastFilter> runMinimum(QWidget* parent, Session* session)
{
    return configureMinMax(parent, session, false, nullptr);
}

std::optional<LastFilter> runMaximum(QWidget* parent, Session* session)
{
    return configureMinMax(parent, session, true, nullptr);
}

std::optional<LastFilter> runOffset(QWidget* parent, Session* session, const QColor& background)
{
    AdjustDialog dlg(parent, session, QObject::tr("Translation"));
    const auto spin = [](double value) {
        auto* f = new QSpinBox;
        f->setRange(-30000, 30000);
        f->setValue(static_cast<int>(value));
        return f;
    };
    QSpinBox* horizontal = spin(remembered(QStringLiteral("offsetH"), 0));
    QSpinBox* vertical = spin(remembered(QStringLiteral("offsetV"), 0));
    horizontal->setSuffix(QObject::tr(" pixels vers la droite"));
    vertical->setSuffix(QObject::tr(" pixels vers le bas"));
    dlg.addRow(QObject::tr("Horizontal :"), horizontal);
    dlg.addRow(QObject::tr("Vertical :"), vertical);
    // Sur un calque qui garde son alpha (arrière-plan…), la zone libérée prend la couleur d'arrière-plan
    const bool keepsAlpha = session->filterKeepsAlpha();
    auto* group = new QGroupBox(QObject::tr("Zones non définies"));
    auto* fill = new QRadioButton(keepsAlpha ? QObject::tr("Définir comme arrière-plan") : QObject::tr("Définir comme transparent"));
    auto* repeat = new QRadioButton(QObject::tr("Répéter les pixels de bord"));
    auto* wrap = new QRadioButton(QObject::tr("Boucler"));
    auto* box = new QVBoxLayout(group);
    for (QRadioButton* b : {fill, repeat, wrap}) {
        box->addWidget(b);
        QObject::connect(b, &QRadioButton::toggled, &dlg, &AdjustDialog::changed);
    }
    const int mode = static_cast<int>(remembered(QStringLiteral("offsetUndefined"), 2));
    (mode == 0 ? fill : mode == 1 ? repeat : wrap)->setChecked(true);
    dlg.addRow(group);
    QObject::connect(horizontal, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    QObject::connect(vertical, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    const std::array<float, 4> color = keepsAlpha ? std::array<float, 4>{static_cast<float>(background.redF()), static_cast<float>(background.greenF()),
                                                                         static_cast<float>(background.blueF()), 1}
                                                  : std::array<float, 4>{0, 0, 0, 0};
    const auto r = runFilter(dlg, session, QObject::tr("Translation"), [=] {
        const int dx = horizontal->value(), dy = vertical->value();
        const img::Undefined u = fill->isChecked() ? img::Undefined::Fill : repeat->isChecked() ? img::Undefined::Repeat : img::Undefined::Wrap;
        return Fn([dx, dy, u, color](img::FloatImage& px, int w, int h, int, int) { img::offset(px, w, h, dx, dy, u, color.data()); }, img::FilterReach::Canvas,
                  {img::FilterSamples::Together, [dx, dy, u, color](Px& px, Px& black, const DocColor& c, int w, int h, int, int) {
                       const std::array<float, 4> v = img::filterColor(c, {color[0], color[1], color[2]});
                       const float fill[4] = {v[0], v[1], v[2], color[3]}, ink[4] = {v[3], v[3], v[3], color[3]};
                       img::offset(px, w, h, dx, dy, u, fill);
                       if (!black.empty()) img::offset(black, w, h, dx, dy, u, ink);
                   }, {}});
    });
    if (r) {
        remember(QStringLiteral("offsetH"), horizontal->value());
        remember(QStringLiteral("offsetV"), vertical->value());
        remember(QStringLiteral("offsetUndefined"), fill->isChecked() ? 0 : repeat->isChecked() ? 1 : 2);
    }
    return r;
}

static std::optional<LastFilter> configureMosaic(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Mosaïque"));
    QDoubleSpinBox* cell = field(dlg, QObject::tr("Taille de la cellule :"), 2, 200, remembered(QStringLiteral("mosaicCell"), 10), 0, QObject::tr("carré(s)"));
    const auto r = runFilter(dlg, session, QObject::tr("Mosaïque"), [cell] {
        const int v = static_cast<int>(cell->value());
        return Fn([v](img::FloatImage& px, int w, int h, int x0, int y0) { img::mosaic(px, w, h, x0, y0, v); }, kLayer, kChannels);
    }, layer, {cell});
    if (r) remember(QStringLiteral("mosaicCell"), cell->value());
    return r;
}

std::optional<LastFilter> runMosaic(QWidget* parent, Session* session)
{
    return configureMosaic(parent, session, nullptr);
}

static std::optional<LastFilter> configureEmboss(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Estampage"));
    QDoubleSpinBox* angle = field(dlg, QObject::tr("Angle :"), -180, 180, remembered(QStringLiteral("embossAngle"), 135), 0, QStringLiteral("°"));
    QDoubleSpinBox* height = field(dlg, QObject::tr("Hauteur :"), 1, 100, remembered(QStringLiteral("embossHeight"), 3), 0, QObject::tr("pixels"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Gain :"), 1, 500, remembered(QStringLiteral("embossAmount"), 100), 0, QStringLiteral("%"));
    const auto r = runFilter(dlg, session, QObject::tr("Estampage"), [angle, height, amount] {
        const float a = static_cast<float>(angle->value()), hv = static_cast<float>(height->value()), k = static_cast<float>(amount->value());
        return Fn([a, hv, k](img::FloatImage& px, int w, int h, int, int) { img::emboss(px, w, h, a, hv, k); }, kLayer, kRgb);
    }, layer, {angle, height, amount});
    if (r) {
        remember(QStringLiteral("embossAngle"), angle->value());
        remember(QStringLiteral("embossHeight"), height->value());
        remember(QStringLiteral("embossAmount"), amount->value());
    }
    return r;
}

std::optional<LastFilter> runEmboss(QWidget* parent, Session* session)
{
    return configureEmboss(parent, session, nullptr);
}

namespace {

// Cadre des torsions et du flou radial : la zone de la sélection, sinon l'image (dans l'image filtrée)
img::Rect frameOf(Session* session)
{
    return session->doc().hasSelection() ? session->doc().selection().bounds() : session->doc().bounds();
}

// Choix d'une option parmi plusieurs, dans un groupe titré (boutons radio)
struct Choice {
    QGroupBox* group;
    std::vector<QRadioButton*> buttons;
    int index() const
    {
        for (size_t i = 0; i < buttons.size(); ++i)
            if (buttons[i]->isChecked()) return static_cast<int>(i);
        return 0;
    }
};

Choice addChoice(AdjustDialog& dlg, const QString& title, const QStringList& labels, int current)
{
    Choice c{new QGroupBox(title), {}};
    auto* box = new QVBoxLayout(c.group);
    for (const QString& l : labels) {
        auto* b = new QRadioButton(l);
        box->addWidget(b);
        c.buttons.push_back(b);
        QObject::connect(b, &QRadioButton::toggled, &dlg, &AdjustDialog::changed);
    }
    c.buttons[static_cast<size_t>(std::clamp(current, 0, static_cast<int>(labels.size()) - 1))]->setChecked(true);
    dlg.addRow(c.group);
    return c;
}

// « Centre du flou » du Flou radial : un carré où un clic place le centre
class CenterBox : public QWidget {
public:
    explicit CenterBox(std::function<void()> changed) : changed_(std::move(changed)) { setFixedSize(120, 120); }
    float cx = 0.5f, cy = 0.5f;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        p.setPen(palette().mid().color());
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        const QPointF c(cx * width(), cy * height());
        p.setPen(palette().text().color());
        for (int i = 1; i <= 4; ++i) p.drawEllipse(c, i * 12.0, i * 12.0);
        p.drawLine(c - QPointF(4, 0), c + QPointF(4, 0));
        p.drawLine(c - QPointF(0, 4), c + QPointF(0, 4));
    }
    void mousePressEvent(QMouseEvent* e) override { place(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override { place(e->position()); }

private:
    void place(QPointF pos)
    {
        cx = std::clamp(static_cast<float>(pos.x() / width()), 0.0f, 1.0f);
        cy = std::clamp(static_cast<float>(pos.y() / height()), 0.0f, 1.0f);
        update();
        changed_();
    }
    std::function<void()> changed_;
};

} // namespace

static std::optional<LastFilter> configureMotionBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou directionnel"));
    QDoubleSpinBox* angle = field(dlg, QObject::tr("Angle :"), -360, 360, remembered(QStringLiteral("motionAngle"), 0), 0, QStringLiteral("°"));
    QDoubleSpinBox* distance = field(dlg, QObject::tr("Distance :"), 1, 2000, remembered(QStringLiteral("motionDistance"), 10), 0, QObject::tr("pixels"));
    const auto r = runFilter(dlg, session, QObject::tr("Flou directionnel"), [angle, distance] {
        const float a = static_cast<float>(angle->value()), d = static_cast<float>(distance->value());
        return Fn([a, d](img::FloatImage& px, int w, int h, int, int) { img::motionBlur(px, w, h, a, d); }, kLayer, kChannels);
    }, layer, {angle, distance});
    if (r) {
        remember(QStringLiteral("motionAngle"), angle->value());
        remember(QStringLiteral("motionDistance"), distance->value());
    }
    return r;
}

std::optional<LastFilter> runMotionBlur(QWidget* parent, Session* session)
{
    return configureMotionBlur(parent, session, nullptr);
}

std::optional<LastFilter> runRadialBlur(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou radial"));
    QDoubleSpinBox* amount = dlg.addSlider(QObject::tr("Quantité :"), 1, 100, remembered(QStringLiteral("radialAmount"), 10), 0);
    auto* center = new CenterBox([&dlg] { dlg.changed(); });
    auto* centerGroup = new QGroupBox(QObject::tr("Centre du flou"));
    (new QVBoxLayout(centerGroup))->addWidget(center);
    dlg.addRow(centerGroup);
    const Choice method = addChoice(dlg, QObject::tr("Méthode"), {QObject::tr("Rotation"), QObject::tr("Zoom radial")},
                                    static_cast<int>(remembered(QStringLiteral("radialMethod"), 0)));
    const Choice quality = addChoice(dlg, QObject::tr("Qualité"), {QObject::tr("Brouillon"), QObject::tr("Bonne"), QObject::tr("Supérieure")},
                                     static_cast<int>(remembered(QStringLiteral("radialQuality"), 1)));
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Flou radial"), [=] {
        const float a = static_cast<float>(amount->value()), cx = center->cx, cy = center->cy;
        const img::RadialMethod m = method.index() == 1 ? img::RadialMethod::Zoom : img::RadialMethod::Spin;
        const int q = quality.index();
        return Fn([=](img::FloatImage& px, int w, int h, int x0, int y0) {
            img::radialBlur(px, w, h, frame.translated(-x0, -y0), a, m, q, cx, cy);
        }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("radialAmount"), amount->value());
        remember(QStringLiteral("radialMethod"), method.index());
        remember(QStringLiteral("radialQuality"), quality.index());
    }
    return r;
}

std::optional<LastFilter> runTwirl(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Tourbillon"));
    QDoubleSpinBox* angle = field(dlg, QObject::tr("Angle :"), -999, 999, remembered(QStringLiteral("twirlAngle"), 50), 0, QStringLiteral("°"));
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Tourbillon"), [angle, frame] {
        const float a = static_cast<float>(angle->value());
        return Fn([a, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::twirl(px, w, h, frame.translated(-x0, -y0), a); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) remember(QStringLiteral("twirlAngle"), angle->value());
    return r;
}

std::optional<LastFilter> runPinch(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Contraction"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Quantité :"), -100, 100, remembered(QStringLiteral("pinchAmount"), 50), 0, QStringLiteral("%"));
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Contraction"), [amount, frame] {
        const float a = static_cast<float>(amount->value());
        return Fn([a, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::pinch(px, w, h, frame.translated(-x0, -y0), a); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) remember(QStringLiteral("pinchAmount"), amount->value());
    return r;
}

std::optional<LastFilter> runSpherize(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Sphérisation"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Quantité :"), -100, 100, remembered(QStringLiteral("spherizeAmount"), 100), 0, QStringLiteral("%"));
    auto* mode = new QComboBox;
    mode->addItems({QObject::tr("Normal"), QObject::tr("Horizontal seulement"), QObject::tr("Vertical seulement")});
    mode->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("spherizeMode"), 0)));
    dlg.addRow(QObject::tr("Mode :"), mode);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Sphérisation"), [amount, mode, frame] {
        const float a = static_cast<float>(amount->value());
        const auto m = static_cast<img::SpherizeMode>(mode->currentIndex());
        return Fn([a, m, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::spherize(px, w, h, frame.translated(-x0, -y0), a, m); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("spherizeAmount"), amount->value());
        remember(QStringLiteral("spherizeMode"), mode->currentIndex());
    }
    return r;
}

std::optional<LastFilter> runRipple(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Ondulation"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Quantité :"), -999, 999, remembered(QStringLiteral("rippleAmount"), 100), 0, QStringLiteral("%"));
    auto* size = new QComboBox;
    size->addItems({QObject::tr("Petite"), QObject::tr("Moyenne"), QObject::tr("Grande")});
    size->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("rippleSize"), 1)));
    dlg.addRow(QObject::tr("Taille :"), size);
    QObject::connect(size, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Ondulation"), [amount, size, frame] {
        const float a = static_cast<float>(amount->value());
        const auto sz = static_cast<img::RippleSize>(size->currentIndex());
        return Fn([a, sz, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::ripple(px, w, h, frame.translated(-x0, -y0), a, sz); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("rippleAmount"), amount->value());
        remember(QStringLiteral("rippleSize"), size->currentIndex());
    }
    return r;
}

std::optional<LastFilter> runWave(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Onde"));
    const auto spin = [&dlg](int min, int max, double value) {
        auto* f = new QSpinBox;
        f->setRange(min, max);
        f->setValue(static_cast<int>(value));
        QObject::connect(f, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
        return f;
    };
    QSpinBox* generators = spin(1, 999, remembered(QStringLiteral("waveGenerators"), 5));
    dlg.addRow(QObject::tr("Nbre de générateurs :"), generators);
    QSpinBox* lenMin = spin(1, 998, remembered(QStringLiteral("waveLenMin"), 10));
    QSpinBox* lenMax = spin(2, 999, remembered(QStringLiteral("waveLenMax"), 120));
    QSpinBox* ampMin = spin(1, 998, remembered(QStringLiteral("waveAmpMin"), 5));
    QSpinBox* ampMax = spin(1, 999, remembered(QStringLiteral("waveAmpMax"), 35));
    lenMin->setPrefix(QObject::tr("Min. "));
    lenMax->setPrefix(QObject::tr("Max. "));
    ampMin->setPrefix(QObject::tr("Min. "));
    ampMax->setPrefix(QObject::tr("Max. "));
    const auto pair = [](QWidget* a, QWidget* b) {
        auto* row = new QWidget;
        auto* l = new QHBoxLayout(row);
        l->setContentsMargins(0, 0, 0, 0);
        l->addWidget(a);
        l->addWidget(b);
        return row;
    };
    dlg.addRow(QObject::tr("Longueur d'onde :"), pair(lenMin, lenMax));
    dlg.addRow(QObject::tr("Amplitude :"), pair(ampMin, ampMax));
    // Échelle : pas encore faite (PhotoCraft ne l'a pas)
    QSpinBox* scaleH = spin(1, 100, 100);
    QSpinBox* scaleV = spin(1, 100, 100);
    scaleH->setSuffix(QStringLiteral(" %"));
    scaleV->setSuffix(QStringLiteral(" %"));
    scaleH->setPrefix(QObject::tr("Horiz. "));
    scaleV->setPrefix(QObject::tr("Vert. "));
    scaleH->setEnabled(false);
    scaleV->setEnabled(false);
    dlg.addRow(QObject::tr("Echelle :"), pair(scaleH, scaleV));
    const Choice type = addChoice(dlg, QObject::tr("Type"), {QObject::tr("Sinusoïdale"), QObject::tr("Triangulaire"), QObject::tr("Carrée")},
                                  static_cast<int>(remembered(QStringLiteral("waveType"), 0)));
    const Choice undefined = addChoice(dlg, QObject::tr("Zones non définies"), {QObject::tr("Boucler"), QObject::tr("Répéter les pixels de bord")},
                                       static_cast<int>(remembered(QStringLiteral("waveUndefined"), 1)));
    auto seed = std::make_shared<uint32_t>(filterSeed());
    auto* randomize = new QPushButton(QObject::tr("Randomiser"));
    QObject::connect(randomize, &QPushButton::clicked, &dlg, [&dlg, seed] {
        *seed = filterSeed();
        dlg.changed();
    });
    dlg.buttons()->insertWidget(2, randomize);
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Onde"), [=] {
        img::WaveSpec spec;
        spec.generators = generators->value();
        spec.wavelengthMin = static_cast<float>(lenMin->value());
        spec.wavelengthMax = static_cast<float>(std::max(lenMin->value() + 1, lenMax->value()));
        spec.amplitudeMin = static_cast<float>(ampMin->value());
        spec.amplitudeMax = static_cast<float>(std::max(ampMin->value(), ampMax->value()));
        spec.type = static_cast<img::WaveType>(type.index());
        spec.wrap = undefined.index() == 0;
        spec.seed = *seed;
        return Fn([spec, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::wave(px, w, h, frame.translated(-x0, -y0), spec); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("waveGenerators"), generators->value());
        remember(QStringLiteral("waveLenMin"), lenMin->value());
        remember(QStringLiteral("waveLenMax"), lenMax->value());
        remember(QStringLiteral("waveAmpMin"), ampMin->value());
        remember(QStringLiteral("waveAmpMax"), ampMax->value());
        remember(QStringLiteral("waveType"), type.index());
        remember(QStringLiteral("waveUndefined"), undefined.index());
    }
    return r;
}

std::optional<LastFilter> runPolarCoordinates(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Coordonnées polaires"));
    const Choice mode = addChoice(dlg, QString(), {QObject::tr("Rectangulaires vers polaires"), QObject::tr("Polaires vers rectangulaires")},
                                  static_cast<int>(remembered(QStringLiteral("polarMode"), 0)));
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Coordonnées polaires"), [mode, frame] {
        const bool toPolar = mode.index() == 0;
        return Fn([toPolar, frame](img::FloatImage& px, int w, int h, int x0, int y0) {
            img::polarCoordinates(px, w, h, frame.translated(-x0, -y0), toPolar);
        }, img::FilterReach::Canvas, kChannels);
    });
    if (r) remember(QStringLiteral("polarMode"), mode.index());
    return r;
}

std::optional<LastFilter> runDiffuse(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Diffusion"));
    const Choice mode = addChoice(dlg, QObject::tr("Mode"),
                                  {QObject::tr("Normal"), QObject::tr("Obscurcir seulement"), QObject::tr("Eclaircir seulement"), QObject::tr("Anisotrope")},
                                  static_cast<int>(remembered(QStringLiteral("diffuseMode"), 0)));
    const uint32_t seed = filterSeed();
    const auto r = runFilter(dlg, session, QObject::tr("Diffusion"), [mode, seed] {
        const auto m = static_cast<img::DiffuseMode>(mode.index());
        return Fn([m, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::diffuse(px, w, h, x0, y0, m, seed); }, kLayer,
                  img::byLuma([m, seed](Px& px, const std::vector<float>& luma, int w, int h, int x0, int y0) { img::diffuse(px, luma, w, h, x0, y0, m, seed); }));
    });
    if (r) remember(QStringLiteral("diffuseMode"), mode.index());
    return r;
}

std::optional<LastFilter> runTraceContour(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Courbes de niveau"));
    QDoubleSpinBox* level = dlg.addSlider(QObject::tr("Niveau :"), 0, 255, remembered(QStringLiteral("contourLevel"), 128), 0);
    const Choice edge = addChoice(dlg, QObject::tr("Contour"), {QObject::tr("Inférieur"), QObject::tr("Supérieur")},
                                  static_cast<int>(remembered(QStringLiteral("contourUpper"), 0)));
    const auto r = runFilter(dlg, session, QObject::tr("Courbes de niveau"), [level, edge] {
        const float l = static_cast<float>(level->value());
        const bool upper = edge.index() == 1;
        return Fn([l, upper](img::FloatImage& px, int w, int h, int, int) { img::traceContour(px, w, h, l, upper); }, kLayer,
                  img::perChannel([l, upper](Px& px, int w, int h, int, int, int) { img::traceContour(px, w, h, l, upper); }, true));
    });
    if (r) {
        remember(QStringLiteral("contourLevel"), level->value());
        remember(QStringLiteral("contourUpper"), edge.index());
    }
    return r;
}

std::optional<LastFilter> runWind(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Soufflerie"));
    const Choice method = addChoice(dlg, QObject::tr("Méthode"), {QObject::tr("Vent"), QObject::tr("Bourrasque"), QObject::tr("Décalage")},
                                    static_cast<int>(remembered(QStringLiteral("windMethod"), 0)));
    const Choice direction = addChoice(dlg, QObject::tr("Direction"), {QObject::tr("De la droite"), QObject::tr("De la gauche")},
                                       static_cast<int>(remembered(QStringLiteral("windDirection"), 0)));
    const uint32_t seed = filterSeed();
    const auto r = runFilter(dlg, session, QObject::tr("Soufflerie"), [method, direction, seed] {
        const auto m = static_cast<img::WindMethod>(method.index());
        const bool fromRight = direction.index() == 0;
        return Fn([m, fromRight, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::wind(px, w, h, x0, y0, m, fromRight, seed); }, kLayer,
                  img::byLuma([m, fromRight, seed](Px& px, const std::vector<float>& luma, int w, int h, int x0, int y0) { img::wind(px, luma, w, h, x0, y0, m, fromRight, seed); }));
    });
    if (r) {
        remember(QStringLiteral("windMethod"), method.index());
        remember(QStringLiteral("windDirection"), direction.index());
    }
    return r;
}

std::optional<LastFilter> runOilPaint(QWidget* parent, Session* session)
{
    // La boîte de Photoshop : Pinceau (Stylisation, Propreté, Échelle, Détail des poils), Éclairage (Angle,
    // Brillance) ; valeurs par défaut de PhotoCraft
    AdjustDialog dlg(parent, session, QObject::tr("Peinture à l'huile"));
    QDoubleSpinBox* stylization = dlg.addSlider(QObject::tr("Stylisation :"), 0.1, 10, remembered(QStringLiteral("oilStylization"), 4), 1);
    QDoubleSpinBox* cleanliness = dlg.addSlider(QObject::tr("Propreté :"), 0, 10, remembered(QStringLiteral("oilCleanliness"), 5), 1);
    QDoubleSpinBox* scale = dlg.addSlider(QObject::tr("Échelle :"), 0.1, 10, remembered(QStringLiteral("oilScale"), 1), 1);
    QDoubleSpinBox* bristle = dlg.addSlider(QObject::tr("Détail des poils :"), 0, 10, remembered(QStringLiteral("oilBristle"), 5), 1);
    auto* lighting = new QCheckBox(QObject::tr("Éclairage"));
    lighting->setChecked(remembered(QStringLiteral("oilLighting"), 1) != 0);
    dlg.addRow(lighting);
    QDoubleSpinBox* angle = dlg.addSlider(QObject::tr("Angle :"), -180, 180, remembered(QStringLiteral("oilAngle"), -60), 0);
    QDoubleSpinBox* shine = dlg.addSlider(QObject::tr("Brillance :"), 0, 10, remembered(QStringLiteral("oilShine"), 1), 1);
    QObject::connect(lighting, &QCheckBox::toggled, &dlg, [&](bool on) {
        angle->setEnabled(on);
        shine->setEnabled(on);
        dlg.changed();
    });
    angle->setEnabled(lighting->isChecked());
    shine->setEnabled(lighting->isChecked());
    const auto r = runFilter(dlg, session, QObject::tr("Peinture à l'huile"), [=] {
        img::OilSpec o;
        o.stylization = static_cast<float>(stylization->value());
        o.cleanliness = static_cast<float>(cleanliness->value());
        o.scale = static_cast<float>(scale->value());
        o.bristleDetail = static_cast<float>(bristle->value());
        o.lighting = lighting->isChecked();
        o.angle = static_cast<float>(angle->value());
        o.shine = static_cast<float>(shine->value());
        return Fn([o](img::FloatImage& px, int w, int h, int x0, int y0) { img::oilPaint(px, w, h, x0, y0, o); }, kLayer,
                  {img::FilterSamples::Together, [o](Px& px, Px& black, const DocColor& c, int w, int h, int x0, int y0) { img::oilPaint(px, black, c, w, h, x0, y0, o); }, {}});
    });
    if (r) {
        remember(QStringLiteral("oilStylization"), stylization->value());
        remember(QStringLiteral("oilCleanliness"), cleanliness->value());
        remember(QStringLiteral("oilScale"), scale->value());
        remember(QStringLiteral("oilBristle"), bristle->value());
        remember(QStringLiteral("oilLighting"), lighting->isChecked() ? 1 : 0);
        remember(QStringLiteral("oilAngle"), angle->value());
        remember(QStringLiteral("oilShine"), shine->value());
    }
    return r;
}

std::optional<LastFilter> runExtrude(QWidget* parent, Session* session)
{
    // La boîte de Photoshop : Type, Taille, Profondeur (Aléatoire ou Basée sur le niveau), Faces avant
    // pleines, Masquer les blocs incomplets
    AdjustDialog dlg(parent, session, QObject::tr("Extrusion"));
    const Choice type = addChoice(dlg, QObject::tr("Type"), {QObject::tr("Blocs"), QObject::tr("Pyramides")},
                                  static_cast<int>(remembered(QStringLiteral("extrudePyramids"), 0)));
    QDoubleSpinBox* size = dlg.addSlider(QObject::tr("Taille (pixels) :"), 2, 255, remembered(QStringLiteral("extrudeSize"), 30), 0);
    QDoubleSpinBox* depth = dlg.addSlider(QObject::tr("Profondeur :"), 1, 255, remembered(QStringLiteral("extrudeDepth"), 30), 0);
    const Choice mode = addChoice(dlg, QObject::tr("Profondeur"), {QObject::tr("Aléatoire"), QObject::tr("Basée sur le niveau")},
                                  static_cast<int>(remembered(QStringLiteral("extrudeLevel"), 0)));
    auto* solid = new QCheckBox(QObject::tr("Faces avant pleines"));
    solid->setChecked(remembered(QStringLiteral("extrudeSolid"), 0) != 0);
    dlg.addRow(solid);
    auto* mask = new QCheckBox(QObject::tr("Masquer les blocs incomplets"));
    mask->setChecked(remembered(QStringLiteral("extrudeMask"), 0) != 0);
    dlg.addRow(mask);
    QObject::connect(solid, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    QObject::connect(mask, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    const uint32_t seed = filterSeed();
    const auto r = runFilter(dlg, session, QObject::tr("Extrusion"), [=] {
        img::ExtrudeSpec e;
        e.pyramids = type.index() == 1;
        e.size = static_cast<float>(size->value());
        e.depth = static_cast<float>(depth->value());
        e.levelBased = mode.index() == 1;
        e.solidFront = solid->isChecked();
        e.maskIncomplete = mask->isChecked();
        e.seed = seed;
        return Fn([e](img::FloatImage& px, int w, int h, int, int) { img::extrude(px, w, h, e); }, img::FilterReach::Canvas,
                  {img::FilterSamples::Together, [e](Px& px, Px& black, const DocColor& c, int w, int h, int, int) { img::extrude(px, black, c, w, h, e); }, {}});
    });
    if (r) {
        remember(QStringLiteral("extrudePyramids"), type.index());
        remember(QStringLiteral("extrudeSize"), size->value());
        remember(QStringLiteral("extrudeDepth"), depth->value());
        remember(QStringLiteral("extrudeLevel"), mode.index());
        remember(QStringLiteral("extrudeSolid"), solid->isChecked() ? 1 : 0);
        remember(QStringLiteral("extrudeMask"), mask->isChecked() ? 1 : 0);
    }
    return r;
}

std::optional<LastFilter> runReduceNoise(QWidget* parent, Session* session)
{
    // La boîte de Photoshop en mode De base ; le mode Avancé (réglages par couche) est présent et grisé
    AdjustDialog dlg(parent, session, QObject::tr("Réduction du bruit"));
    auto* modes = new QWidget;
    auto* modesRow = new QHBoxLayout(modes);
    modesRow->setContentsMargins(0, 0, 0, 0);
    auto* basic = new QRadioButton(QObject::tr("De base"));
    auto* advanced = new QRadioButton(QObject::tr("Avancé"));
    basic->setChecked(true);
    advanced->setEnabled(false);
    modesRow->addWidget(basic);
    modesRow->addWidget(advanced);
    modesRow->addStretch();
    dlg.addRow(modes);
    QDoubleSpinBox* strength = dlg.addSlider(QObject::tr("Intensité :"), 0, 10, remembered(QStringLiteral("denoiseStrength"), 6), 0);
    QDoubleSpinBox* preserve = dlg.addSlider(QObject::tr("Conserver les détails (%) :"), 0, 100, remembered(QStringLiteral("denoisePreserve"), 60), 0);
    QDoubleSpinBox* color = dlg.addSlider(QObject::tr("Réduire le bruit de la couleur (%) :"), 0, 100, remembered(QStringLiteral("denoiseColor"), 45), 0);
    QDoubleSpinBox* sharpen = dlg.addSlider(QObject::tr("Accentuer les détails (%) :"), 0, 100, remembered(QStringLiteral("denoiseSharpen"), 25), 0);
    auto* jpeg = new QCheckBox(QObject::tr("Supprimer l'artefact JPEG"));
    jpeg->setChecked(remembered(QStringLiteral("denoiseJpeg"), 0) != 0);
    dlg.addRow(jpeg);
    QObject::connect(jpeg, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
    const auto r = runFilter(dlg, session, QObject::tr("Réduction du bruit"), [=] {
        img::DenoiseSpec d;
        d.strength = static_cast<float>(strength->value());
        d.preserve = static_cast<float>(preserve->value());
        d.color = static_cast<float>(color->value());
        d.sharpen = static_cast<float>(sharpen->value());
        d.jpeg = jpeg->isChecked();
        return Fn([d](img::FloatImage& px, int w, int h, int x0, int y0) { img::reduceNoise(px, w, h, x0, y0, d); }, kLayer,
                  {img::FilterSamples::Together, [d](Px& px, Px&, const DocColor& c, int w, int h, int x0, int y0) {
                       img::reduceNoise(px, w, h, x0, y0, d, c.format.mode == img::ColorMode::Lab);
                   }, img::ColorMode::Cmyk});
    });
    if (r) {
        remember(QStringLiteral("denoiseStrength"), strength->value());
        remember(QStringLiteral("denoisePreserve"), preserve->value());
        remember(QStringLiteral("denoiseColor"), color->value());
        remember(QStringLiteral("denoiseSharpen"), sharpen->value());
        remember(QStringLiteral("denoiseJpeg"), jpeg->isChecked() ? 1 : 0);
    }
    return r;
}

namespace {

// Vignette de l'image où un clic ou un glisser place le centre du halo (croix)
class FlareCenter : public QWidget {
public:
    FlareCenter(const QImage& image, QPointF center, std::function<void()> moved)
        : image_(image.scaled(300, 200, Qt::KeepAspectRatio, Qt::SmoothTransformation)), center_(center), moved_(std::move(moved))
    {
        setObjectName(QStringLiteral("flareCenter"));
        setFixedSize(image_.isNull() ? QSize(300, 200) : image_.size());
        setCursor(Qt::CrossCursor);
    }
    QPointF center() const { return center_; }
    void setCenter(QPointF c)
    {
        center_ = QPointF(std::clamp(c.x(), 0.0, 1.0), std::clamp(c.y(), 0.0, 1.0));
        update();
        moved_();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        p.drawImage(0, 0, image_);
        const QPointF c(center_.x() * width(), center_.y() * height());
        p.setPen(QPen(Qt::white, 1));
        p.drawLine(c - QPointF(6, 0), c + QPointF(6, 0));
        p.drawLine(c - QPointF(0, 6), c + QPointF(0, 6));
    }
    void mousePressEvent(QMouseEvent* e) override { place(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) place(e->position());
    }

private:
    void place(QPointF p) { setCenter(QPointF(p.x() / width(), p.y() / height())); }
    QImage image_;
    QPointF center_;
    std::function<void()> moved_;
};

} // namespace

std::optional<LastFilter> runLensFlare(QWidget* parent, Session* session)
{
    // La boîte de Photoshop : Luminosité, Centre du halo (vignette), Type d'objectif
    AdjustDialog dlg(parent, session, QObject::tr("Halo"));
    QDoubleSpinBox* brightness = dlg.addSlider(QObject::tr("Luminosité :"), 10, 300, remembered(QStringLiteral("flareBrightness"), 100), 0);
    brightness->setSuffix(QStringLiteral(" %"));
    auto* center = new FlareCenter(session->render(), QPointF(0.5, 0.5), [&dlg] { dlg.changed(); });
    dlg.addRow(QObject::tr("Centre du halo :"), center);
    auto* lensBox = new QGroupBox(QObject::tr("Type d'objectif"));
    auto* lensLayout = new QVBoxLayout(lensBox);
    auto* lenses = new QButtonGroup(lensBox);
    const QStringList names = {QObject::tr("Zoom 50-300 mm"), QObject::tr("Focale 35 mm"), QObject::tr("Focale 105 mm"), QObject::tr("Film")};
    const int chosen = static_cast<int>(remembered(QStringLiteral("flareLens"), 0));
    for (int i = 0; i < names.size(); ++i) {
        auto* b = new QRadioButton(names[i]);
        b->setObjectName(QStringLiteral("flareLens%1").arg(i));
        b->setChecked(i == chosen);
        lenses->addButton(b, i);
        lensLayout->addWidget(b);
    }
    dlg.addRow(lensBox);
    QObject::connect(lenses, &QButtonGroup::idToggled, &dlg, [&dlg](int, bool on) {
        if (on) dlg.changed();
    });
    const auto r = runFilter(dlg, session, QObject::tr("Halo"), [=] {
        const float b = static_cast<float>(brightness->value());
        const QPointF c = center->center();
        const auto lens = static_cast<img::FlareLens>(std::max(lenses->checkedId(), 0));
        return Fn([b, c, lens, canvas = session->doc().bounds()](img::FloatImage& px, int w, int h, int x0, int y0) {
            img::lensFlare(px, w, h, b, static_cast<float>(c.x()), static_cast<float>(c.y()), lens, canvas.translated(-x0, -y0));
        }, kLayer, kRgb);
    });
    if (r) {
        remember(QStringLiteral("flareBrightness"), brightness->value());
        remember(QStringLiteral("flareLens"), lenses->checkedId());
    }
    return r;
}

std::optional<LastFilter> runShapeBlur(QWidget* parent, Session* session)
{
    // La boîte de Photoshop : Rayon, puis la liste des formes personnalisées ; la forme choisie reste d'une
    // ouverture à l'autre (par son nom) ; au départ, un cercle plein comme dans PhotoCraft
    AdjustDialog dlg(parent, session, QObject::tr("Flou de forme"));
    QDoubleSpinBox* radius = dlg.addSlider(QObject::tr("Rayon :"), 5, 1000, remembered(QStringLiteral("shapeBlurRadius"), 10), 0);
    radius->setSuffix(QObject::tr(" pixels"));
    const QString savedName = QSettings().value(QStringLiteral("filter/shapeBlurShape")).toString();
    auto shape = std::make_shared<img::ShapePreset>(img::ShapePreset{QObject::tr("Cercle").toStdString(), *img::parseShape("O 50 50 50")});
    for (const img::ShapeGroup& g : ShapeLibrary::instance().groups())
        for (const img::ShapePreset& p : g.items)
            if (!savedName.isEmpty() && QString::fromStdString(p.name) == savedName) *shape = p;
    auto* picker = new ShapePicker;
    picker->setObjectName(QStringLiteral("shapeBlurShapes"));
    picker->setMinimumHeight(180);
    auto* current = new QLabel(QString::fromStdString(shape->name));
    current->setObjectName(QStringLiteral("shapeBlurName"));
    dlg.addRow(QObject::tr("Forme :"), current);
    dlg.addRow(picker);
    QObject::connect(picker, &ShapePicker::chosen, &dlg, [&dlg, shape, current](const img::ShapePreset& p) {
        *shape = p;
        current->setText(QString::fromStdString(p.name));
        dlg.changed();
    });
    const auto r = runFilter(dlg, session, QObject::tr("Flou de forme"), [radius, shape] {
        const float rad = static_cast<float>(radius->value());
        const img::Path path = shape->path;
        return Fn([rad, path](img::FloatImage& px, int w, int h, int, int) { img::shapeBlur(px, w, h, rad, path); }, kLayer, kChannels);
    });
    if (r) {
        remember(QStringLiteral("shapeBlurRadius"), radius->value());
        QSettings().setValue(QStringLiteral("filter/shapeBlurShape"), QString::fromStdString(shape->name));
    }
    return r;
}

namespace {

// Vignette de l'image avec la lumière : un glisser place la lumière ; Maj + glisser, le point visé du spot.
// Lumière infinie : sa direction va du centre vers le point placé (angle), d'autant plus rasante que ce point
// est loin du centre (élévation).
class LightPlacer : public QWidget {
public:
    LightPlacer(const QImage& image, img::LightSpec* light, std::function<void()> moved)
        : image_(image.scaled(320, 220, Qt::KeepAspectRatio, Qt::SmoothTransformation)), light_(light), moved_(std::move(moved))
    {
        setObjectName(QStringLiteral("lightPlacer"));
        setFixedSize(image_.isNull() ? QSize(320, 220) : image_.size());
        setCursor(Qt::CrossCursor);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), Qt::black);
        p.drawImage(0, 0, image_);
        const QPointF l(light_->x * width(), light_->y * height());
        p.setPen(QPen(Qt::white, 1));
        if (light_->kind == img::LightSpec::Kind::Spot) {
            const QPointF t(light_->targetX * width(), light_->targetY * height());
            p.drawLine(l, t);
            p.drawEllipse(t, 3, 3);
        } else if (light_->kind == img::LightSpec::Kind::Point) {
            const double r = light_->radius * std::min(width(), height());
            p.drawEllipse(l, r, r);
        } else {
            p.drawLine(QPointF(width() / 2.0, height() / 2.0), l);
        }
        p.setBrush(Qt::white);
        p.drawEllipse(l, 4, 4);
    }
    void mousePressEvent(QMouseEvent* e) override { place(e); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) place(e);
    }

private:
    void place(QMouseEvent* e)
    {
        const float x = std::clamp(static_cast<float>(e->position().x() / width()), 0.0f, 1.0f);
        const float y = std::clamp(static_cast<float>(e->position().y() / height()), 0.0f, 1.0f);
        if ((e->modifiers() & Qt::ShiftModifier) && light_->kind == img::LightSpec::Kind::Spot) {
            light_->targetX = x;
            light_->targetY = y;
        } else {
            light_->x = x;
            light_->y = y;
            // Infinie : angle et élévation d'après la position par rapport au centre
            const float dx = x - 0.5f, dy = y - 0.5f;
            light_->angle = std::atan2(-dy, dx) * 180 / 3.14159265f;
            light_->elevation = std::clamp(90 - std::hypot(dx, dy) * 2 * 90, 0.0f, 90.0f);
        }
        update();
        moved_();
    }
    QImage image_;
    img::LightSpec* light_;
    std::function<void()> moved_;
};

} // namespace

std::optional<LastFilter> runLightingEffects(QWidget* parent, Session* session)
{
    // Le panneau Propriétés de l'espace Eclairage de Photoshop, dans son ordre : type de lumière, Couleur et
    // Intensité, Ton direct, Exposition, Brillance, Métallique, Ambiance, Texture et Hauteur. Une seule
    // lumière ; les paramètres prédéfinis et l'ajout de lumières sont présents et grisés.
    AdjustDialog dlg(parent, session, QObject::tr("Eclairage"));
    auto spec = std::make_shared<img::LightingSpec>();
    img::LightSpec& light = spec->lights.front();
    auto* presets = new QComboBox;
    presets->addItem(QObject::tr("Par défaut"));
    presets->setEnabled(false);
    dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    auto* placer = new LightPlacer(session->render(), &light, [&dlg] { dlg.changed(); });
    dlg.addRow(placer);
    auto* lightsRow = new QWidget;
    auto* lr = new QHBoxLayout(lightsRow);
    lr->setContentsMargins(0, 0, 0, 0);
    lr->addWidget(new QLabel(QObject::tr("Lumières :")));
    for (const QString& t : {QObject::tr("Ajouter un nouveau spot"), QObject::tr("Ajouter une nouvelle lumière ponctuelle"), QObject::tr("Ajouter une nouvelle lumière infinie")}) {
        auto* b = new QPushButton(QStringLiteral("+"));
        b->setToolTip(t);
        b->setEnabled(false);
        b->setFixedWidth(28);
        lr->addWidget(b);
    }
    lr->addStretch();
    dlg.addRow(lightsRow);
    auto* kind = new QComboBox;
    kind->setObjectName(QStringLiteral("lightKind"));
    kind->addItems({QObject::tr("Point"), QObject::tr("Spot"), QObject::tr("Infini")});
    kind->setCurrentIndex(1);
    dlg.addRow(QObject::tr("Type :"), kind);
    auto* colorRow = new QWidget;
    auto* cr = new QHBoxLayout(colorRow);
    cr->setContentsMargins(0, 0, 0, 0);
    auto* swatch = new ColorSwatch(Qt::white, [&dlg] { dlg.changed(); });
    swatch->setObjectName(QStringLiteral("lightColor"));
    cr->addWidget(swatch);
    cr->addStretch();
    dlg.addRow(QObject::tr("Couleur :"), colorRow);
    QDoubleSpinBox* intensity = dlg.addSlider(QObject::tr("Intensité :"), -100, 100, 75, 0);
    QDoubleSpinBox* hotspot = dlg.addSlider(QObject::tr("Ton direct :"), 0, 100, 50, 0);
    QDoubleSpinBox* exposure = dlg.addSlider(QObject::tr("Exposition :"), -100, 100, 0, 0);
    QDoubleSpinBox* gloss = dlg.addSlider(QObject::tr("Brillance :"), -100, 100, 0, 0);
    QDoubleSpinBox* metallic = dlg.addSlider(QObject::tr("Métallique :"), -100, 100, 0, 0);
    QDoubleSpinBox* ambience = dlg.addSlider(QObject::tr("Ambiance :"), -100, 100, 8, 0);
    auto* texture = new QComboBox;
    texture->setObjectName(QStringLiteral("lightTexture"));
    texture->addItems({QObject::tr("Aucune"), QObject::tr("Rouge"), QObject::tr("Vert"), QObject::tr("Bleu"), QObject::tr("Transparence"), QObject::tr("Luminosité")});
    dlg.addRow(QObject::tr("Texture :"), texture);
    QDoubleSpinBox* height = dlg.addSlider(QObject::tr("Hauteur :"), 0, 100, 50, 0);
    hotspot->setEnabled(true);
    const auto kindChanged = [&, kind, hotspot, placer] {
        static constexpr img::LightSpec::Kind kinds[] = {img::LightSpec::Kind::Point, img::LightSpec::Kind::Spot, img::LightSpec::Kind::Infinite};
        light.kind = kinds[std::clamp(kind->currentIndex(), 0, 2)];
        hotspot->setEnabled(light.kind == img::LightSpec::Kind::Spot);
        placer->update();
        dlg.changed();
    };
    QObject::connect(kind, &QComboBox::currentIndexChanged, &dlg, kindChanged);
    QObject::connect(texture, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const auto r = runFilter(dlg, session, QObject::tr("Eclairage"), [=, &light] {
        const QColor c = swatch->color();
        light.color[0] = static_cast<float>(c.redF());
        light.color[1] = static_cast<float>(c.greenF());
        light.color[2] = static_cast<float>(c.blueF());
        light.intensity = static_cast<float>(intensity->value());
        light.hotspot = static_cast<float>(hotspot->value());
        spec->exposure = static_cast<float>(exposure->value());
        spec->gloss = static_cast<float>(gloss->value());
        spec->metallic = static_cast<float>(metallic->value());
        spec->ambience = static_cast<float>(ambience->value());
        spec->texture = static_cast<img::LightingSpec::Texture>(texture->currentIndex());
        spec->height = static_cast<float>(height->value());
        const img::LightingSpec s = *spec;
        return Fn([s, canvas = session->doc().bounds()](img::FloatImage& px, int w, int h, int x0, int y0) {
            img::lightingEffects(px, w, h, s, canvas.translated(-x0, -y0));
        }, kLayer, kRgb);
    });
    return r;
}

namespace {

// Réglages des cinq flous de la galerie, tous appliqués s'ils sont cochés
struct GalleryState {
    bool on[5] = {};
    int current = 0; // le flou dont la vignette montre et place les poignées
    img::FieldPin field;
    img::IrisPin iris;
    float tiltBlur = 15, tiltX = 0.5f, tiltY = 0.5f, tiltAngle = 0, tiltFocus = 0.1f, tiltTransition = 0.15f;
    img::BlurPath path;
    img::SpinPin spin;
};

// Vignette de l'image : un glisser place le flou en cours ; Maj + glisser règle sa taille (diaphragme, rotation),
// son angle (inclinaison-décalage) ; pour le tracé, le glisser va du début à la fin du tracé
class GalleryPlacer : public QWidget {
public:
    GalleryPlacer(const QImage& image, GalleryState* state, std::function<void()> moved)
        : image_(image.scaled(360, 240, Qt::KeepAspectRatio, Qt::SmoothTransformation)), s_(state), moved_(std::move(moved))
    {
        setObjectName(QStringLiteral("galleryPlacer"));
        setFixedSize(image_.isNull() ? QSize(360, 240) : image_.size());
        // Affichage › Afficher › Modifier les épingles : décochée, les épingles ne sont ni dessinées ni déplaçables
        pins_ = QSettings().value(QStringLiteral("view/editPins"), true).toBool();
        setCursor(pins_ ? Qt::CrossCursor : Qt::ArrowCursor);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), Qt::black);
        p.drawImage(0, 0, image_);
        if (!pins_) return;
        p.setPen(QPen(Qt::white, 1));
        const double ss = std::min(width(), height());
        const auto at = [this](float x, float y) { return QPointF(x * width(), y * height()); };
        switch (s_->current) {
        case 0:
            p.drawEllipse(at(s_->field.x, s_->field.y), 5, 5);
            break;
        case 1: {
            p.save();
            p.translate(at(s_->iris.x, s_->iris.y));
            p.rotate(s_->iris.angle);
            p.drawEllipse(QPointF(), s_->iris.radiusX * ss, s_->iris.radiusY * ss);
            p.setPen(QPen(Qt::white, 1, Qt::DashLine));
            p.drawEllipse(QPointF(), s_->iris.radiusX * ss * s_->iris.feather, s_->iris.radiusY * ss * s_->iris.feather);
            p.restore();
            break;
        }
        case 2: {
            p.save();
            p.translate(at(s_->tiltX, s_->tiltY));
            p.rotate(-s_->tiltAngle);
            const double f = s_->tiltFocus * ss, t = (s_->tiltFocus + s_->tiltTransition) * ss, l = width() + height();
            p.drawLine(QPointF(-l, -f), QPointF(l, -f));
            p.drawLine(QPointF(-l, f), QPointF(l, f));
            p.setPen(QPen(Qt::white, 1, Qt::DashLine));
            p.drawLine(QPointF(-l, -t), QPointF(l, -t));
            p.drawLine(QPointF(-l, t), QPointF(l, t));
            p.restore();
            break;
        }
        case 3: {
            const auto& pts = s_->path.points;
            for (size_t i = 1; i < pts.size(); ++i) p.drawLine(at(pts[i - 1][0], pts[i - 1][1]), at(pts[i][0], pts[i][1]));
            if (!pts.empty()) p.drawEllipse(at(pts.back()[0], pts.back()[1]), 3, 3);
            break;
        }
        default:
            p.save();
            p.translate(at(s_->spin.x, s_->spin.y));
            p.rotate(s_->spin.angle);
            p.drawEllipse(QPointF(), s_->spin.radiusX * ss, s_->spin.radiusY * ss);
            p.restore();
            break;
        }
        p.setBrush(Qt::white);
        const QPointF c = s_->current == 0 ? at(s_->field.x, s_->field.y)
                        : s_->current == 1 ? at(s_->iris.x, s_->iris.y)
                        : s_->current == 2 ? at(s_->tiltX, s_->tiltY)
                        : s_->current == 3 ? at(s_->path.points.front()[0], s_->path.points.front()[1])
                                           : at(s_->spin.x, s_->spin.y);
        p.drawEllipse(c, 3, 3);
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (!pins_) return;
        press_ = frac(e->position());
        if (s_->current == 3 && !(e->modifiers() & Qt::ShiftModifier)) s_->path.points = {{press_[0], press_[1]}, {press_[0], press_[1]}};
        place(e);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (pins_ && (e->buttons() & Qt::LeftButton)) place(e);
    }

private:
    bool pins_ = true;
    std::array<float, 2> frac(QPointF p) const
    {
        return {std::clamp(static_cast<float>(p.x() / width()), 0.0f, 1.0f), std::clamp(static_cast<float>(p.y() / height()), 0.0f, 1.0f)};
    }
    void place(QMouseEvent* e)
    {
        const auto [x, y] = frac(e->position());
        const bool shift = e->modifiers() & Qt::ShiftModifier;
        const float ss = static_cast<float>(std::min(width(), height()));
        const auto dist = [&](float cx, float cy, float& rx, float& ry) {
            rx = std::max(std::abs(x - cx) * static_cast<float>(width()) / ss, 0.02f);
            ry = std::max(std::abs(y - cy) * static_cast<float>(height()) / ss, 0.02f);
        };
        switch (s_->current) {
        case 0:
            s_->field.x = x;
            s_->field.y = y;
            break;
        case 1:
            if (shift) dist(s_->iris.x, s_->iris.y, s_->iris.radiusX, s_->iris.radiusY);
            else s_->iris.x = x, s_->iris.y = y;
            break;
        case 2:
            if (shift) s_->tiltAngle = std::atan2(-(y - s_->tiltY) * static_cast<float>(height()), (x - s_->tiltX) * static_cast<float>(width())) * 180 / 3.14159265f;
            else s_->tiltX = x, s_->tiltY = y;
            break;
        case 3:
            if (shift && s_->path.points.size() < 16) s_->path.points.push_back({x, y}); // Maj : un point de plus
            else s_->path.points.back() = {x, y};
            break;
        default:
            if (shift) dist(s_->spin.x, s_->spin.y, s_->spin.radiusX, s_->spin.radiusY);
            else s_->spin.x = x, s_->spin.y = y;
            break;
        }
        update();
        moved_();
    }
    QImage image_;
    GalleryState* s_;
    std::array<float, 2> press_{};
    std::function<void()> moved_;
};

} // namespace

std::optional<LastFilter> runBlurGallery(QWidget* parent, Session* session, int first)
{
    // Le panneau « Outils de flou » de Photoshop : les cinq flous dans son ordre, chacun avec sa case ; le
    // panneau Effets (bokeh), les effets de mouvement et le bruit sont présents et grisés
    AdjustDialog dlg(parent, session, QObject::tr("Galerie d'effets de flou"));
    auto state = std::make_shared<GalleryState>();
    state->on[std::clamp(first, 0, 4)] = true;
    state->current = std::clamp(first, 0, 4);
    auto* placer = new GalleryPlacer(session->render(), state.get(), [&dlg] { dlg.changed(); });
    dlg.addRow(placer);
    static const char* const names[5] = {QT_TRANSLATE_NOOP("QObject", "Flou de profondeur de champ"), QT_TRANSLATE_NOOP("QObject", "Flou de diaphragme"),
                                         QT_TRANSLATE_NOOP("QObject", "Inclinaison-Décalage"), QT_TRANSLATE_NOOP("QObject", "Flou de tracé"),
                                         QT_TRANSLATE_NOOP("QObject", "Flou de rotation")};
    std::array<QGroupBox*, 5> boxes{};
    for (int i = 0; i < 5; ++i) {
        auto* box = new QGroupBox(QObject::tr(names[i]));
        box->setObjectName(QStringLiteral("gallery%1").arg(i));
        box->setCheckable(true);
        box->setChecked(state->on[i]);
        new QGridLayout(box);
        boxes[static_cast<size_t>(i)] = box;
        dlg.addRow(box);
    }
    // Curseur « libellé, champ » dans une section
    const auto slider = [&dlg](QGroupBox* box, const QString& label, double min, double max, double value, const QString& suffix) {
        auto* grid = static_cast<QGridLayout*>(box->layout());
        const int row = grid->rowCount();
        auto* f = new QDoubleSpinBox;
        f->setRange(min, max);
        f->setDecimals(0);
        f->setValue(value);
        f->setSuffix(suffix);
        auto* s = new QSlider(Qt::Horizontal);
        s->setRange(static_cast<int>(min), static_cast<int>(max));
        s->setValue(static_cast<int>(value));
        QObject::connect(s, &QSlider::valueChanged, f, [f](int v) { f->setValue(v); });
        QObject::connect(f, &QDoubleSpinBox::valueChanged, s, [s, &dlg](double v) {
            const QSignalBlocker b(s);
            s->setValue(static_cast<int>(std::lround(v)));
            dlg.changed();
        });
        grid->addWidget(new QLabel(label), row, 0);
        grid->addWidget(f, row, 1);
        grid->addWidget(s, row + 1, 0, 1, 2);
        return f;
    };
    const QString px = QObject::tr(" px");
    QDoubleSpinBox* fieldBlur = slider(boxes[0], QObject::tr("Flou :"), 0, 500, 15, px);
    QDoubleSpinBox* irisBlur = slider(boxes[1], QObject::tr("Flou :"), 0, 500, 15, px);
    QDoubleSpinBox* tiltBlur = slider(boxes[2], QObject::tr("Flou :"), 0, 500, 15, px);
    QDoubleSpinBox* distortion = slider(boxes[2], QObject::tr("Distorsion :"), -100, 100, 0, QStringLiteral(" %"));
    distortion->setEnabled(false);
    auto* symmetric = new QCheckBox(QObject::tr("Distorsion symétrique"));
    symmetric->setEnabled(false);
    static_cast<QGridLayout*>(boxes[2]->layout())->addWidget(symmetric, static_cast<QGridLayout*>(boxes[2]->layout())->rowCount(), 0, 1, 2);
    QDoubleSpinBox* speed = slider(boxes[3], QObject::tr("Vitesse :"), 0, 500, 50, QStringLiteral(" %"));
    QDoubleSpinBox* taper = slider(boxes[3], QObject::tr("Effilé :"), 0, 100, 0, QStringLiteral(" %"));
    for (const QString& t : {QObject::tr("Flou centré"), QObject::tr("Modifier les formes de flou")}) {
        auto* c = new QCheckBox(t);
        c->setEnabled(false);
        static_cast<QGridLayout*>(boxes[3]->layout())->addWidget(c, static_cast<QGridLayout*>(boxes[3]->layout())->rowCount(), 0, 1, 2);
    }
    QDoubleSpinBox* spinAngle = slider(boxes[4], QObject::tr("Angle du flou :"), 0, 360, 15, QStringLiteral(" °"));
    auto* effects = new QGroupBox(QObject::tr("Effets"));
    auto* eg = new QGridLayout(effects);
    int row = 0;
    for (const QString& t : {QObject::tr("Lumière bokeh :"), QObject::tr("Couleur bokeh :")}) {
        auto* s = new QSlider(Qt::Horizontal);
        s->setEnabled(false);
        eg->addWidget(new QLabel(t), row, 0);
        eg->addWidget(s, row++, 1);
    }
    effects->setEnabled(false);
    dlg.addRow(effects);
    for (int i = 0; i < 5; ++i)
        QObject::connect(boxes[static_cast<size_t>(i)], &QGroupBox::toggled, &dlg, [&dlg, state, placer, i](bool on) {
            state->on[i] = on;
            if (on) state->current = i;
            placer->update();
            dlg.changed();
        });
    const auto r = runFilter(dlg, session, QObject::tr("Galerie d'effets de flou"), [=] {
        GalleryState s = *state;
        s.field.blur = static_cast<float>(fieldBlur->value());
        s.iris.blur = static_cast<float>(irisBlur->value());
        s.tiltBlur = static_cast<float>(tiltBlur->value());
        s.path.speed = static_cast<float>(speed->value());
        s.path.taper = static_cast<float>(taper->value());
        s.spin.blurAngle = static_cast<float>(spinAngle->value());
        // Dans l'ordre du panneau, chacun sur le résultat du précédent
        return Fn([s, doc = session->doc().bounds()](img::FloatImage& px, int w, int h, int x0, int y0) {
            const img::Rect canvas = doc.translated(-x0, -y0);
            if (s.on[0]) img::fieldBlur(px, w, h, {s.field}, canvas);
            if (s.on[1]) img::irisBlur(px, w, h, {s.iris}, canvas);
            if (s.on[2]) img::tiltShift(px, w, h, s.tiltBlur, s.tiltX, s.tiltY, s.tiltAngle, s.tiltFocus, s.tiltTransition, canvas);
            if (s.on[3]) img::pathBlur(px, w, h, {s.path}, canvas);
            if (s.on[4]) img::spinBlur(px, w, h, {s.spin});
        }, s.on[4] ? img::FilterReach::Canvas : kLayer, kChannels);
    });
    return r;
}

std::optional<LastFilter> runLensBlur(QWidget* parent, Session* session, CanvasWidget* view)
{
    // La boîte de Photoshop, dans son ordre : Aperçu, Carte de profondeur (Source, Distance focale du flou,
    // Inverser), Ouverture (Forme, Rayon, Courbure de la lame, Rotation), Spéculaires (Luminosité, Seuil), Bruit
    // (Quantité, Répartition, Monochromatique)
    AdjustDialog dlg(parent, session, QObject::tr("Flou de l'objectif"));
    const img::Document& doc = session->doc();
    // Garder les tuiles d'origine. Une seule carte à la fois est dépliée, à sa précision native.
    const auto original = session->paintTargetBeforePreview();
    std::vector<std::pair<QString, img::LayerMask>> maps;
    if (const img::Layer* l = doc.activeLayer(); l && l->mask) maps.emplace_back(QObject::tr("Masque de fusion"), *l->mask);
    for (const img::AlphaChannel& c : doc.channels) maps.emplace_back(QString::fromStdString(c.name), c.plane);
    std::shared_ptr<std::vector<float>> depthMap;
    int loaded = -1;
    const auto readDepth = [&](int src) {
        if (src == loaded) return depthMap;
        depthMap.reset();
        if (src >= 2) {
            const auto& plane = maps.at(size_t(src - 2)).second;
            depthMap = std::make_shared<std::vector<float>>(size_t(doc.width()) * doc.height());
            for (int y = 0; y < doc.height(); ++y)
                img::readMaskRow(plane, 0, y, doc.width(), depthMap->data() + size_t(y) * doc.width());
        }
        loaded = src;
        return depthMap;
    };
    auto* speed = new QWidget;
    auto* sr = new QHBoxLayout(speed);
    sr->setContentsMargins(0, 0, 0, 0);
    auto* faster = new QRadioButton(QObject::tr("Plus rapide"));
    auto* accurate = new QRadioButton(QObject::tr("Plus précis"));
    faster->setObjectName(QStringLiteral("lensFaster"));
    accurate->setObjectName(QStringLiteral("lensAccurate"));
    faster->setChecked(true);
    faster->setToolTip(QObject::tr("Réduire l’aperçu des grandes images selon le zoom."));
    accurate->setToolTip(QObject::tr("Calculer l’aperçu à la résolution du document."));
    sr->addWidget(faster);
    sr->addWidget(accurate);
    sr->addStretch();
    dlg.addRow(speed);
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("lensDepth"));
    source->addItem(QObject::tr("Aucun(e)"));
    source->addItem(QObject::tr("Transparence"));
    for (const auto& m : maps) source->addItem(m.first);
    dlg.addRow(QObject::tr("Source :"), source);
    const int depthFirst = dlg.rowCount();
    QDoubleSpinBox* focal = dlg.addSlider(QObject::tr("Distance focale du flou :"), 0, 255, 0, 0);
    auto* invert = new QCheckBox(QObject::tr("Inverser"));
    focal->setObjectName(QStringLiteral("lensFocal"));
    invert->setObjectName(QStringLiteral("lensInvert"));
    focal->setToolTip(QObject::tr("Cliquez sur l’image pour choisir la distance focale du flou."));
    dlg.addRow(invert);
    const int depthEnd = dlg.rowCount();
    auto* shape = new QComboBox;
    shape->setObjectName(QStringLiteral("lensShape"));
    shape->addItems({QObject::tr("Triangle (3)"), QObject::tr("Carré (4)"), QObject::tr("Pentagone (5)"), QObject::tr("Hexagone (6)"),
                     QObject::tr("Heptagone (7)"), QObject::tr("Octogone (8)")});
    shape->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("lensBlades"), 6)) - 3);
    dlg.addRow(QObject::tr("Forme :"), shape);
    QDoubleSpinBox* radius = dlg.addSlider(QObject::tr("Rayon :"), 0, 100, remembered(QStringLiteral("lensRadius"), 15), 0);
    QDoubleSpinBox* curvature = dlg.addSlider(QObject::tr("Courbure de la lame :"), 0, 100, remembered(QStringLiteral("lensCurvature"), 0), 0);
    QDoubleSpinBox* rotation = dlg.addSlider(QObject::tr("Rotation :"), 0, 360, remembered(QStringLiteral("lensRotation"), 0), 0);
    QDoubleSpinBox* brightness = dlg.addSlider(QObject::tr("Luminosité :"), 0, 100, remembered(QStringLiteral("lensBrightness"), 0), 0);
    QDoubleSpinBox* threshold = dlg.addSlider(QObject::tr("Seuil :"), 0, 255, remembered(QStringLiteral("lensThreshold"), 255), 0);
    QDoubleSpinBox* noise = dlg.addSlider(QObject::tr("Quantité :"), 0, 100, remembered(QStringLiteral("lensNoise"), 0), 0);
    auto* distribution = new QWidget;
    auto* dr = new QHBoxLayout(distribution);
    dr->setContentsMargins(0, 0, 0, 0);
    auto* uniform = new QRadioButton(QObject::tr("Uniforme"));
    auto* gaussian = new QRadioButton(QObject::tr("Gaussienne"));
    (remembered(QStringLiteral("lensGaussian"), 0) != 0 ? gaussian : uniform)->setChecked(true);
    dr->addWidget(uniform);
    dr->addWidget(gaussian);
    dr->addStretch();
    dlg.addRow(QObject::tr("Répartition :"), distribution);
    auto* mono = new QCheckBox(QObject::tr("Monochromatique"));
    mono->setChecked(remembered(QStringLiteral("lensMono"), 0) != 0);
    dlg.addRow(mono);
    QWidget* pick = imagepick::attachPick(&dlg, [&](QPoint p, Qt::KeyboardModifiers) {
        const int src = source->currentIndex();
        if (src <= 0 || !doc.bounds().contains(p.x(), p.y())) return;
        float depth = 0;
        if (src == 1) {
            if (!original) return;
            depth = original->pixelAt(p.x(), p.y()).a / 255.f;
        } else {
            img::readMaskRow(maps.at(size_t(src - 2)).second, p.x(), p.y(), 1, &depth);
        }
        focal->setValue(std::lround(255 * std::clamp(invert->isChecked() ? 1.f - depth : depth, 0.f, 1.f)));
    });
    const auto depthChanged = [&] {
        const bool on = source->currentIndex() > 0;
        dlg.enableRows(depthFirst, depthEnd, on);
        if (pick) pick->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    };
    depthChanged();
    QObject::connect(source, &QComboBox::currentIndexChanged, &dlg, [&] {
        depthChanged();
        dlg.changed();
    });
    QObject::connect(accurate, &QRadioButton::toggled, &dlg, &AdjustDialog::changed);
    for (QComboBox* c : {shape})
        QObject::connect(c, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    for (QAbstractButton* b : std::initializer_list<QAbstractButton*>{invert, gaussian, mono})
        QObject::connect(b, &QAbstractButton::toggled, &dlg, &AdjustDialog::changed);
    const uint32_t seed = filterSeed();
    const auto build = [&](bool preview) {
        img::LensSpec l;
        if (preview && faster->isChecked() && view && doc.filterMargin() < 0)
            l.previewStep = img::lensPreviewStep(doc.width(), doc.height(), view->zoom() * view->devicePixelRatioF());
        l.radius = static_cast<float>(radius->value());
        l.blades = shape->currentIndex() + 3;
        l.curvature = static_cast<float>(curvature->value());
        l.rotation = static_cast<float>(rotation->value());
        const int src = source->currentIndex();
        l.depth = src == 0 ? img::LensSpec::Depth::None : src == 1 ? img::LensSpec::Depth::Transparency : img::LensSpec::Depth::Map;
        l.focal = static_cast<float>(focal->value());
        l.invert = invert->isChecked();
        l.brightness = static_cast<float>(brightness->value());
        l.threshold = static_cast<float>(threshold->value());
        l.noise = static_cast<float>(noise->value());
        l.gaussian = gaussian->isChecked();
        l.mono = mono->isChecked();
        l.seed = seed;
        const auto map = readDepth(src);
        return Fn([l, map](img::FloatImage& px, int w, int h, int x0, int y0) { img::lensBlur(px, w, h, x0, y0, l, map.get()); }, map ? img::FilterReach::Canvas : kLayer,
                  {img::FilterSamples::Together, [l, map](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int x0, int y0) {
                       img::lensBlur(px, black, c.format, w, h, x0, y0, l, map.get());
                   }});
    };
    dlg.setPreviewFilter([&] { return makeFilter(session, build(true)); });
    const auto r = runFilter(dlg, session, QObject::tr("Flou de l'objectif"), [&] { return build(false); });
    if (r) {
        remember(QStringLiteral("lensBlades"), shape->currentIndex() + 3);
        remember(QStringLiteral("lensRadius"), radius->value());
        remember(QStringLiteral("lensCurvature"), curvature->value());
        remember(QStringLiteral("lensRotation"), rotation->value());
        remember(QStringLiteral("lensBrightness"), brightness->value());
        remember(QStringLiteral("lensThreshold"), threshold->value());
        remember(QStringLiteral("lensNoise"), noise->value());
        remember(QStringLiteral("lensGaussian"), gaussian->isChecked() ? 1 : 0);
        remember(QStringLiteral("lensMono"), mono->isChecked() ? 1 : 0);
    }
    return r;
}

std::optional<LastFilter> runDisplace(QWidget* parent, Session* session, const std::vector<DisplaceSource>& sources,
                                      const std::function<bool(img::Document&)>& choose)
{
    if (sources.empty()) return std::nullopt;
    // La boîte de Photoshop : Echelle horizontale et verticale, Carte de déplacement (Adapter, Juxtaposer),
    // Zones non définies (Boucler, Répéter les pixels de bord)
    AdjustDialog dlg(parent, session, QObject::tr("Dispersion"));
    QDoubleSpinBox* sx = dlg.addSlider(QObject::tr("Echelle horizontale (%) :"), -999, 999, remembered(QStringLiteral("displaceX"), 10), 0);
    QDoubleSpinBox* sy = dlg.addSlider(QObject::tr("Echelle verticale (%) :"), -999, 999, remembered(QStringLiteral("displaceY"), 10), 0);
    const Choice fit = addChoice(dlg, QObject::tr("Carte de déplacement"), {QObject::tr("Adapter"), QObject::tr("Juxtaposer")},
                                 static_cast<int>(remembered(QStringLiteral("displaceTile"), 0)));
    const Choice undefined = addChoice(dlg, QObject::tr("Zones non définies"), {QObject::tr("Boucler"), QObject::tr("Répéter les pixels de bord")},
                                       static_cast<int>(remembered(QStringLiteral("displaceRepeat"), 1)));
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("displaceSource"));
    for (const auto& entry : sources) source->addItem(entry.name);
    dlg.addRow(QObject::tr("Document de déplacement :"), source);
    QObject::connect(source, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);

    // La carte est figée pour les réglages successifs et Dernier filtre, même si sa fenêtre se ferme.
    struct Map {
        img::FloatImage pixels;
        int w, h;
        bool levels;
        explicit Map(const img::Document& doc)
            : pixels(size_t(doc.width()) * doc.height() * 4), w(doc.width()), h(doc.height()), levels(doc.color.format.sample == img::SampleType::U8)
        {
            doc.compositeNative(doc.bounds(), pixels.data());
        }
    };
    const img::Rect frame = frameOf(session);
    const bool selected = session->doc().hasSelection();
    const auto filter = [&](std::shared_ptr<const Map> map) {
        const float hx = static_cast<float>(sx->value()), hy = static_cast<float>(sy->value());
        const bool stretch = fit.index() == 0, wrap = undefined.index() == 0;
        return Fn([=](img::FloatImage& px, int w, int h, int x0, int y0) {
            const img::Rect over = selected ? frame.translated(-x0, -y0) : img::Rect{0, 0, w, h};
            img::displace(px, w, h, over, hx, hy, stretch, wrap, map->pixels, map->w, map->h, map->levels);
        }, img::FilterReach::Source, kChannels);
    };
    std::shared_ptr<const Map> map;
    int loaded = -1;
    const auto selectedMap = [&] {
        const int i = source->currentIndex();
        if (loaded == i) return;
        // La cible elle-même peut servir de carte. Repartir des pixels d'origine.
        session->hidePreview();
        const auto* doc = sources.at(size_t(i)).doc;
        map = doc ? std::make_shared<Map>(*doc) : nullptr;
        loaded = i;
    };
    dlg.setOwnPreview(nullptr, [&](bool shown) {
        selectedMap();
        dlg.setPreviewAvailable(bool(map));
        if (map && shown) session->previewFilter(makeFilter(session, filter(map)));
        else session->hidePreview();
    });
    const QString label = QObject::tr("Dispersion");
    const bool accepted = dlg.run(label);
    session->endPreview(false, label);
    if (!accepted) return std::nullopt;
    selectedMap(); // un choix validé au clavier peut encore attendre sa mise à jour
    if (!map) {
        img::Document doc;
        if (!choose(doc)) return std::nullopt;
        map = std::make_shared<Map>(doc);
    }
    const Fn fn = filter(map);
    if (!session->applyFilterNow(makeFilter(session, fn), label)) return std::nullopt;
    remember(QStringLiteral("displaceX"), sx->value());
    remember(QStringLiteral("displaceY"), sy->value());
    remember(QStringLiteral("displaceTile"), fit.index());
    remember(QStringLiteral("displaceRepeat"), undefined.index());
    return LastFilter{label, fn};
}

std::optional<LastFilter> runDeinterlace(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Désentrelacement"));
    const Choice eliminate = addChoice(dlg, QObject::tr("Supprimer"), {QObject::tr("Lignes impaires"), QObject::tr("Lignes paires")},
                                       static_cast<int>(remembered(QStringLiteral("deinterlaceEven"), 0)));
    const Choice create = addChoice(dlg, QObject::tr("Créer de nouveaux champs par"), {QObject::tr("Duplication"), QObject::tr("Interpolation")},
                                    static_cast<int>(remembered(QStringLiteral("deinterlaceInterpolate"), 1)));
    const auto r = runFilter(dlg, session, QObject::tr("Désentrelacement"), [eliminate, create] {
        const bool even = eliminate.index() == 1, interpolate = create.index() == 1;
        return Fn([even, interpolate](img::FloatImage& px, int w, int h, int, int y0) { img::deinterlace(px, w, h, even, interpolate, y0); }, kLayer, kChannels);
    });
    if (r) {
        remember(QStringLiteral("deinterlaceEven"), eliminate.index());
        remember(QStringLiteral("deinterlaceInterpolate"), create.index());
    }
    return r;
}

std::optional<LastFilter> runCustom(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Personnalisé"));
    // Grille 5 × 5 des coefficients (0 : sans effet)
    auto* gridBox = new QWidget;
    auto* grid = new QGridLayout(gridBox);
    grid->setContentsMargins(0, 0, 0, 0);
    std::array<QSpinBox*, 25> cells{};
    const QList<QVariant> saved = QSettings().value(QStringLiteral("filter/customKernel")).toList();
    for (int i = 0; i < 25; ++i) {
        auto* f = new QSpinBox;
        f->setRange(-999, 999);
        f->setValue(saved.size() == 25 ? saved[i].toInt() : (i == 12 ? 1 : 0));
        f->setButtonSymbols(QAbstractSpinBox::NoButtons);
        f->setAlignment(Qt::AlignCenter);
        f->setFixedWidth(48);
        grid->addWidget(f, i / 5, i % 5);
        cells[static_cast<size_t>(i)] = f;
        QObject::connect(f, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    }
    dlg.addRow(gridBox);
    auto* scale = new QSpinBox;
    scale->setRange(1, 9999);
    scale->setValue(static_cast<int>(remembered(QStringLiteral("customScale"), 1)));
    auto* offset = new QSpinBox;
    offset->setRange(-9999, 9999);
    offset->setValue(static_cast<int>(remembered(QStringLiteral("customOffset"), 0)));
    dlg.addRow(QObject::tr("Echelle :"), scale);
    dlg.addRow(QObject::tr("Décalage :"), offset);
    QObject::connect(scale, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    QObject::connect(offset, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    // Charger… et Enregistrer… : fichiers .acf pas encore lus
    for (const QString& label : {QObject::tr("Charger..."), QObject::tr("Enregistrer...")}) {
        auto* b = new QPushButton(label);
        b->setEnabled(false);
        dlg.buttons()->insertWidget(dlg.buttons()->count() - 1, b);
    }
    const auto r = runFilter(dlg, session, QObject::tr("Personnalisé"), [cells, scale, offset] {
        std::array<float, 25> k{};
        for (size_t i = 0; i < 25; ++i) k[i] = static_cast<float>(cells[i]->value());
        const float sc = static_cast<float>(scale->value()), off = static_cast<float>(offset->value());
        return Fn([k, sc, off](img::FloatImage& px, int w, int h, int, int) { img::customKernel(px, w, h, k, sc, off); }, kLayer,
                  img::perChannel([k, sc, off](Px& px, int w, int h, int, int, int) { img::customKernel(px, w, h, k, sc, off); }, true));
    });
    if (r) {
        QList<QVariant> list;
        for (QSpinBox* f : cells) list << f->value();
        QSettings().setValue(QStringLiteral("filter/customKernel"), list);
        remember(QStringLiteral("customScale"), scale->value());
        remember(QStringLiteral("customOffset"), offset->value());
    }
    return r;
}

std::optional<LastFilter> runHsbHsl(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Paramètres TSL/TSI"));
    const QStringList models{QObject::tr("RVB"), QObject::tr("TSI"), QObject::tr("TSL")};
    const Choice input = addChoice(dlg, QObject::tr("Mode d'entrée"), models, static_cast<int>(remembered(QStringLiteral("hsbInput"), 0)));
    const Choice output = addChoice(dlg, QObject::tr("Ordre des lignes"), models, static_cast<int>(remembered(QStringLiteral("hsbOutput"), 1)));
    const auto r = runFilter(dlg, session, QObject::tr("TSL/TSI"), [input, output] {
        const auto in = static_cast<img::HsbModel>(input.index()), out = static_cast<img::HsbModel>(output.index());
        return Fn([in, out](img::FloatImage& px, int w, int h, int, int) { img::hsbHsl(px, w, h, in, out); }, kLayer, kRgb);
    });
    if (r) {
        remember(QStringLiteral("hsbInput"), input.index());
        remember(QStringLiteral("hsbOutput"), output.index());
    }
    return r;
}

std::optional<LastFilter> runCrystallize(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Cristallisation"));
    QDoubleSpinBox* cell = field(dlg, QObject::tr("Taille de la cellule :"), 3, 300, remembered(QStringLiteral("crystallizeCell"), 10), 0, QString());
    const uint32_t seed = filterSeed();
    const auto r = runFilter(dlg, session, QObject::tr("Cristallisation"), [cell, seed] {
        const float c = static_cast<float>(cell->value());
        return Fn([c, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::crystallize(px, w, h, x0, y0, c, seed); }, kLayer, kChannels);
    });
    if (r) remember(QStringLiteral("crystallizeCell"), cell->value());
    return r;
}

std::optional<LastFilter> runPointillize(QWidget* parent, Session* session, const QColor& background)
{
    AdjustDialog dlg(parent, session, QObject::tr("Pointillisme"));
    QDoubleSpinBox* cell = field(dlg, QObject::tr("Taille de la cellule :"), 3, 300, remembered(QStringLiteral("pointillizeCell"), 5), 0, QString());
    const uint32_t seed = filterSeed();
    const std::array<float, 3> bg = rgbOf(background);
    const auto r = runFilter(dlg, session, QObject::tr("Pointillisme"), [cell, seed, bg] {
        const float c = static_cast<float>(cell->value());
        return Fn([c, seed, bg](img::FloatImage& px, int w, int h, int x0, int y0) { img::pointillize(px, w, h, x0, y0, c, seed, bg.data()); }, kLayer,
                  {img::FilterSamples::Together, [c, seed, bg](Px& px, Px& black, const DocColor& color, int w, int h, int x0, int y0) {
                       const std::array<float, 4> v = img::filterColor(color, bg);
                       const float ink[3] = {v[3], v[3], v[3]};
                       img::pointillize(px, w, h, x0, y0, c, seed, v.data(), !black.empty());
                       if (!black.empty()) img::pointillize(black, w, h, x0, y0, c, seed, ink, true);
                   }, {}});
    });
    if (r) remember(QStringLiteral("pointillizeCell"), cell->value());
    return r;
}

std::optional<LastFilter> runMezzotint(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Mezzo-tinto"));
    auto* type = new QComboBox;
    type->addItems({QObject::tr("Points fins"), QObject::tr("Points moyens"), QObject::tr("Points granuleux"), QObject::tr("Points grossiers"),
                    QObject::tr("Traits courts"), QObject::tr("Traits moyens"), QObject::tr("Traits longs"), QObject::tr("Barres courtes"),
                    QObject::tr("Barres moyennes"), QObject::tr("Barres longues")});
    type->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("mezzotintType"), 0)));
    dlg.addRow(QObject::tr("Type :"), type);
    QObject::connect(type, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const uint32_t seed = filterSeed();
    const auto r = runFilter(dlg, session, QObject::tr("Mezzo-tinto"), [type, seed] {
        const auto t = static_cast<img::MezzotintType>(type->currentIndex());
        return Fn([t, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::mezzotint(px, w, h, x0, y0, t, seed); }, kLayer,
                  img::perChannel([t, seed](Px& px, int w, int h, int x0, int y0, int first) { img::mezzotint(px, w, h, x0, y0, t, seed, first); }, false, img::ColorMode::Lab));
    });
    if (r) remember(QStringLiteral("mezzotintType"), type->currentIndex());
    return r;
}

std::optional<LastFilter> runColorHalftone(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Demi-teintes couleur"));
    auto* radius = new QSpinBox;
    radius->setRange(4, 127);
    radius->setValue(static_cast<int>(remembered(QStringLiteral("halftoneRadius"), 8)));
    radius->setSuffix(QObject::tr(" pixels"));
    dlg.addRow(QObject::tr("Rayon max. :"), radius);
    QObject::connect(radius, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    auto* group = new QGroupBox(QObject::tr("Angles d'écran (degrés)"));
    auto* form = new QGridLayout(group);
    const int defaults[4] = {108, 162, 90, 45};
    std::array<QSpinBox*, 4> angles{};
    for (int c = 0; c < 4; ++c) {
        auto* f = new QSpinBox;
        f->setRange(-360, 360);
        f->setValue(static_cast<int>(remembered(QStringLiteral("halftoneAngle%1").arg(c + 1), defaults[c])));
        form->addWidget(new QLabel(QObject::tr("Couche %1 :").arg(c + 1)), c, 0);
        form->addWidget(f, c, 1);
        angles[static_cast<size_t>(c)] = f;
        QObject::connect(f, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    }
    angles[3]->setEnabled(session->doc().color.format.mode == img::ColorMode::Cmyk); // quatrième couche : images CMJN seulement
    dlg.addRow(group);
    auto* reset = new QPushButton(QObject::tr("Par défaut"));
    QObject::connect(reset, &QPushButton::clicked, &dlg, [angles, defaults] {
        for (int c = 0; c < 4; ++c) angles[static_cast<size_t>(c)]->setValue(defaults[c]);
    });
    dlg.buttons()->insertWidget(2, reset);
    const auto r = runFilter(dlg, session, QObject::tr("Demi-teintes couleur"), [radius, angles] {
        const float rv = static_cast<float>(radius->value());
        std::array<float, 6> a{};
        for (size_t c = 0; c < 6; ++c) a[c] = static_cast<float>(angles[std::min<size_t>(c, 3)]->value()); // l'encre noire occupe les trois couches de son image
        return Fn([rv, a](img::FloatImage& px, int w, int h, int x0, int y0) { img::colorHalftone(px, w, h, rv, a.data(), x0, y0); }, kLayer,
                  img::perChannel([rv, a](Px& px, int w, int h, int x0, int y0, int first) { img::colorHalftone(px, w, h, rv, a.data() + first, x0, y0); }, true, img::ColorMode::Lab));
    });
    if (r) {
        remember(QStringLiteral("halftoneRadius"), radius->value());
        for (int c = 0; c < 4; ++c) remember(QStringLiteral("halftoneAngle%1").arg(c + 1), angles[static_cast<size_t>(c)]->value());
    }
    return r;
}

namespace {

// Courbe du Cisaillement : t de haut en bas, décalage horizontal (-1 à 1 demi-largeur) ; un clic ajoute un point,
// on le tire, un glisser hors du cadre le retire
class ShearCurve : public QWidget {
public:
    explicit ShearCurve(std::function<void()> changed) : changed_(std::move(changed))
    {
        setFixedSize(160, 160);
        reset();
    }
    void reset()
    {
        points = {{0, 0}, {1, 0}};
        update();
        changed_();
    }
    std::vector<std::array<float, 2>> points;

protected:
    QPointF toWidget(const std::array<float, 2>& p) const { return {(p[1] + 1) / 2 * (width() - 1), p[0] * (height() - 1)}; }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), palette().base());
        p.setPen(palette().mid().color());
        for (int i = 1; i < 4; ++i) {
            p.drawLine(QPointF(i * width() / 4.0, 0), QPointF(i * width() / 4.0, height()));
            p.drawLine(QPointF(0, i * height() / 4.0), QPointF(width(), i * height() / 4.0));
        }
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        p.setPen(QPen(palette().text().color(), 1.5));
        QPainterPath path;
        for (int i = 0; i <= height(); ++i) {
            const float t = static_cast<float>(i) / height();
            const QPointF q = toWidget({t, std::clamp(img::shearCurveAt(points, t), -1.0f, 1.0f)}); // la courbe du calcul
            i == 0 ? path.moveTo(q) : path.lineTo(q);
        }
        p.drawPath(path);
        for (const auto& pt : points) p.drawRect(QRectF(toWidget(pt) - QPointF(3, 3), QSizeF(6, 6)));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        const QPointF pos = e->position();
        drag_ = -1;
        for (size_t i = 0; i < points.size(); ++i)
            if (QLineF(toWidget(points[i]), pos).length() < 6) drag_ = static_cast<int>(i);
        if (drag_ < 0) {
            points.push_back(fromWidget(pos));
            drag_ = static_cast<int>(points.size()) - 1;
        }
        update();
        changed_();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (drag_ < 0) return;
        const QPointF pos = e->position();
        // Hors du cadre : le point (sauf les extrémités) est retiré
        if (!rect().adjusted(-20, -20, 20, 20).contains(pos.toPoint()) && points.size() > 2) {
            points.erase(points.begin() + drag_);
            drag_ = -1;
        } else {
            points[static_cast<size_t>(drag_)] = fromWidget(pos);
        }
        update();
        changed_();
    }
    void mouseReleaseEvent(QMouseEvent*) override { drag_ = -1; }

private:
    std::array<float, 2> fromWidget(QPointF pos) const
    {
        return {std::clamp(static_cast<float>(pos.y() / (height() - 1)), 0.0f, 1.0f),
                std::clamp(static_cast<float>(pos.x() / (width() - 1)) * 2 - 1, -1.0f, 1.0f)};
    }
    std::function<void()> changed_;
    int drag_ = -1;
};

} // namespace

std::optional<LastFilter> runShear(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Cisaillement"));
    auto* curve = new ShearCurve([&dlg] { dlg.changed(); });
    curve->setObjectName(QStringLiteral("curve"));
    dlg.addRow(curve);
    const Choice undefined = addChoice(dlg, QObject::tr("Zones non définies"), {QObject::tr("Boucler"), QObject::tr("Répéter les pixels de bord")},
                                       static_cast<int>(remembered(QStringLiteral("shearUndefined"), 0)));
    auto* reset = new QPushButton(QObject::tr("Par défaut"));
    QObject::connect(reset, &QPushButton::clicked, &dlg, [curve] { curve->reset(); });
    dlg.buttons()->insertWidget(2, reset);
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Cisaillement"), [curve, undefined, frame] {
        const auto pts = curve->points;
        const bool wrap = undefined.index() == 0;
        return Fn([pts, wrap, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::shear(px, w, h, frame.translated(-x0, -y0), pts, wrap); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) remember(QStringLiteral("shearUndefined"), undefined.index());
    return r;
}

std::optional<LastFilter> runZigZag(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Zigzag"));
    QDoubleSpinBox* amount = dlg.addSlider(QObject::tr("Quantité :"), -100, 100, remembered(QStringLiteral("zigzagAmount"), 10), 0);
    QDoubleSpinBox* ridges = dlg.addSlider(QObject::tr("Replis :"), 0, 20, remembered(QStringLiteral("zigzagRidges"), 5), 0);
    auto* style = new QComboBox;
    style->addItems({QObject::tr("Autour du centre"), QObject::tr("En partant du centre"), QObject::tr("Ondulations de surface")});
    style->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("zigzagStyle"), 2)));
    dlg.addRow(QObject::tr("Style :"), style);
    QObject::connect(style, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const img::Rect frame = frameOf(session);
    const auto r = runFilter(dlg, session, QObject::tr("Zigzag"), [amount, ridges, style, frame] {
        const float a = static_cast<float>(amount->value()), k = static_cast<float>(ridges->value());
        const auto st = static_cast<img::ZigZagStyle>(style->currentIndex());
        return Fn([a, k, st, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::zigzag(px, w, h, frame.translated(-x0, -y0), a, k, st); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("zigzagAmount"), amount->value());
        remember(QStringLiteral("zigzagRidges"), ridges->value());
        remember(QStringLiteral("zigzagStyle"), style->currentIndex());
    }
    return r;
}

std::optional<LastFilter> runSmartBlur(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou optimisé"));
    QDoubleSpinBox* radius = dlg.addSlider(QObject::tr("Rayon"), 0.1, 100, remembered(QStringLiteral("smartBlurRadius"), 3), 1);
    QDoubleSpinBox* threshold = dlg.addSlider(QObject::tr("Seuil"), 0.1, 100, remembered(QStringLiteral("smartBlurThreshold"), 25), 1);
    auto* quality = new QComboBox;
    quality->addItems({QObject::tr("Basse"), QObject::tr("Moyenne"), QObject::tr("Elevée")});
    quality->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("smartBlurQuality"), 2)));
    auto* mode = new QComboBox;
    mode->addItems({QObject::tr("Normal"), QObject::tr("Contour seul"), QObject::tr("Contour en incrustation")});
    mode->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("smartBlurMode"), 0)));
    dlg.addRow(QObject::tr("Qualité :"), quality);
    dlg.addRow(QObject::tr("Mode :"), mode);
    QObject::connect(quality, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const auto r = runFilter(dlg, session, QObject::tr("Flou optimisé"), [radius, threshold, quality, mode] {
        const float rv = static_cast<float>(radius->value()), t = static_cast<float>(threshold->value());
        const int q = quality->currentIndex();
        const auto m = static_cast<img::SmartBlurMode>(mode->currentIndex());
        return Fn([rv, t, q, m](img::FloatImage& px, int w, int h, int, int) { img::smartBlur(px, w, h, rv, t, q, m); }, kLayer,
                  {img::FilterSamples::Together, [rv, t, q, m](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                       img::smartBlur(px, black, c.format, w, h, rv, t, q, m);
                   }});
    });
    if (r) {
        remember(QStringLiteral("smartBlurRadius"), radius->value());
        remember(QStringLiteral("smartBlurThreshold"), threshold->value());
        remember(QStringLiteral("smartBlurQuality"), quality->currentIndex());
        remember(QStringLiteral("smartBlurMode"), mode->currentIndex());
    }
    return r;
}

std::optional<LastFilter> runFibers(QWidget* parent, Session* session, const QColor& foreground, const QColor& background)
{
    AdjustDialog dlg(parent, session, QObject::tr("Fibres"));
    QDoubleSpinBox* variance = dlg.addSlider(QObject::tr("Variance"), 1, 64, remembered(QStringLiteral("fibersVariance"), 16), 0);
    QDoubleSpinBox* strength = dlg.addSlider(QObject::tr("Intensité"), 1, 64, remembered(QStringLiteral("fibersStrength"), 4), 0);
    auto seed = std::make_shared<uint32_t>(filterSeed());
    auto* randomize = new QPushButton(QObject::tr("Randomiser"));
    QObject::connect(randomize, &QPushButton::clicked, &dlg, [&dlg, seed] {
        *seed = filterSeed();
        dlg.changed();
    });
    dlg.addRow(randomize);
    const std::array<float, 3> fg = rgbOf(foreground);
    const std::array<float, 3> bg = rgbOf(background);
    const auto r = runFilter(dlg, session, QObject::tr("Fibres"), [=] {
        const float v = static_cast<float>(variance->value()), st = static_cast<float>(strength->value());
        const uint32_t sd = *seed;
        return Fn([=](img::FloatImage& px, int w, int h, int, int) { img::fibers(px, w, h, v, st, sd, fg.data(), bg.data()); }, img::FilterReach::Canvas,
                  {img::FilterSamples::Rgb, [=](Px& px, Px&, const DocColor& c, int w, int h, int, int) {
                       img::fibers(px, w, h, v, st, sd, img::documentRgb(&c, fg).data(), img::documentRgb(&c, bg).data());
                   }, {}});
    });
    if (r) {
        remember(QStringLiteral("fibersVariance"), variance->value());
        remember(QStringLiteral("fibersStrength"), strength->value());
    }
    return r;
}

static std::optional<LastFilter> configureSmartSharpen(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Netteté optimisée"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Gain :"), 1, 500, remembered(QStringLiteral("smartSharpenAmount"), 100), 0, QStringLiteral("%"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 64, remembered(QStringLiteral("smartSharpenRadius"), 1), 1, QStringLiteral("px"));
    QDoubleSpinBox* noise = field(dlg, QObject::tr("Réduire le bruit :"), 0, 100, remembered(QStringLiteral("smartSharpenNoise"), 10), 0, QStringLiteral("%"));
    // Supprimer : seul le flou gaussien est fait
    auto* remove = new QComboBox;
    remove->addItems({QObject::tr("Flou gaussien"), QObject::tr("Flou de l'objectif"), QObject::tr("Flou directionnel")});
    remove->setEnabled(false);
    dlg.addRow(QObject::tr("Supprimer :"), remove);
    const auto r = runFilter(dlg, session, QObject::tr("Netteté optimisée"), [amount, radius, noise] {
        const float a = static_cast<float>(amount->value()), rv = static_cast<float>(radius->value()), n = static_cast<float>(noise->value());
        return Fn([a, rv, n](img::FloatImage& px, int w, int h, int, int) { img::smartSharpen(px, w, h, a, rv, n); }, kLayer, kChannels);
    }, layer, {amount, radius, noise});
    if (r) {
        remember(QStringLiteral("smartSharpenAmount"), amount->value());
        remember(QStringLiteral("smartSharpenRadius"), radius->value());
        remember(QStringLiteral("smartSharpenNoise"), noise->value());
    }
    return r;
}

std::optional<LastFilter> runSmartSharpen(QWidget* parent, Session* session)
{
    return configureSmartSharpen(parent, session, nullptr);
}

std::optional<LastFilter> runTiles(QWidget* parent, Session* session, const QColor& foreground, const QColor& background)
{
    AdjustDialog dlg(parent, session, QObject::tr("Carrelage"));
    auto* count = new QSpinBox;
    count->setRange(1, 99);
    count->setValue(static_cast<int>(remembered(QStringLiteral("tilesCount"), 10)));
    auto* offset = new QSpinBox;
    offset->setRange(1, 99);
    offset->setValue(static_cast<int>(remembered(QStringLiteral("tilesOffset"), 10)));
    offset->setSuffix(QStringLiteral(" %"));
    dlg.addRow(QObject::tr("Nombre de carreaux :"), count);
    dlg.addRow(QObject::tr("Décalage maximal :"), offset);
    QObject::connect(count, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    QObject::connect(offset, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    const Choice fill = addChoice(dlg, QObject::tr("Remplir la zone vide avec :"),
                                  {QObject::tr("Couleur d'arrière-plan"), QObject::tr("Couleur de premier plan"), QObject::tr("Image inversée"),
                                   QObject::tr("Image d'origine")},
                                  static_cast<int>(remembered(QStringLiteral("tilesFill"), 0)));
    const uint32_t seed = filterSeed();
    const std::array<float, 3> fg = rgbOf(foreground);
    const std::array<float, 3> bg = rgbOf(background);
    const auto r = runFilter(dlg, session, QObject::tr("Carrelage"), [=] {
        const int c = count->value();
        const float o = static_cast<float>(offset->value());
        const auto f = static_cast<img::TileFill>(fill.index());
        return Fn([=](img::FloatImage& px, int w, int h, int, int) { img::tiles(px, w, h, c, o, f, fg.data(), bg.data(), seed); }, img::FilterReach::Canvas,
                  {img::FilterSamples::Together, [=](Px& px, Px& black, const DocColor& color, int w, int h, int, int) {
                       const std::array<float, 4> a = img::filterColor(color, fg), b = img::filterColor(color, bg);
                       const float ka[3] = {a[3], a[3], a[3]}, kb[3] = {b[3], b[3], b[3]};
                       img::tiles(px, w, h, c, o, f, a.data(), b.data(), seed);
                       if (!black.empty()) img::tiles(black, w, h, c, o, f, ka, kb, seed);
                   }, {}});
    });
    if (r) {
        remember(QStringLiteral("tilesCount"), count->value());
        remember(QStringLiteral("tilesOffset"), offset->value());
        remember(QStringLiteral("tilesFill"), fill.index());
    }
    return r;
}

// ---------------------------------------------------------------- modules externes WebAssembly

namespace {
// Couches de la cible (Filter Factory), fixées par makePluginFilter pendant son appel : le calcul se fait dans le même
// fil, et « Dernier filtre » sur un autre calque prend ainsi celles du nouveau
thread_local int tlsPlanes = 4;
} // namespace

FilterFn pluginFilterFn(std::shared_ptr<img::plugin::Plugin> plugin, img::json::Value params, QSize canvas,
                        std::shared_ptr<std::optional<img::plugin::Error>> error)
{
    const auto run = [plugin, params = std::move(params), canvas, error](std::vector<float>& px, img::PixelFormat format, int w, int h, int x0, int y0) {
        img::plugin::Error e;
        if (plugin->apply(px, w, h, x0, y0, canvas.width(), canvas.height(), params, &e, nullptr, nullptr, tlsPlanes, format)) {
            if (error) error->reset();
        } else if (error) {
            *error = e;
        }
    };
    FilterFn f([run](img::FloatImage& px, int w, int h, int x0, int y0) { run(px, {}, w, h, x0, y0); });
    if (plugin->filterFactory()) return f; // ses formules comptent en 256 niveaux
    if (!plugin->manifest().layerCopy) {
        f.exact.samples = img::FilterSamples::Together; // les couches du document, comme PhotoCraft
        f.exact.native = run;
        return f;
    }
    // Extension d'Imagine (copie du calque) : toujours du RVB, codé en sRVB même en 32 bits
    f.exact.samples = img::FilterSamples::Rgb;
    f.exact.native = [run](std::vector<float>& px, img::PixelFormat format, int w, int h, int x0, int y0) {
        const bool linear = img::linearLight(format);
        const auto each = [&](float (*curve)(float)) {
            for (size_t i = 0; linear && i < px.size(); i += 4)
                for (size_t c = 0; c < 3; ++c) px[i + c] = curve(px[i + c]);
        };
        const std::vector<float> before = linear ? px : std::vector<float>();
        each(img::linearToSrgb);
        const std::vector<float> coded = linear ? px : std::vector<float>();
        run(px, format, w, h, x0, y0);
        const std::vector<float> out = linear ? px : std::vector<float>();
        each(img::srgbToLinear);
        for (size_t i = 0; i < before.size(); ++i) // un pixel laissé tel quel garde sa valeur, sans l'aller-retour
            if (out[i] == coded[i]) px[i] = before[i];
    };
    return f;
}

Session::Filter makePluginFilter(Session* session, FilterFn fn, std::shared_ptr<std::optional<img::plugin::Error>> error, bool layerCopy, int overlap)
{
    const bool keepAlpha = session->filterKeepsAlpha();
    const int planes = session->filterPlanes();
    return [keepAlpha, planes, fn = std::move(fn), error, layerCopy, overlap](img::Plane& plane, const img::Rect& whole, const img::Mask& sel) {
        img::Rect doc = whole;
        if (overlap >= 0 && !sel.empty()) {
            // Seule la sélection change : elle et le contexte que le module déclare suffisent
            const img::Rect b = sel.bounds();
            const int x0 = std::max(whole.x, b.x - overlap), y0 = std::max(whole.y, b.y - overlap);
            doc = {x0, y0, std::min(whole.right(), b.right() + overlap) - x0, std::min(whole.bottom(), b.bottom() + overlap) - y0};
            if (doc.w <= 0 || doc.h <= 0) return img::Rect{};
        }
        const auto before = plane.pixels; // tuiles partagées : sans copie des pixels
        tlsPlanes = planes;
        const img::Rect changed = planes == 1 && fn.exact.native ? img::applyCoverageFilter(plane, doc, sel, fn.exact.native)
                                                                  : img::applyFilter(plane, doc, sel, keepAlpha, fn.fn, layerCopy, fn.reach, fn.exact);
        tlsPlanes = 4;
        if (error && error->has_value()) {
            plane.pixels = before;
            return img::Rect{};
        }
        return changed;
    };
}

QString pluginMenuName(const img::plugin::Plugin& plugin)
{
    QString name = QString::fromStdString(plugin.manifest().name);
    if (!plugin.manifest().params.empty() && !name.endsWith(QStringLiteral("…")) && !name.endsWith(QStringLiteral("...")))
        name += QStringLiteral("…");
    return name;
}

img::json::Value pluginRememberedParams(const img::plugin::Plugin& plugin)
{
    const QString key = QStringLiteral("plugins/params/") + QString::fromStdString(plugin.id());
    const QByteArray text = QSettings().value(key).toString().toUtf8();
    auto v = img::json::parse(std::string_view(text.constData(), static_cast<size_t>(text.size())));
    // Des valeurs qui ne conviennent plus (module mis à jour) : celles par défaut
    if (!v || !plugin.manifest().resolve(*v, nullptr)) return img::json::Value::object();
    return *v;
}

std::optional<LastFilter> runPluginFilter(QWidget* parent, Session* session, std::shared_ptr<img::plugin::Plugin> plugin)
{
    const img::plugin::Manifest& m = plugin->manifest();
    QString title = pluginMenuName(*plugin);
    if (title.endsWith(QStringLiteral("…"))) title.chop(1);
    AdjustDialog dlg(parent, session, title);
    const img::json::Value start = *m.resolve(pluginRememberedParams(*plugin), nullptr);
    // Une commande par paramètre, dans l'ordre du manifeste
    std::vector<std::function<void(img::json::Value&)>> readers;
    for (const img::plugin::ParamSpec& p : m.params) {
        const img::json::Value* v = start.find(p.name);
        // Le libellé du filtre (Filter Factory, vide pour le second curseur d'une table), sinon tiré du nom
        const auto label = [&p](const std::string& name) {
            if (p.label) return p.label->empty() ? QString() : QString::fromStdString(*p.label) + QStringLiteral(" :");
            QString l = QString::fromStdString(name);
            l.replace(QLatin1Char('_'), QLatin1Char(' '));
            if (!l.isEmpty()) l[0] = l[0].toUpper();
            return l + QStringLiteral(" :");
        };
        switch (p.type) {
        case img::plugin::ParamSpec::Type::Number:
        case img::plugin::ParamSpec::Type::Int: {
            const bool integer = p.type == img::plugin::ParamSpec::Type::Int;
            const int decimals = integer ? 0 : (p.max - p.min <= 10 ? 2 : 1);
            QDoubleSpinBox* f = dlg.addSlider(label(p.name), p.min, p.max, v ? v->toNumber() : p.def, decimals);
            f->setObjectName(QStringLiteral("plugin_") + QString::fromStdString(p.name));
            if (p.pixels) f->setSuffix(QStringLiteral(" ") + QObject::tr("pixels"));
            readers.push_back([f, name = p.name, integer](img::json::Value& out) { out.set(name, integer ? std::round(f->value()) : f->value()); });
            break;
        }
        case img::plugin::ParamSpec::Type::Bool: {
            auto* c = new QCheckBox(label(p.name).chopped(2));
            c->setObjectName(QStringLiteral("plugin_") + QString::fromStdString(p.name));
            c->setChecked(v && v->toBool());
            QObject::connect(c, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
            dlg.addRow(c);
            readers.push_back([c, name = p.name](img::json::Value& out) { out.set(name, c->isChecked()); });
            break;
        }
        case img::plugin::ParamSpec::Type::Choice: {
            auto* c = new QComboBox;
            c->setObjectName(QStringLiteral("plugin_") + QString::fromStdString(p.name));
            for (const std::string& o : p.options) c->addItem(QString::fromStdString(o));
            if (v) c->setCurrentText(QString::fromStdString(v->toString()));
            QObject::connect(c, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
            dlg.addRow(label(p.name), c);
            readers.push_back([c, name = p.name](img::json::Value& out) { out.set(name, c->currentText().toStdString()); });
            break;
        }
        }
    }
    if (!m.description.empty()) {
        auto* about = new QLabel(QString::fromStdString(m.description));
        about->setWordWrap(true);
        about->setEnabled(false);
        dlg.addRow(about);
    }
    const auto current = [&readers] {
        img::json::Value out = img::json::Value::object();
        for (const auto& r : readers) r(out);
        return out;
    };
    // L'aperçu et ses commandes : zoom, taille réelle, ajuster, séparateur avant/après
    auto* left = new QWidget;
    auto* column = new QVBoxLayout(left);
    column->setContentsMargins(0, 0, 6, 0);
    auto* view = new PluginPreview(session, plugin);
    column->addWidget(view, 1);
    auto* bar = new QHBoxLayout;
    const auto button = [&](const char* icon, const QString& tip, std::function<void()> act) {
        auto* b = new QToolButton;
        b->setIcon(icons::get(QString::fromLatin1(icon)));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        QObject::connect(b, &QToolButton::clicked, view, act);
        bar->addWidget(b);
    };
    const auto middle = [view] { return QPointF(view->width() / 2.0, view->height() / 2.0); };
    button("zoom-out", QObject::tr("Zoom arrière"), [=] { view->zoomAt(middle(), 0.8); });
    auto* percent = new QLabel;
    percent->setObjectName(QStringLiteral("pluginZoom"));
    percent->setAlignment(Qt::AlignCenter);
    percent->setMinimumWidth(percent->fontMetrics().horizontalAdvance(QStringLiteral("3200,0 %")));
    bar->addWidget(percent);
    button("zoom-in", QObject::tr("Zoom avant"), [=] { view->zoomAt(middle(), 1.25); });
    const auto showZoom = [=] { percent->setText(QLocale().toString(view->zoom() * 100, 'f', view->zoom() < 0.1 ? 1 : 0) + QStringLiteral(" %")); };
    QObject::connect(view, &PluginPreview::zoomChanged, percent, showZoom);
    for (const bool actual : {false, true}) {
        auto* b = new QPushButton(actual ? QStringLiteral("100 %") : QObject::tr("Ajuster"));
        b->setObjectName(actual ? QStringLiteral("pluginActual") : QStringLiteral("pluginFit"));
        b->setAutoDefault(false);
        QObject::connect(b, &QPushButton::clicked, view, [=] { actual ? view->zoomTo(1) : view->fit(); });
        bar->addWidget(b);
    }
    bar->addStretch(1);
    auto* compare = new QCheckBox(QObject::tr("Avant/après"));
    compare->setObjectName(QStringLiteral("pluginCompare"));
    compare->setToolTip(QObject::tr("Tirer la ligne verticale pour comparer ; double-clic : au milieu"));
    compare->setChecked(QSettings().value(QStringLiteral("plugins/compare"), true).toBool());
    view->setCompared(compare->isChecked());
    QObject::connect(compare, &QCheckBox::toggled, view, [view](bool on) {
        view->setCompared(on);
        QSettings().setValue(QStringLiteral("plugins/compare"), on);
    });
    bar->addWidget(compare);
    column->addLayout(bar);
    dlg.setOwnPreview(left, [view, &current](bool shown) {
        view->setEffectShown(shown);
        view->setParams(current());
    });
    const QSize room = parent && parent->screen() ? parent->screen()->availableSize() : QSize(1280, 800);
    dlg.resize(std::min(1180, room.width() * 9 / 10), std::max(dlg.sizeHint().height(), std::min(760, room.height() * 85 / 100)));

    const QSize canvas(session->doc().width(), session->doc().height());
    auto error = std::make_shared<std::optional<img::plugin::Error>>();
    const QString name = pluginMenuName(*plugin);
    if (!dlg.run(name)) return std::nullopt;
    const img::json::Value params = current();
    QSettings().setValue(QStringLiteral("plugins/params/") + QString::fromStdString(plugin->id()), QString::fromStdString(params.dump()));
    LastFilter done{name, pluginFilterFn(plugin, params, canvas, error), error, m.layerCopy, m.overlap};
    QApplication::setOverrideCursor(Qt::WaitCursor);
    session->applyFilterNow(makePluginFilter(session, done.fn, error, m.layerCopy, m.overlap), name, m.layerCopy);
    QApplication::restoreOverrideCursor();
    return done;
}

void runFilterLayer(QWidget* parent, Session* session, img::FilterLayer::Kind kind, const QString& name, int index)
{
    using enum img::FilterLayer::Kind;
    const img::Document before = session->doc();
    const bool creating = index < 0;
    if (!creating && (index >= before.layerCount() || !before.layer(index).filterLayer)) return;
    img::FilterLayer filter = creating ? img::FilterLayer{kind} : *before.layer(index).filterLayer;
    if (creating && kind == AddNoise) filter.seed = QRandomGenerator::global()->generate();
    img::Document trial = before;
    if (creating) {
        index = trial.addLayer(name.toStdString(), std::make_shared<const img::FilterLayer>(filter));
        trial.layer(index).mask = trial.hasSelection() ? img::maskFromSelection(trial.selection(), true) : img::LayerMask(255);
        trial.clearSelection();
    }
    FilterLayerEdit edit{session, before, trial, index, filter, creating};
    switch (filter.kind) {
    case GaussianBlur: configureGaussianBlur(parent, session, &edit); break;
    case BoxBlur: configureBoxBlur(parent, session, &edit); break;
    case SurfaceBlur: configureSurfaceBlur(parent, session, &edit); break;
    case UnsharpMask: configureUnsharpMask(parent, session, &edit); break;
    case AddNoise: configureAddNoise(parent, session, &edit); break;
    case Median: configureMedian(parent, session, &edit); break;
    case DustAndScratches: configureDustAndScratches(parent, session, &edit); break;
    case HighPass: configureHighPass(parent, session, &edit); break;
    case Minimum:
    case Maximum: configureMinMax(parent, session, filter.kind == Maximum, &edit); break;
    case Mosaic: configureMosaic(parent, session, &edit); break;
    case Emboss: configureEmboss(parent, session, &edit); break;
    case MotionBlur: configureMotionBlur(parent, session, &edit); break;
    case SmartSharpen: configureSmartSharpen(parent, session, &edit); break;
    default: edit.accepted = creating; break;
    }
    if (!edit.accepted || !edit.filter.valid() || (!creating && filter == edit.filter)) return;
    const QString label = creating ? QObject::tr("Nouveau calque de filtre « %1 »") : QObject::tr("Modifier le calque de filtre « %1 »");
    session->commitFilterLayer(std::move(trial), creating, label.arg(name));
}

#include "filterdialogs.h"

#include "actionspanel.h"
#include "adjustdialogs.h"
#include "angledial.h"
#include "canvaswidget.h"
#include "channeldialogs.h"
#include "imagepick.h"
#include "icons.h"
#include "pluginpreview.h"
#include "scaledslider.h"
#include "shapepicker.h"

#include "core/channels.h"
#include "core/depthlink.h"
#include "core/displacelink.h"
#include "core/dynamicmask.h"
#include "core/fileformat.h"
#include "core/frequency.h"
#include "core/geometry.h"
#include "core/smartobject.h"
#include "core/layermask.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "startfolder.h"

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
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QFile>
#include <QFileDialog>
#include <QtEndian>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QRandomGenerator>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QSignalBlocker>
#include <QTabBar>
#include <QSlider>
#include <QStandardItemModel>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <memory>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>

namespace {

// Réglages retenus d'une ouverture à l'autre (groupe « filter »), comme Photoshop
double remembered(const QString& key, double fallback)
{
    const QVariant v = QSettings().value(QStringLiteral("filter/") + key, fallback);
    // Relu du disque, un booléen est le texte « true », que toDouble() prendrait pour 0
    if (v.toString() == QLatin1String("true")) return 1;
    return v.toDouble();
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
// paramètres. L'aperçu d'un calque recompose la pile dans un autre fil. Pendant un geste, si rien n'est au-dessus de lui, le
// filtre est calculé seul sur l'image des calques du dessous ; sinon une copie réduite de la pile est recomposée. À OK,
// l'image déjà composée reste montrée.
struct FilterLayerEdit {
    Session* session;
    const img::Document& before;
    img::Document& trial;
    int index;
    img::FilterLayer filter;
    bool creating;
    bool accepted = false;
    struct Shown { // la dernière image complète, et le filtre qu'elle montre
        img::FilterLayer filter;
        std::shared_ptr<const img::TileBuffer> pixels;
        std::vector<img::Rect> covered;
    };
    std::shared_ptr<std::optional<Shown>> shown = std::make_shared<std::optional<Shown>>();
    QPointer<CanvasWidget> view = nullptr; // la vue qui montre l'aperçu
    std::function<void()> loaded = {};    // les champs montrent le réglage : à compléter avec ce qui n'est pas un nombre
    std::function<void()> settled = {};   // de même après leur lecture

    // L'image sous le calque et ce qui la montre filtrée ; partial : le calque ne fait que filtrer, sous son masque
    LiveTarget target(CanvasWidget* canvas) const
    {
        const img::Layer& l = trial.layer(index);
        LiveTarget t;
        img::Document below = trial;
        below.layer(index).visible = false;
        t.base = [below] {
            img::Plane out;
            // En 32 bits, le filtre travaille en lumière linéaire
            if (below.color.format.sample == img::SampleType::F32) out.pixels.setColor(std::make_shared<const img::DocumentColor>(below.color));
            const img::Rect all = below.bounds();
            std::vector<uint8_t> px(static_cast<size_t>(all.w) * static_cast<size_t>(all.h) * 4);
            const std::ptrdiff_t stride = static_cast<std::ptrdiff_t>(all.w) * 4;
            // Une bande par rangée de tuiles, comme la vue
            img::parallelFor(static_cast<size_t>((all.h + img::kTile - 1) / img::kTile), [&](size_t i) {
                const int y = static_cast<int>(i) * img::kTile;
                img::compositeView(below, {0, y, all.w, std::min(img::kTile, all.h - y)}, &px[static_cast<size_t>(y) * static_cast<size_t>(stride)], stride);
            });
            out.pixels.writeRect(all, px.data(), stride);
            return out;
        };
        bool top = trial.parentOf(index) < 0;
        for (int i = 0; i < trial.layerCount(); ++i) top = top && !trial.layer(i).artboard && (i <= index || !trial.shown(i));
        t.partial = top && l.visible && l.opacity == 255 && l.fillOpacity == 255 && l.blend == img::BlendMode::Normal && !l.vmask && l.advanced.isDefault();
        if (t.partial && l.mask && l.mask->shown() && !img::maskRevealsAll(*l.mask)) {
            t.mask = img::selectionFromMask(img::mergedMask(*l.mask, trial.bounds()), trial.width(), trial.height());
            t.partial = !t.mask.empty();
        }
        t.show = [canvas = QPointer(canvas)](const img::Plane& made, const img::Rect&) {
            if (canvas) canvas->showReady(std::make_shared<img::TileBuffer>(made.pixels), {canvas->session()->doc().bounds()}, true);
        };
        return t;
    }

    // Le document recomposé, tuile par tuile comme le ferait la vue
    std::function<std::function<void()>(const std::vector<img::Rect>&)> whole(CanvasWidget* canvas) const
    {
        return [doc = trial, session = QPointer(session), canvas = QPointer(canvas), filter = filter, shown = shown](const std::vector<img::Rect>& seen) -> std::function<void()> {
            const auto pixels = img::composeTiles(doc, seen);
            return [=] {
                if (!session || !canvas) return;
                session->previewDocument(doc);
                canvas->showReady(pixels, seen, false);
                *shown = {filter, pixels, seen};
            };
        };
    }

    // Les copies réduites du document, une par réduction demandée, faites et lues dans le fil de calcul
    struct Copies {
        std::mutex mutex;
        std::map<int, std::optional<img::Document>> all;
    };
    // Une zone de l'image réduite, la pile entière recomposée avec ce réglage
    std::function<LiveFilter::Picture(int)> picture(std::shared_ptr<Copies> copies) const
    {
        return [copies = std::move(copies), doc = trial, index = index, filter = filter](int level) -> LiveFilter::Picture {
            img::Document small = doc;
            if (level > 0) {
                const std::lock_guard lock(copies->mutex);
                auto& kept = copies->all[level];
                if (!kept) kept = img::reducedForPreview(doc, level);
                small = *kept;
                small.layer(index).filterLayer = std::make_shared<const img::FilterLayer>(filter.reduced(1.0 / (1 << level)));
            }
            return [small = std::move(small)](const img::Rect& area, uint8_t* out, std::ptrdiff_t stride) {
                std::vector<img::Rect> tiles;
                for (int y = area.y / img::kTile * img::kTile; y < area.bottom(); y += img::kTile)
                    for (int x = area.x / img::kTile * img::kTile; x < area.right(); x += img::kTile) tiles.push_back(img::Rect{x, y, img::kTile, img::kTile}.intersected(area));
                img::parallelFor(tiles.size(), [&](size_t i) {
                    const img::Rect& r = tiles[i];
                    img::compositeView(small, r, out + (r.y - area.y) * stride + static_cast<std::ptrdiff_t>(r.x - area.x) * 4, stride);
                });
            };
        };
    }

    // L'image entière, grossière : seules les zones vues sont recomposées par-dessus, le reste ne se voit qu'en déplaçant la vue
    // pendant le geste. Sous Lumière, composer tout le document à sa taille prendrait des secondes
    std::function<img::Plane()> coarse(std::shared_ptr<Copies> copies) const
    {
        return [picture = picture(std::move(copies)), all = trial.bounds()] {
            constexpr int kSide = 1024;
            int level = 0;
            while (std::max(all.w, all.h) >> level > kSide) ++level;
            const auto up = [level](int v) { return (v + (1 << level) - 1) >> level; };
            const img::Rect small{0, 0, up(all.w), up(all.h)};
            const size_t from = static_cast<size_t>(small.w) * 4, to = static_cast<size_t>(all.w) * 4;
            std::vector<uint8_t> px(from * static_cast<size_t>(small.h)), wide(to * static_cast<size_t>(all.h));
            picture(level)(small, px.data(), static_cast<std::ptrdiff_t>(from));
            img::parallelRows(all.h, static_cast<size_t>(all.w) * static_cast<size_t>(all.h), [&](int y) {
                const uint8_t* in = &px[static_cast<size_t>(y >> level) * from];
                uint8_t* out = &wide[static_cast<size_t>(y) * to];
                for (int x = 0; x < all.w; ++x) std::copy_n(in + static_cast<size_t>(x >> level) * 4, 4, out + static_cast<size_t>(x) * 4);
            });
            img::Plane plane;
            plane.pixels.writeRect(all, wide.data(), static_cast<std::ptrdiff_t>(to));
            return plane;
        };
    }

    // Après OK, le document vient de changer : l'image calculée pour l'aperçu est la sienne, la vue n'a pas à la refaire
    void keepShown() const
    {
        if (view && *shown && (*shown)->filter == filter) view->showReady((*shown)->pixels, (*shown)->covered, false);
    }

    void run(AdjustDialog& dlg, const std::function<FilterFn()>& fn, const std::vector<QWidget*>& controls)
    {
        if (!creating) {
            size_t i = 0;
            for (QWidget* w : controls) {
                if (auto* swatch = dynamic_cast<ColorSwatch*>(w)) { // une couleur prend trois réglages
                    std::array<float, 3> c{};
                    for (float& x : c) x = filter.setting(i++);
                    swatch->setColor(QColor::fromRgbF(c[0], c[1], c[2]));
                    continue;
                }
                const float v = filter.setting(i++);
                if (auto* field = qobject_cast<QDoubleSpinBox*>(w)) field->setValue(v);
                else if (auto* whole = qobject_cast<QSpinBox*>(w)) ActionsPanel::setRecorded(whole, static_cast<int>(v));
                else if (auto* combo = qobject_cast<QComboBox*>(w)) combo->setCurrentIndex(combo->property(kRankWithoutSeparators).toBool() ? combo->findData(static_cast<int>(v)) : static_cast<int>(v));
                else if (auto* button = qobject_cast<QAbstractButton*>(w)) button->setChecked(v != 0);
                else if (qobject_cast<QGroupBox*>(w)) // un choix : le rang du bouton coché
                    if (const auto buttons = w->findChildren<QRadioButton*>(); v >= 0 && v < static_cast<float>(buttons.size())) buttons[static_cast<int>(v)]->setChecked(true);
            }
            if (loaded) loaded();
        }
        const auto read = [&] {
            size_t i = 0;
            for (QWidget* w : controls) {
                if (auto* swatch = dynamic_cast<ColorSwatch*>(w)) {
                    for (const float x : rgbOf(swatch->color())) filter.setting(i++) = x;
                    continue;
                }
                float& v = filter.setting(i++);
                if (auto* field = qobject_cast<QDoubleSpinBox*>(w)) v = static_cast<float>(field->value());
                else if (auto* whole = qobject_cast<QSpinBox*>(w)) v = static_cast<float>(whole->value());
                else if (auto* combo = qobject_cast<QComboBox*>(w)) v = static_cast<float>(combo->property(kRankWithoutSeparators).toBool() ? combo->currentData().toInt() : combo->currentIndex());
                else if (auto* button = qobject_cast<QAbstractButton*>(w)) v = button->isChecked() ? 1.f : 0.f;
                else if (qobject_cast<QGroupBox*>(w)) {
                    const auto buttons = w->findChildren<QRadioButton*>();
                    for (int k = 0; k < buttons.size(); ++k)
                        if (buttons[k]->isChecked()) v = static_cast<float>(k);
                }
            }
            if (settled) settled();
            trial.layer(index).filterLayer = std::make_shared<const img::FilterLayer>(filter);
        };
        auto* const canvas = qobject_cast<CanvasWidget*>(imagepick::view());
        bool targeted = false;
        std::shared_ptr<Copies> copies; // si le filtre seul ne suffit pas à montrer son effet
        dlg.setOwnPreview(nullptr, [&](bool shown) {
            LivePreview& live = dlg.live();
            if (!shown) {
                live.stop();
                session->previewDocument(before);
                return;
            }
            read();
            if (canvas && canvas->session() == session && canvas->composesPlainly()) {
                if (!std::exchange(targeted, true)) {
                    LiveTarget t = target(canvas);
                    if (!t.partial) {
                        copies = std::make_shared<Copies>();
                        t.partial = true;
                        t.mask = {};
                        t.base = coarse(copies);
                    }
                    live.setTarget(std::move(t));
                    view = canvas;
                }
                LiveFilter filter;
                filter.whole = whole(canvas);
                if (copies) filter.picture = picture(copies);
                const FilterFn made = fn();
                if (made.partial) filter.partial = [make = made.partial](double scale) { return makeFilter(false, make(scale)); };
                filter.smallest = made.smallest;
                filter.overlap = copies && trial.spatialHold() ? -1 : made.overlap; // sous Lumière, un point dépend de toute l'image
                if (live.request(std::move(filter))) return;
            }
            session->previewDocument(trial);
        });
        dlg.showPane([this] { return before; });
        dlg.setFinishesPreview();
        accepted = dlg.run(QString());
        if (accepted) read(); // même si l'aperçu est décoché ou si le dernier changement est en attente
        session->previewDocument(before);
    }
};

// Un filtre dont les longueurs suivent la réduction : make(scale) le construit pour une image réduite de scale. overlap :
// pixels lus autour d'un point (-1 : l'image entière) ; smallest : voir LiveFilter
Fn scalable(std::function<Fn(double scale)> make, int overlap, double smallest = 0)
{
    return make(1).withPartial(overlap, make, smallest);
}
// Pixels lus par un flou gaussien d'écart type sigma
int gaussianReach(double sigma) { return static_cast<int>(std::ceil(3 * sigma)) + 8; }
constexpr double kFullSizeOnly = 4; // smallest d'un filtre qui n'a de sens qu'en pleine résolution
// Le cadre d'une déformation dans l'image réduite
img::Rect scaledRect(const img::Rect& r, double scale)
{
    const auto at = [scale](int v) { return static_cast<int>(std::lround(v * scale)); };
    return {at(r.x), at(r.y), at(r.right()) - at(r.x), at(r.bottom()) - at(r.y)};
}
// Un rayon en pixels entiers dans l'image réduite, au moins 1
int scaledRadius(int radius, double scale) { return std::max(1, static_cast<int>(std::lround(radius * scale))); }

// Ouvre la boîte (aperçu par fn()) ; à OK, rend le filtre appliqué
std::optional<LastFilter> runFilter(AdjustDialog& dlg, Session* session, const QString& name, const std::function<Fn()>& fn,
                                    FilterLayerEdit* layer = nullptr, const std::vector<QWidget*>& controls = {})
{
    dlg.keepSteps();
    if (layer) {
        layer->run(dlg, fn, controls);
        return std::nullopt;
    }
    dlg.setFilter([session, fn] { return makeFilter(session, fn()); });
    dlg.setLiveFilter([session, fn] { return liveFilter(session, fn()); });
    dlg.showPane();
    if (!dlg.run(name)) return std::nullopt;
    return LastFilter{name, fn()};
}

// Alt + Réinitialiser rend les valeurs que la boîte montrait à son ouverture (PhotoCraft #30274) : celles du dernier OK, ou
// celles d'un filtre dynamique ou d'une action, qui n'arrivent qu'après l'affichage. À appeler une fois les champs créés
void resetsToOpening(AdjustDialog& dlg)
{
    auto opening = std::make_shared<std::vector<std::string>>();
    QTimer::singleShot(0, &dlg, [&dlg, opening] {
        QTimer::singleShot(0, &dlg, [&dlg, opening] {
            std::vector<std::string> details;
            ActionsPanel::captureDialog(&dlg, *opening, details);
            dlg.setProperty("openingRead", true); // attendu par les essais
        });
    });
    dlg.setReset([&dlg, opening] {
        const bool preview = dlg.previewBox()->isChecked(); // pas un réglage du filtre
        const QVariant recorded = dlg.property("recordedValues");
        ActionsPanel::applyDialog(&dlg, *opening);
        dlg.setProperty("recordedValues", recorded);
        dlg.previewBox()->setChecked(preview);
    });
}

// Alt + Réinitialiser rend les valeurs d'usine, non les dernières (PhotoCraft reset_values) : un nombre, le rang d'une liste, ou 1
// pour le bouton à cocher. more remet ce qui n'est pas un champ
void resetsToFactory(AdjustDialog& dlg, std::vector<std::pair<QWidget*, double>> factory, std::function<void()> more = {})
{
    for (const auto& [w, v] : factory) setHomeValue(w, v); // le double-clic d'un curseur aussi (PhotoCraft #3099)
    dlg.setReset([factory = std::move(factory), more = std::move(more)] {
        for (const auto& [w, v] : factory) {
            if (auto* number = qobject_cast<QDoubleSpinBox*>(w)) number->setValue(v);
            else if (auto* whole = qobject_cast<QSpinBox*>(w)) whole->setValue(static_cast<int>(v));
            else if (auto* list = qobject_cast<QComboBox*>(w)) list->setCurrentIndex(static_cast<int>(v));
            else if (auto* button = qobject_cast<QAbstractButton*>(w)) button->setChecked(v != 0);
        }
        if (more) more();
    });
}

QDoubleSpinBox* field(AdjustDialog& dlg, const QString& label, double min, double max, double value, int decimals, const QString& unit, std::optional<TrackScale> track = {})
{
    QDoubleSpinBox* f = dlg.addSlider(label, min, max, value, decimals, AdjustDialog::Readout::Standard, track);
    f->setSuffix(QStringLiteral(" ") + unit);
    return f;
}

QDoubleSpinBox* angleField(AdjustDialog& dlg, double min, double max, double value, const QString& unit = QStringLiteral("°"))
{
    QDoubleSpinBox* f = dlg.addAngle(QObject::tr("Angle :"), min, max, value);
    f->setSuffix(unit == QStringLiteral("°") ? unit : QStringLiteral(" ") + unit);
    return f;
}

} // namespace

namespace {
std::optional<uint32_t> seedOverride, seedLast;

// Randomiser remplace le motif même quand la boîte s’est ouverte sur une graine enregistrée.
uint32_t randomizeSeed(uint32_t previous)
{
    do {
        seedLast = QRandomGenerator::global()->generate();
    } while (*seedLast == previous);
    return *seedLast;
}

}

uint32_t filterSeed()
{
    const uint32_t seed = seedOverride ? *seedOverride : QRandomGenerator::global()->generate();
    seedLast = seed;
    return seed;
}

uint32_t imposedFilterSeed()
{
    if (!seedOverride) return 0;
    seedLast = seedOverride;
    return *seedOverride;
}

// La graine du dernier passage de ce filtre, sinon une neuve
static uint32_t rememberedSeed(const QString& key)
{
    const QVariant last = QSettings().value(QStringLiteral("filter/") + key);
    bool ok = false;
    const uint32_t seed = last.toUInt(&ok);
    if (seedOverride || !ok) return filterSeed();
    seedLast = seed;
    return seed;
}

std::optional<uint32_t> setFilterSeedOverride(std::optional<uint32_t> seed) { return std::exchange(seedOverride, seed); }
std::optional<uint32_t> lastFilterSeed() { return seedLast; }
void clearFilterSeed() { seedLast.reset(); }

Session::Filter makeFilter(bool keepAlpha, FilterFn fn)
{
    if (keepAlpha && fn.locked) return makeFilter(keepAlpha, FilterFn(*fn.locked));
    if (fn.whole) {
        fn.whole = false;
        return [apply = makeFilter(keepAlpha, std::move(fn))](img::Plane& plane, const img::FilterArea& doc, const img::Mask& sel) { return apply(plane, doc, sel.hardened()); };
    }
    return [keepAlpha, fn = std::move(fn)](img::Plane& plane, const img::FilterArea& doc, const img::Mask& sel) {
        if (fn.atBounds) {
            const auto render = fn.atBounds(doc, sel);
            return img::applyFilter(plane, doc, sel, keepAlpha, render, false, fn.reach, fn.exactAtBounds ? fn.exactAtBounds(doc, sel) : fn.exact);
        }
        return img::applyFilter(plane, doc, sel, keepAlpha, fn.fn, false, fn.reach, fn.exact);
    };
}

Session::Filter onWholeLayer(const Session* session, Session::Filter filter)
{
    if (session->smartFilterPending() || session->grayTarget() || !session->allColorsTargeted()) return filter;
    return [all = std::move(filter)](img::Plane& p, const img::Rect& canvas, const img::Mask&) { return all(p, canvas, img::Mask()); };
}

LiveFilter liveFilter(Session* session, const FilterFn& fn)
{
    LiveFilter live{makeFilter(session, fn), {}, fn.smallest, fn.overlap};
    if (fn.partial) live.partial = [keepAlpha = session->filterKeepsAlpha(), make = fn.partial](double scale) { return makeFilter(keepAlpha, make(scale)); };
    return live;
}

static std::optional<LastFilter> configureGaussianBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou gaussien"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 1000, remembered(QStringLiteral("gaussianRadius"), 1), 1, QObject::tr("pixels"), TrackScale::GaussianRadius);
    radius->setProperty("roundsTyped", true);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Flou gaussien"), [radius] {
        const float v = static_cast<float>(radius->value());
        return scalable([v](double scale) {
            return Fn([r = v * static_cast<float>(scale)](img::FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, r); }, kLayer, kChannels);
        }, gaussianReach(v));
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
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 2000, remembered(QStringLiteral("boxRadius"), 1), 0, QObject::tr("pixels"), TrackScale::LongBlur);
    radius->setProperty("rangeAlert", QObject::tr("Flou par moyenne")); // l'alerte porte le nom du filtre (PhotoCraft #27234)
    resetsToFactory(dlg, {{radius, 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Flou par moyenne"), [radius] {
        const int v = static_cast<int>(radius->value());
        return scalable([v](double scale) {
            return Fn([r = scaledRadius(v, scale)](img::FloatImage& px, int w, int h, int, int) { img::boxBlur(px, w, h, r); }, kLayer, kChannels);
        }, v + 1, 1.0 / v);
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
    // Un script va jusqu'à 225, et 0 ne change rien ; un filtre dynamique ou un calque de filtre garde la plage de la boîte
    // (PhotoCraft #32145)
    if (!layer && !session->smartFilterTarget()) radius->setProperty(ActionsPanel::kRecordedLimit, 225);
    QDoubleSpinBox* threshold = field(dlg, QObject::tr("Seuil :"), 2, 255, remembered(QStringLiteral("surfaceThreshold"), 15), 0, QObject::tr("niveaux"));
    threshold->setProperty("rangeUnit", QString()); // l'alerte dit 2 et 255, sans l'unité (PhotoCraft #32142)
    resetsToFactory(dlg, {{radius, 5}, {threshold, 15}});
    const auto r = runFilter(dlg, session, QObject::tr("Flou de surface"), [radius, threshold] {
        const int rv = static_cast<int>(radius->value());
        const float t = static_cast<float>(threshold->value());
        return scalable([rv, t](double scale) {
            const int r = rv > 0 ? scaledRadius(rv, scale) : 0;
            return Fn([r, t](img::FloatImage& px, int w, int h, int, int) { img::surfaceBlur(px, w, h, r, t); }, kLayer,
                      {img::FilterSamples::Together, [r, t](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                           for (img::FloatImage* p : {&px, &black})
                               if (!p->empty()) img::surfaceBlur(*p, w, h, r, t, c.format.sample != img::SampleType::U8);
                       }});
        }, rv + 1, 1.0 / std::max(1, rv));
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
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Gain :"), 1, 500, remembered(QStringLiteral("unsharpAmount"), 50), 0, QStringLiteral("%"), TrackScale::UnsharpAmount);
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 1000, remembered(QStringLiteral("unsharpRadius"), 1), 1, QObject::tr("pixels"), TrackScale::MeasuredRadius);
    radius->setProperty("roundsTyped", true);
    QDoubleSpinBox* threshold = field(dlg, QObject::tr("Seuil :"), 0, 255, remembered(QStringLiteral("unsharpThreshold"), 0), 0, QObject::tr("niveaux"), TrackScale::Levels);
    for (QDoubleSpinBox* f : {amount, radius, threshold}) f->setProperty("rangeAlert", QObject::tr("Accentuation")); // PhotoCraft #32364
    resetsToFactory(dlg, {{amount, 50}, {radius, 1}, {threshold, 0}});
    const auto r = runFilter(dlg, session, QObject::tr("Accentuation"), [amount, radius, threshold] {
        const float a = static_cast<float>(amount->value()), rv = static_cast<float>(radius->value()), t = static_cast<float>(threshold->value());
        return scalable([a, rv, t](double scale) {
            return Fn([a, r = rv * static_cast<float>(scale), t](img::FloatImage& px, int w, int h, int, int) { img::unsharpMask(px, w, h, a, r, t, true); }, kLayer, kChannels);
        }, gaussianReach(rv));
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
    // En Lab, monochromatique ne change que la clarté ; sans L parmi les couches ciblées, a ou b le reçoit (PhotoCraft #27284)
    const bool bright = session->colorTarget() & 1;
    resetsToFactory(dlg, {{amount, 12.5}, {uniform, 1}, {mono, 0}});
    const auto r = runFilter(dlg, session, QObject::tr("Ajout de bruit"), [=] {
        const float a = static_cast<float>(amount->value());
        const bool g = gaussian->isChecked(), m = mono->isChecked();
        // Réduit, le bruit s'atténue comme la moyenne des pixels qu'il remplace
        return scalable([a, g, m, seed, bright](double scale) {
            const float v = a * static_cast<float>(scale);
            return Fn([v, g, m, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::addNoise(px, w, h, x0, y0, v, g, m, seed); }, kLayer,
                      {img::FilterSamples::Together, [v, g, m, seed, bright](Px& px, Px& black, const DocColor& c, int w, int h, int x0, int y0) {
                           img::addNoise(px, w, h, x0, y0, v, g, m, seed, 0, bright && c.format.mode == img::ColorMode::Lab);
                           if (!black.empty()) img::addNoise(black, w, h, x0, y0, v, g, m, seed, 3);
                       }});
        }, 0);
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
img::FilterExact exactMedian(int radius, float threshold, bool visible = false)
{
    return {img::FilterSamples::Together, [radius, threshold, visible](Px& px, Px& black, const DocColor& c, int w, int h, int, int) {
                img::median(px, w, h, radius, threshold, c.format.sample != img::SampleType::U8, black.empty() ? nullptr : &black,
                            c.format.mode == img::ColorMode::Multichannel, visible);
            }, {}, {}, threshold >= 0};
}
} // namespace

static std::optional<LastFilter> configureMedian(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Médiane"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 500, remembered(QStringLiteral("medianRadius"), 1), 0, QObject::tr("pixels"), TrackScale::MedianRadius);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Médiane"), [radius] {
        const int v = static_cast<int>(radius->value());
        return scalable([v](double scale) {
            const int r = scaledRadius(v, scale);
            Fn made([r](img::FloatImage& px, int w, int h, int, int) { img::median(px, w, h, r); }, kLayer, exactMedian(r, -1));
            made.locked = std::make_shared<const Fn>([r](img::FloatImage& px, int w, int h, int, int) { img::median(px, w, h, r, -1, false, nullptr, false, true); }, kLayer,
                                                     exactMedian(r, -1, true));
            return made;
        }, v + 1, 1.0 / v);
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
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 1, 500, remembered(QStringLiteral("dustRadius"), 1), 0, QObject::tr("pixels"), TrackScale::DustRadius);
    QDoubleSpinBox* threshold = field(dlg, QObject::tr("Seuil :"), 0, 255, remembered(QStringLiteral("dustThreshold"), 0), 0, QObject::tr("niveaux"), TrackScale::DustThreshold);
    resetsToFactory(dlg, {{radius, 1}, {threshold, 0}});
    const auto r = runFilter(dlg, session, QObject::tr("Antipoussière"), [radius, threshold] {
        const int rv = static_cast<int>(radius->value());
        const float t = static_cast<float>(threshold->value());
        return scalable([rv, t](double scale) {
            const int r = scaledRadius(rv, scale);
            Fn made([r, t](img::FloatImage& px, int w, int h, int, int) { img::median(px, w, h, r, t); }, kLayer, exactMedian(r, t));
            made.whole = true; // un mélange laisserait une poussière pâlie le long d'un contour progressif (PhotoCraft #29533)
            return made;
        }, rv + 1, 1.0 / rv);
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
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 1000, remembered(QStringLiteral("highPassRadius"), 10), 1, QObject::tr("pixels"), TrackScale::MeasuredRadius);
    resetsToOpening(dlg);
    const bool oneChannel = session->colorsTargeted(); // une couche de couleur filtrée seule garde 0,5 (PhotoCraft #30324)
    const auto r = runFilter(dlg, session, QObject::tr("Passe-haut"), [radius, oneChannel] {
        const float v = static_cast<float>(radius->value());
        return scalable([v, oneChannel](double scale) {
            return Fn([r = v * static_cast<float>(scale)](img::FloatImage& px, int w, int h, int, int) { img::highPass(px, w, h, r); }, kLayer,
                      {img::FilterSamples::Together, [oneChannel, r = v * static_cast<float>(scale)](Px& px, Px& black, const DocColor& c, int w, int h, int, int) {
                           const bool lab16 = !oneChannel && c.format.mode == img::ColorMode::Lab && c.format.sample == img::SampleType::U16;
                           img::highPass(px, w, h, r, lab16 ? 128 / 255.f : 0.5f);
                           if (!black.empty()) img::highPass(black, w, h, r);
                       }, {}});
        }, gaussianReach(v));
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
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, name, [radius, preserve, maximum] {
        const bool round = preserve->currentIndex() == 1;
        // Équerrage compte en pixels entiers, au moins un (PhotoCraft #30889)
        const float v = std::max(static_cast<float>(radius->value()), round ? 0.f : 1.f);
        return scalable([v, round, maximum](double scale) {
            const float r = v * static_cast<float>(scale);
            return Fn([r, round, maximum](img::FloatImage& px, int w, int h, int, int) { img::minMax(px, w, h, r, maximum, round); }, kLayer,
                      img::perChannel([r, round, maximum](Px& px, int w, int h, int, int, int) { img::minMax(px, w, h, r, maximum, round); }, true));
        }, static_cast<int>(std::ceil(v)) + 1, 1.0 / std::max(1.f, v));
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

std::optional<LastFilter> runOffset(QWidget* parent, Session* session, const std::function<QColor()>& background)
{
    AdjustDialog dlg(parent, session, QObject::tr("Translation"));
    const auto spin = [](double value) {
        auto* f = new WholeFilterField;
        f->setRange(-30000, 30000);
        f->setValue(static_cast<int>(value));
        return f;
    };
    QSpinBox* horizontal = spin(remembered(QStringLiteral("offsetH"), 0));
    QSpinBox* vertical = spin(remembered(QStringLiteral("offsetV"), 0));
    horizontal->setSuffix(QObject::tr(" pixels vers la droite"));
    vertical->setSuffix(QObject::tr(" pixels vers le bas"));
    for (QSpinBox* f : {horizontal, vertical}) f->setProperty("rangeUnit", QObject::tr(" pixels"));
    dlg.addRow(QObject::tr("Horizontal :"), horizontal);
    dlg.addRow(QObject::tr("Vertical :"), vertical);
    // Sur l'Arrière-plan (ou un masque), la zone libérée prend la couleur d'arrière-plan ; ailleurs elle se vide, même si
    // les pixels transparents sont verrouillés (PhotoCraft #31290, #31292)
    const auto fillsColor = [](const Session* s) { return s->grayTarget() || !s->doc().activeLayer() || s->doc().activeLayer()->background; };
    const bool keepsAlpha = fillsColor(session);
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
    resetsToOpening(dlg);
    const auto make = [fillsColor, background](const Session* s, int dx, int dy, img::Undefined u) {
        std::array<float, 4> color{};
        if (fillsColor(s)) {
            const QColor c = background();
            color = {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF()), 1};
        }
        Fn f([dx, dy, u, color](img::FloatImage& px, int w, int h, int, int) { img::offset(px, w, h, dx, dy, u, color.data()); }, img::FilterReach::Canvas,
                  {img::FilterSamples::Together, [dx, dy, u, color](Px& px, Px& black, const DocColor& c, int w, int h, int, int) {
                       const std::array<float, 4> v = img::filterColor(c, {color[0], color[1], color[2]});
                       const float fill[4] = {v[0], v[1], v[2], color[3]}, ink[4] = {v[3], v[3], v[3], color[3]};
                       img::offset(px, w, h, dx, dy, u, fill);
                       if (!black.empty()) img::offset(black, w, h, dx, dy, u, ink);
                   }, {}});
        f.clears = u == img::Undefined::Fill && color[3] == 0;
        return f;
    };
    const auto undefined = [=] { return fill->isChecked() ? img::Undefined::Fill : repeat->isChecked() ? img::Undefined::Repeat : img::Undefined::Wrap; };
    auto r = runFilter(dlg, session, QObject::tr("Translation"), [=] { return make(session, horizontal->value(), vertical->value(), undefined()); });
    if (r) {
        // Repris, il suit la couleur et le calque du moment
        r->renew = [make, dx = horizontal->value(), dy = vertical->value(), u = undefined()](Session* s) { return make(s, dx, dy, u); };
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
    resetsToFactory(dlg, {{cell, 10}});
    const auto r = runFilter(dlg, session, QObject::tr("Mosaïque"), [cell] {
        const int v = static_cast<int>(cell->value());
        // Une cellule reste entière dans l'image réduite
        return scalable([v](double scale) {
            return Fn([c = scaledRadius(v, scale)](img::FloatImage& px, int w, int h, int x0, int y0) { img::mosaic(px, w, h, x0, y0, c); }, kLayer, kChannels);
        }, v, 1.0 / (v & -v));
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
    QDoubleSpinBox* angle = angleField(dlg, -360, 360, remembered(QStringLiteral("embossAngle"), 135));
    QDoubleSpinBox* height = field(dlg, QObject::tr("Hauteur :"), 1, 100, remembered(QStringLiteral("embossHeight"), 3), 0, QObject::tr("pixels"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Gain :"), 1, 500, remembered(QStringLiteral("embossAmount"), 100), 0, QStringLiteral("%"), TrackScale::EmbossAmount);
    angle->setProperty("rangeAlert", QObject::tr("Estampage")); // PhotoCraft #29756
    resetsToFactory(dlg, {{angle, 135}, {height, 3}, {amount, 100}});
    const auto r = runFilter(dlg, session, QObject::tr("Estampage"), [angle, height, amount] {
        const float a = static_cast<float>(angle->value()), hv = static_cast<float>(height->value()), k = static_cast<float>(amount->value());
        return scalable([a, hv, k](double scale) {
            return Fn([a, d = hv * static_cast<float>(scale), k](img::FloatImage& px, int w, int h, int, int) { img::emboss(px, w, h, a, d, k); }, kLayer, kRgb);
        }, static_cast<int>(hv) + 1, 1.0 / std::max(1.f, hv));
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

Choice addChoice(AdjustDialog& dlg, const QString& title, const QStringList& labels, int current, QVBoxLayout* column = nullptr)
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
    if (column) column->addWidget(c.group);
    else dlg.addRow(c.group);
    return c;
}

// Les actions et les filtres dynamiques relisent les champs de la boîte dans leur
// ordre de création. Ajouter la position après les réglages des anciennes versions.
class FilterCenter : public QWidget {
public:
    explicit FilterCenter(std::function<void()> moved) : moved_(std::move(moved)) {}
    QPointF center() const { return center_; }
    void startAt(QPointF c) { center_ = {std::clamp(c.x(), 0.0, 1.0), std::clamp(c.y(), 0.0, 1.0)}; } // avant record()
    void record(QDialog& dlg, const QString& name)
    {
        state_ = new QLineEdit(&dlg);
        state_->setObjectName(name);
        state_->hide();
        store();
        connect(state_, &QLineEdit::textChanged, this, [this](const QString& text) {
            const auto v = QJsonDocument::fromJson(text.toUtf8()).array();
            if (v.size() == 2 && v[0].isDouble() && v[1].isDouble()) setCenter({v[0].toDouble(), v[1].toDouble()});
            else store();
        });
    }

protected:
    void setCenter(QPointF c)
    {
        const auto old = center_;
        center_ = QPointF(std::clamp(c.x(), 0.0, 1.0), std::clamp(c.y(), 0.0, 1.0));
        store();
        if (center_ == old) return;
        update();
        moved_();
    }

private:
    void store()
    {
        const QSignalBlocker block(state_);
        state_->setText(QString::fromUtf8(QJsonDocument(QJsonArray{center_.x(), center_.y()}).toJson(QJsonDocument::Compact)));
    }
    QLineEdit* state_ = nullptr;
    QPointF center_{0.5, 0.5};
    std::function<void()> moved_;
};

// Les lignes suivent les trajectoires de prélèvement du filtre, sur une grille
// de points repères. L’intensité et le centre restent indépendants de la qualité.
class CenterBox : public FilterCenter {
public:
    explicit CenterBox(std::function<void()> changed) : FilterCenter(std::move(changed))
    {
        setObjectName(QStringLiteral("radialCenter"));
        setAccessibleName(QObject::tr("Centre du flou"));
        setFixedSize(130, 130);
        setCursor(Qt::CrossCursor);
        setFocusPolicy(Qt::StrongFocus);
    }
    void setBlur(double amount, bool zoom)
    {
        amount_ = amount;
        zoom_ = zoom;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().base());
        p.setPen(hasFocus() ? palette().highlight().color() : palette().mid().color());
        p.drawRect(rect().adjusted(0, 0, -1, -1));
        p.translate(1, 1);
        p.setClipRect(0, 0, 128, 128);
        const QPointF center = this->center() * 128;
        p.setPen(palette().text().color());
        for (int y = 0; y <= 128; y += 8) {
            for (int x = 0; x <= 128; x += 8) {
                if (y % 32 && x % 32) continue;
                const QPointF point(x, y), delta = point - center;
                const double r = std::hypot(delta.x(), delta.y());
                p.drawPoint(point);
                if (r < .5) continue;
                if (zoom_) {
                    p.drawLine(point, point - delta * (amount_ / 200.));
                } else {
                    const double a = std::atan2(-delta.y(), delta.x()) * 180 / std::numbers::pi;
                    p.drawArc(QRectF(center.x() - r, center.y() - r, 2 * r, 2 * r), qRound((a - amount_ / 2) * 16),
                              qRound(amount_ * 16));
                }
            }
        }
        p.drawLine(center - QPointF(3, 0), center + QPointF(3, 0));
        p.drawLine(center - QPointF(0, 3), center + QPointF(0, 3));
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton) place(e->position());
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) place(e->position());
    }
    void keyPressEvent(QKeyEvent* e) override
    {
        QPointF pos = QPointF(1, 1) + center() * 128;
        switch (e->key()) {
        case Qt::Key_Left: pos.rx() -= 1; break;
        case Qt::Key_Right: pos.rx() += 1; break;
        case Qt::Key_Up: pos.ry() -= 1; break;
        case Qt::Key_Down: pos.ry() += 1; break;
        case Qt::Key_Home: pos = QPointF(65, 65); break;
        default: QWidget::keyPressEvent(e); return;
        }
        place(pos);
    }

private:
    void place(QPointF pos) { setCenter((pos - QPointF(1, 1)) / 128); }
    double amount_ = 10;
    bool zoom_ = false;
};

} // namespace

// L'angle de la même droite, entre −90 et 90 degrés : un demi-tour ne change pas un flou. Les deux bouts restent (PhotoCraft #31150)
static double lineAngle(double degrees)
{
    const double turns = std::abs(degrees) > 90 ? std::copysign(std::ceil((std::abs(degrees) - 90) / 180), degrees) : 0;
    return degrees - turns * 180;
}

static std::optional<LastFilter> configureMotionBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou directionnel"));
    QDoubleSpinBox* angle = angleField(dlg, -360, 360, remembered(QStringLiteral("motionAngle"), 0));
    QDoubleSpinBox* distance = field(dlg, QObject::tr("Distance :"), 1, 2000, remembered(QStringLiteral("motionDistance"), 10), 0, QObject::tr("pixels"), TrackScale::LongBlur);
    for (QDoubleSpinBox* f : {angle, distance}) f->setProperty("rangeAlert", QObject::tr("Flou directionnel")); // PhotoCraft #30717
    // OK garde l'angle replié, pour la prochaine ouverture, l'action et le filtre dynamique
    QObject::connect(&dlg, &QDialog::accepted, angle, [angle] {
        const QSignalBlocker block(angle); // l'aperçu montre déjà ce flou
        angle->setValue(lineAngle(angle->value()));
    });
    resetsToFactory(dlg, {{angle, 0}, {distance, 10}});
    const auto r = runFilter(dlg, session, QObject::tr("Flou directionnel"), [angle, distance] {
        const float a = static_cast<float>(lineAngle(angle->value())), d = static_cast<float>(distance->value());
        return scalable([a, d](double scale) {
            return Fn([a, l = d * static_cast<float>(scale)](img::FloatImage& px, int w, int h, int, int) { img::motionBlur(px, w, h, a, l); }, kLayer, kChannels);
        }, static_cast<int>(std::ceil(d)) + 2);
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
    amount->setObjectName(QStringLiteral("radialAmount"));
    auto* options = new QWidget;
    auto* row = new QHBoxLayout(options);
    row->setContentsMargins(0, 0, 0, 0);
    auto* column = new QVBoxLayout;
    row->addLayout(column, 1);
    const Choice method = addChoice(dlg, QObject::tr("Méthode"), {QObject::tr("Rotation"), QObject::tr("Zoom radial")},
                                    static_cast<int>(remembered(QStringLiteral("radialMethod"), 0)), column);
    const Choice quality = addChoice(dlg, QObject::tr("Qualité"), {QObject::tr("Brouillon"), QObject::tr("Bonne"), QObject::tr("Supérieure")},
                                     static_cast<int>(remembered(QStringLiteral("radialQuality"), 1)), column);
    auto* center = new CenterBox([&dlg] { dlg.changed(); });
    auto* centerGroup = new QGroupBox(QObject::tr("Centre du flou"));
    (new QVBoxLayout(centerGroup))->addWidget(center, 0, Qt::AlignCenter);
    row->addWidget(centerGroup);
    dlg.addRow(options);
    auto* zoom = method.buttons[1];
    zoom->setObjectName(QStringLiteral("radialZoom"));
    const auto refresh = [=] { center->setBlur(amount->value(), zoom->isChecked()); };
    QObject::connect(zoom, &QRadioButton::toggled, center, refresh);
    QObject::connect(amount, &QDoubleSpinBox::valueChanged, center, refresh);
    refresh();
    center->record(dlg, QStringLiteral("radialPosition"));
    const img::Rect frame = frameOf(session);
    resetsToFactory(dlg, {{amount, 10}, {method.buttons[0], 1}, {quality.buttons[1], 1}}, [&dlg] { dlg.findChild<QLineEdit*>(QStringLiteral("radialPosition"))->setText(QStringLiteral("[0.5,0.5]")); });
    const auto r = runFilter(dlg, session, QObject::tr("Flou radial"), [=] {
        const float a = static_cast<float>(amount->value()), cx = float(center->center().x()), cy = float(center->center().y());
        const img::RadialMethod m = method.index() == 1 ? img::RadialMethod::Zoom : img::RadialMethod::Spin;
        const int q = quality.index();
        const auto render = [=](img::Rect bounds, img::FloatImage& px, int w, int h, int x0, int y0) {
            img::radialBlur(px, w, h, bounds.translated(-x0, -y0), a, m, q, cx, cy);
        };
        // Le cadre vient de la zone et de la sélection reçues, déjà réduites dans l'aperçu
        return scalable([render, frame](double) {
            Fn fn(std::bind_front(render, frame), img::FilterReach::Canvas, kChannels);
            fn.atBounds = [render](const img::FilterArea& area, const img::Mask& sel) {
                const auto bounds = sel.empty() ? area.canvas : sel.bounds();
                return std::bind_front(render, area.content.empty() ? bounds : area.content);
            };
            return fn;
        }, -1);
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
    dlg.nameKey(angle); // Alt + première lettre du nom (PhotoCraft 085cad9fbe)
    angle->setProperty("rangeAlert", QObject::tr("Tourbillon")); // PhotoCraft #32306
    angle->setProperty("rangeValue", true);
    const img::Rect frame = frameOf(session);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Tourbillon"), [angle, frame] {
        const float a = static_cast<float>(angle->value());
        return scalable([a, frame](double scale) {
            return Fn([a, box = scaledRect(frame, scale)](img::FloatImage& px, int w, int h, int x0, int y0) { img::twirl(px, w, h, box.translated(-x0, -y0), a); }, img::FilterReach::Canvas, kChannels);
        }, -1);
    });
    if (r) remember(QStringLiteral("twirlAngle"), angle->value());
    return r;
}

std::optional<LastFilter> runPinch(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Contraction"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Quantité :"), -100, 100, remembered(QStringLiteral("pinchAmount"), 50), 0, QStringLiteral("%"));
    dlg.nameKey(amount);
    amount->setProperty("rangeAlert", QObject::tr("Contraction")); // PhotoCraft #31157
    amount->setProperty("rangeValue", true);
    const img::Rect frame = frameOf(session);
    resetsToFactory(dlg, {{amount, 50}});
    const auto r = runFilter(dlg, session, QObject::tr("Contraction"), [amount, frame] {
        const float a = static_cast<float>(amount->value());
        return scalable([a, frame](double scale) {
            return Fn([a, box = scaledRect(frame, scale)](img::FloatImage& px, int w, int h, int x0, int y0) { img::pinch(px, w, h, box.translated(-x0, -y0), a); }, img::FilterReach::Canvas, kChannels);
        }, -1);
    });
    if (r) remember(QStringLiteral("pinchAmount"), amount->value());
    return r;
}

std::optional<LastFilter> runSpherize(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Sphérisation"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Quantité :"), -100, 100, remembered(QStringLiteral("spherizeAmount"), 100), 0, QStringLiteral("%"));
    amount->setProperty("rangeAlert", QObject::tr("Sphérisation")); // PhotoCraft #31639
    amount->setProperty("rangeValue", true);
    auto* mode = new QComboBox;
    mode->addItems({QObject::tr("Normal"), QObject::tr("Horizontal seulement"), QObject::tr("Vertical seulement")});
    mode->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("spherizeMode"), 0)));
    dlg.addRow(QObject::tr("Mode :"), mode);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const img::Rect frame = frameOf(session);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Sphérisation"), [amount, mode, frame] {
        const float a = static_cast<float>(amount->value());
        const auto m = static_cast<img::SpherizeMode>(mode->currentIndex());
        return scalable([a, m, frame](double scale) {
            return Fn([a, m, box = scaledRect(frame, scale)](img::FloatImage& px, int w, int h, int x0, int y0) { img::spherize(px, w, h, box.translated(-x0, -y0), a, m); }, img::FilterReach::Canvas, kChannels);
        }, -1);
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
    dlg.nameKey(amount);
    amount->setProperty("rangeAlert", QObject::tr("Ondulation")); // l'alerte porte le nom du filtre (PhotoCraft #31807)
    amount->setProperty("rangeValue", true);
    auto* size = new QComboBox;
    size->addItems({QObject::tr("Petite"), QObject::tr("Moyenne"), QObject::tr("Grande")});
    size->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("rippleSize"), 1)));
    dlg.addRow(QObject::tr("Taille :"), size);
    dlg.nameKey(size);
    QObject::connect(size, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const img::Rect frame = frameOf(session);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Ondulation"), [amount, size, frame] {
        const float a = static_cast<float>(amount->value());
        const auto sz = static_cast<img::RippleSize>(size->currentIndex());
        const double smallest = std::array{1.0, 0.5, 0.25}[static_cast<size_t>(size->currentIndex())]; // la plus courte onde, de 3,5, 12 ou 16 pixels
        return scalable([a, sz, frame](double scale) {
            return Fn([a, sz, frame = scaledRect(frame, scale), k = static_cast<float>(scale)](img::FloatImage& px, int w, int h, int x0, int y0) {
                img::ripple(px, w, h, frame.translated(-x0, -y0), a, sz, k);
            }, img::FilterReach::Canvas, kChannels);
        }, static_cast<int>(std::ceil(img::rippleReach(a, sz))) + 2, smallest);
    });
    if (r) {
        remember(QStringLiteral("rippleAmount"), amount->value());
        remember(QStringLiteral("rippleSize"), size->currentIndex());
    }
    return r;
}

// Un nombre entier dont une modification, tapée, à la molette ou par ses flèches, prévient edited
class WaveField : public WholeFilterField {
public:
    WaveField()
    {
        connect(lineEdit(), &QLineEdit::textEdited, this, [this] { typed_ = true; });
        connect(this, &QSpinBox::editingFinished, this, [this] {
            if (std::exchange(typed_, false) && edited) edited();
        });
    }
    void stepBy(int steps) override
    {
        QSpinBox::stepBy(steps);
        if (edited) edited();
    }
    std::function<void()> edited;

private:
    bool typed_ = false;
};

std::optional<LastFilter> runWave(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Onde"));
    const auto spin = [&dlg](int min, int max, double value) {
        auto* f = new WaveField;
        f->setRange(min, max);
        f->setValue(static_cast<int>(value));
        QObject::connect(f, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
        return f;
    };
    WaveField* generators = spin(1, 999, remembered(QStringLiteral("waveGenerators"), 5));
    WaveField* lenMin = spin(1, 998, remembered(QStringLiteral("waveLenMin"), 10));
    WaveField* lenMax = spin(2, 999, remembered(QStringLiteral("waveLenMax"), 120));
    WaveField* ampMin = spin(1, 998, remembered(QStringLiteral("waveAmpMin"), 5));
    WaveField* ampMax = spin(1, 999, remembered(QStringLiteral("waveAmpMax"), 35));
    // Une borne modifiée qui passe l'autre l'emmène, à un pas ; égales, elles restent (PhotoCraft #32444)
    for (const auto& [min, max] : {std::pair(lenMin, lenMax), std::pair(ampMin, ampMax)}) {
        min->edited = [min, max] {
            if (min->value() > max->value()) max->setValue(min->value() + 1);
        };
        max->edited = [min, max] {
            if (max->value() < min->value()) min->setValue(max->value() - 1);
        };
    }
    // Sous chaque champ, son curseur, dont la piste est proportionnelle à la valeur (PhotoCraft, cf34cfd793)
    const auto slid = [](WaveField* f, const char* name) {
        auto* slider = new ScaledSlider(TrackScale::Linear);
        slider->setObjectName(QLatin1String(name));
        slider->setProperty("actionSkip", true); // il double son champ : une action enregistrée garde ses rangs
        slider->setRange(f->minimum(), f->maximum());
        slider->setValue(f->value());
        slider->bringsHome(f);
        QObject::connect(slider, &QSlider::valueChanged, f, [f](int v) {
            f->setValue(v);
            if (f->edited) f->edited();
        });
        QObject::connect(f, &QSpinBox::valueChanged, slider, [slider](int v) {
            const QSignalBlocker block(slider);
            slider->setValue(v);
        });
        auto* column = new QWidget;
        auto* l = new QVBoxLayout(column);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(2);
        l->addWidget(f);
        l->addWidget(slider);
        return column;
    };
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
    const auto name = [](QWidget* w, const QString& text) { w->findChild<QSlider*>()->setAccessibleName(text); return w; };
    dlg.addRow(QObject::tr("Nbre de générateurs :"), name(slid(generators, "waveGeneratorsSlider"), QObject::tr("Nbre de générateurs :")));
    dlg.addRow(QObject::tr("Longueur d'onde :"), pair(name(slid(lenMin, "waveLenMinSlider"), QObject::tr("Longueur d'onde :")), name(slid(lenMax, "waveLenMaxSlider"), QObject::tr("Longueur d'onde :"))));
    dlg.addRow(QObject::tr("Amplitude :"), pair(name(slid(ampMin, "waveAmpMinSlider"), QObject::tr("Amplitude :")), name(slid(ampMax, "waveAmpMaxSlider"), QObject::tr("Amplitude :"))));
    QSpinBox* scaleH = spin(1, 100, remembered(QStringLiteral("waveScaleH"), 100));
    QSpinBox* scaleV = spin(1, 100, remembered(QStringLiteral("waveScaleV"), 100));
    scaleH->setObjectName(QStringLiteral("waveScaleH"));
    scaleV->setObjectName(QStringLiteral("waveScaleV"));
    scaleH->setSuffix(QStringLiteral(" %"));
    scaleV->setSuffix(QStringLiteral(" %"));
    scaleH->setPrefix(QObject::tr("Horiz. "));
    scaleV->setPrefix(QObject::tr("Vert. "));
    dlg.addRow(QObject::tr("Échelle :"), pair(scaleH, scaleV));
    const Choice type = addChoice(dlg, QObject::tr("Type"), {QObject::tr("Sinusoïdale"), QObject::tr("Triangulaire"), QObject::tr("Carrée")},
                                  static_cast<int>(remembered(QStringLiteral("waveType"), 0)));
    const Choice undefined = addChoice(dlg, QObject::tr("Zones non définies"), {QObject::tr("Boucler"), QObject::tr("Répéter les pixels de bord")},
                                       static_cast<int>(remembered(QStringLiteral("waveUndefined"), 1)));
    auto seed = std::make_shared<uint32_t>(filterSeed());
    auto* randomize = new QPushButton(QObject::tr("Randomiser"));
    QObject::connect(randomize, &QPushButton::clicked, &dlg, [&dlg, seed] {
        *seed = randomizeSeed(*seed);
        dlg.changed();
    });
    dlg.buttons()->insertWidget(2, randomize);
    const img::Rect frame = frameOf(session);
    resetsToFactory(dlg, {{generators, 5}, {lenMin, 10}, {lenMax, 120}, {ampMin, 5}, {ampMax, 35}, {scaleH, 100}, {scaleV, 100}, {type.buttons[0], 1},
                          {undefined.buttons[1], 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Onde"), [=] {
        img::WaveSpec spec;
        spec.generators = generators->value();
        spec.wavelengthMin = static_cast<float>(lenMin->value());
        spec.wavelengthMax = static_cast<float>(std::max(lenMin->value() + 1, lenMax->value()));
        spec.amplitudeMin = static_cast<float>(ampMin->value());
        spec.amplitudeMax = static_cast<float>(std::max(ampMin->value(), ampMax->value()));
        spec.scaleH = scaleH->value();
        spec.scaleV = scaleV->value();
        spec.type = static_cast<img::WaveType>(type.index());
        spec.wrap = undefined.index() == 0;
        spec.seed = *seed;
        return scalable([spec, frame](double scale) {
            img::WaveSpec small = spec;
            for (float* length : {&small.wavelengthMin, &small.wavelengthMax, &small.amplitudeMin, &small.amplitudeMax}) *length *= static_cast<float>(scale);
            return Fn([small, box = scaledRect(frame, scale)](img::FloatImage& px, int w, int h, int x0, int y0) { img::wave(px, w, h, box.translated(-x0, -y0), small); }, img::FilterReach::Canvas, kChannels);
        }, -1, 2.0 / std::max(1.f, spec.wavelengthMin));
    });
    if (r) {
        remember(QStringLiteral("waveGenerators"), generators->value());
        remember(QStringLiteral("waveLenMin"), lenMin->value());
        remember(QStringLiteral("waveLenMax"), lenMax->value());
        remember(QStringLiteral("waveAmpMin"), ampMin->value());
        remember(QStringLiteral("waveAmpMax"), ampMax->value());
        remember(QStringLiteral("waveScaleH"), scaleH->value());
        remember(QStringLiteral("waveScaleV"), scaleV->value());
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
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Coordonnées polaires"), [mode, frame] {
        const bool toPolar = mode.index() == 0;
        return scalable([toPolar, frame](double scale) {
            return Fn([toPolar, box = scaledRect(frame, scale)](img::FloatImage& px, int w, int h, int x0, int y0) {
                img::polarCoordinates(px, w, h, box.translated(-x0, -y0), toPolar);
            }, img::FilterReach::Canvas, kChannels);
        }, -1);
    });
    if (r) remember(QStringLiteral("polarMode"), mode.index());
    return r;
}

static std::optional<LastFilter> configureDiffuse(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Diffusion"));
    const Choice mode = addChoice(dlg, QObject::tr("Mode"),
                                  {QObject::tr("Normal"), QObject::tr("Obscurcir seulement"), QObject::tr("Eclaircir seulement"), QObject::tr("Anisotrope")},
                                  static_cast<int>(remembered(QStringLiteral("diffuseMode"), 0)));
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
    const bool ordinary = !layer && dlg.ordinary();
    if (ordinary) dlg.previewBox()->setChecked(remembered(QStringLiteral("diffusePreview"), 1) != 0); // celle du dernier OK (PhotoCraft #29475)
    // Elle s'ouvre où on l'a laissée, tant que ce point est encore sur un écran (PhotoCraft #29478)
    const QString place = QStringLiteral("dialogs/diffusePlace");
    if (const QVariant at = QSettings().value(place); ordinary && at.isValid() && QGuiApplication::screenAt(at.toPoint() + QPoint(40, 10))) dlg.move(at.toPoint());
    resetsToFactory(dlg, {{mode.buttons[0], 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Diffusion"), [mode, seed] {
        const auto m = static_cast<img::DiffuseMode>(mode.index());
        return scalable([m, seed](double) {
            return Fn([m, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::diffuse(px, w, h, x0, y0, m, seed); }, kLayer,
                      {img::FilterSamples::Together, [m, seed](Px& px, Px& black, const DocColor& c, int w, int h, int x0, int y0) {
                           const std::vector<float> luma = img::filterLuma(px, black, c);
                           const bool byChannel = c.format.mode == img::ColorMode::Rgb || c.format.mode == img::ColorMode::Grayscale;
                           img::diffuse(px, luma, w, h, x0, y0, m, seed, byChannel);
                           if (!black.empty()) img::diffuse(black, luma, w, h, x0, y0, m, seed, byChannel);
                       }});
        }, 1, kFullSizeOnly);
    }, layer, {mode.group});
    if (ordinary) QSettings().setValue(place, dlg.pos());
    if (r) remember(QStringLiteral("diffuseMode"), mode.index());
    if (r && ordinary) remember(QStringLiteral("diffusePreview"), dlg.previewBox()->isChecked() ? 1 : 0);
    return r;
}

std::optional<LastFilter> runDiffuse(QWidget* parent, Session* session)
{
    return configureDiffuse(parent, session, nullptr);
}

static std::optional<LastFilter> configureTraceContour(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Courbes de niveau"));
    QDoubleSpinBox* level = dlg.addSlider(QObject::tr("Niveau :"), 0, 255, remembered(QStringLiteral("contourLevel"), 128), 0, AdjustDialog::Readout::Standard, TrackScale::Levels);
    level->setProperty("rangeAlert", QObject::tr("Courbes de niveau")); // l'alerte porte le nom du filtre (PhotoCraft #32272)
    const Choice edge = addChoice(dlg, QObject::tr("Contour"), {QObject::tr("Inférieur"), QObject::tr("Supérieur")},
                                  static_cast<int>(remembered(QStringLiteral("contourUpper"), 1)));
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Courbes de niveau"), [level, edge] {
        const float l = static_cast<float>(level->value());
        const bool upper = edge.index() == 1;
        return scalable([l, upper](double) {
            return Fn([l, upper](img::FloatImage& px, int w, int h, int, int) { img::traceContour(px, w, h, l, upper); }, kLayer,
                      {img::FilterSamples::Together, [l, upper](Px& px, Px& black, const DocColor& c, int w, int h, int, int) {
                           img::traceContour(px, black, c, w, h, l, upper);
                       }, {}});
        }, 2, kFullSizeOnly);
    }, layer, {level, edge.group});
    if (r) {
        remember(QStringLiteral("contourLevel"), level->value());
        remember(QStringLiteral("contourUpper"), edge.index());
    }
    return r;
}

std::optional<LastFilter> runTraceContour(QWidget* parent, Session* session)
{
    return configureTraceContour(parent, session, nullptr);
}

static std::optional<LastFilter> configureWind(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Soufflerie"));
    const Choice method = addChoice(dlg, QObject::tr("Méthode"), {QObject::tr("Vent"), QObject::tr("Bourrasque"), QObject::tr("Décalage")},
                                    static_cast<int>(remembered(QStringLiteral("windMethod"), 0)));
    const Choice direction = addChoice(dlg, QObject::tr("Direction"), {QObject::tr("De la droite"), QObject::tr("De la gauche")},
                                       static_cast<int>(remembered(QStringLiteral("windDirection"), 0)));
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
    resetsToFactory(dlg, {{method.buttons[0], 1}, {direction.buttons[0], 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Soufflerie"), [method, direction, seed] {
        const auto m = static_cast<img::WindMethod>(method.index());
        const bool fromRight = direction.index() == 0;
        const auto plain = [m, fromRight, seed](img::Rect frame) {
            return [=](Px& px, int w, int h, int x0, int y0) { img::wind(px, w, h, x0, y0, m, fromRight, seed, frame.translated(-x0, -y0)); };
        };
        const auto exact = [m, fromRight, seed](img::Rect frame) {
            return img::FilterExact{img::FilterSamples::Together, [=](Px& px, Px& black, const DocColor& c, int w, int h, int x0, int y0) {
                                        img::wind(px, black, c, w, h, x0, y0, m, fromRight, seed, frame.translated(-x0, -y0));
                                    }, {}};
        };
        if (m == img::WindMethod::Stagger) { // des lignes entières, de la sélection s'il y en a une
            Fn fn(plain({}), kLayer, exact({}));
            fn.atBounds = [plain](const img::FilterArea&, const img::Mask& sel) { return plain(sel.empty() ? img::Rect{} : sel.bounds()); };
            fn.exactAtBounds = [exact](const img::FilterArea&, const img::Mask& sel) { return exact(sel.empty() ? img::Rect{} : sel.bounds()); };
            return fn;
        }
        return scalable([plain, exact](double) { return Fn(plain({}), kLayer, exact({})); }, 41, kFullSizeOnly);
    }, layer, {method.group, direction.group});
    if (r) {
        remember(QStringLiteral("windMethod"), method.index());
        remember(QStringLiteral("windDirection"), direction.index());
    }
    return r;
}

std::optional<LastFilter> runWind(QWidget* parent, Session* session)
{
    return configureWind(parent, session, nullptr);
}

static std::optional<LastFilter> configureOilPaint(QWidget* parent, Session* session, FilterLayerEdit* layer)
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
    QDoubleSpinBox* angle = angleField(dlg, -180, 180, remembered(QStringLiteral("oilAngle"), -60));
    QDoubleSpinBox* shine = dlg.addSlider(QObject::tr("Brillance :"), 0, 10, remembered(QStringLiteral("oilShine"), 1), 1);
    QObject::connect(lighting, &QCheckBox::toggled, &dlg, [&](bool on) {
        angle->setEnabled(on);
        shine->setEnabled(on);
        dlg.changed();
    });
    angle->setEnabled(lighting->isChecked());
    shine->setEnabled(lighting->isChecked());
    resetsToFactory(dlg, {{stylization, 4}, {cleanliness, 5}, {scale, 1}, {bristle, 5}, {lighting, 1}, {angle, -60}, {shine, 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Peinture à l'huile"), [=] {
        img::OilSpec o;
        o.stylization = static_cast<float>(stylization->value());
        o.cleanliness = static_cast<float>(cleanliness->value());
        o.scale = static_cast<float>(scale->value());
        o.bristleDetail = static_cast<float>(bristle->value());
        o.lighting = lighting->isChecked();
        o.angle = static_cast<float>(angle->value());
        o.shine = static_cast<float>(shine->value());
        return scalable([o](double) {
            return Fn([o](img::FloatImage& px, int w, int h, int x0, int y0) { img::oilPaint(px, w, h, x0, y0, o); }, kLayer,
                      {img::FilterSamples::Together, [o](Px& px, Px& black, const DocColor& c, int w, int h, int x0, int y0) { img::oilPaint(px, black, c, w, h, x0, y0, o); }, {}});
        }, 64, kFullSizeOnly);
    }, layer, {stylization, cleanliness, scale, bristle, lighting, angle, shine});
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

std::optional<LastFilter> runOilPaint(QWidget* parent, Session* session)
{
    return configureOilPaint(parent, session, nullptr);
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
    resetsToFactory(dlg, {{type.buttons[0], 1}, {size, 30}, {depth, 30}, {mode.buttons[0], 1}, {solid, 0}, {mask, 0}});
    const auto r = runFilter(dlg, session, QObject::tr("Extrusion"), [=] {
        img::ExtrudeSpec e;
        e.pyramids = type.index() == 1;
        e.size = static_cast<float>(size->value());
        e.depth = static_cast<float>(depth->value());
        e.levelBased = mode.index() == 1;
        e.solidFront = solid->isChecked();
        e.maskIncomplete = mask->isChecked();
        e.seed = seed;
        return scalable([e](double scale) {
            img::ExtrudeSpec s = e;
            s.scale = static_cast<float>(scale);
            return Fn([s](img::FloatImage& px, int w, int h, int, int) { img::extrude(px, w, h, s); }, img::FilterReach::Canvas,
                      {img::FilterSamples::Together, [s](Px& px, Px& black, const DocColor& c, int w, int h, int, int) { img::extrude(px, black, c, w, h, s); }, {}});
        }, -1, 4 / size->value());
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

QByteArray encodeDenoisePreset(const img::DenoiseSpec& spec)
{
    QJsonArray channels;
    for (const auto& c : spec.rgb) channels.append(QJsonObject{{"strength", c.strength}, {"preserve", c.preserve}});
    const QJsonObject data{{"format", "imagine.denoise"}, {"version", 1}, {"advanced", spec.advanced}, {"jpeg", spec.jpeg},
                           {"strength", spec.strength}, {"preserve", spec.preserve}, {"color", spec.color}, {"sharpen", spec.sharpen},
                           {"rgb", channels}};
    return QJsonDocument(data).toJson();
}

std::optional<img::DenoiseSpec> decodeDenoisePreset(const QByteArray& data)
{
    if (data.size() > 65536) return std::nullopt;
    const auto o = QJsonDocument::fromJson(data).object();
    const auto rgb = o.value("rgb").toArray();
    if (o.value("format").toString() != "imagine.denoise" || o.value("version").toInt() != 1 || rgb.size() != 3 ||
        !o.value("advanced").isBool() || !o.value("jpeg").isBool()) return std::nullopt;
    img::DenoiseSpec d;
    d.advanced = o.value("advanced").toBool();
    d.jpeg = o.value("jpeg").toBool();
    const auto read = [](const QJsonObject& obj, const char* key, float& field, int high) {
        const int n = obj.value(QLatin1String(key)).toInt(-1);
        if (n < 0 || n > high) return false;
        field = float(n);
        return true;
    };
    if (!read(o, "strength", d.strength, 10) || !read(o, "preserve", d.preserve, 100) ||
        !read(o, "color", d.color, 100) || !read(o, "sharpen", d.sharpen, 100)) return std::nullopt;
    for (int i = 0; i < 3; ++i) {
        auto& c = d.rgb[size_t(i)];
        if (!read(rgb[i].toObject(), "strength", c.strength, 10) || !read(rgb[i].toObject(), "preserve", c.preserve, 100)) return std::nullopt;
    }
    return d;
}

static std::optional<LastFilter> configureReduceNoise(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    const auto title = QObject::tr("Réduction du bruit");
    AdjustDialog dlg(parent, session, title);
    auto* modes = new QWidget;
    auto* modesRow = new QHBoxLayout(modes);
    modesRow->setContentsMargins(0, 0, 0, 0);
    auto* basic = new QRadioButton(QObject::tr("De base"));
    auto* advanced = new QRadioButton(QObject::tr("Avancé"));
    advanced->setObjectName("denoiseAdvanced");
    basic->setChecked(true);
    const bool rgb = layer || (session->doc().color.format.mode == img::ColorMode::Rgb && !session->editingMask());
    advanced->setEnabled(rgb);
    if (!rgb) advanced->setToolTip(QObject::tr("Les réglages par couche nécessitent une image RVB."));
    modesRow->addWidget(basic);
    modesRow->addWidget(advanced);
    modesRow->addStretch();
    dlg.addRow(modes);
    auto* strength = dlg.addSlider(QObject::tr("Intensité :"), 0, 10, remembered("denoiseStrength", 6));
    auto* preserve = dlg.addSlider(QObject::tr("Conserver les détails (%) :"), 0, 100, remembered("denoisePreserve", 60));
    auto* color = dlg.addSlider(QObject::tr("Réduire le bruit de la couleur (%) :"), 0, 100, remembered("denoiseColor", 45));
    auto* sharpen = dlg.addSlider(QObject::tr("Accentuer les détails (%) :"), 0, 100, remembered("denoiseSharpen", 25));
    strength->setObjectName("denoiseStrength");
    preserve->setObjectName("denoisePreserve");
    color->setObjectName("denoiseColor");
    sharpen->setObjectName("denoiseSharpen");
    for (auto* field : {color, sharpen}) field->setProperty(ActionsPanel::kRecordedDecimals, 2); // PhotoCraft #31790
    auto* jpeg = new QCheckBox(QObject::tr("Supprimer l'artefact JPEG"));
    jpeg->setChecked(remembered("denoiseJpeg", 0) != 0);
    dlg.addRow(jpeg);
    QObject::connect(jpeg, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);

    auto* group = new QGroupBox(QObject::tr("Par couche"));
    auto* grid = new QGridLayout(group);
    grid->addWidget(new QLabel(QObject::tr("Intensité")), 0, 1);
    grid->addWidget(new QLabel(QObject::tr("Conserver les détails")), 0, 2);
    const QStringList names{QObject::tr("Rouge"), QObject::tr("Vert"), QObject::tr("Bleu")};
    std::array<QSpinBox*, 3> amount{}, keep{};
    for (size_t i = 0; i < 3; ++i) {
        grid->addWidget(new QLabel(names[int(i)]), int(i) + 1, 0);
        const auto field = [&](int col, int max, const QString& label) {
            auto* box = new WholeFilterField;
            box->setRange(0, max);
            box->setAccessibleName(names[int(i)] + " — " + label);
            box->setObjectName(QStringLiteral("denoise%1%2").arg(col == 1 ? "Amount" : "Keep").arg(int(i)));
            grid->addWidget(box, int(i) + 1, col);
            QObject::connect(box, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
            return box;
        };
        amount[i] = field(1, 10, QObject::tr("Intensité"));
        keep[i] = field(2, 100, QObject::tr("Conserver les détails"));
        keep[i]->setSuffix(" %");
        keep[i]->setValue(60);
    }
    dlg.addRow(group);
    group->hide();
    QObject::connect(advanced, &QRadioButton::toggled, group, &QWidget::setVisible);
    QObject::connect(advanced, &QRadioButton::toggled, &dlg, &AdjustDialog::changed);
    const auto read = [=] {
        img::DenoiseSpec d;
        d.strength = float(strength->value());
        d.preserve = float(preserve->value());
        d.color = float(color->value());
        d.sharpen = float(sharpen->value());
        d.jpeg = jpeg->isChecked();
        d.advanced = rgb && advanced->isChecked();
        for (size_t i = 0; i < 3; ++i) d.rgb[i] = {float(amount[i]->value()), float(keep[i]->value())};
        return d;
    };
    const auto assign = [=](const img::DenoiseSpec& d) {
        strength->setValue(d.strength);
        preserve->setValue(d.preserve);
        color->setValue(d.color);
        sharpen->setValue(d.sharpen);
        jpeg->setChecked(d.jpeg);
        for (size_t i = 0; i < 3; ++i) {
            amount[i]->setValue(int(d.rgb[i].strength));
            keep[i]->setValue(int(d.rgb[i].preserve));
        }
        (d.advanced && rgb ? advanced : basic)->setChecked(true);
    };
    if (rgb)
        if (auto d = decodeDenoisePreset(QSettings().value("filter/denoiseChannels").toByteArray())) {
            auto current = read();
            current.advanced = d->advanced;
            current.rgb = d->rgb;
            assign(current);
        }
    auto* presets = new QWidget;
    auto* row = new QHBoxLayout(presets);
    row->setContentsMargins(0, 0, 0, 0);
    auto* load = new QPushButton(QObject::tr("Charger…"));
    auto* save = new QPushButton(QObject::tr("Enregistrer une copie…"));
    load->setAutoDefault(false);
    save->setAutoDefault(false);
    row->addWidget(load);
    row->addWidget(save);
    dlg.addRow(presets);
    const auto types = QObject::tr("Réduction du bruit (*.json)");
    QObject::connect(load, &QPushButton::clicked, &dlg, [&] {
        const auto path = QFileDialog::getOpenFileName(&dlg, QObject::tr("Charger les paramètres"), {}, types);
        if (path.isEmpty()) return;
        QFile file(path);
        const auto preset = file.open(QIODevice::ReadOnly) ? decodeDenoisePreset(file.read(65537)) : std::nullopt;
        if (!preset) QMessageBox::warning(&dlg, title, QObject::tr("Paramètres de réduction du bruit illisibles."));
        else if (preset->advanced && !rgb) QMessageBox::warning(&dlg, title, advanced->toolTip());
        else assign(*preset);
    });
    QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
        auto path = QFileDialog::getSaveFileName(&dlg, QObject::tr("Enregistrer les paramètres"), {}, types);
        if (path.isEmpty()) return;
        const QString chosen = path;
        if (QFileInfo(path).suffix().isEmpty()) path += ".json";
        if (!mayReplace(&dlg, chosen, path)) return;
        QSaveFile file(path);
        const auto data = encodeDenoisePreset(read());
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
            QMessageBox::warning(&dlg, title, QObject::tr("Impossible d'écrire %1").arg(path));
    });
    if (layer) basic->setChecked(true); // Avancé n'est coché que si le calque l'est
    dlg.showPane(layer ? std::function<img::Document()>([layer] { return layer->before; }) : nullptr, true); // la boîte de Photoshop : l'aperçu à gauche
    dlg.resize(880, 550);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, title, [read] {
        const auto d = read();
        // Ses voisinages, de quelques pixels, suivent les intensités ; une image réduite a déjà perdu de son bruit
        return scalable([d](double scale) {
            img::DenoiseSpec s = d;
            const auto k = static_cast<float>(scale);
            for (float* v : {&s.strength, &s.color, &s.sharpen, &s.rgb[0].strength, &s.rgb[1].strength, &s.rgb[2].strength}) *v *= k;
            s.jpeg = d.jpeg && scale == 1;
            return Fn([s](img::FloatImage& px, int w, int h, int x0, int y0) { img::reduceNoise(px, w, h, x0, y0, s); }, kLayer,
                      {img::FilterSamples::Together, [s](Px& px, Px&, const DocColor& c, int w, int h, int x0, int y0) {
                           img::reduceNoise(px, w, h, x0, y0, s, c.format.mode == img::ColorMode::Lab);
                       }, img::ColorMode::Cmyk, {}, false, true});
        }, 50);
    }, layer, {strength, preserve, color, sharpen, jpeg, advanced, amount[0], keep[0], amount[1], keep[1], amount[2], keep[2]});
    if (r) {
        remember("denoiseStrength", strength->value());
        remember("denoisePreserve", preserve->value());
        remember("denoiseColor", color->value());
        remember("denoiseSharpen", sharpen->value());
        remember("denoiseJpeg", jpeg->isChecked() ? 1 : 0);
        if (rgb) remember("denoiseChannels", encodeDenoisePreset(read()));
    }
    return r;
}

std::optional<LastFilter> runReduceNoise(QWidget* parent, Session* session)
{
    return configureReduceNoise(parent, session, nullptr);
}

img::Layer beforeSmartFilters(const img::Layer& layer)
{
    auto placed = layer;
    if (layer.smart && layer.smart->filtersEnabled && !layer.smart->filters.empty()) {
        auto smart = std::make_shared<img::SmartObject>(*layer.smart);
        smart->filtersEnabled = false;
        placed.smart = std::move(smart);
        img::renderSmartObject(placed);
    }
    return placed;
}

namespace {

// Vignette de l'image où un clic ou un glisser place le centre du halo (croix)
class FlareCenter : public FilterCenter {
public:
    FlareCenter(const QImage& image, std::function<void()> moved)
        : FilterCenter(std::move(moved)), image_(image.scaled(300, 200, Qt::KeepAspectRatio, Qt::SmoothTransformation))
    {
        setObjectName(QStringLiteral("flareCenter"));
        setFixedSize(image_.isNull() ? QSize(300, 200) : image_.size());
        setCursor(Qt::CrossCursor);
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), Qt::black);
        p.drawImage(0, 0, image_);
        const QPointF c(center().x() * width(), center().y() * height());
        for (const auto& pen : {QPen(Qt::black, 3), QPen(Qt::white, 1)}) {
            p.setPen(pen);
            p.drawLine(c - QPointF(6, 0), c + QPointF(6, 0));
            p.drawLine(c - QPointF(0, 6), c + QPointF(0, 6));
        }
    }
    void mousePressEvent(QMouseEvent* e) override { place(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) place(e->position());
    }

private:
    void place(QPointF p) { setCenter(QPointF(p.x() / width(), p.y() / height())); }
    QImage image_;
};

} // namespace

std::optional<LastFilter> runLensFlare(QWidget* parent, Session* session)
{
    // La boîte de Photoshop : Luminosité, Centre du halo (vignette), Type d'objectif
    AdjustDialog dlg(parent, session, QObject::tr("Halo"));
    QDoubleSpinBox* brightness = dlg.addSlider(QObject::tr("Luminosité :"), 10, 300, remembered(QStringLiteral("flareBrightness"), 100), 0);
    brightness->setProperty("rangeAlert", QObject::tr("Halo")); // PhotoCraft #29854
    brightness->setProperty("rangeValue", true);
    brightness->setSuffix(QStringLiteral(" %"));
    // Sur un objet dynamique, le halo se place dans le contenu avant filtrage. Ne pas inclure
    // les autres calques ni les bords transparents du document dans la vignette.
    QImage preview;
    if (session->smartFilterTarget()) {
        const auto placed = beforeSmartFilters(*session->doc().activeLayer());
        const auto r = img::contentBounds(placed);
        if (!r.empty()) {
            const QSize size = QSize(r.w, r.h).scaled(300, 200, Qt::KeepAspectRatio).expandedTo({1, 1});
            preview = QImage(size, QImage::Format_RGBA8888);
            for (int y = 0; y < size.height(); ++y)
                for (int x = 0; x < size.width(); ++x) {
                    const auto p = placed.pixelAt(r.x + int((x + 0.5) * r.w / size.width()), r.y + int((y + 0.5) * r.h / size.height()));
                    preview.setPixelColor(x, y, QColor(p.r, p.g, p.b, p.a));
                }
        }
    } else preview = session->render();
    auto* center = new FlareCenter(preview, [&dlg] { dlg.changed(); });
    center->startAt({remembered(QStringLiteral("flareX"), 0.5), remembered(QStringLiteral("flareY"), 0.5)}); // PhotoCraft #30718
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
    center->record(dlg, QStringLiteral("flarePosition"));
    QObject::connect(lenses, &QButtonGroup::idToggled, &dlg, [&dlg](int, bool on) {
        if (on) dlg.changed();
    });
    resetsToFactory(dlg, {{brightness, 100}, {lenses->button(0), 1}}, [&dlg] { dlg.findChild<QLineEdit*>(QStringLiteral("flarePosition"))->setText(QStringLiteral("[0.5,0.5]")); });
    const auto r = runFilter(dlg, session, QObject::tr("Halo"), [=] {
        const float b = static_cast<float>(brightness->value());
        const QPointF c = center->center();
        const auto lens = static_cast<img::FlareLens>(std::max(lenses->checkedId(), 0));
        return scalable([b, c, lens, page = session->doc().bounds()](double scale) {
            const auto render = [b, c, lens, k = static_cast<float>(scale)](img::Rect bounds, img::FloatImage& px, int w, int h, int x0, int y0) {
                img::lensFlare(px, w, h, b, float(c.x()), float(c.y()), lens, bounds.translated(-x0, -y0), k);
            };
            Fn fn(std::bind_front(render, scaledRect(page, scale)), kLayer, kRgb);
            fn.atBounds = [render](const img::FilterArea& area, const img::Mask&) {
                return std::bind_front(render, area.content.empty() ? area.canvas : area.content);
            };
            return fn;
        }, 0);
    });
    if (r) {
        remember(QStringLiteral("flareBrightness"), brightness->value());
        remember(QStringLiteral("flareLens"), lenses->checkedId());
        remember(QStringLiteral("flareX"), center->center().x());
        remember(QStringLiteral("flareY"), center->center().y());
    }
    return r;
}

static QIcon blurShapeIcon(img::BlurShape shape)
{
    // La même empreinte que pour le calcul, réduite avec anticrénelage.
    const auto mask = img::blurShapeMask(30, shape);
    QImage icon(71, 71, QImage::Format_RGB32);
    icon.fill(qRgb(230, 230, 230));
    for (int y = 0; y < 61; ++y)
        for (int x = 0; x < 61; ++x)
            if (mask[size_t(y * 61 + x)] > 0) icon.setPixel(x + 5, y + 5, qRgb(40, 40, 40));
    return QIcon(QPixmap::fromImage(icon.scaled(32, 32, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)));
}

QString missingBlurShape(const std::vector<std::string>& values)
{
    for (const std::string& v : values) {
        const auto held = v.starts_with("l:[") ? QJsonDocument::fromJson(QByteArray::fromStdString(v.substr(2))).array() : QJsonArray();
        if (held.size() == 3 && held[1].toString().isEmpty() && !ShapeLibrary::instance().withId(held[2].toString().toStdString())) return held[held[0].toString().isEmpty() ? 2 : 0].toString();
    }
    return {};
}

std::optional<LastFilter> runShapeBlur(QWidget* parent, Session* session)
{
    // Formes analytiques de PhotoCraft puis formes personnalisées de la bibliothèque.
    AdjustDialog dlg(parent, session, QObject::tr("Flou de forme"));
    dlg.layout()->setSizeConstraint(QLayout::SetFixedSize);
    QDoubleSpinBox* radius = dlg.addSlider(QObject::tr("Rayon :"), 5, 1000, remembered(QStringLiteral("shapeBlurRadius"), 10), 0);
    radius->setSuffix(QObject::tr(" pixels"));
    radius->setProperty("rangeAlert", QObject::tr("Flou de forme")); // l'alerte porte le nom du filtre (PhotoCraft #31917)
    const QString savedName = QSettings().value(QStringLiteral("filter/shapeBlurShape")).toString();
    auto shape = std::make_shared<img::ShapePreset>(img::ShapePreset{QObject::tr("Cercle").toStdString(), *img::parseShape("O 50 50 50")});
    for (const img::ShapeGroup& g : ShapeLibrary::instance().groups())
        for (const img::ShapePreset& p : g.items)
            if (!savedName.isEmpty() && QString::fromStdString(p.name) == savedName) *shape = p;
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("shapeBlurPreset"));
    preset->setProperty("actionSkip", true);
    preset->setIconSize({28, 28});
    const QStringList names{QObject::tr("Cercle"), QObject::tr("Anneau"), QObject::tr("Carré"), QObject::tr("Losange"),
                            QObject::tr("Triangle"), QObject::tr("Hexagone"), QObject::tr("Étoile"), QObject::tr("Cœur"), QObject::tr("Croix")};
    const int custom = int(names.size());
    for (int i = 0; i < custom; ++i) preset->addItem(blurShapeIcon(img::BlurShape(i)), names[i]);
    preset->addItem(QObject::tr("Forme personnalisée"));
    const int last = QSettings().value(QStringLiteral("filter/shapeBlurPreset"), savedName.isEmpty() ? 0 : custom).toInt();
    preset->setCurrentIndex(std::clamp(last, 0, custom));
    dlg.addRow(QObject::tr("Forme :"), preset);
    auto* picker = new ShapePicker;
    picker->setObjectName(QStringLiteral("shapeBlurShapes"));
    picker->setMinimumHeight(180);
    auto* row = new QWidget;
    auto* fields = new QHBoxLayout(row);
    fields->setContentsMargins(0, 0, 0, 0);
    auto* sample = new QLabel;
    sample->setFixedSize(32, 32);
    sample->setObjectName(QStringLiteral("shapeBlurSample"));
    auto* current = new QLabel;
    current->setObjectName(QStringLiteral("shapeBlurName"));
    current->setTextFormat(Qt::PlainText);
    current->setWordWrap(true);
    current->setMaximumWidth(270);
    fields->addWidget(sample);
    fields->addWidget(current, 1);
    dlg.addRow(row);
    dlg.addRow(picker);
    // Garder le tracé avec l'action et le filtre, y compris si la forme est ensuite renommée ou supprimée.
    auto* state = new QLineEdit(&dlg);
    state->setObjectName(QStringLiteral("shapeBlurPath"));
    state->setMaxLength(16 * 1024 * 1024);
    state->hide();
    const auto sync = [=] {
        const QSignalBlocker block(state);
        const int index = preset->currentIndex();
        row->setVisible(index == custom);
        picker->setVisible(index == custom);
        if (index != custom) {
            state->setText(QString::fromUtf8(QJsonDocument(QJsonArray{index}).toJson(QJsonDocument::Compact)));
            return;
        }
        sample->setPixmap(shapeIcon(shape->path, {32, 32}).pixmap(32, 32));
        const auto name = QString::fromStdString(shape->name);
        current->setText(name);
        const auto bytes = img::encodePath(shape->path);
        const auto path = QByteArray::fromRawData(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())).toBase64();
        QJsonArray held{name, QString::fromLatin1(path)};
        if (!shape->id.empty()) held.append(QString::fromStdString(shape->id));
        state->setText(QString::fromUtf8(QJsonDocument(held).toJson(QJsonDocument::Compact)));
    };
    sync();
    QObject::connect(preset, &QComboBox::currentIndexChanged, &dlg, [&dlg, sync] {
        sync();
        dlg.layout()->activate();
        dlg.changed();
    });
    const auto choose = [&dlg, shape, sync, preset, custom](const img::ShapePreset& p) {
        *shape = p;
        const QSignalBlocker block(preset);
        preset->setCurrentIndex(custom);
        sync();
        dlg.layout()->activate();
        dlg.changed();
    };
    resetsToOpening(dlg); // la forme aussi (PhotoCraft #31918)
    QObject::connect(picker, &ShapePicker::chosen, &dlg, choose);
    QObject::connect(state, &QLineEdit::textChanged, &dlg, [choose, sync, preset, custom](const QString& text) {
        const auto v = QJsonDocument::fromJson(text.toUtf8()).array();
        if (v.size() == 1 && v[0].toInt(-1) >= 0 && v[0].toInt(-1) < custom) {
            preset->setCurrentIndex(v[0].toInt());
            return;
        }
        // Une forme de Photoshop, d'après son seul identifiant
        if (const img::ShapePreset* named = v.size() == 3 && v[1].toString().isEmpty() ? ShapeLibrary::instance().withId(v[2].toString().toStdString()) : nullptr) {
            choose(img::ShapePreset(*named));
            return;
        }
        if ((v.size() == 2 || v.size() == 3) && v[0].isString() && v[1].isString()) {
            const auto decoded = QByteArray::fromBase64(v[1].toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
            const auto path = img::decodePath({reinterpret_cast<const uint8_t*>(decoded.constData()), size_t(decoded.size())});
            if (path && !path->empty()) {
                choose({v[0].toString().toStdString(), *path, v[2].toString().toStdString()});
                return;
            }
        }
        sync();
    });
    const auto r = runFilter(dlg, session, QObject::tr("Flou de forme"), [radius, shape, preset, custom] {
        const float rad = static_cast<float>(radius->value());
        if (preset->currentIndex() != custom) {
            const auto builtin = img::BlurShape(preset->currentIndex());
            return scalable([rad, builtin](double scale) {
                return Fn([r = rad * static_cast<float>(scale), builtin](img::FloatImage& px, int w, int h, int, int) { img::shapeBlur(px, w, h, r, builtin); }, kLayer, kChannels);
            }, static_cast<int>(std::ceil(rad)) + 1, 2.0 / rad);
        }
        const img::Path path = shape->path;
        return scalable([rad, path](double scale) {
            return Fn([r = rad * static_cast<float>(scale), path](img::FloatImage& px, int w, int h, int, int) { img::shapeBlur(px, w, h, r, path); }, kLayer, kChannels);
        }, static_cast<int>(std::ceil(rad)) + 1, 2.0 / rad);
    });
    if (r) {
        remember(QStringLiteral("shapeBlurRadius"), radius->value());
        remember(QStringLiteral("shapeBlurPreset"), preset->currentIndex());
        if (preset->currentIndex() == custom)
            QSettings().setValue(QStringLiteral("filter/shapeBlurShape"), QString::fromStdString(shape->name));
    }
    return r;
}

static bool sameDepthSource(const img::Document& doc, const img::DepthLink& a, const img::DepthLink& b)
{
    if (a.source != b.source || a.source == img::DepthLink::Source::Frozen) return false;
    return a.source == img::DepthLink::Source::Mask ? a.layer == b.layer : img::depthChannel(doc, a) == img::depthChannel(doc, b);
}

static std::optional<LastFilter> configureLensBlur(QWidget* parent, Session* session, CanvasWidget* view, FilterLayerEdit* layer)
{
    // La boîte de Photoshop, dans son ordre : Aperçu, Carte de profondeur (Source, Distance focale du flou,
    // Inverser), Ouverture (Forme, Rayon, Courbure de la lame, Rotation), Spéculaires (Luminosité, Seuil), Bruit
    // (Quantité, Répartition, Monochromatique)
    AdjustDialog dlg(parent, session, QObject::tr("Flou de l'objectif"));
    const img::Document& doc = session->doc();
    // Garder les tuiles d'origine. Une seule carte à la fois est dépliée, à sa précision native.
    const auto original = session->paintTargetBeforePreview();
    std::vector<std::pair<QString, img::LayerMask>> maps;
    // Un calque de filtre suit sa carte, tant qu'elle est dans le document : une couche alpha, son masque ou celui d'un autre calque
    std::vector<std::shared_ptr<const img::DepthLink>> links;
    if (layer) {
        const img::Document& in = layer->trial;
        const img::Layer& own = in.layer(layer->index);
        const std::shared_ptr<const img::DepthLink> now = layer->filter.depth;
        const auto add = [&](const QString& name, img::DepthLink::Source from, const std::string& channel, uint64_t uid) {
            if (auto link = img::depthLink(in, from, channel, uid, own.x, own.y)) {
                if (now && sameDepthSource(in, *link, *now)) link = now; // la même : rien ne change
                maps.emplace_back(name, link->values);
                links.push_back(std::move(link));
            }
        };
        const auto usable = [](const img::Layer& l) { return l.mask && !img::hasDynamicMask(l); };
        if (usable(own)) add(QObject::tr("Masque de fusion"), img::DepthLink::Source::Mask, {}, own.uid);
        for (const img::AlphaChannel& c : in.channels)
            if (!c.quickMask) add(QString::fromStdString(c.name), img::DepthLink::Source::Alpha, c.name, 0);
        for (int i = in.layerCount() - 1; i >= 0; --i)
            if (const img::Layer& l = in.layer(i); i != layer->index && usable(l)) add(QObject::tr("Masque du calque « %1 »").arg(QString::fromStdString(l.name)), img::DepthLink::Source::Mask, {}, l.uid);
        if (now && std::ranges::find(links, now) == links.end()) {
            img::LayerMask shown(0); // à la place où le calque la lit
            img::writeCoverage(shown.pixels, in.color.format.sample, in.bounds(), now->read(in.bounds(), own.x, own.y).data());
            maps.emplace_back(QObject::tr("Dernière carte lue"), std::move(shown));
            links.push_back(now);
        }
    } else {
        if (const img::Layer* l = doc.activeLayer(); l && l->mask) maps.emplace_back(QObject::tr("Masque de fusion"), img::mergedMask(*l->mask, doc.bounds()));
        for (const img::AlphaChannel& c : doc.channels) maps.emplace_back(QString::fromStdString(c.name), c.plane);
    }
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
    speed->setVisible(!layer); // l'aperçu d'un calque suit déjà le zoom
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
        if (src <= 0) dlg.centerPane(p); // sans carte de profondeur, un clic place l'aperçu
        if (src <= 0 || !doc.bounds().contains(p.x(), p.y())) return;
        float depth = 0;
        if (src == 1 && layer) {
            img::Document below = layer->trial;
            below.layer(layer->index).visible = false;
            uint8_t px[4] = {};
            below.composite({p.x(), p.y(), 1, 1}, px, 4);
            depth = px[3] / 255.f;
        } else if (src == 1) {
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
        if (pick) imagepick::setPlainCursor(pick, on ? QCursor(Qt::CrossCursor) : AdjustDialog::locatorCursor());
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
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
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
        const auto make = [](const img::LensSpec& l, std::shared_ptr<const std::vector<float>> map) {
            return Fn([l, map](img::FloatImage& px, int w, int h, int x0, int y0) { img::lensBlur(px, w, h, x0, y0, l, map.get()); }, map ? img::FilterReach::Canvas : kLayer,
                      {img::FilterSamples::Together, [l, map](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int x0, int y0) {
                           img::lensBlur(px, black, c.format, w, h, x0, y0, l, map.get());
                       }});
        };
        // La carte couvre l'image entière : la partie visible ne se calcule seule que sans elle
        return make(l, map).withPartial(map ? -1 : 2 * static_cast<int>(std::ceil(l.radius)) + 4, [=, width = doc.width(), height = doc.height()](double scale) {
            img::LensSpec s = l;
            s.previewStep = 1;
            s.radius *= static_cast<float>(scale);
            s.noise *= static_cast<float>(scale);
            if (!map || scale >= 1) return make(s, map);
            const int step = static_cast<int>(std::lround(1 / scale)), w = (width + step - 1) / step, h = (height + step - 1) / step;
            auto small = std::make_shared<std::vector<float>>(static_cast<size_t>(w) * static_cast<size_t>(h));
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) (*small)[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = (*map)[static_cast<size_t>(y) * static_cast<size_t>(step) * static_cast<size_t>(width) + static_cast<size_t>(x) * static_cast<size_t>(step)];
            return make(s, small);
        });
    };
    dlg.setPreviewFilter([&] { return makeFilter(session, build(true)); });
    if (layer) {
        layer->loaded = [&] {
            if (!layer->filter.depth) return;
            source->setCurrentIndex(2 + static_cast<int>(std::ranges::find(links, layer->filter.depth) - links.begin()));
        };
        layer->settled = [&] {
            const int src = source->currentIndex();
            layer->filter.depth = src >= 2 ? links[static_cast<size_t>(src - 2)] : nullptr;
            layer->filter.more[1] = static_cast<float>(std::min(src, 2));
        };
    }
    resetsToFactory(dlg, {{source, 0}, {focal, 0}, {invert, 0}, {shape, 3}, {radius, 15}, {curvature, 0}, {rotation, 0}, {brightness, 0}, {threshold, 255},
                          {noise, 0}, {uniform, 1}, {mono, 0}});
    const auto r = runFilter(dlg, session, QObject::tr("Flou de l'objectif"), [&] { return build(false); }, layer,
                             {radius, shape, curvature, rotation, source, focal, invert, brightness, threshold, noise, gaussian, mono});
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

std::optional<LastFilter> runLensBlur(QWidget* parent, Session* session, CanvasWidget* view)
{
    return configureLensBlur(parent, session, view, nullptr);
}

struct LastDisplacement {
    // Les filtres dynamiques ne gardent que les couches de déplacement. Sur un calque ordinaire,
    // le calcul garde toute la précision, y compris avec une carte de 16 ou 32 bits.
    struct Map {
        img::FloatImage pixels;
        std::shared_ptr<const img::DisplaceMap> embedded;
        int w = 0, h = 0;
        bool levels = false;
        std::optional<img::Displacement> linked; // prise dans le document : son lien, et sa carte dans embedded
        explicit Map(std::shared_ptr<const img::DisplaceMap> saved) : embedded(std::move(saved)) {}
        explicit Map(const img::Displacement& d) : embedded(img::displacementMap(d)), linked(d) {}
        Map(const img::Document& doc, bool smart)
            : w(doc.width()), h(doc.height()), levels(doc.color.format.sample == img::SampleType::U8)
        {
            if (!smart) {
                pixels.resize(size_t(w) * h * 4);
                const int rows = std::max(1, (1 << 22) / w);
                for (int y = 0; y < h; y += rows) read(doc, {0, y, w, std::min(h - y, rows)}, pixels.data() + size_t(y) * w * 4);
            }
            if (!img::DisplaceMap::fits(w, h)) return;
            auto data = std::make_shared<img::DisplaceMap>();
            data->w = w;
            data->h = h;
            for (auto& plane : data->planes) plane.resize(size_t(w) * h);
            // Petites bandes pour ne pas allouer l’image complète en flottants lors de l’incorporation.
            const int rows = std::clamp(65536 / w, 1, h);
            img::FloatImage strip(smart ? size_t(w) * rows * 4 : 0);
            for (int y = 0; y < h; y += rows) {
                const int n = std::min(h - y, rows);
                const size_t start = size_t(y) * w;
                if (smart) read(doc, {0, y, w, n}, strip.data());
                const float* src = smart ? strip.data() : pixels.data() + start * 4;
                for (size_t i = 0; i < size_t(n) * w; ++i)
                    for (size_t c = 0; c < 2; ++c) {
                        const float v = src[i * 4 + c];
                        data->planes[c][start + i] = std::isfinite(v) ? uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255)) : 0;
                    }
            }
            embedded = std::move(data);
        }
        // Les deux couches qui décalent, comme PhotoCraft (map_from_document) : rouge et vert ; en CMJN, cyan et magenta inversés ;
        // en Lab, L et a. Les zones vides comptent pour du blanc ; en 8 bits, un mélange s'arrondit au niveau, comme une carte
        // incorporée
        static void read(const img::Document& doc, img::Rect r, float* out)
        {
            const img::PixelFormat f = doc.color.format;
            const bool cmyk = f.mode == img::ColorMode::Cmyk, lab = f.mode == img::ColorMode::Lab, levels = f.sample == img::SampleType::U8;
            const size_t count = size_t(r.w) * r.h, n = cmyk || lab ? size_t(f.channels()) : 4;
            img::FloatImage own(cmyk || lab ? count * n : 0);
            float* px = own.empty() ? out : own.data();
            if (own.empty()) doc.compositeNative(r, px);
            else doc.compositeChannels(r, px, false);
            const float neutral = levels ? 128 / 255.f : .5f; // a sans couleur : le zéro de la carte, à sa profondeur
            for (size_t i = 0; i < count; ++i) {
                const float* p = px + i * n;
                const float a = p[n - 1];
                const auto over = [&](float v, float white) {
                    if (a >= 1) return v;
                    const float mixed = v * a + white * (1 - a);
                    return levels ? std::round(mixed * 255) / 255 : mixed;
                };
                const float across = over(cmyk ? 1 - p[0] : p[0], 1);
                const float down = cmyk ? over(1 - p[1], 1) : lab ? over(p[1] + neutral - 128 / 255.f, neutral) : over(p[1], 1);
                float* o = out + i * 4;
                o[0] = across;
                o[1] = down;
                o[2] = 0;
                o[3] = 1;
            }
        }
        // Le réglage du filtre, avec cette carte
        img::Displacement with(int horizontal, int vertical, bool stretch, bool wrap) const
        {
            if (!linked) return {embedded, horizontal, vertical, stretch, wrap};
            img::Displacement d = *linked;
            d.horizontal = horizontal;
            d.vertical = vertical;
            d.stretch = stretch;
            d.wrap = wrap;
            return d;
        }
    };
    std::shared_ptr<const Map> map;
    img::Displacement settings;
};

namespace {

using MapPtr = std::shared_ptr<const LastDisplacement::Map>;

// Le cadre où la carte s'étire sans sélection : ce que le filtre lit du calque
img::Rect displacePage(Session* session)
{
    const img::Plane* target = session->paintTarget();
    return target ? session->doc().bounds().united(img::contentBounds(*target)) : session->doc().bounds();
}

Fn displaceFn(const img::Rect& page, const MapPtr& map, const img::Displacement& settings)
{
    // free : le cadre sans sélection ; vide, l'image reçue
    const auto make = [=](double scale, img::Rect free) {
        const auto render = [=, k = static_cast<float>(scale)](img::Rect frame, img::FloatImage& px, int w, int h, int x0, int y0) {
            const img::Rect over = frame.empty() ? img::Rect{0, 0, w, h} : frame.translated(-x0, -y0);
            if (settings.link) {
                if (map->embedded)
                    img::displacePlaced(px, w, h, over, scaledRect(settings.link->frame, scale).translated(-x0, -y0), *map->embedded, float(settings.horizontal),
                                        float(settings.vertical), settings.wrap, k);
            } else if (map->pixels.empty()) img::displace(px, w, h, over, settings, k);
            else img::displace(px, w, h, over, float(settings.horizontal), float(settings.vertical), settings.stretch, settings.wrap,
                               map->pixels, map->w, map->h, map->levels, k);
        };
        Fn fn(std::bind_front(render, free), img::FilterReach::Source, kChannels);
        fn.atBounds = [render, free](const img::FilterArea& area, const img::Mask& sel) {
            return std::bind_front(render, sel.empty() ? free : sel.bounds().intersected(area.canvas));
        };
        return fn;
    };
    Fn fn = make(1, {});
    if (settings.map || settings.link) fn.displacement = settings;
    const int most = std::max(std::abs(settings.horizontal), std::abs(settings.vertical));
    return std::move(fn).withPartial(settings.wrap ? -1 : most * 128 / 100 + 3, [=](double scale) { return make(scale, scaledRect(page, scale)); });
}

// Dernier filtre : la carte du document où on le reprend, si son calque y est ; sinon celle d'alors
Fn renewedDisplace(Session* session, const MapPtr& map, const img::Displacement& settings)
{
    const img::Document& doc = session->doc();
    const img::DisplaceLink& link = *settings.link;
    const bool smart = session->smartFilterPending();
    if (link.source != img::DisplaceLink::Source::Frozen && img::displaceRefusal(doc, smart ? doc.active() : -1, link.source, link.layer).empty())
        if (auto now = img::displaceLink(doc, doc.active(), link.source, link.layer)) {
            img::Displacement d = settings;
            d.map.reset();
            d.link = std::move(now);
            const auto fresh = std::make_shared<LastDisplacement::Map>(d);
            if (fresh->embedded) return displaceFn(displacePage(session), fresh, d);
        }
    img::Displacement d = settings;
    d.link->source = img::DisplaceLink::Source::Frozen;
    d.link->layer = 0;
    return displaceFn(displacePage(session), map, d);
}

// Les calques du document qui peuvent servir de carte, de haut en bas, avec leur clé et la raison d'un refus
struct LayerChoice {
    DisplaceLayer layer;
    QString label, key, refusal;
};
std::vector<LayerChoice> displaceLayers(const img::Document& doc, int target)
{
    std::vector<LayerChoice> out;
    const auto add = [&](img::DisplaceLink::Source source, uint64_t uid, const QString& label, const QString& key) {
        out.push_back({{source, uid}, label, key, QString::fromStdString(img::displaceRefusal(doc, target, source, uid))});
    };
    add(img::DisplaceLink::Source::Below, 0, QObject::tr("Ce qui se trouve sous le calque"), QStringLiteral("below"));
    std::map<QString, int> seen;
    for (int i = doc.layerCount() - 1; i >= 0; --i) {
        const img::Layer& l = doc.layer(i);
        if (!img::canMapDisplacement(l) || i == target) continue;
        QString path = QString::fromStdString(l.name);
        for (int g = doc.parentOf(i); g >= 0; g = doc.parentOf(g)) path.prepend(QString::fromStdString(doc.layer(g).name) + QLatin1Char('\t'));
        QString key = QStringLiteral("layer:") + path;
        if (const int n = seen[path]++) key += QStringLiteral("\t\t%1").arg(n + 1); // le deuxième du même nom au même endroit
        add(img::DisplaceLink::Source::Layer, l.uid, QString(doc.depth(i) * 4, QChar::Nbsp) + (l.group ? QObject::tr("Groupe « %1 »") : QObject::tr("Calque « %1 »")).arg(QString::fromStdString(l.name)), key);
    }
    return out;
}

void addLayerChoice(QComboBox* list, const LayerChoice& c)
{
    list->addItem(c.label);
    const int at = list->count() - 1;
    list->setItemData(at, c.key, kRecordedKeyRole);
    if (c.refusal.isEmpty()) return;
    list->setItemData(at, c.refusal, Qt::ToolTipRole);
    if (auto* model = qobject_cast<QStandardItemModel*>(list->model())) model->item(at)->setEnabled(false);
}

QComboBox* displaceSourceList()
{
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("displaceSource"));
    source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source->setMinimumContentsLength(28);
    return source;
}

QString missingLayer(const QComboBox* source)
{
    const QString missing = source->property(kRecordedMissing).toString().section(QLatin1Char(':'), 1).replace(QLatin1Char('\t'), QStringLiteral(" › "));
    return QObject::tr("Le calque « %1 » de la carte de déplacement est introuvable dans ce document.").arg(missing);
}

} // namespace

static std::optional<LastFilter> runDisplaceWith(QWidget* parent, Session* session, const std::vector<DisplaceSource>& sources,
                                                 const std::function<bool(img::Document&)>& choose, const std::shared_ptr<const LastDisplacement>& previous,
                                                 const std::optional<DisplaceLayer>& only)
{
    // La boîte de Photoshop : Echelle horizontale et verticale, Carte de déplacement (Adapter, Juxtaposer),
    // Zones non définies (Boucler, Répéter les pixels de bord)
    AdjustDialog dlg(parent, session, QObject::tr("Dispersion"));
    QDoubleSpinBox* sx = dlg.addSlider(QObject::tr("Echelle horizontale (%) :"), -999, 999, remembered(QStringLiteral("displaceX"), 10), 0);
    QDoubleSpinBox* sy = dlg.addSlider(QObject::tr("Echelle verticale (%) :"), -999, 999, remembered(QStringLiteral("displaceY"), 10), 0);
    for (QDoubleSpinBox* f : {sx, sy}) {
        f->setProperty("rangeAlert", QObject::tr("Dispersion"));
        f->setProperty("rangeValue", true);
    }
    const Choice fit = addChoice(dlg, QObject::tr("Carte de déplacement"), {QObject::tr("Adapter"), QObject::tr("Juxtaposer")},
                                 static_cast<int>(remembered(QStringLiteral("displaceTile"), 0)));
    const Choice undefined = addChoice(dlg, QObject::tr("Zones non définies"), {QObject::tr("Boucler"), QObject::tr("Répéter les pixels de bord")},
                                       static_cast<int>(remembered(QStringLiteral("displaceRepeat"), 1)));
    QComboBox* const source = displaceSourceList();
    const auto settings = previous ? std::optional(previous->settings) : session->editedDisplacement();
    const auto stored = settings && (settings->map || settings->link) ? settings : std::nullopt;
    const bool smart = session->smartFilterPending();
    const int active = session->doc().active();
    // Un objet dynamique garde le lien : il ne peut pas dépendre de lui-même. Sur des pixels, la carte est lue une fois
    std::vector<LayerChoice> layers = displaceLayers(session->doc(), smart ? active : -1);
    if (only) {
        std::erase_if(layers, [&](const LayerChoice& c) { return c.layer.source != only->source || c.layer.layer != only->layer; });
        if (layers.empty() || !layers[0].refusal.isEmpty()) {
            QMessageBox::warning(parent, QObject::tr("Imagine"),
                                 layers.empty() ? QObject::tr("Ce calque ne peut pas servir de carte de déplacement.") : layers[0].refusal);
            return std::nullopt;
        }
    }
    // Le lien encore vivant du réglage modifié : son calque est choisi dans la liste, avec la carte qu'il montre déjà
    const auto followed = std::ranges::find_if(layers, [&](const LayerChoice& c) {
        return settings && settings->link && c.refusal.isEmpty() && c.layer.source == settings->link->source &&
               (c.layer.source == img::DisplaceLink::Source::Below || c.layer.layer == settings->link->layer);
    });
    const bool keepsLink = !previous && followed != layers.end();
    const bool first = !only && (previous || (stored && !keepsLink)); // le premier élément est la carte du réglage
    if (first)
        source->addItem(previous                 ? QObject::tr("Carte précédente")
                        : stored && stored->link ? QObject::tr("Carte figée du dernier calque")
                                                 : QObject::tr("Carte incorporée"));
    if (settings) {
        sx->setValue(settings->horizontal);
        sy->setValue(settings->vertical);
        fit.buttons[settings->stretch ? 0 : 1]->setChecked(true);
        undefined.buttons[settings->wrap ? 0 : 1]->setChecked(true);
    }
    for (const auto& entry : sources) source->addItem(entry.name);
    const int firstLayer = source->count();
    for (const LayerChoice& c : layers) addLayerChoice(source, c);
    if (only) source->setItemData(0, {}, kRecordedKeyRole);
    if (followed != layers.end() && !only) source->setCurrentIndex(firstLayer + static_cast<int>(followed - layers.begin()));
    dlg.addRow(QObject::tr("Source de la carte :"), source);
    const auto showFit = [&] {
        fit.group->setEnabled(source->currentIndex() < firstLayer && !(first && source->currentIndex() == 0 && stored && stored->link)); // posée sur la zone de travail
    };
    showFit();
    resetsToOpening(dlg); // PhotoCraft #29516
    QObject::connect(source, &QComboBox::currentIndexChanged, &dlg, [&] {
        showFit();
        dlg.changed();
    });

    using Map = LastDisplacement::Map;
    const img::Rect page = displacePage(session);
    const auto filter = [&](const MapPtr& map) {
        return displaceFn(page, map, map->with(int(sx->value()), int(sy->value()), fit.index() == 0, undefined.index() == 0));
    };
    MapPtr map;
    int loaded = -2;
    const auto selectedMap = [&] {
        const int i = source->currentIndex();
        if (loaded == i) return;
        // La cible elle-même peut servir de carte. Repartir des pixels d'origine.
        dlg.hidePreview();
        map = nullptr;
        if (i >= firstLayer) {
            const LayerChoice& c = layers[static_cast<size_t>(i - firstLayer)];
            if (keepsLink && c.key == followed->key) map = std::make_shared<Map>(*settings);
            else if (c.refusal.isEmpty())
                if (auto link = img::displaceLink(session->doc(), active, c.layer.source, c.layer.layer))
                    map = std::make_shared<Map>(img::Displacement{nullptr, 0, 0, true, false, std::move(link)});
        } else if (previous && i == 0) {
            map = previous->map;
            // Une cible dynamique emploie les deux couches incorporées, comme à la réouverture du PSD.
            if (smart && map->embedded && !map->pixels.empty()) map = std::make_shared<Map>(map->embedded);
            if (map->linked) {
                auto frozen = std::make_shared<Map>(*map);
                frozen->linked->link->source = img::DisplaceLink::Source::Frozen;
                frozen->linked->link->layer = 0;
                map = std::move(frozen);
            }
        } else if (first && i == 0) {
            map = stored->link ? std::make_shared<Map>(*stored) : std::make_shared<Map>(stored->map);
        } else if (i >= 0) {
            if (const auto* doc = sources.at(size_t(i - (first ? 1 : 0))).doc) map = std::make_shared<Map>(*doc, smart);
        }
        loaded = i;
    };
    dlg.setFilter([&] { return makeFilter(session, filter(map)); });
    dlg.setLiveFilter([&] { return liveFilter(session, filter(map)); });
    dlg.setOwnPreview(nullptr, [&](bool shown) {
        selectedMap();
        const bool available = map && (!smart || map->embedded);
        dlg.setPreviewAvailable(available);
        if (available && shown) dlg.previewNow();
        else dlg.hidePreview();
    });
    const QString label = QObject::tr("Dispersion");
    dlg.showPane();
    const bool accepted = dlg.run(label);
    session->endPreview(false, label);
    if (!accepted) return std::nullopt;
    selectedMap(); // un choix validé au clavier peut encore attendre sa mise à jour
    const int chosen = source->currentIndex();
    if (chosen < 0 || (chosen >= firstLayer && !map)) {
        QMessageBox::warning(parent, QObject::tr("Imagine"), chosen < 0 ? missingLayer(source) : layers[static_cast<size_t>(chosen - firstLayer)].refusal);
        return std::nullopt;
    }
    if (!map) {
        img::Document doc;
        if (!choose || !choose(doc)) return std::nullopt;
        map = std::make_shared<Map>(doc, smart);
    }
    if (smart && !map->embedded) {
        QMessageBox::warning(parent, QObject::tr("Imagine"), QObject::tr("La carte de déplacement dépasse la limite de 16 777 216 pixels des filtres dynamiques."));
        return std::nullopt;
    }
    const Fn fn = filter(map);
    if (!session->applyFilterNow(makeFilter(session, fn), label, false, fn.displacement)) return std::nullopt;
    remember(QStringLiteral("displaceX"), sx->value());
    remember(QStringLiteral("displaceY"), sy->value());
    remember(QStringLiteral("displaceTile"), fit.index());
    remember(QStringLiteral("displaceRepeat"), undefined.index());
    LastFilter last{label, fn};
    const img::Displacement made = map->with(int(sx->value()), int(sy->value()), fit.index() == 0, undefined.index() == 0);
    last.displacement = std::make_shared<LastDisplacement>(map, made);
    if (made.link) last.renew = [map, made](Session* s) { return renewedDisplace(s, map, made); };
    return last;
}

std::optional<LastFilter> runDisplace(QWidget* parent, Session* session, const std::vector<DisplaceSource>& sources,
                                      const std::function<bool(img::Document&)>& choose, std::shared_ptr<const LastDisplacement> previous)
{
    if (sources.empty()) return std::nullopt;
    return runDisplaceWith(parent, session, sources, choose, previous, {});
}

std::optional<LastFilter> runDisplaceLayer(QWidget* parent, Session* session, const DisplaceLayer& only)
{
    return runDisplaceWith(parent, session, {}, {}, {}, only);
}

// Calque de filtre : ses pixels sont ceux du dessous, sa carte aussi, ou bien un calque du document. Ni Adapter ni Juxtaposer
// (la carte couvre la zone de travail), et les bords sont répétés. Rend la raison d'un refus, à dire une fois la boîte détruite :
// son aperçu ne vit que pendant edit.run
static QString configureDisplaceLayer(QWidget* parent, Session* session, FilterLayerEdit& edit)
{
    AdjustDialog dlg(parent, session, QObject::tr("Dispersion"));
    QDoubleSpinBox* sx = dlg.addSlider(QObject::tr("Echelle horizontale (%) :"), -999, 999, remembered(QStringLiteral("displaceX"), 10), 0);
    QDoubleSpinBox* sy = dlg.addSlider(QObject::tr("Echelle verticale (%) :"), -999, 999, remembered(QStringLiteral("displaceY"), 10), 0);
    for (QDoubleSpinBox* f : {sx, sy}) {
        f->setProperty("rangeAlert", QObject::tr("Dispersion"));
        f->setProperty("rangeValue", true);
    }
    QComboBox* const source = displaceSourceList();
    const auto kept = edit.filter.displacement; // rechoisir son calque garde le réglage tel quel
    std::vector<LayerChoice> layers = displaceLayers(edit.trial, edit.index);
    layers.front().refusal.clear(); // le dessous est l'image reçue : aucun lien, rien ne peut tourner en rond
    const auto followed = std::ranges::find_if(layers, [&](const LayerChoice& c) {
        return kept ? c.layer.source == kept->link->source && c.layer.layer == kept->link->layer && c.refusal.isEmpty() : c.layer.source == img::DisplaceLink::Source::Below;
    });
    const int firstLayer = followed == layers.end() ? 1 : 0;
    if (firstLayer) source->addItem(QObject::tr("Carte figée du dernier calque"));
    for (const LayerChoice& c : layers) addLayerChoice(source, c);
    if (!firstLayer) source->setCurrentIndex(static_cast<int>(followed - layers.begin()));
    dlg.addRow(QObject::tr("Source de la carte :"), source);

    const auto choose = [&] {
        const int i = source->currentIndex();
        if (i < 0) return;
        const LayerChoice* c = i < firstLayer ? nullptr : &layers[static_cast<size_t>(i - firstLayer)];
        if (!c || (followed != layers.end() && c->key == followed->key)) edit.filter.displacement = kept;
        else if (c->layer.source == img::DisplaceLink::Source::Below) edit.filter.displacement = nullptr;
        else if (c->refusal.isEmpty())
            if (auto link = img::displaceLink(edit.trial, edit.index, c->layer.source, c->layer.layer))
                edit.filter.displacement = std::make_shared<const img::Displacement>(img::Displacement{nullptr, 0, 0, true, false, std::move(link)});
    };
    QObject::connect(source, &QComboBox::currentIndexChanged, &dlg, [&] {
        choose();
        dlg.changed();
    });
    const img::SampleType sample = edit.trial.color.format.sample;
    const img::Layer& layer = edit.trial.layer(edit.index);
    edit.run(dlg, [&] {
        // La boîte ne calcule rien : le calque lui-même le fait, sur la partie demandée
        const int reach = img::FilterLayer{img::FilterLayer::Kind::Displace, {static_cast<float>(sx->value()), static_cast<float>(sy->value())}}.reach();
        return scalable([filter = edit.filter, sample, x = layer.x, y = layer.y](double scale) {
            const img::FilterLayer small = scale == 1 ? filter : filter.reduced(scale);
            return Fn([small, sample, x = static_cast<int>(std::lround(x * scale)), y = static_cast<int>(std::lround(y * scale))](img::FloatImage& px, int w, int h, int x0, int y0) {
                small.apply(px, {x0, y0, w, h}, sample, x, y);
            }, kLayer, kChannels);
        }, reach);
    }, {sx, sy});
    if (!edit.accepted) return {};
    // Une action peut nommer un calque absent, ou qui dépend de celui-ci
    const int chosen = source->currentIndex();
    const QString refusal = chosen < 0 ? missingLayer(source) : chosen < firstLayer ? QString() : layers[static_cast<size_t>(chosen - firstLayer)].refusal;
    if (!refusal.isEmpty()) {
        edit.accepted = false;
        return refusal;
    }
    remember(QStringLiteral("displaceX"), sx->value());
    remember(QStringLiteral("displaceY"), sy->value());
    return {};
}

std::optional<LastFilter> runDeinterlace(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Désentrelacement"));
    const Choice eliminate = addChoice(dlg, QObject::tr("Supprimer"), {QObject::tr("Lignes impaires"), QObject::tr("Lignes paires")},
                                       static_cast<int>(remembered(QStringLiteral("deinterlaceEven"), 0)));
    const Choice create = addChoice(dlg, QObject::tr("Créer de nouveaux champs par"), {QObject::tr("Duplication"), QObject::tr("Interpolation")},
                                    static_cast<int>(remembered(QStringLiteral("deinterlaceInterpolate"), 1)));
    resetsToFactory(dlg, {{eliminate.buttons[0], 1}, {create.buttons[1], 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Désentrelacement"), [eliminate, create] {
        const bool even = eliminate.index() == 1, interpolate = create.index() == 1;
        // La sélection est reconstruite comme une image à part ; l'arrondi dépend de la profondeur
        const auto exact = [=](img::Rect frame) {
            return img::FilterExact{img::FilterSamples::Together, [=](Px& px, Px& black, const DocColor& c, int w, int h, int x0, int y0) {
                                        for (Px* p : {&px, &black})
                                            if (!p->empty()) img::deinterlace(*p, w, h, even, interpolate, frame.translated(-x0, -y0), c.format.sample);
                                    }, {}};
        };
        const auto render = [=](img::Rect frame, img::FloatImage& px, int w, int h, int x0, int y0) {
            img::deinterlace(px, w, h, even, interpolate, frame.translated(-x0, -y0));
        };
        Fn fn(std::bind_front(render, img::Rect{}), kLayer, exact({}));
        const auto frame = [](const img::FilterArea& area, const img::Mask& sel) { return sel.empty() ? img::Rect{} : sel.bounds().intersected(area.canvas); };
        fn.atBounds = [=](const img::FilterArea& area, const img::Mask& sel) { return std::bind_front(render, frame(area, sel)); };
        fn.exactAtBounds = [=](const img::FilterArea& area, const img::Mask& sel) { return exact(frame(area, sel)); };
        return fn;
    });
    if (r) {
        remember(QStringLiteral("deinterlaceEven"), eliminate.index());
        remember(QStringLiteral("deinterlaceInterpolate"), create.index());
    }
    return r;
}

static std::optional<LastFilter> configureCustom(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Personnalisé"));
    // Grille 5 × 5 des coefficients (0 : sans effet)
    auto* gridBox = new QWidget;
    auto* grid = new QGridLayout(gridBox);
    grid->setContentsMargins(0, 0, 0, 0);
    std::array<QSpinBox*, 25> cells{};
    const QList<QVariant> saved = QSettings().value(QStringLiteral("filter/customKernel")).toList();
    for (int i = 0; i < 25; ++i) {
        auto* f = new WholeFilterField;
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
    auto* scale = new WholeFilterField;
    scale->setRange(1, 9999);
    scale->setValue(static_cast<int>(remembered(QStringLiteral("customScale"), 1)));
    auto* offset = new WholeFilterField;
    offset->setRange(-9999, 9999);
    offset->setValue(static_cast<int>(remembered(QStringLiteral("customOffset"), 0)));
    dlg.addRow(QObject::tr("Echelle :"), scale);
    dlg.addRow(QObject::tr("Décalage :"), offset);
    QObject::connect(scale, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    QObject::connect(offset, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    // Adobe Custom Kernel (.acf) : 25 coefficients par lignes, puis échelle et décalage.
    // Les 27 entiers signés de 16 bits sont écrits octet fort en premier, sans en-tête.
    std::array<QSpinBox*, 27> fields{};
    std::copy(cells.begin(), cells.end(), fields.begin());
    fields[25] = scale;
    fields[26] = offset;
    for (size_t i = 0; i < fields.size(); ++i) fields[i]->setObjectName(QStringLiteral("kernel%1").arg(i));
    const auto types = QObject::tr("Filtre personnalisé (*.acf *.ACF)");
    auto* load = new QPushButton(QObject::tr("Charger…"));
    auto* save = new QPushButton(QObject::tr("Enregistrer…"));
    load->setObjectName(QStringLiteral("loadKernel"));
    save->setObjectName(QStringLiteral("saveKernel"));
    for (auto* button : {load, save}) {
        button->setAutoDefault(false);
        dlg.buttons()->insertWidget(dlg.buttons()->count() - 1, button);
    }
    QObject::connect(load, &QPushButton::clicked, &dlg, [&] {
        const auto path = QFileDialog::getOpenFileName(&dlg, QObject::tr("Charger les paramètres"), {}, types);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), file.errorString());
            return;
        }
        const auto bytes = file.read(55);
        std::array<qint16, 27> values{};
        bool valid = bytes.size() == 54 && file.error() == QFile::NoError;
        if (valid) {
            qFromBigEndian<qint16>(bytes.constData(), values.size(), values.data());
            for (size_t i = 0; i < fields.size(); ++i)
                if (values[i] < fields[i]->minimum() || values[i] > fields[i]->maximum()) valid = false;
        }
        if (!valid) {
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Le fichier ne contient pas de filtre personnalisé ACF valide."));
            return;
        }
        // Valider tout le fichier avant de modifier la grille ou son aperçu.
        for (size_t i = 0; i < fields.size(); ++i) {
            const QSignalBlocker block(fields[i]);
            fields[i]->setValue(values[i]);
        }
        dlg.changed();
    });
    QObject::connect(save, &QPushButton::clicked, &dlg, [&] {
        QFileDialog picker(&dlg, QObject::tr("Enregistrer les paramètres"), {}, types);
        picker.setAcceptMode(QFileDialog::AcceptSave);
        picker.setDefaultSuffix(QStringLiteral("acf"));
        if (picker.exec() != QDialog::Accepted || picker.selectedFiles().isEmpty()) return;
        const auto path = picker.selectedFiles().first();
        QByteArray bytes(54, Qt::Uninitialized);
        for (size_t i = 0; i < fields.size(); ++i)
            qToBigEndian<qint16>(static_cast<qint16>(fields[i]->value()), bytes.data() + i * 2);
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
            QMessageBox::warning(&dlg, dlg.windowTitle(), QObject::tr("Impossible d'écrire %1").arg(path));
    });
    std::vector<QWidget*> settings{scale, offset};
    settings.insert(settings.end(), cells.begin(), cells.end());
    dlg.setReset([fields] { // la grille sans effet
        for (size_t i = 0; i < fields.size(); ++i) fields[i]->setValue(i == 12 || i == 25 ? 1 : 0);
    });
    const auto r = runFilter(dlg, session, QObject::tr("Personnalisé"), [cells, scale, offset] {
        std::array<float, 25> k{};
        for (size_t i = 0; i < 25; ++i) k[i] = static_cast<float>(cells[i]->value());
        const float sc = static_cast<float>(scale->value()), off = static_cast<float>(offset->value());
        return scalable([k, sc, off](double) {
            return Fn([k, sc, off](img::FloatImage& px, int w, int h, int, int) { img::customKernel(px, w, h, k, sc, off, true); }, kLayer,
                      img::perChannel([k, sc, off](Px& px, int w, int h, int, int, int) { img::customKernel(px, w, h, k, sc, off); }, true));
        }, 3, kFullSizeOnly);
    }, layer, settings);
    if (r) {
        QList<QVariant> list;
        for (QSpinBox* f : cells) list << f->value();
        QSettings().setValue(QStringLiteral("filter/customKernel"), list);
        remember(QStringLiteral("customScale"), scale->value());
        remember(QStringLiteral("customOffset"), offset->value());
    }
    return r;
}

std::optional<LastFilter> runCustom(QWidget* parent, Session* session)
{
    return configureCustom(parent, session, nullptr);
}

static std::optional<LastFilter> configureHsbHsl(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Paramètres TSL/TSI"));
    const QStringList models{QObject::tr("RVB"), QObject::tr("TSI"), QObject::tr("TSL")};
    const Choice input = addChoice(dlg, QObject::tr("Mode d'entrée"), models, static_cast<int>(remembered(QStringLiteral("hsbInput"), 0)));
    const Choice output = addChoice(dlg, QObject::tr("Ordre des lignes"), models, static_cast<int>(remembered(QStringLiteral("hsbOutput"), 1)));
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("TSL/TSI"), [input, output] {
        const auto in = static_cast<img::HsbModel>(input.index()), out = static_cast<img::HsbModel>(output.index());
        return scalable([in, out](double) {
            return Fn([in, out](Px& px, int w, int h, int, int) { img::hsbHsl(px, w, h, in, out, true); }, kLayer,
                      {img::FilterSamples::Rgb, [in, out](Px& px, Px&, const DocColor& c, int w, int h, int, int) {
                           img::hsbHsl(px, w, h, in, out, c.format.sample == img::SampleType::U8);
                       }});
        }, 0);
    }, layer, {input.group, output.group});
    if (r) {
        remember(QStringLiteral("hsbInput"), input.index());
        remember(QStringLiteral("hsbOutput"), output.index());
    }
    return r;
}

std::optional<LastFilter> runHsbHsl(QWidget* parent, Session* session)
{
    return configureHsbHsl(parent, session, nullptr);
}

// Filtre › Divers › Couleur en transparence (PhotoCraft #1576), que Photoshop n'a pas
std::optional<LastFilter> runColorToAlpha(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Couleur en transparence"));
    // Le champ caché garde la couleur, trois nombres de 0 à 1 : une action et un filtre dynamique ne relisent que des champs
    auto* kept = new QLineEdit(QSettings().value(QStringLiteral("filter/colorToAlphaKey"), QStringLiteral("[1,1,1]")).toString());
    kept->setObjectName(QStringLiteral("colorToAlphaKey"));
    const auto key = [kept] {
        std::array<float, 3> c{1, 1, 1};
        const QJsonArray v = QJsonDocument::fromJson(kept->text().toUtf8()).array();
        for (int i = 0; v.size() == 3 && i < 3; ++i) c[static_cast<size_t>(i)] = std::clamp(static_cast<float>(v[i].toDouble(1)), 0.f, 1.f);
        return c;
    };
    auto* swatch = new ColorSwatch(QColor::fromRgbF(key()[0], key()[1], key()[2]), {});
    swatch->setObjectName(QStringLiteral("colorToAlphaColor"));
    dlg.addRow(QObject::tr("Couleur :"), swatch);
    QDoubleSpinBox* transparency = dlg.addSlider(QObject::tr("Seuil de transparence :"), 0, 1, remembered(QStringLiteral("colorToAlphaTransparency"), 0), 3);
    QDoubleSpinBox* opacity = dlg.addSlider(QObject::tr("Seuil d'opacité :"), 0, 1, remembered(QStringLiteral("colorToAlphaOpacity"), 1), 3);
    transparency->setSingleStep(0.01);
    opacity->setSingleStep(0.01);
    kept->setParent(&dlg); // après les autres champs : le rang où namedparams le remplit
    kept->hide();
    swatch->onChange([kept, swatch] {
        const std::array<float, 3> c = rgbFloats(swatch->color());
        kept->setText(QString::fromUtf8(QJsonDocument(QJsonArray{c[0], c[1], c[2]}).toJson(QJsonDocument::Compact)));
    });
    QObject::connect(kept, &QLineEdit::textChanged, &dlg, [&dlg, swatch, key] {
        const std::array<float, 3> c = key();
        swatch->setColorQuietly(QColor::fromRgbF(c[0], c[1], c[2]));
        dlg.changed();
    });
    resetsToFactory(dlg, {{transparency, 0}, {opacity, 1}}, [kept] { kept->setText(QStringLiteral("[1,1,1]")); });
    // L'arrière-plan ne peut rien avoir de transparent : il devient un calque, dans le même état d'historique
    QObject::connect(&dlg, &QDialog::accepted, session, [session] {
        if (!session->capturingFilter()) session->floatActiveBackground();
    });
    const auto make = [key, transparency, opacity] {
        const std::array<float, 3> c = key();
        const float t = static_cast<float>(transparency->value()), o = static_cast<float>(opacity->value());
        Fn f([c, t, o](Px& px, int, int, int, int) { img::colorToAlpha(px, c, t, o); }, kLayer,
             {img::FilterSamples::Together, [c, t, o](Px& px, Px&, const DocColor& color, int, int, int, int) {
                  const std::array<float, 4> v = img::filterColor(color, c);
                  img::colorToAlpha(px, {v[0], v[1], v[2]}, t, o);
              }, {}});
        f.clears = true;
        return f;
    };
    auto r = runFilter(dlg, session, QObject::tr("Couleur en transparence"), make);
    if (!r) return r;
    r->renew = [fn = r->fn](Session* s) {
        s->floatActiveBackground();
        return fn;
    };
    QSettings().setValue(QStringLiteral("filter/colorToAlphaKey"), kept->text());
    remember(QStringLiteral("colorToAlphaTransparency"), transparency->value());
    remember(QStringLiteral("colorToAlphaOpacity"), opacity->value());
    return r;
}

// Filtre › Rendu › Rééclairage (PhotoCraft #735), que Photoshop n'a pas
std::optional<LastFilter> runRelight(QWidget* parent, Session* session)
{
    AdjustDialog dlg(parent, session, QObject::tr("Rééclairage"));
    const img::RelightSpec other;
    const auto slider = [&dlg](const QString& label, double min, double max, const char* key, double value, const QString& unit) {
        return field(dlg, label, min, max, remembered(QLatin1String(key), value), 0, unit);
    };
    const QString degrees = QObject::tr("degrés"), percent = QStringLiteral("%");
    QDoubleSpinBox* angle = angleField(dlg, -180, 180, remembered(QStringLiteral("relightAngle"), other.angle), degrees);
    QDoubleSpinBox* elevation = slider(QObject::tr("Elévation :"), 0, 90, "relightElevation", other.elevation, degrees);
    QDoubleSpinBox* intensity = slider(QObject::tr("Intensité :"), 0, 100, "relightIntensity", other.intensity, percent);
    QDoubleSpinBox* ambient = slider(QObject::tr("Ambiance :"), 0, 100, "relightAmbient", other.ambient, percent);
    QDoubleSpinBox* warmth = slider(QObject::tr("Chaleur :"), -100, 100, "relightWarmth", other.warmth, percent);
    QDoubleSpinBox* softness = slider(QObject::tr("Douceur :"), 1, 100, "relightSoftness", other.softness, percent);
    resetsToFactory(dlg, {{angle, other.angle}, {elevation, other.elevation}, {intensity, other.intensity}, {ambient, other.ambient}, {warmth, other.warmth},
                          {softness, other.softness}});
    const auto r = runFilter(dlg, session, QObject::tr("Rééclairage"), [=] {
        const auto v = [](const QDoubleSpinBox* f) { return static_cast<float>(f->value()); };
        const img::RelightSpec spec{v(angle), v(elevation), v(intensity), v(ambient), v(warmth), v(softness)};
        const auto render = [spec](img::Rect page, Px& px, int w, int h, int, int) { img::relight(px, w, h, spec, std::min(page.w, page.h)); };
        Fn f(std::bind_front(render, session->doc().bounds()), kLayer, kRgb);
        f.atBounds = [render](const img::FilterArea& area, const img::Mask&) { return std::bind_front(render, area.canvas); };
        return f;
    });
    if (r)
        for (const auto& [key, f] : {std::pair{"relightAngle", angle}, {"relightElevation", elevation}, {"relightIntensity", intensity},
                                     {"relightAmbient", ambient}, {"relightWarmth", warmth}, {"relightSoftness", softness}})
            remember(QLatin1String(key), f->value());
    return r;
}

static std::optional<LastFilter> configureCrystallize(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Cristallisation"));
    QDoubleSpinBox* cell = field(dlg, QObject::tr("Taille de la cellule :"), 3, 300, remembered(QStringLiteral("crystallizeCell"), 10), 0, QString());
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
    const auto make = [](float c, uint32_t seed) {
        return scalable([c, seed](double scale) {
            return Fn([k = c * static_cast<float>(scale), seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::crystallize(px, w, h, x0, y0, k, seed); }, kLayer, kChannels);
        }, static_cast<int>(std::ceil(2.6f * c)) + 2, 3.0 / c);
    };
    resetsToFactory(dlg, {{cell, 10}});
    auto r = runFilter(dlg, session, QObject::tr("Cristallisation"), [cell, seed, make] { return make(static_cast<float>(cell->value()), seed); }, layer, {cell});
    if (r) {
        remember(QStringLiteral("crystallizeCell"), cell->value());
        // Dernier filtre : de nouvelles cellules (PhotoCraft #27685)
        r->renew = [make, c = static_cast<float>(cell->value())](Session*) { return make(c, filterSeed()); };
    }
    return r;
}

std::optional<LastFilter> runCrystallize(QWidget* parent, Session* session)
{
    return configureCrystallize(parent, session, nullptr);
}

static std::optional<LastFilter> configurePointillize(QWidget* parent, Session* session, const QColor& background, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Pointillisme"));
    QDoubleSpinBox* cell = field(dlg, QObject::tr("Taille de la cellule :"), 3, 300, remembered(QStringLiteral("pointillizeCell"), 5), 0, QString());
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
    // Le calque garde sa couleur : celle de l'arrière-plan à sa création, à changer ici
    ColorSwatch* ground = nullptr;
    std::vector<QWidget*> settings{cell};
    if (layer) {
        const auto c = [&](size_t i) { return layer->filter.setting(i); };
        ground = new ColorSwatch(QColor::fromRgbF(c(1), c(2), c(3)), [&dlg] { dlg.changed(); });
        ground->setLive();
        ground->setObjectName(QStringLiteral("pointillizeGround"));
        dlg.addRow(QObject::tr("Couleur du fond :"), ground);
        settings.push_back(ground);
    }
    resetsToFactory(dlg, {{cell, 5}});
    const auto r = runFilter(dlg, session, QObject::tr("Pointillisme"), [cell, seed, ground, background] {
        const std::array<float, 3> bg = rgbOf(ground ? ground->color() : background);
        const double size = cell->value();
        return scalable([size, seed, bg](double scale) {
            const float c = static_cast<float>(size * scale);
            return Fn([c, seed, bg](img::FloatImage& px, int w, int h, int x0, int y0) { img::pointillize(px, w, h, x0, y0, c, seed, bg.data()); }, kLayer,
                      {img::FilterSamples::Together, [c, seed, bg](Px& px, Px& black, const DocColor& color, int w, int h, int x0, int y0) {
                           const std::array<float, 4> v = img::filterColor(color, bg);
                           const float ink[3] = {v[3], v[3], v[3]};
                           img::pointillize(px, w, h, x0, y0, c, seed, v.data(), !black.empty());
                           if (!black.empty()) img::pointillize(black, w, h, x0, y0, c, seed, ink, true);
                       }, {}});
        }, static_cast<int>(std::ceil(2 * size)) + 2, 2.5 / size);
    }, layer, settings);
    if (r) remember(QStringLiteral("pointillizeCell"), cell->value());
    return r;
}

std::optional<LastFilter> runPointillize(QWidget* parent, Session* session, const QColor& background)
{
    return configurePointillize(parent, session, background, nullptr);
}

static std::optional<LastFilter> configureMezzotint(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Mezzo-tinto"));
    auto* type = new QComboBox;
    type->addItems({QObject::tr("Points fins"), QObject::tr("Points moyens"), QObject::tr("Points granuleux"), QObject::tr("Points grossiers"),
                    QObject::tr("Traits courts"), QObject::tr("Traits moyens"), QObject::tr("Traits longs"), QObject::tr("Barres courtes"),
                    QObject::tr("Barres moyennes"), QObject::tr("Barres longues")});
    // Un trait entre les points, les traits et les barres (PhotoCraft #30877) ; le rang gardé ne les compte pas
    for (int i = 0; i < type->count(); ++i) type->setItemData(i, i);
    type->insertSeparator(7);
    type->insertSeparator(4);
    type->setProperty(kRankWithoutSeparators, true);
    type->setCurrentIndex(std::max(0, type->findData(static_cast<int>(remembered(QStringLiteral("mezzotintType"), 0)))));
    dlg.addRow(QObject::tr("Type :"), type);
    QObject::connect(type, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    const uint32_t seed = layer ? layer->filter.seed : filterSeed();
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Mezzo-tinto"), [type, seed] {
        const auto t = static_cast<img::MezzotintType>(type->currentData().toInt());
        return scalable([t, seed](double) {
            return Fn([t, seed](img::FloatImage& px, int w, int h, int x0, int y0) { img::mezzotint(px, w, h, x0, y0, t, seed); }, kLayer,
                      img::perChannel([t, seed](Px& px, int w, int h, int x0, int y0, int first) { img::mezzotint(px, w, h, x0, y0, t, seed, first); }, false, img::ColorMode::Lab));
        }, 0, kFullSizeOnly);
    }, layer, {type});
    if (r) remember(QStringLiteral("mezzotintType"), type->currentData().toInt());
    return r;
}

std::optional<LastFilter> runMezzotint(QWidget* parent, Session* session)
{
    return configureMezzotint(parent, session, nullptr);
}

static std::optional<LastFilter> configureColorHalftone(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Demi-teintes couleur"));
    auto* radius = new WholeFilterField;
    radius->setObjectName(QStringLiteral("halftoneRadius"));
    radius->setRange(4, 127);
    radius->setValue(static_cast<int>(remembered(QStringLiteral("halftoneRadius"), 8)));
    radius->setSuffix(QObject::tr(" pixels"));
    dlg.addRow(QObject::tr("Rayon max. :"), radius);
    QObject::connect(radius, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    auto* group = new QGroupBox(QObject::tr("Angles d'écran (degrés)"));
    auto* form = new QGridLayout(group);
    const int defaults[4] = {108, 162, 90, 45};
    std::array<QSpinBox*, 4> angles{};
    const auto format = session->doc().color.format;
    const auto names = colorChannelNames(layer ? img::ColorMode::Rgb // un calque de filtre travaille en RVB
                                         : session->grayTarget() || format.colors() == 1 ? img::ColorMode::Grayscale
                                         : format.mode == img::ColorMode::Cmyk ? img::ColorMode::Cmyk : img::ColorMode::Rgb);
    for (int c = 0; c < 4; ++c) {
        auto* f = new WholeFilterField;
        f->setObjectName(QStringLiteral("halftoneAngle%1").arg(c + 1));
        // Un tour de part et d'autre (PhotoCraft #27322) ; un angle enregistré plus loin par un filtre dynamique, un calque de
        // filtre ou une action reste tant qu'on n'y touche pas
        f->setRange(-360, 360);
        f->setProperty(ActionsPanel::kRecordedLimit, 10000);
        QObject::connect(f, &QSpinBox::valueChanged, f, [f](int v) {
            if (std::abs(v) <= 360 || v != f->property(ActionsPanel::kRecordedValue).toInt()) f->setRange(-360, 360);
        });
        f->setValue(static_cast<int>(remembered(QStringLiteral("halftoneAngle%1").arg(c + 1), defaults[c])));
        const bool active = c < names.size();
        const auto text = active ? QObject::tr("Couche %1 (%2) :").arg(c + 1).arg(names[c]) : QObject::tr("Couche %1 :").arg(c + 1);
        auto* label = new QLabel(text);
        label->setEnabled(active);
        f->setEnabled(active);
        f->setAccessibleName(text);
        form->addWidget(label, c, 0);
        form->addWidget(f, c, 1);
        angles[static_cast<size_t>(c)] = f;
        QObject::connect(f, &QSpinBox::valueChanged, &dlg, &AdjustDialog::changed);
    }
    dlg.addRow(group);
    auto* reset = new QPushButton(QObject::tr("Par défaut"));
    QObject::connect(reset, &QPushButton::clicked, &dlg, [angles, defaults] {
        for (int c = 0; c < 4; ++c) angles[static_cast<size_t>(c)]->setValue(defaults[c]);
    });
    dlg.buttons()->insertWidget(2, reset);
    resetsToFactory(dlg, {{radius, 8}, {angles[0], defaults[0]}, {angles[1], defaults[1]}, {angles[2], defaults[2]}, {angles[3], defaults[3]}});
    const auto r = runFilter(dlg, session, QObject::tr("Demi-teintes couleur"), [radius, angles] {
        const float rv = static_cast<float>(radius->value());
        std::array<float, 4> a{};
        for (size_t c = 0; c < a.size(); ++c) a[c] = static_cast<float>(angles[c]->value());
        return scalable([rv, a](double scale) {
            const float r = rv * static_cast<float>(scale);
            // En Lab, L, a et b se trament tels quels (PhotoCraft #27350)
            img::FilterExact exact{img::FilterSamples::Together, {}, {}};
            exact.native = [r, a](Px& px, img::PixelFormat fmt, int w, int h, int x0, int y0) {
                img::colorHalftone(px, fmt, w, h, r, a, x0, y0);
            };
            return Fn([r, a](Px& px, int w, int h, int x0, int y0) { img::colorHalftone(px, w, h, r, a.data(), x0, y0); }, kLayer, exact);
        }, 2 * radius->value() + 4, 4.0 / rv);
    }, layer, {radius, angles[0], angles[1], angles[2], angles[3]});
    if (r) {
        remember(QStringLiteral("halftoneRadius"), radius->value());
        for (int c = 0; c < 4; ++c) remember(QStringLiteral("halftoneAngle%1").arg(c + 1), angles[static_cast<size_t>(c)]->value());
    }
    return r;
}

std::optional<LastFilter> runColorHalftone(QWidget* parent, Session* session)
{
    return configureColorHalftone(parent, session, nullptr);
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
    // La courbe en texte, pour les actions : « t;x;t;x… » ; un « n; » devant, d'anciennes actions, ne change rien
    QString text() const
    {
        QStringList out;
        for (const auto& p : points) out << QString::number(p[0]) << QString::number(p[1]);
        return out.join(QLatin1Char(';'));
    }
    void setText(const QString& text)
    {
        QStringList parts = text.split(QLatin1Char(';'));
        if (parts.first() == QLatin1String("n")) parts.removeFirst();
        std::vector<std::array<float, 2>> read;
        for (qsizetype i = 0; i + 1 < parts.size(); i += 2) {
            bool a = false, b = false;
            read.push_back({std::clamp(parts[i].toFloat(&a), 0.0f, 1.0f), std::clamp(parts[i + 1].toFloat(&b), -1.0f, 1.0f)});
            if (!a || !b) return;
        }
        if (read.size() < 2 || parts.size() % 2) return;
        points = std::move(read);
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
    // La courbe suit un champ caché, que les actions enregistrent et rejouent
    auto* text = new QLineEdit;
    text->setObjectName(QStringLiteral("curveText"));
    ShearCurve* shown = nullptr;
    auto* curve = new ShearCurve([&dlg, &shown, text] {
        if (shown) {
            const QSignalBlocker quiet(text);
            text->setText(shown->text());
        }
        dlg.changed();
    });
    if (const QString last = QSettings().value(QStringLiteral("filter/shearCurve")).toString(); !last.isEmpty()) curve->setText(last); // PhotoCraft #31935
    shown = curve;
    text->setText(curve->text());
    text->setParent(curve);
    text->hide();
    QObject::connect(text, &QLineEdit::textChanged, curve, [curve](const QString& t) { curve->setText(t); });
    curve->setObjectName(QStringLiteral("curve"));
    dlg.addRow(curve);
    const Choice undefined = addChoice(dlg, QObject::tr("Zones non définies"), {QObject::tr("Boucler"), QObject::tr("Répéter les pixels de bord")},
                                       static_cast<int>(remembered(QStringLiteral("shearUndefined"), 0)));
    auto* reset = new QPushButton(QObject::tr("Par défaut"));
    QObject::connect(reset, &QPushButton::clicked, &dlg, [curve] { curve->reset(); });
    dlg.buttons()->insertWidget(2, reset);
    const img::Rect frame = frameOf(session);
    resetsToOpening(dlg);
    const auto r = runFilter(dlg, session, QObject::tr("Cisaillement"), [curve, undefined, frame] {
        const auto pts = curve->points;
        const bool wrap = undefined.index() == 0;
        return Fn([pts, wrap, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::shear(px, w, h, frame.translated(-x0, -y0), pts, wrap); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("shearUndefined"), undefined.index());
        remember(QStringLiteral("shearCurve"), curve->text());
    }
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
    resetsToFactory(dlg, {{amount, 10}, {ridges, 5}, {style, 2}});
    const auto r = runFilter(dlg, session, QObject::tr("Zigzag"), [amount, ridges, style, frame] {
        const float a = static_cast<float>(amount->value()), k = static_cast<float>(ridges->value());
        const auto st = static_cast<img::ZigZagStyle>(style->currentIndex());
        // Des ondes de quelques pixels : l'aperçu se calcule en taille réelle (PhotoCraft #32472)
        return Fn([a, k, st, frame](img::FloatImage& px, int w, int h, int x0, int y0) { img::zigzag(px, w, h, frame.translated(-x0, -y0), a, k, st); }, img::FilterReach::Canvas, kChannels);
    });
    if (r) {
        remember(QStringLiteral("zigzagAmount"), amount->value());
        remember(QStringLiteral("zigzagRidges"), ridges->value());
        remember(QStringLiteral("zigzagStyle"), style->currentIndex());
    }
    return r;
}

static std::optional<LastFilter> configureSmartBlur(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Flou optimisé"));
    QDoubleSpinBox* radius = dlg.addSlider(QObject::tr("Rayon"), 0.1, 100, remembered(QStringLiteral("smartBlurRadius"), 3), 1);
    QDoubleSpinBox* threshold = dlg.addSlider(QObject::tr("Seuil"), 0.1, 100, remembered(QStringLiteral("smartBlurThreshold"), 25), 1);
    for (QDoubleSpinBox* f : {radius, threshold}) f->setProperty("rangeAlert", QObject::tr("Flou optimisé")), f->setProperty("rangeValue", true); // PhotoCraft #31997
    auto* quality = new QComboBox;
    quality->addItems({QObject::tr("Basse"), QObject::tr("Moyenne"), QObject::tr("Elevée")});
    quality->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("smartBlurQuality"), 0)));
    auto* mode = new QComboBox;
    mode->addItems({QObject::tr("Normal"), QObject::tr("Contour seul"), QObject::tr("Contour en incrustation")});
    mode->setCurrentIndex(static_cast<int>(remembered(QStringLiteral("smartBlurMode"), 0)));
    dlg.addRow(QObject::tr("Qualité :"), quality);
    dlg.addRow(QObject::tr("Mode :"), mode);
    QObject::connect(quality, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, &AdjustDialog::changed);
    resetsToFactory(dlg, {{radius, 3}, {threshold, 25}, {quality, 0}, {mode, 0}});
    const auto r = runFilter(dlg, session, QObject::tr("Flou optimisé"), [radius, threshold, quality, mode] {
        const float rv = static_cast<float>(radius->value()), t = static_cast<float>(threshold->value());
        const int q = quality->currentIndex();
        const auto m = static_cast<img::SmartBlurMode>(mode->currentIndex());
        return scalable([rv, t, q, m](double scale) {
            const float r = rv * static_cast<float>(scale);
            return Fn([r, t, q, m](img::FloatImage& px, int w, int h, int, int) { img::smartBlur(px, w, h, r, t, q, m); }, kLayer,
                      {img::FilterSamples::Together, [r, t, q, m](img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int, int) {
                           img::smartBlur(px, black, c.format, w, h, r, t, q, m);
                       }});
        }, static_cast<int>(2 * rv) + 8, 1.0 / std::max(1.f, rv));
    }, layer, {radius, threshold, quality, mode});
    if (r) {
        remember(QStringLiteral("smartBlurRadius"), radius->value());
        remember(QStringLiteral("smartBlurThreshold"), threshold->value());
        remember(QStringLiteral("smartBlurQuality"), quality->currentIndex());
        remember(QStringLiteral("smartBlurMode"), mode->currentIndex());
    }
    return r;
}

std::optional<LastFilter> runSmartBlur(QWidget* parent, Session* session)
{
    return configureSmartBlur(parent, session, nullptr);
}

std::optional<LastFilter> runFibers(QWidget* parent, Session* session, const QColor& foreground, const QColor& background)
{
    AdjustDialog dlg(parent, session, QObject::tr("Fibres"));
    QDoubleSpinBox* variance = dlg.addSlider(QObject::tr("Variance"), 1, 64, remembered(QStringLiteral("fibersVariance"), 16), 0);
    QDoubleSpinBox* strength = dlg.addSlider(QObject::tr("Intensité"), 1, 64, remembered(QStringLiteral("fibersStrength"), 4), 0);
    for (QDoubleSpinBox* f : {variance, strength}) f->setProperty("rangeAlert", QObject::tr("Fibres"));
    for (QDoubleSpinBox* f : {variance, strength}) f->setProperty("rangeValue", true);
    auto seed = std::make_shared<uint32_t>(rememberedSeed(QStringLiteral("fibersSeed"))); // le même motif (PhotoCraft #29846)
    auto* randomize = new QPushButton(QObject::tr("Randomiser"));
    QObject::connect(randomize, &QPushButton::clicked, &dlg, [&dlg, seed] {
        *seed = randomizeSeed(*seed);
        dlg.changed();
    });
    dlg.addRow(randomize);
    // Alt + Réinitialiser rend les valeurs et le motif de l'ouverture (PhotoCraft #29844). Ceux d'un filtre dynamique ou d'une
    // action arrivent dans la boîte juste après son affichage : le relevé passe derrière
    struct Opening {
        double variance, strength;
        uint32_t seed;
    };
    auto opening = std::make_shared<Opening>(variance->value(), strength->value(), *seed);
    const auto note = [=] { *opening = {variance->value(), strength->value(), *seed}; };
    QTimer::singleShot(0, &dlg, [&dlg, note] { QTimer::singleShot(0, &dlg, note); });
    dlg.setReset([=] {
        variance->setValue(opening->variance);
        strength->setValue(opening->strength);
        *seed = opening->seed;
    });
    const std::array<float, 3> fg = rgbOf(foreground);
    const std::array<float, 3> bg = rgbOf(background);
    const auto r = runFilter(dlg, session, QObject::tr("Fibres"), [=] {
        const float v = static_cast<float>(variance->value()), st = static_cast<float>(strength->value());
        const uint32_t sd = *seed;
        return scalable([=](double scale) {
            const float k = static_cast<float>(scale);
            return Fn([=](img::FloatImage& px, int w, int h, int, int) { img::fibers(px, w, h, v, st, sd, fg.data(), bg.data(), k); }, img::FilterReach::Canvas,
                      {img::FilterSamples::Rgb, [=](Px& px, Px&, const DocColor& c, int w, int h, int, int) {
                           img::fibers(px, w, h, v, st, sd, img::documentRgb(&c, fg).data(), img::documentRgb(&c, bg).data(), k);
                       }, {}});
        }, -1);
    });
    if (r) {
        remember(QStringLiteral("fibersVariance"), variance->value());
        remember(QStringLiteral("fibersStrength"), strength->value());
        remember(QStringLiteral("fibersSeed"), *seed);
    }
    return r;
}

static std::optional<LastFilter> configureSmartSharpen(QWidget* parent, Session* session, FilterLayerEdit* layer)
{
    AdjustDialog dlg(parent, session, QObject::tr("Netteté optimisée"));
    QDoubleSpinBox* amount = field(dlg, QObject::tr("Gain :"), 1, 500, remembered(QStringLiteral("smartSharpenAmount"), 100), 0, QStringLiteral("%"));
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 64, remembered(QStringLiteral("smartSharpenRadius"), 1), 1, QStringLiteral("px"));
    QDoubleSpinBox* noise = field(dlg, QObject::tr("Réduire le bruit :"), 0, 100, remembered(QStringLiteral("smartSharpenNoise"), 10), 0, QStringLiteral("%"));
    noise->setProperty("rangeUnit", QString()); // l'alerte dit 0 et 100, sans l'unité (PhotoCraft #32036)
    auto* panel = new QWidget;
    auto* grid = new QGridLayout(panel);
    grid->setContentsMargins(0, 0, 0, 0);
    auto* remove = new QComboBox;
    remove->setObjectName(QStringLiteral("sharpenRemove"));
    remove->addItems({QObject::tr("Flou gaussien"), QObject::tr("Flou de l'objectif"), QObject::tr("Flou directionnel")});
    const bool edit = layer && !layer->creating;
    const auto initial = edit ? int(layer->filter.remove) : int(remembered(QStringLiteral("smartSharpenRemove"), 0));
    remove->setCurrentIndex(std::clamp(initial, 0, 2));
    grid->addWidget(new QLabel(QObject::tr("Supprimer :")), 0, 0);
    grid->addWidget(remove, 0, 1, 1, 2);
    // Les six champs suivent les réglages des anciennes actions. Le bouton
    // de déploiement n'est pas un paramètre du filtre.
    auto* expand = new QToolButton;
    expand->setObjectName(QStringLiteral("sharpenTones"));
    expand->setText(QObject::tr("Tons foncés/Tons clairs"));
    expand->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    expand->setAutoRaise(true);
    expand->setCheckable(true);
    grid->addWidget(expand, 2, 0, 1, 3, Qt::AlignLeft);
    auto* extra = new QWidget;
    auto* layout = new QGridLayout(extra);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setColumnStretch(1, 1);
    img::SharpenTones local;
    auto& tones = layer ? layer->filter.tones : local;
    const auto section = [&](int row, const QString& title, const QString& prefix, img::SharpenTone& tone) {
        auto* heading = new QLabel(title);
        QFont font = heading->font();
        font.setBold(true);
        heading->setFont(font);
        layout->addWidget(heading, row++, 0, 1, 3);
        const auto add = [&](const QString& name, const QString& label, int& target, bool pixels = false) {
            QDoubleSpinBox* spin = AdjustDialog::numberField();
            spin->setObjectName(prefix + name);
            spin->setDecimals(0);
            spin->setRange(pixels ? 1 : 0, 100);
            spin->setSuffix(pixels ? QStringLiteral(" px") : QStringLiteral(" %"));
            spin->setValue(target);
            spin->setAccessibleName(title + QLatin1Char(' ') + label);
            auto* slider = new QSlider(Qt::Horizontal);
            slider->setRange(int(spin->minimum()), 100);
            slider->setValue(target);
            slider->setAccessibleName(spin->accessibleName());
            layout->addWidget(new QLabel(label), row, 0);
            layout->addWidget(spin, row, 2);
            layout->addWidget(slider, row++, 1);
            QObject::connect(slider, &QSlider::valueChanged, spin, &QDoubleSpinBox::setValue);
            QObject::connect(spin, &QDoubleSpinBox::valueChanged, &dlg, [&target, slider, expand, &dlg](double v) {
                target = qRound(v);
                expand->setChecked(true);
                slider->setValue(target);
                dlg.changed();
            });
        };
        add(QStringLiteral("Fade"), QObject::tr("Estompage :"), tone.fade);
        add(QStringLiteral("Width"), QObject::tr("Gamme de tons :"), tone.width);
        add(QStringLiteral("Radius"), QObject::tr("Rayon :"), tone.radius, true);
    };
    section(0, QObject::tr("Tons foncés"), QStringLiteral("sharpenShadow"), tones[0]);
    section(4, QObject::tr("Tons clairs"), QStringLiteral("sharpenHighlight"), tones[1]);
    grid->addWidget(extra, 3, 0, 1, 3);
    // L'angle vient en dernier dans les actions, après les champs d'estompage.
    auto* label = new QLabel(QObject::tr("Angle :"));
    auto* angle = new QSpinBox;
    angle->setObjectName(QStringLiteral("sharpenAngle"));
    angle->setAccessibleName(label->text());
    angle->setSuffix(QStringLiteral("°"));
    angle->setRange(-180, 180);
    angle->setWrapping(true);
    angle->setValue(edit ? layer->filter.angle : int(remembered(QStringLiteral("smartSharpenAngle"), 0)));
    auto* dial = new AngleDial;
    dial->setObjectName(QStringLiteral("sharpenDial"));
    dial->setAccessibleName(label->text());
    dial->setAngle(angle->value());
    grid->addWidget(label, 1, 0);
    grid->addWidget(angle, 1, 1);
    grid->addWidget(dial, 1, 2);
    dlg.addRow(panel);
    const auto method = [=, &dlg] {
        const auto mode = static_cast<img::SharpenBlur>(remove->currentIndex());
        const bool motion = mode == img::SharpenBlur::Motion;
        label->setEnabled(motion);
        angle->setEnabled(motion);
        dial->setEnabled(motion);
        if (layer) {
            layer->filter.remove = mode;
            layer->filter.angle = motion ? angle->value() : 0;
        }
        dlg.changed();
    };
    QObject::connect(dial, &AngleDial::moved, angle, [angle](double v) { angle->setValue(qRound(v)); });
    QObject::connect(angle, &QSpinBox::valueChanged, dial, &AngleDial::setAngle);
    QObject::connect(angle, &QSpinBox::valueChanged, &dlg, method);
    QObject::connect(remove, &QComboBox::currentIndexChanged, &dlg, method);
    method();
    const auto showTones = [=, &dlg](bool open) {
        expand->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
        extra->setVisible(open);
        if (dlg.isVisible()) dlg.adjustSize();
    };
    QObject::connect(expand, &QToolButton::toggled, &dlg, showTones);
    showTones(false);
    if (tones != img::SharpenTones{}) expand->setChecked(true);
    std::vector<std::pair<QWidget*, double>> factory{{amount, 100}, {radius, 1}, {noise, 10}, {remove, 0}, {angle, 0}};
    for (const char* part : {"sharpenShadow", "sharpenHighlight"}) {
        const img::SharpenTone tone;
        for (const auto& [name, value] : {std::pair{"Fade", tone.fade}, {"Width", tone.width}, {"Radius", tone.radius}})
            factory.emplace_back(extra->findChild<QDoubleSpinBox*>(QLatin1String(part) + QLatin1String(name)), value);
    }
    resetsToFactory(dlg, std::move(factory));
    const auto r = runFilter(dlg, session, QObject::tr("Netteté optimisée"), [amount, radius, noise, &tones, remove, angle] {
        const float a = static_cast<float>(amount->value()), rv = static_cast<float>(radius->value()), n = static_cast<float>(noise->value());
        const auto mode = static_cast<img::SharpenBlur>(remove->currentIndex());
        int reach = gaussianReach(2 * rv);
        for (const auto& tone : tones)
            if (tone.fade) reach = std::max(reach, gaussianReach(tone.radius));
        return scalable([a, rv, n, tones = tones, mode, degrees = angle->value()](double scale) {
            auto scaled = tones;
            for (auto& tone : scaled) tone.radius = scaledRadius(tone.radius, scale);
            return Fn([a, r = rv * static_cast<float>(scale), n, scaled, mode, degrees](img::FloatImage& px, int w, int h, int, int) {
                img::smartSharpen(px, w, h, a, r, n, scaled, mode, degrees);
            }, kLayer, kChannels);
        }, reach);
    }, layer, {amount, radius, noise});
    if (r) {
        remember(QStringLiteral("smartSharpenAmount"), amount->value());
        remember(QStringLiteral("smartSharpenRadius"), radius->value());
        remember(QStringLiteral("smartSharpenNoise"), noise->value());
        remember(QStringLiteral("smartSharpenRemove"), remove->currentIndex());
        if (angle->isEnabled()) remember(QStringLiteral("smartSharpenAngle"), angle->value());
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
    auto* count = new WholeFilterField;
    count->setRange(1, 99);
    count->setValue(static_cast<int>(remembered(QStringLiteral("tilesCount"), 10)));
    auto* offset = new WholeFilterField;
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
    resetsToFactory(dlg, {{count, 10}, {offset, 10}, {fill.buttons[0], 1}});
    const auto r = runFilter(dlg, session, QObject::tr("Carrelage"), [=] {
        const int c = count->value();
        const float o = static_cast<float>(offset->value());
        const auto f = static_cast<img::TileFill>(fill.index());
        return scalable([=](double) { // les carreaux sont des fractions de l'image
            return Fn([=](img::FloatImage& px, int w, int h, int, int) { img::tiles(px, w, h, c, o, f, fg.data(), bg.data(), seed); }, img::FilterReach::Canvas,
                      {img::FilterSamples::Together, [=](Px& px, Px& black, const DocColor& color, int w, int h, int, int) {
                           const std::array<float, 4> a = img::filterColor(color, fg), b = img::filterColor(color, bg);
                           const float ka[3] = {a[3], a[3], a[3]}, kb[3] = {b[3], b[3], b[3]};
                           img::tiles(px, w, h, c, o, f, a.data(), b.data(), seed);
                           if (!black.empty()) img::tiles(black, w, h, c, o, f, ka, kb, seed);
                       }, {}});
        }, -1);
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
    // Il lit le calque hors du document, et l'y change sauf s'il se limite à la zone de travail
    f.reach = plugin->manifest().canvasArea ? img::FilterReach::Source : img::FilterReach::Layer;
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
        img::FilterReach reach = fn.reach;
        if (overlap >= 0 && !sel.empty()) {
            // Seule la sélection change : elle et le contexte que le module déclare suffisent
            const img::Rect b = sel.bounds();
            if (reach != img::FilterReach::Canvas) doc = whole.united(plane.pixels.fillValue().a == 0 ? img::contentBounds(plane) : img::coverageBounds(plane));
            reach = img::FilterReach::Canvas; // le contexte est déjà compris
            const int x0 = std::max(doc.x, b.x - overlap), y0 = std::max(doc.y, b.y - overlap);
            doc = {x0, y0, std::min(doc.right(), b.right() + overlap) - x0, std::min(doc.bottom(), b.bottom() + overlap) - y0};
            if (doc.w <= 0 || doc.h <= 0) return img::Rect{};
        }
        const auto before = plane.pixels; // tuiles partagées : sans copie des pixels
        tlsPlanes = planes;
        const img::Rect changed = planes == 1 && fn.exact.native ? img::applyCoverageFilter(plane, doc, sel, fn.exact.native, reach)
                                                                  : img::applyFilter(plane, doc, sel, keepAlpha, fn.fn, layerCopy, reach, fn.exact);
        tlsPlanes = 4;
        if (error && error->has_value()) {
            plane.pixels = before;
            return img::Rect{};
        }
        return changed;
    };
}

std::string pluginFilterValue(const img::plugin::Plugin& plugin, const img::json::Value& params)
{
    img::json::Value v = img::json::Value::object();
    v.set("id", plugin.id());
    v.set("params", plugin.manifest().resolve(params, nullptr).value_or(params));
    return "l:" + v.dump();
}

std::optional<RecordedPlugin> recordedPlugin(const std::vector<std::string>& values)
{
    if (values.empty() || !values.front().starts_with("l:")) return {};
    const auto v = img::json::parse(std::string_view(values.front()).substr(2));
    const auto* id = v ? v->find("id") : nullptr;
    const auto* params = v ? v->find("params") : nullptr;
    if (!id || !id->isString() || !params || !params->isObject()) return {};
    return RecordedPlugin{id->toString(), *params};
}

Session::Filter recordedPluginFilter(Session* session, const std::vector<std::string>& values)
{
    const auto r = recordedPlugin(values);
    const auto plugin = r ? img::plugin::registry::get(r->id) : nullptr;
    if (!plugin || plugin->manifest().layerCopy || !plugin->manifest().resolve(r->params, nullptr)) return {};
    auto error = std::make_shared<std::optional<img::plugin::Error>>(); // un échec laisse l'image telle que reçue
    return makePluginFilter(session, pluginFilterFn(plugin, r->params, QSize(session->doc().width(), session->doc().height()), error), error, false, plugin->manifest().overlap);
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

namespace {
// Sous un aperçu : zoom arrière, zoom, zoom avant, Ajuster et 100 %
QHBoxLayout* previewBar(PluginPreview* view)
{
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
    return bar;
}
} // namespace

std::optional<LastFilter> runPluginFilter(QWidget* parent, Session* session, std::shared_ptr<img::plugin::Plugin> plugin, const std::optional<img::json::Value>& stored)
{
    const img::plugin::Manifest& m = plugin->manifest();
    QString title = pluginMenuName(*plugin);
    if (title.endsWith(QStringLiteral("…"))) title.chop(1);
    AdjustDialog dlg(parent, session, title);
    // Ceux d'un filtre dynamique, s'ils conviennent encore au module installé
    auto kept = stored ? m.resolve(*stored, nullptr) : std::nullopt;
    const img::json::Value start = kept ? std::move(*kept) : *m.resolve(pluginRememberedParams(*plugin), nullptr);
    // Ces commandes ne modifient pas l'ordre des valeurs que les actions enregistrent.
    QComboBox* presets = nullptr;
    if (!m.presets.empty()) {
        presets = new QComboBox;
        presets->setObjectName(QStringLiteral("pluginPresets"));
        presets->setProperty("actionSkip", true);
        presets->setPlaceholderText(QObject::tr("Personnalisé"));
        presets->addItem(QObject::tr("Par défaut"));
        for (const auto& preset : m.presets) presets->addItem(QString::fromStdString(preset.name));
        dlg.addRow(QObject::tr("Paramètre prédéfini :"), presets);
    }
    QStringList sections;
    for (const auto& p : m.params)
        if (!p.section.empty() && !sections.contains(QString::fromStdString(p.section))) sections << QString::fromStdString(p.section);
    QTabBar* tabs = nullptr;
    if (!sections.empty()) {
        tabs = new QTabBar;
        tabs->setObjectName(QStringLiteral("pluginSections"));
        tabs->setProperty("actionSkip", true);
        tabs->setExpanding(true);
        for (const auto& section : sections) tabs->addTab(QString(section).replace("&", "&&"));
        dlg.addRow(tabs);
    }
    // Une commande par paramètre, dans l'ordre du manifeste
    std::vector<std::function<void(img::json::Value&)>> readers;
    std::vector<std::function<void(const img::json::Value&)>> writers;
    for (const img::plugin::ParamSpec& p : m.params) {
        const int from = dlg.rowCount();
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
            setHomeValue(f, p.def);
            if (p.pixels) f->setSuffix(QStringLiteral(" ") + QObject::tr("pixels"));
            readers.push_back([f, name = p.name, integer](img::json::Value& out) { out.set(name, integer ? std::round(f->value()) : f->value()); });
            writers.push_back([f](const auto& value) { f->setValue(value.toNumber()); });
            break;
        }
        case img::plugin::ParamSpec::Type::Bool: {
            auto* c = new QCheckBox(label(p.name).chopped(2));
            c->setObjectName(QStringLiteral("plugin_") + QString::fromStdString(p.name));
            c->setChecked(v && v->toBool());
            QObject::connect(c, &QCheckBox::toggled, &dlg, &AdjustDialog::changed);
            dlg.addRow(c);
            readers.push_back([c, name = p.name](img::json::Value& out) { out.set(name, c->isChecked()); });
            writers.push_back([c](const auto& value) { c->setChecked(value.toBool()); });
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
            writers.push_back([c](const auto& value) { c->setCurrentText(QString::fromStdString(value.toString())); });
            break;
        }
        }
        if (tabs && !p.section.empty()) {
            const auto group = sections.indexOf(QString::fromStdString(p.section));
            const auto show = [&dlg, from, to = dlg.rowCount(), group](int index) { dlg.showRows(from, to, group == index); };
            QObject::connect(tabs, &QTabBar::currentChanged, &dlg, show);
            show(tabs->currentIndex());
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
    std::vector<std::string> presetValues;
    if (presets) {
        const auto defaults = *m.resolve(img::json::Value::object(), nullptr);
        presetValues.push_back(defaults.dump());
        for (const auto& preset : m.presets) presetValues.push_back(preset.values.dump());
        QObject::connect(presets, &QComboBox::currentIndexChanged, &dlg, [&m, &writers, defaults](int i) {
            if (i < 0 || size_t(i) > m.presets.size()) return;
            const auto& values = i == 0 ? defaults : m.presets[size_t(i - 1)].values;
            for (size_t j = 0; j < m.params.size(); ++j)
                if (const auto* value = values.find(m.params[j].name)) writers[j](*value);
        });
    }
    // L'aperçu et ses commandes : zoom, taille réelle, ajuster, séparateur avant/après
    auto* left = new QWidget;
    auto* column = new QVBoxLayout(left);
    column->setContentsMargins(0, 0, 6, 0);
    auto* view = new PluginPreview(session, plugin);
    column->addWidget(view, 1);
    QHBoxLayout* bar = previewBar(view);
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
    dlg.setOwnPreview(left, [view, &current, presets, &presetValues](bool shown) {
        const auto params = current();
        if (presets) {
            const QSignalBlocker block(presets);
            const auto it = std::find(presetValues.begin(), presetValues.end(), params.dump());
            presets->setCurrentIndex(it == presetValues.end() ? -1 : int(it - presetValues.begin()));
        }
        view->setEffectShown(shown);
        view->setParams(params);
    });
    const QSize room = parent && parent->screen() ? parent->screen()->availableSize() : QSize(1280, 800);
    dlg.resize(std::min(1180, room.width() * 9 / 10), std::max(dlg.sizeHint().height(), std::min(760, room.height() * 85 / 100)));

    const QSize canvas(session->doc().width(), session->doc().height());
    auto error = std::make_shared<std::optional<img::plugin::Error>>();
    const QString name = pluginMenuName(*plugin);
    if (!dlg.run(name)) return std::nullopt;
    const img::json::Value params = current();
    QSettings().setValue(QStringLiteral("plugins/params/") + QString::fromStdString(plugin->id()), QString::fromStdString(params.dump()));
    if (session->smartFilterPending()) session->setSmartFilterValues({pluginFilterValue(*plugin, params)});
    LastFilter done{name, pluginFilterFn(plugin, params, canvas, error), error, m.layerCopy, m.overlap};
    QApplication::setOverrideCursor(Qt::WaitCursor);
    session->applyFilterNow(makePluginFilter(session, done.fn, error, m.layerCopy, m.overlap), name, m.layerCopy);
    session->finishLate(); // son échec se dit tout de suite
    QApplication::restoreOverrideCursor();
    return done;
}

bool runFrequencySeparation(QWidget* parent, Session* session)
{
    using Method = img::FrequencySplit::Method;
    const QString name = QObject::tr("Séparation de fréquences");
    AdjustDialog dlg(parent, session, name);
    QDoubleSpinBox* radius = field(dlg, QObject::tr("Rayon :"), 0.1, 100, remembered(QStringLiteral("frequencyRadius"), 4), 1, QObject::tr("pixels"));
    radius->setObjectName(QStringLiteral("frequencyRadius"));
    radius->setToolTip(QObject::tr("Assez grand pour flouter le grain, assez petit pour garder les traits. Glisser sur l'aperçu le règle aussi"));
    auto* method = new QComboBox;
    method->setObjectName(QStringLiteral("frequencyMethod"));
    method->addItems({QObject::tr("Gaussien"), QObject::tr("Médian"), QObject::tr("Bilatéral")});
    method->setToolTip(QObject::tr("Médian et Bilatéral évitent que les couleurs bavent de part et d'autre d'un contour"));
    method->setCurrentIndex(std::clamp(static_cast<int>(remembered(QStringLiteral("frequencyMethod"), 0)), 0, 2));
    dlg.addRow(QObject::tr("Méthode :"), method);
    const int first = dlg.rowCount();
    QDoubleSpinBox* tolerance = field(dlg, QObject::tr("Tolérance :"), 1, 100, remembered(QStringLiteral("frequencyTolerance"), 10), 0, QStringLiteral("%"));
    tolerance->setObjectName(QStringLiteral("frequencyTolerance"));
    tolerance->setToolTip(QObject::tr("Plus elle est basse, plus les contours restent dans la basse fréquence"));
    const auto tolerant = [&dlg, method, first, last = dlg.rowCount()] { dlg.enableRows(first, last, method->currentIndex() == static_cast<int>(Method::Bilateral)); };
    QObject::connect(method, &QComboBox::currentIndexChanged, &dlg, [&dlg, tolerant] {
        tolerant();
        dlg.changed();
    });
    tolerant();
    const auto settings = [=] {
        return img::FrequencySplit{static_cast<float>(radius->value()), static_cast<Method>(method->currentIndex()), static_cast<float>(tolerance->value())};
    };

    // Le calcul de l'aperçu se fait dans un autre fil : il ne lit que ses paramètres
    const auto splitOf = [](const img::json::Value& p) {
        const auto& v = p.items();
        return img::FrequencySplit{static_cast<float>(v[0].toNumber()), static_cast<Method>(static_cast<int>(v[1].toNumber())), static_cast<float>(v[2].toNumber())};
    };
    PluginPreview::Process process;
    process.leftName = QObject::tr("Basse fréquence");
    process.rightName = QObject::tr("Haute fréquence");
    process.overlap = [splitOf](const img::json::Value& p) { return img::frequencyReach(splitOf(p)); };
    process.smallest = [splitOf](const img::json::Value& p) { return std::min(1.0, 1.0 / splitOf(p).radius); };
    process.split = [splitOf, linear = img::linearLight(session->doc().color.format)](img::FloatImage& low, img::FloatImage& high, int w, int h, double scale,
                                                                                      const img::json::Value& p) {
        // Un document 32 bits se calcule en lumière linéaire
        const auto each = [](img::FloatImage& px, const auto& fn) {
            for (size_t i = 0; i < px.size(); ++i)
                if (i % 4 != 3) px[i] = fn(std::clamp(px[i], 0.f, 1.f));
        };
        if (linear) {
            each(low, [](float v) { return img::srgbToLinear(v); });
            high = low;
        }
        img::FrequencySplit split = splitOf(p);
        split.radius = static_cast<float>(split.radius * scale);
        img::lowFrequency(low, w, h, split);
        img::highFrequency(high, low);
        if (linear)
            for (img::FloatImage* px : {&low, &high}) each(*px, [](float v) { return img::linearToSrgb(v); });
    };
    auto* left = new QWidget;
    auto* column = new QVBoxLayout(left);
    column->setContentsMargins(0, 0, 6, 0);
    auto* view = new PluginPreview(session, process);
    view->setAdjusts([radius, from = 0.0](bool started, double dx) mutable {
        if (started) from = radius->value();
        else radius->setValue(from * std::pow(2.0, dx / 120)); // le rayon double tous les 120 points
    });
    column->addWidget(view, 1);
    QHBoxLayout* bar = previewBar(view);
    bar->addStretch(1);
    column->addLayout(bar);
    dlg.setOwnPreview(left, [view, settings](bool shown) {
        const img::FrequencySplit s = settings();
        const img::json::Value params = img::json::Value::array({img::json::Value(static_cast<double>(s.radius)), img::json::Value(static_cast<double>(static_cast<int>(s.method))),
                                                                 img::json::Value(static_cast<double>(s.tolerance))});
        view->setEffectShown(shown);
        view->setParams(params);
    });
    const QSize room = parent && parent->screen() ? parent->screen()->availableSize() : QSize(1280, 800);
    dlg.resize(std::min(1180, room.width() * 9 / 10), std::max(dlg.sizeHint().height(), std::min(760, room.height() * 85 / 100)));
    QObject::connect(&dlg, &QDialog::finished, view, &PluginPreview::stop);
    if (!dlg.run(name)) return false;

    const img::FrequencySplit split = settings();
    if (dlg.ordinary()) { // une action rejouée ne change pas les réglages retenus
        remember(QStringLiteral("frequencyRadius"), radius->value());
        remember(QStringLiteral("frequencyMethod"), method->currentIndex());
        remember(QStringLiteral("frequencyTolerance"), tolerance->value());
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    img::Document edited = session->doc();
    const bool done = img::separateFrequencies(edited, split, {name.toStdString(), QObject::tr("Basse fréquence").toStdString(), QObject::tr("Haute fréquence").toStdString()});
    if (done) session->commitFilterLayer(std::move(edited), false, name);
    QApplication::restoreOverrideCursor();
    return done;
}

void runFilterLayer(QWidget* parent, Session* session, img::FilterLayer::Kind kind, const QString& name, int index, const QColor& background)
{
    using enum img::FilterLayer::Kind;
    const img::Document before = session->doc();
    const bool creating = index < 0;
    if (!creating && (index >= before.layerCount() || !before.layer(index).filterLayer)) return;
    img::FilterLayer filter = creating ? img::FilterLayer{kind} : *before.layer(index).filterLayer;
    if (creating && filter.seeded()) filter.seed = QRandomGenerator::global()->generate();
    if (creating) {
        filter.more.resize(img::FilterLayer::moreCount(kind));
        if (kind == Pointillize)
            for (size_t i = 0; const float v : rgbOf(background)) filter.setting(++i) = v;
    }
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
    case Crystallize: configureCrystallize(parent, session, &edit); break;
    case Mezzotint: configureMezzotint(parent, session, &edit); break;
    case Diffuse: configureDiffuse(parent, session, &edit); break;
    case TraceContour: configureTraceContour(parent, session, &edit); break;
    case Wind: configureWind(parent, session, &edit); break;
    case HsbHsl: configureHsbHsl(parent, session, &edit); break;
    case SmartBlur: configureSmartBlur(parent, session, &edit); break;
    case Custom: configureCustom(parent, session, &edit); break;
    case ColorHalftone: configureColorHalftone(parent, session, &edit); break;
    case Pointillize: configurePointillize(parent, session, background, &edit); break;
    case ReduceNoise: configureReduceNoise(parent, session, &edit); break;
    case OilPaint: configureOilPaint(parent, session, &edit); break;
    case LensBlur: configureLensBlur(parent, session, nullptr, &edit); break;
    case Displace:
        if (const QString refusal = configureDisplaceLayer(parent, session, edit); !refusal.isEmpty()) QMessageBox::warning(parent, QObject::tr("Imagine"), refusal);
        break;
    default: edit.accepted = creating; break;
    }
    if (!edit.accepted || !edit.filter.valid() || (!creating && filter == edit.filter)) return;
    const QString label = creating ? QObject::tr("Nouveau calque de filtre « %1 »") : QObject::tr("Modifier le calque de filtre « %1 »");
    session->commitFilterLayer(std::move(trial), creating, label.arg(name));
    edit.keepShown();
}

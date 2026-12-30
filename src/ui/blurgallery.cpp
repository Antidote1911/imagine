// Galerie d'effets de flou. Les épingles et leurs poignées se règlent directement
// sur le document (PhotoCraft, dialogs/blur_pins et imaging/ui/blur_pins).
#include "filterdialogs.h"

#include "adjustdialogs.h"
#include "scaledslider.h"
#include "canvaswidget.h"
#include "imagepick.h"
#include "core/geometry.h"
#include "core/smartobject.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLineEdit>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QKeyEvent>
#include <QApplication>
#include <QListWidget>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

enum Kind { Field, Iris, Tilt, Path, Spin, Count };
constexpr int maxPins = 64, maxPoints = 16; // épingles ou tracés par effet, points par tracé
constexpr double hit = 7, ring = 22;
constexpr double degrees = 180.0 / std::numbers::pi;

struct Pin {
    QPointF pos{0.5, 0.5};
    double amount = 15, rx = 0.35, ry = 0.25, angle = 0, roundness = 0, feather = 0.5;
    double focus = 0.1, transition = 0.15;
    QPointF turn; // Flou de rotation : le point de rotation, dans l'ellipse (1 au bout de chaque axe)
    double exponent() const { return 2 + roundness * 0.06; }
};

struct Effect {
    bool enabled = false;
    std::vector<Pin> pins{Pin{}};
    size_t selected = 0;
    Pin& current() { return pins[selected]; }
};

struct Gallery {
    std::array<Effect, Count> effects;
    std::vector<img::BlurPath> paths{img::BlurPath{}};
    size_t selectedPath = 0;
    // Une liste vide, que peut donner un filtre enregistré : le flou de tracé ne change rien (PhotoCraft #31526). « paths » garde
    // alors les réglages du prochain tracé
    bool noPath = false;
    img::GalleryEffects extra; // bokeh et bruit
    img::Strobe strobe;        // effets de mouvement
    img::BlurPath& path() { return paths[selectedPath]; }

    explicit Gallery(int first)
    {
        effects[size_t(first)].enabled = true;
        auto& spin = effects[Spin].current();
        spin.rx = spin.ry = 0.3;
    }

    // Conserver dans Dernier filtre une copie des valeurs, indépendante de la boîte de dialogue.
    FilterFn filter(img::Rect bounds, double reduced = 1) const
    {
        std::vector<img::FieldPin> field;
        std::vector<img::IrisPin> iris;
        std::vector<img::SpinPin> spin;
        if (effects[Field].enabled)
            for (const Pin& p : effects[Field].pins) field.push_back({float(p.pos.x()), float(p.pos.y()), float(p.amount)});
        if (effects[Iris].enabled)
            for (const Pin& p : effects[Iris].pins)
                iris.push_back({float(p.pos.x()), float(p.pos.y()), float(p.rx), float(p.ry), float(p.angle), float(p.roundness), float(p.feather), float(p.amount)});
        if (effects[Spin].enabled)
            for (const Pin& p : effects[Spin].pins)
                spin.push_back({float(p.pos.x()), float(p.pos.y()), float(p.rx), float(p.ry), float(p.angle), float(p.amount), float(p.turn.x()), float(p.turn.y())});
        const auto tilt = effects[Tilt].enabled ? std::optional{effects[Tilt].pins.front()} : std::nullopt;
        const auto lines = effects[Path].enabled && !noPath ? paths : std::vector<img::BlurPath>{};
        auto render = [=, fx = extra, flashes = strobe, scale = float(reduced)](img::Rect area, img::FloatImage& px, img::FloatImage& black, const img::DocumentColor& c, int w, int h, int x0, int y0) {
            area = area.translated(-x0, -y0);
            const auto focus = [&](img::FloatImage& p, img::GalleryTrace* trace) {
                if (!field.empty()) img::fieldBlur(p, w, h, field, area, trace);
                if (!iris.empty()) img::irisBlur(p, w, h, iris, area, trace);
                if (tilt) img::tiltShift(p, w, h, float(tilt->amount), float(tilt->pos.x()), float(tilt->pos.y()), float(tilt->angle),
                                         float(tilt->focus), float(tilt->transition), area, trace);
            };
            const auto motion = [&](img::FloatImage& p, img::GalleryTrace* trace) {
                if (!lines.empty()) img::pathBlur(p, w, h, lines, area, trace, flashes);
                if (!spin.empty()) img::spinBlur(p, w, h, spin, area, trace, flashes);
            };
            img::blurGallery(px, black, c, w, h, area, fx, focus, motion, scale);
        };
        auto at = [render](img::Rect r) {
            return [render, r](img::FloatImage& px, int w, int h, int x0, int y0) {
                img::FloatImage none;
                render(r, px, none, {}, w, h, x0, y0);
            };
        };
        const auto place = [](const img::FilterArea& area, const img::Mask& sel) {
            return !area.content.empty() ? area.content : sel.empty() ? area.canvas : sel.bounds();
        };
        FilterFn fn(at(bounds), img::FilterReach::Layer, {img::FilterSamples::Channels, {}, {}});
        fn.atBounds = [at, place](const img::FilterArea& area, const img::Mask& sel) { return at(place(area, sel)); };
        // Le bokeh et le bruit choisissent les pixels à leur clarté, que toutes les couches font ensemble
        if (extra.any())
            fn.exactAtBounds = [render, place](const img::FilterArea& area, const img::Mask& sel) {
                return img::FilterExact{img::FilterSamples::Together, std::bind_front(render, place(area, sel)), {}};
            };
        // Positions et cadres relatifs, intensités en pixels
        return std::move(fn).withPartial(-1, [gallery = *this, bounds, reduced](double scale) {
            Gallery small = gallery;
            for (const Kind kind : {Field, Iris, Tilt})
                for (Pin& p : small.effects[kind].pins) p.amount *= scale;
            for (img::BlurPath& p : small.paths) p.speed *= static_cast<float>(scale);
            FilterFn made = small.filter(bounds, reduced * scale);
            made.partial = nullptr;
            return made;
        });
    }
};

// Même état pour les actions et les filtres dynamiques. Les positions et les rayons sont relatifs
// au contenu, indépendants du zoom, de la taille du document et de la boîte de dialogue.
constexpr int maxState = 131072;

// turn : avec le point de rotation, que les états d'avant la version 4 n'ont pas
QJsonArray pinValues(const Pin& p, bool turn)
{
    QJsonArray v{p.pos.x(), p.pos.y(), p.amount, p.rx, p.ry, p.angle, p.roundness, p.feather, p.focus, p.transition};
    if (turn) {
        v.append(p.turn.x());
        v.append(p.turn.y());
    }
    return v;
}

bool within(const QJsonValue& value, double low, double high)
{
    return value.isDouble() && value.toDouble() >= low && value.toDouble() <= high;
}

bool readPin(const QJsonArray& v, int kind, Pin& p, bool turn)
{
    if (v.size() != (turn ? 12 : 10) || !within(v[0], 0, 1) || !within(v[1], 0, 1) || !within(v[2], 0, kind == Spin ? 360 : 500)
        || !within(v[3], 0.01, 1) || !within(v[4], 0.01, 1) || !within(v[5], -180, 180)
        || !within(v[6], 0, 100) || !within(v[7], 0, 0.99) || !within(v[8], 0, 1) || !within(v[9], 0.01, 1)) return false;
    p = {{v[0].toDouble(), v[1].toDouble()}, v[2].toDouble(), v[3].toDouble(), v[4].toDouble(), v[5].toDouble(),
         v[6].toDouble(), v[7].toDouble(), v[8].toDouble(), v[9].toDouble(), {}};
    if (!turn) return true;
    if (!within(v[10], -1, 1) || !within(v[11], -1, 1)) return false;
    p.turn = {v[10].toDouble(), v[11].toDouble()};
    return true;
}

QJsonObject pathValues(const img::BlurPath& path, bool shapes = false)
{
    QJsonArray points;
    for (const auto& p : path.points) points.append(QJsonArray{p[0], p[1]});
    QJsonObject out{{"points", points}, {"speed", path.speed}, {"taper", path.taper}};
    if (shapes) {
        out["centered"] = path.centered;
        out["ends"] = QJsonArray{path.ends[0].speed, path.ends[0].angle, path.ends[1].speed, path.ends[1].angle};
        // Une courbure s'ajoute au bout : une version d'Imagine qui n'en lit pas refuse l'état au lieu de la perdre
        if (path.ends[0].bend != 0 || path.ends[1].bend != 0) {
            QJsonArray ends = out["ends"].toArray();
            ends.append(path.ends[0].bend);
            ends.append(path.ends[1].bend);
            out["ends"] = ends;
        }
    }
    return out;
}

bool readPath(const QJsonObject& v, img::BlurPath& path, bool shapes = false)
{
    const auto points = v["points"].toArray();
    if (points.size() < 2 || points.size() > maxPoints || !within(v["speed"], 0, 500) || !within(v["taper"], 0, 100)) return false;
    path.points.clear();
    for (const auto& point : points) {
        const auto p = point.toArray();
        if (p.size() != 2 || !within(p[0], 0, 1) || !within(p[1], 0, 1)) return false;
        path.points.push_back({float(p[0].toDouble()), float(p[1].toDouble())});
    }
    path.speed = float(v["speed"].toDouble());
    path.taper = float(v["taper"].toDouble());
    path.centered = true;
    path.ends = {};
    if (!shapes) return true;
    const auto ends = v["ends"].toArray();
    if (!v["centered"].isBool() || (ends.size() != 4 && ends.size() != 6)) return false;
    path.centered = v["centered"].toBool();
    for (const int i : {0, 1}) {
        if (!within(ends[2 * i], 0, 200) || !within(ends[2 * i + 1], -180, 180)) return false;
        path.ends[size_t(i)] = {float(ends[2 * i].toDouble()), float(ends[2 * i + 1].toDouble())};
        if (ends.size() == 4) continue;
        if (!within(ends[4 + i], -180, 180)) return false;
        path.ends[size_t(i)].bend = float(ends[4 + i].toDouble());
    }
    return true;
}

QJsonArray extraValues(const img::GalleryEffects& e)
{
    return {e.light, e.color, e.rangeLow, e.rangeHigh, e.noise, e.size, e.roughness, e.tint, e.highlights};
}

bool readExtra(const QJsonArray& v, img::GalleryEffects& e)
{
    if (v.size() != 9) return false;
    for (int i = 0; i < 9; ++i)
        if (!within(v[i], 0, i == 2 || i == 3 ? 255 : 100)) return false;
    const auto at = [&](int i) { return float(v[i].toDouble()); };
    e = {at(0), at(1), at(2), at(3), at(4), at(5), at(6), at(7), at(8), {}};
    return e.rangeLow <= e.rangeHigh;
}

QJsonObject motionValues(const Gallery& g)
{
    return {{"noise", int(g.extra.kind)}, {"strobe", QJsonArray{g.strobe.strength, g.strobe.flashes, g.strobe.duration}}};
}

bool readMotion(const QJsonObject& v, Gallery& g)
{
    const auto s = v["strobe"].toArray();
    const int kind = v["noise"].toInt(-1);
    if (kind < 0 || kind > int(img::GalleryEffects::Noise::Uniform) || s.size() != 3 || !within(s[0], 0, 100) || !within(s[1], 1, 100) || !within(s[2], 0, 90)) return false;
    g.extra.kind = img::GalleryEffects::Noise(kind);
    g.strobe = {float(s[0].toDouble()), float(s[1].toDouble()), float(s[2].toDouble())};
    return true;
}

// Des réglages que les états jusqu'à la version 3 ne disent pas
bool hasMotion(const Gallery& g)
{
    return g.extra.kind != img::GalleryEffects::Noise::Grain || g.strobe != img::Strobe{}
           || std::ranges::any_of(g.paths, [](const img::BlurPath& p) { return !p.centered || p.shaped(); })
           || std::ranges::any_of(g.effects[Spin].pins, [](const Pin& p) { return !p.turn.isNull(); });
}

// Version 1 : un seul tracé, au premier niveau. Version 2 : la liste « paths » et le tracé choisi ; elle ne sert qu'à
// partir de deux tracés, ou sans aucun, pour qu'une version d'Imagine qui n'en lit qu'un refuse l'état au lieu d'en perdre. Version 3, de même :
// la version 2 et les réglages « extra » du bokeh et du bruit, dès qu'ils ne sont plus ceux du départ.
// Version 4, encore de même : la version 3, le type de bruit, le stroboscope, les formes de flou et les points de rotation
QString encode(const Gallery& gallery, int kind)
{
    const int version = hasMotion(gallery) ? 4 : gallery.extra != img::GalleryEffects{} ? 3 : gallery.paths.size() == 1 && !gallery.noPath ? 1 : 2;
    QJsonArray effects;
    for (const auto& e : gallery.effects) {
        QJsonArray pins;
        for (const auto& pin : e.pins) pins.append(pinValues(pin, version == 4));
        effects.append(QJsonObject{{"enabled", e.enabled}, {"selected", int(e.selected)}, {"pins", pins}});
    }
    QJsonObject state = version == 1 ? pathValues(gallery.paths.front()) : QJsonObject{};
    state["version"] = version;
    state["current"] = kind;
    state["effects"] = effects;
    if (version >= 3) state["extra"] = extraValues(gallery.extra);
    if (version == 4) state["motion"] = motionValues(gallery);
    if (version > 1) {
        QJsonArray paths;
        if (!gallery.noPath)
            for (const auto& p : gallery.paths) paths.append(pathValues(p, version == 4));
        state["paths"] = paths;
        state["selectedPath"] = int(gallery.selectedPath);
    }
    return QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
}

std::optional<Gallery> decode(const QString& text, int& kind)
{
    if (text.size() > maxState) return {};
    const auto state = QJsonDocument::fromJson(text.toUtf8()).object();
    const int current = state["current"].toInt(-1);
    const int version = state["version"].toInt();
    const auto effects = state["effects"].toArray();
    if (version < 1 || version > 4 || current < 0 || current >= Count || effects.size() != Count) return {};
    Gallery gallery(current);
    for (int i = 0; i < Count; ++i) {
        const auto src = effects[i].toObject();
        const auto pins = src["pins"].toArray();
        const int selected = src["selected"].toInt(-1);
        if (!src["enabled"].isBool() || pins.size() > (i == Tilt || i == Path ? 1 : maxPins)
            || selected < 0 || selected >= pins.size()) return {};
        auto& e = gallery.effects[size_t(i)];
        e.enabled = src["enabled"].toBool();
        e.selected = size_t(selected);
        e.pins.resize(size_t(pins.size()));
        for (qsizetype j = 0; j < pins.size(); ++j)
            if (!readPin(pins[j].toArray(), i, e.pins[size_t(j)], version == 4)) return {};
    }
    if (version == 1) {
        if (!readPath(state, gallery.path())) return {};
    } else {
        const auto paths = state["paths"].toArray();
        const int selected = state["selectedPath"].toInt(-1);
        gallery.noPath = state["paths"].isArray() && paths.isEmpty();
        if (paths.size() > maxPins || selected < 0 || (selected >= paths.size() && !(gallery.noPath && selected == 0))) return {};
        gallery.paths.resize(std::max<size_t>(size_t(paths.size()), 1));
        gallery.selectedPath = size_t(selected);
        for (qsizetype j = 0; j < paths.size(); ++j)
            if (!readPath(paths[j].toObject(), gallery.paths[size_t(j)], version == 4)) return {};
    }
    if (version >= 3 && !readExtra(state["extra"].toArray(), gallery.extra)) return {};
    if (version == 4 && !readMotion(state["motion"].toObject(), gallery)) return {};
    kind = current;
    return gallery;
}

enum Part { None, Center, Pivot, Ring, Axis, Feather, Round, Turn, Focus, Transition, PathPoint, PathLine, Shape, Bend };
struct Handle {
    Part part = None;
    int index = 0;
    QPointF pos; // coordonnées du document
    size_t path = 0;
};

QPointF rotate(QPointF p, double angle)
{
    const double sn = std::sin(angle / degrees), cs = std::cos(angle / degrees);
    return {p.x() * cs - p.y() * sn, p.x() * sn + p.y() * cs};
}

class GalleryEditor : public QObject {
public:
    GalleryEditor(AdjustDialog& dlg, CanvasWidget* view, img::Rect bounds, int first);
    ~GalleryEditor() override
    {
        if (view_) view_->hideObjectControls(false);
    }
    FilterFn filter() const { return gallery_.filter(bounds_); }
    void remember() const
    {
        // Une nouvelle galerie reprend la forme et l'intensité de l'épingle choisie pour chaque effet.
        QSettings settings;
        for (int i : {Field, Iris, Tilt, Spin}) {
            const auto& e = gallery_.effects[size_t(i)];
            if (!e.enabled) continue;
            Pin start = e.pins[e.selected];
            if (i != Tilt) start.pos = {0.5, 0.5};
            settings.setValue(QStringLiteral("filter/blurGallery/%1").arg(i), QJsonDocument(pinValues(start, false)).toJson(QJsonDocument::Compact));
        }
    }

private:
    AdjustDialog& dlg_;
    QPointer<CanvasWidget> view_;
    img::Rect bounds_;
    int kind_;
    Gallery gallery_;
    bool pinsVisible_ = QSettings().value(QStringLiteral("view/editPins"), true).toBool();
    bool syncing_ = false, space_ = false, alt_ = false;
    std::optional<QPointF> pan_; // Espace : le point de l'image tenu par la main
    QLineEdit* state_ = nullptr;
    QWidget* overlay_ = nullptr;
    QListWidget* list_ = nullptr;
    QWidget* pinRow_ = nullptr;
    QComboBox* choice_ = nullptr;
    QPushButton* remove_ = nullptr;
    QLabel* hint_ = nullptr;
    QWidget* options_ = nullptr;
    QGridLayout* grid_ = nullptr;
    struct Control {
        QLabel* label;
        QDoubleSpinBox* field;
        QSlider* slider;
        void show(bool on) const
        {
            label->setVisible(on);
            field->setVisible(on);
            slider->setVisible(on);
        }
    };
    Control amount_{}, taper_{};
    // Un curseur par réglage des formes de flou : vitesse, direction et courbure du premier point, puis du dernier
    std::array<Control, 6> shapes_{};
    QCheckBox *centered_ = nullptr, *editShapes_ = nullptr;
    QComboBox* noiseKind_ = nullptr;
    float& shape(int i)
    {
        auto& end = gallery_.path().ends[size_t(i / 3)];
        return i % 3 == 0 ? end.speed : i % 3 == 1 ? end.angle : end.bend;
    }
    // La flèche d'un bout : sa base, à la distance de l'anneau, sa pointe, plus loin de la longueur du flou
    std::pair<QPointF, QPointF> arrow(int end) const;
    // Une place de la flèche courbée, de 0 (sa base) à 1 (sa pointe)
    QPointF arrowPoint(int end, double t) const;
    static double tangent(const img::BlurPath& path, int end, double w, double h);
    QGroupBox* tiltOptions_ = nullptr;
    QGroupBox* pathOptions_ = nullptr;
    // Les curseurs du bokeh et du bruit, chacun sur son réglage
    struct Extra {
        QDoubleSpinBox* field;
        QSlider* slider;
        float& (*value)(Gallery&);
    };
    std::vector<Extra> extras_;
    std::array<std::optional<img::GalleryEffects>, 3> noises_; // les derniers réglages de chaque type de bruit
    void addExtra(QGridLayout* grid, const QString& name, const QString& label, float& (*value)(Gallery&), int minimum, int maximum, const QString& suffix);

    Effect& effect() { return gallery_.effects[size_t(kind_)]; }
    Pin& pin() { return effect().current(); }
    // Les épingles de l'effet choisi, ou ses tracés
    size_t count() { return kind_ == Path ? (gallery_.noPath ? 0 : gallery_.paths.size()) : effect().pins.size(); }
    size_t& selected() { return kind_ == Path ? gallery_.selectedPath : effect().selected; }
    int maximum() const { return kind_ == Spin ? 360 : 500; }
    double side() const { return std::min(bounds_.w, bounds_.h); }
    QPointF doc(QPointF p) const { return {bounds_.x + p.x() * bounds_.w, bounds_.y + p.y() * bounds_.h}; }
    QPointF fraction(QPointF p) const
    {
        return {std::clamp((p.x() - bounds_.x) / bounds_.w, 0., 1.), std::clamp((p.y() - bounds_.y) / bounds_.h, 0., 1.)};
    }
    QPointF screen(QPointF p) const { return view_->viewRotation().map(view_->fromDoc(p)); }
    QPointF irisPoint(const Pin& p, double u, double v) const
    {
        return doc(p.pos) + rotate({u * p.rx * side(), v * p.ry * side()}, p.angle);
    }
    QPointF bandPoint(const Pin& p, double across, double along) const
    {
        return doc(p.pos) + rotate({along, across}, -p.angle);
    }
    std::vector<Handle> handles();
    Handle target(QPointF at);
    Qt::CursorShape cursor(QPointF at);
    void press(QPointF at);
    void move(QPointF at);
    void release();
    static void shift(img::BlurPath& path, QPointF by);
    void removePin();
    void sync(bool changed);
    void paint(QPainter& painter);
    Control control(const QString& name);
    Handle held_;
    QPointF from_, last_;
    Pin start_;
    std::optional<Gallery> before_;

    bool eventFilter(QObject*, QEvent* e) override
    {
        if (e->type() == QEvent::KeyRelease && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Space && !static_cast<QKeyEvent*>(e)->isAutoRepeat()) space_ = false;
        if (e->type() == QEvent::WindowDeactivate) space_ = false;
        if (e->type() != QEvent::KeyPress) return false;
        const auto* k = static_cast<QKeyEvent*>(e);
        const int key = k->key();
        // Vue : Espace tient la main, Ctrl+plus, moins, 0 et 1 zooment, comme sans la boîte
        if (view_ && key == Qt::Key_Space) {
            space_ = true;
            return true;
        }
        if (view_ && (k->modifiers() & Qt::ControlModifier)) {
            if (key == Qt::Key_Plus || key == Qt::Key_Equal) view_->zoomStep(true);
            else if (key == Qt::Key_Minus) view_->zoomStep(false);
            else if (key == Qt::Key_0) view_->fitToWindow();
            else if (key == Qt::Key_1) view_->zoomActual();
            else return false;
            return true;
        }
        // Flèches : l'épingle choisie d'un pixel du document (Maj : 10), dans le sens de l'écran
        const QPointF arrow = key == Qt::Key_Left ? QPointF(-1, 0) : key == Qt::Key_Right ? QPointF(1, 0) : key == Qt::Key_Up ? QPointF(0, -1) : key == Qt::Key_Down ? QPointF(0, 1) : QPointF();
        if (view_ && !arrow.isNull() && !before_ && pinsVisible_ && effect().enabled) {
            const QPointF step = view_->viewRotation().inverted().map(arrow) - view_->viewRotation().inverted().map(QPointF());
            const QPointF by = step * (k->modifiers() & Qt::ShiftModifier ? 10 : 1);
            if (kind_ == Path && gallery_.noPath) return true;
            if (kind_ == Path) shift(gallery_.path(), {by.x() / bounds_.w, by.y() / bounds_.h});
            else pin().pos = fraction(doc(pin().pos) + by);
            sync(true);
            return true;
        }
        if (!before_ && (key == Qt::Key_PageDown || key == Qt::Key_PageUp) && count() > 1) {
            selected() = (selected() + (key == Qt::Key_PageDown ? 1 : count() - 1)) % count();
            sync(false);
            return true;
        }
        if (before_ && key == Qt::Key_Escape) {
            gallery_ = std::move(*before_);
            before_.reset();
            held_ = {};
            sync(true);
            return true;
        }
        return false;
    }
};

GalleryEditor::Control GalleryEditor::control(const QString& name)
{
    auto* label = new QLabel;
    auto* field = new QDoubleSpinBox;
    field->setObjectName(name);
    field->setDecimals(0);
    field->setKeyboardTracking(false);
    field->setRange(0, 100);
    auto* slider = new ScaledSlider(name == QLatin1String("galleryTaper") ? TrackScale::PathTaper : TrackScale::Linear);
    slider->setRange(0, 100);
    connect(slider, &QSlider::valueChanged, field, [field](int v) { field->setValue(v); });
    connect(field, &QDoubleSpinBox::valueChanged, this, [this, slider](double v) {
        const QSignalBlocker block(slider);
        slider->setValue(int(std::lround(v)));
        if (syncing_) return;
        const auto end = std::ranges::find(shapes_, slider, &Control::slider);
        if (kind_ != Path) pin().amount = v;
        else if (end != shapes_.end()) shape(int(end - shapes_.begin())) = float(v);
        else if (slider == taper_.slider) gallery_.path().taper = float(v);
        else gallery_.path().speed = float(v);
        sync(true);
    });
    const int row = grid_->rowCount();
    grid_->addWidget(label, row, 0);
    grid_->addWidget(field, row, 1);
    grid_->addWidget(slider, row + 1, 0, 1, 2);
    return {label, field, slider};
}

void GalleryEditor::addExtra(QGridLayout* grid, const QString& name, const QString& label, float& (*value)(Gallery&), int minimum, int maximum, const QString& suffix)
{
    auto* field = new QDoubleSpinBox;
    field->setObjectName(name);
    field->setDecimals(0);
    field->setKeyboardTracking(false);
    field->setRange(minimum, maximum);
    field->setSuffix(suffix);
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setRange(minimum, maximum);
    slider->setMinimumWidth(80);
    slider->setAccessibleName(label);
    field->setAccessibleName(label);
    connect(slider, &QSlider::valueChanged, field, [field](int v) { field->setValue(v); });
    connect(field, &QDoubleSpinBox::valueChanged, this, [this, slider, value](double v) {
        const QSignalBlocker block(slider);
        slider->setValue(int(std::lround(v)));
        if (syncing_) return;
        img::GalleryEffects& e = gallery_.extra;
        float& changed = value(gallery_);
        changed = float(v);
        // Une borne de la gamme pousse l'autre
        if (&changed == &e.rangeLow) e.rangeHigh = std::max(e.rangeHigh, e.rangeLow);
        if (&changed == &e.rangeHigh) e.rangeLow = std::min(e.rangeLow, e.rangeHigh);
        sync(true);
    });
    const int row = grid->rowCount();
    grid->addWidget(new QLabel(label), row, 0);
    grid->addWidget(slider, row, 1);
    grid->addWidget(field, row, 2);
    extras_.push_back({field, slider, value});
}

GalleryEditor::GalleryEditor(AdjustDialog& dlg, CanvasWidget* view, img::Rect bounds, int first)
    : QObject(&dlg), dlg_(dlg), view_(view), bounds_(bounds), kind_(first), gallery_(first)
{
    QSettings settings;
    for (int i : {Field, Iris, Tilt, Spin}) {
        const auto saved = settings.value(QStringLiteral("filter/blurGallery/%1").arg(i)).toByteArray();
        if (!saved.isEmpty()) readPin(QJsonDocument::fromJson(saved).array(), i, gallery_.effects[size_t(i)].current(), false);
    }
    // La sélection indique l'effet à régler. Les cases conservent la pile de flous.
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("galleryEffects"));
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->addItems({QObject::tr("Flou de profondeur de champ"), QObject::tr("Flou de diaphragme"), QObject::tr("Inclinaison-Décalage"), QObject::tr("Flou de tracé"), QObject::tr("Flou de rotation")});
    for (int i = 0; i < Count; ++i) list_->item(i)->setCheckState(i == first ? Qt::Checked : Qt::Unchecked);
    list_->setCurrentRow(first);
    list_->ensurePolished();
    list_->setFixedHeight(Count * list_->sizeHintForRow(0) + 2 * list_->frameWidth() + 4);
    list_->setMinimumWidth(std::max(270, list_->sizeHintForColumn(0) + 20));
    dlg.addRow(list_);
    options_ = new QWidget;
    grid_ = new QGridLayout(options_);
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setColumnStretch(0, 1);
    pinRow_ = new QWidget;
    auto* row = new QHBoxLayout(pinRow_);
    row->setContentsMargins(0, 0, 0, 0);
    choice_ = new QComboBox;
    choice_->setObjectName(QStringLiteral("galleryPin"));
    choice_->setAccessibleName(QObject::tr("Épingle"));
    row->addWidget(choice_, 1);
    remove_ = new QPushButton(QObject::tr("Supprimer l'épingle"));
    remove_->setObjectName(QStringLiteral("galleryRemovePin"));
    remove_->setAutoDefault(false);
    row->addWidget(remove_);
    grid_->addWidget(pinRow_, 0, 0, 1, 2);
    amount_ = control(QStringLiteral("galleryAmount"));
    taper_ = control(QStringLiteral("galleryTaper"));
    taper_.label->setText(QObject::tr("Effilé :"));
    taper_.field->setSuffix(QStringLiteral(" %"));
    tiltOptions_ = new QGroupBox;
    auto* tilt = new QGridLayout(tiltOptions_);
    auto* distortion = new QSlider(Qt::Horizontal);
    distortion->setRange(-100, 100);
    tilt->addWidget(new QLabel(QObject::tr("Distorsion :")), 0, 0);
    tilt->addWidget(distortion, 0, 1);
    tilt->addWidget(new QCheckBox(QObject::tr("Distorsion symétrique")), 1, 0, 1, 2);
    tiltOptions_->setEnabled(false);
    grid_->addWidget(tiltOptions_, grid_->rowCount(), 0, 1, 2);
    pathOptions_ = new QGroupBox;
    auto* line = new QVBoxLayout(pathOptions_);
    centered_ = new QCheckBox(QObject::tr("Flou centré"));
    centered_->setObjectName(QStringLiteral("galleryCentered"));
    centered_->setToolTip(QObject::tr("Coché, le flou prend les pixels des deux côtés et l’image reste en place. Décoché, il n’en prend que d’un côté : la traînée reste derrière, dans le sens du tracé."));
    line->addWidget(centered_);
    editShapes_ = new QCheckBox(QObject::tr("Modifier les formes de flou"));
    editShapes_->setObjectName(QStringLiteral("galleryEditShapes"));
    editShapes_->setToolTip(QObject::tr("Montre une flèche rouge à chaque bout du tracé. Sa longueur règle la vitesse à ce bout, son sens la direction du flou, et son point du milieu la courbure."));
    line->addWidget(editShapes_);
    grid_->addWidget(pathOptions_, grid_->rowCount(), 0, 1, 2);
    const std::array shapeLabels{QObject::tr("Vitesse au début :"), QObject::tr("Direction au début :"), QObject::tr("Courbure au début :"),
                                 QObject::tr("Vitesse à la fin :"), QObject::tr("Direction à la fin :"), QObject::tr("Courbure à la fin :")};
    const std::array shapeNames{"galleryStartSpeed", "galleryStartAngle", "galleryStartBend", "galleryEndSpeed", "galleryEndAngle", "galleryEndBend"};
    for (size_t i = 0; i < shapes_.size(); ++i) {
        const Control c = shapes_[i] = control(QLatin1String(shapeNames[i]));
        c.label->setText(shapeLabels[i]);
        c.field->setAccessibleName(shapeLabels[i]);
        c.slider->setAccessibleName(shapeLabels[i]);
        c.field->setRange(i % 3 ? -180 : 0, i % 3 ? 180 : 200);
        c.slider->setRange(i % 3 ? -180 : 0, i % 3 ? 180 : 200);
        c.field->setSuffix(i % 3 ? QStringLiteral(" °") : QStringLiteral(" %"));
    }
    dlg.addRow(options_);
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    hint_->setMaximumWidth(310);
    dlg.addRow(hint_);
    auto* effects = new QTabWidget;
    effects->setObjectName(QStringLiteral("galleryExtras"));
    const auto tab = [&](const QString& name) {
        auto* page = new QWidget;
        effects->addTab(page, name);
        auto* box = new QVBoxLayout(page);
        auto* grid = new QGridLayout;
        grid->setColumnStretch(1, 1);
        box->addLayout(grid);
        box->addStretch();
        return grid;
    };
    const QString percent = QStringLiteral(" %");
    QGridLayout* bokeh = tab(QObject::tr("Effets"));
    effects->setTabToolTip(0, QObject::tr("Éclaircit les zones floues de Profondeur de champ, Diaphragme et Inclinaison-Décalage, dans la gamme de lumières."));
    addExtra(bokeh, QStringLiteral("galleryBokehLight"), QObject::tr("Lumière bokeh :"), [](Gallery& g) -> float& { return g.extra.light; }, 0, 100, percent);
    addExtra(bokeh, QStringLiteral("galleryBokehColor"), QObject::tr("Couleur bokeh :"), [](Gallery& g) -> float& { return g.extra.color; }, 0, 100, percent);
    addExtra(bokeh, QStringLiteral("galleryRangeLow"), QObject::tr("Gamme de lumières :"), [](Gallery& g) -> float& { return g.extra.rangeLow; }, 0, 255, {});
    addExtra(bokeh, QStringLiteral("galleryRangeHigh"), QObject::tr("à :"), [](Gallery& g) -> float& { return g.extra.rangeHigh; }, 0, 255, {});
    QGridLayout* motion = tab(QObject::tr("Mouvement"));
    effects->setTabToolTip(1, QObject::tr("Découpe Flou de tracé et Flou de rotation en éclairs de flash, comme un stroboscope."));
    addExtra(motion, QStringLiteral("galleryStrobe"), QObject::tr("Intensité du stroboscope :"), [](Gallery& g) -> float& { return g.strobe.strength; }, 0, 100, percent);
    addExtra(motion, QStringLiteral("galleryFlashes"), QObject::tr("Nombre de flashs :"), [](Gallery& g) -> float& { return g.strobe.flashes; }, 1, 100, {});
    addExtra(motion, QStringLiteral("galleryFlashDuration"), QObject::tr("Durée du flash :"), [](Gallery& g) -> float& { return g.strobe.duration; }, 0, 90, QStringLiteral(" °"));
    extras_.back().field->setToolTip(QObject::tr("Flou de rotation seulement : l’angle que couvre chaque flash."));
    QGridLayout* noise = tab(QObject::tr("Bruit"));
    noiseKind_ = new QComboBox;
    noiseKind_->setObjectName(QStringLiteral("galleryNoiseKind"));
    noiseKind_->setAccessibleName(QObject::tr("Type :"));
    noiseKind_->addItems({QObject::tr("Grain"), QObject::tr("Gaussien"), QObject::tr("Uniforme")});
    noise->addWidget(new QLabel(QObject::tr("Type :")), 0, 0);
    noise->addWidget(noiseKind_, 0, 1, 1, 2);
    effects->setTabToolTip(2, QObject::tr("Rend du grain aux zones que le flou a lissées."));
    addExtra(noise, QStringLiteral("galleryNoise"), QObject::tr("Quantité :"), [](Gallery& g) -> float& { return g.extra.noise; }, 0, 100, percent);
    addExtra(noise, QStringLiteral("galleryNoiseSize"), QObject::tr("Taille :"), [](Gallery& g) -> float& { return g.extra.size; }, 0, 100, percent);
    addExtra(noise, QStringLiteral("galleryNoiseRoughness"), QObject::tr("Rugosité :"), [](Gallery& g) -> float& { return g.extra.roughness; }, 0, 100, percent);
    addExtra(noise, QStringLiteral("galleryNoiseColor"), QObject::tr("Couleur :"), [](Gallery& g) -> float& { return g.extra.tint; }, 0, 100, percent);
    addExtra(noise, QStringLiteral("galleryNoiseHighlights"), QObject::tr("Tons clairs :"), [](Gallery& g) -> float& { return g.extra.highlights; }, 0, 100, percent);
    dlg.addRow(effects);
    options_->setProperty("actionSkip", true);
    effects->setProperty("actionSkip", true);
    state_ = new QLineEdit(&dlg);
    state_->setObjectName(QStringLiteral("blurGalleryState"));
    state_->setMaxLength(maxState);
    state_->hide();
    connect(state_, &QLineEdit::textChanged, this, [this](const QString& text) {
        auto saved = decode(text, kind_);
        if (saved) gallery_ = std::move(*saved);
        sync(saved.has_value());
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int i) {
        if (i < 0 || syncing_) return;
        kind_ = i;
        sync(false);
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (syncing_) return;
        kind_ = list_->row(item);
        effect().enabled = item->checkState() == Qt::Checked;
        sync(true);
    });
    connect(choice_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_ || i < 0) return;
        selected() = size_t(i);
        sync(false);
    });
    connect(remove_, &QPushButton::clicked, this, &GalleryEditor::removePin);
    connect(centered_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        gallery_.path().centered = on;
        sync(true);
    });
    connect(editShapes_, &QCheckBox::toggled, this, [this] { sync(false); });
    connect(noiseKind_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_ || i < 0) return;
        // Chaque type retrouve ses réglages tant que la boîte est ouverte
        img::GalleryEffects& now = gallery_.extra;
        noises_[size_t(now.kind)] = now;
        const auto kind = img::GalleryEffects::Noise(i);
        if (const auto& was = noises_[size_t(kind)]) now.noise = was->noise, now.size = was->size, now.roughness = was->roughness, now.tint = was->tint, now.highlights = was->highlights;
        now.kind = kind;
        sync(true);
    });
    for (const auto key : {Qt::Key_Delete, Qt::Key_Backspace})
        connect(new QShortcut(QKeySequence(key), &dlg), &QShortcut::activated, this, &GalleryEditor::removePin);
    dlg.setReset([this, first] {
        held_ = {};
        before_.reset();
        gallery_ = Gallery(first);
        kind_ = first;
        sync(true);
    });
    if (view_) {
        dlg.showPane();
        overlay_ = imagepick::attachDrag(&dlg, {
            [this] { return pinsVisible_ && effect().enabled; },
            [this](QPointF p, Qt::KeyboardModifiers m) {
                dlg_.setFocus(); // les flèches, Suppr et Page suivante vont à l'épingle, plus à un curseur
                if (space_) pan_ = p;
                else if (alt_ = m & Qt::AltModifier; !(m & Qt::ControlModifier)) press(p); // Ctrl : les épingles laissent le clic (PhotoCraft)
            },
            [this](QPointF p) {
                if (pan_) view_->panBy(screen(p) - screen(*pan_));
                else move(p);
            },
            [this](QPointF) { release(); },
            [this](QPainter& p) { if (pinsVisible_ && effect().enabled) paint(p); },
            [this](QPointF p) {
                alt_ = QApplication::keyboardModifiers() & Qt::AltModifier;
                return space_ || pan_ ? Qt::OpenHandCursor : cursor(p);
            }});
        view_->hideObjectControls(true);
        if (overlay_) connect(view_, &CanvasWidget::viewChanged, overlay_, qOverload<>(&QWidget::update));
    }
    dlg.installEventFilter(this);
    sync(false);
    imagepick::placeBeside(&dlg, view_);
}

void GalleryEditor::removePin()
{
    if (!effect().enabled || count() <= 1 || before_) return;
    const auto erase = [this](auto& items) { items.erase(items.begin() + std::ptrdiff_t(selected())); };
    if (kind_ == Path) erase(gallery_.paths);
    else erase(effect().pins);
    if (selected()) --selected();
    sync(true);
}

// Le tracé entier, sans sortir de l'image ni se déformer
void GalleryEditor::shift(img::BlurPath& path, QPointF by)
{
    for (const size_t axis : {0, 1}) {
        const auto [low, high] = std::ranges::minmax(path.points, {}, [axis](const auto& p) { return p[axis]; });
        const float d = std::clamp(float(axis ? by.y() : by.x()), -low[axis], 1 - high[axis]);
        for (auto& p : path.points) p[axis] = std::clamp(p[axis] + d, 0.f, 1.f);
    }
}

void GalleryEditor::release()
{
    // Un clic sans glisser ne laisse pas de tracé sans longueur
    const auto& points = gallery_.path().points;
    if (before_ && kind_ == Path && (gallery_.paths.size() > before_->paths.size() || before_->noPath) && std::ranges::all_of(points, [&](const auto& p) { return p == points[0]; })) {
        gallery_ = std::move(*before_);
        before_.reset();
        sync(true);
    }
    held_ = {};
    before_.reset();
    pan_.reset();
}

void GalleryEditor::sync(bool changed)
{
    syncing_ = true;
    const QSignalBlocker block(state_);
    state_->setText(encode(gallery_, kind_));
    const auto& e = effect();
    list_->setCurrentRow(kind_);
    for (int i = 0; i < Count; ++i) list_->item(i)->setCheckState(gallery_.effects[size_t(i)].enabled ? Qt::Checked : Qt::Unchecked);
    options_->setEnabled(e.enabled);
    pinRow_->setVisible(kind_ != Tilt);
    const QString label = kind_ == Path ? QObject::tr("Tracé %1") : QObject::tr("Épingle %1");
    if (choice_->count() != int(count()) || choice_->itemText(0) != label.arg(1)) {
        choice_->clear();
        for (size_t i = 0; i < count(); ++i) choice_->addItem(label.arg(i + 1));
    }
    choice_->setAccessibleName(kind_ == Path ? QObject::tr("Tracé") : QObject::tr("Épingle"));
    choice_->setCurrentIndex(int(selected()));
    remove_->setText(kind_ == Path ? QObject::tr("Supprimer le tracé") : QObject::tr("Supprimer l'épingle"));
    remove_->setEnabled(count() > 1);
    amount_.label->setText(kind_ == Spin ? QObject::tr("Angle du flou :") : kind_ == Path ? QObject::tr("Vitesse :") : QObject::tr("Flou :"));
    amount_.field->setAccessibleName(amount_.label->text());
    amount_.slider->setAccessibleName(amount_.label->text());
    amount_.field->setSuffix(kind_ == Spin ? QStringLiteral(" °") : kind_ == Path ? QStringLiteral(" %") : QObject::tr(" px"));
    amount_.slider->setMaximum(maximum());
    amount_.field->setMaximum(maximum());
    amount_.field->setValue(kind_ == Path ? gallery_.path().speed : pin().amount);
    for (const Extra& x : extras_) {
        float& value = x.value(gallery_);
        x.field->setValue(value);
        // Taille et Rugosité ne servent qu'au grain (Adobe)
        const bool film = &value == &gallery_.extra.size || &value == &gallery_.extra.roughness;
        x.field->setEnabled(!film || gallery_.extra.kind == img::GalleryEffects::Noise::Grain);
        x.slider->setEnabled(x.field->isEnabled());
    }
    noiseKind_->setCurrentIndex(int(gallery_.extra.kind));
    centered_->setChecked(gallery_.path().centered);
    for (int i = 0; i < int(shapes_.size()); ++i) {
        shapes_[size_t(i)].show(kind_ == Path && editShapes_->isChecked());
        shapes_[size_t(i)].field->setValue(shape(i));
    }
    taper_.show(kind_ == Path);
    taper_.field->setValue(gallery_.path().taper);
    pathOptions_->setVisible(kind_ == Path);
    tiltOptions_->setVisible(kind_ == Tilt);
    if (!pinsVisible_) hint_->setText(QObject::tr("Activez Affichage › Afficher › Modifier les épingles pour les régler sur l’image."));
    else if (!e.enabled) hint_->setText(QObject::tr("Cochez le flou pour le régler sur l’image."));
    else if (kind_ == Field) hint_->setText(QObject::tr("Cliquez sur l’image pour ajouter une épingle. Tournez son anneau pour régler le flou."));
    else if (kind_ == Iris) hint_->setText(QObject::tr("Cliquez pour ajouter un diaphragme. Les points intérieurs règlent le contour progressif, le carré règle l’arrondi."));
    else if (kind_ == Spin) hint_->setText(QObject::tr("Cliquez pour ajouter une ellipse. Déplacez ses poignées pour la redimensionner ou la tourner."));
    else if (kind_ == Tilt) hint_->setText(QObject::tr("Les lignes pleines délimitent la zone nette, les pointillés règlent la transition. Les deux points orientent la bande."));
    else hint_->setText(QObject::tr("Glissez sur l’image pour ajouter un tracé. Maj + clic ajoute un point au tracé choisi, glisser sa ligne le déplace."));
    if (pinsVisible_ && e.enabled && kind_ != Tilt && kind_ != Path)
        hint_->setText(hint_->text() + u' ' + QObject::tr("Suppr retire l’épingle choisie, les flèches la déplacent (Maj : de 10 px)."));
    if (pinsVisible_ && e.enabled && kind_ == Spin) hint_->setText(hint_->text() + u' ' + QObject::tr("Alt + glisser le centre place le point de rotation."));
    if (pinsVisible_ && e.enabled && kind_ == Path && count() > 1) hint_->setText(hint_->text() + u' ' + QObject::tr("Suppr retire le tracé choisi."));
    hint_->setMinimumHeight(hint_->heightForWidth(hint_->maximumWidth())); // sinon la grille coupe la phrase
    syncing_ = false;
    if (overlay_) overlay_->update();
    if (changed) dlg_.changed();
}

// La direction du tracé à un bout, dans l'image ; un point doublé ne la fait pas perdre
double GalleryEditor::tangent(const img::BlurPath& path, int end, double w, double h)
{
    const auto& p = path.points;
    for (size_t i = 1; i < p.size(); ++i) {
        const size_t b = end ? p.size() - i : i;
        const double dx = (p[b][0] - p[b - 1][0]) * w, dy = (p[b][1] - p[b - 1][1]) * h;
        if (dx != 0 || dy != 0) return std::atan2(dy, dx) * degrees;
    }
    return 0;
}

std::pair<QPointF, QPointF> GalleryEditor::arrow(int end) const
{
    const auto& path = gallery_.paths[gallery_.selectedPath];
    const auto& at = end ? path.points.back() : path.points.front();
    const QPointF from = doc({at[0], at[1]});
    const double angle = tangent(path, end, bounds_.w, bounds_.h) + path.ends[size_t(end)].angle, gap = ring / view_->zoom();
    return {from + rotate({gap / 2, 0}, angle), from + rotate({gap + path.speed * path.ends[size_t(end)].speed / 100., 0}, angle)};
}

QPointF GalleryEditor::arrowPoint(int end, double t) const
{
    const auto [from, to] = arrow(end);
    const double bend = gallery_.paths[gallery_.selectedPath].ends[size_t(end)].bend / degrees;
    if (std::abs(bend) < 1e-3) return from + (to - from) * t;
    // L'arc de cette corde, qui tourne de bend de la base à la pointe : celui de la traînée
    const double radius = 1 / (2 * std::sin(bend / 2)), a = bend * (t - 0.5);
    const double along = 0.5 + radius * std::sin(a), aside = radius * (std::cos(bend / 2) - std::cos(a));
    const QPointF v = to - from;
    return from + QPointF(v.x() * along - v.y() * aside, v.y() * along + v.x() * aside);
}

std::vector<Handle> GalleryEditor::handles()
{
    const Pin& p = pin();
    std::vector<Handle> result;
    if (kind_ == Iris || kind_ == Spin) {
        result.push_back({Axis, 0, irisPoint(p, 1, 0)});
        result.push_back({Axis, 1, irisPoint(p, 0, 1)});
        result.push_back({Axis, 2, irisPoint(p, -1, 0)});
        result.push_back({Axis, 3, irisPoint(p, 0, -1)});
        if (kind_ == Iris) {
            const double diagonal = std::pow(0.5, 1 / p.exponent());
            result.push_back({Round, 0, irisPoint(p, diagonal, -diagonal)});
            const double k = diagonal * p.feather;
            for (int x : {-1, 1})
                for (int y : {-1, 1}) result.push_back({Feather, 0, irisPoint(p, x * k, y * k)});
        }
    } else if (kind_ == Tilt) {
        for (int sign : {-1, 1})
            result.push_back({Turn, sign, bandPoint(p, sign * p.focus * side(), (ring + 2 * hit) / view_->zoom())});
    } else if (kind_ == Path && !gallery_.noPath) {
        // Les points du tracé choisi d'abord : ils l'emportent là où deux tracés se croisent
        if (editShapes_->isChecked())
            for (const int end : {0, 1}) {
                result.push_back({Shape, end, arrow(end).second, gallery_.selectedPath});
                if (const auto [from, to] = arrow(end); QLineF(screen(from), screen(to)).length() >= 24) // plus courte, la pointe la cacherait
                    result.push_back({Bend, end, arrowPoint(end, 0.5), gallery_.selectedPath});
            }
        const auto add = [&](size_t i) {
            int index = 0;
            for (const auto& point : gallery_.paths[i].points) result.push_back({PathPoint, index++, doc({point[0], point[1]}), i});
        };
        add(gallery_.selectedPath);
        for (size_t i = 0; i < gallery_.paths.size(); ++i)
            if (i != gallery_.selectedPath) add(i);
    }
    return result;
}

Handle GalleryEditor::target(QPointF at)
{
    const QPointF pos = screen(at);
    const auto distance = [&](QPointF p) { return QLineF(pos, screen(p)).length(); };
    const Pin& p = pin();
    const double radius = distance(doc(p.pos));
    if (kind_ == Spin && (distance(irisPoint(p, p.turn.x(), p.turn.y())) <= (p.turn.isNull() ? 4 : hit)))
        if (!p.turn.isNull() || alt_) return {Pivot, 0, {}};
    // Même une petite ellipse conserve une poignée centrale accessible.
    if (kind_ != Path && radius <= 4) return {Center, int(effect().selected), {}};
    for (const auto& h : handles())
        if (distance(h.pos) <= hit) return h;
    if (kind_ == Path) {
        Handle best;
        double reach = 5;
        for (size_t i = 0; i < count(); ++i) {
            const auto& points = gallery_.paths[i].points;
            for (size_t j = 1; j < points.size(); ++j) {
                const QPointF a = screen(doc({points[j - 1][0], points[j - 1][1]})), u = screen(doc({points[j][0], points[j][1]})) - a;
                const double length = QPointF::dotProduct(u, u);
                const double t = length > 0 ? std::clamp(QPointF::dotProduct(pos - a, u) / length, 0., 1.) : 0;
                const double d = QLineF(pos, a + t * u).length();
                if (d < reach || (d == reach && i == gallery_.selectedPath)) best = {PathLine, 0, {}, i}, reach = d;
            }
        }
        return best;
    }
    if (std::abs(radius - ring) <= 5) return {Ring, 0, {}};
    if (kind_ == Tilt && radius > hit) {
        const auto lineDistance = [&](double offset) {
            const QPointF a = screen(bandPoint(p, offset, 0)), b = screen(bandPoint(p, offset, 1));
            const QPointF u = b - a, v = pos - a;
            return std::abs(u.x() * v.y() - u.y() * v.x()) / QLineF(a, b).length();
        };
        for (int sign : {-1, 1}) {
            if (lineDistance(sign * p.focus * side()) <= 5) return {Focus, sign, {}};
            if (lineDistance(sign * (p.focus + p.transition) * side()) <= 5) return {Transition, sign, {}};
        }
    }
    Handle best;
    double reach = hit;
    const auto& pins = effect().pins;
    for (size_t i = 0; i < pins.size(); ++i)
        if (const double d = distance(doc(pins[i].pos)); d <= reach) best = {Center, int(i), {}}, reach = d;
    return best;
}

Qt::CursorShape GalleryEditor::cursor(QPointF at)
{
    switch (target(at).part) {
    case Center:
    case PathLine: return Qt::OpenHandCursor;
    case Axis:
    case PathPoint:
    case Shape:
    case Bend:
    case Pivot:
    case Feather: return Qt::SizeAllCursor;
    case Turn:
    case Round:
    case Ring: return Qt::PointingHandCursor;
    case Focus:
    case Transition: return Qt::SizeVerCursor;
    default: return kind_ == Tilt ? Qt::ArrowCursor : Qt::CrossCursor;
    }
}

void GalleryEditor::press(QPointF at)
{
    held_ = target(at);
    before_ = gallery_;
    const bool adding = kind_ == Path && (QApplication::keyboardModifiers() & Qt::ShiftModifier);
    if (adding) held_ = {}; // Maj + clic ajoute un point, même sur un tracé
    auto& e = effect();
    from_ = last_ = at;
    if (held_.part == Center) e.selected = size_t(held_.index);
    if (held_.part == PathPoint || held_.part == PathLine || held_.part == Shape || held_.part == Bend) gallery_.selectedPath = held_.path;
    if (held_.part == None) {
        if (kind_ == Tilt || !QRectF(bounds_.x, bounds_.y, bounds_.w, bounds_.h).contains(at)) return;
        const QPointF f = fraction(at);
        if (kind_ == Path) {
            const std::array<float, 2> q{float(f.x()), float(f.y())};
            if (gallery_.noPath) {
                gallery_.noPath = false;
                gallery_.path().points = {q, q};
            } else if (adding) {
                if (gallery_.path().points.size() >= maxPoints) return;
                gallery_.path().points.push_back(q);
            } else {
                // Un nouveau tracé reprend les réglages du précédent
                if (gallery_.paths.size() >= maxPins) return;
                img::BlurPath added = gallery_.path();
                added.points = {q, q};
                gallery_.paths.push_back(std::move(added));
                gallery_.selectedPath = gallery_.paths.size() - 1;
            }
            held_ = {PathPoint, int(gallery_.path().points.size() - 1), {}, gallery_.selectedPath};
        } else {
            if (e.pins.size() >= maxPins) return;
            Pin added = pin();
            added.pos = f;
            e.pins.push_back(added);
            e.selected = e.pins.size() - 1;
            held_ = {Center, int(e.selected), {}};
        }
    }
    start_ = pin();
    sync(held_.part == Center || held_.part == PathPoint);
}

void GalleryEditor::move(QPointF at)
{
    if (!before_ || held_.part == None || at == last_) return;
    last_ = at;
    auto& p = pin();
    const QPointF center = doc(start_.pos), d = at - center;
    const double angle = std::atan2(d.y(), d.x());
    switch (held_.part) {
    case Center: p.pos = fraction(center + at - from_); break;
    case Ring: {
        const double turn = std::remainder(angle - std::atan2(from_.y() - center.y(), from_.x() - center.x()), 2 * std::numbers::pi);
        p.amount = std::clamp(p.amount + turn / (2 * std::numbers::pi) * maximum(), 0., double(maximum()));
        from_ = at;
        break;
    }
    case Axis: {
        const double radius = std::clamp(std::hypot(d.x(), d.y()) / side(), 0.01, 1.);
        (held_.index % 2 == 0 ? p.rx : p.ry) = radius;
        p.angle = std::remainder(angle * degrees - 90 * held_.index, 360.);
        break;
    }
    case Round:
    case Feather: {
        const QPointF local = rotate(d, -start_.angle);
        const double x = std::abs(local.x() / (start_.rx * side())), y = std::abs(local.y() / (start_.ry * side()));
        if (held_.part == Round) {
            const double t = std::clamp((x + y) / 2, std::sqrt(0.5), std::pow(0.5, 0.125));
            p.roundness = std::clamp((-std::numbers::ln2 / std::log(t) - 2) / 6 * 100, 0., 100.);
        } else {
            const double m = start_.exponent();
            p.feather = std::clamp(std::pow(std::pow(x, m) + std::pow(y, m), 1 / m), 0., 0.99);
        }
        break;
    }
    case Turn:
        if (!d.isNull()) p.angle = std::remainder(std::atan2(d.x() * held_.index, d.y() * held_.index) * degrees, 180.);
        break;
    case Focus:
    case Transition: {
        const double offset = std::abs(rotate(d, start_.angle).y()) / side();
        if (held_.part == Focus) p.focus = std::min(offset, 1.);
        else p.transition = std::clamp(offset - start_.focus, 0.01, 1.);
        break;
    }
    case Pivot: {
        const QPointF local = rotate(d, -start_.angle);
        QPointF turn(local.x() / (start_.rx * side()), local.y() / (start_.ry * side()));
        if (const double far = std::hypot(turn.x(), turn.y()); far > 1) turn /= far; // dans l'ellipse
        p.turn = QLineF(screen(at), screen(center)).length() <= 4 ? QPointF() : turn; // près du centre, il y revient
        break;
    }
    case Shape: {
        auto& path = gallery_.path();
        const auto& point = held_.index ? path.points.back() : path.points.front();
        const QPointF v = at - doc({point[0], point[1]});
        const double length = std::hypot(v.x(), v.y());
        auto& end = path.ends[size_t(held_.index)];
        if (length > 0) end.angle = float(std::remainder(std::atan2(v.y(), v.x()) * degrees - tangent(path, held_.index, bounds_.w, bounds_.h), 360.));
        if (path.speed > 0) end.speed = float(std::clamp((length - ring / view_->zoom()) / path.speed * 100, 0., 200.));
        break;
    }
    case Bend: { // la flèche de l'arc : sa hauteur au milieu de la corde
        const auto [from, to] = arrow(held_.index);
        const QPointF v = to - from, m = at - (from + to) / 2;
        const double length = std::hypot(v.x(), v.y());
        if (length <= 0) break;
        const double height = (v.y() * m.x() - v.x() * m.y()) / length;
        gallery_.path().ends[size_t(held_.index)].bend = float(std::clamp(4 * std::atan(2 * height / length) * degrees, -180., 180.));
        break;
    }
    case PathPoint: {
        const auto f = fraction(at);
        gallery_.path().points[size_t(held_.index)] = {float(f.x()), float(f.y())};
        break;
    }
    case PathLine:
        gallery_.path() = before_->paths[held_.path];
        shift(gallery_.path(), {(at.x() - from_.x()) / bounds_.w, (at.y() - from_.y()) / bounds_.h});
        break;
    default: return;
    }
    sync(true);
}

void GalleryEditor::paint(QPainter& painter)
{
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor dark(0, 0, 0, 190), white(255, 255, 255, 235), blue(65, 165, 255);
    const auto stroke = [&](const QPolygonF& path, bool dashed = false) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(dark, 2.5));
        painter.drawPolyline(path);
        painter.setPen(QPen(white, 1.2, dashed ? Qt::DashLine : Qt::SolidLine));
        painter.drawPolyline(path);
    };
    const Pin& p = pin();
    const auto& e = effect();
    if (kind_ == Path && !gallery_.noPath) {
        for (const auto& path : gallery_.paths) {
            QPolygonF line;
            for (const auto& pt : path.points) line << screen(doc({pt[0], pt[1]}));
            stroke(line);
        }
        if (editShapes_->isChecked())
            for (const int end : {0, 1}) {
                QPolygonF arc;
                for (int i = 0; i <= 24; ++i) arc << screen(arrowPoint(end, i / 24.));
                const QPointF a = arc[23], b = arc[24];
                const double turn = std::atan2(b.y() - a.y(), b.x() - a.x()) * degrees;
                for (const auto& pen : {QPen(dark, 4), QPen(QColor(255, 70, 60), 2)}) {
                    painter.setPen(pen);
                    painter.setBrush(Qt::NoBrush);
                    painter.drawPolyline(arc);
                    for (const double side : {150., -150.}) painter.drawLine(b, b + rotate({11, 0}, turn + side));
                }
            }
    } else if (kind_ == Iris || kind_ == Spin) {
        const double power = 2 / p.exponent();
        const auto axis = [power](double t) { return std::copysign(std::pow(std::abs(t), power), t); };
        QPolygonF outer, inner;
        for (int i = 0; i <= 144; ++i) {
            const double a = 2 * std::numbers::pi * i / 144;
            const double x = axis(std::cos(a)), y = axis(std::sin(a));
            outer << screen(irisPoint(p, x, y));
            inner << screen(irisPoint(p, p.feather * x, p.feather * y));
        }
        stroke(outer);
        if (kind_ == Iris) stroke(inner, true);
    } else if (kind_ == Tilt) {
        const double l = (view_->width() + view_->height()) / view_->zoom() + bounds_.w + bounds_.h;
        for (int sign : {-1, 1})
            for (bool transition : {false, true}) {
                const double offset = sign * (p.focus + (transition ? p.transition : 0)) * side();
                stroke({screen(bandPoint(p, offset, -l)), screen(bandPoint(p, offset, l))}, transition);
            }
    }
    if (kind_ != Path) {
        const QPointF c = screen(doc(p.pos));
        const QRectF circle(c.x() - ring, c.y() - ring, 2 * ring, 2 * ring);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(dark, 5));
        painter.drawEllipse(circle);
        painter.setPen(QPen(white, 2));
        painter.drawEllipse(circle);
        painter.setPen(QPen(blue, 3.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawArc(circle, 90 * 16, -int(std::lround(360 * 16 * p.amount / maximum())));
        for (size_t i = 0; i < e.pins.size(); ++i) {
            const QPointF center = screen(doc(e.pins[i].pos));
            painter.setBrush(i == e.selected ? blue : dark);
            painter.setPen(QPen(white, 1.8));
            painter.drawEllipse(center, 5, 5);
        }
    }
    if (kind_ == Spin && !p.turn.isNull()) {
        const QPointF c = screen(irisPoint(p, p.turn.x(), p.turn.y()));
        for (const auto& pen : {QPen(dark, 4), QPen(white, 1.6)}) {
            painter.setPen(pen);
            painter.drawLine(c - QPointF(7, 0), c + QPointF(7, 0));
            painter.drawLine(c - QPointF(0, 7), c + QPointF(0, 7));
        }
    }
    painter.setPen(QPen(dark, 1.2));
    for (const auto& h : handles()) {
        if (h.part == Shape) continue; // la pointe de la flèche
        painter.setBrush(h.part == Bend ? QColor(255, 70, 60) : kind_ == Path && gallery_.paths.size() > 1 && h.path == gallery_.selectedPath ? blue : white);
        const QPointF c = screen(h.pos);
        if (h.part == Round) painter.drawRect(QRectF(c.x() - 4, c.y() - 4, 8, 8));
        else painter.drawEllipse(c, 4, 4);
    }
}

} // namespace

std::optional<FilterFn> recordedBlurGallery(const std::vector<std::string>& values)
{
    for (const auto& v : values)
        if (v.starts_with("l:") && v.size() <= maxState + 2) {
            int current = 0;
            if (const auto gallery = decode(QString::fromStdString(v.substr(2)), current)) return gallery->filter({});
        }
    return {};
}

std::optional<LastFilter> runBlurGallery(QWidget* parent, Session* session, CanvasWidget* view, int first)
{
    const QString name = QObject::tr("Galerie d'effets de flou");
    AdjustDialog dlg(parent, session, name);
    const auto& doc = session->doc();
    img::Rect bounds = doc.hasSelection() ? doc.selection().bounds() : doc.bounds();
    if (session->smartFilterTarget()) {
        // La sélection devient le masque filtrant. Les filtres déjà appliqués peuvent avoir élargi le calque.
        bounds = img::contentBounds(beforeSmartFilters(*doc.activeLayer()));
    }
    auto* editor = new GalleryEditor(dlg, view, bounds.empty() ? doc.bounds() : bounds, std::clamp(first, 0, int(Count) - 1));
    dlg.setFilter([session, editor] { return makeFilter(session, editor->filter()); });
    dlg.setLiveFilter([session, editor] { return liveFilter(session, editor->filter()); });
    if (!dlg.run(name)) return std::nullopt;
    editor->remember();
    return LastFilter{name, editor->filter()};
}

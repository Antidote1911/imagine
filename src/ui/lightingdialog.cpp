// Filtre › Rendu › Eclairage. Les lampes partagent les réglages de surface et de texture
// (PhotoCraft, filters_ext.rs, single_light et lighting_effects).
#include "filterdialogs.h"

#include "adjustdialogs.h"
#include "angledial.h"
#include "canvaswidget.h"
#include "imagepick.h"
#include "startfolder.h"
#include "tonalpresetrow.h"
#include "presetguard.h"

#include <QCoreApplication>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {

using Light = img::LightSpec;
using Lighting = img::LightingSpec;
using Kind = Light::Kind;
constexpr double degrees = 180.0 / std::numbers::pi;
constexpr size_t maxLights = 16;
constexpr std::array kinds{Kind::Point, Kind::Spot, Kind::Infinite};

QColor lightColor(const Light& light)
{
    return QColor::fromRgbF(light.color[0], light.color[1], light.color[2]);
}

// Un état de la boîte : 16 lumières au plus, loin de cette taille
constexpr qsizetype maxState = 32767;

struct Setup {
    Lighting spec;
    size_t selected = 0;
    Light& current() { return spec.lights[selected]; }

    QString encode() const
    {
        QJsonArray lights;
        for (const auto& l : spec.lights)
            lights.append(QJsonArray{int(l.kind), l.x, l.y, l.z, l.targetX, l.targetY, l.angle, l.elevation,
                                     l.color[0], l.color[1], l.color[2], l.intensity, l.cone, l.hotspot, l.radius});
        // Version 2 : la couleur de l'ambiance. Blanche, l'état reste celui d'avant, lisible par toutes les versions d'Imagine
        const bool tinted = std::ranges::any_of(spec.ambient, [](float v) { return v != 1; });
        QJsonObject data{{"version", tinted ? 2 : 1}, {"lights", lights}, {"selected", int(selected)},
                               {"surface", QJsonArray{spec.gloss, spec.metallic, spec.exposure, spec.ambience, int(spec.texture), spec.height, spec.whiteIsHigh}}};
        if (tinted) data["ambient"] = QJsonArray{spec.ambient[0], spec.ambient[1], spec.ambient[2]};
        return QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
    }

    static std::optional<Setup> decode(const QString& text)
    {
        const auto data = QJsonDocument::fromJson(text.toUtf8()).object();
        const auto lights = data["lights"].toArray(), surface = data["surface"].toArray();
        const int index = data["selected"].toInt(-1), version = data["version"].toInt();
        if (version < 1 || version > 2 || index < 0 || index >= lights.size() || size_t(lights.size()) > maxLights || surface.size() != 7) return {};
        const auto num = [](const QJsonValue& a, double lo, double hi) { return a.isDouble() && a.toDouble() >= lo && a.toDouble() <= hi; };
        for (int i = 0; i < 4; ++i)
            if (!num(surface[i], -100, 100)) return {};
        const int texture = surface[4].toInt(-1);
        if (texture < 0 || texture > int(Lighting::Texture::Luminance) || !num(surface[5], 0, 100) || !surface[6].isBool()) return {};
        Setup out;
        out.selected = size_t(index);
        auto& spec = out.spec;
        spec.gloss = float(surface[0].toDouble());
        spec.metallic = float(surface[1].toDouble());
        spec.exposure = float(surface[2].toDouble());
        spec.ambience = float(surface[3].toDouble());
        spec.texture = Lighting::Texture(texture);
        spec.height = float(surface[5].toDouble());
        spec.whiteIsHigh = surface[6].toBool();
        if (version == 2) {
            const auto ambient = data["ambient"].toArray();
            if (ambient.size() != 3) return {};
            for (int i = 0; i < 3; ++i) {
                if (!num(ambient[i], 0, 1)) return {};
                spec.ambient[i] = float(ambient[i].toDouble());
            }
        }
        spec.lights.clear();
        for (const auto& item : lights) {
            const auto v = item.toArray();
            if (v.size() != 15 || v[0].toInt(-1) < 0 || v[0].toInt(-1) > int(Kind::Infinite) || !num(v[1], 0, 1)
                || !num(v[2], 0, 1) || !num(v[3], 0, 2) || !num(v[4], 0, 1) || !num(v[5], 0, 1)
                || !num(v[6], -180, 180) || !num(v[7], 0, 90) || !num(v[8], 0, 1) || !num(v[9], 0, 1)
                || !num(v[10], 0, 1) || !num(v[11], -100, 100) || !num(v[12], 1, 89)
                || !num(v[13], 0, 100) || !num(v[14], 0.01f, 10)) return {};
            const auto f = [&](int i) { return float(v[i].toDouble()); };
            spec.lights.push_back({Kind(v[0].toInt()), f(1), f(2), f(3), f(4), f(5), f(6), f(7),
                                   {f(8), f(9), f(10)}, f(11), f(12), f(13), f(14)});
        }
        return out;
    }

    // Le même éclairage, quelle que soit la lumière choisie dans la boîte
    QString look() const
    {
        Setup s = *this;
        s.selected = 0;
        return s.encode();
    }
};

FilterFn lightingFilter(const Lighting& spec, img::Rect canvas)
{
    auto render = [spec](img::Rect page, img::FloatImage& px, int w, int h, int x0, int y0) {
        img::lightingEffects(px, w, h, spec, page.translated(-x0, -y0));
    };
    FilterFn fn(std::bind_front(render, canvas), img::FilterReach::Layer, {img::FilterSamples::Rgb, {}, {}});
    fn.atBounds = [render = std::move(render)](const img::FilterArea& area, const img::Mask&) {
        return std::bind_front(render, area.canvas);
    };
    return fn;
}

class LightingEditor : public QObject {
public:
    LightingEditor(AdjustDialog& dlg, CanvasWidget* view, img::Rect canvas);
    FilterFn filter() const { return lightingFilter(setup_.spec, canvas_); }

private:
    AdjustDialog& dlg_;
    CanvasWidget* view_;
    img::Rect canvas_;
    Setup setup_;
    bool syncing_ = false;
    QLineEdit* state_ = nullptr;
    QComboBox *choice_ = nullptr, *kind_ = nullptr, *texture_ = nullptr;
    ColorSwatch *color_ = nullptr, *ambient_ = nullptr;
    // Paramètres prédéfinis : Par défaut, Personnalisé, puis ceux de l'utilisateur
    TonalPresetRow presets_{};
    static constexpr int firstUser = 2;
    void addPreset(const QString& name, const QString& look);
    void storePresets() const;
    void bindPresets();
    AngleDial* dial_ = nullptr;
    QCheckBox *white_ = nullptr, *show_ = nullptr;
    QLabel* hint_ = nullptr;
    QWidget *overlay_ = nullptr, *add_ = nullptr;
    QPushButton* remove_ = nullptr;
    struct Control {
        QWidget* row;
        QDoubleSpinBox* field;
        float Light::*lamp;
        float Lighting::*surface;
    };
    std::vector<Control> controls_;
    // Coordonnées exactes de la source et de la cible, en fractions de l'image
    struct Place {
        QWidget* row;
        std::array<QDoubleSpinBox*, 2> fields;
        std::array<float Light::*, 2> values;
    };
    Place position_{}, aim_{};
    Place place(QVBoxLayout* box, const QString& label, const QString& id, std::array<float Light::*, 2> values);
    Light& light() { return setup_.current(); }
    void control(QVBoxLayout* box, const QString& label, const QString& id, double lo, double hi,
                 float Light::*lamp, float Lighting::*surface = nullptr, int decimals = 0);
    void sync(bool changed);
    void addLight(Kind kind);
    void removeLight();

    enum Part { Source, Aim, Radius, Cone };
    struct Handle {
        Part part;
        size_t index;
    };
    Handle held_{};
    std::optional<Setup> before_;
    QPointF offset_;
    double side() const { return std::min(canvas_.w, canvas_.h); }
    QPointF doc(double x, double y) const { return {canvas_.x + x * canvas_.w, canvas_.y + y * canvas_.h}; }
    QPointF screen(QPointF p) const { return view_->viewRotation().map(view_->fromDoc(p)); }
    QPointF source(const Light& l) const;
    QPointF aim(const Light& l) const { return doc(l.targetX, l.targetY); }
    QPointF coneHandle(const Light& l, int sign) const;
    std::optional<Handle> target(QPointF p);
    void press(QPointF p);
    void move(QPointF p);
    void paint(QPainter& painter);
    bool eventFilter(QObject*, QEvent* e) override;
};

void LightingEditor::control(QVBoxLayout* box, const QString& label, const QString& id, double lo, double hi,
                             float Light::*lamp, float Lighting::*surface, int decimals)
{
    auto* row = new QWidget;
    auto* line = new QHBoxLayout(row);
    line->setContentsMargins(0, 0, 0, 0);
    auto* text = new QLabel(label);
    text->setMinimumWidth(104);
    line->addWidget(text);
    auto* field = new QDoubleSpinBox;
    field->setObjectName(id);
    field->setAccessibleName(label);
    field->setKeyboardTracking(false);
    field->setDecimals(decimals);
    field->setRange(lo, hi);
    field->setSingleStep(decimals ? 0.01 : 1);
    field->setMinimumWidth(78);
    if (lamp == &Light::angle || lamp == &Light::cone || lamp == &Light::elevation) field->setSuffix(QStringLiteral(" °"));
    if (lamp == &Light::angle) {
        dial_ = new AngleDial;
        line->addWidget(dial_);
        connect(dial_, &AngleDial::moved, field, &QDoubleSpinBox::setValue);
        connect(field, &QDoubleSpinBox::valueChanged, dial_, &AngleDial::setAngle);
    }
    const int scale = decimals ? 100 : 1;
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setAccessibleName(label);
    slider->setRange(int(std::lround(lo * scale)), int(std::lround(hi * scale)));
    line->addWidget(slider, 1);
    line->addWidget(field);
    connect(slider, &QSlider::valueChanged, field, [field, scale](int v) { field->setValue(double(v) / scale); });
    connect(field, &QDoubleSpinBox::valueChanged, this, [this, slider, scale, lamp, surface](double v) {
        const QSignalBlocker block(slider);
        slider->setValue(int(std::lround(v * scale)));
        if (syncing_) return;
        if (lamp) light().*lamp = float(v);
        else setup_.spec.*surface = float(v);
        sync(true);
    });
    controls_.push_back({row, field, lamp, surface});
    box->addWidget(row);
}

LightingEditor::Place LightingEditor::place(QVBoxLayout* box, const QString& label, const QString& id, std::array<float Light::*, 2> values)
{
    Place out{new QWidget, {}, values};
    auto* line = new QHBoxLayout(out.row);
    line->setContentsMargins(0, 0, 0, 0);
    auto* text = new QLabel(label);
    text->setMinimumWidth(104);
    line->addWidget(text);
    for (const size_t i : {0, 1}) {
        auto* field = out.fields[i] = new QDoubleSpinBox;
        field->setObjectName(id + (i ? u'Y' : u'X'));
        field->setAccessibleName(label + (i ? QStringLiteral(" Y") : QStringLiteral(" X")));
        field->setPrefix(i ? QStringLiteral("Y ") : QStringLiteral("X "));
        field->setKeyboardTracking(false);
        field->setRange(0, 1);
        field->setSingleStep(0.01);
        line->addWidget(field, 1);
        connect(field, &QDoubleSpinBox::valueChanged, this, [this, value = values[i]](double v) {
            if (syncing_) return;
            light().*value = float(v);
            sync(true);
        });
    }
    box->addWidget(out.row);
    return out;
}

LightingEditor::LightingEditor(AdjustDialog& dlg, CanvasWidget* view, img::Rect canvas)
    : QObject(&dlg), dlg_(dlg), view_(view), canvas_(canvas)
{
    auto* form = new QWidget;
    form->setProperty("actionSkip", true);
    auto* box = new QVBoxLayout(form);
    box->setContentsMargins(0, 0, 0, 0);
    auto* row = new QWidget;
    presets_ = makeTonalPresetRow(row, QStringLiteral("lightPresets"), QObject::tr("Paramètres prédéfinis d’Eclairage"));
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(QObject::tr("Paramètre prédéfini :")));
    top->addWidget(row, 1);
    box->addLayout(top);
    auto* group = new QGroupBox(QObject::tr("Lumières"));
    auto* lamps = new QVBoxLayout(group);
    lamps->setSpacing(4);
    auto* list = new QHBoxLayout;
    choice_ = new QComboBox;
    choice_->setObjectName(QStringLiteral("lightChoice"));
    choice_->setAccessibleName(QObject::tr("Lumières"));
    remove_ = new QPushButton(QObject::tr("Supprimer"));
    remove_->setObjectName(QStringLiteral("removeLight"));
    remove_->setAutoDefault(false);
    list->addWidget(choice_, 1);
    list->addWidget(remove_);
    lamps->addLayout(list);
    add_ = new QWidget;
    auto* buttons = new QHBoxLayout(add_);
    buttons->setContentsMargins(0, 0, 0, 0);
    const auto button = [&](Kind kind, const QString& text, const QString& tip, const QString& name) {
        auto* b = new QPushButton(text);
        b->setAutoDefault(false);
        b->setObjectName(name);
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        buttons->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, kind] { addLight(kind); });
    };
    button(Kind::Spot, QObject::tr("+ Spot"), QObject::tr("Ajouter un nouveau spot"), QStringLiteral("addSpotLight"));
    button(Kind::Point, QObject::tr("+ Point"), QObject::tr("Ajouter une nouvelle lumière ponctuelle"), QStringLiteral("addPointLight"));
    button(Kind::Infinite, QObject::tr("+ Infini"), QObject::tr("Ajouter une nouvelle lumière infinie"), QStringLiteral("addInfiniteLight"));
    lamps->addWidget(add_);
    auto* type = new QHBoxLayout;
    kind_ = new QComboBox;
    kind_->setObjectName(QStringLiteral("lightKind"));
    kind_->addItems({QObject::tr("Point"), QObject::tr("Spot"), QObject::tr("Infini")});
    type->addWidget(new QLabel(QObject::tr("Type :")));
    type->addWidget(kind_, 1);
    type->addWidget(new QLabel(QObject::tr("Couleur :")));
    color_ = new ColorSwatch(Qt::white, [this] {
        const auto c = color_->color();
        auto& l = light();
        l.color[0] = c.redF();
        l.color[1] = c.greenF();
        l.color[2] = c.blueF();
        sync(true);
    });
    color_->setObjectName(QStringLiteral("lightColor"));
    type->addWidget(color_);
    lamps->addLayout(type);
    control(lamps, QObject::tr("Intensité :"), QStringLiteral("lightIntensity"), -100, 100, &Light::intensity);
    position_ = place(lamps, QObject::tr("Position :"), QStringLiteral("light"), {&Light::x, &Light::y});
    control(lamps, QObject::tr("Altitude :"), QStringLiteral("lightZ"), 0, 2, &Light::z, nullptr, 2);
    aim_ = place(lamps, QObject::tr("Cible :"), QStringLiteral("lightTarget"), {&Light::targetX, &Light::targetY});
    control(lamps, QObject::tr("Cône :"), QStringLiteral("lightCone"), 1, 89, &Light::cone);
    control(lamps, QObject::tr("Ton direct :"), QStringLiteral("lightHotspot"), 0, 100, &Light::hotspot);
    control(lamps, QObject::tr("Portée :"), QStringLiteral("lightRadius"), 0.01, 10, &Light::radius, nullptr, 2);
    control(lamps, QObject::tr("Angle :"), QStringLiteral("lightAngle"), -180, 180, &Light::angle);
    control(lamps, QObject::tr("Élévation :"), QStringLiteral("lightElevation"), 0, 90, &Light::elevation);
    box->addWidget(group);
    auto* surface = new QGroupBox(QObject::tr("Surface"));
    auto* common = new QVBoxLayout(surface);
    common->setSpacing(4);
    control(common, QObject::tr("Brillance :"), QStringLiteral("lightGloss"), -100, 100, nullptr, &Lighting::gloss);
    control(common, QObject::tr("Métallique :"), QStringLiteral("lightMetallic"), -100, 100, nullptr, &Lighting::metallic);
    control(common, QObject::tr("Exposition :"), QStringLiteral("lightExposure"), -100, 100, nullptr, &Lighting::exposure);
    control(common, QObject::tr("Ambiance :"), QStringLiteral("lightAmbience"), -100, 100, nullptr, &Lighting::ambience);
    ambient_ = new ColorSwatch(Qt::white, [this] {
        const auto c = ambient_->color();
        auto& to = setup_.spec.ambient;
        to[0] = c.redF(), to[1] = c.greenF(), to[2] = c.blueF();
        sync(true);
    });
    ambient_->setObjectName(QStringLiteral("lightAmbientColor"));
    ambient_->setToolTip(QObject::tr("Couleur de la lumière ambiante"));
    ambient_->setAccessibleName(ambient_->toolTip());
    controls_.back().row->layout()->addWidget(ambient_);
    auto* textureRow = new QHBoxLayout;
    texture_ = new QComboBox;
    texture_->setObjectName(QStringLiteral("lightTexture"));
    texture_->addItems({QObject::tr("Aucune"), QObject::tr("Rouge"), QObject::tr("Vert"), QObject::tr("Bleu"), QObject::tr("Transparence"), QObject::tr("Luminosité")});
    textureRow->addWidget(new QLabel(QObject::tr("Texture :")));
    textureRow->addWidget(texture_, 1);
    white_ = new QCheckBox(QObject::tr("Blanc en haut"));
    white_->setObjectName(QStringLiteral("lightWhiteHigh"));
    textureRow->addWidget(white_);
    common->addLayout(textureRow);
    control(common, QObject::tr("Hauteur :"), QStringLiteral("textureHeight"), 0, 100, nullptr, &Lighting::height);
    box->addWidget(surface);
    show_ = new QCheckBox(QObject::tr("Afficher les commandes sur l’image"));
    show_->setObjectName(QStringLiteral("lightShowControls"));
    show_->setChecked(true);
    box->addWidget(show_);
    hint_ = new QLabel;
    hint_->setWordWrap(true);
    hint_->setMaximumWidth(360);
    box->addWidget(hint_);
    dlg.addRow(form);

    state_ = new QLineEdit(&dlg);
    state_->setObjectName(QStringLiteral("lightingState"));
    state_->hide();
    connect(state_, &QLineEdit::textChanged, this, [this](const QString& text) {
        const auto saved = Setup::decode(text);
        if (saved) {
            setup_ = *saved;
            choice_->clear();
        }
        sync(saved.has_value());
    });
    connect(choice_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_ || i < 0) return;
        setup_.selected = size_t(i);
        sync(false);
    });
    connect(kind_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_ || i < 0) return;
        light().kind = kinds[size_t(i)];
        sync(true);
    });
    connect(remove_, &QPushButton::clicked, this, &LightingEditor::removeLight);
    connect(texture_, &QComboBox::currentIndexChanged, this, [this](int i) {
        if (syncing_ || i < 0) return;
        setup_.spec.texture = Lighting::Texture(i);
        sync(true);
    });
    connect(white_, &QCheckBox::toggled, this, [this](bool on) {
        if (syncing_) return;
        setup_.spec.whiteIsHigh = on;
        sync(true);
    });
    connect(show_, &QCheckBox::toggled, this, [this] { sync(false); });
    dlg.setReset([this] {
        before_.reset();
        setup_ = {};
        sync(true);
    });
    if (view_) {
        dlg.showPane();
        overlay_ = imagepick::attachDrag(&dlg, {
            [this] { return show_->isChecked(); },
            [this](QPointF p, Qt::KeyboardModifiers) { press(p); },
            [this](QPointF p) { move(p); },
            [this](QPointF) { before_.reset(); },
            [this](QPainter& p) { if (show_->isChecked()) paint(p); },
            [this](QPointF p) { return target(p) ? Qt::OpenHandCursor : Qt::CrossCursor; }});
        if (overlay_) connect(view_, &CanvasWidget::viewChanged, overlay_, qOverload<>(&QWidget::update));
    }
    dlg.installEventFilter(this);
    bindPresets();
    sync(false);
    imagepick::placeBeside(&dlg, view_);
}

void LightingEditor::addPreset(const QString& name, const QString& look)
{
    QString unique = name;
    for (int i = 2; presets_.names->findText(unique, Qt::MatchExactly | Qt::MatchCaseSensitive) >= 0; ++i) unique = QStringLiteral("%1 (%2)").arg(name, QString::number(i));
    presets_.names->addItem(unique, look);
}

void LightingEditor::storePresets() const
{
    QVariantList list;
    for (int i = firstUser; i < presets_.names->count(); ++i)
        list.push_back(QVariantMap{{QStringLiteral("name"), presets_.names->itemText(i)}, {QStringLiteral("data"), presets_.names->itemData(i)}});
    if (presetguard::mayWrite(QStringLiteral("filter/lightingPresets"))) QSettings().setValue(QStringLiteral("filter/lightingPresets"), list);
}

void LightingEditor::bindPresets()
{
    auto* names = presets_.names;
    names->addItem(QObject::tr("Par défaut"), Setup().look());
    names->addItem(QObject::tr("Personnalisé"));
    bool lost = false;
    for (const auto& entry : QSettings().value(QStringLiteral("filter/lightingPresets")).toList()) {
        const auto map = entry.toMap();
        const auto name = map.value(QStringLiteral("name")).toString();
        if (const auto saved = Setup::decode(map.value(QStringLiteral("data")).toString()); saved && !name.isEmpty()) addPreset(name, saved->look());
        else lost = true;
    }
    if (lost) presetguard::keep(QStringLiteral("filter/lightingPresets"), QCoreApplication::translate("PresetGuard", "Eclairage"));
    connect(names, &QComboBox::currentIndexChanged, this, [this, names](int i) {
        if (syncing_ || i < 0) return;
        if (const auto saved = Setup::decode(names->itemData(i).toString())) {
            before_.reset();
            setup_ = *saved;
            choice_->clear();
            sync(true);
        } else sync(false); // « Personnalisé » ne se choisit pas
    });
    const QString filter = QObject::tr("Eclairage Imagine (*.json)");
    // Un fichier et une entrée de la liste, comme pour les paramètres prédéfinis des réglages
    const auto keep = [this](const QString& path, const QString& look) {
        addPreset(QFileInfo(path).completeBaseName(), look);
        storePresets();
        const QSignalBlocker block(presets_.names);
        presets_.names->setCurrentIndex(presets_.names->count() - 1);
    };
    connect(presets_.save, &QAction::triggered, this, [this, filter, keep] {
        auto path = QFileDialog::getSaveFileName(&dlg_, presets_.save->text(), QStringLiteral("Eclairage.json"), filter);
        if (path.isEmpty()) return;
        const QString chosen = path;
        if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".json");
        if (!mayReplace(&dlg_, chosen, path)) return;
        const QString look = setup_.look();
        const QByteArray data = look.toUtf8();
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            QMessageBox::warning(&dlg_, presets_.save->text(), file.errorString());
            return;
        }
        keep(path, look);
        sync(false);
    });
    connect(presets_.load, &QAction::triggered, this, [this, filter, keep] {
        const auto path = QFileDialog::getOpenFileName(&dlg_, presets_.load->text(), {}, filter);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg_, presets_.load->text(), file.errorString());
            return;
        }
        const QByteArray data = file.read(maxState + 1);
        const auto saved = data.size() > maxState ? std::nullopt : Setup::decode(QString::fromUtf8(data));
        if (!saved) {
            QMessageBox::warning(&dlg_, presets_.load->text(), QObject::tr("Ce fichier ne contient pas de réglages d’Eclairage valides."));
            return;
        }
        keep(path, saved->look());
        setup_ = *saved;
        choice_->clear();
        sync(true);
    });
    connect(presets_.remove, &QAction::triggered, this, [this] {
        const int i = presets_.names->currentIndex();
        if (i < firstUser) return;
        {
            const QSignalBlocker block(presets_.names);
            presets_.names->removeItem(i);
        }
        storePresets();
        sync(false); // l'éclairage reste ; la liste montre un autre préréglage identique, ou Personnalisé
    });
}

void LightingEditor::sync(bool changed)
{
    syncing_ = true;
    {
        // Le préréglage qui donne exactement cet éclairage ; à égalité, celui déjà montré
        auto* names = presets_.names;
        const QString look = setup_.look();
        if (names->currentIndex() < 0 || names->currentData().toString() != look) {
            const int found = names->findData(look);
            names->setCurrentIndex(found >= 0 ? found : 1);
        }
        presets_.remove->setEnabled(names->currentIndex() >= firstUser);
    }
    const auto& spec = setup_.spec;
    const auto& l = light();
    const auto index = [](Kind k) { return int(std::find(kinds.begin(), kinds.end(), k) - kinds.begin()); };
    const bool rebuild = choice_->count() != int(spec.lights.size());
    if (rebuild) choice_->clear();
    for (size_t i = 0; i < spec.lights.size(); ++i) {
        if (!rebuild && i != setup_.selected) continue;
        const auto& lamp = spec.lights[i];
        const QString label = QObject::tr("%1 – %2").arg(i + 1).arg(kind_->itemText(index(lamp.kind)));
        QPixmap chip(14, 14);
        chip.fill(lightColor(lamp));
        if (rebuild) choice_->addItem(QIcon(chip), label);
        else {
            choice_->setItemText(int(i), label);
            choice_->setItemIcon(int(i), QIcon(chip));
        }
    }
    choice_->setCurrentIndex(int(setup_.selected));
    add_->setEnabled(spec.lights.size() < maxLights);
    remove_->setEnabled(spec.lights.size() > 1);
    color_->setColorQuietly(lightColor(l));
    ambient_->setColorQuietly(QColor::fromRgbF(spec.ambient[0], spec.ambient[1], spec.ambient[2]));
    kind_->setCurrentIndex(index(l.kind));
    texture_->setCurrentIndex(int(spec.texture));
    white_->setChecked(spec.whiteIsHigh);
    white_->setEnabled(spec.texture != Lighting::Texture::None);
    for (const auto& c : controls_) {
        bool on = true;
        if (c.lamp == &Light::z) on = l.kind != Kind::Infinite;
        if (c.lamp == &Light::radius) on = l.kind == Kind::Point;
        if (c.lamp == &Light::hotspot || c.lamp == &Light::cone) on = l.kind == Kind::Spot;
        if (c.lamp == &Light::angle || c.lamp == &Light::elevation) on = l.kind == Kind::Infinite;
        c.row->setVisible(on);
        if (c.surface == &Lighting::height) c.row->setEnabled(white_->isEnabled());
        c.field->setValue(c.lamp ? l.*c.lamp : spec.*c.surface);
    }
    for (const Place* p : {&position_, &aim_}) {
        p->row->setVisible(p == &position_ ? l.kind != Kind::Infinite : l.kind == Kind::Spot);
        for (const size_t i : {0, 1}) p->fields[i]->setValue(l.*p->values[i]);
    }
    hint_->setVisible(show_->isChecked());
    if (l.kind == Kind::Point) hint_->setText(QObject::tr("Glissez la lumière pour la placer et le cercle pour régler sa portée."));
    else if (l.kind == Kind::Spot) hint_->setText(QObject::tr("Glissez le spot ou sa cible. Maj + glisser déplace la cible. Les carrés règlent le cône."));
    else hint_->setText(QObject::tr("Glissez la lumière autour du centre pour l’orienter. Rapprochez-la du centre pour l’élever."));
    const QSignalBlocker block(state_);
    state_->setText(setup_.encode());
    syncing_ = false;
    if (overlay_) overlay_->update();
    if (changed) dlg_.changed();
}

void LightingEditor::addLight(Kind kind)
{
    auto& lights = setup_.spec.lights;
    if (lights.size() >= maxLights) return;
    Light l;
    l.kind = kind;
    // Répartir les sources pour que chaque poignée soit accessible dès l'ajout.
    const double a = (lights.size() * 137.5 + 135) / degrees;
    l.x = float(0.5 + 0.32 * std::cos(a));
    l.y = float(0.5 - 0.32 * std::sin(a));
    if (kind == Kind::Infinite) l.angle = float(std::remainder(a * degrees, 360.));
    setup_.selected = lights.size();
    lights.push_back(l);
    sync(true);
}

void LightingEditor::removeLight()
{
    auto& lights = setup_.spec.lights;
    if (lights.size() == 1) return;
    lights.erase(lights.begin() + std::ptrdiff_t(setup_.selected));
    setup_.selected = std::min(setup_.selected, lights.size() - 1);
    sync(true);
}

bool LightingEditor::eventFilter(QObject*, QEvent* e)
{
    if (e->type() != QEvent::KeyPress) return false;
    const int key = static_cast<QKeyEvent*>(e)->key();
    if (key == Qt::Key_Escape && before_) {
        setup_ = std::move(*before_);
        before_.reset();
        sync(true);
        return true;
    }
    if (!before_ && (key == Qt::Key_PageDown || key == Qt::Key_PageUp)) {
        const size_t n = setup_.spec.lights.size();
        setup_.selected = (setup_.selected + (key == Qt::Key_PageDown ? 1 : n - 1)) % n;
        sync(false);
        return true;
    }
    return false;
}

QPointF LightingEditor::source(const Light& l) const
{
    if (l.kind != Kind::Infinite) return doc(l.x, l.y);
    const double length = side() * 0.5 * (1 - l.elevation / 90.);
    return doc(0.5, 0.5) + QPointF(std::cos(l.angle / degrees), -std::sin(l.angle / degrees)) * length;
}

QPointF LightingEditor::coneHandle(const Light& l, int sign) const
{
    const auto axis = aim(l) - source(l);
    const double r = std::hypot(axis.x(), axis.y());
    const auto normal = r > 0 ? QPointF(-axis.y(), axis.x()) / r : QPointF(1, 0);
    return aim(l) + sign * normal * std::hypot(r, l.z * side()) * std::tan(l.cone / degrees);
}

std::optional<LightingEditor::Handle> LightingEditor::target(QPointF p)
{
    const auto near = [&](QPointF q) { return QLineF(screen(p), screen(q)).length() <= 8; };
    const auto i = setup_.selected;
    const auto& l = light();
    if (near(source(l))) return Handle{Source, i};
    if (l.kind == Kind::Spot) {
        if (near(aim(l))) return Handle{Aim, i};
        if (near(coneHandle(l, 1)) || near(coneHandle(l, -1))) return Handle{Cone, i};
    }
    for (size_t j = 0; j < setup_.spec.lights.size(); ++j)
        if (near(source(setup_.spec.lights[j]))) return Handle{Source, j};
    if (l.kind == Kind::Point) {
        const auto d = p - source(l);
        const double r = std::hypot(d.x(), d.y());
        if (r > 0 && near(source(l) + d * (l.radius * side() / r))) return Handle{Radius, i};
    }
    return {};
}

void LightingEditor::press(QPointF p)
{
    before_ = setup_;
    const auto hit = target(p);
    held_ = hit.value_or(Handle{Source, setup_.selected});
    const bool shift = light().kind == Kind::Spot && (QApplication::keyboardModifiers() & Qt::ShiftModifier);
    if (shift) held_ = {Aim, setup_.selected};
    setup_.selected = held_.index;
    offset_ = {};
    if (hit && !shift && (held_.part == Source || held_.part == Aim)) {
        offset_ = (held_.part == Source ? source(light()) : aim(light())) - p;
        sync(false);
    } else move(p);
}

void LightingEditor::move(QPointF p)
{
    if (!before_) return;
    auto& l = light();
    p += offset_;
    const auto x = float(std::clamp((p.x() - canvas_.x) / canvas_.w, 0., 1.));
    const auto y = float(std::clamp((p.y() - canvas_.y) / canvas_.h, 0., 1.));
    if (held_.part == Aim) {
        l.targetX = x;
        l.targetY = y;
    } else if (held_.part == Radius) {
        l.radius = float(std::clamp(QLineF(source(l), p).length() / side(), 0.01, 10.));
    } else if (held_.part == Cone) {
        const double length = std::hypot(QLineF(source(l), aim(l)).length(), l.z * side());
        l.cone = float(std::clamp(std::atan2(QLineF(aim(l), p).length(), length) * degrees, 1., 89.));
    } else if (l.kind == Kind::Infinite) {
        const auto d = p - doc(0.5, 0.5);
        if (!d.isNull()) l.angle = float(std::atan2(-d.y(), d.x()) * degrees);
        l.elevation = float(std::clamp(90 - std::hypot(d.x(), d.y()) / side() * 180, 0., 90.));
    } else {
        l.x = x;
        l.y = y;
    }
    sync(true);
}

void LightingEditor::paint(QPainter& painter)
{
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor dark(0, 0, 0, 195), white(255, 255, 255, 230), blue(65, 165, 255);
    const auto stroke = [&](const QPolygonF& path, bool dashed = false) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(dark, 2.5));
        painter.drawPolyline(path);
        painter.setPen(QPen(white, 1.1, dashed ? Qt::DashLine : Qt::SolidLine));
        painter.drawPolyline(path);
    };
    const auto& l = light();
    const auto src = source(l);
    if (l.kind == Kind::Point) {
        QPolygonF circle;
        for (int i = 0; i <= 144; ++i) {
            const double t = i * 2 * std::numbers::pi / 144;
            circle << screen(src + QPointF(std::cos(t), std::sin(t)) * (l.radius * side()));
        }
        stroke(circle);
    } else if (l.kind == Kind::Spot) {
        const auto axis = aim(l) - src;
        const double r = std::hypot(axis.x(), axis.y()), z = l.z * side(), length = std::hypot(r, z);
        const auto u = r > 0 ? axis / r : QPointF(0, 1);
        const QPointF v(-u.y(), u.x());
        // Intersection du cône avec le plan de l'image. Une partie des rayons peut viser l'horizon.
        const auto edge = [&](double angle, bool dashed) {
            if (z <= 0 || angle <= 0) return;
            const double sn = std::sin(angle / degrees), cs = std::cos(angle / degrees);
            QPolygonF line;
            for (int i = 0; i <= 180; ++i) {
                const double t = i * 2 * std::numbers::pi / 180;
                const double along = cs * r + sn * std::cos(t) * z;
                const double across = sn * std::sin(t) * length;
                const double down = cs * z - sn * std::cos(t) * r;
                if (down <= 0) {
                    if (line.size() > 1) stroke(line, dashed);
                    line.clear();
                } else line << screen(src + (u * along + v * across) * std::min(z / down, 100.));
            }
            if (line.size() > 1) stroke(line, dashed);
        };
        edge(l.cone, false);
        edge(l.cone * l.hotspot / 100, true);
        stroke({screen(src), screen(aim(l))});
        painter.setPen(QPen(dark, 1.5));
        painter.setBrush(white);
        for (int sign : {-1, 1}) painter.drawRect(QRectF(screen(coneHandle(l, sign)) - QPointF(4, 4), QSizeF(8, 8)));
        painter.drawEllipse(screen(aim(l)), 5, 5);
    } else {
        const auto center = screen(doc(0.5, 0.5));
        stroke({center, screen(src)});
        painter.setBrush(white);
        painter.drawEllipse(center, 3, 3);
    }
    const auto draw = [&](size_t i) {
        const auto& lamp = setup_.spec.lights[i];
        const auto p = screen(source(lamp));
        painter.setPen(QPen(dark, 4));
        painter.setBrush(lightColor(lamp));
        painter.drawEllipse(p, 6, 6);
        painter.setPen(QPen(i == setup_.selected ? blue : white, 2));
        painter.drawEllipse(p, 6, 6);
        if (setup_.spec.lights.size() > 1) {
            const QRectF label(p.x() + 9, p.y() - 10, 22, 20);
            painter.fillRect(label, dark);
            painter.setPen(white);
            painter.drawText(label, Qt::AlignCenter, QString::number(i + 1));
        }
    };
    for (size_t i = 0; i < setup_.spec.lights.size(); ++i)
        if (i != setup_.selected) draw(i);
    draw(setup_.selected);
}

} // namespace

std::optional<FilterFn> recordedLighting(const std::vector<std::string>& values, img::Rect canvas)
{
    for (const auto& v : values)
        if (v.starts_with("l:") && v.size() <= size_t(maxState) + 2)
            if (const auto setup = Setup::decode(QString::fromStdString(v.substr(2)))) return lightingFilter(setup->spec, canvas);
    return {};
}

std::optional<LastFilter> runLightingEffects(QWidget* parent, Session* session, CanvasWidget* view)
{
    const QString name = QObject::tr("Eclairage");
    AdjustDialog dlg(parent, session, name);
    auto* editor = new LightingEditor(dlg, view, session->doc().bounds());
    dlg.setFilter([session, editor] { return makeFilter(session, editor->filter()); });
    dlg.setLiveFilter([session, editor] {
        // Lumières et relief sont relatifs à l'image : le même calcul à toute échelle ; le relief lit les pixels voisins
        return liveFilter(session, editor->filter().withPartial(-1, [fn = editor->filter()](double) { return fn; }));
    });
    if (!dlg.run(name)) return {};
    return LastFilter{name, editor->filter()};
}

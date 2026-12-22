#include "brushsettingspanel.h"

#include "brushespanel.h"
#include "icons.h"

#include "scaledslider.h"
#include "toolstate.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

// Sections de Photoshop, dans son ordre ; done : la page existe (sinon présente et grisée)
struct SectionInfo {
    const char* name;
    bool checkable;
    bool done;
};
constexpr SectionInfo kSections[] = {
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Forme de la pointe"), false, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Dynamique de forme"), true, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Diffusion"), true, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Texture"), true, false},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Forme double"), true, false},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Dynamique de la couleur"), true, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Transfert"), true, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Pose du pinceau"), true, false},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Bruit"), true, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Bords humides"), true, true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Aérographe"), true, true}, // la case seule, comme le bouton de la barre d'options
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Lissage"), true, true}, // active le Lissage de la barre d'options
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Protéger la texture"), true, false},
};

// La section sert à l'outil actif (PhotoCraft #25421) : ni Forme double, ni Couleur, ni Bruit, ni Bords humides pour le
// Pinceau mélangeur ; ni Couleur, ni Bords humides, ni Aérographe pour la Gomme en Crayon ; aucune en Carré.
bool sectionUsable(const ToolState& tools, int index)
{
    if (tools.tool == Tool::MixerBrush) return index != 4 && index != 5 && index != 8 && index != 9;
    if (tools.tool != Tool::Eraser || tools.eraserMode == EraserMode::Brush) return true;
    return tools.eraserMode == EraserMode::Pencil && index != 5 && index != 9 && index != 10;
}

// Sa case paraît décochée quel que soit le réglage, qui est gardé pour le mode Pinceau
bool sectionCleared(const ToolState& tools, int index)
{
    if (tools.tool != Tool::Eraser || tools.eraserMode == EraserMode::Brush) return false;
    return tools.eraserMode == EraserMode::Block || index == 10;
}

// La case d'une section qui s'active : son réglage « enabled »
bool* sectionFlag(img::BrushSettings& b, int index)
{
    switch (index) {
    case 1: return &b.shapeDynamics.enabled;
    case 2: return &b.scattering.enabled;
    case 5: return &b.colorDynamics.enabled;
    case 6: return &b.transfer.enabled;
    case 8: return &b.noise;
    case 9: return &b.wetEdges;
    case 10: return &b.buildUp;
    case 11: return &b.smoothing.enabled;
    default: return nullptr;
    }
}

} // namespace

BrushSettingsPanel::BrushSettingsPanel(ToolState* tools, QWidget* parent) : QWidget(parent), tools_(tools)
{
    setObjectName(QStringLiteral("brushSettingsPanel"));
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(6, 6, 6, 6);
    auto* top = new QHBoxLayout;
    // À gauche : bouton Formes et sections
    auto* left = new QVBoxLayout;
    auto* brushes = new QPushButton(tr("Formes"));
    brushes->setObjectName(QStringLiteral("brushSettingsBrushes"));
    connect(brushes, &QPushButton::clicked, this, &BrushSettingsPanel::brushesRequested);
    left->addWidget(brushes);
    sections_ = new QListWidget;
    sections_->setObjectName(QStringLiteral("brushSettingsSections"));
    sections_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (const SectionInfo& info : kSections) {
        auto* item = new QListWidgetItem(tr(info.name), sections_);
        Qt::ItemFlags flags = Qt::ItemIsSelectable;
        if (info.done) flags |= Qt::ItemIsEnabled;
        if (info.checkable) {
            flags |= Qt::ItemIsUserCheckable;
            item->setCheckState(Qt::Unchecked);
        }
        item->setFlags(flags);
    }
    left->addWidget(sections_, 1);
    // Assez large pour le plus long nom de section
    int widest = 0;
    for (int i = 0; i < sections_->count(); ++i) widest = std::max(widest, sections_->fontMetrics().horizontalAdvance(sections_->item(i)->text()));
    sections_->setFixedWidth(widest + 44);
    brushes->setFixedWidth(widest + 44);
    top->addLayout(left);
    // À droite : la page de la section
    pages_ = new QStackedWidget;
    pages_->setObjectName(QStringLiteral("brushSettingsPages"));
    pages_->addWidget(tipPage());
    pages_->addWidget(shapeDynamicsPage());
    pages_->addWidget(scatteringPage());
    pages_->addWidget(emptyPage(tr("Texture : pas encore disponible")));
    pages_->addWidget(emptyPage(tr("Forme double : pas encore disponible")));
    pages_->addWidget(colorDynamicsPage());
    pages_->addWidget(transferPage());
    for (int i = 7; i < static_cast<int>(std::size(kSections)); ++i) pages_->addWidget(emptyPage(i >= 8 && i <= 11 ? QString() : tr("Pas encore disponible")));
    top->addWidget(pages_, 1);
    v->addLayout(top, 1);
    // En bas : l'aperçu du trait
    preview_ = new QLabel;
    preview_->setObjectName(QStringLiteral("brushSettingsPreview"));
    preview_->setFixedHeight(70);
    preview_->setFrameShape(QFrame::StyledPanel);
    // À côté : la forme prédéfinie choisie prend ces réglages, sur place (PhotoCraft) ; la flèche dit si la choisir rend
    // aussi les options de la barre de l'outil (#20093)
    update_ = new QToolButton;
    update_->setObjectName(QStringLiteral("brushPresetUpdate"));
    update_->setIcon(icons::get(QStringLiteral("refresh-cw")));
    update_->setToolTip(tr("Mettre à jour la forme actuelle avec ces réglages"));
    update_->setAccessibleName(update_->toolTip());
    update_->setAutoRaise(true);
    update_->setPopupMode(QToolButton::MenuButtonPopup);
    auto* updateMenu = new QMenu(update_);
    updateTool_ = updateMenu->addAction(tr("Inclure les options de l'outil (mode, opacité, flux et pression)"));
    updateTool_->setObjectName(QStringLiteral("brushPresetUpdateTool"));
    updateTool_->setCheckable(true);
    update_->setMenu(updateMenu);
    connect(update_, &QToolButton::clicked, this, [this] { updatePreset(std::nullopt); });
    connect(updateTool_, &QAction::triggered, this, [this](bool on) { updatePreset(on); });
    connect(&BrushLibrary::instance(), &BrushLibrary::changed, this, &BrushSettingsPanel::refresh); // renommée ou supprimée
    auto* bottom = new QHBoxLayout;
    bottom->addWidget(preview_, 1);
    bottom->addWidget(update_);
    v->addLayout(bottom);

    connect(sections_, &QListWidget::currentRowChanged, this, [this](int row) {
        pages_->setCurrentIndex(row);
        enablePage();
    });
    connect(sections_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (syncing_) return;
        const int row = sections_->row(item);
        const bool on = item->checkState() == Qt::Checked;
        if (row == 6 && pencilPressureOpacity()) {
            if (!on) item->setCheckState(Qt::Checked);
            return;
        }
        edit([row, on](img::BrushSettings& b) {
            if (bool* f = sectionFlag(b, row)) *f = on;
        });
    });
    sections_->setCurrentRow(0);
    refresh();
}

void BrushSettingsPanel::showSection(int index) { sections_->setCurrentRow(index); }

// La page choisie reste affichée, mais grisée, quand la Gomme ne s'en sert pas
void BrushSettingsPanel::enablePage()
{
    const int row = sections_->currentRow();
    if (row >= 0) pages_->setEnabled(tools_->tool != Tool::Eraser || sectionUsable(*tools_, row));
}

int BrushSettingsPanel::section() const { return sections_->currentRow(); }

void BrushSettingsPanel::edit(const std::function<void(img::BrushSettings&)>& f)
{
    if (syncing_) return;
    f(tools_->activeBrush());
    updatePreview();
    emit changed();
}

void BrushSettingsPanel::refresh()
{
    syncing_ = true;
    img::BrushSettings& b = tools_->activeBrush();
    for (int i = 0; i < sections_->count(); ++i) {
        QListWidgetItem* item = sections_->item(i);
        item->setFlags(item->flags().setFlag(Qt::ItemIsEnabled, kSections[i].done && sectionUsable(*tools_, i)));
        if (bool* f = sectionFlag(b, i))
            item->setCheckState(!sectionCleared(*tools_, i) && (*f || (i == 6 && pencilPressureOpacity())) ? Qt::Checked : Qt::Unchecked);
    }
    enablePage();
    for (const auto& r : readers_) r();
    const int preset = currentPreset();
    update_->setEnabled(preset >= 0);
    updateTool_->setChecked(preset >= 0 && BrushLibrary::instance().at(preset)->capturesToolSettings);
    syncing_ = false;
    updatePreview();
}

QWidget* BrushSettingsPanel::slider(const QString& objectName, const QString& label, int min, int max, const QString& suffix,
                                    std::function<int(const img::BrushSettings&)> get, std::function<void(img::BrushSettings&, int)> set)
{
    auto* w = new QWidget;
    auto* g = new QVBoxLayout(w);
    g->setContentsMargins(0, 0, 0, 0);
    g->setSpacing(1);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(label));
    row->addStretch(1);
    auto* spin = new QSpinBox;
    spin->setObjectName(objectName);
    spin->setRange(min, max);
    spin->setSuffix(suffix);
    spin->setKeyboardTracking(false);
    row->addWidget(spin);
    g->addLayout(row);
    auto* s = new ScaledSlider(max == 5000 ? TrackScale::BrushSize : TrackScale::Linear);
    s->setRange(min, max);
    g->addWidget(s);
    connect(s, &QSlider::valueChanged, spin, &QSpinBox::setValue);
    connect(spin, &QSpinBox::valueChanged, s, &QSlider::setValue);
    connect(spin, &QSpinBox::valueChanged, this, [this, set](int value) { edit([&](img::BrushSettings& b) { set(b, value); }); });
    readers_.push_back([this, spin, s, get] {
        const QSignalBlocker b1(spin), b2(s);
        const int value = get(tools_->activeBrush());
        spin->setValue(value);
        s->setValue(value);
    });
    return w;
}

bool BrushSettingsPanel::pencilPressureSize() const { return tools_->tool == Tool::Pencil && tools_->activeBrush().pressureSize; }
bool BrushSettingsPanel::pencilPressureOpacity() const { return tools_->tool == Tool::Pencil && tools_->activeBrush().pressureOpacity; }

QWidget* BrushSettingsPanel::control(const QString& objectName, bool angle, std::function<img::BrushDynamic&(img::BrushSettings&)> dynamic,
                                     std::function<bool()> overridden)
{
    auto* w = new QWidget;
    auto* row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    auto* warning = new QLabel;
    warning->setObjectName(objectName + QStringLiteral("Override"));
    warning->setPixmap(icons::get(QStringLiteral("triangle-alert")).pixmap(16, 16));
    warning->setAccessibleName(tr("Piloté par le bouton de pression de la barre d'options"));
    warning->hide();
    row->addWidget(warning);
    row->addWidget(new QLabel(tr("Contrôle :")));
    auto* box = new QComboBox;
    box->setObjectName(objectName);
    // Les pilotages de Photoshop ; les directions pour l'angle seulement
    std::vector<std::pair<QString, img::BrushControl>> items = {{tr("Désactivé"), img::BrushControl::Off},
                                                                {tr("Fondu"), img::BrushControl::Fade},
                                                                {tr("Pression de la plume"), img::BrushControl::PenPressure},
                                                                {tr("Inclinaison de la plume"), img::BrushControl::PenTilt},
                                                                {tr("Molette du stylet"), img::BrushControl::StylusWheel}};
    if (angle) {
        items.push_back({tr("Rotation"), img::BrushControl::Rotation});
        items.push_back({tr("Direction initiale"), img::BrushControl::InitialDirection});
        items.push_back({tr("Direction"), img::BrushControl::Direction});
    }
    for (const auto& [text, c] : items) box->addItem(text, static_cast<int>(c));
    row->addWidget(box, 1);
    auto* steps = new QSpinBox;
    steps->setObjectName(objectName + QStringLiteral("Steps"));
    steps->setRange(1, 9999);
    steps->setToolTip(tr("Nombre de pas du fondu"));
    row->addWidget(steps);
    connect(box, &QComboBox::currentIndexChanged, this, [this, box, dynamic, steps](int) {
        steps->setEnabled(box->currentData().toInt() == static_cast<int>(img::BrushControl::Fade));
        edit([&](img::BrushSettings& b) { dynamic(b).control = static_cast<img::BrushControl>(box->currentData().toInt()); });
    });
    connect(steps, &QSpinBox::valueChanged, this, [this, dynamic](int n) { edit([&](img::BrushSettings& b) { dynamic(b).fadeSteps = n; }); });
    readers_.push_back([this, box, steps, dynamic, overridden, warning] {
        const QSignalBlocker b1(box), b2(steps);
        img::BrushDynamic& d = dynamic(tools_->activeBrush());
        // Pris par le bouton de pression : Pression de la plume montrée, le réglage enregistré reste
        const bool removeSize = tools_->tool == Tool::Remove && &d == &tools_->remove.brush.shapeDynamics.size;
        const bool over = (removeSize && tools_->remove.brush.pressureSize) || (overridden && overridden());
        warning->setVisible(over);
        box->setEnabled(!over && !removeSize);
        const img::BrushControl shown = over ? img::BrushControl::PenPressure : d.control;
        box->setCurrentIndex(std::max(0, box->findData(static_cast<int>(shown))));
        steps->setValue(d.fadeSteps);
        steps->setEnabled(!over && d.control == img::BrushControl::Fade);
    });
    return w;
}

QWidget* BrushSettingsPanel::check(const QString& objectName, const QString& label, std::function<bool(const img::BrushSettings&)> get,
                                   std::function<void(img::BrushSettings&, bool)> set)
{
    auto* c = new QCheckBox(label);
    c->setObjectName(objectName);
    connect(c, &QCheckBox::toggled, this, [this, set](bool on) { edit([&](img::BrushSettings& b) { set(b, on); }); });
    readers_.push_back([this, c, get] {
        const QSignalBlocker b(c);
        c->setChecked(get(tools_->activeBrush()));
    });
    return c;
}

QWidget* BrushSettingsPanel::emptyPage(const QString& note)
{
    auto* l = new QLabel(note);
    l->setAlignment(Qt::AlignCenter);
    l->setEnabled(false);
    return l;
}

// Forme de la pointe : Taille, Retourner X et Y, Angle, Arrondi, Dureté, Pas
QWidget* BrushSettingsPanel::tipPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->addWidget(slider(QStringLiteral("tipSize"), tr("Taille"), 1, 5000, tr(" px"), [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.size)); },
                        [](img::BrushSettings& b, int x) { b.size = static_cast<float>(x); }));
    auto* flips = new QHBoxLayout;
    flips->addWidget(check(QStringLiteral("tipFlipX"), tr("Retourner X"), [](const img::BrushSettings& b) { return b.flipX; },
                           [](img::BrushSettings& b, bool on) { b.flipX = on; }));
    flips->addWidget(check(QStringLiteral("tipFlipY"), tr("Retourner Y"), [](const img::BrushSettings& b) { return b.flipY; },
                           [](img::BrushSettings& b, bool on) { b.flipY = on; }));
    flips->addStretch(1);
    v->addLayout(flips);
    v->addWidget(slider(QStringLiteral("tipAngle"), tr("Angle"), -180, 180, QStringLiteral("°"), [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.angle)); },
                        [](img::BrushSettings& b, int x) { b.angle = static_cast<float>(x); }));
    v->addWidget(slider(QStringLiteral("tipRoundness"), tr("Arrondi"), 1, 100, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.roundness * 100)); },
                        [](img::BrushSettings& b, int x) { b.roundness = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("tipHardness"), tr("Dureté"), 0, 100, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.hardness * 100)); },
                        [](img::BrushSettings& b, int x) { b.hardness = static_cast<float>(x) / 100.0f; }));
    v->addWidget(check(QStringLiteral("tipSpacingOn"), tr("Pas"), [](const img::BrushSettings& b) { return b.spacingEnabled; },
                       [](img::BrushSettings& b, bool on) { b.spacingEnabled = on; }));
    v->addWidget(slider(QStringLiteral("tipSpacing"), QString(), 1, 1000, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.spacing * 100)); },
                        [](img::BrushSettings& b, int x) { b.spacing = static_cast<float>(x) / 100.0f; }));
    v->addStretch(1);
    return w;
}

// Dynamique de forme : variation de la taille, diamètre minimal, variation de l'angle, de l'arrondi, arrondi minimal,
// retournements
QWidget* BrushSettingsPanel::shapeDynamicsPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    const auto pct = [](float x) { return static_cast<int>(std::lround(x * 100)); };
    v->addWidget(slider(QStringLiteral("sizeJitter"), tr("Variation de la taille"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.size.jitter); },
                        [](img::BrushSettings& b, int x) { b.shapeDynamics.size.jitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(control(QStringLiteral("sizeControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.shapeDynamics.size; },
                         [this] { return pencilPressureSize(); }));
    QWidget* sizeMinimum = slider(QStringLiteral("sizeMinimum"), tr("Diamètre minimal"), 0, 100, QStringLiteral(" %"),
                                  [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.size.minimum); },
                                  [](img::BrushSettings& b, int x) { b.shapeDynamics.size.minimum = static_cast<float>(x) / 100.0f; });
    // La pression remplace le pilotage de la taille, mais une variation de la taille garde le minimum enregistré (PhotoCraft)
    readers_.push_back([this, sizeMinimum] {
        const img::BrushSettings& b = tools_->activeBrush();
        sizeMinimum->setEnabled(pencilPressureSize() ? b.shapeDynamics.enabled && b.shapeDynamics.size.jitter > 0
                                                     : b.shapeDynamics.size.control != img::BrushControl::Off);
    });
    v->addWidget(sizeMinimum);
    auto* tilt = slider(QStringLiteral("tiltScale"), tr("Échelle d'inclinaison"), 0, 200, QStringLiteral(" %"), [](const img::BrushSettings&) { return 0; },
                        [](img::BrushSettings&, int) {});
    tilt->setEnabled(false); // pas encore fait : l'inclinaison du stylet
    v->addWidget(tilt);
    v->addWidget(slider(QStringLiteral("angleJitter"), tr("Variation de l'angle"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.angle.jitter); },
                        [](img::BrushSettings& b, int x) { b.shapeDynamics.angle.jitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(control(QStringLiteral("angleControl"), true, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.shapeDynamics.angle; }));
    v->addWidget(slider(QStringLiteral("roundnessJitter"), tr("Variation de l'arrondi"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.roundness.jitter); },
                        [](img::BrushSettings& b, int x) { b.shapeDynamics.roundness.jitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(control(QStringLiteral("roundnessControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.shapeDynamics.roundness; }));
    v->addWidget(slider(QStringLiteral("roundnessMinimum"), tr("Arrondi minimal"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.roundness.minimum); },
                        [](img::BrushSettings& b, int x) { b.shapeDynamics.roundness.minimum = static_cast<float>(x) / 100.0f; }));
    auto* flips = new QHBoxLayout;
    flips->addWidget(check(QStringLiteral("flipXJitter"), tr("Variation du retournement X"), [](const img::BrushSettings& b) { return b.shapeDynamics.flipXJitter; },
                           [](img::BrushSettings& b, bool on) { b.shapeDynamics.flipXJitter = on; }));
    flips->addWidget(check(QStringLiteral("flipYJitter"), tr("Variation du retournement Y"), [](const img::BrushSettings& b) { return b.shapeDynamics.flipYJitter; },
                           [](img::BrushSettings& b, bool on) { b.shapeDynamics.flipYJitter = on; }));
    v->addLayout(flips);
    auto* projection = new QCheckBox(tr("Projection du pinceau"));
    projection->setEnabled(false); // pas encore fait : l'inclinaison et la rotation du stylet
    v->addWidget(projection);
    v->addStretch(1);
    return w;
}

// Diffusion : quantité, Les deux axes, contrôle, nombre, variation du nombre
QWidget* BrushSettingsPanel::scatteringPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    auto* row = new QHBoxLayout;
    row->addWidget(slider(QStringLiteral("scatter"), tr("Diffusion"), 0, 1000, QStringLiteral(" %"),
                          [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.scattering.scatter.jitter * 100)); },
                          [](img::BrushSettings& b, int x) { b.scattering.scatter.jitter = static_cast<float>(x) / 100.0f; }),
                   1);
    row->addWidget(check(QStringLiteral("scatterBothAxes"), tr("Les deux axes"), [](const img::BrushSettings& b) { return b.scattering.bothAxes; },
                         [](img::BrushSettings& b, bool on) { b.scattering.bothAxes = on; }));
    v->addLayout(row);
    v->addWidget(control(QStringLiteral("scatterControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.scattering.scatter; }));
    v->addWidget(slider(QStringLiteral("scatterCount"), tr("Nombre"), 1, 16, QString(), [](const img::BrushSettings& b) { return b.scattering.count; },
                        [](img::BrushSettings& b, int x) { b.scattering.count = x; }));
    v->addWidget(slider(QStringLiteral("countJitter"), tr("Variation du nombre"), 0, 100, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.scattering.countJitter.jitter * 100)); },
                        [](img::BrushSettings& b, int x) { b.scattering.countJitter.jitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(control(QStringLiteral("countControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.scattering.countJitter; }));
    v->addStretch(1);
    return w;
}

// Dynamique de la couleur : Appliquer par pointe, premier plan / arrière-plan, teinte, saturation, luminosité, pureté
QWidget* BrushSettingsPanel::colorDynamicsPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    const auto pct = [](float x) { return static_cast<int>(std::lround(x * 100)); };
    v->addWidget(check(QStringLiteral("colorPerTip"), tr("Appliquer par pointe"), [](const img::BrushSettings& b) { return b.colorDynamics.perTip; },
                       [](img::BrushSettings& b, bool on) { b.colorDynamics.perTip = on; }));
    v->addWidget(slider(QStringLiteral("fgBgJitter"), tr("Variation premier plan/arrière-plan"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.colorDynamics.fgBg.jitter); },
                        [](img::BrushSettings& b, int x) { b.colorDynamics.fgBg.jitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(control(QStringLiteral("fgBgControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.colorDynamics.fgBg; }));
    v->addWidget(slider(QStringLiteral("hueJitter"), tr("Variation de la teinte"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.colorDynamics.hueJitter); },
                        [](img::BrushSettings& b, int x) { b.colorDynamics.hueJitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("saturationJitter"), tr("Variation de la saturation"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.colorDynamics.saturationJitter); },
                        [](img::BrushSettings& b, int x) { b.colorDynamics.saturationJitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("brightnessJitter"), tr("Variation de la luminosité"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.colorDynamics.brightnessJitter); },
                        [](img::BrushSettings& b, int x) { b.colorDynamics.brightnessJitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("purity"), tr("Pureté"), -100, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.colorDynamics.purity); },
                        [](img::BrushSettings& b, int x) { b.colorDynamics.purity = static_cast<float>(x) / 100.0f; }));
    v->addStretch(1);
    return w;
}

// Transfert : variation de l'opacité, contrôle, minimum ; variation du flux, contrôle, minimum
QWidget* BrushSettingsPanel::transferPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    const auto pct = [](float x) { return static_cast<int>(std::lround(x * 100)); };
    v->addWidget(slider(QStringLiteral("opacityJitter"), tr("Variation de l'opacité"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.transfer.opacity.jitter); },
                        [](img::BrushSettings& b, int x) { b.transfer.opacity.jitter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(control(QStringLiteral("opacityControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.transfer.opacity; },
                         [this] { return pencilPressureOpacity(); }));
    QWidget* opacityMinimum = slider(QStringLiteral("opacityMinimum"), tr("Minimum"), 0, 100, QStringLiteral(" %"),
                                     [pct](const img::BrushSettings& b) { return pct(b.transfer.opacity.minimum); },
                                     [](img::BrushSettings& b, int x) { b.transfer.opacity.minimum = static_cast<float>(x) / 100.0f; });
    // Le bouton de pression ignore le minimum enregistré : grisé tant qu'il est actif (PhotoCraft)
    readers_.push_back([this, opacityMinimum] { opacityMinimum->setEnabled(!pencilPressureOpacity()); });
    v->addWidget(opacityMinimum);
    // Le Crayon et la Gomme en mode Crayon ou Pavé n'ont pas de flux : le groupe est grisé (PhotoCraft bae20359b5)
    auto* flow = new QWidget;
    auto* f = new QVBoxLayout(flow);
    f->setContentsMargins(0, 0, 0, 0);
    readers_.push_back([this, flow] {
        flow->setEnabled(tools_->tool != Tool::Pencil && !(tools_->tool == Tool::Eraser && tools_->eraserMode != EraserMode::Brush));
    });
    v->addWidget(flow);
    f->addWidget(slider(QStringLiteral("flowJitter"), tr("Variation du flux"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.transfer.flow.jitter); },
                        [](img::BrushSettings& b, int x) { b.transfer.flow.jitter = static_cast<float>(x) / 100.0f; }));
    f->addWidget(control(QStringLiteral("flowControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.transfer.flow; }));
    f->addWidget(slider(QStringLiteral("flowMinimum"), tr("Minimum"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.transfer.flow.minimum); },
                        [](img::BrushSettings& b, int x) { b.transfer.flow.minimum = static_cast<float>(x) / 100.0f; }));
    v->addStretch(1);
    return w;
}

// Aperçu : un trait en S, de pression croissante puis décroissante, comme Photoshop ; la taille est ramenée à la
// hauteur de l'aperçu
void BrushSettingsPanel::updatePreview()
{
    if (!preview_) return;
    const int w = std::max(120, preview_->width() - 4), h = 64;
    img::BrushSettings b = tools_->strokeBrush();
    b.size = std::min(b.size, 36.0f);
    b.seed = 1;
    b.opacity = 1;
    b.mode = img::BlendMode::Normal;
    img::Plane plane;
    img::BrushStroke stroke(plane, b, {230, 230, 230, 255}, false, {0, 0, w, h});
    const int n = 60;
    const auto at = [&](int i) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        return std::pair{12 + t * static_cast<float>(w - 24), static_cast<float>(h) / 2 + std::sin(t * 2 * static_cast<float>(M_PI)) * static_cast<float>(h) / 5};
    };
    const auto pressure = [&](int i) { return std::sin(static_cast<float>(i) / static_cast<float>(n) * static_cast<float>(M_PI)); };
    stroke.begin(at(0).first, at(0).second, pressure(0));
    for (int i = 1; i <= n; ++i) stroke.lineTo(at(i).first, at(i).second, pressure(i));
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    for (int y = 0; y < h; ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const img::Rgba8 p = plane.pixels.pixel(x, y);
            line[x] = qRgba(p.r, p.g, p.b, p.a);
        }
    }
    preview_->setPixmap(QPixmap::fromImage(image));
}

int BrushSettingsPanel::currentPreset() const { return tools_->hasBrush() ? BrushLibrary::instance().indexOf(tools_->brushPreset()) : -1; }

void BrushSettingsPanel::updatePreset(std::optional<bool> toolSettings)
{
    BrushLibrary::instance().update(currentPreset(), tools_->activeBrush(), toolSettings);
    refresh();
}

void BrushSettingsPanel::fillMenu(QMenu& menu)
{
    // Boîte Nouvelle forme prédéfinie pas encore faite (bouton « Créer une forme » du panneau Formes aussi grisé)
    menu.addAction(tr("Nouvelle forme prédéfinie…"))->setEnabled(false);
    menu.addSeparator();
    menu.addAction(tr("Effacer les commandes de forme"), this, [this] {
        edit([](img::BrushSettings& b) { b = img::clearBrushControls(b); });
        refresh();
    });
    // Pas de verrous de section ni de Texture : PhotoCraft grise ces lignes sans verrou et sans Texture
    menu.addAction(tr("Réinitialiser tous les paramètres verrouillés"))->setEnabled(false);
    menu.addAction(tr("Copier la texture dans les autres outils"))->setEnabled(false);
}

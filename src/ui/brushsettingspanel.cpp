#include "brushsettingspanel.h"

#include "brushespanel.h"
#include "curveeditor.h"
#include "icons.h"
#include "newbrushdialog.h"
#include "patternpicker.h"
#include "scaledslider.h"
#include "toolstate.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <vector>

namespace {

// Sections de Photoshop, dans son ordre
struct SectionInfo {
    const char* name;
    bool checkable;
};
constexpr SectionInfo kSections[] = {
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Forme de la pointe"), false},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Dynamique de forme"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Diffusion"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Texture"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Forme double"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Dynamique de la couleur"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Transfert"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Pose du pinceau"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Bruit"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Bords humides"), true},
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Aérographe"), true}, // la case seule, comme le bouton de la barre d'options
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Lissage"), true}, // active le Lissage de la barre d'options
    {QT_TRANSLATE_NOOP("BrushSettingsPanel", "Protéger la texture"), true},
};

// Aucun réglage du panneau ne sert : le Déplacement ne peint pas (PhotoCraft #27445), le Remplacement de couleur et le
// Correcteur localisé ne prennent que la pointe de leur barre d'options (#28358)
bool noBrushSettings(Tool tool) { return tool == Tool::Move || tool == Tool::ColorReplacement || tool == Tool::SpotHealing; }

// La section sert à l'outil actif (PhotoCraft #25421, #27445) : aucune pour ceux de noBrushSettings ; ni Forme double, ni Couleur, ni
// Bruit, ni Bords humides pour le Pinceau mélangeur ; ni Couleur, ni Bords humides pour la Gomme, ni Aérographe non plus en
// Crayon, et aucune en Carré ; ni Couleur, ni Lissage pour le Tampon de duplication ; pas de Bords humides pour le Crayon, ni
// pour le Pinceau dans un document Bitmap.
bool sectionUsable(const ToolState& tools, int index, bool bitmap)
{
    switch (tools.tool) {
    case Tool::Move:
    case Tool::ColorReplacement:
    case Tool::SpotHealing: return false;
    case Tool::MixerBrush: return index != 4 && index != 5 && index != 8 && index != 9;
    case Tool::Eraser:
        if (tools.eraserMode == EraserMode::Block) return false;
        return index != 5 && index != 9 && (index != 10 || tools.eraserMode == EraserMode::Brush);
    case Tool::CloneStamp: return index != 5 && index != 11;
    case Tool::Pencil: return index != 9;
    case Tool::Brush: return index != 9 || !bitmap;
    default: return true;
    }
}

// Sa case paraît décochée quel que soit le réglage, qui est gardé pour un outil ou un mode qui s'en sert
bool sectionCleared(const ToolState& tools, int index)
{
    if (noBrushSettings(tools.tool)) return true;
    if (tools.tool != Tool::Eraser || tools.eraserMode == EraserMode::Brush) return false;
    return tools.eraserMode == EraserMode::Block || index == 10;
}

// La case d'une section qui s'active : son réglage « enabled »
bool* sectionFlag(img::BrushSettings& b, int index)
{
    switch (index) {
    case 1: return &b.shapeDynamics.enabled;
    case 2: return &b.scattering.enabled;
    case 3: return &b.texture.enabled;
    case 4: return &b.dualBrush.enabled;
    case 5: return &b.colorDynamics.enabled;
    case 6: return &b.transfer.enabled;
    case 7: return &b.pose.enabled;
    case 8: return &b.noise;
    case 9: return &b.wetEdges;
    case 10: return &b.buildUp;
    case 11: return &b.smoothing.enabled;
    case 12: return &b.protectTexture;
    default: return nullptr;
    }
}

img::BrushSection sectionOf(int index) { return static_cast<img::BrushSection>(index - 1); }

// Les sections qui ont une page de réglages ; les suivantes n'ont que leur case
constexpr int kPages = 8;

// Le cadenas à droite du nom : fermé s'il garde la section, sinon ouvert et pâle
constexpr int kLocked = Qt::UserRole;
constexpr int kLockWidth = 20;
class SectionDelegate final : public QStyledItemDelegate {
public:
    SectionDelegate(QObject* parent, std::function<void(int, bool)> toggled, std::function<void()> switched)
        : QStyledItemDelegate(parent), toggled_(std::move(toggled)), switched_(std::move(switched)) {}

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::paint(p, option, index);
        if (index.row() == 0) return;
        const bool locked = index.data(kLocked).toBool(), usable = option.state & QStyle::State_Enabled;
        const QRect at = QStyle::alignedRect(option.direction, Qt::AlignCenter, {14, 14}, lockRect(option));
        p->save();
        p->setOpacity(locked && usable ? 1 : 0.35);
        icons::get(locked ? QStringLiteral("lock") : QStringLiteral("lock-open")).paint(p, at);
        p->restore();
    }

    bool editorEvent(QEvent* e, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override
    {
        if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::MouseButtonDblClick)
            if (const auto* m = static_cast<QMouseEvent*>(e); m->button() == Qt::RightButton) { // comme un clic (PhotoCraft #27464)
                QMouseEvent left(m->type(), m->position(), m->globalPosition(), Qt::LeftButton, m->buttons(), m->modifiers(), m->pointingDevice());
                return editorEvent(&left, model, option, index);
            }
        if (index.row() > 0 && (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseButtonRelease || e->type() == QEvent::MouseButtonDblClick)) {
            const auto* m = static_cast<QMouseEvent*>(e);
            if (m->button() == Qt::LeftButton && lockRect(option).contains(m->position().toPoint())) {
                if (e->type() == QEvent::MouseButtonRelease) toggled_(index.row(), !index.data(kLocked).toBool());
                return true;
            }
            // Toute la ligne d'une case seule la coche (PhotoCraft #4463)
            if (m->button() == Qt::LeftButton && index.row() >= kPages) {
                if (e->type() == QEvent::MouseButtonRelease && index.flags() & Qt::ItemIsEnabled) {
                    model->setData(index, index.data(Qt::CheckStateRole).toInt() == Qt::Checked ? Qt::Unchecked : Qt::Checked, Qt::CheckStateRole);
                    switched_();
                }
                return true;
            }
        }
        return QStyledItemDelegate::editorEvent(e, model, option, index);
    }

private:
    static QRect lockRect(const QStyleOptionViewItem& option)
    {
        return QStyle::visualRect(option.direction, option.rect, option.rect.adjusted(option.rect.width() - kLockWidth, 0, 0, 0));
    }
    std::function<void(int, bool)> toggled_;
    std::function<void()> switched_; // une case seule vient de changer
};

// Page plus haute que le panneau : elle défile
QWidget* scrolled(QWidget* page)
{
    auto* area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setWidget(page);
    area->setMinimumWidth(page->minimumSizeHint().width() + area->style()->pixelMetric(QStyle::PM_ScrollBarExtent));
    return area;
}

// La pointe seule d'une forme, réduite au carré côté × côté
QIcon tipIcon(const img::BrushSettings& preset, int side, bool pencil)
{
    img::BrushSettings b{.size = std::min(preset.size, static_cast<float>(side - 2)), .hardness = preset.hardness, .pressureSize = false};
    b.tip = preset.tip;
    b.aliased = pencil;
    b.angle = preset.angle;
    b.roundness = preset.roundness;
    img::Plane plane;
    img::BrushStroke(plane, b, {220, 220, 220, 255}, false, {0, 0, side, side}).begin(static_cast<float>(side) / 2, static_cast<float>(side) / 2, 1);
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const img::Rgba8 p = plane.pixels.pixel(x, y);
            reinterpret_cast<QRgb*>(image.scanLine(y))[x] = qRgba(p.r, p.g, p.b, p.a);
        }
    return QIcon(QPixmap::fromImage(image));
}

int percent(float x) { return static_cast<int>(std::lround(x * 100)); }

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
    brushes->setToolTip(tr("Afficher le panneau Formes"));
    left->addWidget(brushes);
    sections_ = new QListWidget;
    sections_->setObjectName(QStringLiteral("brushSettingsSections"));
    sections_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    for (const SectionInfo& info : kSections) {
        auto* item = new QListWidgetItem(tr(info.name), sections_);
        Qt::ItemFlags flags = Qt::ItemIsSelectable | Qt::ItemIsEnabled;
        if (info.checkable) {
            flags |= Qt::ItemIsUserCheckable;
            item->setCheckState(Qt::Unchecked);
        }
        item->setFlags(flags);
    }
    sections_->setItemDelegate(new SectionDelegate(sections_, [this](int row, bool locked) { setSectionLocked(row, locked); },
                                                   [this] { sections_->setCurrentRow(pages_->currentIndex()); }));
    left->addWidget(sections_, 1);
    // Assez large pour le plus long nom de section
    int widest = 0;
    for (int i = 0; i < sections_->count(); ++i) widest = std::max(widest, sections_->fontMetrics().horizontalAdvance(sections_->item(i)->text()));
    sections_->setFixedWidth(widest + 44 + kLockWidth);
    brushes->setFixedWidth(widest + 44 + kLockWidth);
    top->addLayout(left);
    // À droite : la page de la section
    pages_ = new QStackedWidget;
    pages_->setObjectName(QStringLiteral("brushSettingsPages"));
    pages_->addWidget(tipPage());
    pages_->addWidget(shapeDynamicsPage());
    pages_->addWidget(scatteringPage());
    pages_->addWidget(texturePage());
    pages_->addWidget(dualBrushPage());
    pages_->addWidget(colorDynamicsPage());
    pages_->addWidget(transferPage());
    pages_->addWidget(posePage());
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
    create_ = new QToolButton;
    create_->setObjectName(QStringLiteral("brushSettingsCreate"));
    create_->setIcon(icons::get(QStringLiteral("square-plus")));
    create_->setToolTip(tr("Créer une forme"));
    create_->setAccessibleName(create_->toolTip());
    create_->setAutoRaise(true);
    connect(create_, &QToolButton::clicked, this, [this] { NewBrushDialog::ask(*tools_, this); });
    bottom->addWidget(create_);
    v->addLayout(bottom);

    connect(sections_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row >= kPages) return; // les réglages montrés restent là (PhotoCraft #4463)
        pages_->setCurrentIndex(row);
        enablePage();
    });
    connect(sections_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (syncing_) return;
        const int row = sections_->row(item);
        const bool on = item->checkState() == Qt::Checked;
        if (heldByPressure(row)) {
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

void BrushSettingsPanel::setSectionLocked(int index, bool locked)
{
    if (index <= 0 || index >= sections_->count()) return;
    edit([&](img::BrushSettings& b) { b.setLocked(sectionOf(index), locked); });
    refresh();
}

// La page choisie reste affichée, mais grisée, quand l'outil ne s'en sert pas ; celles du Pinceau mélangeur restent réglables
void BrushSettingsPanel::enablePage()
{
    const int row = pages_->currentIndex();
    if (row >= 0) pages_->setEnabled(tools_->tool == Tool::MixerBrush || sectionUsable(*tools_, row, inBitmap && inBitmap()));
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
    const bool bitmap = inBitmap && inBitmap();
    for (int i = 0; i < sections_->count(); ++i) {
        QListWidgetItem* item = sections_->item(i);
        item->setFlags(item->flags().setFlag(Qt::ItemIsEnabled, sectionUsable(*tools_, i, bitmap)));
        if (bool* f = sectionFlag(b, i))
            item->setCheckState(!sectionCleared(*tools_, i) && (*f || heldByPressure(i)) ? Qt::Checked : Qt::Unchecked);
        if (i > 0) {
            const bool locked = b.locked(sectionOf(i));
            item->setData(kLocked, locked);
            item->setToolTip((locked ? tr("Déverrouiller %1 : ses réglages suivront la forme choisie") : tr("Verrouiller %1 : ses réglages resteront quand une autre forme est choisie")).arg(tr(kSections[i].name)));
        }
    }
    enablePage();
    for (const auto& r : readers_) r();
    const int preset = currentPreset();
    update_->setEnabled(preset >= 0);
    create_->setEnabled(tools_->hasBrushPreset());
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
    QSpinBox* spin = newBrushNumber(); // une valeur hors de la plage ouvre l'alerte de la barre d'options (PhotoCraft #27456)
    spin->setObjectName(objectName);
    spin->setRange(min, max);
    spin->setSuffix(suffix);
    row->addWidget(spin);
    g->addLayout(row);
    spin->setAccessibleName(label);
    auto* s = new ScaledSlider(max == 5000 ? TrackScale::BrushSize : TrackScale::Linear);
    s->setRange(min, max);
    s->setAccessibleName(label);
    setHomeValue(spin, get(img::BrushSettings{})); // un double-clic remet la valeur d'une forme neuve (PhotoCraft #3099)
    s->bringsHome(spin);
    g->addWidget(s);
    connect(s, &QSlider::valueChanged, spin, &QSpinBox::setValue);
    connect(spin, &QSpinBox::valueChanged, s, &QSlider::setValue);
    connect(spin, &QSpinBox::valueChanged, this, [this, set](int value) { edit([&](img::BrushSettings& b) { set(b, value); }); });
    // La Gomme en Carré ne se sert ni de la taille ni du pas des deux pointes : leurs champs restent vides, la valeur est
    // gardée pour les autres modes (PhotoCraft #26585) ; avec un outil de noBrushSettings, tous les champs
    const bool ofTip = objectName == QStringLiteral("tipSize") || objectName == QStringLiteral("tipSpacing") || objectName == QStringLiteral("dualSize") ||
                       objectName == QStringLiteral("dualSpacing");
    const bool hardness = objectName == QStringLiteral("tipHardness"), spacing = objectName == QStringLiteral("tipSpacing");
    readers_.push_back([this, spin, s, get, suffix, ofTip, hardness, spacing] {
        const QSignalBlocker b1(spin), b2(s);
        // Une pointe échantillonnée n'a pas de dureté : champ vide et grisé, la valeur attend une pointe ronde (PhotoCraft #17600)
        const bool sampled = hardness && tools_->activeBrush().tip;
        if (hardness) spin->setEnabled(!sampled), s->setEnabled(!sampled);
        // « Pas » décoché : de même, la valeur reste (PhotoCraft #28357)
        const bool unspaced = spacing && !tools_->activeBrush().spacingEnabled;
        if (spacing) spin->setEnabled(!unspaced), s->setEnabled(!unspaced);
        const bool blank = sampled || unspaced || noBrushSettings(tools_->tool) || (ofTip && tools_->tool == Tool::Eraser && tools_->eraserMode == EraserMode::Block);
        const int value = blank ? spin->minimum() : get(tools_->activeBrush());
        spin->setSpecialValueText(blank ? QStringLiteral(" ") : QString());
        spin->setSuffix(blank ? QString() : suffix);
        spin->setValue(value);
        s->setValue(value);
        s->setBlank(blank);
    });
    return w;
}

// Le Pinceau et le Crayon montrent les boutons de pression de leur barre dans le panneau (PhotoCraft #25342)
bool BrushSettingsPanel::takesPressureSize() const { return (tools_->tool == Tool::Pencil || tools_->tool == Tool::Brush) && tools_->activeBrush().pressureSize; }
bool BrushSettingsPanel::takesPressureOpacity() const { return (tools_->tool == Tool::Pencil || tools_->tool == Tool::Brush) && tools_->activeBrush().pressureOpacity; }
bool BrushSettingsPanel::heldByPressure(int section) const { return (section == 1 && takesPressureSize()) || (section == 6 && takesPressureOpacity()); }

QWidget* BrushSettingsPanel::control(const QString& objectName, bool angle, std::function<img::BrushDynamic&(img::BrushSettings&)> dynamic,
                                     std::function<bool()> overridden, bool rotation)
{
    auto* w = new QWidget;
    auto* rows = new QVBoxLayout(w);
    rows->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    rows->addLayout(row);
    auto* warning = new QLabel;
    warning->setObjectName(objectName + QStringLiteral("Override"));
    warning->setPixmap(icons::get(QStringLiteral("triangle-alert")).pixmap(16, 16));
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
    if (rotation) items.push_back({tr("Rotation"), img::BrushControl::Rotation});
    if (angle) {
        items.push_back({tr("Direction initiale"), img::BrushControl::InitialDirection});
        items.push_back({tr("Direction"), img::BrushControl::Direction});
    }
    for (const auto& [text, c] : items) box->addItem(text, static_cast<int>(c));
    row->addWidget(box, 1);
    QSpinBox* steps = newBrushNumber();
    steps->setObjectName(objectName + QStringLiteral("Steps"));
    steps->setRange(1, 9999);
    steps->setToolTip(tr("Nombre de pas du fondu"));
    row->addWidget(steps);
    connect(box, &QComboBox::currentIndexChanged, this, [this, box, dynamic, steps](int) {
        steps->setEnabled(box->currentData().toInt() == static_cast<int>(img::BrushControl::Fade));
        edit([&](img::BrushSettings& b) { dynamic(b).control = static_cast<img::BrushControl>(box->currentData().toInt()); });
        refresh(); // la courbe de réponse et les minimums suivent le pilotage
    });
    connect(steps, &QSpinBox::valueChanged, this, [this, dynamic](int n) { edit([&](img::BrushSettings& b) { dynamic(b).fadeSteps = n; }); });
    // Courbe de réponse du pilotage, sous la ligne quand son bouton l'ouvre (PhotoCraft, brush_sections.rs) ; l'angle n'en a
    // pas, et la pression prise à la barre d'options est brute : la courbe enregistrée et son état restent alors cachés
    QToolButton* curve = nullptr;
    QWidget* shape = nullptr;
    CurveEditor* graph = nullptr;
    if (!angle) {
        curve = new QToolButton;
        curve->setObjectName(objectName + QStringLiteral("CurveButton"));
        curve->setIcon(icons::get(QStringLiteral("spline")));
        curve->setToolTip(tr("Courbe de réponse"));
        curve->setAccessibleName(curve->toolTip());
        curve->setAutoRaise(true);
        curve->setCheckable(true);
        row->addWidget(curve);
        shape = new QWidget;
        shape->setObjectName(objectName + QStringLiteral("Curve"));
        auto* column = new QVBoxLayout(shape);
        column->setContentsMargins(0, 0, 0, 0);
        auto change = [this, dynamic](const img::CurvePoints& points) {
            edit([&](img::BrushSettings& b) { dynamic(b).curve = img::ResponseCurve(points); });
        };
        auto place = std::make_shared<CurveEditor*>();
        graph = *place = new CurveEditor([change, place] { change((*place)->points()); });
        graph->setObjectName(objectName + QStringLiteral("CurveGraph"));
        graph->setFixedSize(180, 180);
        graph->setResponse([](const img::CurvePoints& points, float x) { return img::ResponseCurve(points).eval(x); }, img::ResponseCurve::kMaxPoints);
        column->addWidget(graph);
        auto* presets = new QHBoxLayout;
        const std::pair<QString, img::CurvePoints> shapes[] = {{tr("Linéaire"), {{0, 0}, {1, 1}}}, {tr("Douce"), {{0, 0}, {.3f, .6f}, {1, 1}}}, {tr("Dure"), {{0, 0}, {.6f, .3f}, {1, 1}}}};
        for (const auto& [text, points] : shapes) {
            auto* b = new QPushButton(text);
            connect(b, &QPushButton::clicked, this, [this, change, points] {
                change(points);
                refresh();
            });
            presets->addWidget(b);
        }
        presets->addStretch(1);
        column->addLayout(presets);
        rows->addWidget(shape);
        connect(curve, &QToolButton::clicked, this, [this, objectName] {
            if (!openCurves_.remove(objectName)) openCurves_.insert(objectName);
            refresh();
        });
    }
    readers_.push_back([this, box, steps, dynamic, overridden, warning, objectName, offered = box->count(), curve, shape, graph] {
        const QSignalBlocker b1(box), b2(steps);
        img::BrushDynamic& d = dynamic(tools_->activeBrush());
        // Pris par le bouton de pression : Pression de la plume montrée, le réglage enregistré reste
        const bool removeSize = tools_->tool == Tool::Remove && &d == &tools_->remove.brush.shapeDynamics.size;
        const bool over = (removeSize && tools_->remove.brush.pressureSize) || (overridden && overridden());
        // La taille suit la pression, mais aucun stylet n'a servi et la Pose ne la remplace pas (PhotoCraft #27466)
        const img::BrushPose& pose = tools_->activeBrush().pose;
        const bool penless = !over && objectName == QLatin1String("sizeControl") && d.control == img::BrushControl::PenPressure && !tools_->penSeen &&
                             !(pose.enabled && pose.overridePressure);
        const QString why = penless ? tr("La pression de la plume demande un stylet ; aucun n'a encore servi") : tr("Piloté par le bouton de pression de la barre d'options");
        warning->setAccessibleName(why);
        warning->setToolTip(penless ? why : QString());
        warning->setVisible(over || penless);
        box->setEnabled(!over && !removeSize);
        const img::BrushControl shown = over ? img::BrushControl::PenPressure : d.control;
        // Un pilotage enregistré que la liste ne propose pas y reste montré
        const std::pair<QString, img::BrushControl> others[] = {{tr("Rotation"), img::BrushControl::Rotation}, {tr("Direction initiale"), img::BrushControl::InitialDirection},
                                                                {tr("Direction"), img::BrushControl::Direction}};
        while (box->count() > offered) box->removeItem(offered);
        for (const auto& [text, c] : others)
            if (shown == c && box->findData(static_cast<int>(c)) < 0) box->addItem(text, static_cast<int>(c));
        box->setCurrentIndex(std::max(0, box->findData(static_cast<int>(shown))));
        steps->setValue(d.fadeSteps);
        steps->setEnabled(!over && d.control == img::BrushControl::Fade);
        if (!curve) return;
        const bool open = openCurves_.contains(objectName), shaped = !over && d.control != img::BrushControl::Off &&
                          d.control != img::BrushControl::InitialDirection && d.control != img::BrushControl::Direction;
        curve->setVisible(shaped);
        curve->setChecked(open || !d.curve.linear());
        shape->setVisible(shaped && open);
        if (img::ResponseCurve(graph->points()) != d.curve) graph->setPoints(d.curve.points());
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

// Forme de la pointe : Taille, Retourner X et Y, Angle, Arrondi, Dureté, Pas
QWidget* BrushSettingsPanel::tipPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->addWidget(tipGrid(false), 1);
    v->addWidget(slider(QStringLiteral("tipSize"), tr("Taille"), 1, 5000, tr(" px"), [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.size)); },
                        [](img::BrushSettings& b, int x) { b.resizeWithDual(static_cast<float>(x)); }));
    auto* flips = new QHBoxLayout;
    flips->addWidget(check(QStringLiteral("tipFlipX"), tr("Retourner X"), [](const img::BrushSettings& b) { return b.flipX; },
                           [](img::BrushSettings& b, bool on) { b.flipX = on; }));
    flips->addWidget(check(QStringLiteral("tipFlipY"), tr("Retourner Y"), [](const img::BrushSettings& b) { return b.flipY; },
                           [](img::BrushSettings& b, bool on) { b.flipY = on; }));
    flips->addStretch(1);
    v->addLayout(flips);
    v->addWidget(slider(QStringLiteral("tipAngle"), tr("Angle"), -180, 180, QStringLiteral("°"), [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.angle)); },
                        [](img::BrushSettings& b, int x) { b.angle = static_cast<float>(x); }));
    v->addWidget(slider(QStringLiteral("tipRoundness"), tr("Arrondi"), 0, 100, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.roundness * 100)); },
                        [](img::BrushSettings& b, int x) { b.roundness = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("tipHardness"), tr("Dureté"), 0, 100, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.hardness * 100)); },
                        [](img::BrushSettings& b, int x) { b.hardness = static_cast<float>(x) / 100.0f; }));
    v->addWidget(check(QStringLiteral("tipSpacingOn"), tr("Pas"), [](const img::BrushSettings& b) { return b.spacingEnabled; },
                       [](img::BrushSettings& b, bool on) { b.spacingEnabled = on; }));
    auto* spacing = slider(QStringLiteral("tipSpacing"), QString(), 1, 1000, QStringLiteral(" %"),
                           [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.spacing * 100)); },
                           [](img::BrushSettings& b, int x) { b.spacing = static_cast<float>(x) / 100.0f; });
    // La case au-dessus porte son nom à l'écran ; un lecteur d'écran le veut aussi sur le champ et le curseur (PhotoCraft #5224)
    for (QWidget* w : {static_cast<QWidget*>(spacing->findChild<QSpinBox*>()), static_cast<QWidget*>(spacing->findChild<ScaledSlider*>())}) w->setAccessibleName(tr("Pas"));
    v->addWidget(spacing);
    return scrolled(w);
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
                         [this] { return takesPressureSize(); }, false)); // sans Rotation (PhotoCraft #27448)
    QWidget* sizeMinimum = slider(QStringLiteral("sizeMinimum"), tr("Diamètre minimal"), 0, 100, QStringLiteral(" %"),
                                  [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.size.minimum); },
                                  [](img::BrushSettings& b, int x) { b.shapeDynamics.size.minimum = static_cast<float>(x) / 100.0f; });
    // La pression remplace le pilotage de la taille, mais une variation de la taille garde le minimum enregistré (PhotoCraft)
    readers_.push_back([this, sizeMinimum] {
        const img::BrushSettings& b = tools_->activeBrush();
        sizeMinimum->setEnabled(takesPressureSize() ? b.shapeDynamics.enabled && b.shapeDynamics.size.jitter > 0
                                                     : b.shapeDynamics.size.control != img::BrushControl::Off);
    });
    v->addWidget(sizeMinimum);
    auto* tilt = slider(QStringLiteral("tiltScale"), tr("Échelle d'inclinaison"), 0, 200, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.shapeDynamics.tiltScale); },
                        [](img::BrushSettings& b, int x) { b.shapeDynamics.tiltScale = static_cast<float>(x) / 100.0f; });
    readers_.push_back([this, tilt] { tilt->setEnabled(!takesPressureSize() && tools_->activeBrush().shapeDynamics.size.control == img::BrushControl::PenTilt); });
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
    v->addWidget(check(QStringLiteral("brushProjection"), tr("Projection du pinceau"), [](const img::BrushSettings& b) { return b.shapeDynamics.brushProjection; },
                       [](img::BrushSettings& b, bool on) { b.shapeDynamics.brushProjection = on; }));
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
    // Le Pinceau mélangeur n'a pas d'opacité : groupe grisé, réglages gardés (PhotoCraft)
    auto* opacity = new QWidget;
    auto* o = new QVBoxLayout(opacity);
    o->setContentsMargins(0, 0, 0, 0);
    readers_.push_back([this, opacity] { opacity->setEnabled(tools_->tool != Tool::MixerBrush); });
    v->addWidget(opacity);
    o->addWidget(slider(QStringLiteral("opacityJitter"), tr("Variation de l'opacité"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.transfer.opacity.jitter); },
                        [](img::BrushSettings& b, int x) { b.transfer.opacity.jitter = static_cast<float>(x) / 100.0f; }));
    o->addWidget(control(QStringLiteral("opacityControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.transfer.opacity; },
                         [this] { return takesPressureOpacity(); }, false));
    QWidget* opacityMinimum = slider(QStringLiteral("opacityMinimum"), tr("Minimum"), 0, 100, QStringLiteral(" %"),
                                     [pct](const img::BrushSettings& b) { return pct(b.transfer.opacity.minimum); },
                                     [](img::BrushSettings& b, int x) { b.transfer.opacity.minimum = static_cast<float>(x) / 100.0f; });
    // Le bouton de pression ignore le minimum enregistré : grisé tant qu'il est actif (PhotoCraft)
    readers_.push_back([this, opacityMinimum] { opacityMinimum->setEnabled(!takesPressureOpacity()); });
    o->addWidget(opacityMinimum);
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
    f->addWidget(control(QStringLiteral("flowControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.transfer.flow; }, {}, false));
    f->addWidget(slider(QStringLiteral("flowMinimum"), tr("Minimum"), 0, 100, QStringLiteral(" %"),
                        [pct](const img::BrushSettings& b) { return pct(b.transfer.flow.minimum); },
                        [](img::BrushSettings& b, int x) { b.transfer.flow.minimum = static_cast<float>(x) / 100.0f; }));
    // Humidité et Mélange ne servent qu'au Pinceau mélangeur : visibles mais grisés pour les autres outils
    auto* mixer = new QWidget;
    auto* m = new QVBoxLayout(mixer);
    m->setContentsMargins(0, 0, 0, 0);
    readers_.push_back([this, mixer] { mixer->setEnabled(tools_->tool == Tool::MixerBrush); });
    v->addWidget(mixer);
    const auto group = [&](const QString& name, const QString& label, img::BrushDynamic img::BrushTransfer::*of) {
        m->addWidget(slider(name + QStringLiteral("Jitter"), label, 0, 100, QStringLiteral(" %"),
                            [pct, of](const img::BrushSettings& b) { return pct((b.transfer.*of).jitter); },
                            [of](img::BrushSettings& b, int x) { (b.transfer.*of).jitter = static_cast<float>(x) / 100.0f; }));
        m->addWidget(control(name + QStringLiteral("Control"), false, [of](img::BrushSettings& b) -> img::BrushDynamic& { return b.transfer.*of; }));
        m->addWidget(slider(name + QStringLiteral("Minimum"), tr("Minimum"), 0, 100, QStringLiteral(" %"),
                            [pct, of](const img::BrushSettings& b) { return pct((b.transfer.*of).minimum); },
                            [of](img::BrushSettings& b, int x) { (b.transfer.*of).minimum = static_cast<float>(x) / 100.0f; }));
    };
    group(QStringLiteral("wetness"), tr("Variation de l'humidité"), &img::BrushTransfer::wetness);
    group(QStringLiteral("mix"), tr("Variation du mélange"), &img::BrushTransfer::mix);
    v->addStretch(1);
    return w;
}

// Liste Mode des pages Texture et Forme double
QWidget* BrushSettingsPanel::maskMode(const QString& objectName, std::function<img::MaskMode&(img::BrushSettings&)> mode, bool dual)
{
    auto* w = new QWidget;
    auto* row = new QHBoxLayout(w);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(new QLabel(tr("Mode :")));
    auto* box = new QComboBox;
    box->setObjectName(objectName);
    // La Forme double ne propose ni Soustraction ni Hauteur ; une forme qui les a enregistrées les garde (PhotoCraft #27450)
    const QStringList names{tr("Produit"), tr("Soustraction"), tr("Obscurcir"), tr("Incrustation"), tr("Densité couleur -"), tr("Densité couleur +"),
                            tr("Densité linéaire +"), tr("Mélange maximal"), tr("Hauteur linéaire"), tr("Hauteur")};
    for (int i = 0; i < names.size(); ++i)
        if (!dual || (static_cast<img::MaskMode>(i) != img::MaskMode::Subtract && static_cast<img::MaskMode>(i) != img::MaskMode::Height)) box->addItem(names[i], i);
    row->addWidget(box, 1);
    connect(box, &QComboBox::currentIndexChanged, this, [this, mode, box] { edit([&](img::BrushSettings& b) { mode(b) = static_cast<img::MaskMode>(box->currentData().toInt()); }); });
    readers_.push_back([this, box, mode, names, offered = box->count()] {
        const QSignalBlocker b(box);
        const int stored = static_cast<int>(mode(tools_->activeBrush()));
        while (box->count() > offered) box->removeItem(offered);
        if (box->findData(stored) < 0) box->addItem(names[stored], stored);
        box->setCurrentIndex(box->findData(stored));
    });
    return w;
}

// Texture : le motif (de la bibliothèque ou calculé), son échelle et ses tons, le mode et la profondeur ; à chaque
// pointe, la profondeur varie aussi
QWidget* BrushSettingsPanel::texturePage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    auto* picker = new PatternPicker;
    picker->setObjectName(QStringLiteral("texturePatterns"));
    picker->setFixedHeight(130);
    connect(picker, &PatternPicker::chosen, this, [this](const img::Pattern& p) {
        edit([&](img::BrushSettings& b) { b.texture.pattern = img::brushPatternFrom(p); });
        refresh();
    });
    v->addWidget(picker);
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Motif :")));
    auto* style = new QComboBox;
    style->setObjectName(QStringLiteral("textureStyle"));
    const QStringList styles{tr("Papier"), tr("Toile"), tr("Bruit"), tr("Points"), tr("Lavis")};
    style->addItems(styles);
    row->addWidget(style, 1);
    v->addLayout(row);
    connect(style, &QComboBox::currentIndexChanged, this, [this, styles](int i) {
        if (i < 0 || i >= styles.size()) return;
        edit([&](img::BrushSettings& b) {
            auto& p = b.texture.pattern;
            p = {.style = static_cast<img::BrushPatternStyle>(i), .size = p.tile ? 128 : p.size};
        });
        refresh();
    });
    v->addWidget(check(QStringLiteral("textureInvert"), tr("Inverser"), [](const img::BrushSettings& b) { return b.texture.invert; },
                       [](img::BrushSettings& b, bool on) { b.texture.invert = on; }));
    auto* size = slider(QStringLiteral("texturePatternSize"), tr("Taille du motif"), 16, 1024, tr(" px"),
                        [](const img::BrushSettings& b) { return b.texture.pattern.size; }, [](img::BrushSettings& b, int x) { b.texture.pattern.size = x; });
    v->addWidget(size);
    readers_.push_back([this, picker, style, styles, size] {
        const QSignalBlocker b(style);
        const img::BrushPattern& p = tools_->activeBrush().texture.pattern;
        if (p.tile && style->count() == styles.size()) style->addItem(tr("Personnalisé"));
        else if (!p.tile && style->count() > styles.size()) style->removeItem(static_cast<int>(styles.size()));
        style->setCurrentIndex(p.tile ? static_cast<int>(styles.size()) : static_cast<int>(p.style));
        size->setVisible(!p.tile);
        const auto id = QByteArray::fromStdString(p.tile ? p.id : std::string());
        picker->clearSelection();
        if (id.isEmpty()) return;
        for (QTreeWidgetItemIterator it(picker); *it; ++it)
            if ((*it)->data(0, Qt::UserRole + 1).toByteArray() == id) (*it)->setSelected(true);
    });
    v->addWidget(slider(QStringLiteral("textureScale"), tr("Échelle"), 1, 1000, QStringLiteral(" %"), [](const img::BrushSettings& b) { return percent(b.texture.scale); },
                        [](img::BrushSettings& b, int x) { b.texture.scale = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("textureBrightness"), tr("Luminosité"), -150, 150, QString(),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.texture.brightness * 150)); },
                        [](img::BrushSettings& b, int x) { b.texture.brightness = static_cast<float>(x) / 150.0f; }));
    v->addWidget(slider(QStringLiteral("textureContrast"), tr("Contraste"), -50, 100, QString(),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.texture.contrast * (b.texture.contrast < 0 ? 50 : 100))); },
                        [](img::BrushSettings& b, int x) { b.texture.contrast = static_cast<float>(x) / (x < 0 ? 50.0f : 100.0f); }));
    auto* each = new QWidget;
    v->addWidget(check(QStringLiteral("textureEachTip"), tr("Appliquer la texture à chaque pointe"), [](const img::BrushSettings& b) { return b.texture.eachTip; },
                       [each](img::BrushSettings& b, bool on) {
                           b.texture.eachTip = on;
                           each->setEnabled(on);
                       }));
    v->addWidget(maskMode(QStringLiteral("textureMode"), [](img::BrushSettings& b) -> img::MaskMode& { return b.texture.mode; }));
    v->addWidget(slider(QStringLiteral("textureDepth"), tr("Profondeur"), 0, 100, QStringLiteral(" %"), [](const img::BrushSettings& b) { return percent(b.texture.depth); },
                        [](img::BrushSettings& b, int x) { b.texture.depth = static_cast<float>(x) / 100.0f; }));
    auto* e = new QVBoxLayout(each);
    e->setContentsMargins(0, 0, 0, 0);
    // Grisée tant que ni la variation ni un contrôle ne changent la profondeur (PhotoCraft #27447)
    QWidget* minimum = slider(QStringLiteral("textureMinimumDepth"), tr("Profondeur minimale"), 0, 100, QStringLiteral(" %"),
                              [](const img::BrushSettings& b) { return percent(b.texture.depthJitter.minimum); },
                              [](img::BrushSettings& b, int x) { b.texture.depthJitter.minimum = static_cast<float>(x) / 100.0f; });
    e->addWidget(minimum);
    const auto varies = [this, minimum] {
        const img::BrushDynamic& d = tools_->activeBrush().texture.depthJitter;
        minimum->setEnabled(d.jitter > 0 || d.control != img::BrushControl::Off);
    };
    e->addWidget(slider(QStringLiteral("textureDepthJitter"), tr("Variation de la profondeur"), 0, 100, QStringLiteral(" %"),
                        [](const img::BrushSettings& b) { return percent(b.texture.depthJitter.jitter); },
                        [varies](img::BrushSettings& b, int x) {
                            b.texture.depthJitter.jitter = static_cast<float>(x) / 100.0f;
                            varies();
                        }));
    QWidget* depthControl = control(QStringLiteral("textureDepthControl"), false, [](img::BrushSettings& b) -> img::BrushDynamic& { return b.texture.depthJitter; });
    connect(depthControl->findChild<QComboBox*>(QStringLiteral("textureDepthControl")), &QComboBox::currentIndexChanged, this, varies);
    e->addWidget(depthControl);
    v->addWidget(each);
    readers_.push_back(varies);
    readers_.push_back([this, each] { each->setEnabled(tools_->activeBrush().texture.eachTip); });
    v->addStretch(1);
    return scrolled(w);
}

namespace {
// La seconde pointe d'une forme, seule
img::BrushSettings dualTip(const img::DualBrush& d)
{
    img::BrushSettings b;
    b.tip = d.tip;
    b.size = d.size;
    b.hardness = d.hardness;
    b.angle = d.angle;
    b.roundness = d.roundness;
    b.spacing = d.spacing;
    return b;
}

bool sameTip(const img::BrushTip* a, const img::BrushTip* b)
{
    return a == b || (a && b && a->width == b->width && a->height == b->height && a->data == b->data);
}
// Les vignettes attendent que la page devienne visible, y compris si une bibliothèque est chargée au démarrage.
class TipGrid : public QListWidget {
public:
    std::function<void()> sync;
    bool pencil = false;
    bool reveal = false; // la forme choisie reste à montrer

    // La grille montre une fois la forme choisie, même prise pendant qu'elle était cachée ; passer à un outil sans forme
    // prédéfinie puis revenir garde le défilement fait à la main (PhotoCraft #28355)
    void note(Tool tool, const std::optional<std::pair<std::string, int>>& preset)
    {
        if (!preset) {
            if (seen_ && seen_->first != tool) bare_ = tool;
            else {
                seen_.reset();
                reveal = false;
            }
            return;
        }
        if (std::exchange(bare_, std::nullopt) == tool || !seen_ || seen_->second != *preset) reveal = true;
        seen_ = {tool, *preset};
    }

    void showEvent(QShowEvent* e) override
    {
        sync();
        QListWidget::showEvent(e);
    }

private:
    std::optional<std::pair<Tool, std::pair<std::string, int>>> seen_;
    std::optional<Tool> bare_; // outil sans forme prédéfinie montré depuis
};

bool sameEntry(const img::BrushSettings& a, const img::BrushSettings& b, bool compareSize = true)
{
    return (!compareSize || a.size == b.size) && (a.tip || a.hardness == b.hardness) && a.angle == b.angle && a.roundness == b.roundness &&
           a.spacing == b.spacing && sameTip(a.tip.get(), b.tip.get());
}

img::BrushSettings listedTip(const QListWidgetItem* item)
{
    const auto* preset = BrushLibrary::instance().at(item->data(Qt::UserRole).toInt());
    if (!preset) return {};
    return item->data(Qt::UserRole + 1).toBool() ? dualTip(preset->brush.dualBrush) : preset->brush;
}
} // namespace

// Forme de la pointe et Forme double : vignettes de 32 px avec le diamètre en dessous. La grille prend la hauteur
// disponible, la page défile quand il n'y a plus de place pour deux rangées (PhotoCraft #28353).
QListWidget* BrushSettingsPanel::tipGrid(bool secondary)
{
    auto* tips = new TipGrid;
    tips->setObjectName(secondary ? QStringLiteral("dualTips") : QStringLiteral("brushTips"));
    tips->setAccessibleName(tr("Pointes de forme"));
    tips->setViewMode(QListView::IconMode);
    tips->setMovement(QListView::Static);
    tips->setResizeMode(QListView::Adjust);
    tips->setUniformItemSizes(true);
    tips->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tips->setIconSize({32, 32});
    const int height = 38 + tips->fontMetrics().height();
    tips->setGridSize({std::max(40, tips->fontMetrics().horizontalAdvance(QStringLiteral("5000")) + 6), height});
    tips->setMinimumHeight(2 * height + 2 * tips->frameWidth());
    const auto fill = [tips] {
        tips->clear();
        // Chaque pointe une seule fois : celles des formes, puis celles de leurs formes doubles (PhotoCraft #28352)
        const BrushLibrary& lib = BrushLibrary::instance();
        std::map<std::array<float, 5>, std::vector<const img::BrushTip*>> listed;
        for (const bool dual : {false, true})
            for (int i = 0; i < lib.count(); ++i) {
                const img::BrushSettings& b = lib.at(i)->brush;
                if (dual && !b.dualBrush.enabled) continue;
                const img::BrushSettings tip = dual ? dualTip(b.dualBrush) : b;
                auto& same = listed[{tip.size, tip.tip ? 0 : tip.hardness, tip.angle, tip.roundness, tip.spacing}];
                if (std::ranges::any_of(same, [&](const img::BrushTip* t) { return sameTip(t, tip.tip.get()); })) continue;
                same.push_back(tip.tip.get());
                const QString size = QString::number(std::lround(tip.size));
                const QString name = QString::fromStdString(lib.at(i)->name);
                auto* item = new QListWidgetItem(tipIcon(tip, 32, tips->pencil), size, tips);
                item->setToolTip(name);
                item->setData(Qt::AccessibleTextRole, tr("%1, %2 px").arg(name, size));
                item->setData(Qt::UserRole, i);
                item->setData(Qt::UserRole + 1, dual);
            }
    };
    tips->sync = [this, tips, secondary, fill] {
        const bool pencil = !secondary && tools_->tool == Tool::Pencil;
        if (!tips->count() || tips->pencil != pencil) {
            if (!tips->count()) tips->reveal = true;
            const int scrolled = tips->verticalScrollBar()->value();
            tips->pencil = pencil;
            fill();
            tips->doItemsLayout();
            tips->verticalScrollBar()->setValue(scrolled);
        }
        if (secondary) return;
        // La pointe choisie, même après avoir changé la taille d'une pointe échantillonnée (PhotoCraft #28354).
        const auto& b = tools_->activeBrush();
        const auto* picked = BrushLibrary::instance().at(currentPreset());
        int row = -1;
        for (int i = 0; i < tips->count(); ++i) {
            const auto tip = listedTip(tips->item(i));
            if (sameEntry(tip, b)) {
                row = i;
                break;
            }
            if (b.tip && picked && sameEntry(tip, picked->brush) && sameEntry(tip, b, false)) row = i;
        }
        if (tips->currentRow() != row) {
            tips->setAutoScroll(false);
            tips->setCurrentRow(row);
            tips->setAutoScroll(true);
        }
        if (std::exchange(tips->reveal, false) && row >= 0) tips->scrollToItem(tips->item(row));
    };
    readers_.push_back([this, tips] {
        const int preset = currentPreset();
        tips->note(tools_->tool, preset < 0 ? std::nullopt : std::optional(std::pair(tools_->brushPreset(), tools_->brushPresetRank(tools_->tool))));
        if (tips->isVisible()) tips->sync();
    });
    connect(&BrushLibrary::instance(), &BrushLibrary::changed, tips, [tips] {
        tips->clear();
        if (tips->isVisible()) tips->sync();
    });
    const auto pick = [this, secondary](QListWidgetItem* item) {
        const int index = item->data(Qt::UserRole).toInt();
        const auto& lib = BrushLibrary::instance();
        const img::BrushPreset* preset = lib.at(index);
        if (!preset) return;
        const img::BrushSettings tip = listedTip(item);
        // Une pointe seule : les dynamiques, la couleur et les autres réglages de l'outil ne changent pas.
        edit([&](img::BrushSettings& b) {
            if (secondary) {
                img::DualBrush& d = b.dualBrush;
                d.tip = tip.tip;
                d.size = tip.size;
                d.hardness = tip.hardness;
                d.angle = tip.angle;
                d.roundness = tip.roundness;
                d.spacing = tip.spacing;
                return;
            }
            const auto* picked = lib.at(currentPreset());
            if (!item->data(Qt::UserRole + 1).toBool() && (!picked || !sameEntry(tip, picked->brush))) {
                tools_->brushPresets[tools_->tool] = preset->name;
                tools_->brushRanks[tools_->tool] = lib.rankOf(index);
                tools_->toolPreset.clear();
            }
            b.tip = tip.tip;
            b.tipName = tip.tipName;
            b.size = std::max(1.f, tip.size);
            b.hardness = tip.hardness;
            b.angle = tip.angle;
            b.roundness = tip.roundness;
            b.spacing = tip.spacing;
        });
        refresh();
    };
    connect(tips, &QListWidget::itemClicked, this, pick);
    if (!secondary) {
        tips->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(tips, &QListWidget::customContextMenuRequested, this, [tips, pick](QPoint at) {
            if (auto* item = tips->itemAt(at)) pick(item);
        });
    }
    return tips;
}

// Forme double : le mode, la seconde pointe (prise parmi les formes), sa taille, son pas, sa diffusion et son nombre
QWidget* BrushSettingsPanel::dualBrushPage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->addWidget(maskMode(QStringLiteral("dualMode"), [](img::BrushSettings& b) -> img::MaskMode& { return b.dualBrush.mode; }, true));
    v->addWidget(check(QStringLiteral("dualFlip"), tr("Symétrie"), [](const img::BrushSettings& b) { return b.dualBrush.flip; },
                       [](img::BrushSettings& b, bool on) { b.dualBrush.flip = on; }));
    v->addWidget(tipGrid(true), 1);
    v->addWidget(slider(QStringLiteral("dualSize"), tr("Taille"), 1, 5000, tr(" px"), [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.dualBrush.size)); },
                        [](img::BrushSettings& b, int x) { b.dualBrush.size = static_cast<float>(x); }));
    v->addWidget(slider(QStringLiteral("dualSpacing"), tr("Pas"), 1, 1000, QStringLiteral(" %"), [](const img::BrushSettings& b) { return percent(b.dualBrush.spacing); },
                        [](img::BrushSettings& b, int x) { b.dualBrush.spacing = static_cast<float>(x) / 100.0f; }));
    v->addWidget(slider(QStringLiteral("dualScatter"), tr("Diffusion"), 0, 1000, QStringLiteral(" %"), [](const img::BrushSettings& b) { return percent(b.dualBrush.scatter); },
                        [](img::BrushSettings& b, int x) { b.dualBrush.scatter = static_cast<float>(x) / 100.0f; }));
    v->addWidget(check(QStringLiteral("dualBothAxes"), tr("Les deux axes"), [](const img::BrushSettings& b) { return b.dualBrush.bothAxes; },
                       [](img::BrushSettings& b, bool on) { b.dualBrush.bothAxes = on; }));
    v->addWidget(slider(QStringLiteral("dualCount"), tr("Nombre"), 1, 16, QString(), [](const img::BrushSettings& b) { return b.dualBrush.count; },
                        [](img::BrushSettings& b, int x) { b.dualBrush.count = x; }));
    return scrolled(w);
}

// Pose du pinceau : inclinaison (±100 % pour ±90°), rotation et pression, que prend une souris ; « Remplacer » les impose
// aussi au stylet
QWidget* BrushSettingsPanel::posePage()
{
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    const auto tilt = [](float degrees) { return static_cast<int>(std::lround(degrees / 0.9f)); };
    v->addWidget(slider(QStringLiteral("poseTiltX"), tr("Inclinaison X"), -100, 100, QStringLiteral(" %"), [tilt](const img::BrushSettings& b) { return tilt(b.pose.tiltX); },
                        [](img::BrushSettings& b, int x) { b.pose.tiltX = static_cast<float>(x) * 0.9f; }));
    v->addWidget(check(QStringLiteral("poseOverrideTiltX"), tr("Remplacer l'inclinaison X"), [](const img::BrushSettings& b) { return b.pose.overrideTiltX; },
                       [](img::BrushSettings& b, bool on) { b.pose.overrideTiltX = on; }));
    v->addWidget(slider(QStringLiteral("poseTiltY"), tr("Inclinaison Y"), -100, 100, QStringLiteral(" %"), [tilt](const img::BrushSettings& b) { return tilt(b.pose.tiltY); },
                        [](img::BrushSettings& b, int x) { b.pose.tiltY = static_cast<float>(x) * 0.9f; }));
    v->addWidget(check(QStringLiteral("poseOverrideTiltY"), tr("Remplacer l'inclinaison Y"), [](const img::BrushSettings& b) { return b.pose.overrideTiltY; },
                       [](img::BrushSettings& b, bool on) { b.pose.overrideTiltY = on; }));
    v->addWidget(slider(QStringLiteral("poseRotation"), tr("Rotation"), 0, 360, QStringLiteral("°"),
                        [](const img::BrushSettings& b) { return static_cast<int>(std::lround(b.pose.rotation)); },
                        [](img::BrushSettings& b, int x) { b.pose.rotation = static_cast<float>(x); }));
    v->addWidget(check(QStringLiteral("poseOverrideRotation"), tr("Remplacer la rotation"), [](const img::BrushSettings& b) { return b.pose.overrideRotation; },
                       [](img::BrushSettings& b, bool on) { b.pose.overrideRotation = on; }));
    v->addWidget(slider(QStringLiteral("posePressure"), tr("Pression"), 1, 100, QStringLiteral(" %"), [](const img::BrushSettings& b) { return percent(b.pose.pressure); },
                        [](img::BrushSettings& b, int x) { b.pose.pressure = static_cast<float>(x) / 100.0f; }));
    v->addWidget(check(QStringLiteral("poseOverridePressure"), tr("Remplacer la pression"), [](const img::BrushSettings& b) { return b.pose.overridePressure; },
                       [](img::BrushSettings& b, bool on) { b.pose.overridePressure = on; }));
    v->addStretch(1);
    return w;
}

// Aperçu : un trait en S, de pression croissante puis décroissante, comme Photoshop ; la taille est ramenée à la
// hauteur de l'aperçu
void BrushSettingsPanel::updatePreview()
{
    if (!preview_) return;
    if (noBrushSettings(tools_->tool)) return preview_->clear(); // pas de trait à montrer
    const int w = std::max(120, preview_->width() - 4), h = 64;
    img::BrushSettings b = tools_->strokeBrush();
    const float k = std::min(1.0f, 36.0f / b.size);
    b.size *= k;
    b.dualBrush.size = std::max(1.0f, b.dualBrush.size * k); // même proportion
    b.buildUp = false;
    b.seed = 1;
    b.opacity = 1;
    b.mode = img::BlendMode::Normal;
    if (tools_->tool == Tool::Pencil) { // ni flux ni bords humides
        b.flow = 1;
        b.transfer.flow = {};
        b.wetEdges = false;
    }
    // Sans stylet, un trait de souris a la pression entière : la taille qui la suit reste égale (PhotoCraft #27465)
    if (!tools_->penSeen && !b.pose.enabled) {
        img::BrushDynamic& size = b.shapeDynamics.size;
        if (b.pressureSize) {
            b.pressureSize = false;
            size.control = img::BrushControl::Off;
        } else if (b.shapeDynamics.enabled && size.control == img::BrushControl::PenPressure) {
            const float full = size.curve.eval(1);
            size.curve = img::ResponseCurve(img::CurvePoints{{0, full}, {1, full}});
        }
    }
    img::Plane plane;
    img::BrushStroke stroke(plane, b, {230, 230, 230, 255}, false, {0, 0, w, h});
    const int n = 60;
    const auto at = [&](int i) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        return std::pair{12 + t * static_cast<float>(w - 24), static_cast<float>(h) / 2 + std::sin(t * 2 * static_cast<float>(M_PI)) * static_cast<float>(h) / 5};
    };
    const auto pressure = [&](int i) { return std::sin(static_cast<float>(i) / static_cast<float>(n) * static_cast<float>(M_PI)); };
    stroke.aimFirst(); // le trait bouge : son premier tampon est déjà tourné
    stroke.begin(at(0).first, at(0).second, pressure(0));
    const std::vector<double> times = b.spacingEnabled ? std::vector<double>() : [&] {
        std::vector<std::array<float, 2>> points;
        for (int i = 0; i <= n; ++i) points.push_back({at(i).first, at(i).second});
        return img::previewTimes(points, b.size);
    }();
    for (int i = 1; i <= n; ++i) {
        img::PenPose pose;
        if (!times.empty()) pose.ms = times[static_cast<size_t>(i)];
        stroke.lineTo(at(i).first, at(i).second, pressure(i), pose);
    }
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

int BrushSettingsPanel::currentPreset() const { return tools_->hasBrush() ? BrushLibrary::instance().indexOf(tools_->brushPreset(), tools_->brushPresetRank(tools_->tool)) : -1; }

void BrushSettingsPanel::updatePreset(std::optional<bool> toolSettings)
{
    BrushLibrary::instance().update(currentPreset(), tools_->activeBrush(), toolSettings);
    refresh();
}

void BrushSettingsPanel::fillMenu(QMenu& menu)
{
    auto* create = menu.addAction(tr("Nouvelle forme prédéfinie…"), this, [this] { NewBrushDialog::ask(*tools_, this); });
    create->setObjectName(QStringLiteral("brushSettingsNew"));
    create->setEnabled(tools_->hasBrushPreset());
    menu.addSeparator();
    menu.addAction(tr("Effacer les commandes de forme"), this, [this] {
        edit([](img::BrushSettings& b) { b = img::clearBrushControls(b); });
        refresh();
    });
    auto* unlock = menu.addAction(tr("Réinitialiser tous les paramètres verrouillés"), this, [this] {
        // Les sections verrouillées reprennent aussi les réglages de la forme prédéfinie choisie (PhotoCraft #27457)
        const int preset = currentPreset();
        edit([&](img::BrushSettings& b) { b = img::resetLockedSections(b, preset >= 0 ? &BrushLibrary::instance().at(preset)->brush : nullptr); });
        refresh();
    });
    unlock->setObjectName(QStringLiteral("brushSettingsResetLocks"));
    unlock->setEnabled(tools_->activeBrush().locks != 0);
    // Les outils dont la Texture est activée prennent celle-ci (PhotoCraft, copy_texture_to_other_tools)
    auto* copy = menu.addAction(tr("Copier la texture dans les autres outils"), this, [this] {
        const img::BrushTexture texture = tools_->activeBrush().texture;
        tools_->eachBrush([&](img::BrushSettings& b) {
            if (b.texture.enabled) b.texture = texture;
        });
        emit changed();
    });
    copy->setObjectName(QStringLiteral("brushSettingsCopyTexture"));
    copy->setEnabled(tools_->activeBrush().texture.enabled);
}

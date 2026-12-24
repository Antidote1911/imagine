#include "newdocdialog.h"
#include "colordialogs.h"
#include "colorpicker.h"

#include "icons.h"
#include "preferences.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabBar>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <vector>

namespace {


struct Preset {
    const char* name;
    int width, height;
    double ppi;
    QSizeF paper = {}; // dimensions nominales en millimètres, avant arrondi en pixels
    bool pixelGrid = false;
};

// Catalogue de PhotoCraft, ui-patterns/new_document/presets.rs. Les formats d'impression restent
// aux dimensions du papier. Les grilles de l'illustration restent à leur taille en pixels.
const std::vector<Preset>& presets(int category)
{
    static const std::vector<Preset> photo{
        {QT_TRANSLATE_NOOP("NewDocument", "Taille par défaut d'Imagine"), 2100, 1500, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Paysage, 3 x 2"), 900, 600, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Paysage, 6 x 4"), 1800, 1200, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Paysage, 7 x 5"), 2100, 1500, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Paysage, 10 x 8"), 3000, 2400, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Portrait, 2 x 3"), 600, 900, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Portrait, 4 x 6"), 1200, 1800, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Portrait, 5 x 7"), 1500, 2100, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Portrait, 8 x 10"), 2400, 3000, 300},
    };
    static const std::vector<Preset> print{
        {QT_TRANSLATE_NOOP("NewDocument", "Lettre"), 2550, 3300, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Légal"), 2550, 4200, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Tabloïd"), 3300, 5100, 300},
        {"A4", 2480, 3508, 300, {210, 297}},
        {"A6", 1240, 1748, 300, {105, 148}},
        {"A5", 1748, 2480, 300, {148, 210}},
        {"A3", 3508, 4961, 300, {297, 420}},
        {"B5", 2079, 2953, 300, {176, 250}},
        {"B4", 2953, 4169, 300, {250, 353}},
        {"B3", 4169, 5906, 300, {353, 500}},
        {"C4", 2705, 3827, 300, {229, 324}},
        {"C5", 1913, 2705, 300, {162, 229}},
        {"C6", 1346, 1913, 300, {114, 162}},
        {"DL", 1299, 2598, 300, {110, 220}},
    };
    static const std::vector<Preset> art{
        {QT_TRANSLATE_NOOP("NewDocument", "Grille de 1 000 pixels"), 1000, 1000, 300, {}, true},
        {QT_TRANSLATE_NOOP("NewDocument", "Grille de 2 000 pixels"), 2000, 2000, 300, {}, true},
        {QT_TRANSLATE_NOOP("NewDocument", "Affiche"), 5400, 7200, 300},
        {QT_TRANSLATE_NOOP("NewDocument", "Carte postale"), 1200, 1800, 300},
        {"1080p", 1920, 1080, 72},
        {"720p", 1280, 720, 72},
    };
    static const std::vector<Preset> web{
        {QT_TRANSLATE_NOOP("NewDocument", "Web le plus courant"), 1366, 768, 72},
        {QT_TRANSLATE_NOOP("NewDocument", "Web minimum"), 1024, 768, 72},
        {QT_TRANSLATE_NOOP("NewDocument", "Web large"), 1920, 1080, 72},
        {QT_TRANSLATE_NOOP("NewDocument", "MacBook Pro 16 pouces"), 3456, 2234, 72},
        {QT_TRANSLATE_NOOP("NewDocument", "iMac 24 pouces"), 4480, 2520, 72},
    };
    static const std::vector<Preset> mobile{
        {"iPhone 16", 1179, 2556, 72},
        {"iPhone 16 Pro Max", 1320, 2868, 72},
        {QT_TRANSLATE_NOOP("NewDocument", "iPad Pro 13 pouces"), 2064, 2752, 72},
        {"Android 1080p", 1080, 1920, 72},
        {"Apple Watch 45 mm", 396, 484, 72},
    };
    static const std::vector<Preset> film{
        {"HDTV 1080p", 1920, 1080, 72},
        {"HDTV 720p", 1280, 720, 72},
        {"UHD 4K", 3840, 2160, 72},
        {"DCI 4K", 4096, 2160, 72},
        {"UHD 8K", 7680, 4320, 72},
    };
    static const std::vector<Preset> none;
    switch (category) {
    case 2: return photo;
    case 3: return print;
    case 4: return art;
    case 5: return web;
    case 6: return mobile;
    case 7: return film;
    default: return none;
    }
}

// Unités par pouce (0 : pixels) ; points et picas suivent Préférences › Unités et règles
double perInch(int unit)
{
    const double k[] = {0, 1, 2.54, 25.4, Preferences::pointsPerInch(), Preferences::pointsPerInch() / 12};
    return k[unit];
}

constexpr int kMaxSaved = 256;
constexpr int kMaxRecent = 20;
constexpr int kMaxName = 255;

struct DocumentPreset {
    QString name;
    int w, h;
    double ppi;
    QVariantMap options = {}; // vide pour un format fourni ou un ancien élément des récents
    QSizeF paper = {};
    bool pixelSized = false;

    int shownUnit(int current) const
    {
        if (!options.isEmpty()) return std::clamp(options.value("unit").toInt(), 0, 5);
        if (pixelSized) return 0;
        return current > 0 ? current : 1;
    }
};

using Library = std::vector<DocumentPreset>;

bool nameTaken(const Library& saved, const QString& name, int except = -1)
{
    for (int i = 0; i < int(saved.size()); ++i)
        if (i != except && !saved[i].name.compare(name, Qt::CaseInsensitive)) return true;
    return false;
}

// Chaque entrée est indépendante. Les anciens récents n'avaient que largeur, hauteur et résolution.
Library readLibrary(const QVariant& data, bool saved)
{
    Library out;
    for (const auto& entry : data.toList()) {
        if (int(out.size()) == (saved ? kMaxSaved : kMaxRecent)) break;
        const auto m = entry.toMap();
        DocumentPreset p{m.value("name").toString().trimmed(), m.value("width").toInt(), m.value("height").toInt(),
                         m.value("resolution").toDouble(), m.value("options").toMap()};
        if (!saved && m.isEmpty()) {
            const auto parts = entry.toString().split(QLatin1Char(' '));
            if (parts.size() != 3) continue;
            p.w = parts[0].toInt();
            p.h = parts[1].toInt();
            p.ppi = parts[2].toDouble();
        }
        if (p.w < 1 || p.h < 1 || p.w > 300000 || p.h > 300000 || !std::isfinite(p.ppi) || p.ppi < 1 || p.ppi > 30000) continue;
        if (saved && (p.name.isEmpty() || p.name.size() > kMaxName || nameTaken(out, p.name))) continue;
        if (!saved) p.name = QStringLiteral("%1 x %2").arg(p.w).arg(p.h);
        p.pixelSized = p.ppi == 72; // anciens récents sans unité
        out.push_back(std::move(p));
    }
    return out;
}

QVariantList writeLibrary(const Library& items)
{
    QVariantList list;
    for (const auto& p : items)
        list.push_back(QVariantMap{{"name", p.name}, {"width", p.w}, {"height", p.h}, {"resolution", p.ppi}, {"options", p.options}});
    return list;
}

// Lorsqu'un format papier fournit des dimensions nominales, les conversions repartent de ces
// dimensions. Un A4 de 2 480 px à 300 ppp reste large de 210 mm, même après plusieurs changements.
QSizeF paperSize(int w, int h, double ppi, QSizeF nominal)
{
    if (nominal.width() > 0 && nominal.height() > 0 &&
        std::abs(nominal.width() * ppi / 25.4 - w) <= 0.500001 && std::abs(nominal.height() * ppi / 25.4 - h) <= 0.500001)
        return nominal;
    return QSizeF(w * 25.4 / ppi, h * 25.4 / ppi);
}

DocumentPreset builtIn(const Preset& p, const NewDocumentDefaults& defaults)
{
    const bool screen = p.ppi == 72;
    const double ppi = screen ? defaults.screenResolution : defaults.printResolution;
    DocumentPreset result{QCoreApplication::translate("NewDocument", p.name), p.width, p.height, ppi};
    result.pixelSized = screen || p.pixelGrid;
    if (!result.pixelSized) {
        result.paper = paperSize(p.width, p.height, p.ppi, p.paper);
        result.w = qRound(std::clamp(result.paper.width() * ppi / 25.4, 1., 300000.));
        result.h = qRound(std::clamp(result.paper.height() * ppi / 25.4, 1., 300000.));
    }
    return result;
}

QString sizeText(const DocumentPreset& item, int current)
{
    const int unit = item.shownUnit(current);
    const auto paper = paperSize(item.w, item.h, item.ppi, item.options.value("paper", item.paper).toSizeF());
    const auto dimension = [unit](int px, double mm) {
        if (!unit) return QString::number(px);
        const double value = std::round(mm / 25.4 * perInch(unit) * 100) / 100;
        return QLocale().toString(value, 'f', value == std::floor(value) ? 0 : 2);
    };
    static const char* const suffix[] = {"px", "in", "cm", "mm", "pt", "pc"};
    return QCoreApplication::translate("NewDocument", "%1 × %2 %3 à %4 ppp")
        .arg(dimension(item.w, paper.width()), dimension(item.h, paper.height()), QLatin1String(suffix[unit]), QLocale().toString(item.ppi, 'g', 6));
}

} // namespace

double pixelsToUnit(double px, int unit, double ppi)
{
    if (unit <= 0 || unit > 5) return px;
    return px / ppi * perInch(unit);
}

int unitToPixels(double value, int unit, double ppi)
{
    if (unit <= 0 || unit > 5) return static_cast<int>(std::lround(value));
    return static_cast<int>(std::lround(value / perInch(unit) * ppi));
}

std::optional<NewDocumentSpec> askNewDocument(QWidget* parent, const QString& name, const QColor& backgroundColor,
                                              std::optional<QSize> clipboard, const NewDocumentDefaults& defaults)
{
    const auto& aspects = defaults.aspects;
    QDialog dlg(parent);
    dlg.setWindowTitle(QCoreApplication::translate("NewDocument", "Nouveau document"));
    dlg.resize(980, 560);
    auto* outer = new QVBoxLayout(&dlg);
    auto* tabs = new QTabBar;
    tabs->setObjectName(QStringLiteral("newDocCategories"));
    tabs->setExpanding(false);
    for (const char* c : {"Récents", "Enregistrés", "Photo", "Impression", "Graphisme et illustration", "Web", "Mobile", "Film et vidéo"})
        tabs->addTab(QCoreApplication::translate("NewDocument", c));
    outer->addWidget(tabs);
    auto* body = new QHBoxLayout;
    outer->addLayout(body, 1);

    auto* list = new QListWidget;
    list->setObjectName(QStringLiteral("newDocPresets"));
    list->setViewMode(QListView::IconMode);
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setIconSize(QSize(64, 64));
    list->setWordWrap(true);
    body->addWidget(list, 1);
    auto* empty = new QLabel(QCoreApplication::translate("NewDocument", "Aucun préréglage enregistré."));
    empty->setAlignment(Qt::AlignCenter);
    empty->hide();
    body->addWidget(empty, 1);

    // Détails du préréglage
    auto* details = new QWidget;
    details->setFixedWidth(330);
    auto* dl = new QVBoxLayout(details);
    dl->setContentsMargins(12, 0, 0, 0);
    auto* title = new QLabel(QCoreApplication::translate("NewDocument", "DÉTAILS DU PRÉRÉGLAGE"));
    title->setStyleSheet(QStringLiteral("font-weight: bold;"));
    dl->addWidget(title);
    auto* nameRow = new QHBoxLayout;
    auto* nameEdit = new QLineEdit(name);
    nameEdit->setObjectName(QStringLiteral("newDocName"));
    nameEdit->setMaxLength(kMaxName);
    auto* savePreset = new QToolButton;
    savePreset->setIcon(icons::get(QStringLiteral("download")));
    savePreset->setToolTip(QCoreApplication::translate("NewDocument", "Enregistrer le préréglage de document"));
    savePreset->setObjectName(QStringLiteral("newDocSave"));
    nameRow->addWidget(nameEdit, 1);
    nameRow->addWidget(savePreset);
    dl->addLayout(nameRow);

    auto* form = new QFormLayout;
    form->setRowWrapPolicy(QFormLayout::WrapAllRows); // le libellé au-dessus du champ, comme dans Photoshop
    auto* width = new QDoubleSpinBox;
    width->setObjectName(QStringLiteral("newDocWidth"));
    auto* height = new QDoubleSpinBox;
    height->setObjectName(QStringLiteral("newDocHeight"));
    auto* unit = new QComboBox;
    unit->setObjectName(QStringLiteral("newDocUnit"));
    for (const char* u : {"Pixels", "Pouces", "Centimètres", "Millimètres", "Points", "Picas"}) unit->addItem(QCoreApplication::translate("NewDocument", u));
    auto* widthRow = new QHBoxLayout;
    widthRow->addWidget(width, 1);
    widthRow->addWidget(unit);
    form->addRow(QCoreApplication::translate("NewDocument", "Largeur"), widthRow);
    form->addRow(QCoreApplication::translate("NewDocument", "Hauteur"), height);
    auto* orientRow = new QHBoxLayout;
    auto* portrait = new QToolButton;
    auto* landscape = new QToolButton;
    portrait->setObjectName(QStringLiteral("newDocPortrait"));
    landscape->setObjectName(QStringLiteral("newDocLandscape"));
    portrait->setToolTip(QCoreApplication::translate("NewDocument", "Portrait"));
    landscape->setToolTip(QCoreApplication::translate("NewDocument", "Paysage"));
    portrait->setIcon(icons::get(QStringLiteral("rectangle-vertical")));
    landscape->setIcon(icons::get(QStringLiteral("rectangle-horizontal")));
    for (QToolButton* b : {portrait, landscape}) b->setCheckable(true);
    auto* artboards = new QCheckBox(QCoreApplication::translate("NewDocument", "Plans de travail"));
    artboards->setObjectName(QStringLiteral("newDocArtboards"));
    bool presetArtboard = false;
    QObject::connect(artboards, &QCheckBox::clicked, &dlg, [&] { presetArtboard = false; });
    orientRow->addWidget(portrait);
    orientRow->addWidget(landscape);
    orientRow->addStretch();
    orientRow->addWidget(artboards);
    form->addRow(QCoreApplication::translate("NewDocument", "Orientation"), orientRow);
    auto* resolution = new QDoubleSpinBox;
    resolution->setObjectName(QStringLiteral("newDocResolution"));
    resolution->setDecimals(2);
    auto* resUnit = new QComboBox;
    resUnit->setObjectName(QStringLiteral("newDocResolutionUnit"));
    resUnit->addItem(QCoreApplication::translate("NewDocument", "Pixels/pouce"));
    resUnit->addItem(QCoreApplication::translate("NewDocument", "Pixels/centimètre"));
    auto* resRow = new QHBoxLayout;
    resRow->addWidget(resolution, 1);
    resRow->addWidget(resUnit);
    form->addRow(QCoreApplication::translate("NewDocument", "Résolution"), resRow);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("newDocMode"));
    auto* depth = new QComboBox;
    depth->setObjectName(QStringLiteral("newDocDepth"));
    constexpr img::ColorMode kModes[] = {img::ColorMode::Bitmap, img::ColorMode::Grayscale, img::ColorMode::Rgb, img::ColorMode::Cmyk, img::ColorMode::Lab};
    for (const char* m : {"Mode Bitmap", "Niveaux de gris", "Couleurs RVB", "Couleurs CMJN", "Couleurs Lab"}) mode->addItem(QCoreApplication::translate("NewDocument", m));
    constexpr img::SampleType kDepths[] = {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32};
    auto* modeRow = new QHBoxLayout;
    modeRow->addWidget(mode, 1);
    modeRow->addWidget(depth);
    form->addRow(QCoreApplication::translate("NewDocument", "Mode colorimétrique"), modeRow);
    auto* content = new QComboBox;
    content->setObjectName(QStringLiteral("newDocBackground"));
    for (const char* c : {"Blanc", "Noir", "Couleur d'arrière-plan", "Transparent", "Personnalisé…"}) content->addItem(QCoreApplication::translate("NewDocument", c));
    auto* swatch = new QToolButton;
    swatch->setFixedSize(24, 24);
    auto* contentRow = new QHBoxLayout;
    contentRow->addWidget(content, 1);
    contentRow->addWidget(swatch);
    form->addRow(QCoreApplication::translate("NewDocument", "Contenu de l'arrière-plan"), contentRow);
    dl->addLayout(form);
    // Options avancées : dépliées par le bouton
    auto* advanced = new QToolButton;
    advanced->setObjectName(QStringLiteral("newDocAdvanced"));
    advanced->setText(QCoreApplication::translate("NewDocument", "Options avancées"));
    advanced->setCheckable(true);
    advanced->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    advanced->setArrowType(Qt::RightArrow);
    auto* advancedBox = new QWidget;
    auto* af = new QFormLayout(advancedBox);
    af->setContentsMargins(0, 0, 0, 0);
    auto* profile = new QComboBox;
    profile->setObjectName(QStringLiteral("newDocProfile"));
    profile->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    auto* aspect = new QComboBox;
    aspect->setObjectName(QStringLiteral("newDocAspect"));
    aspect->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    aspect->addItem(QCoreApplication::translate("NewDocument", "Pixels carrés"), QStringLiteral("square"));
    for (const auto& entry : aspects) aspect->addItem(entry.label, entry.key);
    af->addRow(QCoreApplication::translate("NewDocument", "Profil colorimétrique"), profile);
    af->addRow(QCoreApplication::translate("NewDocument", "Format des pixels"), aspect);
    advancedBox->setVisible(false);
    QObject::connect(advanced, &QToolButton::toggled, &dlg, [advanced, advancedBox](bool on) {
        advanced->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        advancedBox->setVisible(on);
    });
    dl->addWidget(advanced, 0, Qt::AlignLeft);
    dl->addWidget(advancedBox);
    dl->addStretch();
    auto* buttons = new QHBoxLayout;
    auto* create = new QPushButton(QCoreApplication::translate("NewDocument", "Créer"));
    create->setObjectName(QStringLiteral("newDocCreate"));
    create->setDefault(true);
    auto* close = new QPushButton(QCoreApplication::translate("NewDocument", "Fermer"));
    buttons->addStretch();
    buttons->addWidget(create);
    buttons->addWidget(close);
    dl->addLayout(buttons);
    // Le volet d'enregistrement remplace les détails. Entrée y valide le nom sans créer d'image.
    auto* pages = new QStackedWidget;
    pages->addWidget(details);
    auto* naming = new QWidget;
    auto* nl = new QVBoxLayout(naming);
    nl->setContentsMargins(12, 0, 0, 0);
    auto* heading = new QLabel;
    heading->setStyleSheet(QStringLiteral("font-weight: bold;"));
    nl->addWidget(heading);
    auto* presetName = new QLineEdit;
    presetName->setObjectName(QStringLiteral("newDocPresetName"));
    presetName->setMaxLength(kMaxName);
    auto* label = new QLabel(QCoreApplication::translate("NewDocument", "Nom du préréglage"));
    label->setBuddy(presetName);
    nl->addWidget(label);
    nl->addWidget(presetName);
    auto* refusal = new QLabel;
    refusal->setWordWrap(true);
    refusal->setObjectName(QStringLiteral("newDocPresetError"));
    nl->addWidget(refusal);
    auto* confirm = new QPushButton;
    confirm->setObjectName(QStringLiteral("newDocSavePreset"));
    auto* cancel = new QPushButton(QCoreApplication::translate("NewDocument", "Annuler"));
    cancel->setObjectName(QStringLiteral("newDocCancelPreset"));
    auto* saveButtons = new QHBoxLayout;
    saveButtons->addStretch();
    saveButtons->addWidget(confirm);
    saveButtons->addWidget(cancel);
    nl->addLayout(saveButtons);
    nl->addStretch();
    pages->addWidget(naming);
    pages->setFixedWidth(details->width());
    body->addWidget(pages);
    QObject::connect(create, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(close, &QPushButton::clicked, &dlg, &QDialog::reject);

    // État : la taille en pixels et la résolution en pixels par pouce ; les champs les montrent dans leur unité
    QSettings settings;
    artboards->setChecked(settings.value(QStringLiteral("new/artboard")).toBool());
    aspect->setCurrentIndex(std::max(0, aspect->findData(settings.value(QStringLiteral("new/pixelAspect")))));
    int pxW = settings.value(QStringLiteral("new/width"), 1920).toInt(), pxH = settings.value(QStringLiteral("new/height"), 1080).toInt();
    double ppi = settings.value(QStringLiteral("new/resolution"), 72.0).toDouble();
    pxW = std::clamp(pxW, 1, 300000);
    pxH = std::clamp(pxH, 1, 300000);
    if (!std::isfinite(ppi) || ppi < 1 || ppi > 30000) ppi = 72;
    QSizeF paper = paperSize(pxW, pxH, ppi, settings.value(QStringLiteral("new/paper")).toSizeF());
    unit->setCurrentIndex(std::clamp(settings.value(QStringLiteral("new/unit")).toInt(), 0, 5));
    resUnit->setCurrentIndex(std::clamp(settings.value(QStringLiteral("new/resUnit")).toInt(), 0, 1));
    QColor custom = settings.value(QStringLiteral("new/custom"), QColor(Qt::white)).value<QColor>();
    content->setCurrentIndex(std::clamp(settings.value(QStringLiteral("new/content"), 0).toInt(), 0, 4));
    // Le Bitmap n'a que 1 bit et pas de transparence ; chaque mode a ses profils, l'espace de travail en tête
    const QString unmanaged = QStringLiteral("none");
    const auto fitMode = [&](img::SampleType keep, const QString& chosen) {
        const img::ColorMode m = kModes[mode->currentIndex()];
        const bool bitmap = m == img::ColorMode::Bitmap;
        depth->clear();
        if (bitmap) depth->addItem(QCoreApplication::translate("NewDocument", "1 bit"), 0);
        else
            for (const char* d : {"8 bits", "16 bits", "32 bits"}) depth->addItem(QCoreApplication::translate("NewDocument", d), static_cast<int>(kDepths[depth->count()]));
        if (!bitmap) depth->setCurrentIndex(std::max(0, depth->findData(static_cast<int>(keep))));
        if (auto* model = qobject_cast<QStandardItemModel*>(content->model())) model->item(3)->setEnabled(!bitmap);
        if (bitmap && content->currentIndex() == 3) content->setCurrentIndex(0);
        profile->clear();
        const img::IccProfilePtr working = img::workingProfile(m);
        profile->addItem(working ? QCoreApplication::translate("NewDocument", "Espace de travail : %1").arg(QString::fromStdString(working->description()))
                                 : QCoreApplication::translate("NewDocument", "Espace de travail"));
        profile->addItem(QCoreApplication::translate("NewDocument", "Ne pas gérer les couleurs"), unmanaged);
        const img::IccSpace space = img::spaceOf(m);
        colorui::addProfiles(profile, colorui::builtinsOf(space), [space](const colorui::InstalledProfile& p) { return p.space == space; });
        profile->setCurrentIndex(std::max(0, chosen.isEmpty() ? 0 : profile->findData(chosen)));
    };
    mode->setCurrentIndex(std::clamp(settings.value(QStringLiteral("new/mode"), 2).toInt(), 0, 4));
    fitMode(static_cast<img::SampleType>(settings.value(QStringLiteral("new/depth"), 0).toInt()), settings.value(QStringLiteral("new/profile")).toString());
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, [&] {
        // Un profil de l'ancien mode ne va pas au nouveau ; « Ne pas gérer les couleurs » va à tous
        fitMode(static_cast<img::SampleType>(depth->currentData().toInt()), profile->currentData().toString() == unmanaged ? unmanaged : QString());
    });
    if (settings.contains(QStringLiteral("new/white")) && !settings.contains(QStringLiteral("new/content"))) // réglage d'avant
        content->setCurrentIndex(settings.value(QStringLiteral("new/white")).toBool() ? 0 : 3);
    bool updating = false;
    const auto show = [&] {
        updating = true;
        const int u = unit->currentIndex();
        for (QDoubleSpinBox* f : {width, height}) {
            f->setDecimals(u == 0 ? 0 : 2);
            f->setRange(u == 0 ? 1 : 0.01, pixelsToUnit(300000, u, ppi));
        }
        width->setValue(u ? paper.width() / 25.4 * perInch(u) : pxW);
        height->setValue(u ? paper.height() / 25.4 * perInch(u) : pxH);
        resolution->setRange(resUnit->currentIndex() == 0 ? 1 : 0.4, resUnit->currentIndex() == 0 ? 30000 : 11811);
        resolution->setValue(resUnit->currentIndex() == 0 ? ppi : ppi / 2.54);
        portrait->setChecked(pxH > pxW);
        landscape->setChecked(pxW >= pxH);
        const int c = content->currentIndex();
        const QColor shown = c == 0 ? QColor(Qt::white) : c == 1 ? QColor(Qt::black) : c == 2 ? backgroundColor : c == 4 ? custom : QColor();
        swatch->setStyleSheet(shown.isValid() ? QStringLiteral("background: %1; border: 1px solid #888;").arg(shown.name())
                                              : QStringLiteral("background: transparent; border: 1px dashed #888;"));
        updating = false;
    };
    // Les champs physiques arrondis ne doivent pas modifier les pixels quand on les quitte sans saisie.
    QObject::connect(width, &QDoubleSpinBox::editingFinished, &dlg, show);
    QObject::connect(height, &QDoubleSpinBox::editingFinished, &dlg, show);
    QObject::connect(width, &QDoubleSpinBox::valueChanged, &dlg, [&] {
        if (updating) return;
        const int u = unit->currentIndex();
        pxW = std::clamp(unitToPixels(width->value(), u, ppi), 1, 300000);
        paper.setWidth(u ? width->value() / perInch(u) * 25.4 : pxW * 25.4 / ppi);
    });
    QObject::connect(height, &QDoubleSpinBox::valueChanged, &dlg, [&] {
        if (updating) return;
        const int u = unit->currentIndex();
        pxH = std::clamp(unitToPixels(height->value(), u, ppi), 1, 300000);
        paper.setHeight(u ? height->value() / perInch(u) * 25.4 : pxH * 25.4 / ppi);
    });
    QObject::connect(unit, &QComboBox::currentIndexChanged, &dlg, [&] { show(); });
    QObject::connect(resUnit, &QComboBox::currentIndexChanged, &dlg, [&] { show(); });
    QObject::connect(resolution, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (updating) return;
        // Comme dans Photoshop : en pixels, la taille reste ; dans une unité physique, la taille physique reste
        ppi = resUnit->currentIndex() == 0 ? v : v * 2.54;
        if (unit->currentIndex() != 0) {
            pxW = qRound(std::clamp(paper.width() / 25.4 * ppi, 1., 300000.));
            pxH = qRound(std::clamp(paper.height() / 25.4 * ppi, 1., 300000.));
            paper = paperSize(pxW, pxH, ppi, paper);
            show();
        } else paper = paperSize(pxW, pxH, ppi, {});
    });
    const auto orient = [&](bool tall) {
        if ((pxH > pxW) != tall) {
            std::swap(pxW, pxH);
            paper.transpose();
        }
        show();
    };
    QObject::connect(portrait, &QToolButton::clicked, &dlg, [&] { orient(true); });
    QObject::connect(landscape, &QToolButton::clicked, &dlg, [&] { orient(false); });
    QObject::connect(content, &QComboBox::currentIndexChanged, &dlg, [&] { show(); });
    QObject::connect(content, &QComboBox::activated, &dlg, [&](int i) {
        if (i != 4) return; // Personnalisé… : le sélecteur de couleur
        const QColor c = ColorPickerDialog::getColor(custom, &dlg, QCoreApplication::translate("NewDocument", "Couleur de l'arrière-plan"));
        if (c.isValid()) custom = c;
        show();
    });
    QObject::connect(swatch, &QToolButton::clicked, &dlg, [&] {
        const QColor c = ColorPickerDialog::getColor(custom, &dlg, QCoreApplication::translate("NewDocument", "Couleur de l'arrière-plan"));
        if (!c.isValid()) return;
        custom = c;
        content->setCurrentIndex(4);
        show();
    });

    Library saved = readLibrary(settings.value(QStringLiteral("new/presets")), true);
    Library recents = readLibrary(settings.value(QStringLiteral("new/recents")), false);
    const auto snapshot = [&](const QString& title) {
        return DocumentPreset{title, pxW, pxH, ppi,
                              {{"unit", unit->currentIndex()}, {"paper", paper}, {"resUnit", resUnit->currentIndex()}, {"mode", mode->currentIndex()},
                               {"depth", depth->currentData()}, {"profile", profile->currentData().toString()},
                               {"content", content->currentIndex()}, {"custom", custom}}};
    };
    const auto apply = [&](const DocumentPreset& it) {
        pxW = it.w;
        pxH = it.h;
        ppi = it.ppi;
        const auto& o = it.options;
        paper = paperSize(pxW, pxH, ppi, o.value("paper", it.paper).toSizeF());
        unit->setCurrentIndex(it.shownUnit(unit->currentIndex()));
        if (!o.isEmpty()) {
            // Le dernier document garde ces deux options. Les jeux et les récents de PhotoCraft les omettent.
            presetArtboard = false;
            artboards->setChecked(false);
            aspect->setCurrentIndex(0);
            const QSignalBlocker b(mode);
            resUnit->setCurrentIndex(std::clamp(o.value("resUnit").toInt(), 0, 1));
            content->setCurrentIndex(std::clamp(o.value("content").toInt(), 0, 4));
            const auto color = o.value("custom").value<QColor>();
            if (color.isValid()) custom = color;
            mode->setCurrentIndex(std::clamp(o.value("mode", 2).toInt(), 0, 4));
            fitMode(static_cast<img::SampleType>(o.value("depth").toInt()), o.value("profile").toString());
        } else {
            const int tab = tabs->currentIndex();
            if ((tab == 5 || tab == 6) && !artboards->isChecked()) {
                artboards->setChecked(true);
                presetArtboard = true;
            } else if (tab >= 2 && tab != 5 && tab != 6 && presetArtboard) {
                artboards->setChecked(false);
                presetArtboard = false;
            }
        }
        show();
    };

    Library items;
    const auto updateEmpty = [&] {
        const bool none = tabs->currentIndex() == 1 && saved.empty();
        empty->setVisible(none);
        list->setVisible(!none);
        create->setEnabled(!none);
    };
    const auto remove = [&](int row) {
        if (tabs->currentIndex() != 1 || row < 0 || row >= int(saved.size())) return;
        saved.erase(saved.begin() + row);
        items.erase(items.begin() + row);
        settings.setValue(QStringLiteral("new/presets"), writeLibrary(saved));
        const QSignalBlocker block(list);
        delete list->takeItem(row);
        list->setCurrentRow(-1);
        updateEmpty();
    };
    const auto itemText = [&](const DocumentPreset& it) { return it.name + QLatin1Char('\n') + sizeText(it, unit->currentIndex()); };
    const auto fill = [&](int category) {
        const QSignalBlocker block(list);
        list->clear();
        items.clear();
        const bool rows = category == 1;
        list->setViewMode(rows ? QListView::ListMode : QListView::IconMode);
        list->setMovement(QListView::Static);
        list->setGridSize(rows ? QSize() : QSize(198, 142));
        list->setWordWrap(!rows);
        if (category == 0) {
            if (clipboard) items.push_back({QCoreApplication::translate("NewDocument", "Presse-papiers"), clipboard->width(),
                                            clipboard->height(), defaults.screenResolution, {}, {}, true});
            items.insert(items.end(), recents.begin(), recents.end());
            for (const auto* p : {&presets(2).front(), &presets(7).front()}) {
                auto card = builtIn(*p, defaults);
                const bool present = std::ranges::any_of(recents, [&](const DocumentPreset& r) {
                    return r.w == card.w && r.h == card.h && r.ppi == card.ppi;
                });
                if (!present) items.push_back(std::move(card));
            }
        } else if (rows) items = saved;
        else
            for (const Preset& p : presets(category)) items.push_back(builtIn(p, defaults));
        updateEmpty();
        for (const auto& it : items) {
            const QString text = itemText(it);
            if (rows) {
                auto* item = new QListWidgetItem(text, list);
                item->setToolTip(text);
                item->setSizeHint(QSize(0, 2 * list->fontMetrics().height() + 16));
                auto* row = new QWidget;
                auto* layout = new QHBoxLayout(row);
                layout->setContentsMargins(0, 0, 8, 0);
                layout->addStretch();
                auto* trash = new QToolButton;
                trash->setIcon(icons::get(QStringLiteral("trash-2")));
                trash->setObjectName(QStringLiteral("newDocDeletePreset"));
                trash->setToolTip(QCoreApplication::translate("NewDocument", "Supprimer le préréglage"));
                layout->addWidget(trash);
                QObject::connect(trash, &QToolButton::clicked, &dlg, [&, item] { remove(list->row(item)); });
                list->setItemWidget(item, row);
                continue;
            }
            QPixmap pm(64, 64);
            pm.fill(Qt::transparent);
            {
                QPainter p(&pm);
                const double s = 56.0 / std::max(it.w, it.h);
                const QRectF r((64 - it.w * s) / 2, (64 - it.h * s) / 2, it.w * s, it.h * s);
                p.setPen(QColor(0x9c, 0x9c, 0x9c));
                p.setBrush(QColor(0x3a, 0x3a, 0x3a));
                p.drawRect(r);
            }
            auto* li = new QListWidgetItem(QIcon(pm), text);
            li->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
            list->addItem(li);
        }
    };
    QObject::connect(tabs, &QTabBar::currentChanged, &dlg, fill);
    QObject::connect(unit, &QComboBox::currentIndexChanged, &dlg, [&] {
        const QSignalBlocker block(list);
        for (int i = 0; i < list->count(); ++i)
            if (items[i].options.isEmpty()) list->item(i)->setText(itemText(items[i]));
    });
    QObject::connect(list, &QListWidget::currentRowChanged, &dlg, [&](int row) {
        if (row >= 0 && row < int(items.size())) apply(items[row]);
    });
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dlg, &QDialog::accept);
    fill(0);
    if (clipboard) list->setCurrentRow(0);
    show();

    int editing = -1;
    const auto beginName = [&](int index) {
        editing = index;
        QString proposed;
        if (index >= 0) proposed = saved[index].name;
        else {
            int n = 0;
            do {
                proposed = QCoreApplication::translate("NewDocument", "Enregistré %1").arg(++n);
            } while (nameTaken(saved, proposed));
        }
        heading->setText(index < 0 ? savePreset->toolTip() : QCoreApplication::translate("NewDocument", "Renommer le préréglage"));
        confirm->setText(index < 0 ? QCoreApplication::translate("NewDocument", "Enregistrer le préréglage")
                                   : QCoreApplication::translate("NewDocument", "Renommer"));
        presetName->setText(proposed);
        refusal->clear();
        list->setEnabled(false);
        tabs->setEnabled(false);
        pages->setCurrentWidget(naming);
        confirm->setDefault(true);
        presetName->setFocus();
        presetName->selectAll();
    };
    const auto endName = [&] {
        list->setEnabled(true);
        tabs->setEnabled(true);
        pages->setCurrentWidget(details);
        create->setDefault(true);
        savePreset->setFocus();
    };
    QObject::connect(savePreset, &QToolButton::clicked, &dlg, [&] { beginName(-1); });
    QObject::connect(cancel, &QPushButton::clicked, &dlg, endName);
    QObject::connect(new QShortcut(Qt::Key_Escape, naming), &QShortcut::activated, &dlg, endName);
    QObject::connect(presetName, &QLineEdit::textChanged, refusal, &QLabel::clear);
    QObject::connect(confirm, &QPushButton::clicked, &dlg, [&] {
        const QString key = presetName->text().trimmed();
        if (key.isEmpty()) refusal->setText(QCoreApplication::translate("NewDocument", "Saisissez un nom."));
        else if (nameTaken(saved, key, editing)) refusal->setText(QCoreApplication::translate("NewDocument", "Ce nom est déjà utilisé."));
        else if (editing < 0 && saved.size() >= kMaxSaved)
            refusal->setText(QCoreApplication::translate("NewDocument", "Vous pouvez enregistrer jusqu'à %1 préréglages.").arg(kMaxSaved));
        else {
            if (editing < 0) saved.push_back(snapshot(key));
            else saved[editing].name = key;
            settings.setValue(QStringLiteral("new/presets"), writeLibrary(saved));
            endName();
            if (tabs->currentIndex() == 1) fill(1);
            else tabs->setCurrentIndex(1);
            const QSignalBlocker block(list);
            list->setCurrentRow(editing < 0 ? int(saved.size()) - 1 : editing);
            list->setFocus();
            return;
        }
        presetName->setFocus();
        presetName->selectAll();
    });
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(list, &QListWidget::customContextMenuRequested, &dlg, [&](QPoint pos) {
        auto* item = list->itemAt(pos);
        if (tabs->currentIndex() != 1 || !item) return;
        const int row = list->row(item);
        QMenu menu(&dlg);
        auto* rename = menu.addAction(QCoreApplication::translate("NewDocument", "Renommer le préréglage"));
        auto* del = menu.addAction(QCoreApplication::translate("NewDocument", "Supprimer le préréglage"));
        const auto* chosen = menu.exec(list->viewport()->mapToGlobal(pos));
        if (chosen == rename) beginName(row);
        else if (chosen == del) remove(row);
    });
    for (const auto key : {Qt::Key_Delete, Qt::Key_F2}) {
        auto* shortcut = new QShortcut(key, list);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        QObject::connect(shortcut, &QShortcut::activated, &dlg, [&, key] {
            if (tabs->currentIndex() != 1 || list->currentRow() < 0) return;
            if (key == Qt::Key_Delete) remove(list->currentRow());
            else beginName(list->currentRow());
        });
    }

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const auto last = snapshot({});
    settings.setValue(QStringLiteral("new/artboard"), artboards->isChecked());
    settings.setValue(QStringLiteral("new/pixelAspect"), aspect->currentData());
    settings.setValue(QStringLiteral("new/width"), pxW);
    settings.setValue(QStringLiteral("new/height"), pxH);
    settings.setValue(QStringLiteral("new/resolution"), ppi);
    for (auto it = last.options.cbegin(); it != last.options.cend(); ++it)
        settings.setValue(QStringLiteral("new/") + it.key(), it.value());
    recents.insert(recents.begin(), last);
    if (recents.size() > kMaxRecent) recents.resize(kMaxRecent);
    settings.setValue(QStringLiteral("new/recents"), writeLibrary(recents));
    NewDocumentSpec spec;
    spec.mode = kModes[mode->currentIndex()];
    spec.depth = static_cast<img::SampleType>(depth->currentData().toInt());
    if (profile->currentData().toString() != unmanaged) spec.profile = profile->currentData().toString();
    spec.name = nameEdit->text().trimmed().isEmpty() ? name : nameEdit->text().trimmed();
    spec.width = pxW;
    spec.height = pxH;
    spec.resolution = ppi;
    spec.artboard = artboards->isChecked();
    if (aspect->currentIndex() > 0) {
        const auto& choice = aspects[aspect->currentIndex() - 1];
        spec.pixelAspect = choice.ratio;
        if (choice.key.startsWith(QLatin1String("custom:"))) spec.pixelAspectName = choice.label;
    }
    switch (content->currentIndex()) {
    case 0: spec.background = QColor(Qt::white); break;
    case 1: spec.background = QColor(Qt::black); break;
    case 2: spec.background = backgroundColor; break;
    case 4: spec.background = custom; break;
    default: break;
    }
    return spec;
}

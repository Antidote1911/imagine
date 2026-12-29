#include "newdocdialog.h"
#include "colordialogs.h"
#include "colorpicker.h"

#include "icons.h"
#include "preferences.h"
#include "presetguard.h"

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
#include <QScopedValueRollback>
#include <QSettings>
#include <QShortcut>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QTabBar>
#include <QToolButton>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>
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
    int resUnit = -1; // formats fournis : 0 pixels/pouce, 1 pixels/centimètre, selon Préférences › Unités et règles
    bool catalog = false; // format fourni, qui suit l'orientation choisie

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
Library readLibrary(const QVariant& data, bool saved, bool* lost = nullptr)
{
    Library out;
    const auto skip = [lost] {
        if (lost) *lost = true;
    };
    for (const auto& entry : data.toList()) {
        if (int(out.size()) == (saved ? kMaxSaved : kMaxRecent)) {
            skip();
            break;
        }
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
        if (p.w < 1 || p.h < 1 || p.w > 300000 || p.h > 300000 || !std::isfinite(p.ppi) || p.ppi < 1 || p.ppi > 30000) {
            skip();
            continue;
        }
        if (saved && (p.name.isEmpty() || p.name.size() > kMaxName || nameTaken(out, p.name))) {
            skip();
            continue;
        }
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
    result.resUnit = screen ? defaults.screenPerCm : defaults.printPerCm;
    result.catalog = true;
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
    const bool perCm = item.resUnit == 1;
    return (perCm ? QCoreApplication::translate("NewDocument", "%1 × %2 %3 à %4 pixels/cm") : QCoreApplication::translate("NewDocument", "%1 × %2 %3 à %4 ppp"))
        .arg(dimension(item.w, paper.width()), dimension(item.h, paper.height()), QLatin1String(suffix[unit]),
             QLocale().toString(perCm ? item.ppi / 2.54 : item.ppi, 'g', 6));
}

constexpr char kUnmanaged[] = "none";
constexpr img::ColorMode kModes[] = {img::ColorMode::Bitmap, img::ColorMode::Grayscale, img::ColorMode::Rgb, img::ColorMode::Cmyk, img::ColorMode::Lab};
constexpr img::SampleType kDepths[] = {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32};

void fillModes(QComboBox* mode)
{
    for (const char* m : {"Mode Bitmap", "Niveaux de gris", "Couleurs RVB", "Couleurs CMJN", "Couleurs Lab"}) mode->addItem(QCoreApplication::translate("NewDocument", m));
}

void fillContents(QComboBox* content)
{
    for (const char* c : {"Blanc", "Noir", "Couleur d'arrière-plan", "Transparent", "Personnalisé…"}) content->addItem(QCoreApplication::translate("NewDocument", c));
}

// Le Bitmap n'a que 1 bit et pas de transparence ; chaque mode a ses profils, l'espace de travail en tête
void fitModeLists(QComboBox* mode, QComboBox* depth, QComboBox* content, QComboBox* profile, img::SampleType keep, const QString& chosen)
{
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
    profile->addItem(QCoreApplication::translate("NewDocument", "Ne pas gérer les couleurs"), QLatin1String(kUnmanaged));
    const img::IccSpace space = img::spaceOf(m);
    colorui::addProfiles(profile, colorui::builtinsOf(space), [space](const colorui::InstalledProfile& p) { return p.space == space; });
    profile->setCurrentIndex(std::max(0, chosen.isEmpty() ? 0 : profile->findData(chosen)));
}

// Ce que répond l'une ou l'autre boîte : le document, ses plans de travail et le rang de son format de pixels (0 : carrés)
struct Answer {
    DocumentPreset page;
    bool artboard;
    int aspect;
};

// Le dernier document créé, que les deux boîtes reprennent, et la liste des récents
void remember(const Answer& a, const NewDocumentDefaults& defaults)
{
    QSettings settings;
    settings.setValue(QStringLiteral("new/artboard"), a.artboard);
    settings.setValue(QStringLiteral("new/pixelAspect"), a.aspect > 0 ? defaults.aspects[static_cast<size_t>(a.aspect - 1)].key : QStringLiteral("square"));
    settings.setValue(QStringLiteral("new/width"), a.page.w);
    settings.setValue(QStringLiteral("new/height"), a.page.h);
    settings.setValue(QStringLiteral("new/resolution"), a.page.ppi);
    for (auto it = a.page.options.cbegin(); it != a.page.options.cend(); ++it) settings.setValue(QStringLiteral("new/") + it.key(), it.value());
    Library recents = readLibrary(settings.value(QStringLiteral("new/recents")), false);
    recents.insert(recents.begin(), a.page);
    if (recents.size() > kMaxRecent) recents.resize(kMaxRecent);
    settings.setValue(QStringLiteral("new/recents"), writeLibrary(recents));
}

NewDocumentSpec specOf(const Answer& a, const QString& untitled, const QString& typed, const QColor& backgroundColor, const NewDocumentDefaults& defaults)
{
    const QVariantMap& o = a.page.options;
    NewDocumentSpec spec;
    spec.mode = kModes[o.value("mode").toInt()];
    spec.depth = static_cast<img::SampleType>(o.value("depth").toInt());
    if (const QString profile = o.value("profile").toString(); profile != QLatin1String(kUnmanaged)) spec.profile = profile;
    spec.name = typed.trimmed().isEmpty() ? untitled : typed.trimmed();
    spec.width = a.page.w;
    spec.height = a.page.h;
    spec.resolution = a.page.ppi;
    spec.artboard = a.artboard;
    if (a.aspect > 0) {
        const auto& choice = defaults.aspects[static_cast<size_t>(a.aspect - 1)];
        spec.pixelAspect = choice.ratio;
        spec.pixelAspectName = choice.name;
    }
    switch (o.value("content").toInt()) {
    case 0: spec.background = QColor(Qt::white); break;
    case 1: spec.background = QColor(Qt::black); break;
    case 2: spec.background = backgroundColor; break;
    case 4: spec.background = o.value("custom").value<QColor>(); break;
    default: break;
    }
    return spec;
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

// --- L'ancienne boîte Nouveau (PhotoCraft, legacy_new_dialog.rs) ---

namespace {

enum class DocType { Clipboard, Default, UsPaper, InternationalPaper, Photo, Web, Mobile, Film, Icons, Art, Artboard, Custom };

bool makesArtboard(DocType t) { return t == DocType::Web || t == DocType::Mobile || t == DocType::Icons || t == DocType::Artboard; }

// Les tailles de chaque type, un séparateur entre deux groupes ; une seule liste vide pour les types sans taille
std::vector<Library> sizesOf(DocType type, const NewDocumentDefaults& defaults)
{
    const auto part = [&](int category, size_t from, size_t to) {
        const auto& all = presets(category);
        Library out;
        for (size_t i = from; i < std::min(to, all.size()); ++i) out.push_back(builtIn(all[i], defaults));
        return out;
    };
    constexpr size_t end = 1000;
    switch (type) {
    case DocType::UsPaper: return {part(3, 0, 3)};
    case DocType::InternationalPaper: return {part(3, 3, 7), part(3, 7, 10), part(3, 10, end)};
    case DocType::Photo: return {part(2, 1, 5), part(2, 5, end)}; // le premier est la taille par défaut
    case DocType::Web: return {part(5, 0, end)};
    case DocType::Mobile: return {part(6, 0, end)};
    case DocType::Film: return {part(7, 0, end)};
    case DocType::Art: return {part(4, 0, end)};
    case DocType::Icons: {
        Library icons;
        for (const int side : {152, 120, 80, 58, 1024, 512, 256, 128, 48, 32, 16, 144, 114, 100})
            icons.push_back({QCoreApplication::translate("NewDocument", "Icône de %1 pixels").arg(side), side, side, defaults.screenResolution, {}, {}, true, defaults.screenPerCm});
        return {std::move(icons)};
    }
    case DocType::Artboard: return {part(6, 0, end), part(5, 0, end), sizesOf(DocType::Icons, defaults).front()};
    default: return {};
    }
}

std::optional<NewDocumentSpec> askClassic(QWidget* parent, const QString& name, const QColor& backgroundColor, std::optional<QSize> clipboard,
                                          const NewDocumentDefaults& defaults)
{
    const auto text = [](const char* s) { return QCoreApplication::translate("NewDocument", s); };
    QDialog dlg(parent);
    dlg.setObjectName(QStringLiteral("legacyNewDialog"));
    dlg.setWindowTitle(text("Nouveau"));
    auto* outer = new QHBoxLayout(&dlg);
    auto* form = new QFormLayout;
    outer->addLayout(form, 1);
    const auto combo = [](const char* id) {
        auto* c = new QComboBox;
        c->setObjectName(QLatin1String(id));
        c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        c->setMinimumContentsLength(14);
        return c;
    };
    auto* nameEdit = new QLineEdit(name);
    nameEdit->setObjectName(QStringLiteral("legacyNewName"));
    nameEdit->setMaxLength(kMaxName);
    form->addRow(text("Nom :"), nameEdit);
    auto* type = combo("legacyNewType");
    const std::pair<DocType, const char*> types[] = {
        {DocType::Clipboard, "Presse-papiers"}, {DocType::Default, "Taille par défaut d'Imagine"}, {DocType::UsPaper, "Papier É.-U."},
        {DocType::InternationalPaper, "Papier international"}, {DocType::Photo, "Photo"}, {DocType::Web, "Web"},
        {DocType::Mobile, "Conception d'app mobile"}, {DocType::Film, "Film et vidéo"}, {DocType::Icons, "Iconographie"},
        {DocType::Art, "Graphisme et illustration"}, {DocType::Artboard, "Plan de travail"}, {DocType::Custom, "Personnalisé"}};
    for (const auto& [t, label] : types) {
        if (t == DocType::UsPaper || t == DocType::Web || t == DocType::Artboard || t == DocType::Custom) type->insertSeparator(type->count());
        type->addItem(text(label), static_cast<int>(t));
    }
    if (!clipboard)
        if (auto* model = qobject_cast<QStandardItemModel*>(type->model())) {
            model->item(0)->setEnabled(false);
            model->item(0)->setToolTip(text("Le presse-papiers ne contient pas d'image"));
        }
    form->addRow(text("Type de document :"), type);
    auto* size = combo("legacyNewSize");
    auto* sizeLabel = new QLabel;
    form->addRow(sizeLabel, size);
    const auto numberRow = [&](const char* label, const char* id, const char* unitId, std::initializer_list<const char*> units) {
        auto* number = new QDoubleSpinBox;
        number->setObjectName(QLatin1String(id));
        auto* unit = combo(unitId);
        for (const char* u : units) unit->addItem(text(u));
        auto* row = new QHBoxLayout;
        row->addWidget(number, 1);
        row->addWidget(unit);
        form->addRow(text(label), row);
        return std::pair{number, unit};
    };
    const std::initializer_list<const char*> lengths{"Pixels", "Pouces", "Centimètres", "Millimètres", "Points", "Picas"};
    const auto [width, widthUnit] = numberRow("Largeur :", "legacyNewWidth", "legacyNewWidthUnit", lengths);
    const auto [height, heightUnit] = numberRow("Hauteur :", "legacyNewHeight", "legacyNewHeightUnit", lengths);
    const auto [resolution, resUnit] = numberRow("Résolution :", "legacyNewResolution", "legacyNewResolutionUnit", {"Pixels/pouce", "Pixels/centimètre"});
    resolution->setDecimals(2);
    auto* mode = combo("legacyNewMode");
    fillModes(mode);
    auto* depth = combo("legacyNewDepth");
    depth->setMinimumContentsLength(6);
    auto* modeRow = new QHBoxLayout;
    modeRow->addWidget(mode, 1);
    modeRow->addWidget(depth);
    form->addRow(text("Mode colorimétrique :"), modeRow);
    auto* content = combo("legacyNewBackground");
    fillContents(content);
    auto* swatch = new QToolButton;
    swatch->setFixedSize(24, 24);
    // La pastille montre la couleur du sélecteur ouvert (PhotoCraft #9886)
    const auto trial = [swatch](const QColor& start) {
        return [swatch, start, sheet = swatch->styleSheet()](const QColor& c) {
            swatch->setStyleSheet(c == start ? sheet : QStringLiteral("background: %1; border: 1px solid #888;").arg(c.name()));
        };
    };
    auto* contentRow = new QHBoxLayout;
    contentRow->addWidget(content, 1);
    contentRow->addWidget(swatch);
    form->addRow(text("Contenu de l'arrière-plan :"), contentRow);
    auto* advanced = new QLabel(text("Options avancées"));
    advanced->setStyleSheet(QStringLiteral("font-weight: bold;"));
    form->addRow(advanced);
    auto* profile = combo("legacyNewProfile");
    form->addRow(text("Profil colorimétrique :"), profile);
    auto* aspect = combo("legacyNewAspect");
    aspect->addItem(text("Pixels carrés"), QStringLiteral("square"));
    for (const auto& entry : defaults.aspects) aspect->addItem(entry.label, entry.key);
    form->addRow(text("Format des pixels :"), aspect);

    auto* side = new QVBoxLayout;
    outer->addLayout(side);
    auto* ok = new QPushButton(text("OK"));
    ok->setObjectName(QStringLiteral("legacyNewOk"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(text("Annuler"));
    auto* save = new QPushButton(text("Enregistrer le préréglage…"));
    auto* remove = new QPushButton(text("Supprimer le préréglage…"));
    for (QPushButton* b : {save, remove}) {
        b->setEnabled(false);
        b->setToolTip(text("Les préréglages s'enregistrent et se suppriment dans la fenêtre Nouveau document."));
    }
    for (QPushButton* b : {ok, cancel, save, remove}) side->addWidget(b);
    side->addStretch();
    side->addWidget(new QLabel(text("Taille de l'image :")));
    auto* bytes = new QLabel;
    bytes->setObjectName(QStringLiteral("legacyNewBytes"));
    side->addWidget(bytes);
    QObject::connect(ok, &QPushButton::clicked, &dlg, &QDialog::accept);
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);

    // État : la taille en pixels, la résolution en pixels par pouce, et les longueurs en millimètres, qu'un côté montré dans
    // une unité physique garde quand la résolution change
    int pxW = 1, pxH = 1;
    double ppi = 72;
    QSizeF paper;
    QColor custom(Qt::white);
    std::vector<Library> sizes;
    bool updating = false;
    const auto show = [&] {
        const QScopedValueRollback busy(updating, true);
        for (const auto& [field, unit, px, mm] : {std::tuple{width, widthUnit, pxW, paper.width()}, std::tuple{height, heightUnit, pxH, paper.height()}}) {
            const int u = unit->currentIndex();
            field->setDecimals(u == 0 ? 0 : 2);
            field->setRange(u == 0 ? 1 : 0.01, pixelsToUnit(300000, u, ppi));
            field->setValue(u ? mm / 25.4 * perInch(u) : px);
        }
        const bool cm = resUnit->currentIndex() == 1;
        resolution->setRange(cm ? 0.4 : 1, cm ? 11811 : 30000);
        resolution->setValue(cm ? ppi / 2.54 : ppi);
        const int c = content->currentIndex();
        const QColor shown = c == 0 ? QColor(Qt::white) : c == 1 ? QColor(Qt::black) : c == 2 ? backgroundColor : c == 4 ? custom : QColor();
        swatch->setStyleSheet(shown.isValid() ? QStringLiteral("background: %1; border: 1px solid #888;").arg(shown.name())
                                              : QStringLiteral("background: transparent; border: 1px dashed #888;"));
        const img::ColorMode m = kModes[mode->currentIndex()];
        const int channels = m == img::ColorMode::Cmyk ? 4 : m == img::ColorMode::Rgb || m == img::ColorMode::Lab ? 3 : 1;
        const int bits = m == img::ColorMode::Bitmap ? 1 : img::sampleBytes(static_cast<img::SampleType>(depth->currentData().toInt())) * 8;
        bytes->setText(QLocale().formattedDataSize((qint64(pxW) * channels * bits + 7) / 8 * pxH, 1, QLocale::DataSizeTraditionalFormat));
    };
    const auto kind = [&] { return static_cast<DocType>(type->currentData().toInt()); };
    const auto fitKind = [&] { // le type choisi décide de la liste des tailles et du format des pixels
        const QSignalBlocker block(size);
        size->clear();
        sizes = sizesOf(kind(), defaults);
        for (size_t g = 0; g < sizes.size(); ++g) {
            if (g) size->insertSeparator(size->count());
            for (size_t i = 0; i < sizes[g].size(); ++i) size->addItem(sizes[g][i].name, QPoint(static_cast<int>(g), static_cast<int>(i)));
        }
        size->setCurrentIndex(-1);
        size->setEnabled(!sizes.empty());
        const bool board = makesArtboard(kind());
        sizeLabel->setText(board ? text("Taille du plan de travail :") : text("Taille :"));
        if (board) aspect->setCurrentIndex(0);
        form->setRowVisible(aspect, !board);
    };
    const auto pickKind = [&](DocType t) {
        const QSignalBlocker block(type);
        type->setCurrentIndex(type->findData(static_cast<int>(t)));
        fitKind();
    };
    // Une valeur changée ne correspond plus au type choisi ; un plan de travail en reste un, et le type le dit
    const auto changed = [&] {
        if (updating) return;
        if (size->currentIndex() < 0 && (kind() == DocType::Custom || kind() == DocType::Artboard)) return;
        pickKind(makesArtboard(kind()) ? DocType::Artboard : DocType::Custom);
    };
    const auto takePage = [&](const DocumentPreset& p, int unit) {
        const QScopedValueRollback busy(updating, true);
        pxW = p.w;
        pxH = p.h;
        ppi = p.ppi;
        paper = paperSize(pxW, pxH, ppi, p.options.value("paper", p.paper).toSizeF());
        widthUnit->setCurrentIndex(unit);
        heightUnit->setCurrentIndex(unit);
        resUnit->setCurrentIndex(std::max(0, p.resUnit));
    };
    const auto pickSize = [&](int row) {
        if (row < 0) return;
        const QPoint at = size->itemData(row).toPoint();
        const DocumentPreset& p = sizes[static_cast<size_t>(at.x())][static_cast<size_t>(at.y())];
        takePage(p, p.shownUnit(widthUnit->currentIndex()));
        show();
    };
    const auto applyKind = [&] {
        fitKind();
        const QScopedValueRollback busy(updating, true);
        switch (kind()) {
        case DocType::Clipboard:
            if (clipboard) takePage({{}, clipboard->width(), clipboard->height(), defaults.screenResolution, {}, {}, true, defaults.screenPerCm}, 0);
            break;
        case DocType::Default: {
            // Tout un document, pas seulement une page : 16 × 12 cm, ou 7 × 5 pouces avec des règles en pouces (PhotoCraft #26008)
            const QSizeF mm = defaults.inches ? QSizeF(177.8, 127) : QSizeF(160, 120);
            const auto side = [&](double v) { return std::clamp(qRound(v / 25.4 * defaults.printResolution), 1, 300000); };
            takePage({{}, side(mm.width()), side(mm.height()), defaults.printResolution, {}, mm, false, defaults.inches ? int(defaults.printPerCm) : 1}, defaults.inches ? 1 : 2);
            mode->setCurrentIndex(2);
            content->setCurrentIndex(0);
            fitModeLists(mode, depth, content, profile, img::SampleType::U8, {});
            aspect->setCurrentIndex(0);
            break;
        }
        case DocType::Custom: break;
        default:
            size->setCurrentIndex(0);
            pickSize(0);
        }
        show();
    };

    // Le dernier document créé, sinon la taille par défaut ; une image du presse-papiers donne sa taille, sur du blanc
    fitModeLists(mode, depth, content, profile, img::SampleType::U8, {});
    const QSettings settings;
    const int lastW = settings.value(QStringLiteral("new/width")).toInt(), lastH = settings.value(QStringLiteral("new/height")).toInt();
    const double lastPpi = settings.value(QStringLiteral("new/resolution")).toDouble();
    if (lastW >= 1 && lastH >= 1 && lastW <= 300000 && lastH <= 300000 && std::isfinite(lastPpi) && lastPpi >= 1 && lastPpi <= 30000) {
        const auto option = [&](const char* key) { return settings.value(QStringLiteral("new/") + QLatin1String(key)); };
        pickKind(option("artboard").toBool() ? DocType::Artboard : DocType::Custom);
        takePage({{}, lastW, lastH, lastPpi, {}, option("paper").toSizeF(), false, std::clamp(option("resUnit").toInt(), 0, 1)}, std::clamp(option("unit").toInt(), 0, 5));
        if (const auto color = option("custom").value<QColor>(); color.isValid()) custom = color;
        content->setCurrentIndex(std::clamp(option("content").toInt(), 0, 4));
        mode->setCurrentIndex(std::clamp(settings.value(QStringLiteral("new/mode"), 2).toInt(), 0, 4));
        fitModeLists(mode, depth, content, profile, static_cast<img::SampleType>(option("depth").toInt()), option("profile").toString());
        if (!makesArtboard(kind())) aspect->setCurrentIndex(std::max(0, aspect->findData(option("pixelAspect"))));
    } else {
        pickKind(DocType::Default);
        applyKind();
    }
    if (clipboard) {
        pickKind(DocType::Clipboard);
        applyKind();
        content->setCurrentIndex(0);
    }
    show();

    QObject::connect(type, &QComboBox::currentIndexChanged, &dlg, applyKind);
    QObject::connect(size, &QComboBox::currentIndexChanged, &dlg, pickSize);
    for (QDoubleSpinBox* f : {width, height, resolution}) QObject::connect(f, &QDoubleSpinBox::editingFinished, &dlg, show);
    const auto lengthEdited = [&](QDoubleSpinBox* field, QComboBox* unit, int& px, bool across) {
        QObject::connect(field, &QDoubleSpinBox::valueChanged, &dlg, [&, unit, across](double v) {
            if (updating) return;
            const int u = unit->currentIndex();
            px = std::clamp(unitToPixels(v, u, ppi), 1, 300000);
            const double mm = u ? v / perInch(u) * 25.4 : px * 25.4 / ppi;
            if (across) paper.setWidth(mm);
            else paper.setHeight(mm);
            changed();
        });
        QObject::connect(unit, &QComboBox::currentIndexChanged, &dlg, show);
    };
    lengthEdited(width, widthUnit, pxW, true);
    lengthEdited(height, heightUnit, pxH, false);
    QObject::connect(resUnit, &QComboBox::currentIndexChanged, &dlg, show);
    QObject::connect(resolution, &QDoubleSpinBox::valueChanged, &dlg, [&](double v) {
        if (updating) return;
        ppi = std::clamp(resUnit->currentIndex() == 1 ? v * 2.54 : v, 1., 30000.);
        // Chaque côté selon son unité : une longueur reste, des pixels restent
        if (widthUnit->currentIndex()) pxW = qRound(std::clamp(paper.width() / 25.4 * ppi, 1., 300000.));
        else paper.setWidth(pxW * 25.4 / ppi);
        if (heightUnit->currentIndex()) pxH = qRound(std::clamp(paper.height() / 25.4 * ppi, 1., 300000.));
        else paper.setHeight(pxH * 25.4 / ppi);
        changed();
    });
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, [&] {
        if (updating) return;
        const QString kept = profile->currentData().toString();
        {
            const QScopedValueRollback busy(updating, true);
            fitModeLists(mode, depth, content, profile, static_cast<img::SampleType>(depth->currentData().toInt()), kept == QLatin1String(kUnmanaged) ? kept : QString());
        }
        changed();
        show();
    });
    for (QComboBox* c : {depth, profile, aspect, content})
        QObject::connect(c, &QComboBox::currentIndexChanged, &dlg, [&] {
            if (updating) return;
            changed();
            show();
        });
    const auto chooseColor = [&] {
        const QColor c = ColorPickerDialog::getColor(custom, &dlg, text("Couleur de l'arrière-plan"), trial(custom));
        if (c.isValid()) {
            custom = c;
            content->setCurrentIndex(4);
        }
        show();
    };
    QObject::connect(content, &QComboBox::activated, &dlg, [&](int i) {
        if (i == 4) chooseColor();
    });
    QObject::connect(swatch, &QToolButton::clicked, &dlg, chooseColor);
    nameEdit->setFocus();
    nameEdit->selectAll();

    if (dlg.exec() != QDialog::Accepted) return std::nullopt;
    const Answer answer{{{}, pxW, pxH, ppi,
                         {{"unit", widthUnit->currentIndex()}, {"paper", paper}, {"resUnit", resUnit->currentIndex()}, {"mode", mode->currentIndex()},
                          {"depth", depth->currentData()}, {"profile", profile->currentData().toString()}, {"content", content->currentIndex()}, {"custom", custom}}},
                        makesArtboard(kind()), aspect->currentIndex()};
    remember(answer, defaults);
    return specOf(answer, name, nameEdit->text(), backgroundColor, defaults);
}

} // namespace

std::optional<NewDocumentSpec> askNewDocument(QWidget* parent, const QString& name, const QColor& backgroundColor,
                                              std::optional<QSize> clipboard, const NewDocumentDefaults& defaults)
{
    if (defaults.classic) return askClassic(parent, name, backgroundColor, clipboard, defaults);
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
    fillModes(mode);
    auto* modeRow = new QHBoxLayout;
    modeRow->addWidget(mode, 1);
    modeRow->addWidget(depth);
    form->addRow(QCoreApplication::translate("NewDocument", "Mode colorimétrique"), modeRow);
    auto* content = new QComboBox;
    content->setObjectName(QStringLiteral("newDocBackground"));
    fillContents(content);
    auto* swatch = new QToolButton;
    swatch->setFixedSize(24, 24);
    // La pastille montre la couleur du sélecteur ouvert (PhotoCraft #9886)
    const auto trial = [swatch](const QColor& start) {
        return [swatch, start, sheet = swatch->styleSheet()](const QColor& c) {
            swatch->setStyleSheet(c == start ? sheet : QStringLiteral("background: %1; border: 1px solid #888;").arg(c.name()));
        };
    };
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
    // Le dernier format utilisé ; un format enregistré, renommé depuis, se retrouve par son facteur (PhotoCraft #27908)
    const QString lastAspect = settings.value(QStringLiteral("new/pixelAspect")).toString();
    int last = aspect->findData(lastAspect);
    if (last < 0 && lastAspect.startsWith(QLatin1String("custom:"))) {
        const double ratio = lastAspect.section(QLatin1Char(':'), 1, 1).toDouble();
        const auto same = std::ranges::find_if(aspects, [ratio](const DocumentPixelAspect& e) { return std::abs(e.ratio - ratio) < 0.0005; });
        if (same != aspects.end()) last = static_cast<int>(same - aspects.begin()) + 1;
    }
    aspect->setCurrentIndex(std::max(0, last));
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
    const QString unmanaged = QLatin1String(kUnmanaged);
    const auto fitMode = [&](img::SampleType keep, const QString& chosen) { fitModeLists(mode, depth, content, profile, keep, chosen); };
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
        const QColor c = ColorPickerDialog::getColor(custom, &dlg, QCoreApplication::translate("NewDocument", "Couleur de l'arrière-plan"), trial(custom));
        if (c.isValid()) custom = c;
        show();
    });
    QObject::connect(swatch, &QToolButton::clicked, &dlg, [&] {
        const QColor c = ColorPickerDialog::getColor(custom, &dlg, QCoreApplication::translate("NewDocument", "Couleur de l'arrière-plan"), trial(custom));
        if (!c.isValid()) return;
        custom = c;
        content->setCurrentIndex(4);
        show();
    });

    bool lost = false;
    Library saved = readLibrary(settings.value(QStringLiteral("new/presets")), true, &lost);
    if (lost) presetguard::keep(QStringLiteral("new/presets"), QCoreApplication::translate("PresetGuard", "Paramètres prédéfinis de document"));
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
            if (it.resUnit >= 0) resUnit->setCurrentIndex(it.resUnit);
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
    std::optional<bool> tall; // l'orientation choisie par un bouton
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
        if (presetguard::mayWrite(QStringLiteral("new/presets"))) settings.setValue(QStringLiteral("new/presets"), writeLibrary(saved));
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
                                            clipboard->height(), defaults.screenResolution, {}, {}, true, defaults.screenPerCm});
            items.insert(items.end(), recents.begin(), recents.end());
            // Sans document récent, la seule taille par défaut (PhotoCraft #14038)
            if (recents.empty()) items.push_back(builtIn(presets(2).front(), defaults));
        } else if (rows) items = saved;
        else
            for (const Preset& p : presets(category)) items.push_back(builtIn(p, defaults));
        // Une orientation choisie tourne les formats fournis, pas les carrés ni le presse-papiers (PhotoCraft #4668)
        if (tall)
            for (auto& it : items)
                if (it.catalog && it.w != it.h && (it.h > it.w) != *tall) {
                    std::swap(it.w, it.h);
                    it.paper.transpose();
                }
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
    const auto turn = [&](bool portraits) {
        tall = portraits;
        if (tabs->currentIndex() == 1) return;
        const int row = list->currentRow();
        fill(tabs->currentIndex());
        const QSignalBlocker block(list);
        list->setCurrentRow(row);
    };
    QObject::connect(portrait, &QToolButton::clicked, &dlg, [turn] { turn(true); });
    QObject::connect(landscape, &QToolButton::clicked, &dlg, [turn] { turn(false); });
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
            if (presetguard::mayWrite(QStringLiteral("new/presets"))) settings.setValue(QStringLiteral("new/presets"), writeLibrary(saved));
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
    Answer answer{snapshot({}), artboards->isChecked(), aspect->currentIndex()};
    remember(answer, defaults);
    return specOf(answer, name, nameEdit->text(), backgroundColor, defaults);
}

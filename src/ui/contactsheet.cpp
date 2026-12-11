#include "contactsheet.h"

#include "core/document.h"
#include "core/geometry.h"
#include "core/textlayer.h"
#include "textrender.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>

// ---------------------------------------------------------------- réglages

ContactSheetSettings ContactSheetSettings::load()
{
    ContactSheetSettings s;
    const QSettings q;
    const auto get = [&](const char* key, const QVariant& def) { return q.value(QStringLiteral("contactSheet/") + QLatin1String(key), def); };
    s.source = get("source", s.source).toInt();
    s.folder = get("folder", s.folder).toString();
    s.subfolders = get("subfolders", s.subfolders).toBool();
    s.groupByFolder = get("groupByFolder", s.groupByFolder).toBool();
    s.units = get("units", s.units).toInt();
    s.width = get("width", s.width).toDouble();
    s.height = get("height", s.height).toDouble();
    s.resolution = get("resolution", s.resolution).toDouble();
    s.flatten = get("flatten", s.flatten).toBool();
    s.acrossFirst = get("acrossFirst", s.acrossFirst).toBool();
    s.autoSpacing = get("autoSpacing", s.autoSpacing).toBool();
    s.columns = get("columns", s.columns).toInt();
    s.rows = get("rows", s.rows).toInt();
    s.vertical = get("vertical", s.vertical).toDouble();
    s.horizontal = get("horizontal", s.horizontal).toDouble();
    s.rotate = get("rotate", s.rotate).toBool();
    s.caption = get("caption", s.caption).toBool();
    s.font = get("font", s.font).toString();
    s.fontSize = get("fontSize", s.fontSize).toDouble();
    return s;
}

void ContactSheetSettings::save() const
{
    QSettings q;
    const auto set = [&](const char* key, const QVariant& v) { q.setValue(QStringLiteral("contactSheet/") + QLatin1String(key), v); };
    set("source", source);
    set("folder", folder);
    set("subfolders", subfolders);
    set("groupByFolder", groupByFolder);
    set("units", units);
    set("width", width);
    set("height", height);
    set("resolution", resolution);
    set("flatten", flatten);
    set("acrossFirst", acrossFirst);
    set("autoSpacing", autoSpacing);
    set("columns", columns);
    set("rows", rows);
    set("vertical", vertical);
    set("horizontal", horizontal);
    set("rotate", rotate);
    set("caption", caption);
    set("font", font);
    set("fontSize", fontSize);
}

double ContactSheetSettings::toPixels(double v) const
{
    switch (units) {
    case 1: return v * resolution / 2.54;
    case 2: return v * resolution / 25.4;
    case 3: return v;
    default: return v * resolution;
    }
}

// ---------------------------------------------------------------- mise en page (règle de PhotoCraft)

std::pair<double, double> ContactSheetLayout::cell(int k) const
{
    const int c = acrossFirst ? k % columns : k / rows;
    const int r = acrossFirst ? k / columns : k % rows;
    return {hs + c * (cellW + hs), vs + r * (cellH + vs)};
}

ContactSheetLayout contactSheetLayout(const ContactSheetSettings& s)
{
    ContactSheetLayout l;
    const double res = std::clamp(s.resolution, 1.0, 10000.0);
    ContactSheetSettings px = s;
    px.resolution = res;
    l.width = static_cast<int>(std::clamp(std::round(px.toPixels(s.width)), 16.0, 30000.0));
    l.height = static_cast<int>(std::clamp(std::round(px.toPixels(s.height)), 16.0, 30000.0));
    l.columns = std::clamp(s.columns, 1, 100);
    l.rows = std::clamp(s.rows, 1, 100);
    l.acrossFirst = s.acrossFirst;
    const double gap = std::max(std::min(l.width, l.height) * 0.014, 2.0);
    l.hs = s.autoSpacing ? gap : std::max(0.0, px.toPixels(s.horizontal));
    l.vs = s.autoSpacing ? gap : std::max(0.0, px.toPixels(s.vertical));
    l.captionH = s.caption ? s.fontSize * res / 72.0 * 1.5 : 0.0;
    l.cellW = std::max((l.width - (l.columns + 1) * l.hs) / l.columns, 1.0);
    l.cellH = std::max((l.height - (l.rows + 1) * l.vs) / l.rows, 1.0);
    l.boxH = std::max(l.cellH - l.captionH, 1.0);
    l.perPage = l.columns * l.rows;
    return l;
}

// ---------------------------------------------------------------- pages

std::vector<img::Document> makeContactSheets(const std::vector<ContactSheetSource>& sources, const ContactSheetSettings& s, QStringList* errors)
{
    const ContactSheetLayout l = contactSheetLayout(s);
    // Les groupes : un par dossier avec « Grouper les images par dossier », sinon un seul
    std::vector<std::vector<const ContactSheetSource*>> groups;
    for (const ContactSheetSource& src : sources) {
        if (groups.empty() || (s.groupByFolder && groups.back().back()->dir != src.dir)) groups.emplace_back();
        groups.back().push_back(&src);
    }
    std::vector<img::Document> pages;
    for (const auto& group : groups) {
        for (size_t first = 0; first < group.size(); first += static_cast<size_t>(l.perPage)) {
            img::Document page(l.width, l.height);
            page.resolution = s.resolution;
            page.addLayer(QObject::tr("Arrière-plan").toStdString());
            page.layer(0).pixels.fillRect(page.bounds(), {255, 255, 255, 255});
            page.layer(0).background = true;
            const size_t last = std::min(group.size(), first + static_cast<size_t>(l.perPage));
            for (size_t i = first; i < last; ++i) {
                const ContactSheetSource& src = *group[i];
                img::Document d;
                if (!src.load || !src.load(d) || d.width() <= 0 || d.height() <= 0) {
                    if (errors) *errors << src.stem;
                    continue;
                }
                const auto [x0, y0] = l.cell(static_cast<int>(i - first));
                const auto fit = [&](double w, double h) { return std::min(l.cellW / w, l.boxH / h); };
                // Faire pivoter pour un meilleur ajustement : un quart de tour s'il agrandit la vignette
                if (s.rotate && fit(d.height(), d.width()) > fit(d.width(), d.height()) * 1.001) img::turnDocument(d, img::Turn::Rotate90Cw);
                const double k = fit(d.width(), d.height());
                const int tw = std::max(1, static_cast<int>(std::lround(d.width() * k)));
                const int th = std::max(1, static_cast<int>(std::lround(d.height() * k)));
                img::resizeDocument(d, tw, th, img::Resample::Bicubic);
                std::vector<uint8_t> px(static_cast<size_t>(tw) * th * 4);
                d.composite(d.bounds(), px.data(), static_cast<std::ptrdiff_t>(tw) * 4);
                const int ox = static_cast<int>(std::lround(x0 + (l.cellW - tw) / 2.0));
                const int oy = static_cast<int>(std::lround(y0 + (l.boxH - th) / 2.0));
                const int li = page.addLayer(src.stem.toStdString());
                page.layer(li).pixels.writeRect({ox, oy, tw, th}, px.data(), static_cast<std::ptrdiff_t>(tw) * 4);
                if (s.caption) {
                    // La légende : un calque de texte centré sous la vignette
                    img::TextContent t;
                    t.text = src.stem.toStdString();
                    t.family = s.font.toStdString();
                    t.size = static_cast<float>(s.fontSize * s.resolution / 72.0);
                    t.align = img::TextContent::Align::Center;
                    t.m = {1, 0, 0, 1, x0 + l.cellW / 2.0, y0 + l.boxH + l.captionH * 0.72};
                    const int ti = page.addLayer(t.layerName());
                    page.layer(ti).text = std::make_shared<const img::TextContent>(t);
                    renderTextLayer(page.layer(ti));
                }
            }
            if (s.flatten) {
                // Comme dans Photoshop, la page aplatie finit en calque ordinaire « Planche contact II »
                page.flatten(QObject::tr("Planche contact II").toStdString());
                page.layer(0).background = false;
            }
            pages.push_back(std::move(page));
        }
    }
    return pages;
}

// ---------------------------------------------------------------- boîte

ContactSheetDialog::ContactSheetDialog(const ContactSheetSettings& initial, bool hasOpenDocuments, QWidget* parent) : QDialog(parent), settings_(initial)
{
    setWindowTitle(tr("Planche contact II"));
    auto* main = new QHBoxLayout(this);
    auto* left = new QVBoxLayout;
    main->addLayout(left, 1);

    // Images sources
    auto* source = new QGroupBox(tr("Images sources"));
    auto* sl = new QGridLayout(source);
    sl->addWidget(new QLabel(tr("Utiliser :")), 0, 0);
    auto* use = new QComboBox;
    use->setObjectName(QStringLiteral("sheetSource"));
    use->addItems({tr("Documents ouverts"), tr("Dossier"), tr("Fichiers")});
    use->setCurrentIndex(std::clamp(settings_.source, 0, 2));
    sl->addWidget(use, 0, 1);
    auto* choose = new QPushButton(tr("Choisir…"));
    sl->addWidget(choose, 0, 2);
    auto* chosen = new QLabel;
    chosen->setObjectName(QStringLiteral("sheetChosen"));
    chosen->setWordWrap(true);
    sl->addWidget(chosen, 1, 0, 1, 3);
    auto* subfolders = new QCheckBox(tr("Inclure tous les sous-dossiers"));
    subfolders->setChecked(settings_.subfolders);
    auto* group = new QCheckBox(tr("Grouper les images par dossier"));
    group->setChecked(settings_.groupByFolder);
    sl->addWidget(subfolders, 2, 0, 1, 3);
    sl->addWidget(group, 3, 0, 1, 3);
    left->addWidget(source);
    const auto refreshSource = [=, this] {
        const int k = use->currentIndex();
        choose->setEnabled(k != 0);
        subfolders->setEnabled(k == 1);
        group->setEnabled(k == 1 && subfolders->isChecked());
        if (k == 1) chosen->setText(settings_.folder.isEmpty() ? tr("Aucun dossier choisi") : settings_.folder);
        else if (k == 2) chosen->setText(tr("%n fichier(s)", nullptr, static_cast<int>(settings_.files.size())));
        else chosen->setText(hasOpenDocuments ? tr("Les documents ouverts") : tr("Aucun document ouvert"));
    };
    connect(use, &QComboBox::currentIndexChanged, this, refreshSource);
    connect(subfolders, &QCheckBox::toggled, this, refreshSource);
    connect(choose, &QPushButton::clicked, this, [=, this] {
        const QString dir = QSettings().value(QStringLiteral("files/lastDir")).toString();
        if (use->currentIndex() == 1) {
            const QString f = QFileDialog::getExistingDirectory(this, tr("Choisir un dossier"), settings_.folder.isEmpty() ? dir : settings_.folder);
            if (!f.isEmpty()) settings_.folder = f;
        } else {
            const QStringList f = QFileDialog::getOpenFileNames(this, tr("Choisir des fichiers"), dir);
            if (!f.isEmpty()) settings_.files = f;
        }
        refreshSource();
    });
    refreshSource();

    // Document
    auto* document = new QGroupBox(tr("Document"));
    auto* dl = new QFormLayout(document);
    auto* units = new QComboBox;
    units->addItems({tr("pouces"), tr("cm"), tr("mm"), tr("pixels")});
    units->setCurrentIndex(std::clamp(settings_.units, 0, 3));
    dl->addRow(tr("Unités :"), units);
    const auto number = [](const char* name, double v, double max, int decimals) {
        auto* spin = new QDoubleSpinBox;
        spin->setObjectName(QLatin1String(name));
        spin->setRange(0, max);
        spin->setDecimals(decimals);
        spin->setValue(v);
        return spin;
    };
    auto* width = number("sheetWidth", settings_.width, 30000, 2);
    auto* height = number("sheetHeight", settings_.height, 30000, 2);
    auto* resolution = number("sheetResolution", settings_.resolution, 10000, 1);
    dl->addRow(tr("Largeur :"), width);
    dl->addRow(tr("Hauteur :"), height);
    auto* resRow = new QHBoxLayout;
    resRow->addWidget(resolution);
    auto* resUnit = new QComboBox;
    resUnit->addItem(tr("pixels/pouce"));
    resUnit->setEnabled(false);
    resRow->addWidget(resUnit);
    dl->addRow(tr("Résolution :"), resRow);
    auto* mode = new QComboBox;
    mode->addItems({tr("Couleurs RVB"), tr("Niveaux de gris"), tr("Couleurs CMJN"), tr("Couleurs Lab")});
    mode->setEnabled(false); // Imagine travaille en RVB
    dl->addRow(tr("Mode :"), mode);
    auto* depth = new QComboBox;
    depth->addItems({tr("8 bits"), tr("16 bits")});
    depth->setEnabled(false); // 8 bits par couche seulement
    dl->addRow(tr("Profondeur :"), depth);
    auto* profile = new QComboBox;
    profile->addItem(tr("sRGB IEC61966-2.1"));
    profile->setEnabled(false);
    dl->addRow(tr("Profil colorimétrique :"), profile);
    auto* flatten = new QCheckBox(tr("Aplatir tous les calques"));
    flatten->setObjectName(QStringLiteral("sheetFlatten"));
    flatten->setChecked(settings_.flatten);
    dl->addRow(flatten);
    left->addWidget(document);

    // Vignettes
    auto* thumbs = new QGroupBox(tr("Vignettes"));
    auto* tl = new QGridLayout(thumbs);
    tl->addWidget(new QLabel(tr("Placer :")), 0, 0);
    auto* place = new QComboBox;
    place->addItems({tr("d'abord horizontalement"), tr("d'abord verticalement")});
    place->setCurrentIndex(settings_.acrossFirst ? 0 : 1);
    tl->addWidget(place, 0, 1);
    auto* autoSpacing = new QCheckBox(tr("Utiliser l'espacement automatique"));
    autoSpacing->setChecked(settings_.autoSpacing);
    tl->addWidget(autoSpacing, 0, 2, 1, 2);
    auto* columns = new QSpinBox;
    columns->setObjectName(QStringLiteral("sheetColumns"));
    columns->setRange(1, 100);
    columns->setValue(settings_.columns);
    auto* rows = new QSpinBox;
    rows->setObjectName(QStringLiteral("sheetRows"));
    rows->setRange(1, 100);
    rows->setValue(settings_.rows);
    auto* vertical = number("sheetVertical", settings_.vertical, 30000, 3);
    auto* horizontal = number("sheetHorizontal", settings_.horizontal, 30000, 3);
    tl->addWidget(new QLabel(tr("Colonnes :")), 1, 0);
    tl->addWidget(columns, 1, 1);
    tl->addWidget(new QLabel(tr("Verticalement :")), 1, 2);
    tl->addWidget(vertical, 1, 3);
    tl->addWidget(new QLabel(tr("Rangées :")), 2, 0);
    tl->addWidget(rows, 2, 1);
    tl->addWidget(new QLabel(tr("Horizontalement :")), 2, 2);
    tl->addWidget(horizontal, 2, 3);
    auto* rotate = new QCheckBox(tr("Faire pivoter pour un meilleur ajustement"));
    rotate->setChecked(settings_.rotate);
    tl->addWidget(rotate, 3, 0, 1, 4);
    const auto refreshSpacing = [=] {
        vertical->setEnabled(!autoSpacing->isChecked());
        horizontal->setEnabled(!autoSpacing->isChecked());
    };
    connect(autoSpacing, &QCheckBox::toggled, this, refreshSpacing);
    refreshSpacing();
    left->addWidget(thumbs);

    // Légende
    auto* caption = new QGroupBox(tr("Utiliser le nom du fichier comme légende"));
    caption->setCheckable(true);
    caption->setChecked(settings_.caption);
    auto* cl = new QFormLayout(caption);
    auto* font = new QFontComboBox;
    if (!settings_.font.isEmpty()) font->setCurrentFont(QFont(settings_.font));
    cl->addRow(tr("Police :"), font);
    auto* size = new QDoubleSpinBox;
    size->setRange(1, 1296);
    size->setValue(settings_.fontSize);
    size->setSuffix(tr(" pt"));
    cl->addRow(tr("Taille de police :"), size);
    left->addWidget(caption);

    // Boutons, à droite comme dans Photoshop
    auto* right = new QVBoxLayout;
    auto* ok = new QPushButton(tr("OK"));
    ok->setDefault(true);
    auto* cancel = new QPushButton(tr("Annuler"));
    auto* loadButton = new QPushButton(tr("Charger…"));
    auto* saveButton = new QPushButton(tr("Enregistrer…"));
    auto* reset = new QPushButton(tr("Réinitialiser"));
    loadButton->setEnabled(false); // pas encore fait
    saveButton->setEnabled(false);
    for (QPushButton* b : {ok, cancel, loadButton, saveButton, reset}) right->addWidget(b);
    right->addStretch();
    main->addLayout(right);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(reset, &QPushButton::clicked, this, [=] {
        const ContactSheetSettings d;
        units->setCurrentIndex(d.units);
        width->setValue(d.width);
        height->setValue(d.height);
        resolution->setValue(d.resolution);
        flatten->setChecked(d.flatten);
        place->setCurrentIndex(0);
        autoSpacing->setChecked(d.autoSpacing);
        columns->setValue(d.columns);
        rows->setValue(d.rows);
        rotate->setChecked(d.rotate);
        caption->setChecked(d.caption);
        size->setValue(d.fontSize);
    });
    connect(ok, &QPushButton::clicked, this, [=, this] {
        settings_.source = use->currentIndex();
        settings_.subfolders = subfolders->isChecked();
        settings_.groupByFolder = group->isChecked();
        settings_.units = units->currentIndex();
        settings_.width = width->value();
        settings_.height = height->value();
        settings_.resolution = resolution->value();
        settings_.flatten = flatten->isChecked();
        settings_.acrossFirst = place->currentIndex() == 0;
        settings_.autoSpacing = autoSpacing->isChecked();
        settings_.columns = columns->value();
        settings_.rows = rows->value();
        settings_.vertical = vertical->value();
        settings_.horizontal = horizontal->value();
        settings_.rotate = rotate->isChecked();
        settings_.caption = caption->isChecked();
        settings_.font = font->currentFont().family();
        settings_.fontSize = size->value();
        accept();
    });
}

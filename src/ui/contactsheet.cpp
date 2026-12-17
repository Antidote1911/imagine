#include "contactsheet.h"

#include "core/colormode.h"

#include "core/document.h"
#include "core/geometry.h"
#include "core/textlayer.h"
#include "textrender.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QLocale>
#include <QMessageBox>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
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
    s.resolutionPerCm = get("resolutionPerCm", s.resolutionPerCm).toBool();
    s.mode = std::clamp(get("mode", s.mode).toInt(), 0, 3);
    s.depth = get("depth", s.depth).toInt() == 16 ? 16 : 8;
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
    s.fontStyle = get("fontStyle", s.fontStyle).toString();
    s.fontSize = std::clamp(get("fontSize", s.fontSize).toDouble(), 4.0, 72.0);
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
    set("resolutionPerCm", resolutionPerCm);
    set("mode", mode);
    set("depth", depth);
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
    set("fontStyle", fontStyle);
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

std::pair<double, double> ContactSheetSettings::sizeRange(int units)
{
    switch (units) {
    case 0: return {0.333, 96.667};
    case 3: return {100, 29000};
    default: return {0, 300000};
    }
}

ContactSheetSettings ContactSheetSettings::inUnits(int to) const
{
    ContactSheetSettings out = *this;
    out.units = to;
    const double perUnit = out.toPixels(1);
    const auto convert = [&](double v) {
        const double px = v > 0 ? toPixels(v) : 100;
        return to == 3 ? std::round(px) : px / perUnit;
    };
    out.width = convert(width);
    out.height = convert(height);
    out.vertical = toPixels(vertical) / perUnit;
    out.horizontal = toPixels(horizontal) / perUnit;
    return out;
}

namespace {
const char* const kSheetRoot = "ContactSheetIISettings";
const char* const kSheetUnits[] = {"inches", "cm", "inches", "pixels"};
// Libellés du fichier de Photoshop, dans l'ordre de la boîte : Niveaux de gris, RVB, CMJN, Lab
const char* const kSheetModes[] = {"Grayscale", "RGB Color", "CMYK Color", "Lab Color"};
const char* const kSheetProfiles[] = {"Working Gray", "sRGB IEC61966-2.1", "Working CMYK", "Lab"};
// Au plus 15 chiffres significatifs, un point, sans zéros de fin
QString sheetNumber(double v) { return QString::number(v, 'g', 15); }
QString yesNo(bool b) { return b ? QStringLiteral("true") : QStringLiteral("false"); }
} // namespace

QString ContactSheetSettings::toXml() const
{
    const ContactSheetSettings s = units == 2 ? inUnits(0) : *this; // le fichier n'a pas de millimètres
    QString out;
    QXmlStreamWriter x(&out);
    x.setAutoFormatting(true);
    x.setAutoFormattingIndent(2);
    x.writeStartDocument();
    x.writeStartElement(QLatin1String(kSheetRoot));
    x.writeEmptyElement(QStringLiteral("source"));
    x.writeAttribute(QStringLiteral("imageSource"), QStringLiteral("Folder"));
    x.writeAttribute(QStringLiteral("path"), s.folder);
    x.writeAttribute(QStringLiteral("includeSubfolders"), yesNo(s.subfolders));
    x.writeAttribute(QStringLiteral("groupImages"), yesNo(s.groupByFolder));
    x.writeEmptyElement(QStringLiteral("document"));
    x.writeAttribute(QStringLiteral("units"), QLatin1String(kSheetUnits[std::clamp(s.units, 0, 3)]));
    x.writeAttribute(QStringLiteral("width"), sheetNumber(s.width));
    x.writeAttribute(QStringLiteral("height"), sheetNumber(s.height));
    // La résolution dans l'unité montrée
    x.writeAttribute(QStringLiteral("resolution"), sheetNumber(s.resolutionPerCm ? s.resolution / 2.54 : s.resolution));
    x.writeAttribute(QStringLiteral("resUnits"), s.resolutionPerCm ? QStringLiteral("pixels/cm") : QStringLiteral("pixels/inch"));
    x.writeAttribute(QStringLiteral("mode"), QLatin1String(kSheetModes[std::clamp(s.mode, 0, 3)]));
    x.writeAttribute(QStringLiteral("bitDepth"), s.depth == 16 ? QStringLiteral("16-bit") : QStringLiteral("8-bit"));
    x.writeAttribute(QStringLiteral("colorProfile"), QLatin1String(kSheetProfiles[std::clamp(s.mode, 0, 3)]));
    x.writeAttribute(QStringLiteral("flattenLayers"), yesNo(s.flatten));
    x.writeEmptyElement(QStringLiteral("thumbnail"));
    x.writeAttribute(QStringLiteral("place"), s.acrossFirst ? QStringLiteral("across first") : QStringLiteral("down first"));
    x.writeAttribute(QStringLiteral("cols"), QString::number(s.columns));
    x.writeAttribute(QStringLiteral("rows"), QString::number(s.rows));
    x.writeAttribute(QStringLiteral("bestFit"), yesNo(s.rotate));
    x.writeAttribute(QStringLiteral("useAutospacing"), yesNo(s.autoSpacing));
    // L'espacement : en pouces, à 72 pixels par pouce quelle que soit la résolution
    x.writeAttribute(QStringLiteral("horz"), QString::number(s.toPixels(s.horizontal) / 72, 'f', 3) + QStringLiteral(" in"));
    x.writeAttribute(QStringLiteral("vert"), QString::number(s.toPixels(s.vertical) / 72, 'f', 3) + QStringLiteral(" in"));
    x.writeStartElement(QStringLiteral("caption"));
    x.writeAttribute(QStringLiteral("enabled"), yesNo(s.caption));
    x.writeEmptyElement(QStringLiteral("font"));
    x.writeAttribute(QStringLiteral("name"), s.font);
    if (!s.fontStyle.isEmpty()) x.writeAttribute(QStringLiteral("style"), s.fontStyle);
    x.writeAttribute(QStringLiteral("size"), sheetNumber(s.fontSize));
    x.writeEndElement();
    x.writeTextElement(QStringLiteral("date"), QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")));
    x.writeTextElement(QStringLiteral("version"), QCoreApplication::applicationVersion());
    x.writeTextElement(QStringLiteral("locale"), QLocale().name());
    x.writeEndElement();
    x.writeEndDocument();
    return out;
}

std::optional<ContactSheetSettings> ContactSheetSettings::fromXml(const QString& xml, const ContactSheetSettings& current)
{
    QXmlStreamReader x(xml);
    if (!x.readNextStartElement() || x.name() != QLatin1String(kSheetRoot)) return std::nullopt;
    ContactSheetSettings s = current;
    QString horizontal, vertical;
    while (!x.atEnd()) {
        if (x.readNext() != QXmlStreamReader::StartElement) continue;
        const QXmlStreamAttributes a = x.attributes();
        const auto text = [&](const char* key) { return a.value(QLatin1String(key)).toString(); };
        const auto number = [&](const char* key, auto& to, double low, double high, double factor = 1) {
            bool ok = false;
            const double v = text(key).toDouble(&ok) * factor;
            if (ok && std::isfinite(v) && v >= low && v <= high) to = static_cast<std::remove_reference_t<decltype(to)>>(v);
            return ok;
        };
        const auto flag = [&](const char* key, bool& to) {
            const QString v = text(key);
            if (v == QLatin1String("true")) to = true;
            else if (v == QLatin1String("false")) to = false;
        };
        if (x.name() == QLatin1String("source")) {
            if (text("imageSource") == QLatin1String("Folder")) s.source = 1, s.folder = text("path");
            flag("includeSubfolders", s.subfolders);
            flag("groupImages", s.groupByFolder);
        } else if (x.name() == QLatin1String("document")) {
            // Une largeur ne veut rien dire sans son unité : les trois ensemble
            const QString unit = text("units");
            const int u = unit == QLatin1String("inches") ? 0 : unit == QLatin1String("cm") ? 1 : unit == QLatin1String("pixels") ? 3 : -1;
            bool w = false, h = false;
            const double width = text("width").toDouble(&w), height = text("height").toDouble(&h);
            if (u >= 0 && w && h) {
                const auto [low, high] = sizeRange(u);
                s.units = u;
                s.width = std::clamp(width, low, high);
                s.height = std::clamp(height, low, high);
            }
            const QString resUnits = text("resUnits");
            if (resUnits == QLatin1String("pixels/cm") || resUnits == QLatin1String("pixels/inch")) s.resolutionPerCm = resUnits == QLatin1String("pixels/cm");
            number("resolution", s.resolution, 35, 1200, resUnits == QLatin1String("pixels/cm") ? 2.54 : 1);
            for (int m = 0; m < 4; ++m)
                if (text("mode") == QLatin1String(kSheetModes[m])) s.mode = m;
            if (const QString bits = text("bitDepth"); bits == QLatin1String("8-bit") || bits == QLatin1String("16-bit")) s.depth = bits.startsWith(QLatin1Char('1')) ? 16 : 8;
            flag("flattenLayers", s.flatten);
        } else if (x.name() == QLatin1String("thumbnail")) {
            if (const QString place = text("place"); place == QLatin1String("across first") || place == QLatin1String("down first")) s.acrossFirst = place.startsWith(QLatin1Char('a'));
            number("cols", s.columns, 1, 100);
            number("rows", s.rows, 1, 100);
            flag("bestFit", s.rotate);
            flag("useAutospacing", s.autoSpacing);
            horizontal = text("horz");
            vertical = text("vert");
        } else if (x.name() == QLatin1String("caption")) {
            flag("enabled", s.caption);
        } else if (x.name() == QLatin1String("font")) {
            if (QFontDatabase::families().contains(text("name"))) s.font = text("name"), s.fontStyle = text("style");
            number("size", s.fontSize, 4, 72);
        }
    }
    if (x.hasError()) return std::nullopt;
    // « 0.111 in » à 72 pixels par pouce (8 pixels), ou « 20 px »
    const double perUnit = s.toPixels(1);
    for (auto [from, to] : {std::pair{horizontal, &s.horizontal}, std::pair{vertical, &s.vertical}}) {
        const QStringList parts = from.trimmed().split(QLatin1Char(' '));
        bool ok = false;
        const double v = parts.value(0).toDouble(&ok);
        if (!ok || parts.size() != 2) continue;
        if (parts[1] == QLatin1String("in")) *to = std::round(v * 72) / perUnit;
        else if (parts[1] == QLatin1String("px")) *to = std::round(v) / perUnit;
    }
    return s;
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
    const double res = std::clamp(s.resolution, 35.0, 1200.0);
    ContactSheetSettings px = s;
    px.resolution = res;
    l.width = static_cast<int>(std::clamp(std::round(px.toPixels(s.width)), 100.0, 29000.0));
    l.height = static_cast<int>(std::clamp(std::round(px.toPixels(s.height)), 100.0, 29000.0));
    l.columns = std::clamp(s.columns, 1, 100);
    l.rows = std::clamp(s.rows, 1, 100);
    l.acrossFirst = s.acrossFirst;
    const double gap = std::max(std::min(l.width, l.height) * 0.014, 2.0);
    l.hs = s.autoSpacing ? gap : std::max(0.0, px.toPixels(s.horizontal));
    l.vs = s.autoSpacing ? gap : std::max(0.0, px.toPixels(s.vertical));
    l.captionH = s.caption ? std::clamp(s.fontSize, 4.0, 72.0) * res / 72.0 * 1.5 : 0.0;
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
                    t.style = s.fontStyle.toStdString();
                    t.size = static_cast<float>(std::clamp(s.fontSize, 4.0, 72.0) * s.resolution / 72.0);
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
            // Mode et profondeur de la boîte (PhotoCraft crée la page dans ce mode) : la page faite en RVB 8 bits est convertie
            const img::ColorMode modes[] = {img::ColorMode::Grayscale, img::ColorMode::Rgb, img::ColorMode::Cmyk, img::ColorMode::Lab};
            const std::string background = QObject::tr("Arrière-plan").toStdString();
            if (const img::ColorMode m = modes[std::clamp(s.mode, 0, 3)]; m != img::ColorMode::Rgb) img::convertMode(page, m, false, background);
            if (s.depth == 16) img::convertDepth(page, img::SampleType::U16, false, background, QObject::tr("Fusionné").toStdString());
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
    // pouces, cm, pixels (PhotoCraft) ; des millimètres (réglages anciens) s'ouvrent en cm
    if (settings_.units == 2) settings_ = settings_.inUnits(1);
    auto* units = new QComboBox;
    units->addItem(tr("pouces"), 0);
    units->addItem(tr("cm"), 1);
    units->addItem(tr("pixels"), 3);
    units->setCurrentIndex(std::max(0, units->findData(settings_.units)));
    dl->addRow(tr("Unités :"), units);
    const auto number = [](const char* name, double v, double max, int decimals) {
        auto* spin = new QDoubleSpinBox;
        spin->setObjectName(QLatin1String(name));
        spin->setRange(0, max);
        spin->setDecimals(decimals);
        spin->setValue(v);
        return spin;
    };
    auto* width = number("sheetWidth", settings_.width, 300000, 2);
    auto* height = number("sheetHeight", settings_.height, 300000, 2);
    // Résolution : de 35 à 1200 pixels/pouce, montrée en pixels/pouce ou en pixels/cm
    auto* resolution = number("sheetResolution", settings_.resolution, 1200, 3);
    resolution->setMinimum(35);
    units->setObjectName(QStringLiteral("sheetUnits"));
    dl->addRow(tr("Largeur :"), width);
    dl->addRow(tr("Hauteur :"), height);
    auto* resRow = new QHBoxLayout;
    resRow->addWidget(resolution);
    auto* resUnit = new QComboBox;
    resUnit->setObjectName(QStringLiteral("sheetResolutionUnit"));
    resUnit->addItems({tr("pixels/pouce"), tr("pixels/cm")});
    resRow->addWidget(resUnit);
    dl->addRow(tr("Résolution :"), resRow);
    // La résolution en pixels/pouce, quelle que soit l'unité montrée
    const auto ppi = [=] { return resolution->value() * (resUnit->currentIndex() == 1 ? 2.54 : 1.0); };
    const auto showResolution = [=](double perInch, bool perCm) {
        const QSignalBlocker block(resUnit);
        resUnit->setCurrentIndex(perCm ? 1 : 0);
        resolution->setRange(35 / (perCm ? 2.54 : 1.0), 1200 / (perCm ? 2.54 : 1.0));
        resolution->setValue(perInch / (perCm ? 2.54 : 1.0));
    };
    showResolution(settings_.resolution, settings_.resolutionPerCm);
    auto* mode = new QComboBox;
    mode->setObjectName(QStringLiteral("sheetMode"));
    mode->addItems({tr("Niveaux de gris"), tr("Couleurs RVB"), tr("Couleurs CMJN"), tr("Couleurs Lab")});
    mode->setCurrentIndex(std::clamp(settings_.mode, 0, 3));
    dl->addRow(tr("Mode :"), mode);
    auto* depth = new QComboBox;
    depth->setObjectName(QStringLiteral("sheetDepth"));
    depth->addItems({tr("8 bits"), tr("16 bits")});
    depth->setCurrentIndex(settings_.depth == 16 ? 1 : 0);
    dl->addRow(tr("Profondeur :"), depth);
    // Le profil suit le mode ; les profils de travail ne se choisissent pas ici
    auto* profile = new QComboBox;
    profile->setObjectName(QStringLiteral("sheetProfile"));
    profile->setEnabled(false);
    const auto showProfile = [=](int m) {
        profile->clear();
        profile->addItem(QStringList{tr("Gris de travail"), QStringLiteral("sRGB IEC61966-2.1"), tr("CMJN de travail"), QStringLiteral("Lab")}.value(m));
    };
    showProfile(mode->currentIndex());
    connect(mode, &QComboBox::currentIndexChanged, this, showProfile);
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
    // Les styles de la police choisie ; un style qu'elle n'a pas devient Regular, sinon son premier (PhotoCraft)
    auto* style = new QComboBox;
    style->setObjectName(QStringLiteral("sheetFontStyle"));
    font->setObjectName(QStringLiteral("sheetFont"));
    const auto fillStyles = [font, style](const QString& wanted) {
        style->clear();
        style->addItems(QFontDatabase::styles(font->currentFont().family()));
        if (style->count() == 0) style->addItem(QStringLiteral("Regular"));
        const int keep = style->findText(wanted);
        style->setCurrentIndex(keep >= 0 ? keep : std::max(0, style->findText(QStringLiteral("Regular"))));
    };
    fillStyles(settings_.fontStyle);
    connect(font, &QFontComboBox::currentFontChanged, this, [fillStyles, style] { fillStyles(style->currentText()); });
    cl->addRow(tr("Style :"), style);
    auto* size = new QDoubleSpinBox;
    size->setObjectName(QStringLiteral("sheetFontSize"));
    size->setRange(4, 72);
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
    for (QPushButton* b : {ok, cancel, loadButton, saveButton, reset}) right->addWidget(b);
    right->addStretch();
    main->addLayout(right);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    // Changer d'unité garde la taille de la page
    const auto holdSize = [=](int u) {
        const auto [low, high] = ContactSheetSettings::sizeRange(u);
        for (QDoubleSpinBox* f : {width, height}) {
            f->setDecimals(u == 3 ? 0 : 3);
            f->setRange(low, high);
        }
    };
    const auto shownUnits = std::make_shared<int>(units->currentData().toInt());
    holdSize(*shownUnits);
    connect(resUnit, &QComboBox::currentIndexChanged, this, [=](int perCm) {
        // L'autre unité garde la résolution
        const double perInch = resolution->value() * (perCm == 1 ? 1.0 : 2.54);
        showResolution(perInch, perCm == 1);
    });
    connect(units, &QComboBox::currentIndexChanged, this, [=](int index) {
        const int u = units->itemData(index).toInt();
        ContactSheetSettings s;
        s.units = *shownUnits;
        s.resolution = ppi();
        s.width = width->value();
        s.height = height->value();
        s.vertical = vertical->value();
        s.horizontal = horizontal->value();
        s = s.inUnits(u);
        *shownUnits = u;
        holdSize(u);
        width->setValue(s.width);
        height->setValue(s.height);
        vertical->setValue(s.vertical);
        horizontal->setValue(s.horizontal);
    });
    gather_ = [=, this] {
        settings_.source = use->currentIndex();
        settings_.subfolders = subfolders->isChecked();
        settings_.groupByFolder = group->isChecked();
        settings_.units = units->currentData().toInt();
        settings_.width = width->value();
        settings_.height = height->value();
        settings_.resolution = ppi();
        settings_.resolutionPerCm = resUnit->currentIndex() == 1;
        settings_.mode = mode->currentIndex();
        settings_.depth = depth->currentIndex() == 1 ? 16 : 8;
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
        settings_.fontStyle = style->currentText();
        settings_.fontSize = size->value();
    };
    fill_ = [=, this] {
        use->setCurrentIndex(std::clamp(settings_.source, 0, 2));
        subfolders->setChecked(settings_.subfolders);
        group->setChecked(settings_.groupByFolder);
        const ContactSheetSettings s = settings_.units == 2 ? settings_.inUnits(1) : settings_;
        units->setCurrentIndex(std::max(0, units->findData(s.units)));
        showResolution(s.resolution, s.resolutionPerCm);
        mode->setCurrentIndex(std::clamp(s.mode, 0, 3));
        depth->setCurrentIndex(s.depth == 16 ? 1 : 0);
        width->setValue(s.width);
        height->setValue(s.height);
        vertical->setValue(s.vertical);
        horizontal->setValue(s.horizontal);
        flatten->setChecked(s.flatten);
        place->setCurrentIndex(s.acrossFirst ? 0 : 1);
        autoSpacing->setChecked(s.autoSpacing);
        columns->setValue(s.columns);
        rows->setValue(s.rows);
        rotate->setChecked(s.rotate);
        caption->setChecked(s.caption);
        if (!s.font.isEmpty()) font->setCurrentFont(QFont(s.font));
        fillStyles(s.fontStyle);
        size->setValue(s.fontSize);
        refreshSource();
    };
    connect(reset, &QPushButton::clicked, this, [this] {
        QMessageBox box(QMessageBox::Question, tr("Alerte de script"), tr("Rétablir les réglages par défaut ?"), QMessageBox::NoButton, this);
        QPushButton* yes = box.addButton(tr("Oui"), QMessageBox::AcceptRole);
        box.addButton(tr("Non"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() == yes) show(ContactSheetSettings());
    });
    const QString filter = tr("Réglages de planche contact (*.xml)");
    connect(loadButton, &QPushButton::clicked, this, [this, filter] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Charger"), QSettings().value(QStringLiteral("files/lastDir")).toString(), filter);
        if (path.isEmpty()) return;
        QFile f(path);
        gather_();
        const auto read = f.open(QIODevice::ReadOnly) && f.size() <= (1 << 20) ? ContactSheetSettings::fromXml(QString::fromUtf8(f.readAll()), settings_) : std::nullopt;
        if (read) show(*read);
        else QMessageBox::warning(this, windowTitle(), tr("« %1 » n'est pas un fichier de réglages de Planche contact II.").arg(QFileInfo(path).fileName()));
    });
    connect(saveButton, &QPushButton::clicked, this, [this, filter] {
        QString path = QFileDialog::getSaveFileName(this, tr("Enregistrer"), QDir(QSettings().value(QStringLiteral("files/lastDir")).toString()).filePath(tr("Planche contact II.xml")), filter);
        if (path.isEmpty()) return;
        if (QFileInfo(path).suffix().isEmpty()) path += QStringLiteral(".xml");
        gather_();
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly) || f.write(settings_.toXml().toUtf8()) < 0)
            QMessageBox::warning(this, windowTitle(), tr("« %1 » n'a pas pu être écrit :\n%2").arg(QFileInfo(path).fileName(), f.errorString()));
    });
    connect(ok, &QPushButton::clicked, this, [this] {
        gather_();
        // Sans dossier, la boîte reste ouverte avec ses valeurs (PhotoCraft #13692)
        if (settings_.source == 1 && settings_.folder.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), tr("Sélectionnez un dossier d'images"));
            return;
        }
        accept();
    });
}

void ContactSheetDialog::show(const ContactSheetSettings& s)
{
    settings_ = s;
    fill_();
}

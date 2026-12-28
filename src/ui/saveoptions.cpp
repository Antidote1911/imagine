#include "saveoptions.h"
#include "colorpicker.h"
#include "pdfoptions.h"

#include "core/imagefile.h"
#include "core/rastercodecs.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDataStream>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QRadioButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>

namespace saveoptions {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("saveoptions", text);
}

bool isJpegSuffix(const QString& s)
{
    return s == QLatin1String("jpg") || s == QLatin1String("jpeg") || s == QLatin1String("jpe");
}

// La dernière réponse d'Options TIFF, où commence la suivante de la session (PhotoCraft tiff_remembered)
struct TiffRemembered {
    img::TiffCompression compression = img::TiffCompression::None;
    bool pyramid = false;
    img::TiffLayout layout;
};
TiffRemembered& tiffRemembered()
{
    static TiffRemembered r;
    return r;
}

const char* formatName(imageio::JpegFormat f)
{
    return f == imageio::JpegFormat::Optimized ? "optimized" : f == imageio::JpegFormat::Progressive ? "progressive" : "baseline";
}

// Une boîte d'options : son contenu en colonne, OK et Annuler
QDialog* makeDialog(QWidget* parent, const QString& title, QVBoxLayout*& column)
{
    auto* dlg = new QDialog(parent);
    dlg->setObjectName(QStringLiteral("saveOptions"));
    dlg->setWindowTitle(title);
    column = new QVBoxLayout(dlg);
    return dlg;
}

bool finish(QDialog* dlg, QVBoxLayout* column)
{
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    column->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return dlg->exec() == QDialog::Accepted;
}

QRadioButton* radio(const QString& text, const char* name, QButtonGroup* group, QLayout* layout, bool enabled = true)
{
    auto* r = new QRadioButton(text);
    r->setObjectName(QLatin1String(name));
    r->setEnabled(enabled);
    group->addButton(r);
    layout->addWidget(r);
    return r;
}

// La taille d'un fichier comme Photoshop l'écrit sous l'aperçu : « 12,3 Ko »
QString sizeText(qint64 bytes)
{
    const QLocale l;
    if (bytes < 1024) return tr("%1 octets").arg(bytes);
    if (bytes < 1024 * 1024) return tr("%1 Ko").arg(l.toString(bytes / 1024.0, 'f', 1));
    return tr("%1 Mo").arg(l.toString(bytes / (1024.0 * 1024.0), 'f', 1));
}

// ---------------------------------------------------------------- Options AVIF, JPEG 2000 et JPEG XL

bool askQuality(QWidget* parent, const img::Document& doc, Kind kind, int fallbackPercent, imageio::WriteOptions& options)
{
    const bool jxl = kind == Kind::Jxl, jp2 = kind == Kind::Jp2;
    const auto prefix = jxl ? QStringLiteral("jxl") : jp2 ? QStringLiteral("jp2") : QStringLiteral("avif");
    const auto title = jxl ? tr("Options JPEG XL") : jp2 ? tr("Options JPEG 2000") : tr("Options AVIF");
    const auto key = QStringLiteral("saveOptions/") + prefix + QStringLiteral("Quality");
    QVBoxLayout* column = nullptr;
    std::unique_ptr<QDialog> dlg(makeDialog(parent, title, column));
    QSettings settings;
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Qualité :")));
    auto* slider = new QSlider(Qt::Horizontal);
    auto* quality = new QSpinBox;
    quality->setObjectName(prefix + QStringLiteral("Quality"));
    quality->setRange(1, 100);
    quality->setSuffix(QStringLiteral(" %"));
    slider->setRange(1, 100);
    slider->setMinimumWidth(160);
    QObject::connect(slider, &QSlider::valueChanged, quality, &QSpinBox::setValue);
    QObject::connect(quality, &QSpinBox::valueChanged, slider, &QSlider::setValue);
    quality->setValue(settings.value(key, jxl ? options.jxlQuality : jp2 ? options.jp2Quality : fallbackPercent).toInt());
    row->addWidget(slider);
    row->addWidget(quality);
    column->addLayout(row);
    auto* profile = new QCheckBox(tr("Inclure le profil ICC"));
    profile->setObjectName(prefix + QStringLiteral("Profile"));
    profile->setChecked(options.embed);
    column->addWidget(profile);
    if (jxl || jp2) {
        if (jp2 && doc.color.format.sample == img::SampleType::F32)
            column->addWidget(new QLabel(tr("L’image sera convertie en 16 bits par couche.")));
        column->addWidget(new QLabel(tr("À 100 %, l’image fusionnée est enregistrée sans perte.")));
    } else {
        const int bits = doc.color.format.sample == img::SampleType::U8 ? 8 : 10;
        column->addWidget(new QLabel(tr("Image fusionnée en RVB, %1 bits par couche.").arg(bits)));
    }
    if (!finish(dlg.get(), column)) return false;
    if (jxl) options.jxlQuality = quality->value();
    else if (jp2) options.jp2Quality = quality->value();
    else options.quality = quality->value();
    options.embed = profile->isChecked();
    settings.setValue(key, quality->value());
    return true;
}

// ---------------------------------------------------------------- Options JPEG

bool askJpeg(QWidget* parent, const img::Document& doc, int fallbackPercent, imageio::WriteOptions& options, QColor foreground, QColor background)
{
    const JpegStart start = jpegStart(doc, fallbackPercent);
    QVBoxLayout* column = nullptr;
    std::unique_ptr<QDialog> dlg(makeDialog(parent, tr("Options JPEG"), column));
    // Cache : la couleur posée sous la transparence avant conversion en JPEG.
    auto* matteRow = new QHBoxLayout;
    matteRow->addWidget(new QLabel(tr("Cache :")));
    auto* matte = new QComboBox;
    matte->setObjectName(QStringLiteral("jpegMatte"));
    matte->addItem(tr("Sans"), QColor(Qt::transparent));
    matte->addItem(tr("Couleur de premier plan"), foreground);
    matte->addItem(tr("Couleur d’arrière-plan"), background);
    matte->addItem(tr("Blanc"), QColor(Qt::white));
    matte->addItem(tr("Noir"), QColor(Qt::black));
    matte->addItem(tr("Autre…"), QColor(Qt::white));
    matte->setCurrentIndex(3);
    matte->setEnabled(!doc.hasBackground() || !doc.layer(0).visible);
    const auto chosenMatte = [matte] {
        const auto color = matte->currentData().value<QColor>();
        return img::Rgba8{uint8_t(color.red()), uint8_t(color.green()), uint8_t(color.blue()), uint8_t(matte->currentIndex() == 0 ? 0 : 255)};
    };
    matteRow->addWidget(matte);
    matteRow->addStretch(1);
    column->addLayout(matteRow);

    auto* image = new QGroupBox(tr("Options d'image"));
    auto* grid = new QGridLayout(image);
    auto* quality = new QSpinBox;
    quality->setObjectName(QStringLiteral("jpegQuality"));
    quality->setRange(0, 12);
    auto* preset = new QComboBox;
    preset->setObjectName(QStringLiteral("jpegPreset"));
    const int presets[] = {3, 5, 8, 10};
    for (const char* name : {QT_TRANSLATE_NOOP("saveoptions", "Faible"), QT_TRANSLATE_NOOP("saveoptions", "Moyenne"), QT_TRANSLATE_NOOP("saveoptions", "Élevée"),
                             QT_TRANSLATE_NOOP("saveoptions", "Maximum")})
        preset->addItem(tr(name));
    auto* slider = new QSlider(Qt::Horizontal);
    slider->setObjectName(QStringLiteral("jpegQualitySlider"));
    slider->setRange(0, 12);
    slider->setPageStep(1);
    slider->setTickPosition(QSlider::TicksBelow);
    grid->addWidget(new QLabel(tr("Qualité :")), 0, 0);
    grid->addWidget(quality, 0, 1);
    grid->addWidget(preset, 0, 2, 1, 2);
    auto* light = new QLabel(tr("fichier léger"));
    auto* heavy = new QLabel(tr("fichier lourd"));
    heavy->setAlignment(Qt::AlignRight);
    grid->addWidget(light, 1, 0, 1, 2);
    grid->addWidget(heavy, 1, 2, 1, 2);
    grid->addWidget(slider, 2, 0, 1, 4);
    column->addWidget(image);
    // Le préréglage montre celui où tombe la qualité ; seul un choix dans la liste change la qualité
    const auto showQuality = [=](int q) {
        const QSignalBlocker a(quality), b(slider);
        quality->setValue(q);
        slider->setValue(q);
        preset->setCurrentIndex(static_cast<int>(std::find(std::begin(presets), std::end(presets), img::jpegQualityPreset(q)) - std::begin(presets)));
    };
    QObject::connect(quality, &QSpinBox::valueChanged, dlg.get(), showQuality);
    QObject::connect(slider, &QSlider::valueChanged, dlg.get(), showQuality);
    QObject::connect(preset, &QComboBox::activated, dlg.get(), [=](int k) { showQuality(presets[std::clamp(k, 0, 3)]); });
    showQuality(start.quality);
    quality->setFocus(); // les flèches et la frappe la règlent aussitôt (PhotoCraft #12423)
    quality->selectAll();

    auto* formats = new QGroupBox(tr("Options de format"));
    auto* formatColumn = new QVBoxLayout(formats);
    auto* group = new QButtonGroup(dlg.get());
    QRadioButton* baseline = radio(tr("Standard de la ligne de base"), "jpegBaseline", group, formatColumn);
    QRadioButton* optimized = radio(tr("Ligne de base optimisée"), "jpegOptimized", group, formatColumn);
    auto* progressiveRow = new QHBoxLayout;
    QRadioButton* progressive = radio(tr("Progressif"), "jpegProgressive", group, progressiveRow);
    auto* label = new QLabel(tr("Balayages :"));
    progressiveRow->addWidget(label);
    auto* scans = new QComboBox;
    scans->setObjectName(QStringLiteral("jpegScans"));
    scans->addItems({QStringLiteral("3"), QStringLiteral("4"), QStringLiteral("5")});
    const int previousScans = QSettings().value(QStringLiteral("saveOptions/jpegScans"), 3).toInt();
    scans->setCurrentIndex(previousScans >= 3 && previousScans <= 5 ? previousScans - 3 : 0);
    label->setBuddy(scans);
    label->setEnabled(false);
    scans->setEnabled(false);
    QObject::connect(progressive, &QRadioButton::toggled, label, &QLabel::setEnabled);
    QObject::connect(progressive, &QRadioButton::toggled, scans, &QComboBox::setEnabled);
    progressiveRow->addWidget(scans);
    progressiveRow->addStretch(1);
    formatColumn->addLayout(progressiveRow);
    (start.format == imageio::JpegFormat::Optimized ? optimized : start.format == imageio::JpegFormat::Progressive ? progressive : baseline)->setChecked(true);
    column->addWidget(formats);
    const auto chosenFormat = [=] {
        return optimized->isChecked() ? imageio::JpegFormat::Optimized : progressive->isChecked() ? imageio::JpegFormat::Progressive : imageio::JpegFormat::Baseline;
    };
    // La qualité écrite : celle du fichier ouvert tant que la boîte reste sur son cran (PhotoCraft finish)
    const auto percentFor = [start](int q) { return start.ownPercent && img::jpegQualityStep(start.ownPercent) == q ? start.ownPercent : img::jpegQualityPercent(q); };

    // La taille du fichier, recalculée un instant après chaque changement ; au-delà de 40 millions de pixels, aucune
    auto* size = new QLabel;
    size->setObjectName(QStringLiteral("jpegSize"));
    column->addWidget(size);
    auto* timer = new QTimer(dlg.get());
    timer->setSingleShot(true);
    timer->setInterval(150);
    QObject::connect(timer, &QTimer::timeout, dlg.get(), [&doc, size, quality, scans, chosenFormat, chosenMatte, percentFor, options] {
        if (static_cast<qint64>(doc.width()) * doc.height() > 40'000'000) {
            size->setText(QStringLiteral("—"));
            return;
        }
        imageio::WriteOptions o = options;
        o.quality = percentFor(quality->value());
        o.jpegFormat = chosenFormat();
        o.jpegScans = scans->currentIndex() + 3;
        o.jpegMatte = chosenMatte();
        QString error;
        const QByteArray bytes = imageio::write(doc, QStringLiteral("jpg"), o, error);
        size->setText(bytes.isEmpty() ? QStringLiteral("—") : sizeText(bytes.size()));
    });
    const auto later = [size, timer] {
        size->setText(QStringLiteral("…"));
        timer->start();
    };
    QObject::connect(quality, &QSpinBox::valueChanged, dlg.get(), later);
    QObject::connect(slider, &QSlider::valueChanged, dlg.get(), later);
    QObject::connect(preset, &QComboBox::activated, dlg.get(), later);
    QObject::connect(group, &QButtonGroup::buttonToggled, dlg.get(), later);
    QObject::connect(scans, &QComboBox::currentIndexChanged, dlg.get(), later);
    QObject::connect(matte, &QComboBox::activated, dlg.get(), [matte, later, previous = 3](int i) mutable {
        if (i == 5) {
            const auto color = ColorPickerDialog::getColor(matte->itemData(i).value<QColor>(), matte->window(), tr("Couleur du cache"));
            if (!color.isValid()) { matte->setCurrentIndex(previous); return; }
            matte->setItemData(i, color);
            matte->setItemText(i, tr("Autre…") + QLatin1Char(' ') + color.name());
        }
        previous = i;
        later();
    });
    later();

    if (!finish(dlg.get(), column)) return false;
    const int q = quality->value();
    options.quality = percentFor(q);
    options.jpegFormat = chosenFormat();
    options.jpegScans = scans->currentIndex() + 3;
    options.jpegMatte = chosenMatte();
    // La réponse sert de départ à la suivante ; une qualité laissée sur celle du fichier ouvert n'en est pas une
    QSettings settings;
    if (options.quality != start.ownPercent || !start.ownPercent) settings.setValue(QStringLiteral("saveOptions/jpegQuality"), q);
    settings.setValue(QStringLiteral("saveOptions/jpegFormat"), QLatin1String(formatName(options.jpegFormat)));
    if (options.jpegFormat == imageio::JpegFormat::Progressive)
        settings.setValue(QStringLiteral("saveOptions/jpegScans"), options.jpegScans);
    return true;
}

// ---------------------------------------------------------------- Options TIFF

bool askTiff(QWidget* parent, const img::Document& doc, imageio::WriteOptions& options)
{
    QVBoxLayout* column = nullptr;
    std::unique_ptr<QDialog> dlg(makeDialog(parent, tr("Options TIFF"), column));
    const TiffRemembered start = tiffRemembered();

    auto* compression = new QGroupBox(tr("Compression de l'image"));
    auto* compressionColumn = new QVBoxLayout(compression);
    auto* group = new QButtonGroup(dlg.get());
    QRadioButton* none = radio(tr("Sans"), "tiffNone", group, compressionColumn);
    QRadioButton* lzw = radio(tr("LZW"), "tiffLzw", group, compressionColumn);
    QRadioButton* zip = radio(tr("ZIP"), "tiffZip", group, compressionColumn);
    auto* jpegRow = new QHBoxLayout;
    auto* jpeg = radio(tr("JPEG"), "tiffJpeg", group, jpegRow);
    jpeg->setToolTip(tr("Compression avec perte de l’image fusionnée en gris, RVB ou CMJN 8 bits entrelacés, sans transparence ni couche supplémentaire."));
    auto* label = new QLabel(tr("Qualité :"));
    auto* quality = new QSpinBox;
    quality->setObjectName(QStringLiteral("tiffJpegQuality"));
    quality->setRange(0, 12);
    quality->setValue(start.layout.jpegQuality);
    label->setBuddy(quality);
    jpegRow->addWidget(label);
    jpegRow->addWidget(quality);
    jpegRow->addStretch();
    compressionColumn->addLayout(jpegRow);
    QObject::connect(jpeg, &QRadioButton::toggled, quality, &QWidget::setEnabled);
    QObject::connect(jpeg, &QRadioButton::toggled, label, &QWidget::setEnabled);
    quality->setEnabled(false);
    label->setEnabled(false);
    (start.compression == img::TiffCompression::Lzw ? lzw : start.compression == img::TiffCompression::Deflate ? zip :
     start.compression == img::TiffCompression::Jpeg ? jpeg : none)->setChecked(true);
    column->addWidget(compression);

    // L'ordre des pixels de l'image fusionnée ne change pas les données des calques.
    auto* order = new QGroupBox(tr("Ordre des pixels"));
    auto* orderColumn = new QVBoxLayout(order);
    auto* orderGroup = new QButtonGroup(dlg.get());
    auto* chunky = radio(tr("Entrelacé (RVBRVB)"), "tiffInterleaved", orderGroup, orderColumn);
    auto* planar = radio(tr("Par couche (RRVVBB)"), "tiffPerChannel", orderGroup, orderColumn);
    (start.layout.planar ? planar : chunky)->setChecked(true);
    column->addWidget(order);
    auto* bytes = new QGroupBox(tr("Ordre des octets"));
    auto* bytesColumn = new QVBoxLayout(bytes);
    auto* bytesGroup = new QButtonGroup(dlg.get());
    auto* intel = radio(tr("IBM PC"), "tiffIbmPc", bytesGroup, bytesColumn);
    auto* mac = radio(tr("Macintosh"), "tiffMacintosh", bytesGroup, bytesColumn);
    (start.layout.bigEndian(imageio::tiffCanKeepLayers(doc)) ? mac : intel)->setChecked(true);
    column->addWidget(bytes);

    auto* pyramid = new QCheckBox(tr("Enregistrer la pyramide d'images"));
    pyramid->setObjectName(QStringLiteral("tiffPyramid"));
    pyramid->setChecked(start.pyramid);
    column->addWidget(pyramid);
    // Enregistrer la transparence : sans arrière-plan visible ; cochée sauf avec des couches alpha ou de ton direct
    const bool transparent = !doc.hasBackground() || !doc.layer(0).visible;
    auto* transparency = new QCheckBox(tr("Enregistrer la transparence"));
    transparency->setObjectName(QStringLiteral("tiffTransparency"));
    transparency->setEnabled(transparent);
    transparency->setChecked(transparent && doc.channels.empty());
    column->addWidget(transparency);
    const bool jpegFormat = img::supportsTiffJpeg(doc.color.format, doc.width()) && doc.channels.empty();
    const auto updateJpeg = [=] {
        const bool available = jpegFormat && !planar->isChecked() && !transparency->isChecked();
        if (!available && jpeg->isChecked()) none->setChecked(true);
        jpeg->setEnabled(available);
    };
    QObject::connect(planar, &QRadioButton::toggled, dlg.get(), updateJpeg);
    QObject::connect(transparency, &QCheckBox::toggled, dlg.get(), updateJpeg);
    updateJpeg();

    QRadioButton *layerZip = nullptr, *discard = nullptr;
    if (imageio::tiffCanKeepLayers(doc)) {
        auto* layers = new QGroupBox(tr("Compression des calques"));
        auto* layersColumn = new QVBoxLayout(layers);
        auto* layersGroup = new QButtonGroup(dlg.get());
        auto* rle = radio(tr("RLE (enregistrement plus rapide, fichiers plus volumineux)"), "tiffLayersRle", layersGroup, layersColumn);
        layerZip = radio(tr("ZIP (enregistrement plus lent, fichiers plus petits)"), "tiffLayersZip", layersGroup, layersColumn);
        discard = new QRadioButton(tr("Supprimer les calques et enregistrer une copie"));
        discard->setObjectName(QStringLiteral("tiffDiscardLayers"));
        (options.tiffLayerZip ? layerZip : rle)->setChecked(true);
        layersGroup->addButton(discard);
        layersColumn->addWidget(discard);
        column->addWidget(layers);
    }

    if (discard) {
        auto* note = new QLabel(tr("Conserver les calques augmente la taille du fichier."));
        note->setWordWrap(true);
        column->addWidget(note);
    }
    if (!finish(dlg.get(), column)) return false;
    options.tiff = lzw->isChecked() ? img::TiffCompression::Lzw : zip->isChecked() ? img::TiffCompression::Deflate :
                   jpeg->isChecked() ? img::TiffCompression::Jpeg : img::TiffCompression::None;
    options.tiffLayers = discard && !discard->isChecked();
    options.tiffLayerZip = layerZip && layerZip->isChecked();
    options.tiffPyramid = pyramid->isChecked();
    options.tiffTransparency = transparent ? std::optional<bool>(transparency->isChecked()) : std::nullopt;
    options.tiffLayout = {planar->isChecked(), mac->isChecked() ? img::TiffByteOrder::Macintosh : img::TiffByteOrder::Intel, quality->value()};
    tiffRemembered() = {options.tiff, options.tiffPyramid, options.tiffLayout};
    return true;
}

// ---------------------------------------------------------------- Options Targa

bool askTarga(QWidget* parent, const img::Document& doc, imageio::WriteOptions& options)
{
    QVBoxLayout* column = nullptr;
    std::unique_ptr<QDialog> dlg(makeDialog(parent, tr("Options Targa"), column));
    auto* resolution = new QGroupBox(tr("Résolution"));
    auto* resolutionColumn = new QVBoxLayout(resolution);
    auto* group = new QButtonGroup(dlg.get());
    auto* bits16 = radio(tr("16 bits/pixel"), "tgaBits16", group, resolutionColumn);
    bits16->setToolTip(tr("5 bits par couleur, sans couche alpha."));
    QRadioButton* bits24 = radio(tr("24 bits/pixel"), "tgaBits24", group, resolutionColumn);
    QRadioButton* bits32 = radio(tr("32 bits/pixel"), "tgaBits32", group, resolutionColumn);
    (img::tgaDefaultBits(doc) == 32 ? bits32 : bits24)->setChecked(true);
    column->addWidget(resolution);
    auto* rle = new QCheckBox(tr("Compresser (RLE)"));
    rle->setObjectName(QStringLiteral("tgaRle"));
    rle->setChecked(true);
    column->addWidget(rle);
    if (!finish(dlg.get(), column)) return false;
    options.raster.tgaBits = bits32->isChecked() ? 32 : bits16->isChecked() ? 16 : 24;
    options.raster.tgaRle = rle->isChecked();
    return true;
}

// ---------------------------------------------------------------- Options DDS

bool askDds(QWidget* parent, const img::Document& doc, imageio::WriteOptions& options)
{
    QVBoxLayout* column = nullptr;
    std::unique_ptr<QDialog> dlg(makeDialog(parent, tr("Options DDS"), column));
    column->setSizeConstraint(QLayout::SetFixedSize);
    // BC4 et BC5 complètent les formats de PhotoCraft.
    auto* compression = new QGroupBox(tr("Compression"));
    auto* compressionColumn = new QVBoxLayout(compression);
    auto* group = new QButtonGroup(dlg.get());
    radio(tr("Sans"), "ddsNone", group, compressionColumn)->setChecked(true);
    QRadioButton* bc1 = radio(QStringLiteral("BC1 / DXT1"), "ddsBc1", group, compressionColumn);
    QRadioButton* bc2 = radio(QStringLiteral("BC2 / DXT3"), "ddsBc2", group, compressionColumn);
    QRadioButton* bc3 = radio(QStringLiteral("BC3 / DXT5"), "ddsBc3", group, compressionColumn);
    auto* bc4 = radio(tr("BC4 (niveaux de gris)"), "ddsBc4", group, compressionColumn);
    auto* bc5 = radio(tr("BC5 (rouge et vert)"), "ddsBc5", group, compressionColumn);
    column->addWidget(compression);
    auto* label = new QLabel(tr("Source de l’alpha :"));
    auto* source = new QComboBox;
    source->setObjectName(QStringLiteral("ddsAlpha"));
    source->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source->setMinimumContentsLength(24);
    source->addItem(tr("Transparence des calques"));
    for (const auto& channel : doc.channels) {
        if (channel.quickMask || channel.spot) continue;
        source->addItem(channel.name.empty() ? tr("Alpha %1").arg(source->count()) : QString::fromStdString(channel.name));
    }
    if (source->count() == 2 && doc.color.format.colors() != 1) source->setCurrentIndex(1);
    label->setBuddy(source);
    column->addWidget(label);
    column->addWidget(source);
    auto* note = new QLabel;
    note->setObjectName(QStringLiteral("ddsAlphaNote"));
    note->setWordWrap(true);
    note->setMinimumWidth(280);
    column->addWidget(note);
    const auto refresh = [=, dialog = dlg.get()] {
        const bool alpha = !bc4->isChecked() && !bc5->isChecked();
        label->setEnabled(alpha);
        source->setEnabled(alpha && source->count() > 1);
        if (!alpha) note->setText(tr("BC4 et BC5 ne conservent pas la transparence."));
        else if (bc1->isChecked()) note->setText(tr("BC1 rend les pixels opaques ou transparents au seuil de 50 %."));
        else if (bc2->isChecked()) note->setText(tr("BC2 conserve 16 niveaux d’opacité."));
        else if (bc3->isChecked()) note->setText(tr("BC3 compresse les niveaux d’opacité par blocs de 4 × 4 pixels."));
        else note->setText(tr("Sans compression, l’alpha est enregistré sur 8 bits."));
        if (alpha && source->currentIndex() > 0)
            note->setText(note->text() + QLatin1Char(' ') + tr("L’image est posée sur du blanc avant d’appliquer la couche alpha."));
        note->setMinimumHeight(note->heightForWidth(note->minimumWidth()));
        dialog->adjustSize();
    };
    QObject::connect(group, &QButtonGroup::buttonToggled, dlg.get(), [refresh](QAbstractButton*, bool checked) { if (checked) refresh(); });
    QObject::connect(source, &QComboBox::currentIndexChanged, dlg.get(), refresh);
    refresh();
    auto* mipmaps = new QCheckBox(tr("Générer les mipmaps"));
    mipmaps->setObjectName(QStringLiteral("ddsMipmaps"));
    column->addWidget(mipmaps);
    if (!finish(dlg.get(), column)) return false;
    using C = img::DdsCompression;
    const auto kind = bc1->isChecked() ? C::Bc1 : bc2->isChecked() ? C::Bc2 : bc3->isChecked() ? C::Bc3 :
                      bc4->isChecked() ? C::Bc4 : bc5->isChecked() ? C::Bc5 : C::None;
    options.raster.dds = {kind, mipmaps->isChecked()};
    options.raster.ddsAlpha = source->currentIndex();
    return true;
}

} // namespace

Kind kindFor(const img::Document& doc, const QString& suffix)
{
    const QString s = suffix.toLower();
    if (isJpegSuffix(s)) return Kind::Jpeg;
    if (s == QLatin1String("avif")) return Kind::Avif;
    if (s == QLatin1String("jp2")) return Kind::Jp2;
    if (s == QLatin1String("jxl")) return Kind::Jxl;
    if (s == QLatin1String("pdf")) return Kind::Pdf;
    if (s == QLatin1String("tif") || s == QLatin1String("tiff")) return Kind::Tiff;
    const img::RasterFormat raster = img::rasterFormatForSuffix(s.toStdString());
    if (raster == img::RasterFormat::Dds) return Kind::Dds;
    const img::ColorMode mode = doc.color.format.mode;
    if (raster == img::RasterFormat::Targa && mode != img::ColorMode::Grayscale && mode != img::ColorMode::Bitmap) return Kind::Targa;
    return Kind::None;
}

static bool isPsdSuffix(const QString& suffix)
{
    return suffix.compare(QLatin1String("psd"), Qt::CaseInsensitive) == 0 || suffix.compare(QLatin1String("psb"), Qt::CaseInsensitive) == 0;
}

// Une couche que « Couches alpha » décochée laisse, dans un fichier qui les garde avec les calques
static bool dropsAlpha(const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options)
{
    const bool layeredTiff = kindFor(doc, suffix) == Kind::Tiff && options.tiffLayers && imageio::tiffCanKeepLayers(doc);
    return (isPsdSuffix(suffix) || layeredTiff) && std::ranges::any_of(doc.channels, [](const img::AlphaChannel& c) { return !c.spot; });
}

bool askCopy(QWidget* parent, const img::Document& doc, const QString& suffix, imageio::WriteOptions& options)
{
    const bool layered = isPsdSuffix(suffix) && (doc.layerCount() > 1 || (doc.layerCount() == 1 && !doc.layer(0).background));
    const bool alpha = dropsAlpha(doc, suffix, options);
    if (!layered && !alpha) return true;
    QVBoxLayout* column = nullptr;
    std::unique_ptr<QDialog> dlg(makeDialog(parent, tr("Enregistrer une copie"), column));
    const auto box = [&](const QString& text, const char* name, bool enabled) {
        auto* b = new QCheckBox(text);
        b->setObjectName(QLatin1String(name));
        b->setChecked(enabled);
        b->setEnabled(enabled);
        column->addWidget(b);
        return b;
    };
    QCheckBox* layers = isPsdSuffix(suffix) ? box(tr("Calques"), "copyLayers", layered) : nullptr;
    QCheckBox* channels = box(tr("Couches alpha"), "copyAlpha", alpha);
    if (layers) layers->setToolTip(tr("Décoché : la copie n'a qu'un calque, l'image aplatie."));
    channels->setToolTip(tr("Décoché : la copie n'a ni les couches alpha ni le mode Masque ; les tons directs restent."));
    if (!finish(dlg.get(), column)) return false;
    options.copyLayers = !layers || !layered || layers->isChecked();
    options.copyAlpha = !alpha || channels->isChecked();
    return true;
}

std::optional<img::Document> copyOf(const img::Document& doc, const QString& suffix, const imageio::WriteOptions& options)
{
    const bool flat = !options.copyLayers && doc.layerCount() > 0 && isPsdSuffix(suffix);
    const bool drop = !options.copyAlpha && dropsAlpha(doc, suffix, options);
    if (!flat && !drop) return std::nullopt;
    img::Document copy = doc;
    if (flat) copy.flatten(tr("Arrière-plan").toStdString(), true);
    if (drop) std::erase_if(copy.channels, [](const img::AlphaChannel& c) { return !c.spot; });
    return copy;
}

JpegStart jpegStart(const img::Document& doc, int fallbackPercent)
{
    JpegStart start;
    start.ownPercent = doc.sourceJpegQuality;
    const QSettings settings;
    bool ok = false;
    const int remembered = settings.value(QStringLiteral("saveOptions/jpegQuality")).toInt(&ok);
    start.quality = start.ownPercent ? img::jpegQualityStep(start.ownPercent) : ok && remembered >= 0 && remembered <= 12 ? remembered : img::jpegQualityStep(fallbackPercent);
    const QString format = settings.value(QStringLiteral("saveOptions/jpegFormat")).toString();
    start.format = format == QLatin1String("optimized") ? imageio::JpegFormat::Optimized : format == QLatin1String("progressive") ? imageio::JpegFormat::Progressive : imageio::JpegFormat::Baseline;
    return start;
}

bool ask(QWidget* parent, const img::Document& doc, const QString& suffix, int fallbackPercent, imageio::WriteOptions& options,
         QColor foreground, QColor background)
{
    const Kind kind = kindFor(doc, suffix);
    switch (kind) {
    case Kind::Jpeg: return askJpeg(parent, doc, fallbackPercent, options, foreground, background);
    case Kind::Avif:
    case Kind::Jp2:
    case Kind::Jxl: return askQuality(parent, doc, kind, fallbackPercent, options);
    case Kind::Tiff: return askTiff(parent, doc, options);
    case Kind::Targa: return askTarga(parent, doc, options);
    case Kind::Dds: return askDds(parent, doc, options);
    case Kind::Pdf: return pdfoptions::ask(parent, doc, options.pdfX);
    case Kind::None: break;
    }
    return true;
}

template <typename Stream, typename Options> static void exchange(Stream& s, Options& o)
{
    const auto one = [&](auto& field) {
        using Field = std::remove_cvref_t<decltype(field)>;
        qint32 v = 0;
        if constexpr (std::is_same_v<Stream, QDataStream> && std::is_const_v<Options>) s << static_cast<qint32>(field);
        else {
            s >> v;
            field = static_cast<Field>(v);
        }
    };
    qint32 transparency = o.tiffTransparency ? *o.tiffTransparency : -1;
    one(o.quality), one(o.jpegFormat), one(o.jpegScans), one(o.jpegMatte.r), one(o.jpegMatte.g), one(o.jpegMatte.b), one(o.jpegMatte.a);
    one(o.tiff), one(o.tiffLayers), one(o.tiffLayerZip), one(o.tiffPyramid), one(o.tiffLayout.planar), one(o.tiffLayout.byteOrder), one(o.tiffLayout.jpegQuality);
    one(o.raster.tgaBits), one(o.raster.tgaRle), one(o.raster.dds.compression), one(o.raster.dds.mipmaps), one(o.raster.ddsAlpha);
    one(o.embed), one(o.jp2Quality), one(o.jxlQuality);
    if constexpr (std::is_const_v<Options>) s << transparency;
    else {
        s >> transparency;
        o.tiffTransparency = transparency < 0 ? std::nullopt : std::optional(transparency != 0);
    }
}

static QByteArray packed(const imageio::WriteOptions& options)
{
    QByteArray bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    exchange(out, options);
    return bytes;
}

QString answers(imageio::WriteOptions options, bool jpeg)
{
    const imageio::WriteOptions usual;
    if (jpeg) options.quality = usual.quality;
    const QByteArray bytes = packed(options);
    const QString own = bytes == packed(usual) ? QString() : QString::fromLatin1(qCompress(bytes).toBase64());
    // La norme d'un PDF, à la suite d'un « ! »
    return options.pdfX ? own + QLatin1Char('!') + QString::fromLatin1(pdfoptions::toText(*options.pdfX).toUtf8().toBase64()) : own;
}

bool setAnswers(imageio::WriteOptions& options, const QString& text)
{
    if (const qsizetype at = text.indexOf(QLatin1Char('!')); at >= 0) {
        const auto pdf = pdfoptions::fromText(QString::fromUtf8(QByteArray::fromBase64(text.mid(at + 1).toLatin1())));
        if (!pdf || (at > 0 && !setAnswers(options, text.left(at)))) return false;
        options.pdfX = pdf;
        return true;
    }
    const QByteArray bytes = qUncompress(QByteArray::fromBase64(text.toLatin1()));
    if (bytes.size() != packed(options).size()) return false;
    QDataStream in(bytes);
    imageio::WriteOptions read = options;
    exchange(in, read);
    const auto within = [](int v, int low, int high) { return v >= low && v <= high; };
    if (in.status() != QDataStream::Ok || !within(read.quality, 1, 100) || !within(static_cast<int>(read.jpegFormat), 0, 2) || !within(read.jpegScans, 3, 5) ||
        !within(static_cast<int>(read.tiff), 0, static_cast<int>(img::TiffCompression::Jpeg)) || !within(static_cast<int>(read.tiffLayout.byteOrder), 0, 2) ||
        !within(read.tiffLayout.jpegQuality, 0, 12) || !within(read.raster.tgaBits, 0, 32) || !within(static_cast<int>(read.raster.dds.compression), 0, 16) ||
        !within(read.raster.ddsAlpha, -1, 1000) || !within(read.jp2Quality, 1, 100) || !within(read.jxlQuality, 1, 100))
        return false;
    options = read;
    return true;
}

} // namespace saveoptions

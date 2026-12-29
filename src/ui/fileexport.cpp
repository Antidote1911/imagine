#include "fileexport.h"

#include "core/document.h"
#include "core/webexport.h"
#include "exportdialog.h"
#include "filebands.h"
#include "imageio.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QPainter>
#include <QSaveFile>
#include <QSettings>

namespace fileexport {

FormatFields::FormatFields(QFormLayout* form, const QString& key, const QString& prefix) : key_(key)
{
    QSettings settings;
    type = new QComboBox;
    type->setObjectName(prefix + QStringLiteral("Type"));
    const std::pair<const char*, const char*> types[] = {{"BMP", "bmp"}, {"JPEG", "jpg"}, {"PDF", "pdf"}, {"PSD", "psd"},
                                                         {"Targa", "tga"}, {"TIFF", "tif"}, {"PNG-8", "png8"}, {"PNG-24", "png"}};
    for (const auto& [label, code] : types) type->addItem(QLatin1String(label), QLatin1String(code));
    const int selected = type->findData(settings.value(key + QStringLiteral("Type"), QStringLiteral("png")).toString());
    type->setCurrentIndex(selected >= 0 ? selected : type->findData(QStringLiteral("png")));
    icc = new QCheckBox(QObject::tr("Inclure le profil ICC"));
    icc->setObjectName(prefix + QStringLiteral("Icc"));
    icc->setChecked(settings.value(key + QStringLiteral("Icc"), true).toBool());
    transparency_ = new QCheckBox(QObject::tr("Transparence"));
    transparency_->setObjectName(prefix + QStringLiteral("PngTransparency"));
    transparency_->setChecked(settings.value(key + QStringLiteral("PngTransparency"), true).toBool());
    interlaced_ = new QCheckBox(QObject::tr("Entrelacé"));
    interlaced_->setObjectName(prefix + QStringLiteral("PngInterlaced"));
    interlaced_->setChecked(settings.value(key + QStringLiteral("PngInterlaced"), false).toBool());
    transparency24_ = new QCheckBox(QObject::tr("Transparence"));
    transparency24_->setObjectName(prefix + QStringLiteral("Png24Transparency"));
    transparency24_->setChecked(settings.value(key + QStringLiteral("Png24Transparency"), true).toBool());
    interlaced24_ = new QCheckBox(QObject::tr("Entrelacé"));
    interlaced24_->setObjectName(prefix + QStringLiteral("Png24Interlaced"));
    interlaced24_->setChecked(settings.value(key + QStringLiteral("Png24Interlaced"), false).toBool());
    bits_ = new QComboBox;
    bits_->setObjectName(prefix + QStringLiteral("TgaBits"));
    bits_->addItem(QObject::tr("24 bits (fond blanc)"), 24);
    bits_->addItem(QObject::tr("32 bits (avec transparence)"), 32);
    bits_->setCurrentIndex(settings.value(key + QStringLiteral("TgaBits"), 32).toInt() == 24 ? 0 : 1);
    bmpBits_ = new QComboBox;
    bmpBits_->setObjectName(prefix + QStringLiteral("BmpBits"));
    bmpBits_->addItem(QObject::tr("24 bits (fond blanc)"), 24);
    bmpBits_->addItem(QObject::tr("32 bits (avec transparence)"), 32);
    bmpBits_->setCurrentIndex(settings.value(key + QStringLiteral("BmpBits"), 24).toInt() == 32 ? 1 : 0);
    form->addRow(QObject::tr("Type de fichier :"), type);
    form->addRow(QString(), icc);
    form->addRow(QString(), transparency_);
    form->addRow(QString(), interlaced_);
    form->addRow(QString(), transparency24_);
    form->addRow(QString(), interlaced24_);
    form->addRow(QObject::tr("Profondeur Targa :"), bits_);
    form->addRow(QObject::tr("Profondeur BMP :"), bmpBits_);
    const auto sync = [*this, form] {
        const QString format = type->currentData().toString();
        icc->setEnabled(format != QLatin1String("tga") && format != QLatin1String("bmp"));
        form->setRowVisible(transparency_, format == QLatin1String("png8"));
        form->setRowVisible(interlaced_, format == QLatin1String("png8"));
        form->setRowVisible(transparency24_, format == QLatin1String("png"));
        form->setRowVisible(interlaced24_, format == QLatin1String("png"));
        form->setRowVisible(bits_, format == QLatin1String("tga"));
        form->setRowVisible(bmpBits_, format == QLatin1String("bmp"));
        // À l'apparition de lignes, réserver aussi la hauteur du texte d'aide replié sur plusieurs lignes.
        if (auto* dialog = form->parentWidget(); dialog && dialog->isVisible()) {
            const int height = form->totalHeightForWidth(dialog->width());
            if (height > dialog->height()) dialog->resize(dialog->width(), height);
        }
    };
    QObject::connect(type, &QComboBox::currentIndexChanged, form, sync);
    sync();
}

Options FormatFields::save() const
{
    Options options;
    options.transparency = transparency_->isChecked();
    options.interlaced = interlaced_->isChecked();
    options.transparency24 = transparency24_->isChecked();
    options.interlaced24 = interlaced24_->isChecked();
    options.tgaBits = bits_->currentData().toInt();
    options.bmpBits = bmpBits_->currentData().toInt();
    QSettings settings;
    settings.setValue(key_ + QStringLiteral("Type"), type->currentData());
    settings.setValue(key_ + QStringLiteral("Icc"), icc->isChecked());
    settings.setValue(key_ + QStringLiteral("PngTransparency"), options.transparency);
    settings.setValue(key_ + QStringLiteral("PngInterlaced"), options.interlaced);
    settings.setValue(key_ + QStringLiteral("Png24Transparency"), options.transparency24);
    settings.setValue(key_ + QStringLiteral("Png24Interlaced"), options.interlaced24);
    settings.setValue(key_ + QStringLiteral("TgaBits"), options.tgaBits);
    settings.setValue(key_ + QStringLiteral("BmpBits"), options.bmpBits);
    return options;
}

QString suffix(const QString& format) { return format == QLatin1String("png8") ? QStringLiteral("png") : format; }

namespace {

QByteArray indexedPng(QImage image, const img::Document& doc, bool embed, const Options& options, QString& error)
{
    auto profile = imageio::shownProfile(doc);
    // Couleurs indexées : la table du document et l'entrée de chaque pixel
    std::optional<img::web::Indexed> kept;
    if (doc.color.format.mode == img::ColorMode::Indexed) {
        if (!options.transparency && image.hasAlphaChannel()) {
            QImage opaque(image.size(), QImage::Format_RGBA8888_Premultiplied);
            opaque.fill(Qt::white);
            QPainter(&opaque).drawImage(0, 0, image);
            image = opaque;
        }
        const bool whole = image.width() == doc.width() && image.height() == doc.height();
        kept = documentEntries(image, doc.color, whole ? std::optional(QPoint()) : std::nullopt, embed ? nullptr : profile);
    }
    // Une palette PNG porte des couleurs RVB, même pour une source en niveaux de gris.
    if (!embed || (profile && profile->space() == img::IccSpace::Gray)) {
        imageio::convertToSrgb(image, profile);
        profile = nullptr;
    }
    img::web::Settings s;
    s.format = img::web::Format::Png8;
    s.transparency = options.transparency;
    if (!kept) {
        std::string why;
        const auto pixels = imageio::rgbaFloats(image);
        if (pixels.empty()) {
            error = QObject::tr("Image trop grande.");
            return {};
        }
        kept = img::web::reduce(pixels, image.width(), s, {}, {}, &why);
        if (kept->palette.empty()) {
            error = QString::fromStdString(why);
            return {};
        }
    }
    const img::web::Indexed& reduced = *kept;
    img::web::PngExtras extras;
    extras.dpi = doc.resolution;
    if (embed) extras.icc = (profile ? profile : img::IccProfile::builtin("srgb"))->bytes();
    const auto data = img::web::encodeIndexedPng(image.width(), image.height(), reduced.indices, reduced.palette, reduced.transparent, options.interlaced, extras);
    return QByteArray(reinterpret_cast<const char*>(data.data()), qsizetype(data.size()));
}

// PNG-24 entrelacé : l'écriture par bandes ne sait pas le faire
QByteArray interlacedPng(QImage image, const img::Document& doc, bool embed)
{
    auto profile = imageio::shownProfile(doc);
    if (!embed || (profile && profile->space() != img::IccSpace::Rgb)) {
        imageio::convertToSrgb(image, profile);
        profile = nullptr;
    }
    const int channels = image.hasAlphaChannel() ? 4 : 3;
    image = image.convertToFormat(channels == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888);
    if (image.isNull()) return {};
    const auto row = static_cast<size_t>(image.width()) * channels;
    std::vector<uint8_t> px;
    px.reserve(row * image.height());
    for (int y = 0; y < image.height(); ++y) px.insert(px.end(), image.constScanLine(y), image.constScanLine(y) + row);
    img::web::PngExtras extras;
    extras.dpi = doc.resolution;
    if (embed) extras.icc = (profile ? profile : img::IccProfile::builtin("srgb"))->bytes();
    const auto data = img::web::encodePng(image.width(), image.height(), channels, px, true, extras);
    return QByteArray(reinterpret_cast<const char*>(data.data()), qsizetype(data.size()));
}

// BMP de 32 bits, avec sa transparence (en-tête V4 : Qt n'écrit que 24 bits)
QByteArray bmp32(QImage image, double resolution)
{
    image = image.convertToFormat(QImage::Format_RGBA8888);
    if (image.isNull()) return {};
    const uint64_t pixels = uint64_t(image.width()) * uint64_t(image.height()) * 4;
    if (pixels > 0x7fffff00u) return {};
    QByteArray out;
    out.reserve(qsizetype(122 + pixels));
    const auto le = [&out](uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out.append(char(v >> (8 * i)));
    };
    const auto perMeter = static_cast<uint32_t>(std::lround(resolution / 0.0254));
    out.append("BM");
    le(uint32_t(122 + pixels), 4);
    le(0, 4);
    le(122, 4);
    le(108, 4);
    le(uint32_t(image.width()), 4);
    le(uint32_t(image.height()), 4); // de bas en haut
    le(1, 2);
    le(32, 2);
    le(3, 4); // masques de couleur
    le(uint32_t(pixels), 4);
    le(perMeter, 4);
    le(perMeter, 4);
    le(0, 4);
    le(0, 4);
    for (const uint32_t mask : {0x00ff0000u, 0x0000ff00u, 0x000000ffu, 0xff000000u, 0x73524742u}) le(mask, 4); // puis « sRGB »
    out.append(QByteArray(48, '\0')); // coordonnées et gammas, inutiles en sRVB
    for (int y = image.height() - 1; y >= 0; --y) {
        const uchar* p = image.constScanLine(y);
        for (int x = 0; x < image.width(); ++x, p += 4) {
            const char px[] = {char(p[2]), char(p[1]), char(p[0]), char(p[3])};
            out.append(px, 4);
        }
    }
    return out;
}

} // namespace

bool write(const img::Document& doc, QImage image, const QString& path, const QString& format,
           imageio::WriteOptions settings, const Options& options, QString* error)
{
    // Comme en PNG-24, le rendu RVB d'un document CMJN ne porte pas le profil des encres.
    if (suffix(format) == QLatin1String("png") && doc.color.format.mode == img::ColorMode::Cmyk) settings.embed = false;
    QString why;
    QByteArray bytes;
    if (image.isNull()) why = QObject::tr("Image trop grande.");
    else if (format == QLatin1String("png8")) bytes = indexedPng(std::move(image), doc, settings.embed, options, why);
    else {
        auto profile = imageio::shownProfile(doc);
        if (format == QLatin1String("png") && !options.transparency24) { // posé sur du blanc, sans couche alpha
            QImage opaque(image.size(), QImage::Format_RGB888);
            opaque.fill(Qt::white);
            QPainter(&opaque).drawImage(0, 0, image);
            image = std::move(opaque);
        }
        if (format == QLatin1String("bmp") && options.bmpBits == 32) {
            imageio::convertToSrgb(image, profile);
            bytes = bmp32(std::move(image), doc.resolution);
            if (bytes.isEmpty()) why = QObject::tr("Image trop grande.");
        } else if (format == QLatin1String("png") && options.interlaced24) {
            bytes = interlacedPng(std::move(image), doc, settings.embed);
            if (bytes.isEmpty()) why = QObject::tr("Image trop grande.");
        }
        if (format == QLatin1String("tga")) {
            imageio::convertToSrgb(image, profile);
            profile = nullptr;
            settings.raster.tgaBits = options.tgaBits;
        }
        if (bytes.isEmpty() && why.isEmpty()) {
            image.setDotsPerMeterX(static_cast<int>(std::lround(doc.resolution / 0.0254))); // la résolution du document reste (PhotoCraft #10105)
            image.setDotsPerMeterY(image.dotsPerMeterX());
            bytes = imageio::writeImage(image, profile, format, settings, why);
        }
    }
    QSaveFile out(path);
    if (!bytes.isEmpty() && out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) {
        filebands::exported(path);
        return true;
    }
    if (error) *error = QObject::tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(path).fileName(), bytes.isEmpty() ? why : out.errorString());
    return false;
}

} // namespace fileexport

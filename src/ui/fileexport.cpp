#include "fileexport.h"

#include "core/document.h"
#include "core/webexport.h"
#include "exportdialog.h"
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
    bits_ = new QComboBox;
    bits_->setObjectName(prefix + QStringLiteral("TgaBits"));
    bits_->addItem(QObject::tr("24 bits (fond blanc)"), 24);
    bits_->addItem(QObject::tr("32 bits (avec transparence)"), 32);
    bits_->setCurrentIndex(settings.value(key + QStringLiteral("TgaBits"), 32).toInt() == 24 ? 0 : 1);
    form->addRow(QObject::tr("Type de fichier :"), type);
    form->addRow(QString(), icc);
    form->addRow(QString(), transparency_);
    form->addRow(QString(), interlaced_);
    form->addRow(QObject::tr("Profondeur Targa :"), bits_);
    const auto sync = [*this, form] {
        const QString format = type->currentData().toString();
        icc->setEnabled(format != QLatin1String("pdf") && format != QLatin1String("tga") && format != QLatin1String("bmp"));
        form->setRowVisible(transparency_, format == QLatin1String("png8"));
        form->setRowVisible(interlaced_, format == QLatin1String("png8"));
        form->setRowVisible(bits_, format == QLatin1String("tga"));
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
    const Options options{transparency_->isChecked(), interlaced_->isChecked(), bits_->currentData().toInt()};
    QSettings settings;
    settings.setValue(key_ + QStringLiteral("Type"), type->currentData());
    settings.setValue(key_ + QStringLiteral("Icc"), icc->isChecked());
    settings.setValue(key_ + QStringLiteral("PngTransparency"), options.transparency);
    settings.setValue(key_ + QStringLiteral("PngInterlaced"), options.interlaced);
    settings.setValue(key_ + QStringLiteral("TgaBits"), options.tgaBits);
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
        if (format == QLatin1String("tga")) {
            imageio::convertToSrgb(image, profile);
            profile = nullptr;
            settings.raster.tgaBits = options.tgaBits;
        }
        image.setDotsPerMeterX(static_cast<int>(std::lround(doc.resolution / 0.0254))); // la résolution du document reste (PhotoCraft #10105)
        image.setDotsPerMeterY(image.dotsPerMeterX());
        bytes = imageio::writeImage(image, profile, format, settings, why);
    }
    QSaveFile out(path);
    if (!bytes.isEmpty() && out.open(QIODevice::WriteOnly) && out.write(bytes) == bytes.size() && out.commit()) return true;
    if (error) *error = QObject::tr("« %1 » n'a pas pu être exporté :\n%2").arg(QFileInfo(path).fileName(), bytes.isEmpty() ? why : out.errorString());
    return false;
}

} // namespace fileexport

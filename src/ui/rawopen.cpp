#include "rawopen.h"
#include "camerarawdialog.h"
#include "core/colormode.h"
#include "core/geometry.h"
#include "core/smartobject.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QCoreApplication>

namespace rawio
{
namespace
{

constexpr const char* spaces[] = {"prophoto-compat", "srgb", "adobe-rgb-compat", "display-p3", "rec2020", "lab-d50"};
}
Defaults Defaults::load()
{
    Defaults d;
    QSettings s;
    s.beginGroup("rawDefaults");
    const auto profile = s.value("profile", d.profile).toString();
    if (std::ranges::any_of(spaces, [&](const char* v) { return profile == QLatin1String(v); })) d.profile = profile;
    d.method = img::RawDemosaic(std::clamp(s.value("method", 0).toInt(), 0, 2));
    d.depth = s.value("depth", 16).toInt() == 8 ? 8 : 16;
    d.resolution = std::clamp(s.value("resolution", 300).toInt(), 1, 999);
    d.sharpen = std::clamp(s.value("sharpen", 0).toInt(), 0, 3);
    d.amount = std::clamp(s.value("amount", 1).toInt(), 0, 2);
    d.cm = s.value("cm", false).toBool();
    d.interactive = s.value("interactive", true).toBool();
    d.autoTone = s.value("autoTone", false).toBool();
    d.readXmp = s.value("readXmp", true).toBool();
    d.smart = s.value("smart", false).toBool();
    return d;
}
void Defaults::save() const
{
    QSettings s;
    s.beginGroup("rawDefaults");
    s.setValue("profile", profile);
    s.setValue("method", int(method));
    s.setValue("depth", depth);
    s.setValue("resolution", resolution);
    s.setValue("cm", cm);
    s.setValue("sharpen", sharpen);
    s.setValue("amount", amount);
    s.setValue("interactive", interactive);
    s.setValue("autoTone", autoTone);
    s.setValue("readXmp", readXmp);
    s.setValue("smart", smart);
}

void preferences(QWidget* parent)
{
    Defaults d = Defaults::load();
    QDialog dlg(parent);
    dlg.setObjectName("rawDefaults");
    dlg.setWindowTitle(QCoreApplication::translate("RawOpen", "Paramètres RAW par défaut"));
    auto* layout = new QFormLayout(&dlg);
    auto combo = [&](const QString& name, const QString& label, const QStringList& items, int which) {
        auto* box = new QComboBox;
        box->setObjectName(name);
        box->addItems(items);
        box->setCurrentIndex(which);
        layout->addRow(label, box);
        return box;
    };
    auto* profile = combo("rawProfile", QCoreApplication::translate("RawOpen", "Espace colorimétrique"),
                          {"ProPhoto RGB", "sRGB", "Adobe RGB", "Display P3", "Rec. 2020", "Lab D50"}, 0);
    for (int i = 0; i < profile->count(); ++i)
        if (d.profile == QLatin1String(spaces[i])) profile->setCurrentIndex(i);
    auto* depth =
        combo("rawDepth", QCoreApplication::translate("RawOpen", "Profondeur"),
              {QCoreApplication::translate("RawOpen", "8 bits/couche"), QCoreApplication::translate("RawOpen", "16 bits/couche")}, d.depth == 16);
    auto* resolution = new QSpinBox;
    resolution->setObjectName("rawResolution");
    resolution->setRange(1, 999);
    resolution->setValue(d.resolution);
    auto* unit = new QComboBox;
    unit->addItems({QCoreApplication::translate("RawOpen", "pixels/pouce"), QCoreApplication::translate("RawOpen", "pixels/cm")});
    unit->setCurrentIndex(d.cm);
    auto* row = new QHBoxLayout;
    row->addWidget(resolution);
    row->addWidget(unit);
    layout->addRow(QCoreApplication::translate("RawOpen", "Résolution"), row);
    auto* method = combo("rawMethod", QCoreApplication::translate("RawOpen", "Dématriçage"),
                         {"AHD", "Malvar–He–Cutler", QCoreApplication::translate("RawOpen", "Bilinéaire")}, int(d.method));
    auto* sharpen = combo("rawSharpen", QCoreApplication::translate("RawOpen", "Netteté de sortie"),
                          {QCoreApplication::translate("RawOpen", "Aucune"), QCoreApplication::translate("RawOpen", "Écran"),
                           QCoreApplication::translate("RawOpen", "Papier mat"), QCoreApplication::translate("RawOpen", "Papier brillant")},
                          d.sharpen);
    auto* amount = combo("rawAmount", QCoreApplication::translate("RawOpen", "Gain"),
                         {QCoreApplication::translate("RawOpen", "Faible"), QCoreApplication::translate("RawOpen", "Standard"),
                          QCoreApplication::translate("RawOpen", "Élevé")},
                         d.amount);
    amount->setEnabled(d.sharpen != 0);
    QObject::connect(sharpen, &QComboBox::currentIndexChanged, amount, [amount](int i) { amount->setEnabled(i != 0); });
    auto check = [&](const QString& name, const QString& label, bool on) {
        auto* box = new QCheckBox(label);
        box->setObjectName(name);
        box->setChecked(on);
        layout->addRow(box);
        return box;
    };
    auto* interactive = check("rawInteractive", QCoreApplication::translate("RawOpen", "Ouvrir dans Camera Raw"), d.interactive);
    auto* autoTone =
        check("rawAuto", QCoreApplication::translate("RawOpen", "Appliquer les tonalités automatiques en l’absence de réglages"), d.autoTone);
    auto* xmp = check("rawXmp", QCoreApplication::translate("RawOpen", "Lire le fichier .xmp associé"), d.readXmp);
    auto* smart = check("rawSmart", QCoreApplication::translate("RawOpen", "Ouvrir en tant qu’objet dynamique"), d.smart);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    layout->addRow(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    d.profile = QLatin1String(spaces[profile->currentIndex()]);
    d.method = img::RawDemosaic(method->currentIndex());
    d.depth = depth->currentIndex() == 1 ? 16 : 8;
    d.resolution = resolution->value();
    d.cm = unit->currentIndex() == 1;
    d.sharpen = sharpen->currentIndex();
    d.amount = amount->currentIndex();
    d.interactive = interactive->isChecked();
    d.autoTone = autoTone->isChecked();
    d.readXmp = xmp->isChecked();
    d.smart = smart->isChecked();
    d.save();
}

bool matches(const QString& path, const QByteArray& format, const QByteArray& data)
{
    if (!format.isEmpty()) return img::rawSuffix(format.toLower().toStdString());
    // Un JPEG complet renommé .dng garde sa nature, même si son EXIF contient la balise DNGVersion.
    if (data.startsWith("\xff\xd8\xff")) return false;
    return img::rawSignature({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())}) ||
           img::rawSuffix(QFileInfo(path).suffix().toLower().toStdString());
}

static bool develop(const QString& path, std::span<const uint8_t> bytes, img::Document& doc, QString& error, QStringList* notes,
                    QWidget* parent, const Defaults& defaults, img::RawSource& source, const img::Document* previous = nullptr, const Recipe* recipe = nullptr)
{
    error.clear();
    const auto warn = [&](const QString& text) {
        if (notes) notes->append(text);
    };
    img::FlatImage flat;
    std::string why;
    if (!img::decodeRaw(bytes, flat, source.method, why)) {
        error = QString::fromStdString(why);
        return false;
    }
    flat.dpi = previous ? previous->resolution : defaults.resolution * (defaults.cm ? 2.54 : 1.);
    img::Document result = img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), Session::tr("Calque 0").toStdString());
    flat = {};
    auto& settings = source.settings;
    bool prior = previous || recipe;
    if (recipe) {
        settings = recipe->settings;
        source.crop = recipe->crop;
    } else if (!previous && defaults.readXmp) {
        const QFileInfo original(path);
        const auto base = original.absoluteDir().filePath(original.completeBaseName());
        QFile side(base + ".xmp");
        if (!side.exists()) side.setFileName(base + ".XMP");
        if (side.exists()) {
            QString reason;
            QStringList skipped;
            if (!QFileInfo(side).isFile() || !side.open(QIODevice::ReadOnly))
                warn(QCoreApplication::translate("RawOpen", "Fichier XMP associé illisible."));
            else {
                const auto data = side.read(4 * 1024 * 1024 + 1);
                if (auto s = loadCameraRawXmp(data, {}, &skipped, &reason, &source.crop)) {
                    prior = true;
                    settings = *s;
                    if (!skipped.isEmpty()) warn(QCoreApplication::translate("RawOpen", "Paramètres XMP ignorés (%1).").arg(skipped.join(", ")));
                } else
                    warn(reason);
            }
        }
    }
    if (!prior && defaults.autoTone) {
        const auto& layer = *result.activeLayer();
        const int stride = (std::max(result.width(), result.height()) + 511) / 512;
        std::vector<float> sample, line(size_t(result.width()) * 4);
        for (int y = 0; y < result.height(); y += stride) {
            img::readRgba(layer.pixels, &result.color, {-layer.x, y - layer.y, result.width(), 1}, line.data());
            for (int x = 0; x < result.width(); x += stride)
                sample.insert(sample.end(), line.begin() + x * 4, line.begin() + x * 4 + 4);
        }
        img::cameraRawAutoTone(sample, settings);
    }
    if (!previous && !recipe && defaults.sharpen && !settings.sharpenAmount) {
        constexpr float amounts[] = {0, 25, 35, 40};
        settings.sharpenAmount = amounts[defaults.sharpen] * (.5f + .5f * defaults.amount);
        settings.sharpenRadius = defaults.sharpen == 2 ? 1.2f : 1.f;
    }
    if (parent && (previous || defaults.interactive)) {
        Session temp(result, Session::tr("Ouvrir"));
        CameraRawDialog dlg(parent, &temp);
        dlg.opening(path, settings, source.crop, previous != nullptr);
        if (dlg.exec() != QDialog::Accepted) {
            error.clear();
            return false;
        }
        settings = dlg.settings();
        source.crop = dlg.crop();
    }
    img::cropRaw(result, source.crop);
    if (!settings.isIdentity()) {
        auto& layer = *result.activeLayer();
        const int w = result.width(), h = result.height();
        std::vector<float> pixels(size_t(w) * h * 4);
        const auto area = result.bounds().translated(-layer.x, -layer.y);
        img::readRgba(layer.pixels, &result.color, area, pixels.data());
        img::cameraRawDevelop(pixels, w, h, settings, {0, 1, 1.8f});
        img::writeRgba(layer.pixels, &result.color, area, pixels.data());
    }
    const auto profile = previous ? previous->color.profile : img::IccProfile::builtin(defaults.profile.toStdString());
    if (profile && profile->bytes() != result.color.profile->bytes() && !img::convertToProfile(result, profile, {})) {
        error = QCoreApplication::translate("RawOpen", "Conversion du profil RAW impossible.");
        return false;
    }
    if (previous ? previous->color.format.sample == img::SampleType::U8 : defaults.depth == 8)
        img::convertDepth(result, img::SampleType::U8, false, "", "");
    doc = std::move(result);
    return true;
}

bool open(const QString& path, const QByteArray& data, img::Document& doc, QString& error, QStringList* notes, QWidget* parent,
          bool forceSmart, std::optional<Recipe>* series)
{
    auto defaults = Defaults::load();
    if (series) defaults.interactive = !series->has_value();
    img::RawSource source;
    source.name = QFileInfo(path).fileName().toStdString();
    source.method = defaults.method;
    const std::span bytes(reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size()));
    const Recipe* recipe = series && *series ? &series->value() : nullptr;
    if (!develop(path, bytes, doc, error, notes, parent, defaults, source, nullptr, recipe)) return false;
    if (series && !*series) *series = Recipe{source.settings, source.crop};
    if (defaults.smart || forceSmart) {
        source.bytes = std::make_shared<const std::vector<uint8_t>>(bytes.begin(), bytes.end());
        auto sm = std::make_shared<img::SmartObject>();
        sm->raw = std::make_shared<const img::RawSource>(std::move(source));
        sm->contents = std::make_shared<const img::Document>(doc);
        sm->fileName = (QFileInfo(path).completeBaseName() + ".imagine").toStdString();
        img::Layer layer = *doc.activeLayer();
        layer.background = false;
        layer.name = QFileInfo(path).completeBaseName().toStdString();
        layer.smart = std::move(sm);
        doc.restore({std::move(layer)}, 0);
    }
    return true;
}

bool edit(Session* session, QWidget* parent, QString& error)
{
    const auto* layer = session->doc().activeLayer();
    if (!layer || !layer->smart || !layer->smart->raw) return false;
    const auto sm = layer->smart;
    auto source = std::make_shared<img::RawSource>(*sm->raw);
    auto contents = std::make_shared<img::Document>();
    if (!develop(QString::fromStdString(source->name), *source->bytes, *contents, error, nullptr, parent, {}, *source, sm->contents.get())) return false;
    if (source->settings == sm->raw->settings && source->crop == sm->raw->crop) return true;
    return session->editLayers([&](img::Document& d) {
        if (!img::replaceSmartContents(d, sm->contentsId, contents)) return false;
        for (int i = 0; i < d.layerCount(); ++i) {
            const auto& original = d.layer(i).smart;
            if (!original || original->contentsId != sm->contentsId) continue;
            auto next = std::make_shared<img::SmartObject>(*original);
            next->raw = source;
            d.layer(i).smart = std::move(next);
        }
        return true;
    }, QCoreApplication::translate("RawOpen", "Modifier le développement RAW"));
}
} // namespace rawio

#include "rawopen.h"
#include "rawseries.h"
#include "camerarawdialog.h"
#include "colordialogs.h"
#include "core/camerasettings.h"
#include "core/color.h"
#include "core/colormode.h"
#include "core/exif.h"
#include "core/geometry.h"
#include "core/gps.h"
#include "core/parallel.h"
#include "core/smartobject.h"
#include "fileinfodialog.h"
#include "mainwindow.h"
#include "session.h"
#include "windowplace.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QTimer>
#include <QCoreApplication>

namespace rawio
{
namespace
{

// Dans l'ordre de la liste (PhotoCraft #17770)
constexpr const char* spaces[] = {"adobe-rgb-compat", "display-p3", "prophoto-compat", "srgb", "rec2020", "lab-d50", "coated-cmyk"};
// Les espaces de sortie de Convertir en profil que l'ordinateur a : RVB et CMJN
bool outputSpace(const colorui::InstalledProfile& p) { return p.space == img::IccSpace::Rgb || p.space == img::IccSpace::Cmyk; }
bool builtinSpace(const QString& id) { return std::ranges::any_of(spaces, [&](const char* v) { return id == QLatin1String(v); }); }
bool cmykSpace(const QString& id)
{
    const auto p = builtinSpace(id) ? img::IccProfile::builtin(id.toStdString()) : img::resolveProfile(id.toStdString());
    return p && p->space() == img::IccSpace::Cmyk;
}

QString cameraName(const QString& make, const QString& model)
{
    return make.isEmpty() || model.startsWith(make, Qt::CaseInsensitive) ? model : make + QLatin1Char(' ') + model;
}
}

QString OpenCamera::name() const { return cameraName(make, model); }

const QString& Defaults::openingFor(const QString& make, const QString& model) const
{
    if (byCamera && !model.isEmpty())
        for (const CameraDefault& c : cameras)
            if (c.is(make, model)) return c.opening;
    return opening;
}

const QString& Defaults::openingFor(std::span<const uint8_t> bytes) const
{
    if (!byCamera || cameras.isEmpty()) return opening;
    const img::MetadataBlocks blocks = img::metadataBlocks(bytes);
    const img::CameraRows camera = img::readCamera(blocks.exif, blocks.xmp);
    return openingFor(QString::fromStdString(camera[0]), QString::fromStdString(camera[1]));
}

QString Defaults::importPreset(const QString& path)
{
    const QString name = QFileInfo(path).completeBaseName().trimmed();
    if (name.isEmpty()) return QCoreApplication::translate("RawOpen", "Un paramètre prédéfini RAW doit avoir un nom.");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return file.errorString();
    QStringList ignored;
    QString reason;
    img::RawCrop crop;
    int applied = 0;
    const auto settings = loadCameraRawXmp(file.read(4 * 1024 * 1024 + 1), {}, &ignored, &reason, &crop, &applied);
    if (!settings) return reason;
    if (!applied || !ignored.isEmpty() || crop != img::RawCrop{}) return QCoreApplication::translate("RawOpen", "Choisissez un fichier de réglages Camera Raw dont tous les réglages sont pris en charge, sans recadrage.");
    const auto same = std::ranges::find(presets, name, &DevelopPreset::name);
    if (same != presets.end()) same->settings = *settings;
    else presets.append({name, *settings});
    return {};
}

void Defaults::removePreset(const QString& name)
{
    presets.removeIf([&](const DevelopPreset& p) { return p.name == name; });
    if (opening == kPreset + name) opening = kFactory;
    for (CameraDefault& c : cameras)
        if (c.opening == kPreset + name) c.opening = kFactory;
}

QList<OpenCamera> openCameras(const QList<Session*>& sessions)
{
    QList<OpenCamera> out;
    for (const Session* s : sessions) {
        const img::Document& d = s->doc();
        const bool raw = img::rawSuffix(QFileInfo(s->path()).suffix().toLower().toStdString()) || std::ranges::any_of(d.layers(), [](const img::Layer& l) { return l.smart && l.smart->raw; });
        const QString make = QString::fromStdString(d.camera[0]), model = QString::fromStdString(d.camera[1]);
        if (!raw || model.isEmpty()) continue;
        auto at = std::ranges::find_if(out, [&](const OpenCamera& c) { return c.make == make && c.model == model; });
        if (at == out.end()) at = out.insert(out.end(), {make, model, {}});
        if (!d.exif) continue;
        // CameraSerialNumber d'un DNG, dans son premier répertoire, sinon BodySerialNumber de l'EXIF (PhotoCraft)
        const img::ExifFields fields = img::exifFields(*d.exif);
        const auto serialIn = [](const std::vector<img::ExifField>& list, uint16_t tag) {
            const auto f = std::ranges::find_if(list, [&](const img::ExifField& one) { return one.tag == tag && (one.type == 2 || (tag == 0xC62F && one.type == 1)); });
            if (f == list.end()) return QString();
            return QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(f->value.data()), qsizetype(f->value.size())).constData()).trimmed().left(128);
        };
        QString serial = serialIn(fields.main, 0xC62F);
        if (serial.isEmpty()) serial = serialIn(fields.photo, 0xA431);
        if (!serial.isEmpty() && !at->serials.contains(serial)) at->serials << serial;
    }
    std::ranges::sort(out, {}, &OpenCamera::name);
    return out;
}

Defaults Defaults::load()
{
    Defaults d;
    QSettings s;
    s.beginGroup("rawDefaults");
    const auto profile = s.value("profile", d.profile).toString();
    if (builtinSpace(profile) || QFileInfo(profile).isAbsolute()) d.profile = profile; // un profil installé qui manque reste choisi
    d.perceptual = s.value("perceptual", false).toBool();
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
    const auto known = [](const QString& v) { return v == kFactory || v == kCamera || (v.size() > kPreset.size() && v.startsWith(kPreset)) ? v : kFactory; };
    d.opening = known(s.value("opening").toString());
    d.byCamera = s.value("byCamera", false).toBool();
    const QStringList cameras = s.value("cameras").toStringList(), presets = s.value("presets").toStringList();
    for (qsizetype i = 0; i + 2 < cameras.size(); i += 3) d.cameras.append({cameras[i], cameras[i + 1], known(cameras[i + 2])});
    for (qsizetype i = 0; i + 1 < presets.size(); i += 2)
        if (const auto settings = img::crDecode(presets[i + 1].toStdString()); settings && !presets[i].isEmpty()) d.presets.append({presets[i], *settings});
    return d;
}
void Defaults::save() const
{
    QSettings s;
    s.beginGroup("rawDefaults");
    s.setValue("profile", profile);
    s.setValue("perceptual", perceptual);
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
    s.setValue("opening", opening);
    s.setValue("byCamera", byCamera);
    QStringList models, saved;
    for (const CameraDefault& c : cameras) models << c.make << c.model << c.opening;
    for (const DevelopPreset& p : presets) saved << p.name << QString::fromStdString(img::crEncode(p.settings));
    s.setValue("cameras", models);
    s.setValue("presets", saved);
}

// Réglages de départ, pour toutes les photos ou par modèle d'appareil
static void openingRows(QDialog& dlg, QFormLayout* layout, Defaults& d, const QList<OpenCamera>& cameras)
{
    const auto choices = [&d](QComboBox* box, const QString& chosen, bool global) {
        const QSignalBlocker quiet(box);
        box->clear();
        if (global) box->addItem(QCoreApplication::translate("RawOpen", "Utiliser le réglage global"), QString());
        box->addItem(QCoreApplication::translate("RawOpen", "Réglages d'usine"), kFactory);
        box->addItem(QCoreApplication::translate("RawOpen", "Rendu de l'appareil photo"), kCamera);
        box->setItemData(box->count() - 1, QCoreApplication::translate("RawOpen", "Approche les couleurs et les tons du JPEG que l'appareil a mis dans le fichier RAW."), Qt::ToolTipRole);
        if (!d.presets.isEmpty()) box->insertSeparator(box->count());
        for (const DevelopPreset& p : d.presets) box->addItem(p.name, kPreset + p.name);
        if (box->findData(chosen) < 0 && !chosen.isEmpty()) box->addItem(QCoreApplication::translate("RawOpen", "%1 (introuvable)").arg(chosen.mid(kPreset.size())), chosen);
        box->setCurrentIndex(std::max(0, box->findData(chosen)));
    };
    const auto button = [&dlg](const char* name, const QString& text, const QString& tip = {}) {
        auto* b = new QPushButton(text, &dlg);
        b->setObjectName(QLatin1String(name));
        b->setAutoDefault(false);
        b->setToolTip(tip);
        return b;
    };
    const auto combo = [&dlg](const char* name) {
        auto* box = new QComboBox(&dlg);
        box->setObjectName(QLatin1String(name));
        return box;
    };
    auto* opening = combo("rawOpening");
    layout->addRow(QCoreApplication::translate("RawOpen", "Réglage d'ouverture global"), opening);
    auto* row = new QHBoxLayout;
    auto* import = button("rawImportPreset", QCoreApplication::translate("RawOpen", "Importer un paramètre prédéfini RAW…"), QCoreApplication::translate("RawOpen", "Ajoute un fichier XMP créé par Enregistrer les réglages dans Camera Raw."));
    auto* remove = button("rawRemovePreset", QCoreApplication::translate("RawOpen", "Supprimer le paramètre sélectionné"), QCoreApplication::translate("RawOpen", "Supprime ce paramètre prédéfini ; les appareils qui l'utilisaient reviennent aux réglages d'usine."));
    row->addWidget(import);
    row->addWidget(remove);
    layout->addRow(row);
    auto* byCamera = new QCheckBox(QCoreApplication::translate("RawOpen", "Utiliser des réglages propres au modèle d'appareil photo"));
    byCamera->setObjectName(QStringLiteral("rawByCamera"));
    byCamera->setToolTip(QCoreApplication::translate("RawOpen", "Remplace le réglage global pour les modèles choisis."));
    byCamera->setChecked(d.byCamera);
    layout->addRow(byCamera);
    auto* camera = combo("rawCamera");
    layout->addRow(QCoreApplication::translate("RawOpen", "Modèles disponibles"), camera);
    auto* serials = new QCheckBox(QCoreApplication::translate("RawOpen", "Afficher les numéros de série"));
    serials->setObjectName(QStringLiteral("rawSerials"));
    layout->addRow(serials);
    auto* choice = combo("rawCameraDefault");
    layout->addRow(QCoreApplication::translate("RawOpen", "Réglage de l'appareil sélectionné"), choice);
    auto* set = button("rawSetCamera", QCoreApplication::translate("RawOpen", "Définir le réglage de l'appareil"));
    layout->addRow(set);
    auto* table = new QTableWidget(0, 2);
    table->setObjectName(QStringLiteral("rawCameraTable"));
    table->setHorizontalHeaderLabels({QCoreApplication::translate("RawOpen", "Modèle d'appareil photo"), QCoreApplication::translate("RawOpen", "Réglage d'ouverture")});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->hide();
    table->setMaximumHeight(120);
    layout->addRow(table);

    const auto put = [&d, &cameras](int i, const QString& value) {
        const auto same = [&](const CameraDefault& c) { return c.is(cameras[i].make, cameras[i].model); };
        const auto at = std::ranges::find_if(d.cameras, same);
        if (value.isEmpty()) d.cameras.removeIf(same);
        else if (at != d.cameras.end()) at->opening = value;
        else d.cameras.append({cameras[i].make, cameras[i].model, value});
    };
    const auto current = [&d, &cameras, camera] {
        const int i = camera->currentIndex();
        if (i >= 0 && i < cameras.size())
            for (const CameraDefault& c : d.cameras)
                if (c.is(cameras[i].make, cameras[i].model)) return c.opening;
        return QString();
    };
    const auto names = [&cameras, camera, serials] {
        const QSignalBlocker quiet(camera);
        const int at = std::max(0, camera->currentIndex());
        camera->clear();
        for (const OpenCamera& c : cameras) camera->addItem(serials->isChecked() && !c.serials.isEmpty() ? QStringLiteral("%1 (%2)").arg(c.name(), c.serials.join(QStringLiteral(", "))) : c.name());
        if (cameras.isEmpty()) camera->addItem(QCoreApplication::translate("RawOpen", "Aucune image RAW ouverte"));
        camera->setCurrentIndex(std::min(at, camera->count() - 1));
    };
    // Relit tout : les paramètres prédéfinis et les appareils se citent les uns les autres
    const auto refresh = std::make_shared<std::function<void()>>();
    const std::weak_ptr<std::function<void()>> again = refresh;
    *refresh = [=, &d, &cameras, &dlg] {
        choices(opening, d.opening, false);
        choices(choice, current(), true);
        remove->setEnabled(d.opening.startsWith(kPreset));
        const bool available = d.byCamera && !cameras.isEmpty();
        for (QWidget* w : {static_cast<QWidget*>(camera), static_cast<QWidget*>(serials), static_cast<QWidget*>(choice), static_cast<QWidget*>(set), static_cast<QWidget*>(table)}) w->setEnabled(available);
        table->setVisible(!d.cameras.isEmpty());
        table->setRowCount(0);
        table->setRowCount(int(d.cameras.size()));
        for (int i = 0; i < d.cameras.size(); ++i) {
            const QString name = cameraName(d.cameras[i].make, d.cameras[i].model);
            auto* label = new QTableWidgetItem(name);
            label->setFlags(Qt::ItemIsEnabled);
            table->setItem(i, 0, label);
            auto* box = new QComboBox;
            box->setAccessibleName(QCoreApplication::translate("RawOpen", "Réglage d'ouverture de %1").arg(name));
            choices(box, d.cameras[i].opening, true);
            QObject::connect(box, &QComboBox::activated, &dlg, [&d, &dlg, box, again, i] {
                const QString value = box->currentData().toString();
                if (value.isEmpty()) d.cameras.removeAt(i);
                else d.cameras[i].opening = value;
                QTimer::singleShot(0, &dlg, [again] { if (const auto f = again.lock()) (*f)(); }); // la ligne qui répond s'en va
            });
            table->setCellWidget(i, 1, box);
        }
    };
    QObject::connect(&dlg, &QObject::destroyed, [refresh] {}); // la boîte garde la fonction
    names();
    (*refresh)();
    QObject::connect(opening, &QComboBox::activated, &dlg, [&d, opening, remove] {
        d.opening = opening->currentData().toString();
        remove->setEnabled(d.opening.startsWith(kPreset));
    });
    QObject::connect(import, &QPushButton::clicked, &dlg, [&d, &dlg, again] {
        const QString path = QFileDialog::getOpenFileName(&dlg, QCoreApplication::translate("RawOpen", "Importer un paramètre prédéfini RAW"), {}, QCoreApplication::translate("RawOpen", "Réglages Camera Raw (*.xmp)"));
        if (path.isEmpty()) return;
        if (const QString why = d.importPreset(path); !why.isEmpty()) QMessageBox::warning(&dlg, dlg.windowTitle(), why);
        else if (const auto f = again.lock()) (*f)();
    });
    QObject::connect(remove, &QPushButton::clicked, &dlg, [&d, again] {
        d.removePreset(d.opening.mid(kPreset.size()));
        if (const auto f = again.lock()) (*f)();
    });
    QObject::connect(byCamera, &QCheckBox::toggled, &dlg, [&d, again](bool on) {
        d.byCamera = on;
        if (const auto f = again.lock()) (*f)();
    });
    QObject::connect(serials, &QCheckBox::toggled, &dlg, names);
    QObject::connect(camera, &QComboBox::activated, &dlg, [=] { choices(choice, current(), true); });
    QObject::connect(set, &QPushButton::clicked, &dlg, [=] {
        put(camera->currentIndex(), choice->currentData().toString());
        if (const auto f = again.lock()) (*f)();
    });
}

void preferences(QWidget* parent, const QList<OpenCamera>& cameras)
{
    Defaults d = Defaults::load();
    QDialog dlg(parent);
    dlg.setObjectName("rawDefaults");
    dlg.setWindowTitle(QCoreApplication::translate("RawOpen", "Paramètres RAW par défaut"));
    auto* layout = new QFormLayout(&dlg);
    openingRows(dlg, layout, d, cameras);
    auto combo = [&](const QString& name, const QString& label, const QStringList& items, int which) {
        auto* box = new QComboBox;
        box->setObjectName(name);
        box->addItems(items);
        box->setCurrentIndex(which);
        layout->addRow(label, box);
        return box;
    };
    auto* profile = combo("rawProfile", QCoreApplication::translate("RawOpen", "Espace colorimétrique"),
                          {"Adobe RGB (1998)", "Display P3", "ProPhoto RGB", "sRGB", "Rec. 2020", "Lab D50"}, 0);
    for (int i = 0; i < profile->count(); ++i) profile->setItemData(i, QLatin1String(spaces[i]));
    colorui::addProfiles(profile, {"coated-cmyk"}, outputSpace);
    if (profile->findData(d.profile) < 0) profile->addItem(QCoreApplication::translate("RawOpen", "%1 (introuvable)").arg(QFileInfo(d.profile).completeBaseName()), d.profile);
    profile->setCurrentIndex(profile->findData(d.profile));
    // Le mode de rendu ne sert que vers le CMJN : ailleurs il est grisé et vide (PhotoCraft #17772)
    auto* intent = combo("rawIntent", QCoreApplication::translate("RawOpen", "Mode de rendu"),
                         {QCoreApplication::translate("RawOpen", "Perception"), QCoreApplication::translate("RawOpen", "Colorimétrie relative")}, 0);
    const auto offer = [=, chosen = std::make_shared<int>(d.perceptual ? 0 : 1)] {
        const bool cmyk = cmykSpace(profile->currentData().toString());
        if (intent->isEnabled() && intent->currentIndex() >= 0 && intent->property("offered").toBool()) *chosen = intent->currentIndex();
        intent->setEnabled(cmyk);
        intent->setProperty("offered", cmyk);
        intent->setCurrentIndex(cmyk ? *chosen : -1);
    };
    QObject::connect(profile, &QComboBox::currentIndexChanged, intent, offer);
    offer();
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
    d.profile = profile->currentData().toString();
    if (intent->currentIndex() >= 0) d.perceptual = intent->currentIndex() == 0;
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

bool isRawFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    uchar* mapped = file.size() ? file.map(0, file.size()) : nullptr; // seules les pages lues sont chargées
    const bool raw = matches(path, {}, mapped ? QByteArray::fromRawData(reinterpret_cast<const char*>(mapped), file.size()) : file.readAll());
    if (mapped) file.unmap(mapped);
    return raw;
}

bool decode(std::span<const uint8_t> bytes, img::RawDemosaic method, double dpi, img::Document& doc, QString& error, img::RawCurve& curve, bool cameraLook,
            QStringList* notes)
{
    img::FlatImage flat;
    std::string why;
    bool look = cameraLook;
    if (!img::decodeRaw(bytes, flat, method, why, nullptr, &look, nullptr, &curve)) {
        error = QString::fromStdString(why);
        return false;
    }
    if (cameraLook && !look && notes) notes->append(QCoreApplication::translate("RawOpen", "Le rendu de l'appareil photo n'est pas possible pour cette photo : réglages d'usine."));
    flat.dpi = dpi;
    doc = img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), Session::tr("Calque 0").toStdString());
    return true;
}

bool decode(std::span<const uint8_t> bytes, const Defaults& defaults, double dpi, img::Document& doc, QString& error, img::RawCurve& curve, QStringList* notes)
{
    return decode(bytes, defaults.method, dpi, doc, error, curve, defaults.openingFor(bytes) == kCamera, notes);
}

bool openPreview(std::span<const uint8_t> bytes, double dpi, img::Document& doc, QStringList* notes)
{
    img::FlatImage flat;
    std::string why;
    img::RawFailure failure = img::RawFailure::None;
    if (img::decodeRaw(bytes, flat, img::RawDemosaic::Bilinear, why, nullptr, nullptr, &failure)) return false;
    const bool damaged = failure == img::RawFailure::Damaged;
    if (failure == img::RawFailure::Other || (damaged && img::rawIsDng(bytes))) return false;
    bool xl = false;
    if (!img::rawPreview(bytes, flat, &xl)) return false;
    flat.dpi = dpi;
    if (notes)
        notes->append((damaged ? QCoreApplication::translate("RawOpen", "Les données du capteur sont abîmées : l'aperçu %3 de l'appareil (%1 × %2 pixels, %4 bits) est ouvert à leur place.")
                               : QCoreApplication::translate("RawOpen", "Les données du capteur de ce fichier RAW ne sont pas prises en charge : l'aperçu %3 de l'appareil (%1 × %2 pixels, %4 bits) est ouvert à leur place."))
                          .arg(flat.width).arg(flat.height).arg(QLatin1String(xl ? "JPEG XL" : "JPEG")).arg(flat.format.sample == img::SampleType::U8 ? 8 : 16));
    doc = img::documentFromFlat(flat, Session::tr("Arrière-plan").toStdString(), Session::tr("Calque 0").toStdString());
    return true;
}

void outputSharpening(const Defaults& defaults, img::CameraRaw& settings)
{
    if (!defaults.sharpen || settings.sharpenAmount) return;
    constexpr float amounts[] = {0, 25, 35, 40};
    settings.sharpenAmount = amounts[defaults.sharpen] * (.5f + .5f * defaults.amount);
    settings.sharpenRadius = defaults.sharpen == 2 ? 1.2f : 1.f;
}

Recipe startingRecipe(const QString& path, std::span<const uint8_t> bytes, const std::function<const img::Document*()>& pixels, const Defaults& defaults, bool sidecar,
                      QStringList* notes)
{
    const auto warn = [&](const QString& text) {
        if (notes) notes->append(text);
    };
    Recipe out;
    auto& settings = out.settings;
    bool prior = false;
    if (sidecar && defaults.readXmp) {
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
                if (auto s = loadCameraRawXmp(data, {}, &skipped, &reason, &out.crop)) {
                    prior = true;
                    settings = *s;
                    if (!skipped.isEmpty()) warn(QCoreApplication::translate("RawOpen", "Paramètres XMP ignorés (%1).").arg(skipped.join(", ")));
                } else
                    warn(reason);
            }
        }
    }
    // Un paramètre prédéfini donne ses réglages tels quels, sans tonalités automatiques (PhotoCraft #17780)
    bool preset = false;
    if (!prior) {
        if (const QString& opening = defaults.openingFor(bytes); opening.startsWith(kPreset)) {
            const auto at = std::ranges::find(defaults.presets, opening.mid(kPreset.size()), &DevelopPreset::name);
            if ((preset = at != defaults.presets.end())) settings = at->settings;
            else warn(QCoreApplication::translate("RawOpen", "Le paramètre prédéfini RAW choisi est introuvable : il n'a pas été appliqué."));
        }
    }
    if (const img::Document* image = !prior && !preset && defaults.autoTone ? pixels() : nullptr) {
        const auto& layer = *image->activeLayer();
        const int stride = (std::max(image->width(), image->height()) + 511) / 512;
        std::vector<float> sample, line(size_t(image->width()) * 4);
        for (int y = 0; y < image->height(); y += stride) {
            img::readRgba(layer.pixels, &image->color, {-layer.x, y - layer.y, image->width(), 1}, line.data());
            for (int x = 0; x < image->width(); x += stride)
                sample.insert(sample.end(), line.begin() + x * 4, line.begin() + x * 4 + 4);
        }
        img::cameraRawAutoTone(sample, settings);
    }
    outputSharpening(defaults, settings);
    return out;
}

void developInto(img::Document& doc, const Recipe& recipe, const img::RawCurve& curve, float scale)
{
    img::cropRaw(doc, recipe.crop);
    if (recipe.settings.isIdentity()) return;
    auto& layer = *doc.activeLayer();
    const int w = doc.width(), h = doc.height();
    std::vector<float> pixels(size_t(w) * h * 4);
    const auto area = doc.bounds().translated(-layer.x, -layer.y);
    img::readRgba(layer.pixels, &doc.color, area, pixels.data());
    img::cameraRawDevelop(pixels, w, h, recipe.settings, {.pixelScale = scale, .encodingGamma = 1.8f, .rawCurve = curve, .raw = true});
    img::writeRgba(layer.pixels, &doc.color, area, pixels.data());
}

// Fait work hors du fil de la fenêtre quand elle est à l'écran, avec une boîte dont Annuler l'arrête ; faux : annulé, error vide, ou
// la mémoire a manqué
static bool aside(QWidget* parent, const QString& label, const QString& path, const std::function<void()>& work, QString& error)
{
    auto* window = qobject_cast<MainWindow*>(parent);
    if (!window || !window->isVisible() || QThread::currentThread() != window->thread()) {
        work();
        return true;
    }
    bool cancelled = false;
    const bool done = window->awaitAside(label.arg(QFileInfo(path).fileName()), work, cancelled, error);
    if (cancelled) error.clear();
    return done;
}

static QString readingLabel() { return MainWindow::tr("Lecture de « %1 »…"); }

static bool develop(const QString& path, std::span<const uint8_t> bytes, img::Document& doc, QString& error, QStringList* notes,
                    QWidget* parent, const Defaults& defaults, img::RawSource& source, const img::Document* previous = nullptr, const Recipe* recipe = nullptr,
                    bool* preview = nullptr)
{
    error.clear();
    const auto warn = [&](const QString& text) {
        if (notes) notes->append(text);
    };
    img::Document result;
    const double dpi = previous ? previous->resolution : defaults.resolution * (defaults.cm ? 2.54 : 1.);
    img::RawCurve curve;
    bool decoded = false;
    Recipe start;
    if (!aside(parent, readingLabel(), path, [&] {
            decoded = decode(bytes, source.method, dpi, result, error, curve, source.cameraLook, notes);
            if (decoded) {
                if (!recipe && !previous) start = startingRecipe(path, bytes, [&] { return &result; }, defaults, true, notes);
            } else if (preview && openPreview(bytes, dpi, doc, notes)) {
                error.clear();
                *preview = true;
            }
        }, error)) return false;
    if (!decoded) return preview && *preview;
    auto& settings = source.settings;
    if (recipe) {
        settings = recipe->settings;
        source.crop = recipe->crop;
    } else if (!previous) {
        settings = start.settings;
        source.crop = start.crop;
    }
    if (parent && (previous || defaults.interactive)) {
        Session temp(result, Session::tr("Ouvrir"));
        CameraRawDialog dlg(parent, &temp);
        keepWindowPlace(dlg, QStringLiteral("cameraRaw/geometry"));
        dlg.opening(path, settings, source.crop, curve, previous != nullptr);
        if (dlg.exec() != QDialog::Accepted) {
            error.clear();
            return false;
        }
        settings = dlg.settings();
        source.crop = dlg.crop();
    }
    if (parent && !previous) rememberSettings(settings);
    bool converted = false;
    const QString label = QCoreApplication::translate("RawOpen", "Développement de « %1 »…");
    if (!aside(parent, label, path, [&] {
            developInto(result, {settings, source.crop}, curve);
            img::IccProfilePtr profile;
            if (previous) profile = previous->color.profile;
            else if (builtinSpace(defaults.profile)) profile = img::IccProfile::builtin(defaults.profile.toStdString());
            else {
                const auto& installed = colorui::installedProfiles();
                if (std::ranges::any_of(installed, [&](const auto& p) { return p.path == defaults.profile && outputSpace(p); })) profile = img::resolveProfile(defaults.profile.toStdString());
                if (!profile) {
                    profile = img::IccProfile::builtin("display-p3");
                    warn(QCoreApplication::translate("RawOpen", "Le profil choisi pour les photos RAW est introuvable : l'image s'ouvre en Display P3."));
                }
            }
            // Le mode de rendu choisi vers le CMJN, la colorimétrie relative ailleurs
            img::ConvertOptions how;
            if (profile && profile->space() == img::IccSpace::Cmyk && (previous ? Defaults::load() : defaults).perceptual) how.intent = img::RenderingIntent::Perceptual;
            if (profile && profile->bytes() != result.color.profile->bytes() && !img::convertToProfile(result, profile, how)) {
                error = QCoreApplication::translate("RawOpen", "Conversion du profil RAW impossible.");
                return;
            }
            if (previous ? previous->color.format.sample == img::SampleType::U8 : defaults.depth == 8)
                img::convertDepth(result, img::SampleType::U8, false, "", "");
            converted = true;
        }, error) || !converted) return false;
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
    source.cameraLook = defaults.openingFor(bytes) == kCamera;
    const Recipe* recipe = series && *series ? &series->value() : nullptr;
    bool preview = false;
    if (!develop(path, bytes, doc, error, notes, parent, defaults, source, nullptr, recipe, &preview)) return false;
    if (preview) { // une image, sans réglages Camera Raw à garder
        if (forceSmart || defaults.smart) doc.restore({img::smartLayerFromDocument(doc, QFileInfo(path).completeBaseName().toStdString(), (QFileInfo(path).completeBaseName() + ".imagine").toStdString(), {}, {}, {}, &doc.color)}, 0);
        return true;
    }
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

bool readAside(const QString& path, QByteArray& bytes, QString& error, QWidget* parent)
{
    bool read = false;
    return aside(parent, readingLabel(), path, [&] {
        QFile file(path);
        read = file.open(QIODevice::ReadOnly);
        if (read) bytes = file.readAll();
        if (file.error() != QFileDevice::NoError) error = file.errorString(), read = false;
    }, error) && read;
}

bool openFile(const QString& path, img::Document& doc, QString& error, QStringList* notes, QWidget* parent, std::optional<Recipe>* series)
{
    QByteArray bytes;
    return readAside(path, bytes, error, parent) && open(path, bytes, doc, error, notes, parent, false, series) &&
           aside(parent, readingLabel(), path, [&] { readFileMetadata(path, {}, doc); }, error);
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

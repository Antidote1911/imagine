#include "adjustmentpresets.h"

#include "core/adobepresets.h"
#include "core/alv.h"
#include "tonalpresetrow.h"

#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>

#include <bit>

namespace adjustmentpresets {
namespace {

using Space = img::Adjustment::ToneSpace;
using Adjustment = img::Adjustment;
using Kind = Adjustment::Kind;
constexpr int kMaxPresets = 1000;

QByteArray bytes(const std::vector<uint8_t>& data)
{
    return QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
}

std::span<const uint8_t> asSpan(const QByteArray& data)
{
    return {reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())};
}

// Sur une couche isolée, Photoshop lit et écrit le premier enregistrement. En Lab,
// le sélecteur n'a pas de composite. Les préréglages de contraste agissent sur L.
img::LevelRecords records(const img::Adjustment& a, unsigned mask)
{
    img::LevelRecords all{a.levelsMaster, a.levelsChannels[0], a.levelsChannels[1], a.levelsChannels[2], a.levelsBlack};
    if (std::has_single_bit(mask)) return {all[std::countr_zero(mask)]};
    for (size_t i = 0; i < all.size(); ++i)
        if (!(mask & (1u << i))) all[i] = {};
    return all;
}

std::optional<img::Adjustment> decodeLevels(const QByteArray& data, Space space, unsigned mask)
{
    auto levels = img::readAlv(asSpan(data));
    if (!levels) return {};
    auto& all = *levels;
    if (std::has_single_bit(mask)) {
        const auto master = all[0];
        all = {};
        all[std::countr_zero(mask)] = master;
    } else if (space == Space::Lab && !all[0].isIdentity()) {
        if (!all[1].isIdentity()) return {};
        all[1] = all[0];
        all[0] = {};
    }
    for (size_t i = 0; i < all.size(); ++i)
        if (!(mask & (1u << i)) && !all[i].isIdentity()) return {};
    img::Adjustment result{.kind = img::Adjustment::Kind::Levels, .toneSpace = space};
    result.levelsMaster = all[0];
    result.levelsChannels = {all[1], all[2], all[3]};
    result.levelsBlack = all[4];
    return result;
}

QString uniqueName(const QComboBox* names, const QString& base)
{
    QString name = base;
    for (int n = 2; names->findText(name) >= 0; ++n) name = base + QLatin1Char(' ') + QString::number(n);
    return name;
}

using Items = QList<QPair<QString, QByteArray>>;
struct Format {
    QString key, prefix, title, filename, filter, saveError, loadError;
    qsizetype maxBytes;
    std::function<QByteArray(const Adjustment&)> encode;
    std::function<std::optional<Adjustment>(const QByteArray&)> decode;
};

void populate(QWidget* row, Current current, Apply apply, const Items& items, const Format& fmt)
{
    const auto [names, gear, save, load, remove] = makeTonalPresetRow(row, fmt.prefix, fmt.title);
    for (const auto& [title, data] : items) names->addItem(title, data);
    const int firstUser = names->count();
    names->addItem(QObject::tr("Personnalisé"));
    const auto insert = [=](const QVariantMap& entry) {
        const int index = names->count() - 1;
        names->insertItem(index, uniqueName(names, entry.value("name").toString()), entry.value("data"));
        names->setItemData(index, entry, Qt::UserRole + 1);
        return index;
    };
    const auto entries = QSettings().value(fmt.key).toList();
    for (const auto& saved : entries) {
        if (names->count() > firstUser + kMaxPresets) break;
        const auto entry = saved.toMap();
        if (!entry.value("name").toString().isEmpty() && fmt.decode(entry.value("data").toByteArray())) insert(entry);
    }
    const auto match = fmt.encode(current());
    int selected = names->count() - 1;
    for (int i = 0; i < names->count() - 1; ++i) {
        const auto preset = fmt.decode(names->itemData(i).toByteArray());
        if (preset && !match.isEmpty() && fmt.encode(*preset) == match) {
            selected = i;
            break;
        }
    }
    names->setCurrentIndex(selected);
    remove->setEnabled(selected >= firstUser && selected < names->count() - 1);
    QObject::connect(names, &QComboBox::currentIndexChanged, row, [=](int index) {
        remove->setEnabled(index >= firstUser && index < names->count() - 1);
        if (index < 0 || index == names->count() - 1) return;
        if (const auto next = fmt.decode(names->itemData(index).toByteArray())) apply(*next);
    });

    const auto remember = [=](const QString& path, const QByteArray& data) {
        auto list = QSettings().value(fmt.key).toList();
        if (list.size() >= kMaxPresets) {
            QMessageBox::information(row, gear->toolTip(), QObject::tr("La liste des paramètres prédéfinis est pleine."));
            return;
        }
        const QVariantMap entry{{"name", uniqueName(names, QFileInfo(path).completeBaseName())}, {"data", data}};
        list.append(entry);
        QSettings().setValue(fmt.key, list);
        const QSignalBlocker block(names);
        names->setCurrentIndex(insert(entry));
        remove->setEnabled(true);
    };
    QObject::connect(save, &QAction::triggered, row, [=] {
        const auto data = fmt.encode(current());
        if (data.isEmpty()) {
            QMessageBox::warning(row, save->text(), fmt.saveError);
            return;
        }
        const auto path = QFileDialog::getSaveFileName(row, save->text(), fmt.filename, fmt.filter);
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            QMessageBox::warning(row, save->text(), file.errorString());
            return;
        }
        remember(path, data);
    });
    QObject::connect(load, &QAction::triggered, row, [=] {
        const auto path = QFileDialog::getOpenFileName(row, load->text(), {}, fmt.filter);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(row, load->text(), file.errorString());
            return;
        }
        const auto data = file.read(fmt.maxBytes + 1);
        const auto value = fmt.decode(data);
        if (!value) {
            QMessageBox::warning(row, load->text(), fmt.loadError);
            return;
        }
        remember(path, data);
        apply(*value);
    });
    QObject::connect(remove, &QAction::triggered, row, [=] {
        const int index = names->currentIndex();
        if (index < firstUser || index >= names->count() - 1) return;
        auto list = QSettings().value(fmt.key).toList();
        list.removeOne(names->itemData(index, Qt::UserRole + 1));
        QSettings().setValue(fmt.key, list);
        edited(row);
        names->removeItem(index);
    });
}

} // namespace

void levels(QWidget* row, QComboBox* channels, Current current, Apply apply)
{
    unsigned mask = 0;
    for (int i = 0; i < channels->count(); ++i) mask |= 1u << channels->itemData(i).toUInt();
    const auto space = current().toneSpace;
    Items items;
    const auto add = [&items](const QString& name, int black, int white, float gamma) {
        items.append({name, bytes(img::writeAlv({img::LevelsChannel{black / 255.f, white / 255.f, gamma}}))});
    };
    add(QObject::tr("Par défaut"), 0, 255, 1);
    add(QObject::tr("Plus foncé"), 15, 255, 1);
    for (int i = 1; i <= 3; ++i) add(QObject::tr("Augmenter le contraste %1").arg(i), i * 10, 255 - i * 10, 1);
    add(QObject::tr("Éclaircir les tons foncés"), 0, 255, 1.6f);
    add(QObject::tr("Plus clair"), 0, 230, 1);
    add(QObject::tr("Tons moyens plus lumineux"), 0, 255, 1.25f);
    add(QObject::tr("Tons moyens plus foncés"), 0, 255, .75f);
    populate(row, current, apply, items,
             {QStringLiteral("levels/presets"), QStringLiteral("levelsPreset"), QObject::tr("Paramètres prédéfinis de Niveaux"),
              QStringLiteral("Niveaux.alv"), QObject::tr("Niveaux Photoshop (*.alv)"),
              QObject::tr("Vérifiez les niveaux d’entrée et le gamma (0,10 à 9,99) avant l’enregistrement."),
              QObject::tr("Ce fichier de niveaux est invalide ou incompatible avec les couches disponibles."), img::kMaxAlvBytes,
              [mask](const Adjustment& a) { return bytes(img::writeAlv(records(a, mask))); },
              [=](const QByteArray& data) { return decodeLevels(data, space, mask); }});
}

void mixer(QWidget* row, Current current, Apply apply)
{
    const auto space = current().toneSpace;
    const auto encode = [](const Adjustment& a) { return bytes(img::writeCha(a)); };
    Adjustment a{.kind = Kind::ChannelMixer, .toneSpace = space};
    Items items{{QObject::tr("Par défaut"), encode(a)}};
    if (space == Space::Rgb) {
        a.monochrome = true;
        a.mixer = {};
        const auto add = [&](const QString& name, float r, float g, float b) {
            a.mixer[0] = {r, g, b, 0};
            items.append({name, encode(a)});
        };
        add(QObject::tr("Infrarouge noir et blanc (RVB)"), -.7f, 2, -.3f);
        add(QObject::tr("Noir et blanc avec filtre bleu (RVB)"), 0, 0, 1);
        add(QObject::tr("Noir et blanc avec filtre vert (RVB)"), 0, 1, 0);
        add(QObject::tr("Noir et blanc avec filtre orange (RVB)"), .5f, .5f, 0);
        add(QObject::tr("Noir et blanc avec filtre rouge (RVB)"), 1, 0, 0);
        add(QObject::tr("Noir et blanc avec filtre jaune (RVB)"), .34f, .66f, 0);
    }
    const auto key = space == Space::Cmyk ? QStringLiteral("channelMixer/cmyk") : space == Space::Lab ? QStringLiteral("channelMixer/lab")
                                                                                                   : QStringLiteral("channelMixer/rgb");
    populate(row, current, apply, items,
             {key, QStringLiteral("mixerPreset"), QObject::tr("Paramètres prédéfinis du Mélangeur de couches"),
              QStringLiteral("Mélangeur.cha"), QObject::tr("Mélangeur de couches Photoshop (*.cha)"),
              QObject::tr("Les coefficients du mélange doivent être compris entre −200 et 200 %."),
              QObject::tr("Ce mélange est invalide ou incompatible avec les couches disponibles."), img::kChaBytes, encode,
              [space](const QByteArray& data) { return img::readCha(asSpan(data), space); }});
}

void exposure(QWidget* row, Current current, Apply apply)
{
    const auto encode = [](const Adjustment& a) { return bytes(img::writeEap(a)); };
    const auto preset = [=](float stops) { return encode(Adjustment{.kind = Kind::Exposure, .exposure = stops}); };
    const Items items{{QObject::tr("Par défaut"), preset(0)}, {QObject::tr("Moins 1,0"), preset(-1)}, {QObject::tr("Moins 2,0"), preset(-2)},
                      {QObject::tr("Plus 1,0"), preset(1)}, {QObject::tr("Plus 2,0"), preset(2)}};
    populate(row, current, apply, items,
             {QStringLiteral("exposure/presets"), QStringLiteral("exposurePreset"), QObject::tr("Paramètres prédéfinis d’exposition"),
              QStringLiteral("Exposition.eap"), QObject::tr("Exposition Photoshop (*.eap)"),
              QObject::tr("Vérifiez l’exposition, le décalage et le gamma avant l’enregistrement."),
              QObject::tr("Ce fichier d’exposition est invalide."), img::kEapBytes, encode,
              [](const QByteArray& data) { return img::readEap(asSpan(data)); }});
}

void selective(QWidget* row, Current current, Apply apply)
{
    const auto encode = [](const Adjustment& a) { return bytes(img::writeAsv(a)); };
    const Items items{{QObject::tr("Par défaut"), encode(Adjustment{.kind = Kind::SelectiveColor})}};
    populate(row, current, apply, items,
             {QStringLiteral("selectiveColor/presets"), QStringLiteral("selectivePreset"), QObject::tr("Paramètres prédéfinis de Correction sélective"),
              QStringLiteral("Correction.asv"), QObject::tr("Correction sélective Photoshop (*.asv)"),
              QObject::tr("Les corrections doivent être comprises entre −100 et 100 %."),
              QObject::tr("Ce fichier de correction sélective est invalide."), img::kAsvBytes, encode,
              [](const QByteArray& data) { return img::readAsv(asSpan(data)); }});
}

void edited(QWidget* row)
{
    if (auto* names = row->findChild<QComboBox*>()) names->setCurrentIndex(names->count() - 1);
}

void matchExposure(QWidget* row, const Adjustment& value)
{
    auto* names = row->findChild<QComboBox*>();
    const int index = names->findData(bytes(img::writeEap(value)));
    names->setCurrentIndex(index < 0 ? names->count() - 1 : index);
}

} // namespace adjustmentpresets

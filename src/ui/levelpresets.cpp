#include "levelpresets.h"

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

namespace levelpresets {
namespace {

using Space = img::Adjustment::ToneSpace;
const QString kLibrary = QStringLiteral("levels/presets");
constexpr int kMaxPresets = 1000;

QByteArray bytes(const img::LevelRecords& levels)
{
    const auto data = img::writeAlv(levels);
    return QByteArray(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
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

std::optional<img::Adjustment> decode(const QByteArray& data, Space space, unsigned mask)
{
    auto levels = img::readAlv({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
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

} // namespace

void populate(QWidget* row, QComboBox* channels, std::function<img::Adjustment()> current,
              std::function<void(const img::Adjustment&)> apply)
{
    const auto [names, gear, save, load, remove] = makeTonalPresetRow(row, QStringLiteral("levelsPreset"), QObject::tr("Paramètres prédéfinis de Niveaux"));
    unsigned mask = 0;
    for (int i = 0; i < channels->count(); ++i) mask |= 1u << channels->itemData(i).toUInt();
    const auto start = current();
    const auto space = start.toneSpace;
    const auto add = [names](const QString& name, int black, int white, float gamma) {
        names->addItem(name, bytes({img::LevelsChannel{black / 255.f, white / 255.f, gamma}}));
    };
    add(QObject::tr("Par défaut"), 0, 255, 1);
    add(QObject::tr("Plus foncé"), 15, 255, 1);
    for (int i = 1; i <= 3; ++i) add(QObject::tr("Augmenter le contraste %1").arg(i), i * 10, 255 - i * 10, 1);
    add(QObject::tr("Éclaircir les tons foncés"), 0, 255, 1.6f);
    add(QObject::tr("Plus clair"), 0, 230, 1);
    add(QObject::tr("Tons moyens plus lumineux"), 0, 255, 1.25f);
    add(QObject::tr("Tons moyens plus foncés"), 0, 255, .75f);
    const int firstUser = names->count();
    names->addItem(QObject::tr("Personnalisé"));
    const auto insert = [=](const QVariantMap& entry) {
        const int index = names->count() - 1;
        names->insertItem(index, uniqueName(names, entry.value("name").toString()), entry.value("data"));
        names->setItemData(index, entry, Qt::UserRole + 1);
        return index;
    };
    const auto entries = QSettings().value(kLibrary).toList();
    for (const auto& saved : entries) {
        if (names->count() > firstUser + kMaxPresets) break;
        const auto entry = saved.toMap();
        if (!entry.value("name").toString().isEmpty() && decode(entry.value("data").toByteArray(), space, mask)) insert(entry);
    }
    const auto match = bytes(records(start, mask));
    int selected = names->count() - 1;
    for (int i = 0; i < names->count() - 1; ++i) {
        const auto preset = decode(names->itemData(i).toByteArray(), space, mask);
        if (preset && !match.isEmpty() && bytes(records(*preset, mask)) == match) {
            selected = i;
            break;
        }
    }
    names->setCurrentIndex(selected);
    remove->setEnabled(selected >= firstUser && selected < names->count() - 1);
    QObject::connect(names, &QComboBox::currentIndexChanged, row, [=](int index) {
        remove->setEnabled(index >= firstUser && index < names->count() - 1);
        if (index < 0 || index == names->count() - 1) return;
        if (const auto next = decode(names->itemData(index).toByteArray(), space, mask)) apply(*next);
    });

    const auto remember = [=](const QString& path, const QByteArray& data) {
        auto list = QSettings().value(kLibrary).toList();
        if (list.size() >= kMaxPresets) {
            QMessageBox::information(row, gear->toolTip(), QObject::tr("La liste des paramètres prédéfinis de Niveaux est pleine."));
            return;
        }
        const QVariantMap entry{{"name", uniqueName(names, QFileInfo(path).completeBaseName())}, {"data", data}};
        list.append(entry);
        QSettings().setValue(kLibrary, list);
        const QSignalBlocker block(names);
        names->setCurrentIndex(insert(entry));
        remove->setEnabled(true);
    };
    const auto filter = QObject::tr("Niveaux Photoshop (*.alv)");
    QObject::connect(save, &QAction::triggered, row, [=] {
        const auto data = bytes(records(current(), mask));
        if (data.isEmpty()) {
            QMessageBox::warning(row, save->text(), QObject::tr("Vérifiez les niveaux d’entrée et le gamma (0,10 à 9,99) avant l’enregistrement."));
            return;
        }
        const auto path = QFileDialog::getSaveFileName(row, save->text(), QStringLiteral("Niveaux.alv"), filter);
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            QMessageBox::warning(row, save->text(), file.errorString());
            return;
        }
        remember(path, data);
    });
    QObject::connect(load, &QAction::triggered, row, [=] {
        const auto path = QFileDialog::getOpenFileName(row, load->text(), {}, filter);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(row, load->text(), file.errorString());
            return;
        }
        const auto data = file.read(img::kMaxAlvBytes + 1);
        const auto value = decode(data, space, mask);
        if (!value) {
            QMessageBox::warning(row, load->text(), QObject::tr("Ce fichier de niveaux est invalide ou incompatible avec les couches disponibles."));
            return;
        }
        remember(path, data);
        apply(*value);
    });
    QObject::connect(remove, &QAction::triggered, row, [=] {
        const int index = names->currentIndex();
        if (index < firstUser || index >= names->count() - 1) return;
        auto list = QSettings().value(kLibrary).toList();
        list.removeOne(names->itemData(index, Qt::UserRole + 1));
        QSettings().setValue(kLibrary, list);
        edited(row);
        names->removeItem(index);
    });
}

void edited(QWidget* row)
{
    if (auto* names = row->findChild<QComboBox*>(QStringLiteral("levelsPreset"))) names->setCurrentIndex(names->count() - 1);
}

} // namespace levelpresets

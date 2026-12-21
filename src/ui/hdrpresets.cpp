#include "hdrpresets.h"

#include <QAction>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QSignalBlocker>

namespace hdrpresets {
namespace {

const QString library = QStringLiteral("adjust/hdrPresets");
constexpr int firstUser = 2;

std::optional<img::HdrPreset> decode(const QByteArray& data)
{
    return img::readHdt({reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size())});
}

void persist(const QComboBox* names)
{
    QVariantList list;
    for (int i = firstUser; i < names->count(); ++i)
        list.push_back(QVariantMap{{QStringLiteral("name"), names->itemText(i)}, {QStringLiteral("data"), names->itemData(i)}});
    QSettings().setValue(library, list);
}

} // namespace

void bind(QComboBox* names, QAction* save, QAction* load, QAction* remove, std::function<img::HdrPreset()> current,
          std::function<void(const img::HdrPreset&)> apply)
{
    const auto list = QSettings().value(library).toList();
    for (const auto& entry : list) {
        const auto info = entry.toMap();
        const auto name = info.value(QStringLiteral("name")).toString();
        const auto bytes = info.value(QStringLiteral("data")).toByteArray();
        if (!name.isEmpty() && decode(bytes)) names->addItem(name, bytes);
    }
    QObject::connect(names, &QComboBox::currentIndexChanged, names, [=](int index) {
        remove->setEnabled(index >= firstUser);
        if (index == 0) apply({});
        if (index >= firstUser)
            if (const auto preset = decode(names->itemData(index).toByteArray())) apply(*preset);
    });
    const auto add = [=](const QString& path, const QByteArray& bytes) {
        const auto base = QFileInfo(path).completeBaseName();
        int index = names->findData(bytes);
        if (index < firstUser) {
            QString name = base;
            for (int i = 2; names->findText(name) >= 0; ++i) name = QStringLiteral("%1 (%2)").arg(base).arg(i);
            names->addItem(name, bytes);
            index = names->count() - 1;
            persist(names);
        }
        names->setCurrentIndex(index);
    };
    const auto filter = QObject::tr("Paramètres de virage HDR (*.hdt *.HDT)");
    const auto invalid = QObject::tr("Ces paramètres de virage HDR sont invalides ou incompatibles.");
    QObject::connect(save, &QAction::triggered, names, [=] {
        const auto data = img::writeHdt(current());
        if (data.empty()) {
            QMessageBox::warning(names, save->text(), invalid);
            return;
        }
        const auto path = QFileDialog::getSaveFileName(names, save->text(), QStringLiteral("HDR.hdt"), filter);
        if (path.isEmpty()) return;
        const QByteArray bytes(reinterpret_cast<const char*>(data.data()), static_cast<qsizetype>(data.size()));
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            QMessageBox::warning(names, save->text(), file.errorString());
            return;
        }
        add(path, bytes);
    });
    QObject::connect(load, &QAction::triggered, names, [=] {
        const auto path = QFileDialog::getOpenFileName(names, load->text(), {}, filter);
        if (path.isEmpty()) return;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(names, load->text(), file.errorString());
            return;
        }
        const auto bytes = file.read(img::kMaxHdtBytes + 1);
        if (!decode(bytes)) {
            QMessageBox::warning(names, load->text(), invalid);
            return;
        }
        add(path, bytes);
    });
    QObject::connect(remove, &QAction::triggered, names, [=] {
        const int index = names->currentIndex();
        if (index < firstUser) return;
        const QSignalBlocker guard(names);
        names->removeItem(index);
        names->setCurrentIndex(1);
        remove->setEnabled(false);
        persist(names);
    });
}

} // namespace hdrpresets

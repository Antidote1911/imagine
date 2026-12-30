#include "hdrpresets.h"

#include "curveeditor.h"
#include "icons.h"
#include "presetguard.h"
#include "tonalpresetrow.h"

#include <QCoreApplication>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>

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
    if (presetguard::mayWrite(library)) QSettings().setValue(library, list);
}

} // namespace

Controls create()
{
    auto* row = new QWidget;
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* presets = new QComboBox;
    presets->setObjectName(QStringLiteral("hdrPresets"));
    presets->addItems({QObject::tr("Par défaut"), QObject::tr("Personnalisé")});
    auto* gear = new QToolButton;
    gear->setIcon(icons::get(QStringLiteral("settings")));
    gear->setToolTip(QObject::tr("Paramètres prédéfinis de Virage HDR"));
    gear->setAutoRaise(true);
    gear->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(gear);
    gear->setMenu(menu);
    auto* save = menu->addAction(QObject::tr("Enregistrer le paramètre prédéfini…"));
    auto* load = menu->addAction(QObject::tr("Charger le paramètre prédéfini…"));
    menu->addSeparator();
    auto* remove = menu->addAction(QObject::tr("Supprimer le paramètre prédéfini actif"));
    save->setObjectName(QStringLiteral("hdrPresetSave"));
    load->setObjectName(QStringLiteral("hdrPresetLoad"));
    remove->setObjectName(QStringLiteral("hdrPresetDelete"));
    remove->setEnabled(false);
    layout->addWidget(presets, 1);
    layout->addWidget(gear);
    return {row, presets, save, load, remove};
}

QCheckBox* bindCorner(CurveEditor* editor)
{
    auto* corner = new QCheckBox(QObject::tr("Sommet"));
    corner->setObjectName(QStringLiteral("hdrCorner"));
    corner->setEnabled(false);
    editor->selectionChanged = [editor, corner] {
        const int i = editor->selected();
        const bool inside = i > 0 && i + 1 < static_cast<int>(editor->corners().size());
        corner->setEnabled(inside);
        const QSignalBlocker block(corner);
        corner->setChecked(inside && editor->corners()[i]);
    };
    QObject::connect(corner, &QCheckBox::toggled, editor, &CurveEditor::setSelectedCorner);
    return corner;
}

void bind(const Controls& controls, std::function<img::HdrPreset()> current, std::function<void(const img::HdrPreset&)> apply,
          const img::HdrPreset& defaults)
{
    auto* names = controls.names;
    auto* save = controls.save;
    auto* load = controls.load;
    auto* remove = controls.remove;
    const auto list = QSettings().value(library).toList();
    bool lost = false;
    for (const auto& entry : list) {
        const auto info = entry.toMap();
        const auto name = info.value(QStringLiteral("name")).toString();
        const auto bytes = info.value(QStringLiteral("data")).toByteArray();
        if (!name.isEmpty() && decode(bytes)) names->addItem(name, bytes);
        else lost = true;
    }
    if (lost) presetguard::keep(library, QCoreApplication::translate("PresetGuard", "Virage HDR"));
    QObject::connect(names, &QComboBox::currentIndexChanged, names, [=](int index) {
        remove->setEnabled(index >= firstUser);
        if (index == 0) apply(defaults);
        if (index >= firstUser)
            if (const auto preset = decode(names->itemData(index).toByteArray())) apply(*preset);
    });
    const auto add = [=](const QString& path, const QByteArray& bytes) {
        const auto base = QFileInfo(path).completeBaseName();
        int index = names->findData(bytes);
        if (index < firstUser) {
            QString name = base;
            for (int i = 2; names->findText(name) >= 0; ++i) name = QStringLiteral("%1 (%2)").arg(base, QString::number(i));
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
        if (presetTooLarge(names, load->text(), file, img::kMaxHdtBytes)) return;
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

#include "presetimport.h"

#include <QMessageBox>
#include <QPushButton>
#include <algorithm>

// Les formes acceptent 255 caractères et 256 octets UTF-8, suffixe compris.
QString presetGroupName(PresetKind kind, const QString& base, int number)
{
    // « Encres 2 » pour les formes (PhotoCraft #25337), « Encres (2) » pour les dégradés
    const QString suffix = number == 1 ? QString() : (kind == PresetKind::Brushes ? QStringLiteral(" %1") : QStringLiteral(" (%1)")).arg(number);
    if (kind == PresetKind::Gradients) return base + suffix;
    const auto bytes = base.toUtf8();
    qsizetype size = std::min(bytes.size(), 256 - suffix.size());
    while (size && size < bytes.size() && (bytes.at(size) & 0xc0) == 0x80) --size;
    const QString prefix = QString::fromUtf8(bytes.constData(), size);
    // À 256 caractères, tous les caractères sont ASCII.
    return (prefix.size() + suffix.size() == 256 ? prefix.chopped(1) : prefix).trimmed() + suffix;
}

PresetGroupTarget choosePresetGroup(QWidget* parent, PresetKind kind, const QString& base, const QSet<QString>& used, int replaceable)
{
    if (parent && replaceable) {
        const bool brushes = kind == PresetKind::Brushes;
        QString message;
        if (replaceable == 1) {
            message = (brushes ? QObject::tr("Le groupe « %1 » contient déjà une de vos formes.")
                               : QObject::tr("Le groupe « %1 » contient déjà un dégradé.")).arg(base);
        } else {
            message = (brushes ? QObject::tr("Le groupe « %1 » contient déjà %2 de vos formes.")
                               : QObject::tr("Le groupe « %1 » contient déjà %2 dégradés.")).arg(base, QString::number(replaceable));
        }
        QMessageBox box(QMessageBox::Question, brushes ? QObject::tr("Importer des formes") : QObject::tr("Importer des dégradés"),
                        message, QMessageBox::Cancel, parent);
        box.setTextFormat(Qt::PlainText);
        box.setInformativeText(QObject::tr("Importez dans un nouveau groupe pour conserver « %1 ». Remplacer supprime les éléments de ce groupe, "
                                           "y compris ceux que vous avez modifiés. Cette opération est irréversible.").arg(base));
        auto* add = box.addButton(QObject::tr("Importer dans un nouveau groupe"), QMessageBox::AcceptRole);
        auto* replace = box.addButton(QObject::tr("Remplacer"), QMessageBox::DestructiveRole);
        box.setDefaultButton(add);
        box.setEscapeButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() == replace) return {presetGroupName(kind, base, 1), true};
        if (box.clickedButton() != add) return {};
    }
    for (int n = 1; ; ++n) {
        const auto name = presetGroupName(kind, base, n);
        if (!used.contains(name)) return {name};
    }
}

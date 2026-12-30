// Sélecteur et menu communs aux paramètres prédéfinis des réglages.
#pragma once

#include "icons.h"

#include <QComboBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QToolButton>

struct TonalPresetRow {
    QComboBox* names;
    QToolButton* gear;
    QAction *save, *load, *remove;
};

// Vrai si le fichier dépasse limit, après l'avoir dit : la taille et la limite, en octets ; arrondies, elles se confondraient
// (PhotoCraft #19829)
inline bool presetTooLarge(QWidget* parent, const QString& title, const QFile& file, qint64 limit)
{
    if (file.size() <= limit) return false;
    const QLocale here;
    QMessageBox::warning(parent, title,
                         QObject::tr("Ce fichier de paramètres est trop gros : %1 octets, pour %2 octets au plus.").arg(here.toString(file.size()), here.toString(limit)));
    return true;
}

inline TonalPresetRow makeTonalPresetRow(QWidget* row, const QString& prefix, const QString& title)
{
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* names = new QComboBox;
    names->setObjectName(prefix);
    names->setAccessibleName(title);
    names->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    names->setMinimumContentsLength(12);
    layout->addWidget(names, 1);
    auto* gear = new QToolButton;
    gear->setObjectName(prefix + QStringLiteral("Menu"));
    gear->setIcon(icons::get(QStringLiteral("settings")));
    gear->setAutoRaise(true);
    gear->setPopupMode(QToolButton::InstantPopup);
    gear->setToolTip(title);
    auto* menu = new QMenu(gear);
    gear->setMenu(menu);
    auto* save = menu->addAction(QObject::tr("Enregistrer le paramètre prédéfini…"));
    auto* load = menu->addAction(QObject::tr("Charger le paramètre prédéfini…"));
    menu->addSeparator();
    auto* remove = menu->addAction(QObject::tr("Supprimer le paramètre prédéfini actif"));
    save->setObjectName(prefix + QStringLiteral("Save"));
    load->setObjectName(prefix + QStringLiteral("Load"));
    remove->setObjectName(prefix + QStringLiteral("Delete"));
    layout->addWidget(gear);
    return {names, gear, save, load, remove};
}

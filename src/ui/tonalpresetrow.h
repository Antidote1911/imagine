// Sélecteur et menu communs aux paramètres prédéfinis de Niveaux et Courbes.
#pragma once

#include "icons.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>

struct TonalPresetRow {
    QComboBox* names;
    QToolButton* gear;
    QAction *save, *load, *remove;
};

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

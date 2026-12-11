// Edition › Raccourcis clavier… : la boîte « Raccourcis clavier et menus » de Photoshop, onglet « Raccourcis
// clavier », pour les menus de l'application. Les raccourcis se changent dans la colonne « Raccourci » ; un
// raccourci déjà pris est retiré à l'autre commande, avec un avertissement.
#pragma once

#include <QString>

#include <optional>
#include <vector>

class QWidget;

struct ShortcutEntry {
    QString id;
    QString path;  // menus, séparés par /
    QString label; // libellé de la commande
    QString defaults; // raccourci de Photoshop (vide : aucun)
    QString keys;     // raccourci actuel (format portable de QKeySequence)
    bool hidden = false; // onglet Menus : commande masquée
    int color = 0;       // onglet Menus : couleur (ColorMenu::colorNames)
};

// Renvoie les entrées avec leurs nouveaux raccourcis, ou rien si l'utilisateur annule.
// tab : 0 « Raccourcis clavier », 1 « Menus »
std::optional<std::vector<ShortcutEntry>> askShortcuts(QWidget* parent, std::vector<ShortcutEntry> entries, int tab = 0);

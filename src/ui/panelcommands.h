#pragma once
#include <QString>
#include <vector>
class QAction;
class QMenu;

// Lignes des menus de panneau auxquelles la boîte Raccourcis clavier peut donner une touche (PhotoCraft,
// panel_docking::shortcut_panel_rows), dans tous les états des panneaux. Une ligne qui reprend une commande
// existante en garde l'identifiant : une seule action pour les deux. Les lignes toujours grisées et les jeux
// d'outils enregistrés, propres à un fichier, n'en font pas partie.
struct PanelCommand {
    const char* id;
    const char* panel;             // nom du panneau
    const char* context;           // contexte de traduction de la ligne ; nul : le libellé de la commande partagée
    const char* text;              // son libellé français
    const char* other = nullptr;   // libellé dans un autre état du panneau
    QString label() const;
    QString menuId() const; // ce qui la nomme dans Édition › Menus : « panel:<panneau>/<commande> » (PhotoCraft #14447)
};

const std::vector<PanelCommand>& panelCommands();
// La ligne d'un menu rempli par le panneau ; nulle si l'état du panneau ne la montre pas. `shared` est le libellé de
// la commande partagée.
QAction* panelRow(const QMenu& menu, const PanelCommand& command, const QString& shared);

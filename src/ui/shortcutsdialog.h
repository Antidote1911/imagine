// Edition › Raccourcis clavier… : la boîte « Raccourcis clavier et menus » de Photoshop, onglet « Raccourcis
// clavier », pour les menus de l'application. Les raccourcis se changent dans la colonne « Raccourci » ; un
// raccourci déjà pris est retiré à l'autre commande, avec un avertissement.
#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <optional>
#include <vector>

class QWidget;
namespace kys {
struct Set;
}

struct ShortcutEntry {
    QString id;
    QString path;  // menus, séparés par /
    QString label; // libellé de la commande
    QString defaults; // raccourci de Photoshop (vide : aucun)
    QString keys;     // raccourci actuel (format portable de QKeySequence)
    bool hidden = false; // onglet Menus : commande masquée
    int color = 0;       // onglet Menus : couleur (ColorMenu::colorNames)
    int tool = -1;       // sélection d'un outil (Tool), une lettre de A à Z
    bool held = false;   // commande temporaire du panneau Outils, active tant que la touche est enfoncée
    QStringList importNames{}; // noms originaux et traduits, quelle que soit la langue de la fenêtre
    QString panel{};             // panneau dont le menu porte la commande : rangée dans « Menus des panneaux »
    bool shortcutOnly = false;
    bool panelOnly = false; // seulement dans le menu d'un panneau, ou espace de travail supprimé : absente de l'onglet Menus
    QStringList alternates{}; // format portable, après le raccourci principal
    QStringList bindings() const;
    QStringList defaultBindings() const;
    void setBindings(QStringList list);
    bool toolCommand = false; // commande d'un outil, rangée avec les outils ; ses touches suivent la règle des menus
    QString scope{};        // touche d'un espace de travail (taskspacekeys.h) : elle n'y rencontre que les autres touches de cet espace
    bool scopeTool = false; // un outil de l'espace
    int same = -1;          // le même outil dans la barre d'outils (Tool)
    bool inTools() const { return tool >= 0 || held || toolCommand; }
};

constexpr int maxShortcutAlternates = 8; // prefs/shortcuts.rs de PhotoCraft
QStringList defaultAlternateKeys(const QString& id);

// Un raccourci de menu (format portable) contient Ctrl ou une touche de fonction (règle de Photoshop) ; vide : permis
bool menuKeysAllowed(const QString& keys);
// Vide sauf si le système intercepte cette combinaison avant Imagine.
QString reservedShortcutWarning(const QString& keys);
// « Résumer… » : page HTML des commandes qui ont un raccourci, par menu
QString shortcutsSummary(const std::vector<ShortcutEntry>& entries);

// Onglet Menus : les lignes des menus de panneau (PhotoCraft #14447), « panel:<panneau>/<commande> », et le choix de « Menu
// pour », gardé même après Annuler
struct PanelMenuRows {
    std::vector<ShortcutEntry> rows;
    int shown = 0;
    bool applyToAll = false; // onglet Raccourcis clavier : « Appliquer à toutes les commandes », gardé de même
    std::vector<ShortcutEntry> submenus{}; // sous-menus de l'application (PhotoCraft #14338) : id « Edit > Paste Special », path du menu affiché
};

// Renvoie les entrées avec leurs nouveaux raccourcis, ou rien si l'utilisateur annule.
// tab : 0 « Raccourcis clavier », 1 « Menus »
std::optional<std::vector<ShortcutEntry>> askShortcuts(QWidget* parent, std::vector<ShortcutEntry> entries, int tab, int& category, const kys::Set* incoming = nullptr,
                                                        bool legacyUndoActive = false, PanelMenuRows* panelMenus = nullptr);

// Ensembles nommés (PhotoCraft #14450 pour les menus, #14326 pour les raccourcis clavier) : une copie nommée des
// réglages, gardée dans un fichier du dossier des réglages (menu-sets/*.mnu, shortcut-sets/*.kys) dont le nom est
// celui de l'ensemble. Chaque ligne nomme une commande changée et ses attributs (menus : visible, color ; raccourcis :
// keys). L'ensemble en usage est dans les réglages (menus/set, keyboard/set ; vide : « Imagine par défaut »).
using SetRows = std::map<QString, std::map<QString, QString>>;
QString menuSetsFolder();
QString shortcutSetsFolder();
QString menuSetsDefaultsName(); // « Imagine par défaut »
bool writeSetFile(const QString& path, const QString& root, const SetRows& rows);
std::optional<SetRows> readSetFile(const QString& path, const QString& root); // rien : illisible ou mal formé
// Le chemin d'un nouvel ensemble ; par défaut la boîte Enregistrer du système (les tests la remplacent). Vide : annulé.
inline std::function<QString(QWidget* parent, const QString& suggested)> askSetFile;

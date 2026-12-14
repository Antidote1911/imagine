// Panneau Actions (Fenêtre › Actions) : des ensembles d'actions, chaque action une suite d'étapes. Une étape est une
// commande de menu (son identifiant, celui du catalogue des menus) et, si la commande ouvre une boîte de dialogue,
// les réglages de la boîte relevés à l'enregistrement, rejoués à la lecture (la boîte s'ouvre quand l'étape a sa
// commande de boîte de dialogue activée). Les actions sont gardées en JSON.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace img {

// Étape « Arrêter » (Insérer un point d'arrêt…) : values[0] vaut « 1 » si on peut continuer, values[1] est le message
inline constexpr const char* kActionStopCommand = "actions.stop";

struct ActionStep {
    std::string command;             // identifiant de la commande (« image.adjustments.invert »)
    std::string label;               // libellé affiché (« Inverser »)
    bool enabled = true;             // case de la colonne de gauche
    bool dialog = false;             // commande de boîte de dialogue : la boîte s'ouvre à la lecture
    bool hasDialog = false;          // la commande a ouvert une boîte à l'enregistrement
    std::vector<std::string> values;  // réglages de la boîte, dans l'ordre de ses champs
    std::vector<std::string> details; // les mêmes, lisibles (« Rayon : 4,5 pixels »), sous l'étape dans le panneau
    bool operator==(const ActionStep&) const = default;
};

struct Action {
    std::string name;
    int functionKey = 0; // F1…F15 (0 : aucune)
    bool shift = false, ctrl = false;
    int color = 0;       // couleur de l'affichage en boutons (0 : aucune)
    std::vector<ActionStep> steps;
    bool operator==(const Action&) const = default;
};

struct ActionSet {
    std::string name;
    std::vector<Action> actions;
    bool operator==(const ActionSet&) const = default;
};

std::string actionsToJson(const std::vector<ActionSet>& sets);
std::optional<std::vector<ActionSet>> actionsFromJson(const std::string& text);

// « <base> n » : le premier numéro libre parmi names
std::string nextActionName(const std::vector<std::string>& names, const std::string& base);

// Fichier › Automatisation › Traitement par lots… : les fichiers d'un dossier que le traitement ouvre (images
// reconnues par extension), triés ; recursive : sous-dossiers compris
std::vector<std::string> batchFiles(const std::string& folder, bool recursive, const std::vector<std::string>& extensions);
// Nom du fichier de destination : nom du document, numéro de série s'il est donné (« photo_3 »), extension
std::string batchFileName(const std::string& stem, int serial, const std::string& extension);

} // namespace img

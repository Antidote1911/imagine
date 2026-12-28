// Panneau Actions (Fenêtre › Actions) : des ensembles d'actions, chaque action une suite d'étapes. Une étape est une
// commande de menu (son identifiant, celui du catalogue des menus) et, si la commande ouvre une boîte de dialogue,
// les réglages de la boîte relevés à l'enregistrement, rejoués à la lecture (la boîte s'ouvre quand l'étape a sa
// commande de boîte de dialogue activée). Les actions sont gardées en JSON.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace img {

class Document;

// Étape « Arrêter » (Insérer un point d'arrêt…) : values[0] vaut « 1 » si on peut continuer, values[1] est le message
inline constexpr const char* kActionStopCommand = "actions.stop";
// Étape d'un fichier .atn sans équivalent dans Imagine, gardée telle quelle : la lecture s'y arrête (core/psd/atn.h)
inline constexpr const char* kActionPhotoshopStep = "actions.photoshopStep";

struct ActionStep {
    std::string command;             // identifiant de la commande (« image.adjustments.invert »)
    std::string label;               // libellé affiché (« Inverser »)
    bool enabled = true;             // case de la colonne de gauche
    bool dialog = false;             // commande de boîte de dialogue : la boîte s'ouvre à la lecture
    bool hasDialog = false;          // la commande a ouvert une boîte à l'enregistrement
    std::vector<std::string> values;  // réglages de la boîte, dans l'ordre de ses champs
    std::vector<std::string> details; // les mêmes, lisibles (« Rayon : 4,5 pixels »), sous l'étape dans le panneau
    std::string photoshop{};          // étape venue d'un .atn : son évènement en base64, réécrit tant que les réglages ne changent pas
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

// Étape que Photoshop passe sans rien dire, parce qu'elle n'a rien à changer : Désélectionner sans sélection, Disposition d'un
// calque déjà à sa place (PhotoCraft #8457)
bool nothingToDo(const Document& doc, const ActionStep& step);

std::string actionsToJson(const std::vector<ActionSet>& sets);
std::optional<std::vector<ActionSet>> actionsFromJson(const std::string& text);

// Fichier › Scripts › Parcourir… (règle de PhotoCraft) : un script est du JSON (liste d'étapes, ou objet { "steps": … }),
// ou une commande par ligne, « commande.id » suivie si besoin des réglages de sa boîte en liste JSON
// au format des actions (« filter.blur.gaussianBlur ["s:4.5"] ») ; lignes vides et commentaires (« # », « // ») ignorés. Une étape JSON est
// « id », [id, [réglages]] ou { "command": id, "values": [réglages] }. Rend faux avec la raison.
bool parseScript(const std::string& text, std::vector<ActionStep>& out, std::string& error);
// ExtendScript de Photoshop (.js, .jsx, .jsxbin, .psjs, .ccjs) : refusé par Parcourir…
bool isExtendScript(const std::string& path);

// « <base> n » : le premier numéro libre parmi names
std::string nextActionName(const std::vector<std::string>& names, const std::string& base);

// Fichier › Automatisation › Traitement par lots… : la dénomination des fichiers, faite des éléments des listes de
// Photoshop, dans leur ordre
enum class BatchName {
    DocName, DocNameLower, DocNameUpper, Serial1, Serial2, Serial3, Serial4, LetterLower, LetterUpper,
    DDMMYY, MMDD, MMDDYY, YYMMDD, YYYYMMDD, YYDDMM, DDMM, Extension, ExtensionUpper, None, Text
};
struct BatchNamePart {
    BatchName kind = BatchName::None;
    std::string text; // BatchName::Text : le texte saisi
    bool operator==(const BatchNamePart&) const = default;
};
struct BatchDate {
    int year = 2000, month = 1, day = 1;
};
// Compatibilité des noms (cases Windows, Mac OS, Unix) : les caractères interdits deviennent « _ »
struct BatchCompat {
    bool windows = true, mac = false, unixLike = false; // « unix » est une macro de certains compilateurs
    bool operator==(const BatchCompat&) const = default;
};
// Nom du fichier : les éléments mis bout à bout (extension : avec son point, « .jpg ») ; serial : numéro de ce
// document (le premier vaut le n° de série de départ)
std::string batchFileName(const std::vector<BatchNamePart>& parts, const std::string& stem, const std::string& extension, int serial, BatchDate date,
                          BatchCompat compat = {});

} // namespace img

// Image › Variables et ensembles de données (graphismes pilotés par les données) : les règles de PhotoCraft
// (crates/doc/src/variables.rs, crates/engine-core/src/cmd/variables_cmds.rs). Une variable lie la visibilité, le texte
// ou les pixels d'un calque à un nom ; un ensemble de données donne une valeur à chaque variable. Appliquer un ensemble
// change le document ; Fichier › Exporter › Ensembles de données sous forme de fichiers en écrit un fichier par
// ensemble, Fichier › Importer › Ensembles de données variables les lit dans un fichier CSV ou à tabulations.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace img {

class Document;

enum class VarKind : uint8_t { Visibility, Text, Pixels }; // Visibilité, Remplacement de texte, Remplacement des pixels
// Mise à l'échelle de l'image de remplacement dans le cadre du calque : Adapter, Remplir, Tel quel, Conformer
enum class PixelMethod : uint8_t { Fit, Fill, AsIs, Conform };

struct VariableDef {
    std::string name;   // unique ; c'est le nom des colonnes d'un fichier importé
    uint64_t layer = 0; // uid du calque
    VarKind kind = VarKind::Visibility;
    PixelMethod method = PixelMethod::Fit;
    uint8_t align = 4; // 0 … 8 : haut gauche, haut centre … bas droite ; 4 : centre
    bool clip = false; // Écrêter à la boîte englobante
    bool operator==(const VariableDef&) const = default;
};

struct DataValue {
    std::string variable;
    VarKind kind = VarKind::Visibility;
    bool visible = true; // Visibilité
    std::string text;    // texte, ou chemin de l'image de remplacement
    bool operator==(const DataValue&) const = default;
};

struct DataSet {
    std::string name;
    std::vector<DataValue> values; // une variable sans valeur garde celle du document
    const DataValue* get(const std::string& variable) const;
    bool operator==(const DataSet&) const = default;
};

struct Variables {
    std::vector<VariableDef> defs;
    std::vector<DataSet> dataSets;
    int active = -1; // dernier ensemble appliqué (-1 : aucun)
    bool empty() const { return defs.empty() && dataSets.empty(); }
    const VariableDef* def(const std::string& name) const;
    bool operator==(const Variables&) const = default;
};

// Supprimer un calque retire ses variables et leurs valeurs dans les ensembles (PhotoCraft #26707). boundLayers : les
// calques liés, lus avant la suppression ; dropUnbound : retire les variables de ceux qui n'y sont plus. Une variable
// dont le calque manquait déjà reste.
std::vector<uint64_t> boundLayers(const Document& doc);
void dropUnbound(Document& doc, const std::vector<uint64_t>& bound);
// Retire des ensembles les valeurs des variables names, sauf d'un nom qu'une variable porte encore
void dropValues(Variables& vars, const std::vector<std::string>& names);

// ---------------------------------------------------------------------------------------------- importation

// Codages du fichier (menu Codage de la boîte Importer un ensemble de données)
enum class DataEncoding : uint8_t { Automatic, Latin1, MacRoman, Utf8, Utf16, Cjk };
// Le texte UTF-8 du fichier ; Automatique lit l'UTF-8 valide (avec ou sans indicateur d'ordre) comme tel, un fichier qui
// commence par l'indicateur UTF-16 petit-boutiste comme de l'UTF-16 et tout autre comme de l'ISO Latin 1. Faux, avec
// error, pour un fichier invalide dans le codage choisi ou le codage Natif (CJK), pas encore lu (PhotoCraft non plus)
bool decodeDataSets(const std::vector<uint8_t>& bytes, DataEncoding encoding, std::string& text, std::string& error);

struct DataImportOptions {
    bool replace = true;          // Remplacer les ensembles de données existants (sinon : ajoutés à la suite)
    bool firstColumnNames = false; // Utiliser la première colonne pour les noms d'ensemble de données
    char delimiter = 0;           // 0 : tabulation si la première ligne en a une, sinon virgule
};
// Pourquoi un fichier ne convient pas aux variables du document
struct DataImportProblem {
    enum class Kind : uint8_t { EmptyFile, TooManyNames, TooFewNames, UnknownName, DuplicateName, MissingValue, ExtraValues } kind;
    std::string name; // UnknownName, DuplicateName
    size_t set = 0;   // MissingValue, ExtraValues : rang de l'ensemble (1 : première ligne après celle des noms)
};
// Les ensembles du fichier, vérifiés en entier avant d'être construits : la première ligne nomme les variables (une
// première colonne « DataSet » ou vide donne les noms des ensembles), chaque ligne suivante est un ensemble nommé
// « Ensemble de données N » (rang dans la liste après l'importation), ou d'après sa première colonne
// Faux, avec problem, pour un fichier qui ne convient pas
bool readDataSets(const Variables& vars, std::string_view text, const DataImportOptions& opts, std::vector<DataSet>& out,
                  DataImportProblem& problem, const std::string& numberedName = "Ensemble de données %1");

// Découpe d'une ligne CSV (guillemets doubles ; espaces autour d'un champ sans guillemets retirées)
std::vector<std::string> splitCsv(std::string_view line, char delim);

// ---------------------------------------------------------------------------------------------- exportation

struct DataExportNaming {
    std::string pattern = "{name}"; // {name}, {index} (trois chiffres), {number}, {paddedNumber}, {document}
    bool upperExtension = false;    // .PSD au lieu de .psd
    bool unix = false;              // Compatibilité Unix : les espaces deviennent des traits d'union
};
// Les noms des fichiers, un par ensemble (dans l'ordre), relatifs au dossier de destination ; faux, avec collision
// (les deux ensembles), quand deux ensembles donneraient le même fichier
bool dataSetFileNames(const Variables& vars, const std::string& documentName, const DataExportNaming& naming, std::vector<std::string>& names,
                      std::pair<std::string, std::string>& collision);

// Un nom de périphérique Windows (CON, NUL, COM1…) reçoit un « _ » avant son extension
std::string portableDeviceName(const std::string& name);

// ---------------------------------------------------------------------------------------------- application

// Une image de remplacement lue : son document (sa composition est l'image), ou une erreur ; missing : le fichier n'existe pas
struct LoadedImage {
    std::shared_ptr<const Document> doc;
    bool missing = false;
    std::string error;
};
using ImageLoader = std::function<LoadedImage(const std::string& path)>;

enum class ApplyResult : uint8_t { Applied, LockedText, MissingFile, BadFile, NoPixels };
// Applique l'ensemble set au document (visibilité, texte, pixels). Rien n'est changé si un texte d'un calque verrouillé
// (Tout verrouiller) serait remplacé, si une image manque ou ne se lit pas (path : le fichier en cause), ou si une image
// viserait un calque de remplissage ou une forme (path : le nom du calque, PhotoCraft #34895).
// textChanged : les calques de texte à redessiner (indices)
ApplyResult applyDataSet(Document& doc, const Variables& vars, const DataSet& set, const ImageLoader& load, std::vector<int>& textChanged,
                         std::string& path);

} // namespace img

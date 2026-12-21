// Fichiers de nuancier (F04.14 de PhotoCraft) : nuanciers `.aco` et tables de couleurs `.act` de Photoshop, fichiers
// d'échange `.ase`, palettes GIMP `.gpl` et propriétés personnalisées CSS, lus en groupes (SwatchGroup) de nuances
// (SwatchEntry) et réécrits.
//
// Chaque couleur reste dans son modèle (SwatchColor) : une nuance CMJN garde ses encres et une nuance Lab ses valeurs
// d'une lecture à une écriture. Ce qu'un format ne peut pas garder est signalé (SwatchReport), pas perdu en silence.
//
// Portage de craft-libs, crates/color-ui/src/palette.rs et palette/{aco,ase,reader,text}.rs.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace img {

struct CmykSpace;

// Format d'un fichier de nuancier
enum class SwatchFormat : uint8_t {
    Aco, // nuancier de Photoshop (binaire, versions 1 et 2) : RVB, TSL, CMJN, Lab et gris nommés, sans groupes ;
         // les couleurs de nuanciers (livres de couleurs) sont gardées telles quelles
    Act, // table de couleurs de Photoshop (768 octets de RVB, plus un nombre et un indice transparent facultatifs) :
         // RVB 8 bits sans noms, reconnue à son nom seulement (les octets n'ont pas de signature)
    Ase, // fichier d'échange de nuances d'Adobe (binaire) : RVB, CMJN, Lab et gris, globales, tons directs ou
         // quadrichromie, en groupes
    Gpl, // palette GIMP (texte) : RVB 8 bits nommé ; groupes en lignes de commentaire « # Group: »
    Css, // propriétés personnalisées CSS sur :root (« --brand-blue: #3e63dd; »), un commentaire par groupe ;
         // écriture seule
    Acb, // livre de couleurs Adobe, en RVB, CMJN ou Lab (lecture seule)
};

// Formats disponibles en écriture, dans l’ordre du menu Exporter
inline constexpr std::array<SwatchFormat, 5> kSwatchFormats = {SwatchFormat::Aco, SwatchFormat::Act, SwatchFormat::Ase, SwatchFormat::Gpl,
                                                               SwatchFormat::Css};

// Extension du format, sans le point (« aco »)
const char* swatchExtension(SwatchFormat f);
// Format que nomme l'extension du nom de fichier (sans tenir compte de la casse)
std::optional<SwatchFormat> swatchFormatFromName(std::string_view fileName);
// Le format se lit-il (tous sauf CSS)
bool swatchCanRead(SwatchFormat f);
// Format des octets : les signatures ASEF et 8BCB, « GIMP Palette » en première ligne, un en-tête .aco qui se lit ; sinon
// l'extension du nom ; sinon .act par la longueur (768 ou 772 octets), les octets n'ayant pas de signature
std::optional<SwatchFormat> sniffSwatchFormat(const std::vector<uint8_t>& bytes, std::string_view fileName);

// Couleur d'une nuance, dans son modèle
struct SwatchColor {
    enum class Model : uint8_t {
        Rgb,  // RVB codé, 0 à 1, dans l'espace de travail RVB
        Hsb,  // teinte 0 à 360°, saturation et luminosité 0 à 1 (une vue d'une couleur RVB)
        Cmyk, // encres cyan, magenta, jaune et noir, 0 à 1, dans l'espace de travail CMJN
        Lab,  // L* 0 à 100, a*, b* (D50)
        Gray, // encre noire 0 à 1 (0 : blanc), comme le N de Photoshop
        Book, // espace non modélisé (couleur de nuancier d'un .aco), gardé tel quel pour l'aller-retour ; noir à l'écran
    };
    Model model = Model::Rgb;
    std::array<float, 4> v{};          // Rgb, Hsb, Lab : les trois premières ; Cmyk : les quatre ; Gray : v[0]
    uint16_t bookSpace = 0;            // Book : identifiant de l'espace lu dans le fichier
    std::array<uint16_t, 4> bookValues{}; // Book : les quatre valeurs lues, intactes

    static SwatchColor rgb(float r, float g, float b) { return {Model::Rgb, {r, g, b, 0}}; }
    static SwatchColor hsb(float h, float s, float b) { return {Model::Hsb, {h, s, b, 0}}; }
    static SwatchColor cmyk(float c, float m, float y, float k) { return {Model::Cmyk, {c, m, y, k}}; }
    static SwatchColor lab(float l, float a, float b) { return {Model::Lab, {l, a, b, 0}}; }
    static SwatchColor gray(float k) { return {Model::Gray, {k, 0, 0, 0}}; }
    static SwatchColor book(uint16_t space, std::array<uint16_t, 4> values) { return {Model::Book, {}, space, values}; }

    // La couleur en sRVB codé pour l'affichage : CMJN par cmyk (nullptr : le profil couché intégré de color.h), Lab par
    // la formule D50, TSL et gris directement ; une couleur Book est noire.
    // Écart : PhotoCraft passe le Lab et le gris par les profils Lab D50 et sGray de son gestionnaire de couleurs
    // (colorimétrie relative, compensation du point noir) ; ici le Lab passe par labToSrgb (D50, Bradford), qui est
    // aussi le repli de PhotoCraft, et le gris par sa valeur (le profil sGray a la courbe du sRVB).
    std::array<float, 3> toSrgb(const CmykSpace* cmyk = nullptr) const;

    bool operator==(const SwatchColor&) const = default;
};

// Marque d'une nuance : son genre dans un .ase, ou la nuance Repérage intégrée
enum class SwatchKind : uint8_t {
    Process,      // quadrichromie (par défaut)
    Global,       // globale
    Spot,         // ton direct
    Registration, // Repérage : la couleur CMJN globale qui s'imprime sur toutes les plaques
};

// Contenu d'une nuance
enum class SwatchPaint : uint8_t {
    Color,    // une couleur
    Tint,     // une teinte d'une nuance de base nommée, avec la couleur qui en résulte
    Gradient, // un dégradé (sa valeur est celle de l'hôte, par le nom de la nuance)
    Pattern,  // un motif (idem)
    None,     // la nuance Sans
};

// Une nuance nommée
struct SwatchEntry {
    std::string name;
    SwatchPaint paint = SwatchPaint::Color;
    SwatchColor color;     // Color et Tint
    std::string tintBase;  // Tint : nom de la nuance de base
    float tint = 1;        // Tint : 0 à 1
    SwatchKind kind = SwatchKind::Process; // marque lue dans le fichier

    // Nuance de quadrichromie d'une couleur
    static SwatchEntry make(std::string name, const SwatchColor& color)
    {
        SwatchEntry e;
        e.name = std::move(name);
        e.color = color;
        return e;
    }
    // Nuance de quadrichromie d'un autre contenu (dégradé, motif, Sans)
    static SwatchEntry withPaint(std::string name, SwatchPaint paint)
    {
        SwatchEntry e;
        e.name = std::move(name);
        e.paint = paint;
        return e;
    }

    // Sa couleur : celle d'une couleur ou d'une teinte, sinon nullptr
    const SwatchColor* colorOf() const { return paint == SwatchPaint::Color || paint == SwatchPaint::Tint ? &color : nullptr; }
    // Nuance réservée : Sans ou Repérage
    bool isReserved() const { return kind == SwatchKind::Registration || paint == SwatchPaint::None; }

    bool operator==(const SwatchEntry&) const = default;
};

// Groupe nommé de nuances, comme le panneau Nuancier les montre. Un fichier sans groupes se lit en un groupe nommé
// d'après le fichier.
struct SwatchGroup {
    std::string name;
    std::vector<SwatchEntry> entries; // dans l'ordre d'affichage
    bool operator==(const SwatchGroup&) const = default;
};

// Une chose qu'une lecture ou une écriture n'a pas pu garder
struct SwatchNote {
    enum class Kind : uint8_t {
        BookColors,      // couleurs de nuanciers lues en noir, ou laissées de côté par un format qui ne les tient pas
        Skipped,         // couleurs .ase d'un modèle non lu, sautées
        GroupsFlattened, // le format n'a pas de groupes : une seule liste (count vaut 0)
        ConvertedToRgb,  // le format n'a que du RVB 8 bits : CMJN, Lab et gris convertis
        KindsDropped,    // le format n'a ni tons directs ni globales : écrites en quadrichromie
        Truncated,       // un .act tient 256 couleurs au plus : le reste est laissé de côté
        NamesCut,        // noms coupés à ce que le format tient (1024 unités UTF-16)
        TransparentKept, // lecture d'un .act dont la fin nomme un indice transparent : count est le n° de la couleur (à
                         // partir de 1)
        PaintsSkipped,   // le format ne tient que des couleurs : dégradés, motifs et Sans sautés
    };
    Kind kind = Kind::BookColors;
    size_t count = 0;
    bool operator==(const SwatchNote&) const = default;
};

// Ce qu'une lecture ou une écriture n'a pas pu garder, dans l'ordre où c'est apparu
struct SwatchReport {
    std::vector<SwatchNote> notes;
    bool operator==(const SwatchReport&) const = default;
};

// Pourquoi un fichier de nuancier ne se lit pas ou ne s'écrit pas
struct SwatchError {
    enum class Kind : uint8_t {
        UnknownFormat, // ni le contenu ni le nom ne disent ce qu'est le fichier
        CannotRead,    // le format s'écrit seulement (CSS)
        CannotWrite,   // le format se lit seulement (ACB)
        Malformed,     // fichier tronqué ou mal formé, avec le message de l'analyse
        Empty,         // rien à écrire (aucune nuance dans aucun groupe)
    };
    Kind kind = Kind::UnknownFormat;
    SwatchFormat format = SwatchFormat::Aco; // CannotRead, CannotWrite et Malformed
    std::string message;                     // Malformed
    bool operator==(const SwatchError&) const = default;
};
// Phrase qui décrit l'erreur, à montrer
std::string swatchErrorText(const SwatchError& e);

struct SwatchReadResult {
    std::vector<SwatchGroup> groups;
    SwatchReport report;
    std::optional<SwatchError> error; // présente : groups et report sont vides
};
struct SwatchWriteResult {
    std::vector<uint8_t> bytes;
    SwatchReport report;
    std::optional<SwatchError> error; // présente : bytes et report sont vides
};

// Lit un fichier de nuancier : le format d'après le contenu (sniffSwatchFormat), .act d'après fileName. Les couleurs
// hors groupe vont dans un groupe nommé d'après le fichier (sans extension) ; une nuance sans nom devient
// « Nuancier N ». Les noms sont ramenés à une ligne.
SwatchReadResult readSwatches(const std::vector<uint8_t>& bytes, std::string_view fileName);
// Écrit groups au format format, avec ce que le format n'a pas pu garder
SwatchWriteResult writeSwatches(const std::vector<SwatchGroup>& groups, SwatchFormat format);

// Nuances que le format peut porter : celles qui ont une couleur (dégradés, motifs et Sans ne comptent pas)
size_t countSwatches(const std::vector<SwatchGroup>& groups);

// Nuancier par défaut de PhotoCraft (46 couleurs RVB en cinq groupes : Gris, les primaires et secondaires RVB exactes,
// Pastel, Pur et Foncé), ce que rétablit Réinitialiser le nuancier
std::vector<SwatchGroup> defaultSwatches();

} // namespace img

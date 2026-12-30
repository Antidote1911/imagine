// Enregistrement d'un document en PDF (Fichier › Enregistrer sous, Enregistrer une copie), porté de PhotoCraft
// (crates/io/src/pdf.rs et l'écrivain de craft-pdf) : une page par image aplatie sur du blanc, en RVB, en gris ou en CMJN et
// avec son profil ICC, par-dessus laquelle les
// calques simples du haut restent des tracés et du texte que l'on peut sélectionner. Le texte visible est fait de
// contours ; la sélection vient d'une police Type 3 vide avec sa table ToUnicode. Les tons directs suivent en /Separation.
#pragma once

#include "color.h"
#include "document.h"
#include "layer.h"

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace img {

struct PdfPathElement {
    enum class Kind : uint8_t { Move, Line, Cubic, Close };
    Kind kind = Kind::Close;
    std::array<double, 6> p{};
};

// Une couleur dans les couches de l'image de sa page : 1 (gris), 3 (RVB) ou 4 (CMJN) valeurs de 0 à 1
using PdfColor = std::vector<double>;

struct PdfStroke {
    PdfColor color;
    double width = 1;
    int cap = 0, join = 0; // numéros du PDF
    double miterLimit = 10;
    std::vector<double> dashes;
    double dashOffset = 0;
};

struct PdfPath {
    std::vector<PdfPathElement> elements;
    std::optional<PdfColor> fill;
    bool evenOdd = false;
    std::optional<PdfStroke> stroke;
};

// Un morceau de texte invisible, que l'on peut sélectionner et copier
struct PdfSelection {
    std::u32string text;
    std::array<double, 6> matrix{}; // un caractère : un demi de large, de -0,25 à 1 de haut
    int line = 0; // les morceaux d'une même ligne vont dans le même objet texte
};

// Un calque gardé en vecteurs : ses tracés, puis son texte sélectionnable (pixels du document, y vers le bas)
struct PdfVectorLayer {
    std::vector<PdfPath> paths;
    std::vector<PdfSelection> selection;
};

// Une feuille imprimée : l'image n'en occupe qu'une partie. Mesures en points depuis le coin haut gauche de la feuille ; les
// tracés de la page sont alors aussi en points
struct PdfSheet {
    double width = 0, height = 0;
    std::array<double, 4> image{}; // gauche, haut, largeur, hauteur
    PdfColor background;           // vide : blanc
    bool mirror = false;           // image et tracés retournés de gauche à droite
};

// Une encre d'un ton direct, imprimée en surimpression par-dessus l'image et les tracés
struct PdfPlate {
    std::string name;                 // UTF-8
    std::array<float, 4> cmyk{};      // aperçu de l'encre pleine ; sans encre : le papier
    std::array<float, 3> rgb{};       // sa couleur (sRVB) et sa Densité, décrites dans les métadonnées seulement
    float solidity = 0;
    std::vector<uint8_t> px;          // 8 bits, 255 : encre pleine ; à la taille de la page
};

struct PdfImagePage {
    int width = 0, height = 0;         // pixels
    double dpi = 72;                   // la page mesure pixels / dpi × 72 points
    int channels = 3;                  // 1 : gris, 3 : RVB, 4 : CMJN (0 : pas d'encre)
    std::vector<uint8_t> px;           // 8 bits par couche, ligne après ligne ; vide avec des tons directs : eux seuls
    IccProfilePtr profile;             // incorporé (ICCBased), pour l'image et les tracés ; nullptr : couleurs du périphérique
    std::optional<PdfSheet> sheet;     // vide : la page est l'image
    std::string label;                 // étiquette de page (UTF-8) ; vide : le numéro
    std::vector<PdfVectorLayer> vectors; // du bas vers le haut
    std::vector<PdfPlate> plates;        // la première imprimée dessous
    std::vector<Note> notes;             // annotations de texte, à leur place dans l'image ; ignorées avec une feuille
};

// Police de sélection : au plus 255 caractères différents
class PdfSelectionFont {
public:
    static constexpr size_t kMaxChars = 255;
    void add(const std::u32string& text) { chars_.insert(text.begin(), text.end()); }
    size_t size() const { return chars_.size(); }
    std::optional<std::string> encode(const std::u32string& text) const; // codes en hexadécimal
    std::array<std::string, 3> objects(size_t first) const;              // police, caractère vide, table ToUnicode
private:
    std::set<char32_t> chars_;
};

std::u32string utf32(const std::string& utf8);

// « All » (toutes les encres) et « None » (aucune) ont un sens propre dans un espace /Separation : l'encre d'un ton direct de ce nom
// s'imprimerait partout, ou nulle part
bool pdfReservedInk(const std::string& name);
// Les noms d'encre écrits pour ces tons directs, uniques là où un nom réservé a dû changer : « All » devient « Spot All »
std::vector<std::string> pdfInkNames(const std::vector<PdfPlate>& plates);
// L'espace /Separation d'un ton direct, sous ce nom d'encre
std::string pdfInkSpace(const PdfPlate& plate, const std::string& name);
// L'état graphique de la surimpression : une encre n'y efface pas les autres
inline constexpr const char* kPdfOverprint = "<< /Type /ExtGState /OP true /op true /OPM 1 >>";

// Le document PDF, ou vide si une page est vide ou si un nombre n'est pas fini. xmp : paquet de métadonnées, title : titre du
// document (vides : aucun)
// L'avancement d'un PDF : l'image aplatie en a cette part, la compression le reste
constexpr double kPdfComposed = 0.3;
std::string documentPdf(const std::vector<PdfImagePage>& pages, const std::string& xmp, const std::string& title = {});
// Les encres du document sur le rectangle r (blanc hors du document), dans l'ordre des couches : toutes celles d'un document
// Multicouche, où une couche alpha est de l'encre noire là où elle n'est pas sélectionnée ; ailleurs, les tons directs
std::vector<PdfPlate> pdfPlates(const Document& doc, Rect r);
// Le paquet de métadonnées avec la description de ces encres ; sans encre ou s'il est illisible, le paquet tel quel
std::string xmpWithPlates(std::string xmp, const std::vector<PdfPlate>& plates);

// Un calque dont l'aspect ne dépend que de lui : visible, Normal, à 100 %, sans masque, écrêtage, effet ni fusion
// avancée. Seuls ces calques peuvent rester en vecteurs, en haut de la pile
bool pdfPlainLayer(const Layer& l);
// Calque de forme représentable : un seul sous-tracé fermé, fond uni, contour centré et opaque
std::optional<PdfPath> pdfShape(const Layer& l, const DocumentColor& c);

} // namespace img

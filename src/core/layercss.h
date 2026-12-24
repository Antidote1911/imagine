// Calque › Copier CSS : la CSS des calques choisis, sous la forme qu'écrit Photoshop (règles de PhotoCraft,
// crates/engine-vector/src/cmd/layer_css_cmds.rs). Chaque calque est une classe nommée d'après lui ; dans l'ordre :
// texte (font-size, font-family, color, line-height, text-align, d'après son premier caractère et son premier paragraphe),
// border-radius d'un rectangle ou d'une ellipse dynamiques, fond (background-color d'une couleur unie, sinon
// background-image « nom.png »), opacity si elle n'est pas de 100 %, position absolue (left, top, width,
// height ; pas de taille pour le texte de point, placé d'après sa police ; un groupe prend son plan de travail ou toute la
// zone de travail), z-index (rang depuis le bas, un groupe comptant deux places).
#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace img {

class Document;
struct Rect;
struct TextContent;

// La commande est-elle possible : un seul calque choisi, qui a de quoi être placé (pas un calque de réglage, pas
// un calque de remplissage sans masque vectoriel, pas une forme masquée ni un objet dynamique), dans un document qui n'est ni
// en CMJN, ni en niveaux de gris, ni en Lab, ni en couleurs indexées
bool canCopyCss(const Document& doc);
// La CSS du calque choisi (et de tout le contenu d'un groupe), en haut d'abord ; vide s'il n'y a rien à écrire.
// defaultFamily : la police d'un texte sans famille.
// ink : les mesures d'un texte de point, dans son espace ; sans elles, il est placé au coin de ses pixels
struct CssInk {
    std::array<double, 4> ink{}; // gauche, haut, droite, bas de l'encre
    double baseline = 0;         // première ligne de base
    double cap = 0;              // hauteur des capitales
};
using CssInkOf = std::function<std::optional<CssInk>(const TextContent&)>;
std::string layerCss(const Document& doc, const std::string& defaultFamily, const CssInkOf& ink = {});

// Formats de Photoshop, exposés pour les tests
std::string cssNumber(double v);   // trois décimales au plus, arrondies, sans zéros inutiles
std::string cssPosition(double v); // left et top : coupés après trois décimales
// Où Photoshop place un texte de point, d'après ses pixels pix, ses mesures, son corps et la hauteur de sa ligne en pixels
std::pair<double, double> cssPointText(Rect pix, const CssInk& m, double size, double lineHeight);
std::string cssClassName(const std::string& name);
std::string cssQuoted(const std::string& s);

} // namespace img

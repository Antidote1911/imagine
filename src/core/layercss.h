// Calque › Copier CSS : la CSS des calques choisis, sous la forme qu'écrit Photoshop (règles de PhotoCraft,
// crates/engine-vector/src/cmd/layer_css_cmds.rs). Chaque calque est une classe nommée d'après lui ; dans l'ordre :
// texte (font-size, font-family, color, line-height, text-align), fond (background-color d'une couleur unie,
// sinon background-image « nom.png »), opacity si elle n'est pas de 100 %, position absolue (left, top, width,
// height ; pas de taille pour le texte de point), z-index (rang depuis le bas, un groupe comptant deux places).
#pragma once

#include <string>

namespace img {

class Document;

// La commande est-elle possible : un seul calque choisi, qui a de quoi être placé (pas un calque de réglage, pas
// un calque de remplissage sans masque vectoriel, pas une forme masquée)
bool canCopyCss(const Document& doc);
// La CSS du calque choisi (et de tout le contenu d'un groupe), en haut d'abord ; vide s'il n'y a rien à écrire.
// defaultFamily : la police d'un texte sans famille.
std::string layerCss(const Document& doc, const std::string& defaultFamily);

// Formats de Photoshop, exposés pour les tests
std::string cssNumber(double v);   // trois décimales au plus, arrondies, sans zéros inutiles
std::string cssPosition(double v); // left et top : coupés après trois décimales
std::string cssClassName(const std::string& name);
std::string cssQuoted(const std::string& s);

} // namespace img

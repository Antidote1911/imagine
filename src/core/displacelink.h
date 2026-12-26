// Filtre › Déformation › Dispersion : une carte prise dans le document même, un calque ou un groupe, ou tout ce qui se
// trouve sous le calque (DisplaceLink, filter.h). Un filtre dynamique ou un calque de filtre garde le lien, et sa carte
// est refaite quand ce qu'elle montre change.
//
// Règles :
// - la carte couvre la zone de travail, un pixel pour un pixel : rouge décale horizontalement, vert verticalement, à la
//   précision du document (niveau 128 en 8 bits, 32 768 en 16 bits, la moitié en 32 bits : aucun décalage). Un document
//   CMJN décale par son cyan et son magenta inversés, un document Lab par L et a (PhotoCraft #29500) ; un document en
//   niveaux de gris décale sur les deux axes ;
// - le calque choisi compte même masqué : son œil ne change rien. Son opacité, ses masques, son style et sa place
//   comptent ; là où il est transparent, rien n'est décalé. Dans un groupe choisi, l'œil des calques contenus compte ;
// - « sous le calque » : ce que montrent les calques plus bas dans la pile, seuls ;
// - un calque ne peut pas dépendre de lui-même : le choix est refusé, et un lien devenu circulaire après coup (calque
//   déplacé dans la pile…) garde la dernière carte ;
// - calque choisi supprimé, objet copié dans un autre document : la dernière carte reste.
#pragma once

#include "document.h"
#include "filter.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace img {

// L'image d'un document, comme carte à sa précision ; rien au-delà de DisplaceMap::maxReadPixels
std::shared_ptr<const DisplaceMap> displaceMapOf(const Document& doc);
// La carte du réglage : celle qu'il porte, sinon tirée des calques de son lien (gardée un moment)
std::shared_ptr<const DisplaceMap> displacementMap(const Displacement& d);

// Un calque qui peut servir de carte (ni réglage ni calque de filtre : seuls, ils ne montrent rien)
bool canMapDisplacement(const Layer& l);
// Ce que la fusion lit de deux calques, sans leurs pixels, leurs masques de fusion ni leur identité
bool sameSeenSettings(const Layer& a, const Layer& b);
// Les calques first à end − 1 dépendent-ils du calque target, par leurs cartes, leurs maquettes ou leurs masques dynamiques ?
bool layersDependOn(const Document& doc, int first, int end, int target);
int layerIndex(const Document& doc, uint64_t uid); // -1 : pas dans ce document
// Le lien vers cette source pour le calque target, avec la carte d'aujourd'hui ; vide si la source manque
std::optional<DisplaceLink> displaceLink(const Document& doc, int target, DisplaceLink::Source source, uint64_t layer = 0);
// Pourquoi le calque target ne peut pas suivre cette source (vide : il le peut)
std::string displaceRefusal(const Document& doc, int target, DisplaceLink::Source source, uint64_t layer = 0);

bool hasDisplaceLink(const Layer& l); // filtre dynamique ou calque de filtre
bool hasDisplaceLinks(const Document& doc);
// Les calques dont la carte n'est plus à jour, du premier à refaire au dernier
std::vector<int> staleDisplaceLinks(const Document& doc);
// Les refait et rend de nouveau leurs objets, maquettes comprises ; rend la zone redessinée
Rect refreshDisplaceLinks(Document& doc);
// Les calques que ce calcul a changés, de before à made (la même pile), remplacent dans layers ceux qui sont encore ceux
// d'avant ; rend la zone touchée
Rect takeRefreshed(std::vector<Layer>& layers, const Document& before, const Document& made);
// À l'ouverture d'un fichier : les cartes enregistrées sont celles des calques tels qu'ils sont
void adoptDisplaceLinks(Document& doc);

// Ces deux-là suivent aussi les cartes de profondeur (depthlink.h)
void remapDisplaceLinks(std::vector<Layer>& layers, const std::unordered_map<uint64_t, uint64_t>& ids);
// Lecture d'un fichier : les liens y donnent le rang du calque plus un. Faux : un rang hors de la pile
bool resolveDisplaceRanks(std::vector<Layer>& layers);
void freezeBelowLinks(std::vector<Layer>& layers);
void scaleDisplaceLinks(Document& doc, double sx, double sy); // de même : Taille de l'image

// Pour un format qui ne connaît pas le lien (PSD, TIFF) : la carte de 8 bits que le filtre étire sur tout ce qu'il lit.
// Rend les calques changés
std::vector<int> embedDisplaceMaps(Document& doc);

} // namespace img

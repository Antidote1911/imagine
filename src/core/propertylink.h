// Calques liés par propriété (Calque › Lier par propriété, d'après les « Linked Layers » d'Affinity, sans équivalent dans
// PhotoCraft) : des calques d'un document partagent des propriétés choisies. Changée sur l'un, une propriété change sur les autres.
//
// Règles :
// - un calque est dans un groupe au plus (Layer::shared), et tous les calques d'un groupe partagent les mêmes propriétés. Un groupe
//   qui n'a plus qu'un calque disparaît. L'arrière-plan n'y entre pas. Le lien de Lier les calques (Layer::link) est indépendant ;
// - une propriété n'est proposée que si elle a un sens pour tous les calques liés (commonParts). Un calque qui la perd ensuite
//   (pixellisé, converti…) ne la reçoit plus et ne la donne plus, sans quitter le groupe ;
// - à la création, et quand on change les propriétés, le calque actif donne ses valeurs aux autres ;
// - ensuite, la copie se fait une fois, à l'enregistrement d'un état d'historique, d'après l'état précédent (spreadLinks) : les autres
//   prennent la valeur du calque qui a changé. Si plusieurs ont changé à la fois, le calque actif l'emporte, puis un calque
//   sélectionné, puis le plus haut. Les valeurs sont posées telles quelles et non ajoutées : rien ne tourne en rond, et un calque
//   resté en arrière (verrou) se remet à jour au changement suivant ;
// - Pixels : calques de pixels seulement (ni texte, ni forme, ni objet dynamique, ni vidéo). Les tuiles sont partagées ; chaque calque
//   garde sa place, son écart avec les autres se mesurant sur l'image commune ;
// - Transformation : les gestes (déplacer, transformer, tourner) emportent les calques liés comme Lier les calques ; un calque
//   déplacé seul (aligner, répartir) emporte aussi les autres du même écart. Un calque contenu dans un calque déplacé le suit déjà ;
// - Opacité : opacité et fond (un groupe n'a pas de fond). Mode : « Transfert », propre aux groupes, devient « Normal » ailleurs ;
// - Réglages : calques de réglage ou de filtre de même sorte (sans carte de Dispersion liée), ou calques de remplissage et de forme (leur
//   remplissage) ;
// - Filtres dynamiques : la liste entière. Un filtre réglé à une place du document (Fluidité, marionnette…) garde sa place par rapport
//   à l'objet : les deux objets doivent avoir la même échelle et la même rotation. Une maquette et une carte liée lisent les mêmes
//   calques, à la place de chaque objet, sans jamais faire dépendre un objet de lui-même. Sinon rien n'est copié, et l'appelant le
//   signale ; de même pour un objet qui avait déjà reçu à part une telle liste ;
// - Masque filtrant : une propriété à part, qu'un ancien lien n'a pas. Il garde sa place par rapport à l'objet ;
// - Style : effets et fusion avancée. Masques : masques de fusion, et masque vectoriel sauf celui d'une forme. Un masque lié à son
//   calque garde sa place par rapport à lui ;
// - verrous : un calque ne reçoit pas ce que ses verrous (ou ceux de ses groupes) protègent, et l'appelant le signale ;
// - une opération sur le document entier (Taille de l'image, recadrage, rotation, mode…) ou une transformation faite sur plusieurs
//   calques liés donne à chacun son propre résultat : rien n'est copié (LinkMoment) ;
// - calques copiés ensemble : leurs copies forment un nouveau groupe. Un calque copié seul perd le lien ; un calque fusionné aussi.
#pragma once

#include "document.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace img {

// Les bits sont ceux du fichier
enum SharedProperty : uint16_t {
    SharePixels = 1,
    ShareTransform = 2,
    ShareOpacity = 4,
    ShareBlend = 8,
    ShareSettings = 16,
    ShareFilters = 32,
    ShareStyle = 64,
    ShareMasks = 128,
    ShareFilterMask = 256, // fichier de version 11
    ShareAll = 511,
};

bool hasPropertyLinks(const std::vector<Layer>& layers);
bool sharesProperties(const std::vector<Layer>& layers); // au moins deux calques ont le même groupe
// Les propriétés que ces calques peuvent partager ; aucune à moins de deux calques
uint16_t commonParts(const Document& doc, const std::vector<int>& layers);
std::vector<int> propertyLinkMembers(const Document& doc, uint32_t group); // de bas en haut
// Les calques que concerne la commande : les calques sélectionnés et le groupe du calque actif
std::vector<int> propertyLinkTargets(const Document& doc);

// Le moment d'un enregistrement
struct LinkMoment {
    bool whole = false;             // le document entier a changé
    bool laterFilters = false;      // les filtres dynamiques à recevoir sont rendus dans LinkSpread::filters au lieu d'être calculés
    bool transformed = false;       // une transformation du calque actif ou des calques together
    std::vector<uint64_t> together; // calques transformés d'un même geste (uid)
};
struct LinkSpread {
    bool settings = false; // autre chose que des pixels a changé
    bool changed = false;
    std::vector<uint64_t> locked; // calques que leurs verrous ont gardés tels quels (uid)
    bool fixed = false;           // des filtres réglés à une place du document n'ont pas pu être copiés
    std::vector<std::pair<uint64_t, uint64_t>> filters; // du calque, vers le calque
};
// Copie sur les calques liés ce qui a changé depuis before, les calques de l'état d'historique précédent
LinkSpread spreadLinks(Document& doc, const std::vector<Layer>& before, const LinkMoment& moment = {});
// Les filtres du premier calque et leur masque, selon ce que partage leur lien, passent au second ; render : le rendu avec
// Si le lien ne doit donner que le masque filtrant : ce masque, à la place de l'autre objet
std::optional<LayerMask> dueFilterMask(const Document& doc, int from, int to);
bool shareFilters(Document& doc, const std::pair<uint64_t, uint64_t>& fromTo, bool render = true);

// Lie ces calques, dont le calque actif, qui donne ses valeurs ; chacun quitte son ancien groupe. parts est réduit à commonParts.
// Faux : rien n'a changé
bool linkByProperty(Document& doc, const std::vector<int>& layers, uint16_t parts, LinkSpread& given, bool laterFilters = false);
bool leavePropertyLinks(Document& doc, const std::vector<int>& layers); // faux : aucun n'était lié
// Retire les liens de l'arrière-plan et des groupes d'un seul calque
void settlePropertyLinks(std::vector<Layer>& layers);
void settlePropertyLinks(Document& doc);
// Calques copiés ou venus d'ailleurs, avant de rejoindre layers : des groupes à eux, sans ceux d'un seul calque
void isolatePropertyLinks(std::vector<Layer>& copies, const std::vector<Layer>& layers);

} // namespace img

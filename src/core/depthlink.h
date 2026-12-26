// Flou de l'objectif en calque de filtre : sa carte de profondeur prise dans le document même, une couche alpha ou le masque d'un
// calque. Le calque garde le lien et les valeurs lues ; elles sont relues quand la source change.
//
// Règles :
// - la carte est celle que la boîte du filtre lit sur un calque ordinaire : les valeurs de la couche ou du masque (ses masques
//   composés réunis), sans densité ni contour progressif ;
// - le masque dynamique d'un calque ne se propose pas : il peut dépendre de l'image que le flou change ;
// - elle est lue à sa place dans le document. Un masque désactivé et une couche dont l'œil est fermé comptent ;
// - une couche alpha se retrouve par son nom ; renommée, par ses valeurs ;
// - source supprimée, ou calque copié dans un autre document : les dernières valeurs restent, et suivent l'image qui tourne ;
// - pendant le trait qui peint la source, l'affichage seul la suit déjà (livelink.h).
#pragma once

#include "document.h"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace img {

struct DepthLink {
    enum class Source : uint8_t { Frozen, Alpha, Mask };
    Source source = Source::Frozen;
    std::string channel;   // Alpha : son nom
    uint64_t layer = 0;    // Mask : l'identité de son calque. Pendant la lecture d'un fichier : le rang de la source plus un
    LayerMask values{0};   // les valeurs lues
    std::shared_ptr<const LayerMask> seen; // Mask : le masque tel qu'il était alors
    int x = 0, y = 0;      // la place du calque de filtre à ce moment : déplacé, il emporte une carte sans source
    double scaleX = 1, scaleY = 1; // l'image a changé de taille depuis, ou est réduite pour l'aperçu

    // Les valeurs de area, pour le calque de filtre placé en (atX, atY)
    std::vector<float> read(Rect area, int atX, int atY) const;
};

bool hasDepthLink(const Layer& l);
bool hasDepthLinks(const Document& doc);
// Le lien vers une source du document pour un calque de filtre placé en (x, y) ; vide si la source manque
std::shared_ptr<const DepthLink> depthLink(const Document& doc, DepthLink::Source source, const std::string& channel, uint64_t layer, int x, int y);
int depthChannel(const Document& doc, const DepthLink& link); // son rang dans Document::channels, -1 : aucune
// Relit les sources qui ont changé ; rend la zone redessinée
Rect refreshDepthLinks(Document& doc);
bool staleDepthLinks(const Document& doc); // y en a-t-il ?
// Le calque de filtre l avec les valeurs qu'a maintenant sa source ; vide si elles n'ont pas changé, ou si la source a disparu
std::shared_ptr<const FilterLayer> followedDepth(const Document& doc, const Layer& l);
// Ce que ce calque redessine quand le filtre after remplace before
Rect depthChange(const FilterLayer& before, const FilterLayer& after, Rect bounds);

// Les calques copiés ensemble gardent leurs liens entre eux
void remapDepthLinks(std::vector<Layer>& layers, const std::unordered_map<uint64_t, uint64_t>& ids);
void freezeDepthLinks(std::vector<Layer>& layers);            // partis dans un autre document
void scaleDepthLinks(Document& doc, double sx, double sy);     // Taille de l'image
// L'image tourne ou se retourne : map transforme de même les cartes sans source, données à leur place dans l'image d'avant. Une
// carte qui a sa source est relue. doc garde encore ses calques d'avant ; layers, dans le même ordre, sont ceux qu'il va recevoir
void turnDepthLinks(const Document& doc, std::vector<Layer>& layers, const std::function<void(LayerMask&)>& map);

// La même carte sur l'image réduite de scale
std::shared_ptr<const DepthLink> reducedDepth(const DepthLink& link, double scale);
// Lecture d'un fichier : rank est celui de la source plus un, dans les couches ou les calques. Faux : il n'y en a pas
bool resolveDepthRanks(std::vector<Layer>& layers, const std::vector<AlphaChannel>& channels, Rect canvas);

} // namespace img

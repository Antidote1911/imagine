// Edition › Alignement automatique des calques et Fusion automatique des calques, Fichier › Automatisation ›
// Photomerge : les commandes sur le document. Règles de PhotoCraft (crates/engine-vector/src/cmd/align_cmds.rs et
// crates/engine-core/src/cmd/photo_cmds.rs) ; le calcul est dans panorama.h, direct.h et focusstack.h.
#pragma once

#include "document.h"
#include "panorama.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct AutoAlignOptions {
    pano::Layout layout = pano::Layout::Auto;
    bool vignette = false;  // Suppression du vignetage (sans effet en Collage et Repositionner)
    bool geometric = false; // Distorsion géométrique
    std::optional<double> focal35; // focale équivalente 24 × 36 des photos, si elle est connue
    int reference = -1;            // calque qui ne bouge pas ; -1 : l'arrière-plan, sinon un calque verrouillé, sinon le plus bas
};
struct AutoAlignResult {
    enum class Error { None, TooFew, NoDetail, Locked, TooLarge } error = Error::None;
    std::string layer;          // Locked : le calque verrouillé
    int width = 0, height = 0;  // TooLarge : la zone de travail demandée
    int dx = 0, dy = 0;         // déplacement de l'origine de la zone de travail
    int unplaced = 0;           // calques laissés en place faute de détails communs
    bool noVignette = false;    // les recouvrements ne montrent aucun vignetage
    bool ok() const { return error == Error::None; }
};
// Les calques de pixels sélectionnés, du bas vers le haut
std::vector<int> alignableLayers(const Document& doc);
// Aligne les calques sélectionnés ; la zone de travail s'agrandit pour les contenir. background : nom que prend
// l'arrière-plan quand il doit bouger. En cas d'erreur, le document ne change pas.
AutoAlignResult autoAlignLayers(Document& doc, const AutoAlignOptions& options, const std::string& background);

struct AutoBlendOptions {
    bool stack = false;   // Empiler les images ; sinon Panorama
    bool seamless = true; // Tons et couleurs continus
};
// Les calques que la fusion prend, et les entrées sélectionnées d'où ils viennent : un groupe simple qui ne contient
// qu'un calque de pixels le prête
struct BlendSources {
    std::vector<int> layers, entries;
};
BlendSources blendSources(const Document& doc);
// Deux calques au moins, et ni texte ni objet dynamique dans la sélection
bool canAutoBlend(const Document& doc);
struct AutoBlendResult {
    enum class Error { None, Unavailable, Empty, TooLarge } error = Error::None;
    bool ok() const { return error == Error::None; }
};
// Pose un masque de fusion sur chaque calque ; seamless ajoute le calque fusionné blended (« Fusionné 1 »), actif
AutoBlendResult autoBlendLayers(Document& doc, const AutoBlendOptions& options, const std::string& background, const std::string& blended);
// Une copie fusionnée des entrées dans un nouveau calque name, au-dessus de la plus haute et seul sélectionné. Son
// index, ou -1 si elles sont toutes masquées.
int stampEntries(Document& doc, const std::vector<int>& entries, const std::string& name);

struct MergeSource {
    std::string name;
    Document doc;
};
struct PhotomergeOptions {
    pano::Layout layout = pano::Layout::Auto;
    bool blend = true, vignette = false, geometric = false;
    bool fill = false; // Remplissage des zones transparentes d'après le contenu
    std::optional<double> focal35;
    uint64_t room = 0; // la mémoire libre, en octets : un panorama qui en demanderait plus n'est pas commencé ; 0 : inconnue
};
struct PhotomergeResult {
    std::optional<Document> doc;    // vide : trop grand (width × height)
    std::optional<Document> before; // les calques avant leur fusion, même si l’alignement a échoué
    int width = 0, height = 0;
    uint64_t needed = 0;            // plus que PhotomergeOptions::room : ce que la fusion demanderait, et doc est vide
    int unplaced = 0;               // images qui n'ont pas pu être alignées
    bool aligned = true;            // faux si aucune image ne s’aligne, les calques restent à l’origine
};
// merged : le nom du calque rempli
PhotomergeResult photomerge(std::vector<MergeSource> sources, const PhotomergeOptions& options, const std::string& merged);

} // namespace img

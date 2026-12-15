// Edition › Echelle basée sur le contenu (portage de PhotoCraft, crates/algo/src/seam.rs et
// crates/engine-core/src/cmd/edit_menu_cmds/content_aware_scale.rs) : découpage par coutures (S. Avidan,
// A. Shamir, « Seam Carving for Content-Aware Image Resizing », SIGGRAPH 2007). Une couture est un chemin
// 8-connexe d'un pixel par rangée, trouvé par programmation dynamique sur l'énergie (somme des écarts aux
// quatre voisins). Réduire retire les coutures de plus faible énergie une à une ; agrandir trouve les k plus
// faibles sur une copie qui rétrécit et les double (moyenne avec le voisin de droite). La hauteur passe par la
// transposition. Une carte de protection (0 … 1) ajoute une énergie qui écarte les coutures.
#pragma once

#include "types.h"

#include <cstdint>
#include <vector>

namespace img {

class Mask;
struct DocumentColor;
struct Layer;

// Images en nombres de 0 … 1, w × h × ch, rangées serrées ; protect : une valeur par pixel, ou vide
std::vector<float> seamEnergy(int w, int h, int ch, const std::vector<float>& img);
std::vector<float> carveWidth(int w, int h, int ch, const std::vector<float>& img, const std::vector<float>& protect, int newW);
std::vector<float> carve(int w, int h, int ch, const std::vector<float>& img, const std::vector<float>& protect, int newW, int newH);
std::vector<float> resizeBilinear(int w, int h, int ch, const std::vector<float>& img, int nw, int nh);
// Tons chair (règle RVB explicite de Kovač, Peer et Solina, EUROCON 2003), couleurs droites
std::vector<float> skinMask(int w, int h, int ch, const std::vector<float>& img);

struct ContentAwareOptions {
    float amount = 1;         // Quantité, 0 … 1 : mélange avec une mise à l'échelle simple
    const Mask* protect = nullptr; // Protéger : une couche alpha du document (taille du document)
    bool skinTones = false;   // Protéger les tons chair
};
// Les pixels de region (document) du calque, mis à la taille de dst par coutures ; prémultipliés, dst.w × dst.h
std::vector<uint8_t> contentAwareScaled(const Layer& layer, Rect region, int newW, int newH, const ContentAwareOptions& o);
// Le même sur les valeurs exactes d'un document 16 ou 32 bits, CMJN, Lab ou gris : c.format.channels() valeurs par pixel,
// alpha droit ; les coutures se cherchent sur les couches du document
std::vector<float> contentAwareScaledExact(const Layer& layer, const DocumentColor& c, Rect region, int newW, int newH, const ContentAwareOptions& o);

} // namespace img

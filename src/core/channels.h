// Couches alpha (panneau Couches) : des images en niveaux de gris gardées avec le document, comme dans
// Photoshop. Blanc : sélectionné ; noir : non sélectionné. « Mémoriser la sélection » en crée une ; « Récupérer la
// sélection » la relit. Affichage : une couche seule en gris, ou en surimpression colorée sur l'image.
#pragma once

#include "layermask.h"

#include <array>
#include <string>

namespace img {

class Document;

struct AlphaChannel {
    std::string name;
    LayerMask plane{0};                 // gris ; hors de ses tuiles : noir (non sélectionné)
    std::array<float, 3> color{1, 0, 0}; // couleur de la surimpression (Options de couche)
    float opacity = 0.5f;
    bool selectedAreas = false;         // « La couleur indique : Zones sélectionnées » (sinon zones masquées)
    bool visible = false;               // œil du panneau Couches
    bool quickMask = false;             // couche « Masque » du mode Masque (Sélection › Mode Masque, Q)
    bool fromNothing = false;           // mode Masque entré sans sélection : resté blanc, il n'en redonne pas
    bool operator==(const AlphaChannel&) const = default;
};

// Affichage du document selon les couches montrées (œil du panneau Couches) : toutes les couches de couleur,
// l'image ; une seule, ses valeurs en gris ; deux, l'image sans la troisième. Les couches alpha visibles sont
// posées en surimpression ; seules (aucune couche de couleur), la première se montre en gris. Sert à
// l'affichage seulement : l'enregistrement et l'export prennent l'image.
// Document::maskView montre en plus le masque de fusion du calque actif, seul ou en surimpression.
void compositeView(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride);
bool viewIsPlain(const Document& doc); // l'affichage est l'image même

// Peinture dans certaines couches de couleur seulement (panneau Couches : Rouge, Vert ou Bleu ciblés) : les
// couches non ciblées (bits 1 rouge, 2 vert, 4 bleu) et la transparence reprennent leurs valeurs d'avant.
// Renvoie la zone changée (vide si rien).
Rect keepChannels(Layer& now, const Layer& before, uint8_t targets);

// Sélection d'après une couche alpha, et couche d'après une sélection
Mask selectionFromChannel(const AlphaChannel& c, int width, int height);
LayerMask channelFromSelection(const Mask& selection);
// Ctrl + clic sur une couche de couleur : sélection d'après ses valeurs dans l'image (sur blanc là où elle est
// transparente) ; channel −1 (RVB) : la luminosité (0,3 R + 0,59 V + 0,11 B)
Mask selectionFromColorChannel(const Document& doc, int channel);

} // namespace img

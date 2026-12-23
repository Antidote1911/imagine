// Séparation de fréquences (Filtre › Divers) : un calque de pixels devient deux calques groupés au-dessus de lui.
// « Basse fréquence » porte les tons et les couleurs (l'image floutée), « Haute fréquence » le détail que le flou a retiré,
// en Lumière linéaire. Superposés, ils redonnent l'image : on retouche le teint sans toucher au grain, et l'inverse.
//
// L'outil est celui d'Affinity (deux volets, trois méthodes, tolérance), absent de Photoshop et de PhotoCraft.
#pragma once

#include "document.h"
#include "filter.h"

#include <string>

namespace img {

struct FrequencySplit {
    enum class Method { Gaussian, Median, Bilateral };
    float radius = 4; // pixels
    Method method = Method::Gaussian;
    float tolerance = 10; // Bilatéral : écart de clarté, en %, au-delà duquel un contour est gardé dans la basse fréquence
};

// La basse fréquence de px (l'alpha ne change pas). exact : sans arrondir à 256 niveaux (Médian, couches 16 et 32 bits)
void lowFrequency(FloatImage& px, int w, int h, const FrequencySplit& split, bool exact = false);
// Le détail : (image − basse) / 2 + 0,5
void highFrequency(FloatImage& px, const FloatImage& low);
int frequencyReach(const FrequencySplit& split); // pixels lus autour de chacun

// Flou bilatéral : moyenne gaussienne d'écart type radius, où un pixel compte d'autant moins que sa clarté s'écarte de
// celle du centre (écart type tolerance, de 0 à 1). La même clarté guide les trois couches : pas de liseré coloré.
// Calculé par niveaux de clarté (Yang, Tan et Ahuja, 2009) : la durée dépend peu du rayon.
void bilateralBlur(FloatImage& px, int w, int h, float radius, float tolerance);

// Un document RVB ou en niveaux de gris dont le calque actif est un calque de pixels ordinaire et non vide
bool canSeparateFrequencies(const Document& doc);
struct FrequencyNames {
    std::string group, low, high;
};
// Sépare le calque actif, qui reste intact sous le groupe ; la basse fréquence devient active. La sélection ne compte pas.
bool separateFrequencies(Document& doc, const FrequencySplit& split, const FrequencyNames& names);
// L'autre calque de la séparation où se trouve le calque actif : la haute depuis la basse (ou depuis un calque posé entre
// les deux), la basse depuis la haute ou le groupe ; -1 hors d'une séparation
int otherFrequency(const Document& doc);

} // namespace img

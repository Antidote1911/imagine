// Mise à l'échelle d'un calque le long de ses axes par les bicubiques de Taille de l'image : ce que dessine la
// Transformation manuelle avec Bicubique plus lisse, plus net ou automatique quand la boîte garde ses axes (règles de
// PhotoCraft, crates/algo/src/scale_axes.rs, mesurées sur l'application de référence à 8 bits, de 37 % à 250 %).
// 1. Le résultat occupe la boîte de pixels entiers dont chaque bord est le bord transformé, arrondi où il tombe.
// 2. Passe horizontale, puis verticale, chaque axe avec son filtre : plus lisse, plus net, ou pour Automatique plus net
//    où l'axe rétrécit et plus lisse où il grandit. Un axe qui garde sa taille en pixels entiers est recopié.
// 3. Chaque passe : l'échantillon o lit la source à la position exacte (o + ½ − phase) / k − ½, bornée au premier et au
//    dernier échantillon et arrondie au 1/128 de pixel. Les poids sont des entiers de 14 bits. La couleur est filtrée
//    droite, bord répété, sur les pixels qui ne sont pas entièrement transparents ; l'alpha à part, transparent au-delà
//    des bords.
// 4. Sous un quart, l'axe est d'abord moyenné à quatre fois l'arrivée, puis filtré comme à un quart.
#pragma once

#include "geometry.h"

#include <array>
#include <optional>

namespace img {

enum class AxisFilter : uint8_t { Smoother, Sharper, Automatic };

// Les pixels de source dans bounds (coordonnées du document), à l'échelle place[0] × place[1] (positives), le coin haut
// gauche de bounds arrivant en (place[2], place[3]). clip : seule cette zone d'arrivée est calculée, avec les valeurs du
// résultat entier. Rien quand le résultat serait vide ou trop grand, qu'un axe redimensionné a moins de cinq
// échantillons (le chemin général y répète le bord) ou que le placement n'est pas fini : à dessiner autrement.
std::optional<Layer> scaleAxes(const Layer& source, Rect bounds, std::array<double, 4> place, AxisFilter filter, const std::optional<Rect>& clip = {});

namespace detail {
// La même chose par bandes d'au plus bandSamples échantillons d'arrivée, sans le chemin rapide à 8 bits (pour les essais,
// qui le tiennent à ces octets-là)
std::optional<Layer> scaleAxesInBands(const Layer& source, Rect bounds, std::array<double, 4> place, AxisFilter filter, const std::optional<Rect>& clip,
                                      size_t bandSamples);
// Le plus grand nombre d'échantillons demandés d'un coup depuis le dernier appel (pour les essais)
size_t takeLargestScaleAxesBuffer();
} // namespace detail

} // namespace img

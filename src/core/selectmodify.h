// Sélection › Modifier (cadre, lisser, dilater, contracter, contour progressif), Etendre et Généraliser.
// Règles reprises de PhotoCraft (crates/algo/src/selection.rs, selection_blur.rs) :
// - dilater : chaque pixel prend la plus grande valeur d'un octogone autour de lui, |dx| et |dy| ≤ r et |dx| + |dy| ≤ r + ⌈r / 2⌉
//   (#26982) : coins coupés à 45 degrés, sans pixel gris, et un bord adouci garde sa pente ;
// - contracter : chaque pixel prend la plus petite valeur d'un octogone autour de lui, |dx| et |dy| ≤ r et
//   |dx| + |dy| ≤ r + r / 2 (mesures de Photoshop) ; un bord adouci garde sa pente, un bord franc reste franc ;
// - cadre : bande de 2 r centrée sur le bord, pleine au bord et nulle à r pixels de part et d'autre ; autour d'un seul
//   rectangle et jusqu'à 20 px, des niveaux entiers, et un seul pixel plein pour une largeur impaire ;
// - lisser : moyenne sur un carré de rayon r, puis seuil à 50 % ;
// - contour progressif : flou gaussien de sigma = rayon (corrigé sous 1 px), tronqué à 3 sigma.
// atCanvasBounds : « Appliquer l'effet aux limites de la zone de travail » ; sinon la sélection se prolonge
// au-delà du document (une sélection de tout le document ne bouge pas).
#pragma once

#include "mask.h"

#include <cstddef>

namespace img {

Mask expandSelection(const Mask& m, int radius, bool atCanvasBounds);
Mask contractSelection(const Mask& m, int radius, bool atCanvasBounds);
// Les mêmes à distance euclidienne, coins ronds, pour les contours de couche et Édition › Contour
Mask expandRound(const Mask& m, int radius, bool atCanvasBounds);
Mask contractRound(const Mask& m, int radius, bool atCanvasBounds);
Mask borderSelection(const Mask& m, int width);
Mask smoothSelection(const Mask& m, int radius, bool atCanvasBounds);
Mask featherSelection(const Mask& m, float radius, bool atCanvasBounds);

// Edition › Contour : la bande de width pixels le long du bord de edge (règle de PhotoCraft) ; location 0 :
// Intérieur, 1 : Centre (le pixel impair à l'intérieur), 2 : Extérieur. Le bord du document compte comme un
// bord de sélection (Tout sélectionner puis Contour intérieur encadre l'image). ofLayer : edge est l'alpha du calque, sans
// sélection ; un bord transparent à moitié donne un contour à moitié.
Mask strokeBand(const Mask& edge, int width, int location, bool ofLayer = false);

// true si au moins un pixel est sélectionné à 50 % ou plus (le contour de la sélection est alors visible).
bool hasVisibleOutline(const Mask& m);

// Etendre (contiguous) ou Généraliser : ajoute les pixels dont la couleur est à moins de tolerance (0 à 255,
// plus grand écart d'une composante) d'une couleur de la sélection ; Etendre ne prend que ceux qui touchent
// la sélection. rgba : image RGBA prémultipliée de la taille du masque.
Mask growSelection(const Mask& m, const uint8_t* rgba, std::ptrdiff_t stride, int tolerance, bool contiguous);

} // namespace img

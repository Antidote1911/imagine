// Dégradé peint sur un masque de fusion : les niveaux de gris que Photoshop y pose selon la Méthode, d'après les tables
// mesurées de PhotoCraft (crates/engine-paint/src/cmd/paint_cmds.rs : MaskGrey, #17547, #17548, #18673 ; masque d'un
// document en niveaux de gris 32 bits, #18672).
#pragma once

#include "gradientpresets.h"
#include "nativepixels.h"

#include <optional>

namespace img {

// Arrêts du dégradé de l'outil sur le masque de fusion d'un document (couleurs déjà en gris, r = g = b), ou rien quand la
// règle commune s'applique (le gris Rec. 601 de chaque arrêt du dégradé cuit en RVB). preset : celui de l'outil, cuit à
// son lissage (Lissage 100 % pour l'outil) ; classic : Dégradé classique (sinon le mode Dégradé) ; normal : mode de fusion
// Normal de l'outil.
//
// Masque 8 ou 16 bits d'un document RVB : un Dégradé classique prend le gris de travail de chaque couleur (du profil du
// document vers l'espace de travail Gris, colorimétrie relative et compensation du point noir) : le gris RVB 128 pose 105
// avec Dot Gain 20 %, le rouge 107, au lieu de 128 et 76 en Rec. 601 (#17548). Avec Dot Gain 20 %, un masque 8 bits et les
// méthodes Lisse, Perceptive ou Linéaire, la rampe de la méthode est cuite en RVB comme sur des pixels, puis chacune de ses
// couleurs devient son gris de travail : un noir vers blanc Lisse pose 77 au milieu (#17547). En mode Dégradé, chaque arrêt
// devient d'abord la couleur RVB du gris de sa luminance (un rouge vers bleu Lisse va de 76 à 28) ; hors de la rampe, il
// garde la luminance Rec. 601. Bandes : la règle commune.
//
// Masque 8 ou 16 bits d'un document en niveaux de gris dans l'espace de travail Gris : comme un Dégradé classique d'un
// document RVB, dans les deux modes, l'espace de travail RVB vers le Gris (#18673).
//
// Masque d'un document en niveaux de gris 32 bits, Dégradé classique en mode Normal : Lisse et Perceptive posent la lumière
// linéaire mesurée (Y du sRVB linéarisé de chaque arrêt, avancée entre deux arrêts selon la table mesurée, en racine
// cubique), et l'opacité de Lisse son propre fondu ; Linéaire est cuite comme Classique (#18672).
//
// Masque d'un document RVB, 16 bits (tous les modes de fusion) ou 32 bits (mode Normal) : Lisse, Perceptive et Linéaire
// interpolent les couleurs en lumière, et le masque pose le niveau de l'espace de travail Gris de chaque luminance ; un noir
// vers blanc donne la même rampe aux deux profondeurs, 0,3021 au milieu en Lisse (#19361). Un document 16 bits lit ses
// arrêts dans son profil, un document 32 bits les prend comme de la lumière ; en mode Dégradé un arrêt de couleur pose un
// niveau fixe, sa luminance Rec. 601 en 16 bits, sa clarté TSL en 32 bits. Classique et Bandes sur un masque 32 bits partent
// des mêmes niveaux : le gris 128 pose 0,6725, le rouge 0,4210 (#18671).
//
// L'opacité de Lisse suit sur un masque 8 ou 16 bits son propre fondu (#18670).
std::optional<GradientStops> maskToolGradient(const GradientPreset& preset, std::array<float, 3> foreground, std::array<float, 3> background,
                                              GradientMethod method, bool classic, bool normal, const DocumentColor& document);

} // namespace img

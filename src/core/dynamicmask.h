// Masques dynamiques (Imagine, d'après les « live masks » d'Affinity, sans équivalent dans PhotoCraft) : un masque de fusion
// dont les valeurs sont calculées d'après l'image et la suivent quand elle change.
//
// Règles :
// - les valeurs calculées sont dans les pixels du masque (LayerMask::pixels), sur toute la zone de travail, à la profondeur du
//   document : tout ce qui lit un masque les lit comme celles d'un masque peint. Hors de la zone de travail, et là où la
//   source est transparente, elles sont nulles. Inversion, opération, densité et contour progressif s'y ajoutent ;
// - source : l'image du calque même (ses pixels et ses filtres dynamiques, ou tout le contenu d'un groupe) sans ses masques,
//   son opacité, son mode ni son style ; ou ce que montrent les calques plus bas dans la pile, seuls. Un calque de réglage, de
//   filtre ou de remplissage, qui ne montre rien seul, n'a que cette deuxième source ;
// - couleurs lues en RVB, telles qu'on les voit : un document CMJN ou Lab par sa conversion en RVB, un document en gris par
//   son gris ; un document 32 bits, en lumière linéaire, est recodé avec la courbe du sRVB et borné à 1. Le même document
//   donne ainsi le même masque aux trois profondeurs ;
// - luminosité : 0,30 R + 0,59 V + 0,11 B, le gris que pose une couleur peinte sur un masque (maskGray). Une image en gris n'a pas
//   de teinte : la plage de teintes y est refusée ;
// - un calque ne peut pas dépendre de lui-même : le choix est refusé, et une source devenue circulaire après coup laisse au
//   masque ses dernières valeurs. De même s'il n'a plus rien sous lui ;
// - recalcul de la seule zone changée, élargie de la portée des rayons, à l'enregistrement d'un état d'historique.
#pragma once

#include "document.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace img {

struct DynamicMask {
    // L'ordre des valeurs est celui du fichier
    enum class Kind : uint8_t {
        Luminosity, // curve(luminosité)
        Hue,        // 1 à moins de width / 2 degrés de hue, puis une rampe jusqu'à 0 sur softness degrés
        Band,       // gain × |luminosité floutée de fine − luminosité floutée de coarse|, écarts types en pixels, bornée à 1
    };
    enum class Source : uint8_t { Own, Below };
    Kind kind = Kind::Luminosity;
    Source source = Source::Own;
    CurvePoints curve;       // vide : la diagonale
    float hue = 0, width = 60, softness = 30; // degrés
    // Écart entre la composante la plus forte et la plus faible en dessous duquel la teinte ne compte plus, atteint en rampe
    // depuis sa moitié ; 0 : seul un gris exact est ignoré
    float saturation = .1f;
    float fine = 1, coarse = 20, gain = 4;

    static constexpr float kMaxRadius = 500, kMaxGain = 100;
    static constexpr size_t kMaxPoints = 256;
    bool valid() const;
    bool sameSettings(const DynamicMask& o) const;

    // Ce que montrent les pixels du masque : la source telle qu'elle était (tuiles partagées avec le document, pas enregistrée),
    // la révision et la place de ces pixels. pending : ils ne sont pas encore calculés
    std::shared_ptr<const Document> seen;
    uint64_t revision = 0;
    int x = 0, y = 0;
    bool pending = true;
};

bool grayOnly(const DocumentColor& c); // un mode sans teinte
bool showsOwnImage(const Layer& l); // peut être sa propre source
// Pourquoi le calque i ne peut pas avoir ce masque (vide : il le peut)
std::string dynamicMaskRefusal(const Document& doc, int i, const DynamicMask& d);
// Pose ces réglages ; les pixels suivent au prochain refreshDynamicMasks
void setDynamicMask(LayerMask& m, const DynamicMask& d);
// Les réglages en une ligne de nombres, pour une étape d'action ; rien si le texte n'en est pas une
std::string writeDynamicSettings(const DynamicMask& d);
std::optional<DynamicMask> readDynamicSettings(std::string_view text);
void paintedMask(LayerMask& m); // devient un masque peint, avec ses valeurs d'aujourd'hui

bool hasDynamicMask(const Layer& l);
bool hasDynamicMasks(const Document& doc);
// Les masques dont les valeurs ne sont plus à jour, et les pixels à refaire
struct StaleMasks {
    std::vector<std::pair<int, int>> which; // rang du calque, rang du masque
    int64_t work = 0; // en pixels, une bande de fréquences comptant pour dix
};
StaleMasks staleDynamicMasks(const Document& doc);
Rect refreshDynamicMasks(Document& doc); // rend la zone redessinée
// Pour l'affichage pendant un geste : dans within seulement (alignée sur les tuiles), le reste gardant ses anciennes valeurs, et une
// rangée sur step dans un document RVB 8 bits (sauf pour une bande de fréquences ou au-dessus d'un calque de filtre)
Rect refreshDynamicMasks(Document& doc, const Rect& within, int step = 1);
// Les cartes de Dispersion liées (displacelink.h) et les masques dynamiques, qui peuvent se lire l'un l'autre
Rect refreshFollowers(Document& doc);
// Les masques que ce calcul a changés, de before à made (la même pile), remplacent ceux de layers qui sont encore ceux d'avant
Rect takeRefreshedMasks(std::vector<Layer>& layers, const Document& before, const Document& made);
void adoptDynamicMasks(Document& doc); // à l'ouverture : les valeurs enregistrées sont celles des calques tels qu'ils sont
void scaleDynamicMasks(Document& doc, double sx, double sy); // Taille de l'image : les rayons suivent
void paintHueMasks(std::vector<Layer>& layers);              // document passé en gris : les plages de teintes se figent

// Les valeurs du masque sur le rectangle r de la zone de travail, une par pixel, d'après la source seen
void dynamicMaskValues(const Document& seen, const DynamicMask& d, Rect r, float* out);
// Pipette : la teinte (degrés) et l'écart des composantes de la moyenne d'un carré de size pixels centré en x, y, dans l'image que lit
// un masque du calque i ainsi réglé ; rien si elle y est transparente, ou grise
std::optional<std::pair<float, float>> dynamicMaskHueAt(const Document& doc, int i, const DynamicMask& d, int x, int y, int size = 1);
// Histogramme de la luminosité que lit ce masque, avant sa courbe. Au-delà d'un million de pixels, des carrés répartis sur l'image
std::array<int, 256> dynamicMaskHistogram(const Document& doc, int i, const DynamicMask& d);
// Où l'image de now peut différer de celle de old ; vide sans valeur : partout
std::optional<Rect> seenChange(const Document& old, const Document& now);

} // namespace img

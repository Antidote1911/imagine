// Calque › Convertir en maquette (PhotoCraft, crates/engine-core/src/cmd/smart_cmds/mockup.rs, 18 décembre 2026) : une
// illustration posée sur une photographie (tissu, papier…) en prend les plis, la lumière et la trame.
//
// On sélectionne trois blocs voisins dans une même pile : l'image de fond (calque de pixels ou objet dynamique,
// visible), une carte de profondeur facultative (calque de pixels masqué) et, juste au-dessus, l'illustration. Elle
// devient un objet dynamique qui porte un filtre dynamique Dispersion : sa carte, calculée d'après le fond (ou la carte
// de profondeur), est ancrée sur la zone de travail, si bien que déplacer l'illustration laisse les plis en place. Le
// rendu reprend ensuite l'éclairage du fond là où se trouve l'illustration (« Paramètres de la maquette »).
//
// La carte est refaite quand le fond ou la carte de profondeur change, quand la zone de travail change et quand
// l'éclairage global change pour un fond dont le style s'en sert (refreshMockups, appelée à chaque état).
#pragma once

#include "document.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img {

// La boîte « Paramètres de la maquette », dans son ordre ; tout en pour cent
struct MockupSettings {
    float depth = 80;        // Profondeur, 0 à 200 : dose la Dispersion
    float lighting = 0;      // Éclairage ambiant
    float texture = 50;      // Texture fine
    float accent = 50;       // Accentuer les tons clairs et les ombres
    float normals = 50;      // Normales de surface
    float segmentation = 0;  // Segmentation des couleurs : l'illustration s'arrête au bord de la surface trouvée
    float colorMask = 0;     // Masquage des couleurs : l'illustration ne reste que sur la couleur choisie
    std::array<uint8_t, 3> maskColor{128, 128, 128}; // Couleur (celle du fond sous l'illustration à la conversion)
    float tolerance = 50;    // Tolérance des couleurs
    bool operator==(const MockupSettings&) const = default;
};

// Le fond et la carte de profondeur rendus seuls sur la zone de travail, tels que le rendu de la maquette les lit,
// avec les calques d'où ils viennent (pour savoir s'ils ont changé). Pas enregistrés : refaits à l'ouverture.
struct MockupInputs {
    Rect canvas;
    std::vector<float> luma;  // luminance du fond (0,5 là où il est transparent)
    std::vector<Rgba8> color; // couleur du fond, non prémultipliée, et sa couverture
    std::vector<float> depth; // luminance de la carte de profondeur (vide sans carte)
    std::optional<Layer> base, depthLayer; // les calques rendus
    GlobalLight light;
};

struct Mockup {
    MockupSettings settings;
    // Échelles de la Dispersion (%) avant la Profondeur ; Taille de l'image les met à l'échelle
    float scaleX = 12, scaleY = 12;
    uint64_t base = 0;       // uid du fond
    uint64_t depthLayer = 0; // uid de la carte de profondeur (0 : déduite du fond)
    Rect frame;              // zone de travail sur laquelle la carte est étirée
    int mapW = 0, mapH = 0;
    std::vector<uint8_t> mapX, mapY; // carte de déplacement, 8 bits, 128 : aucun décalage
    std::vector<uint8_t> segment;    // surface trouvée sous l'illustration, 64 × 64 (255 : dedans)
    bool pending = false;            // la carte n'a pas pu être refaite (rendu échoué) : à refaire
    std::shared_ptr<const MockupInputs> inputs;
    // Mêmes réglages et même carte (pas les rendus gardés)
    bool sameSettings(const Mockup& o) const
    {
        return settings == o.settings && scaleX == o.scaleX && scaleY == o.scaleY && base == o.base && depthLayer == o.depthLayer &&
               frame == o.frame && mapW == o.mapW && mapH == o.mapH && mapX == o.mapX && mapY == o.mapY && segment == o.segment;
    }
};

// Plafond de PhotoCraft : la zone de travail d'une maquette ne dépasse pas 8 mégapixels
constexpr int64_t kMockupMaxPixels = 8'000'000;

// Pourquoi Convertir en maquette est refusé (vide : possible), avec les calques choisis (index)
struct MockupLayers {
    int base = -1, depth = -1, art = -1;
};
std::string mockupRefusal(const Document& doc, MockupLayers* layers = nullptr);
// Fait la conversion (un état « Convertir en maquette ») ; rend l'index de la maquette, -1 avec la raison dans error
int convertToMockup(Document& doc, std::string* error = nullptr);

// Le calcul du filtre dynamique d'une maquette : la Dispersion puis l'ombrage, sur les pixels placés de l'objet
void applyMockup(Plane& placed, const Rect& extent, const Mockup& m);
// Les calques que la maquette du calque i lit ont changé (ou la zone de travail, ou l'éclairage global) : sa carte
// est refaite et l'objet rendu à nouveau ; un objet dont la place a changé est rendu à nouveau. Rend la zone redessinée.
Rect refreshMockups(Document& doc);
// Le calque porte-t-il une maquette ? (un enregistrement hors du format d'Imagine perd sa modification)
bool hasMockup(const Layer& l);
bool hasMockups(const Document& doc);
// Un calque remplacé par un autre (Convertir en objet dynamique) : les maquettes qui le lisaient lisent le nouveau
void retargetMockups(std::vector<Layer>& layers, uint64_t from, uint64_t to);
// Taille de l'image : les échelles de la Dispersion suivent le document
void scaleMockups(Document& doc, double sx, double sy);

// Les calculs de PhotoCraft, exposés pour les essais
// Carte de déplacement (mapW × mapH, deux octets par case) d'après un rendu RVBA non prémultiplié ; explicitDepth : une
// carte de profondeur (projection de la surface), sinon les plis déduits de la luminance
void mockupFoldMap(const std::vector<float>& rgba, int w, int h, bool explicitDepth, int& mapW, int& mapH, std::vector<uint8_t>& mapX,
                   std::vector<uint8_t>& mapY);
// Surface de même couleur, d'un seul tenant, sous le point seed (grille de 64 × 64) ; color : sa couleur moyenne
std::vector<uint8_t> mockupSegment(const std::vector<float>& rgba, int w, int h, int seedX, int seedY, std::array<uint8_t, 3>& color);

} // namespace img

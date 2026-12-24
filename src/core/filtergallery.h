// Filtre › Galerie de filtres : les 47 filtres de la galerie de Photoshop (Artistiques, Contours, Distorsion,
// Esquisse, Esthétiques, Textures), appliqués comme une pile de calques d'effet, du premier au dernier.
//
// Réglages (noms, bornes, valeurs par défaut, choix) et calculs : ceux de PhotoCraft (crates/algo/src/artistic.rs,
// artistic_fx.rs, cutout/), avec des adaptations mesurées dans Photoshop pour les demi-teintes, Chrome,
// Fusain, Plâtre, Tampon, Bas-relief, Crayon de couleur, Néon, Contour encré, Noir/Blanc, Sumi-e, Crayon Conté,
// Photocopie, Contour postérisé, Fresque, Aquarelle, Placage de texture, Pastels, Verre et Découpage.
// Chaque effet travaille sur la couleur sRGB non prémultipliée (l'alpha est gardé) ; bruits, traits et textures
// dépendent de la position dans le document, pas du découpage.
#pragma once

#include "filter.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace img::gallery {

enum class ParamKind { Range, Choice, Bool };

struct Param {
    std::string key;
    ParamKind kind = ParamKind::Range;
    float min = 0, max = 1, def = 0;
    std::vector<std::string> choices; // le premier est la valeur par défaut
};

struct Filter {
    std::string key;  // « coloredPencil »
    std::string name; // nom anglais de Photoshop (les noms français sont dans l'interface)
    int category = 0; // dans kCategories
    std::vector<Param> params;
    bool colours = false; // lit les couleurs de premier plan et d'arrière-plan
    bool glow = false;    // a une couleur de lueur (Néon)
};

// Dossiers de la galerie, dans l'ordre de Photoshop
inline constexpr const char* kCategories[6] = {"Artistic", "Brush Strokes", "Distort", "Sketch", "Stylize", "Texture"};

const std::vector<Filter>& filters(); // dans l'ordre de la galerie, dossier par dossier
int find(const std::string& key);     // -1 si inconnu

// Hauteurs 8 bits, sans nom de fichier ni dépendance envers le document
// d'origine. Le côté est borné avant la mise à l'échelle (jusqu'à 200 %).
struct Texture {
    static constexpr int maxSide = 512;
    int w, h;
    std::vector<uint8_t> pixels;
    std::string encode() const;
};

// Un calque d'effet : un filtre et ses valeurs (choix : leur rang ; cases : 0 ou 1). Couleurs sRGB, 0 à 1.
struct Effect {
    int filter = 0;
    std::map<std::string, float> values;
    std::array<float, 3> foreground{0, 0, 0}, background{1, 1, 1};
    std::array<float, 3> color{0.0f, 0.62f, 1.0f}; // couleur de la lueur de Néon (bleu ciel de Photoshop)
    bool visible = true;
    float scale = 1; // moins de 1 : les longueurs sont celles d'une image réduite (reduced), qui peuvent sortir des bornes

    float get(const std::string& key) const; // tenue dans ses bornes ; défaut si absente
    void set(const std::string& key, float v);
    std::string choice(const std::string& key) const;
    bool flag(const std::string& key) const { return get(key) != 0; }
    const Texture* texture() const { return texture_.get(); }
    bool setTexture(int w, int h, std::vector<uint8_t> pixels);
    bool setTexture(std::string_view data);

private:
    std::shared_ptr<const Texture> texture_; // partagée avec les copies du calque d'effet
};

Effect makeEffect(int filter); // valeurs par défaut, encre noire sur papier blanc

// Pixels lus autour d'un pixel par la pile (effets visibles) ; très grand si toute l'image est nécessaire
int reach(const std::vector<Effect>& effects);

// La même pile pour une image réduite de scale (0,5 : deux fois plus petite), le temps d'un geste : tailles, longueurs et
// épaisseurs suivent la réduction. Une approximation : grain, trames au pixel et longueurs fixes restent ceux de l'effet.
std::vector<Effect> reduced(const std::vector<Effect>& effects, double scale);
// Réduction au-delà de laquelle le résultat ne ressemble plus à celui de la pleine taille (mesures sur des photos) ; 1 : aucune
double smallestScale(const std::vector<Effect>& effects);

// Applique les effets visibles, dans l'ordre, à px (RVBA non prémultiplié, w × h, coin (x0, y0) dans le document).
// bounds : limites du document pour centrer les motifs, les éclairages et les reflets.
// sample indique la profondeur du document pour les traits calculés en précision native.
void apply(const std::vector<Effect>& effects, FloatImage& px, int w, int h, int x0, int y0, const Rect& bounds,
           SampleType sample = SampleType::U8);

// Pile en texte (réglages gardés d'une ouverture à l'autre, filtres dynamiques, actions)
std::string encode(const std::vector<Effect>& effects);
bool decode(const std::string& text, std::vector<Effect>& effects);

// Le champ caché d’une action ou d’un filtre dynamique contient le rang courant puis la pile.
std::vector<Effect> recorded(const std::vector<std::string>& values);

} // namespace img::gallery

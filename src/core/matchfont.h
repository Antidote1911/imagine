// Texte › Correspondance de police… : la reconnaissance de PhotoCraft (crates/text/src/match_font.rs, #17511). Pas de
// modèle appris : la boîte est réduite à la couverture d'encre, découpée en lignes et en glyphes, et les glyphes des
// lignes les plus hautes sont comparés forme à forme aux glyphes que dessine chaque police candidate. Le score d'une
// police est la distance moyenne de chaque glyphe de l'échantillon à son plus proche glyphe de cette police (le
// cinquième le moins bon laissé de côté) ; les plus faibles viennent en premier.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace img {

namespace matchfont {

constexpr size_t kMaxMatches = 10;          // polices listées au plus
constexpr uint64_t kMaxSamplePixels = 4u << 20; // au-delà, l'échantillon est lu à une résolution plus basse
constexpr int kGrid = 32;                   // côté de la grille de comparaison d'un glyphe
constexpr size_t kMaxGlyphs = 48;           // glyphes de l'échantillon comparés au plus
constexpr float kTemplatePx = 64;           // taille, en pixels, des glyphes dessinés par les polices candidates
// Caractères dessinés par les polices candidates
extern const char32_t* const kLatin;
extern const char32_t* const kJapanese;

// Couverture d'encre (0 : fond, 1 : encre), ligne par ligne
struct Coverage {
    int width = 0, height = 0;
    std::vector<float> ink;
};

// Un glyphe normalisé : l'encre sur une grille kGrid², à l'échelle de son plus grand côté, centrée, un peu adoucie
struct Glyph {
    std::vector<float> cells;
    float aspect = 0; // ln(largeur / hauteur) de sa boîte d'encre
};

// Clarté sur fond blanc d'un pixel droit (r, g, b, a dans 0..1)
float overWhite(float r, float g, float b, float a);
// Sépare la clarté en encre et fond (seuil d'Otsu ; la classe la plus petite est l'encre) ; faux sans deux tons distincts
bool toCoverage(int width, int height, std::vector<float> lum, Coverage& out);
// Les glyphes des lignes au moins minLine fois aussi hautes que la plus haute ; minPart écarte les glyphes plus courts que
// cette part de leur ligne (ponctuation, tirets)
std::vector<Glyph> glyphsOf(const Coverage& cov, float minLine, float minPart);
// Les glyphes de l'échantillon (lignes de 0,7 de la plus haute au moins, 48 au plus répartis) ; vide sans texte
std::vector<Glyph> sampleGlyphs(const Coverage& cov);
float distance(const Glyph& a, const Glyph& b);
// Le score d'une police d'après ses glyphes ; infini sans glyphe
float score(const std::vector<Glyph>& sample, const std::vector<Glyph>& shapes);

} // namespace matchfont

} // namespace img

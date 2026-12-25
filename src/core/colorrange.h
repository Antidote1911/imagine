// Sélection › Plage de couleurs (règles de PhotoCraft, crates/algo/src/selection.rs, reconstituées en mesurant
// Photoshop) :
// - couleurs échantillonnées : la boîte Lab des échantillons ; par axe, la distance hors de la boîte (L × 2,55,
//   a et b × 3, sur la grille Lab 8 bits) ; couverture en B-spline quadratique de largeur tolérance × 256/255 ;
//   « Groupes de couleurs localisés » : elle s'éteint aussi avec la distance au plus proche échantillon ;
// - Rouges … Magentas : proximité de la teinte (nulle à 60°) × chroma × (2 − max) ;
// - Tons clairs, moyens, foncés : luminance Rec. 601 dans la plage choisie, puis une pente
//   de tolérance % du ton ;
// - Tons chair : une ellipse du plan CbCr (Chai et Ngan), adoucie par la tolérance.
// - Couleurs non imprimables : écart au profil d'épreuve de la vue.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace img {

enum class RangeSelect { Sampled, Reds, Yellows, Greens, Cyans, Blues, Magentas, Highlights, Midtones, Shadows, SkinTones, OutOfGamut };

class ColorTransform;
class Document;
class Mask;
struct DocumentColor;

// Boîte Lab couverte par les échantillons ; « Soustraire de l'échantillon » la resserre (règle mesurée de
// PhotoCraft)
struct LabRange {
    std::array<float, 3> lo{}, hi{};
    static LabRange point(const std::array<float, 3>& lab) { return {lab, lab}; }
    LabRange grow(const std::array<float, 3>& lab) const;
    LabRange subtract(const std::array<float, 3>& lab, float fuzziness) const;
};

std::array<float, 3> quantizeLab8(const std::array<float, 3>& lab);
float labRangeCoverage8(const std::array<float, 3>& lab, const LabRange& range, float fuzziness);

struct ToneLevels {
    int fuzziness = 20; // en pourcentage de l'échelle 0..255
    int shadows = 65, highlights = 190;
    int midLow = 105, midHigh = 150;
};

struct ColorRangeOptions {
    RangeSelect select = RangeSelect::Sampled;
    LabRange range;                         // couleurs échantillonnées
    std::vector<std::array<float, 2>> at;   // positions des échantillons (groupes localisés)
    float fuzziness = 40;                   // tolérance : 0..200 (couleurs et tons chair)
    std::optional<float> localized;         // rayon des groupes de couleurs localisés, en pixels
    // Réglée (Remplacement de couleur, groupes localisés) : une règle de couleur, sans position, autour de cette couleur sRVB
    std::optional<std::array<float, 3>> cluster;
    bool invert = false;
    ToneLevels tones;
    std::shared_ptr<const ColorTransform> toLab;
    bool grid8 = true; // grille Lab entière pour les documents 8 bits uniquement
    std::function<float(const std::array<float, 3>&)> gamutDelta; // profil du document et format d'épreuve
};

// La pipette et le masque emploient le même profil et la même précision.
ColorRangeOptions colorRangeFor(const DocumentColor& c);
std::array<float, 3> rangeLab(const std::array<float, 3>& rgb, const ColorRangeOptions& o);
std::array<float, 3> rangeSample(const Document& doc, int x, int y);

// Une image réduite conserve les valeurs des pixels du centre des blocs, sans moyenne entre deux couleurs.
struct RangeImage {
    int width = 0, height = 0, step = 1;
    int sourceWidth = 0, sourceHeight = 0;
    int docX(int x) const { return std::min(sourceWidth - 1, x * step + step / 2); }
    int docY(int y) const { return std::min(sourceHeight - 1, y * step + step / 2); }
    std::vector<std::array<float, 4>> pixels;
    std::vector<uint8_t> selection;
    std::vector<uint8_t> coverage(const ColorRangeOptions& o) const;
};
RangeImage rangeImage(const Document& doc, int maxSide);
Mask colorRangeMask(const Document& doc, const ColorRangeOptions& o);

// Couverture (0 à 1) d'une couleur (sRGB 0 à 1, alpha droit) en (x, y) par les couleurs échantillonnées
float sampledCoverage(const std::array<float, 3>& rgb, float x, float y, const ColorRangeOptions& o);

// Couverture (0 à 255) de chaque pixel d'une image RGBA prémultipliée width × height ; transparent : 0
std::vector<uint8_t> colorRange(const uint8_t* rgba, int width, int height, std::ptrdiff_t stride, const ColorRangeOptions& o);

} // namespace img

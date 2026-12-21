// Image › Appliquer une image (règle de PhotoCraft, crates/engine-core/src/cmd/channel_cmds/calc.rs) : une
// source (couleurs droites, 0 à 1, de la taille du document) fondue sur le calque, comme un coup de pinceau :
// là où le calque est transparent la source apparaît telle quelle et l'alpha croît par superposition ; avec
// « Conserver la transparence », l'alpha du calque reste. Ajout et Soustraction : (cible ± source) / échelle
// + décalage.
#pragma once

#include "blend.h"
#include "layer.h"
#include "mask.h"
#include "nativepixels.h"

#include <array>
#include <atomic>
#include <memory>
#include <vector>

namespace img {

class Document;

struct ApplyBlend {
    enum class Kind { Mode, Add, Subtract };
    Kind kind = Kind::Mode;
    BlendMode mode = BlendMode::Multiply; // mode par défaut de Photoshop
    float scale = 1;                      // 1 à 2
    float offset = 0;                     // -255 à 255
};

// Couleurs (0 à 1) de la cible base et de la source top mêlées par b
std::array<float, 3> applyBlend(const ApplyBlend& b, const std::array<float, 3>& base, const std::array<float, 3>& top);

// source : width × height pixels (le document), ligne par ligne. Rend la zone modifiée.
Rect applyImage(Plane& layer, const Rect& area, const Mask& selection, const std::vector<std::array<float, 3>>& source, int width,
                const ApplyBlend& b, float opacity, bool preserveTransparency, const std::vector<float>* weight = nullptr, bool grayTarget = false, bool ink = false);
// weight : la couche de « Masque… » (0 à 1), qui dose l'effet ; grayTarget : masque de fusion ou couche alpha ; ink : couche
// de ton direct, qui garde de l'encre et se mêle en ton

// ---------------------------------------------------------------- sources et cibles de tous les modes (PhotoCraft refs.rs)
// Couche lue dans un document : 0 la composite, 1… les couleurs, puis :
inline constexpr int kSourceTransparency = 100, kSourceMask = 101, kSourceSelection = 102, kSourceAlpha = 200; // kSourceAlpha + k : couche alpha k
struct SourcePlanes {
    ColorMode mode = ColorMode::Rgb; // du document source : les plans d'une composite en ont les valeurs (encres en CMJN)
    bool rgb8 = true;
    std::vector<std::vector<float>> planes; // un par couleur pour une composite, sinon un seul (une encre se lit en ton)
};
// layer −1 : Fusionné. Taille du document, 0 à 1.
SourcePlanes sourcePlanes(const Document& doc, int layer, int channel, bool invert);
// Les mêmes en une seule couche, comme Opérations et « Masque… » lisent une composite (Gris)
std::vector<float> grayPlane(const Document& doc, int layer, int channel, bool invert);
// Plan que reçoit une couche alpha ou un masque : la luminosité d'une composite CMJN, la moyenne des plans d'une autre
std::vector<float> maskSource(const Document& doc, int layer, int channel, bool invert);
// Appliquer une image sur un calque dans le format de son document (valeurs exactes) ; en CMJN le mélange se fait en
// ton. Couleur plus foncée et plus claire prennent le pixel entier (RVB seulement).
Rect applyImage(Plane& layer, const DocumentColor& color, const Rect& area, const Mask& selection, const SourcePlanes& source, int width,
                const ApplyBlend& b, float opacity, bool preserveTransparency, const std::vector<float>* weight = nullptr);

// Couche « Gris » d'une couleur sRGB (0 à 1) : luminance Y (sRGB adapté D50, comme le profil Gris gamma 2,2 de
// Photoshop et la conversion de PhotoCraft) encodée en gamma 2,2
float grayOf(const std::array<float, 3>& rgb);

// Image › Opérations : source 1 fondue sur la source 2 (deux couches grises de même taille), avec l'opacité ;
// rend la couche résultat (0 à 1)
std::vector<float> calculations(const std::vector<float>& source1, const std::vector<float>& source2, const ApplyBlend& b, float opacity,
                                const std::vector<float>* weight = nullptr);

// Les instantanés partagent les tuiles des documents. L’aperçu peut ainsi se terminer après la fermeture de la boîte.
struct CalculationSource {
    std::shared_ptr<const Document> doc;
    int layer = -1, channel = 0;
    bool invert = false;
    bool operator==(const CalculationSource&) const = default;
};

struct Calculation {
    std::array<CalculationSource, 2> sources;
    CalculationSource mask; // sans document si « Masque… » est décoché
    ApplyBlend blend;
    float opacity = 1;
    // Même calcul par bandes pour le canevas et le résultat. Vide si annulé ou si les dimensions diffèrent.
    std::vector<float> run(const std::atomic_bool* cancel = nullptr) const;
};

} // namespace img

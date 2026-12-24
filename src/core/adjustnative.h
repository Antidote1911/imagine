// Réglages en virgule flottante, pour les documents 16 et 32 bits, CMJN, Lab et gris : formules de PhotoCraft par
// profondeur et par mode (crates/compose/src/adjust.rs et ses modules). Les documents RVB 8 bits gardent adjust.cpp.
#pragma once

#include "adjust.h"
#include "nativepixels.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace img {

// Une table 3D est faite pour le RVB : un document CMJN ou Lab 8 bits garde le calque Correspondance de couleurs et sa
// table, sans changer ses pixels (PhotoCraft #25617)
bool colorLookupUnapplied(const PixelFormat& f);

class NativeAdjustment {
public:
    // Layer : calque de réglage, dont les tables suivent les niveaux de la profondeur ; Command : Image › Réglages (courbes
    // sans arrondi) ; InkPlanes : luminosité des encres CMJN, posée dans des tampons RVB (styles et masquages en CMJN)
    enum class Use { Layer, Command, InkPlanes };
    NativeAdjustment(const Adjustment& a, const DocumentColor& c, Use use);
    ~NativeAdjustment();
    NativeAdjustment(const NativeAdjustment&) = delete;
    NativeAdjustment& operator=(const NativeAdjustment&) = delete;

    // n pixels RVBA droits (RVB du document, voir readRgba) ; (x, y) : position du premier (tramage). Les pixels
    // transparents restent tels quels
    void rgba(float* px, int n, int x, int y) const;
    // Le réglage a-t-il une règle sur les couches du document, encres ou L, a, b ? (Invert, Isohélie, Seuil, Luminosité…)
    bool onChannels() const { return static_cast<bool>(channel_); }
    // Les couleurs d'un pixel (normalisées) ; à n'appeler que si onChannels()
    void channels(float* px) const { channel_(px); }

private:
    std::function<std::array<float, 3>(const std::array<float, 3>&, int, int)> pixel_;
    std::function<void(float*)> channel_;
};

// Calque Grain : bruit monochrome tiré de la position dans le document (PhotoCraft, compose/adjust/grain.rs, #1748). La
// taille des cellules suit le petit côté du document ; le noir et le blanc purs ne changent pas.
class GrainNoise {
public:
    GrainNoise(const Adjustment& a, const Rect& canvas);
    // hdr : valeurs linéaires d'un document 32 bits, bruitées dans un codage de puissance 2,2 et non écrêtées
    void rgba(float* px, int n, int x, int y, bool hdr) const;

private:
    float amount_, invCell_, invFineCell_, roughness_;
    uint32_t seed_;
    int reduced_; // aperçu : chaque pixel de l'image réduite prend la moyenne du bruit de ceux qu'il remplace
};

// Remplacement de couleur : le déplacement en teinte (degrés), saturation et luminosité (±100), dosé par k
std::array<float, 3> shiftColor(const std::array<float, 3>& c, float k, float hue, float saturation, float lightness);

// Le même réglage préparé une fois pour toutes les tuiles d'un calque (les derniers employés sont gardés)
std::shared_ptr<const NativeAdjustment> preparedAdjustment(const std::shared_ptr<const Adjustment>& a, const DocumentColor& c, NativeAdjustment::Use use);

// Applique fn aux pixels RVBA droits du calque (fn : pixels, nombre, position dans le document), dosé par la sélection ;
// rend la zone modifiée, dans le document. Le tampon doit avoir une couleur (TileBuffer::color).
Rect mapRgbaRows(Plane& layer, const Rect& docBounds, const Mask& selection, const std::function<void(float*, int, int, int)>& fn);
// Toute la zone occupée par le calque (ou area, dans le calque), en un seul tampon, pour les calculs de voisinage : fn
// modifie les pixels sur place, la sélection dose ensuite
Rect mapRgbaArea(Plane& layer, const Rect& docBounds, const Mask& selection, const std::function<void(std::vector<std::array<float, 4>>&, Rect)>& fn,
                 std::optional<Rect> area = std::nullopt);
// applyAdjustment pour ces documents : sur les couches mêmes (encres, L, a, b) quand le réglage y a une règle, sinon en RVB
Rect applyNativeAdjustment(Plane& layer, const Rect& docBounds, const Adjustment& adj, const Mask& selection);

} // namespace img

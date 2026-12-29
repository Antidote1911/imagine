// Ce que lit un outil qui recopie des pixels (tampons, correcteurs, forme d'historique, Pièce, Retirer…) : un pixel du
// document demandé, dans l'image RVBA 8 bits prémultipliée ou dans les valeurs exactes du document où l'on peint.
#pragma once

#include "layer.h"
#include "mask.h"
#include "nativepixels.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>

namespace img {

class Document;

class PixelSource {
public:
    using Rgba = std::function<Rgba8(int x, int y)>;
    // px : les couches de c puis l'alpha, non prémultiplié
    using Exact = std::function<void(const DocumentColor& c, int x, int y, float* px)>;

    PixelSource() = default;
    PixelSource(std::nullptr_t) {}
    // Une image qui n'existe qu'en 8 bits (motif)
    template <class F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, PixelSource> && std::is_invocable_r_v<Rgba8, F, int, int>)
    PixelSource(F rgba) : rgba_(std::move(rgba))
    {
    }
    PixelSource(Rgba rgba, Exact exact) : rgba_(std::move(rgba)), exact_(std::move(exact)) {}
    // Un calque ou une image fusionnée, figés : ses valeurs exactes s'il en a, converties si le document peint en a d'autres
    static PixelSource of(Plane plane);

    explicit operator bool() const { return static_cast<bool>(rgba_); }
    Rgba8 operator()(int x, int y) const { return rgba_(x, y); }
    void read(const DocumentColor& c, int x, int y, float* px) const;
    // La même, décalée : le pixel (x, y) est celui de (x - dx, y - dy)
    PixelSource shifted(int dx, int dy) const;
    // La même, tournée comme wrapPlane : ce qui sort de canvas y revient par le bord opposé
    PixelSource wrapped(Rect canvas, int dx, int dy) const;
    // L'image même, à sa place, si la lire d'un bloc donne ce que donne chaque pixel ; c : le document peint (nullptr : RVB 8 bits)
    std::optional<Plane> image(const DocumentColor* c) const;
    // Plusieurs fils peuvent la lire ensemble : vrai d'une image figée ou d'un motif, à dire pour une autre fonction
    bool concurrent() const { return concurrent_; }
    PixelSource& setConcurrent(bool on)
    {
        concurrent_ = on;
        return *this;
    }
    // Un motif : ses parties transparentes sont les siennes, pas un manque de source (Correcteur)
    bool pattern() const { return pattern_; }
    PixelSource& setPattern(bool on)
    {
        pattern_ = on;
        return *this;
    }

private:
    Rgba rgba_;
    Exact exact_;
    bool concurrent_ = false, pattern_ = false;
    std::shared_ptr<const Plane> image_; // d'une image figée
    int dx_ = 0, dy_ = 0;
    uint64_t id_ = newId(); // pour ce que chaque fil retient d'elle
    static uint64_t newId();
};

// L'image fusionnée, en coordonnées du document, avec ses valeurs exactes hors du RVB 8 bits
Plane mergedPlane(const Document& doc);
// Seulement les tuiles que touche la zone r du document, à leur place ; transparente ailleurs
Plane mergedPart(const Document& doc, Rect r);

// Copier et Coller : les valeurs exactes copiées, à leur place dans le document d'origine ; vide en RVB 8 bits, où
// l'image suffit
struct PixelClip {
    Plane plane;
    Rect size; // zone copiée, depuis (0, 0) dans plane
    std::vector<int> components{}; // plusieurs couches de couleur copiées seules : lesquelles
    bool empty() const { return size.empty(); }
};
// La zone r (document) de l'image, son alpha multiplié par la sélection
PixelClip copyPixels(const Plane& image, Rect r, const Mask& selection);
// Les valeurs brutes de la copie, ligne par ligne, et son enregistrement (format, profil CMJN, valeurs)
std::vector<uint8_t> clipBytes(const PixelClip& clip);
std::vector<uint8_t> encodeClip(const PixelClip& clip);
std::shared_ptr<const PixelClip> decodeClip(const uint8_t* data, size_t size);
bool sameClip(const std::shared_ptr<const PixelClip>& a, const std::shared_ptr<const PixelClip>& b); // mêmes valeurs
// Copier avec des couches de couleur ciblées (targets : bits 1, 2, 4, 8) : une seule devient une copie en gris, en ton ;
// plusieurs gardent leurs valeurs, les autres à zéro. Un pixel est copié aussi fort qu'il est opaque ; vide si la zone n'a
// aucun pixel (PhotoCraft channel_clip.rs #2307, #29072, #29304)
PixelClip copyChannels(const Plane& layer, const DocumentColor& c, Rect r, const Mask& selection, uint8_t targets);
// Coller dans les couches ciblées, le coin de la copie en (x, y) du document : une couche prend la luminosité, plusieurs
// prennent chacune la leur. limit : Coller dedans (inside) ou dehors. La transparence du calque reste la même
void pasteChannels(Plane& layer, const DocumentColor& c, Rect canvas, const PixelClip& clip, int x, int y, uint8_t targets, const Mask* limit, bool inside);
// Pose la copie depuis l'origine du calque, dans le format c
void pastePixels(Plane& layer, const DocumentColor& c, const PixelClip& clip);

// Valeurs d'un pixel d'un document (from) vers celles d'un autre, par le RVB
void convertPixel(const DocumentColor& from, const float* px, const DocumentColor& to, float* out);

} // namespace img

// Ce que lit un outil qui recopie des pixels (tampons, correcteurs, forme d'historique, Pièce, Retirer…) : un pixel du
// document demandé, dans l'image RVBA 8 bits prémultipliée ou dans les valeurs exactes du document où l'on peint.
#pragma once

#include "layer.h"
#include "nativepixels.h"

#include <array>
#include <functional>
#include <memory>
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

private:
    Rgba rgba_;
    Exact exact_;
    // Dernière couleur 8 bits convertie : les pixels voisins d'un motif se ressemblent
    mutable const DocumentColor* lastFor_ = nullptr;
    mutable Rgba8 last_{};
    mutable std::array<float, 5> lastPx_{};
};

// L'image fusionnée, en coordonnées du document, avec ses valeurs exactes hors du RVB 8 bits
Plane mergedPlane(const Document& doc);

// Valeurs d'un pixel d'un document (from) vers celles d'un autre, par le RVB
void convertPixel(const DocumentColor& from, const float* px, const DocumentColor& to, float* out);

} // namespace img

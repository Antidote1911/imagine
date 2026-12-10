// Types de base du cœur d'Imagine (aucune dépendance à Qt).
#pragma once

#include <algorithm>
#include <cstdint>

namespace img {

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;

    bool empty() const { return w <= 0 || h <= 0; }
    int right() const { return x + w; }   // exclu
    int bottom() const { return y + h; }  // exclu

    Rect intersected(const Rect& o) const
    {
        const int x0 = std::max(x, o.x), y0 = std::max(y, o.y);
        const int x1 = std::min(right(), o.right()), y1 = std::min(bottom(), o.bottom());
        if (x1 <= x0 || y1 <= y0) return {};
        return {x0, y0, x1 - x0, y1 - y0};
    }
    Rect united(const Rect& o) const
    {
        if (empty()) return o;
        if (o.empty()) return *this;
        const int x0 = std::min(x, o.x), y0 = std::min(y, o.y);
        const int x1 = std::max(right(), o.right()), y1 = std::max(bottom(), o.bottom());
        return {x0, y0, x1 - x0, y1 - y0};
    }
    Rect translated(int dx, int dy) const { return {x + dx, y + dy, w, h}; }
    bool contains(int px, int py) const { return px >= x && py >= y && px < right() && py < bottom(); }
    bool operator==(const Rect&) const = default;
};

// Division entière arrondie vers le bas (les coordonnées de tuile peuvent être négatives).
inline int floorDiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

// Couleur 8 bits par composante. Les tampons de pixels sont en alpha prémultiplié ; les couleurs
// choisies par l'utilisateur (pinceau) sont en alpha droit, le commentaire le précise à chaque usage.
struct Rgba8 {
    uint8_t r = 0, g = 0, b = 0, a = 0;
    bool operator==(const Rgba8&) const = default;
};

// a × b / 255, arrondi exact.
inline uint8_t mul255(unsigned a, unsigned b)
{
    const unsigned t = a * b + 128;
    return static_cast<uint8_t>((t + (t >> 8)) >> 8);
}

} // namespace img

#pragma once

#include "parallel.h"
#include "tilebuffer.h"

namespace img {

// fn(tx, ty, rang) pour chaque tuile de r, sur plusieurs fils quand la copie prendrait plus d'une ou deux millisecondes
template <class F> void eachTile(Rect r, const F& fn)
{
    const int tx0 = floorDiv(r.x, kTile), ty0 = floorDiv(r.y, kTile), nx = floorDiv(r.right() - 1, kTile) - tx0 + 1, ny = floorDiv(r.bottom() - 1, kTile) - ty0 + 1;
    const size_t n = static_cast<size_t>(nx) * static_cast<size_t>(ny);
    const auto one = [&](size_t i) { fn(tx0 + static_cast<int>(i % static_cast<size_t>(nx)), ty0 + static_cast<int>(i / static_cast<size_t>(nx)), i); };
    if (n >= 16 && int64_t(r.w) * r.h >= 1 << 20) {
        const CancelScope none(nullptr); // ni une copie ni une écriture ne s'arrête à moitié
        parallelFor(n, one);
    } else
        for (size_t i = 0; i < n; ++i) one(i);
}

} // namespace img

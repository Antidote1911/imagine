// Tampon de pixels RGBA 8 bits prémultiplié, découpé en tuiles partagées (copie à l'écriture).
//
// Copier un TileBuffer ne copie que des pointeurs : l'historique et les traits de pinceau gardent ainsi
// l'état précédent sans dupliquer l'image. Une tuile absente est entièrement transparente.
#pragma once

#include "types.h"

#include <array>
#include <cstddef>
#include <memory>
#include <vector>

namespace img {

constexpr int kTile = 256;

struct Tile {
    std::array<uint8_t, kTile * kTile * 4> px{};
    uint8_t* at(int x, int y) { return px.data() + (static_cast<size_t>(y) * kTile + x) * 4; }
    const uint8_t* at(int x, int y) const { return px.data() + (static_cast<size_t>(y) * kTile + x) * 4; }
};

class TileBuffer {
public:
    TileBuffer() = default;
    TileBuffer(int width, int height);

    int width() const { return w_; }
    int height() const { return h_; }
    int tilesX() const { return tx_; }
    int tilesY() const { return ty_; }
    Rect bounds() const { return {0, 0, w_, h_}; }

    // Tuile en lecture : nullptr si elle est vide (transparente).
    const Tile* tile(int tx, int ty) const { return tiles_[index(tx, ty)].get(); }
    // Tuile en écriture : créée si absente, copiée si elle est partagée.
    Tile& writable(int tx, int ty);

    Rgba8 pixel(int x, int y) const;
    void fill(Rgba8 premultiplied);
    void clear();

    // Copie d'un rectangle (déjà limité au tampon) depuis ou vers une mémoire contiguë RGBA.
    void readRect(Rect r, uint8_t* dst, std::ptrdiff_t stride) const;
    void writeRect(Rect r, const uint8_t* src, std::ptrdiff_t stride);

    size_t allocatedTiles() const;

private:
    size_t index(int tx, int ty) const { return static_cast<size_t>(ty) * tx_ + tx; }

    int w_ = 0, h_ = 0, tx_ = 0, ty_ = 0;
    std::vector<std::shared_ptr<Tile>> tiles_;
};

} // namespace img

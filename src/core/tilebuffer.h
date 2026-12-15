// Tampon de pixels RGBA 8 bits prémultiplié, découpé en tuiles partagées (copie à l'écriture).
//
// Le tampon n'a pas de limites : les tuiles sont créées à la demande, à des coordonnées qui peuvent être
// négatives. Un calque garde ainsi ce qui dépasse du document. Copier un TileBuffer ne copie que des
// pointeurs : l'historique et les traits de pinceau gardent l'état précédent sans dupliquer l'image.
// Une tuile absente vaut partout la valeur de remplissage : transparente pour un calque, un gris opaque pour
// un masque de fusion.
#pragma once

#include "types.h"

#include <array>
#include <cstddef>
#include <memory>
#include <unordered_map>

namespace img {

constexpr int kTile = 256;

struct NativePixels;  // nativepixels.h
struct DocumentColor; // nativepixels.h

struct Tile {
    std::array<uint8_t, kTile * kTile * 4> px{};
    // Valeurs exactes d'un document 16 ou 32 bits, CMJN, Lab ou gris (nativepixels.h) ; nullptr : px dit tout.
    // Elles valent pour les pixels égaux à ceux de nativeProxy (nullptr : pour toute la tuile)
    std::shared_ptr<const NativePixels> native;
    std::shared_ptr<const std::array<uint8_t, kTile * kTile * 4>> nativeProxy;
    uint8_t* at(int x, int y) { return px.data() + (static_cast<size_t>(y) * kTile + x) * 4; }
    const uint8_t* at(int x, int y) const { return px.data() + (static_cast<size_t>(y) * kTile + x) * 4; }
};

// Clé d'une tuile dans une table : coordonnées de tuile (signées) sur 64 bits.
inline uint64_t tileKey(int tx, int ty)
{
    return (static_cast<uint64_t>(static_cast<uint32_t>(ty)) << 32) | static_cast<uint32_t>(tx);
}
inline int tileKeyX(uint64_t key) { return static_cast<int32_t>(static_cast<uint32_t>(key)); }
inline int tileKeyY(uint64_t key) { return static_cast<int32_t>(static_cast<uint32_t>(key >> 32)); }

class TileBuffer {
public:
    using Map = std::unordered_map<uint64_t, std::shared_ptr<Tile>>;

    // Valeur des pixels hors des tuiles présentes (à régler sur un tampon vide).
    Rgba8 fillValue() const { return fill_; }
    void setFillValue(Rgba8 premultiplied)
    {
        fill_ = premultiplied;
        touch();
    }
    // Révision du contenu : changée par toute écriture, tirée d'un compteur global. Deux tampons de même révision ont
    // le même contenu (l'un est une copie non modifiée de l'autre) : sert de clé aux caches (masque effectif).
    uint64_t revision() const { return rev_; }

    // Couleur du document, posée sur les tampons de ses calques quand ce document n'est pas en RVB 8 bits (nullptr
    // sinon ; pour un masque ou une couche alpha, coverageColor) : un calcul sait ainsi qu'il doit travailler sur les valeurs exactes
    const std::shared_ptr<const DocumentColor>& color() const { return color_; }
    void setColor(std::shared_ptr<const DocumentColor> c) { color_ = std::move(c); }

    // Tuile en lecture : nullptr si elle est absente (elle vaut alors fillValue() partout).
    const Tile* tile(int tx, int ty) const
    {
        const auto it = tiles_.find(tileKey(tx, ty));
        return it == tiles_.end() ? nullptr : it->second.get();
    }
    // Tuile en écriture : créée si absente, copiée si elle est partagée.
    Tile& writable(int tx, int ty);
    // Pose une tuile toute faite (lecture d'un fichier) ; nullptr la retire.
    void setTile(int tx, int ty, std::shared_ptr<Tile> tile);
    const Map& tiles() const { return tiles_; }
    // Mêmes tuiles partagées (copie sans modification) : sans lire les pixels
    bool sameTiles(const TileBuffer& o) const
    {
        if (tiles_.size() != o.tiles_.size()) return false;
        for (const auto& [k, t] : tiles_) {
            const auto it = o.tiles_.find(k);
            if (it == o.tiles_.end() || it->second != t) return false;
        }
        return true;
    }

    Rgba8 pixel(int x, int y) const;
    // Remplit un rectangle ; les tuiles entièrement couvertes partagent une seule tuile.
    void fillRect(Rect r, Rgba8 premultiplied);
    void clear()
    {
        tiles_.clear();
        touch();
    }
    // Ne garde que ce qui est dans le rectangle r (le reste reprend la valeur de remplissage).
    void clip(Rect r);
    // Retire les tuiles qui valent partout la valeur de remplissage.
    void pruneEmpty();

    // Copie d'un rectangle depuis ou vers une mémoire contiguë RGBA.
    void readRect(Rect r, uint8_t* dst, std::ptrdiff_t stride) const;
    void writeRect(Rect r, const uint8_t* src, std::ptrdiff_t stride);

    // Rectangle englobant les tuiles présentes (aligné sur les tuiles), vide s'il n'y en a aucune.
    Rect bounds() const;
    size_t allocatedTiles() const { return tiles_.size(); }

private:
    void touch();
    Map tiles_;
    Rgba8 fill_{};
    uint64_t rev_ = 0;
    std::shared_ptr<const DocumentColor> color_;
};

} // namespace img

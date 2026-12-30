// Tampon de pixels RGBA 8 bits prémultiplié, découpé en tuiles partagées (copie à l'écriture).
//
// Le tampon n'a pas de limites : les tuiles sont créées à la demande, à des coordonnées qui peuvent être
// négatives. Un calque garde ainsi ce qui dépasse du document. Copier un TileBuffer ne copie que des
// pointeurs : l'historique et les traits de pinceau gardent l'état précédent sans dupliquer l'image.
// Une tuile absente vaut partout la valeur de remplissage : transparente pour un calque, un gris opaque pour
// un masque de fusion.
//
// Au repos, une tuile de masque (gris opaque) ne garde que ses valeurs, une par pixel (GrayTile). Elle redevient une tuile
// RGBA quand on y écrit (writable) ; packGray() la resserre, à l'enregistrement d'un état de l'historique.
#pragma once

#include "types.h"

#include <atomic>
#include <cstddef>
#include <memory>
#include <unordered_map>
#include <vector>

namespace img {

// p n'est plus tenue que par l'appelant (use_count), qui va y écrire : ce qu'un autre fil y a lu avant de la rendre est fini
template <class T> void takenBack([[maybe_unused]] const std::shared_ptr<T>& p)
{
#ifdef __SANITIZE_THREAD__
    const std::shared_ptr<T> again = p; // ThreadSanitizer ne suit pas les barrières ; le compteur, si
#else
    std::atomic_thread_fence(std::memory_order_acquire);
#endif
}

constexpr int kTile = 256;

struct NativePixels;  // nativepixels.h
struct DocumentColor; // nativepixels.h

struct Tile;
struct SpilledTile; // tilescratch.h
// Tuile de masque au repos : une valeur par pixel, à la profondeur du document (sampleBytes octets : 1, 2 ou 4)
struct GrayTile {
    int bytes = 1;
    std::vector<uint8_t> v;
    void read8(int x, int y, int n, uint8_t* out) const; // n valeurs d'une ligne, arrondies à 8 bits
    void read(int x, int y, int n, float* out) const;    // de 0 à 1
    // L'image RGBA, faite à la première demande : pour le code qui lit une tuile sans savoir que c'est un masque
    const Tile& opened() const;

private:
    mutable std::atomic<std::shared_ptr<const Tile>> open_;
};

struct Tile {
    Tile() : px(static_cast<size_t>(kTile) * kTile * 4) {}
    explicit Tile(std::shared_ptr<const GrayTile> g) : gray(std::move(g)) {}

    std::vector<uint8_t> px; // RGBA prémultiplié ; vide si gray est donné
    // Masque au repos : px, native et nativeProxy sont vides
    std::shared_ptr<const GrayTile> gray;
    // Valeurs exactes d'un document 16 ou 32 bits, CMJN, Lab ou gris (nativepixels.h) ; nullptr : px dit tout.
    // Elles valent pour les pixels égaux à ceux de nativeProxy (nullptr : pour toute la tuile)
    std::shared_ptr<const NativePixels> native;
    std::shared_ptr<const std::vector<uint8_t>> nativeProxy;
    // Donné : les pixels sont dans le fichier d'échange, tout ce qui précède est vide. Seul History a de telles tuiles, jamais dans
    // l'état courant, et il les relit avant de les rendre
    std::shared_ptr<const SpilledTile> away;
    uint8_t* at(int x, int y) { return const_cast<uint8_t*>(static_cast<const Tile*>(this)->at(x, y)); }
    const uint8_t* at(int x, int y) const
    {
        const std::vector<uint8_t>& from = gray ? gray->opened().px : px;
        return from.data() + (static_cast<size_t>(y) * kTile + static_cast<size_t>(x)) * 4;
    }
};
// La tuile en RGBA, avec ses valeurs exactes : t elle-même, ou une copie ouverte d'une tuile de masque au repos
std::shared_ptr<const Tile> openTile(const std::shared_ptr<const Tile>& t);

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
    // La même en deux temps, pour écrire dans plusieurs tuiles à la fois : slot, une tuile après l'autre (sous verrou), donne
    // la place de la tuile, qui ne bouge plus tant qu'on n'en retire pas ; open, chacun la sienne, en copie les pixels
    std::shared_ptr<Tile>& slot(int tx, int ty)
    {
        touch();
        return tiles_[tileKey(tx, ty)];
    }
    // proxy : garder l'image d'avant à côté des valeurs exactes ; inutile à qui écrit les deux ensemble
    Tile& open(std::shared_ptr<Tile>& slot, bool proxy = true) const;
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
    // Refait depuis was : reprend ses tuiles aux mêmes pixels, sans les garder en double, et rend le cadre de celles qui changent
    Rect keepEqualTiles(const TileBuffer& was);
    // Resserre les tuiles d'un gris opaque dont les valeurs exactes sont à jour (masques et couches alpha). Le contenu ne
    // change pas, la révision non plus ; une tuile posée à plusieurs places reste partagée
    void packGray();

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

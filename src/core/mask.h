// Masque 8 bits de la taille du document : la sélection (0 = hors sélection, 255 = sélectionné).
//
// Découpé en tuiles partagées comme les pixels : la copie est légère, une tuile absente vaut 0 et les
// tuiles entièrement sélectionnées partagent une seule tuile. Un masque sans tuile veut dire « pas de
// sélection ». Hors du document, le masque vaut toujours 0.
#pragma once

#include "tilebuffer.h"

#include <memory>
#include <vector>

namespace img {

struct MaskTile {
    std::vector<uint8_t> v = std::vector<uint8_t>(static_cast<size_t>(kTile) * kTile);
    // Donné : v est vide, ses valeurs sont dans le fichier d'échange (mêmes règles que Tile::away)
    std::shared_ptr<const SpilledTile> away;
};

struct PointF {
    float x = 0, y = 0;
    bool operator==(const PointF&) const = default;
};

class Mask {
public:
    // Comment une nouvelle forme se combine à la sélection (les quatre boutons de la barre d'options).
    enum class Op { Replace, Add, Subtract, Intersect };

    Mask() = default;
    Mask(int width, int height);

    int width() const { return w_; }
    int height() const { return h_; }
    Rect extent() const { return {0, 0, w_, h_}; }
    bool empty() const { return count_ == 0; } // rien de sélectionné

    uint8_t at(int x, int y) const;
    // Copie n valeurs de la ligne y à partir de x ; hors du masque : 0.
    void readRow(int y, int x, int n, uint8_t* out) const;
    const MaskTile* tile(int tx, int ty) const { return tiles_[index(tx, ty)].get(); }
    int tilesX() const { return tx_; }
    const std::vector<std::shared_ptr<MaskTile>>& tiles() const { return tiles_; }
    int tilesY() const { return ty_; }

    // Rectangle englobant exact des valeurs non nulles.
    Rect bounds() const;
    // Un seul rectangle à bords nets : tout est sélectionné à 255 dans bounds(), rien ailleurs. Faux pour un masque vide.
    bool sharpRect() const;

    void invert();
    Mask hardened() const; // tout ce qui est un peu sélectionné l'est entièrement
    void combine(const Mask& shape, Op op);
    // L'arithmétique des couches (Mémoriser et Récupérer la sélection) : a + b − ab, a (1 − b) et ab entre forces partielles
    void combineScaled(const Mask& shape, Op op);

    static Mask all(int width, int height);
    static Mask rect(int width, int height, Rect r);
    // Ellipse inscrite dans le rectangle (x0, y0)-(x1, y1), en coordonnées du document.
    static Mask ellipse(int width, int height, float x0, float y0, float x1, float y1, bool antialias);
    // Polygone fermé. Pair-impair : ce qu'il entoure deux fois est un trou ; Lasso : tout ce qu'il entoure est pris, sauf ce qu'une
    // boucle en sens contraire annule (PhotoCraft #33243).
    enum class Rule { EvenOdd, Lasso };
    static Mask polygon(int width, int height, const std::vector<PointF>& points, bool antialias, Rule rule = Rule::EvenOdd);

    // Masque à partir de valeurs contiguës (une ligne tous les stride octets).
    static Mask fromBytes(int width, int height, const uint8_t* data, std::ptrdiff_t stride);

    // Lecture d'un fichier : pose une tuile, puis normalize() une fois toutes les tuiles posées.
    void setTile(int tx, int ty, std::shared_ptr<MaskTile> tile);
    void normalize();

    bool operator==(const Mask& o) const;

private:
    size_t index(int tx, int ty) const { return static_cast<size_t>(ty) * tx_ + tx; }
    MaskTile& writable(int tx, int ty);
    template <class Spans> static Mask rasterize(int width, int height, Rect box, bool antialias, Spans spans);

    int w_ = 0, h_ = 0, tx_ = 0, ty_ = 0;
    size_t count_ = 0; // tuiles présentes
    std::vector<std::shared_ptr<MaskTile>> tiles_;
};

// Arête du contour d'une sélection, entre deux coins de pixels (horizontale ou verticale).
struct Edge {
    int x0, y0, x1, y1;
};
// Contour de la sélection (frontière entre les valeurs >= 128 et les autres), arêtes alignées fusionnées.
std::vector<Edge> outline(const Mask& mask);

} // namespace img

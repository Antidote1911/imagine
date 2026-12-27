// Pointe échantillonnée d'une forme : quantité de peinture par pixel en 16 bits, lue à toute taille par une pyramide de
// réductions (règles de PhotoCraft, crates/paint/src/tile.rs et render.rs).
#pragma once

#include "tilebuffer.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace img {

class TipMips;

// Pointe échantillonnée (Edition › Définir une forme prédéfinie…) : quantité de peinture par pixel, 65535 = pleine
struct BrushTip {
    int width = 0, height = 0;
    std::vector<uint16_t> data;
    float at(float x, float y) const; // bilinéaire, 0 hors de la pointe
    uint8_t byte(size_t i) const { return static_cast<uint8_t>((data[i] + 128) / 257); }
    bool eightBit() const; // toutes ses valeurs tiennent sur 8 bits
    bool valid() const { return width > 0 && height > 0 && data.size() == static_cast<size_t>(width) * static_cast<size_t>(height); }
    // Depuis des octets (255 = plein)
    static std::shared_ptr<BrushTip> from8(int width, int height, const uint8_t* bytes);
    // Pyramide de la pointe, faite au premier usage puis gardée avec elle ; data ne change plus ensuite
    std::shared_ptr<const TipMips> mips() const;

private:
    struct Slot {
        std::mutex lock;
        std::shared_ptr<const TipMips> value;
        Slot() = default;
        Slot(const Slot&) {} // une copie modifiable refait la sienne
        Slot& operator=(const Slot&)
        {
            value.reset();
            return *this;
        }
    };
    mutable Slot mips_;
};

class TipMips {
public:
    struct Level {
        int w = 0, h = 0;
        std::vector<uint16_t> data;
    };
    explicit TipMips(const BrushTip& tip);
    std::vector<Level> reduced; // moitié, quart… de la pointe, jusqu'à un pixel
    bool binary = false;        // la pointe n'a que du vide et du plein
    // Pointe binaire dessinée sous sa taille : niveaux [1, 2, 1] / 4 centrés sur les pixels pairs, chacun la moitié du précédent
    // (PhotoCraft, reduced_tip.rs, #18235 et #19087) ; vide pour une pointe grise ou d'un pixel
    std::vector<Level> tent;
    // Niveau pour une pointe dont le grand côté fait px pixels : 0, la pointe elle-même
    int levelFor(const BrushTip& tip, float px) const;
};

// Projection du pinceau (Dynamique de forme) : la pointe est écrasée dans la direction de l'inclinaison, ou allongée
struct TipProjection {
    float angle = 0; // radians, y vers le haut
    float scale = 1; // 1 : aucune
    bool active() const { return scale < 0.999f || scale > 1; }
};

// Du pixel du document au repère de la pointe, autour du centre du tampon
class TipFrame {
public:
    TipFrame(float angle, bool flipX, bool flipY, const TipProjection& projection);
    // (dx, dy) : écart au centre, y vers le bas ; u : grand axe, v : petit axe, vers le bas
    void map(float dx, float dy, float& u, float& v) const
    {
        if (projected_) {
            const float t = (dx * ax_ - dy * ay_) * k_;
            dx += t * ax_;
            dy -= t * ay_;
        }
        u = (dx * cs_ - dy * sn_) * fx_;
        v = (dx * sn_ + dy * cs_) * fy_;
    }
    float cs() const { return cs_; }
    float sn() const { return sn_; }
    bool projected() const { return projected_; }

private:
    float cs_, sn_, fx_, fy_, ax_ = 1, ay_ = 0, k_ = 0;
    bool projected_;
};

// Couverture d'une pointe échantillonnée, pixel par pixel
class SampledTip {
public:
    // measured : une pointe binaire, droite et sans dynamique est posée comme dans Photoshop (centre au milieu d'un de ses
    // pixels ; sous sa taille, en pixels entiers, deux niveaux voisins de TipMips::tent mélangés)
    SampledTip(const BrushTip& tip, float cx, float cy, float radius, float roundness, const TipFrame& frame, bool measured);
    float at(int x, int y) const
    {
        if (reduced_) return reducedAt(static_cast<float>(x) + 0.5f - cx_, static_cast<float>(y) + 0.5f - cy_);
        float u, v;
        frame_.map(static_cast<float>(x) + 0.5f - cx_, static_cast<float>(y) + 0.5f - cy_, u, v);
        const float px = u * inverse_ + hotX_, py = v * inverseY_ + hotY_;
        if (px < -1 || py < -1 || px > w_ + 1 || py > h_ + 1) return 0;
        return sample(px * levelX_ - 0.5f, py * levelY_ - 0.5f);
    }
    Rect box() const { return box_; } // pixels que la pointe peut toucher

private:
    struct Grid {
        const uint16_t* data = nullptr;
        int w = 0, h = 0;
        float scale = 1; // pixels du niveau par pixel de la pointe
    };
    float reducedAt(float dx, float dy) const
    {
        if (!(dx > x0_ && dx < x1_ && dy > y0_ && dy < y1_)) return 0;
        const float u = dx * inverse_ + hotX_, v = dy * inverse_ + hotY_;
        const float fine = sample(u * fine_.scale, v * fine_.scale, fine_);
        return blend_ > 0 ? fine + (sample(u * coarse_.scale, v * coarse_.scale, coarse_) - fine) * blend_ : fine;
    }
    void reduce(const BrushTip& tip, float cx, float cy, float size);
    float sample(float fx, float fy) const { return sample(fx, fy, {data_, lw_, lh_, 1}); }
    static float sample(float fx, float fy, const Grid& g)
    {
        // Partie entière sans appel à floor
        int x0 = static_cast<int>(fx), y0 = static_cast<int>(fy);
        x0 -= static_cast<float>(x0) > fx;
        y0 -= static_cast<float>(y0) > fy;
        const float tx = fx - static_cast<float>(x0), ty = fy - static_cast<float>(y0);
        float p00, p10, p01, p11;
        if (x0 >= 0 && y0 >= 0 && x0 + 1 < g.w && y0 + 1 < g.h) {
            const uint16_t* d = g.data + static_cast<size_t>(y0) * static_cast<size_t>(g.w) + x0;
            p00 = d[0], p10 = d[1], p01 = d[g.w], p11 = d[g.w + 1];
        } else {
            const auto get = [&g](int x, int y) -> float {
                return x < 0 || y < 0 || x >= g.w || y >= g.h ? 0.0f : g.data[static_cast<size_t>(y) * static_cast<size_t>(g.w) + static_cast<size_t>(x)];
            };
            p00 = get(x0, y0), p10 = get(x0 + 1, y0), p01 = get(x0, y0 + 1), p11 = get(x0 + 1, y0 + 1);
        }
        const float top = p00 + (p10 - p00) * tx, bottom = p01 + (p11 - p01) * tx;
        return (top + (bottom - top) * ty) * (1 / 65535.0f);
    }

    TipFrame frame_;
    std::shared_ptr<const TipMips> mips_;
    const uint16_t* data_;
    int lw_, lh_; // niveau lu
    float cx_, cy_, w_, h_, inverse_, inverseY_, hotX_, hotY_, levelX_, levelY_;
    bool reduced_ = false; // la pointe binaire est dessinée sous sa taille
    Grid fine_, coarse_;
    float blend_ = 0, x0_ = 0, y0_ = 0, x1_ = 0, y1_ = 0; // part du niveau grossier ; bornes peintes autour du centre
    Rect box_;
};

// Taille d'une pointe binaire réduite : en pixels entiers, 4,3 comme 4 et 7,5 comme 8
float wholeTipSize(float size);

} // namespace img

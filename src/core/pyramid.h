// Image fusionnée du document, en tuiles et à plusieurs échelles (niveau 0 : taille réelle ; chaque niveau
// suivant est deux fois plus petit). L'affichage prend le niveau le plus proche du zoom : un zoom arrière sur
// une grande image reste net et ne lit que peu de pixels.
//
// Les tuiles sont calculées à la demande, sur plusieurs cœurs, et seulement là où l'affichage en a besoin.
// Une modification du document n'invalide que les tuiles touchées.
#pragma once

#include "document.h"

#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace img {

class Pyramid {
public:
    // 512 tuiles de 256 × 256 pixels RVBA, soit 128 Mio de pixels par vue au maximum
    // hors calcul et hors zone affichée si elle dépasse à elle seule cette limite.
    explicit Pyramid(size_t maxTiles = 512) : maxTiles_(maxTiles) {}

    struct Slot {
        std::shared_ptr<Tile> tile; // nullptr : tuile entièrement transparente
        uint64_t version = 0;       // change à chaque recalcul (pour les textures de la carte graphique)
        bool valid = false;
    };

    // À appeler quand la taille du document change ; tout est oublié.
    void reset(int docWidth, int docHeight);

    int levels() const { return static_cast<int>(levels_.size()); }
    // Taille du document au niveau donné.
    Rect extent(int level) const;
    // Niveau à afficher pour un zoom : le plus petit qui reste au moins aussi fin que l'écran.
    int levelFor(double zoom) const;

    // Le rectangle du document a changé.
    void invalidate(Rect docRect);
    // Calcule les tuiles du niveau qui touchent levelRect (en pixels de ce niveau).
    void prepare(const Document& doc, int level, Rect levelRect);
    // Tuile préparée, ou nullptr si elle est absente du cache. Le pointeur reste
    // valable jusqu'au prochain prepare() ou reset(). Garder tile pour un dessin différé.
    const Slot* slot(int level, int tx, int ty) const;

    size_t allocatedTiles() const;

    // Transformation d'affichage (épreuve) appliquée aux pixels fusionnés, RVBA prémultipliés ; vide : aucune.
    // Changer de transformation recalcule toutes les tuiles.
    using DisplayFilter = std::function<void(uint8_t* rgba, int w, int h, std::ptrdiff_t stride)>;
    // source (aperçu 32 bits) : compose l'image à la place de compositeView, quand toutes les couches se montrent
    using Source = std::function<void(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride)>;
    void setDisplayFilter(DisplayFilter filter, Source source = {});
    // Pixels fusionnés calculés ailleurs (aperçu d'un calque de filtre) : ils remplacent la composition des tuiles que l'une
    // des zones covered contient, jusqu'à dropReady. Sans effet avec une source. Ne périme aucune tuile
    void setReady(std::shared_ptr<const TileBuffer> pixels, std::vector<Rect> covered);
    bool dropReady(); // faux s'il n'y en avait pas
    // Aperçu Pixel Art (PhotoCraft #9831) : en réduction, un pixel sur deux est gardé tel quel, sans moyenne
    void setSampled(bool on);

    // Ce qui fait l'image des tuiles, le document mis à part : de quoi les composer ailleurs (composeLevel)
    struct Look {
        int width = 0, height = 0; // du document
        DisplayFilter filter;
        Source source;
        bool sampled = false;
    };
    Look look() const { return {w_, h_, filter_, source_, sampled_}; }
    uint64_t stamp() const { return counter_; } // change à chaque calcul de tuiles
    uint64_t lookStamp() const { return looks_; } // change dès que les tuiles composées ailleurs avec l'ancien look ne valent plus
    // Prend à made, composée ailleurs avec le même look, les tuiles qui manquent ici ; stale dit d'une zone du document si elle a
    // changé depuis. made reçoit celles qu'elles remplacent : libérer une grande vue prend du temps, qu'un autre fil peut passer
    void take(Pyramid& made, const std::function<bool(const Rect&)>& stale);

private:
    struct Entry : Slot {
        uint64_t use = 0;
        bool needed = false;
    };
    void prepareTiles(const Document& doc, int level, const std::vector<uint64_t>& keys);
    void trim();
    void compute(const Document& doc, int level, int tx, int ty, Slot& slot) const;

    int w_ = 0, h_ = 0;
    size_t maxTiles_;
    uint64_t clock_ = 0;
    uint64_t counter_ = 0;
    uint64_t looks_ = 0;
    DisplayFilter filter_;
    Source source_;
    std::shared_ptr<const TileBuffer> ready_;
    std::vector<Rect> covered_;
    bool sampled_ = false;
    std::vector<std::unordered_map<uint64_t, Entry>> levels_;
};

// Les tuiles à taille réelle que touchent les zones wanted, composées comme par une pyramide sans filtre : à donner à setReady.
// Ne lit que doc : peut tourner dans un autre fil, et s'abandonner (CancelScope)
std::shared_ptr<const TileBuffer> composeTiles(const Document& doc, const std::vector<Rect>& wanted);
// De même, d'après une copie du document réduite level fois de moitié : une ébauche, bien plus vite sous un réglage qui lit toute
// l'image
std::shared_ptr<const TileBuffer> draftTiles(const Document& doc, const std::vector<Rect>& wanted, int level);
// Les pixels de la zone r du niveau level, comme dans les tuiles d'une pyramide, sans en garder aucune. Mêmes libertés
void composeLevel(const Document& doc, const Pyramid::Look& look, int level, Rect r, uint8_t* out, std::ptrdiff_t stride);

} // namespace img

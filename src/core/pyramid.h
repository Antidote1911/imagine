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
    // Tuile préparée, ou nullptr si prepare() ne l'a pas encore calculée.
    const Slot* slot(int level, int tx, int ty) const;

    size_t allocatedTiles() const;

    // Transformation d'affichage (épreuve) appliquée aux pixels fusionnés, RVBA prémultipliés ; vide : aucune.
    // Changer de transformation recalcule toutes les tuiles.
    using DisplayFilter = std::function<void(uint8_t* rgba, int w, int h, std::ptrdiff_t stride)>;
    // source (aperçu 32 bits) : compose l'image à la place de compositeView, quand toutes les couches se montrent
    using Source = std::function<void(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride)>;
    void setDisplayFilter(DisplayFilter filter, Source source = {});

private:
    void compute(const Document& doc, int level, int tx, int ty, Slot& slot) const;

    int w_ = 0, h_ = 0;
    uint64_t counter_ = 0;
    DisplayFilter filter_;
    Source source_;
    std::vector<std::unordered_map<uint64_t, Slot>> levels_;
};

} // namespace img

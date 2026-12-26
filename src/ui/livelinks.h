// Pendant un geste, les objets et calques de filtre dont la carte de Dispersion suit un calque du document, les calques liés par
// propriété et les masques dynamiques : Session les fait calculer dans un autre fil sur une copie, et ses vues les montrent à la
// place des siens. Le document et l'historique n'en savent rien : au relâchement, commit() fait le calcul exact.
#pragma once

#include "core/geometry.h"
#include "core/livelink.h"
#include "core/perspective.h"
#include "core/pyramid.h"
#include "core/warp.h"

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class CanvasWidget;

// Ce qu'une vue montre, et ses tuiles composées d'avance : le geste n'attend pas leur composition
struct LivePicture {
    const CanvasWidget* view = nullptr;
    img::Rect seen; // en pixels du document
    int level = 0;
    bool composed = false; // la vue montre le document lui-même : ses tuiles peuvent se préparer
    img::Pyramid::Look look;
    uint64_t lookStamp = 0;
    img::Pyramid tiles;
};

// La transformation en cours, telle que la boîte la montre
struct LiveTransform {
    img::Homography matrix;
    img::Resample method = img::Resample::Bicubic;
    std::optional<img::Warp> warp;
    bool hardOutline = false;
};

// Un geste que le document ne porte pas encore : cette copie du document le reçoit, dans un autre fil
struct LiveGesture {
    std::function<void(img::Document&)> apply;
    // Les vues ne montrent pas son calque (dégradé classique : la ligne seule) : il se montre avec ceux qui le suivent
    bool unseen = false;
    uint64_t filters = 0; // l'objet dont il change les filtres dynamiques
    explicit operator bool() const { return static_cast<bool>(apply); }
};

// Ce que les vues répondent à Session::liveViewsWanted
struct LiveViews {
    std::vector<std::shared_ptr<LivePicture>> pictures;
    std::optional<LiveTransform> transform;
    LiveGesture gesture; // ou un autre geste
};

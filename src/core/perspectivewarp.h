// Edition › Déformation de perspective (portage de PhotoCraft, crates/algo/src/perspective.rs) : des plans
// (quadrilatères) tracés sur l'image en mode Disposition, dont on déplace ensuite les coins en mode Déformation ;
// l'image suit une application faite d'homographies par morceaux.
//
// Chaque plan envoie son quadrilatère source sur son quadrilatère d'arrivée par M = H_arrivée ∘ H_source⁻¹ (en
// passant par le carré unité : (u, v) sont les coordonnées projectives du plan). Sur une arête partagée par deux
// plans, chaque point vise la moyenne des images des deux plans ; l'écart est ajouté en s'effaçant à travers le
// plan. L'application est ainsi continue aux arêtes partagées, exactement l'homographie pour un plan seul, et
// l'identité quand rien n'a bougé. Hors des plans, le plan le plus proche. Les coins qui se touchent dans la source
// (à un demi-pixel) sont liés : ils ont une seule arrivée, la moyenne.
#pragma once

#include "perspective.h"
#include "transform.h"

#include <memory>
#include <vector>

namespace img {

struct Layer;
struct LayerMask;

struct PerspectivePlane {
    Quad src{}, dst{}; // coins dans le sens horaire depuis le haut gauche, pixels du document
    bool operator==(const PerspectivePlane&) const = default;
    static PerspectivePlane identity(const Quad& q) { return {q, q}; }
};

// Groupes de coins liés (plan, coin) : ceux qui se touchent dans la source
std::vector<std::vector<std::pair<int, int>>> linkedCorners(const std::vector<PerspectivePlane>& planes);
// Les coins liés prennent une seule source et une seule arrivée (leurs moyennes)
void unifyPlanes(std::vector<PerspectivePlane>& planes);
// Boutons du mode Déformation : rend horizontales (ou verticales) les arêtes d'arrivée à moins de 45° de l'être
enum class Straighten : uint8_t { Horizontal, Vertical, Auto };
void straightenPlanes(std::vector<PerspectivePlane>& planes, Straighten how);
bool perspectiveIdentity(const std::vector<PerspectivePlane>& planes);
// Le point du plan p aux coordonnées (u, v), dans la source ou à l'arrivée
std::array<double, 2> planePoint(const PerspectivePlane& p, double u, double v, bool dst);

class PerspectiveMap {
public:
    // Rien si un quadrilatère est dégénéré (ou s'il n'y a pas de plan)
    static std::optional<PerspectiveMap> make(const std::vector<PerspectivePlane>& planes);
    std::pair<double, double> map(double x, double y) const;

private:
    struct Plane {
        Homography src, srcInv, dst;
        Quad quad;
        std::array<int, 4> shared{-1, -1, -1, -1}; // pour chaque arête, le plan voisin qui la partage
    };
    std::vector<Plane> planes_;
};

// Les pixels du calque passés par la déformation ; le masque de fusion lié suit
Layer perspectiveWarpedLayer(const Layer& source, const PerspectiveMap& map, Resample method);
void perspectiveWarpLayerMask(LayerMask& mask, const PerspectiveMap& map, Resample method);

} // namespace img

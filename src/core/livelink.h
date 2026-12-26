// Ce qu'un geste change d'autre que son calque, avant sa fin : les calques à carte de Dispersion liée (displacelink.h), les cartes de
// profondeur (depthlink.h), les calques liés par propriété (propertylink.h) et les masques dynamiques (dynamicmask.h).
#pragma once

#include "document.h"
#include "propertylink.h"

#include <array>
#include <memory>
#include <vector>

namespace img {

// Pendant un geste : ces calques tels que le geste les rend, pour l'affichage seul. Ni le document ni l'historique ne les reçoivent ;
// à la fin du geste, spreadLinks et refreshFollowers font le calcul exact.
struct LinkView {
    Rect area;    // ce que montrent les vues, en pixels du document
    int step = 1; // un pixel calculé sur step, dans les deux sens : 1 à taille réelle, une puissance de deux en réduction
    bool operator==(const LinkView&) const = default;
};
struct LiveLink {
    // Le calque qu'il remplace, tant que c'est encore cet objet, ou ce calque de filtre
    uint64_t uid = 0;
    std::shared_ptr<const SmartObject> smart;
    std::shared_ptr<const FilterLayer> filter;
    int x = 0, y = 0;
    // Ce qu'il montre : une autre image, ou un autre calque de filtre
    Plane image;
    std::shared_ptr<const FilterLayer> made;
    // Le calque de filtre qui succède à from ne change l'image que dans changed
    std::shared_ptr<const FilterLayer> from = {};
    Rect changed = {};
    // Ou les propriétés qu'il reçoit d'un calque lié, et les valeurs de ses masques dynamiques : les parties de given que disent parts
    // (SharedProperty ; Pixels : avec leur place) et masks
    uint16_t parts = 0;
    bool masks = false;
    Layer given = {};
    bool replaces(const Layer& l) const { return l.uid == uid && l.smart == smart && l.filterLayer == filter; }
};
using LiveLinkList = std::vector<LiveLink>;

// Pour les calques liés par propriété : ce que fera l'enregistrement du geste
struct LiveMoment {
    std::vector<Layer> before; // ces calques dans l'état d'historique précédent ; vide : rien à transmettre
    LinkMoment moment = {};
    bool filters = true; // les filtres dynamiques liés sont prêts pour cet autre fil
    // Le geste change les filtres dynamiques ou le masque filtrant de cet objet, que base ne connaît pas encore
    uint64_t refiltered = 0;
    // Les vues ne montrent pas ce que le geste fait de ce calque : il est rendu avec les autres, ses pixels et ses masques seuls
    uint64_t unseen = 0;
};

// D'un calcul à l'autre, garde ce que le geste ne change pas. Un seul appel à la fois, dans n'importe quel fil ; abandonné
// (CancelScope), il laisse de quoi continuer.
class LiveLinks {
public:
    LiveLinks();
    ~LiveLinks();
    // base : une copie du document, dont les calques liés sont remplacés. now : le même, calques dans le même ordre, tel que le geste
    // le rend (transformation appliquée, filtres prêts pour cet autre fil). Rend les calques à remplacer
    LiveLinkList compute(const Document& base, Document now, const LinkView& view, const LiveMoment& moment = {});

private:
    LiveLinkList displaced(const Document& base, Document now, const LinkView& view); // les cartes de Dispersion seules (displacelink.cpp)
    void followDepths(const Document& base, const Document& now, LiveLinkList& out); // les cartes de profondeur
    void giveFilters(const Document& base, Document& now, const std::vector<std::pair<uint64_t, uint64_t>>& pairs, uint64_t refiltered);
    void refreshMasks(Document& now, const LinkView& view);
    struct Kept;
    std::vector<std::unique_ptr<Kept>> kept_;
    LiveLinkList depths_; // les calques à carte de profondeur du calcul précédent
    struct KeptFilters { // les filtres de from rendus sur to
        uint64_t uid;
        std::shared_ptr<const SmartObject> from, to;
        std::array<int, 4> places; // des deux calques : un filtre réglé à une place les suit
        Layer made;
    };
    std::vector<KeptFilters> filters_;
    struct KeptRender; // un objet qui reçoit un masque filtrant pendant qu'on le peint : ses filtres se calculent une fois
    std::vector<std::shared_ptr<KeptRender>> renders_;
    struct KeptMask { // un masque dynamique à jour dans area
        uint64_t uid;
        int rank;
        Rect area;
        int step;
        Plane values;
        std::shared_ptr<const DynamicMask> dynamic;
    };
    std::vector<KeptMask> masks_;
};
// Les réglages (opacité, mode, réglage, style) que les calques liés reçoivent, sans les calques que l'image ferait changer : assez vite
// calculés pour se montrer avec le geste même. compute() ne les rend pas
constexpr uint16_t kShareQuick = ShareOpacity | ShareBlend | ShareSettings | ShareStyle;
LiveLinkList sharedSettings(const Document& doc, const std::vector<Layer>& before);
// Des pixels, des filtres dynamiques ou des masques à transmettre : l'affaire de compute()
bool sharesImages(const Document& doc, const std::vector<Layer>& before);
// Ces calques sont-ils ceux de before, un état d'historique du même document ? Sans lire les pixels
bool restsAt(const Document& doc, const std::vector<Layer>& before);
// Ces rectangles, ceux qui se touchent réunis ; quelques-uns au plus
std::vector<Rect> joinedAreas(std::vector<Rect> areas);
// Où l'image change quand after remplace before dans ce document, sans compter les styles ni les calques de filtre au-dessus
std::vector<Rect> liveLinksArea(const Document& doc, const LiveLinkList& before, const LiveLinkList& after);
// Les calques de doc prennent l'image de links
void showLiveLinks(Document& doc, const LiveLinkList& links);
// La même chose sans copie, le temps de la portée : doc et links doivent rester en place
class LiveLinkScope {
public:
    LiveLinkScope(Document& doc, LiveLinkList& links);
    ~LiveLinkScope();
    LiveLinkScope(const LiveLinkScope&) = delete;
    LiveLinkScope& operator=(const LiveLinkScope&) = delete;

private:
    struct Shown {
        int layer;
        LiveLink* link;
        int x, y;   // la place du calque
        int dx, dy; // son déplacement depuis ce calcul
    };
    Document& doc_;
    std::vector<Shown> shown_;
};

} // namespace img

// Calques à carte de Dispersion liée (displacelink.h), pendant un geste sur le calque qu'ils suivent.
#pragma once

#include "document.h"

#include <memory>
#include <vector>

namespace img {

// Pendant un geste sur un calque que suit une carte : les calques liés tels que le geste les rend, pour l'affichage seul. Ni le
// document ni l'historique ne les reçoivent ; à la fin du geste, refreshDisplaceLinks fait le calcul exact.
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
    bool replaces(const Layer& l) const { return l.uid == uid && l.smart == smart && l.filterLayer == filter; }
};
using LiveLinkList = std::vector<LiveLink>;

// D'un calcul à l'autre, garde ce que le geste ne change pas. Un seul appel à la fois, dans n'importe quel fil ; abandonné
// (CancelScope), il laisse de quoi continuer.
class LiveLinks {
public:
    LiveLinks();
    ~LiveLinks();
    // base : une copie du document, dont les calques liés sont remplacés. now : le même, calques dans le même ordre, tel que le geste
    // le rend (transformation appliquée, filtres prêts pour cet autre fil). Rend les calques à remplacer
    LiveLinkList compute(const Document& base, Document now, const LinkView& view);

private:
    struct Kept;
    std::vector<std::unique_ptr<Kept>> kept_;
};
// Où l'image change quand after remplace before dans ce document, sans compter les styles ni les calques de filtre au-dessus
Rect liveLinksArea(const Document& doc, const LiveLinkList& before, const LiveLinkList& after);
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
        int x, y; // la place du calque
    };
    Document& doc_;
    std::vector<Shown> shown_;
};

} // namespace img

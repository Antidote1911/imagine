#include "livelink.h"

#include "depthlink.h"
#include "displacelink.h"
#include "dynamicmask.h"
#include "filterlayer.h"
#include "layermask.h"
#include "parallel.h"
#include "smartobject.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace img {
namespace {

// Où deux images du même calque diffèrent, à une tuile près
Rect tilesApart(const Plane& a, const Plane& b)
{
    if (a.x != b.x || a.y != b.y) return a.bounds().united(b.bounds());
    if (a.pixels.revision() == b.pixels.revision()) return {};
    Rect area;
    const auto missing = [&](const TileBuffer& from, const TileBuffer& in) {
        for (const auto& [key, tile] : from.tiles())
            if (const int x = tileKeyX(key), y = tileKeyY(key); in.tile(x, y) != tile.get()) area = area.united(Rect{a.x + x * kTile, a.y + y * kTile, kTile, kTile});
    };
    missing(a.pixels, b.pixels);
    missing(b.pixels, a.pixels);
    return area;
}

bool samePlane(const Plane& a, const Plane& b)
{
    return a.x == b.x && a.y == b.y && a.pixels.fillValue() == b.pixels.fillValue() && (a.pixels.revision() == b.pixels.revision() || a.pixels.sameTiles(b.pixels));
}

bool sameMaskSettings(const LayerMask& a, const LayerMask& b)
{
    return a.enabled == b.enabled && a.density == b.density && a.feather == b.feather && a.inverted == b.inverted && a.op == b.op;
}

// Ce que montre now de plus que was, pour le même calque : des propriétés, ou seulement les valeurs de masques dynamiques
void noteChanges(LiveLink& k, const Layer& was, const Layer& now)
{
    if (was.smart != now.smart) k.parts |= ShareFilters;
    else if (!samePlane(was, now)) k.parts |= SharePixels;
    if (was.opacity != now.opacity || was.fillOpacity != now.fillOpacity) k.parts |= ShareOpacity;
    if (was.blend != now.blend) k.parts |= ShareBlend;
    if (was.adjustment != now.adjustment || was.filterLayer != now.filterLayer || was.fill != now.fill || was.fillRendering != now.fillRendering) k.parts |= ShareSettings;
    if (was.style != now.style || was.advanced != now.advanced) k.parts |= ShareStyle;
    bool same = was.mask.has_value() == now.mask.has_value() && (!was.mask || was.mask->count() == now.mask->count()) && was.vmask == now.vmask;
    for (int i = 0; same && was.mask && i < was.mask->count(); ++i) {
        const LayerMask &a = was.mask->at(i), &b = now.mask->at(i);
        same = a.id == b.id && a.linked == b.linked && !a.dynamic == !b.dynamic && sameMaskSettings(a, b);
        if (samePlane(a, b)) continue;
        if (b.dynamic) k.masks = true;
        else same = false;
    }
    if (!same) k.parts |= ShareMasks;
}

// Le calque et le lien échangent ce que montre celui-ci, sauf la place du calque ; deux fois : rien n'a changé
void trade(Layer& l, LiveLink& k)
{
    Layer& g = k.given;
    if (k.made) std::swap(l.filterLayer, k.made);
    else if (!k.parts && !k.masks) std::swap(l.pixels, k.image.pixels);
    if (k.parts & (SharePixels | ShareFilters)) std::swap(l.pixels, g.pixels);
    if (k.parts & ShareFilters) std::swap(l.smart, g.smart);
    if (k.parts & ShareOpacity) {
        std::swap(l.opacity, g.opacity);
        std::swap(l.fillOpacity, g.fillOpacity);
    }
    if (k.parts & ShareBlend) std::swap(l.blend, g.blend);
    if (k.parts & ShareSettings) {
        std::swap(l.adjustment, g.adjustment);
        std::swap(l.filterLayer, g.filterLayer);
        std::swap(l.fill, g.fill);
        std::swap(l.fillRendering, g.fillRendering);
    }
    if (k.parts & ShareStyle) {
        std::swap(l.style, g.style);
        std::swap(l.advanced, g.advanced);
    }
    if (k.parts & ShareMasks) {
        std::swap(l.mask, g.mask);
        std::swap(l.vmask, g.vmask);
    } else if (k.masks && l.mask && g.mask) {
        g.mask->each([&](LayerMask& from) {
            const int at = from.dynamic ? l.mask->indexOf(from.id) : -1;
            if (at >= 0 && l.mask->at(at).dynamic) std::swap(static_cast<Plane&>(l.mask->at(at)), static_cast<Plane&>(from));
        });
    }
}

// Les masques reçus suivent le calque ; un masque dynamique reste à la place où il est calculé
void carryMasks(Layer& l, int dx, int dy)
{
    if (l.mask) l.mask->each([&](LayerMask& m) {
        if (m.linked && !m.dynamic) m.x += dx, m.y += dy;
    });
    if (l.vmask && l.vmask->linked) translateVectorMask(*l.vmask, dx, dy);
}

void show(Layer& l, LiveLink& k, int x, int y)
{
    trade(l, k);
    const int dx = x - k.x, dy = y - k.y;
    if (!k.parts && !k.masks) {
        if (!k.made) l.x = k.image.x + dx, l.y = k.image.y + dy;
        return;
    }
    if (k.parts & (SharePixels | ShareFilters)) l.x = k.given.x + dx, l.y = k.given.y + dy;
    if ((k.parts & ShareMasks) && (dx || dy)) carryMasks(l, dx, dy);
}

// Le calque tel que le montrent ces liens ; maps : cartes des calques de filtre comprises
Layer shownLayer(const Layer& l, const LiveLinkList& links, bool maps = true)
{
    Layer out = l;
    for (const LiveLink& k : links)
        if (k.replaces(l) && (maps || !k.made)) {
            LiveLink one = k;
            show(out, one, l.x, l.y);
        }
    return out;
}

} // namespace

LiveLinkList LiveLinks::compute(const Document& base, Document now, const LinkView& view, const LiveMoment& moment)
{
    LiveLinkList out;
    if (base.layerCount() != now.layerCount() || view.area.empty()) return out;
    const bool masks = hasDynamicMasks(now), maps = hasDisplaceLinks(now);
    const int unseen = moment.unseen ? layerIndex(base, moment.unseen) : -1;
    if (!moment.before.empty() || masks || unseen >= 0) {
        Document moved = now;
        if (unseen >= 0) {
            Layer& l = moved.layer(unseen);
            static_cast<Plane&>(l) = base.layer(unseen);
            l.mask = base.layer(unseen).mask;
        }
        if (!moment.before.empty()) {
            settlePropertyLinks(now);
            LinkMoment m = moment.moment;
            m.laterFilters = true;
            const LinkSpread spread = spreadLinks(now, moment.before, m);
            if (moment.filters) giveFilters(base, now, spread.filters, moment.refiltered);
        }
        LiveLinkList links;
        if (masks) refreshMasks(now, view);
        if (maps) links = displaced(base, now, view);
        for (const LiveLink& k : links)
            for (int i = 0; i < now.layerCount(); ++i)
                if (base.layer(i).uid == k.uid)
                    for (Document* d : {&now, &moved})
                        if (k.made) d->layer(i).filterLayer = k.made;
                        else static_cast<Plane&>(d->layer(i)) = k.image;
        if (masks && !links.empty()) refreshMasks(now, view); // ce que lit un masque a changé ; une chaîne plus longue attend la fin du geste
        bool followed = std::ranges::any_of(links, [&](const LiveLink& k) { return k.uid != moment.unseen; });
        for (int i = 0; i < now.layerCount(); ++i) {
            const Layer &was = base.layer(i), &l = std::as_const(now).layer(i);
            LiveLink k{was.uid, was.smart, was.filterLayer, was.x, was.y, {}, nullptr};
            noteChanges(k, std::as_const(moved).layer(i), l);
            k.parts &= static_cast<uint16_t>(~kShareQuick);
            if (!k.parts && !k.masks) continue;
            k.given = l;
            out.push_back(std::move(k));
            followed = followed || i != unseen;
        }
        LiveLinkList depths;
        followDepths(base, now, depths);
        if (unseen >= 0 && !followed && depths.empty()) return {}; // rien ne suit ce calque : les vues ne changent pas
        out.insert(out.end(), std::make_move_iterator(links.begin()), std::make_move_iterator(links.end()));
        out.insert(out.end(), std::make_move_iterator(depths.begin()), std::make_move_iterator(depths.end()));
        return out;
    }
    followDepths(base, now, out);
    LiveLinkList links = displaced(base, std::move(now), view);
    out.insert(out.end(), std::make_move_iterator(links.begin()), std::make_move_iterator(links.end()));
    return out;
}

void LiveLinks::followDepths(const Document& base, const Document& now, LiveLinkList& out)
{
    LiveLinkList used;
    for (int i = 0; i < now.layerCount(); ++i) {
        const Layer &was = base.layer(i), &l = now.layer(i);
        if (!hasDepthLink(was) || was.filterLayer != l.filterLayer) continue;
        cancellationPoint();
        LiveLink k{was.uid, was.smart, was.filterLayer, was.x, was.y, {}, followedDepth(now, l)};
        if (!k.made) continue;
        const auto before = std::ranges::find_if(depths_, [&](const LiveLink& one) { return one.replaces(was); });
        k.from = before == depths_.end() ? was.filterLayer : before->made;
        k.changed = depthChange(*k.from, *k.made, now.bounds());
        if (before != depths_.end() && k.changed.empty()) k.made = before->made, k.from = before->from, k.changed = before->changed; // la même image
        used.push_back(k);
        out.push_back(std::move(k));
    }
    depths_ = std::move(used);
}

struct LiveLinks::KeptRender {
    uint64_t uid;
    FilterMaskRender render;
};

void LiveLinks::giveFilters(const Document& base, Document& now, const std::vector<std::pair<uint64_t, uint64_t>>& pairs, uint64_t refiltered)
{
    std::vector<KeptFilters> used;
    for (const auto& pair : pairs) {
        cancellationPoint();
        const int from = layerIndex(now, pair.first), to = layerIndex(now, pair.second);
        if (from < 0 || to < 0) continue;
        std::optional<LayerMask> mask = pair.first == refiltered ? dueFilterMask(now, from, to) : std::nullopt;
        if (mask && hasMockup(now.layer(to))) mask.reset();
        if (mask) { // le masque filtrant se peint : l'autre objet n'a que lui à redoser
            Layer& l = now.layer(to);
            changeSmartFilters(l, now.bounds(), [](SmartObject&) {}); // déplacé depuis son dernier rendu, il repart de sa place
            auto at = std::ranges::find_if(renders_, [&](const auto& k) { return k->uid == pair.second; });
            if (at != renders_.end() && !(*at)->render.fits(l, now.bounds())) renders_.erase(at), at = renders_.end();
            if (at == renders_.end()) {
                auto fresh = std::make_shared<KeptRender>(pair.second, FilterMaskRender(l, now.bounds()));
                fresh->render.prepare();
                at = renders_.insert(renders_.end(), std::move(fresh));
            }
            l = (*at)->render.render(std::move(l), std::move(*mask));
            continue;
        }
        if (pair.first == refiltered || pair.second == refiltered) { // d'autres filtres à chaque calcul
            shareFilters(now, pair);
            continue;
        }
        const std::shared_ptr<const SmartObject> source = base.layer(from).smart, target = base.layer(to).smart;
        const std::array places{base.layer(from).x, base.layer(from).y, base.layer(to).x, base.layer(to).y};
        const auto at = std::ranges::find_if(filters_, [&](const KeptFilters& k) { return k.uid == pair.second && k.from == source && k.to == target && k.places == places; });
        if (at != filters_.end()) {
            now.layer(to).smart = at->made.smart;
            static_cast<Plane&>(now.layer(to)) = at->made;
            used.push_back(*at);
        } else if (shareFilters(now, pair)) used.push_back({pair.second, source, target, places, now.layer(to)});
    }
    filters_ = std::move(used);
}

void LiveLinks::refreshMasks(Document& now, const LinkView& view)
{
    float feather = 0;
    for (const Layer& l : std::as_const(now).layers())
        if (l.mask)
            for (int k = 0; k < l.mask->count(); ++k) feather = std::max(feather, l.mask->at(k).feather);
    const int reach = feather > 0 ? 3 * (static_cast<int>(std::ceil(featherSigma(feather))) + 1) : 0;
    const auto down = [](int v) { return (v >= 0 ? v / kTile : -((kTile - 1 - v) / kTile)) * kTile; };
    const int x = down(view.area.x - reach), y = down(view.area.y - reach);
    const Rect area = Rect{x, y, down(view.area.right() + reach + kTile - 1) - x, down(view.area.bottom() + reach + kTile - 1) - y}.intersected(now.bounds());
    const auto each = [&](const auto& fn) {
        for (int i = 0; i < now.layerCount(); ++i)
            if (hasDynamicMask(std::as_const(now).layer(i)))
                for (int k = 0; k < std::as_const(now).layer(i).mask->count(); ++k)
                    if (std::as_const(now).layer(i).mask->at(k).dynamic) fn(i, k);
    };
    // Repris du calcul d'avant : seul ce qui a changé depuis est à refaire
    each([&](int i, int k) {
        LayerMask& m = now.layer(i).mask->at(k);
        const auto at = std::ranges::find_if(masks_, [&](const KeptMask& one) {
            return one.uid == now.layer(i).uid && one.rank == k && one.area == area && one.step == view.step && one.dynamic->sameSettings(*m.dynamic);
        });
        if (at == masks_.end()) return;
        static_cast<Plane&>(m) = at->values;
        m.dynamic = at->dynamic;
    });
    refreshDynamicMasks(now, area, view.step);
    masks_.clear();
    each([&](int i, int k) {
        const LayerMask& m = std::as_const(now).layer(i).mask->at(k);
        masks_.push_back({now.layer(i).uid, k, area, view.step, m, m.dynamic});
    });
}

namespace {
// Les calques liés de doc et ce qu'ils étaient dans before
template <class F> bool anyShared(const Document& doc, const std::vector<Layer>& before, const F& differs)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        if (!l.shared) continue;
        const auto was = std::ranges::find(before, l.uid, &Layer::uid);
        if (was != before.end() && differs(*was, l)) return true;
    }
    return false;
}
} // namespace

LiveLinkList sharedSettings(const Document& doc, const std::vector<Layer>& before)
{
    LiveLinkList out;
    const auto differs = [](const Layer& a, const Layer& b) {
        return a.opacity != b.opacity || a.fillOpacity != b.fillOpacity || a.blend != b.blend || a.adjustment != b.adjustment || a.filterLayer != b.filterLayer ||
               a.fill != b.fill || a.fillRendering != b.fillRendering || a.style != b.style || a.advanced != b.advanced;
    };
    if (!anyShared(doc, before, differs)) return out;
    Document now = doc;
    settlePropertyLinks(now);
    LinkMoment moment;
    moment.laterFilters = true;
    spreadLinks(now, before, moment);
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        LiveLink k{l.uid, l.smart, l.filterLayer, l.x, l.y, {}, nullptr};
        noteChanges(k, l, std::as_const(now).layer(i));
        k.parts &= kShareQuick;
        k.masks = false;
        if (!k.parts) continue;
        k.given = std::as_const(now).layer(i);
        out.push_back(std::move(k));
    }
    return out;
}

bool sharesImages(const Document& doc, const std::vector<Layer>& before)
{
    return anyShared(doc, before, [](const Layer& a, const Layer& b) {
        if ((b.shared.parts & SharePixels) && a.pixels.revision() != b.pixels.revision() && !a.pixels.sameTiles(b.pixels)) return true;
        if ((b.shared.parts & (ShareFilters | ShareFilterMask)) && a.smart != b.smart) return true;
        if (!(b.shared.parts & ShareMasks)) return false;
        LiveLink k;
        Layer at = a; // un déplacement emporte les masques liés
        carryMasks(at, b.x - a.x, b.y - a.y);
        at.x = b.x;
        at.y = b.y;
        noteChanges(k, at, b);
        return (k.parts & ShareMasks) != 0;
    });
}

bool restsAt(const Document& doc, const std::vector<Layer>& before)
{
    if (doc.layerCount() != static_cast<int>(before.size())) return false;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer &a = doc.layer(i), &b = before[static_cast<size_t>(i)];
        if (a.uid != b.uid || a.smart != b.smart || !samePlane(a, b) || !sameSeenSettings(a, b) || a.mask.has_value() != b.mask.has_value()) return false;
        if (!a.mask) continue;
        if (a.mask->count() != b.mask->count()) return false;
        for (int k = 0; k < a.mask->count(); ++k)
            if (!sameMaskSettings(a.mask->at(k), b.mask->at(k)) || a.mask->at(k).dynamic != b.mask->at(k).dynamic || !samePlane(a.mask->at(k), b.mask->at(k))) return false;
    }
    return true;
}

std::vector<Rect> joinedAreas(std::vector<Rect> areas)
{
    std::vector<Rect> out;
    for (Rect r : areas) {
        if (r.empty()) continue;
        for (size_t k = 0; k < out.size();)
            if (r.intersected(out[k]).empty()) ++k;
            else {
                r = r.united(out[k]);
                out.erase(out.begin() + static_cast<std::ptrdiff_t>(k));
                k = 0;
            }
        out.push_back(r);
    }
    constexpr size_t kMost = 32;
    if (out.size() <= kMost) return out;
    Rect all;
    for (const Rect& r : out) all = all.united(r);
    return {all};
}

std::vector<Rect> liveLinksArea(const Document& doc, const LiveLinkList& before, const LiveLinkList& after)
{
    std::vector<Rect> areas;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        const auto replaced = [&l](const LiveLinkList& list) { return std::ranges::any_of(list, [&](const LiveLink& k) { return k.replaces(l); }); };
        if ((!replaced(before) && !replaced(after)) || !doc.shown(i)) continue;
        if (l.filterLayer) {
            const auto made = [&l](const LiveLinkList& list) {
                const auto at = std::ranges::find_if(list, [&](const LiveLink& k) { return k.made && k.replaces(l); });
                return at == list.end() ? nullptr : &*at;
            };
            const LiveLink *a = made(before), *b = made(after);
            if ((a ? a->made : l.filterLayer) != (b ? b->made : l.filterLayer)) areas.push_back(b && b->from == (a ? a->made : l.filterLayer) ? b->changed : doc.bounds());
        }
        const Layer p = shownLayer(l, before, false), q = shownLayer(l, after, false);
        bool all = !sameSeenSettings(p, q) || p.mask.has_value() != q.mask.has_value() || (p.mask && p.mask->count() != q.mask->count());
        areas.push_back(tilesApart(p, q));
        for (int k = 0; !all && p.mask && k < p.mask->count(); ++k) {
            const LayerMask &a = p.mask->at(k), &b = q.mask->at(k);
            const Rect r = tilesApart(a, b);
            all = !sameMaskSettings(a, b) || a.pixels.fillValue() != b.pixels.fillValue() || (!r.empty() && (a.feather > 0 || l.fill)); // comme refreshDynamicMasks
            areas.push_back(r);
        }
        if (all) return {doc.bounds()};
    }
    return joinedAreas(std::move(areas));
}

void showLiveLinks(Document& doc, const LiveLinkList& links)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (const Layer& l = std::as_const(doc).layer(i); std::ranges::any_of(links, [&](const LiveLink& k) { return k.replaces(l); }))
            doc.layer(i) = shownLayer(l, links);
}

LiveLinkScope::LiveLinkScope(Document& doc, LiveLinkList& links) : doc_(doc)
{
    if (links.empty()) return;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = std::as_const(doc).layer(i);
        for (LiveLink& k : links)
            if (k.replaces(l)) shown_.push_back({i, &k, l.x, l.y, l.x - k.x, l.y - k.y});
    }
    for (const Shown& s : shown_) show(doc_.layer(s.layer), *s.link, s.x, s.y);
}

LiveLinkScope::~LiveLinkScope()
{
    for (auto s = shown_.rbegin(); s != shown_.rend(); ++s) {
        Layer& l = doc_.layer(s->layer);
        if ((s->link->parts & ShareMasks) && (s->dx || s->dy)) carryMasks(l, -s->dx, -s->dy);
        trade(l, *s->link);
        l.x = s->x;
        l.y = s->y;
    }
}

} // namespace img

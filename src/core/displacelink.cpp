#include "displacelink.h"

#include "dynamicmask.h"
#include "effects.h"
#include "filterlayer.h"
#include "history.h"
#include "livelink.h"
#include "mockup.h"
#include "nativepixels.h"
#include "parallel.h"
#include "smartobject.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <tuple>
#include <utility>

namespace img {

namespace {

// Appelle fn avec chaque Dispersion du calque qui porte un lien
template <class F> void eachLink(const Layer& l, const F& fn)
{
    if (l.smart)
        for (const SmartFilter& f : l.smart->filters)
            if (f.displacement && f.displacement->link) fn(*f.displacement);
    if (l.filterLayer && l.filterLayer->displacement && l.filterLayer->displacement->link) fn(*l.filterLayer->displacement);
}

// Change les Dispersions liées du calque ; edit rend faux s'il n'a rien changé
template <class F> bool editLinks(Layer& l, const F& edit)
{
    bool changed = false;
    if (l.smart && hasDisplaceLink(l)) {
        SmartObject sm = *l.smart;
        for (SmartFilter& f : sm.filters)
            if (f.displacement && f.displacement->link && edit(*f.displacement)) changed = true;
        if (changed) l.smart = std::make_shared<const SmartObject>(std::move(sm));
    }
    if (l.filterLayer && l.filterLayer->displacement && l.filterLayer->displacement->link) {
        Displacement d = *l.filterLayer->displacement;
        if (edit(d)) {
            FilterLayer f = *l.filterLayer;
            f.displacement = std::make_shared<const Displacement>(std::move(d));
            l.filterLayer = std::make_shared<const FilterLayer>(std::move(f));
            changed = true;
        }
    }
    return changed;
}

struct Span { // les calques first à end − 1
    int first = 0, end = 0;
    bool contains(int i) const { return i >= first && i < end; }
};

std::optional<Span> spanOf(const Document& doc, int target, DisplaceLink::Source source, uint64_t layer)
{
    if (source == DisplaceLink::Source::Below) return Span{0, target};
    if (source != DisplaceLink::Source::Layer) return std::nullopt;
    const int i = layerIndex(doc, layer);
    if (i < 0) return std::nullopt;
    return Span{doc.subtreeStart(i), i + 1};
}

// Ce que lit le calque i par ses liens et ses maquettes
std::vector<Span> reads(const Document& doc, int i)
{
    std::vector<Span> out;
    const Layer& l = doc.layer(i);
    eachLink(l, [&](const Displacement& d) {
        if (const auto s = spanOf(doc, i, d.link->source, d.link->layer)) out.push_back(*s);
    });
    if (l.smart)
        for (const SmartFilter& f : l.smart->filters)
            if (f.mockup)
                for (const uint64_t uid : {f.mockup->base, f.mockup->depthLayer})
                    if (const auto s = uid ? spanOf(doc, i, DisplaceLink::Source::Layer, uid) : std::nullopt) out.push_back(*s);
    // Un masque dynamique : ce qui se trouve dessous, ou le contenu du groupe
    if (hasDynamicMask(l))
        for (int k = 0; k < l.mask->count(); ++k)
            if (const auto& d = l.mask->at(k).dynamic) out.push_back(d->source == DynamicMask::Source::Own && showsOwnImage(l) ? Span{doc.subtreeStart(i), i} : Span{0, doc.subtreeStart(i)});
    return out;
}

bool readsOthers(const Layer& l) { return hasDisplaceLink(l) || hasMockup(l) || hasDynamicMask(l); }

// Ce qui se trouve dans span dépend-il du calque target ?
bool dependsOn(const Document& doc, Span span, int target)
{
    std::vector<char> seen(static_cast<size_t>(doc.layerCount()), 0);
    std::vector<Span> todo{span};
    while (!todo.empty()) {
        const Span s = todo.back();
        todo.pop_back();
        if (s.contains(target)) return true;
        for (int i = s.first; i < s.end; ++i) {
            if (std::exchange(seen[static_cast<size_t>(i)], 1) || !readsOthers(doc.layer(i))) continue;
            for (const Span& r : reads(doc, i)) todo.push_back(r);
        }
    }
    return false;
}

// Ce que la fusion lit d'un calque, pas son identité
bool sameLook(const Layer& a, const Layer& b)
{
    const auto samePlane = [](const Plane& p, const Plane& q) { return p.pixels.revision() == q.pixels.revision() && p.x == q.x && p.y == q.y; };
    const auto sameOne = [&](const LayerMask& p, const LayerMask& q) {
        return samePlane(p, q) && p.enabled == q.enabled && p.density == q.density && p.feather == q.feather && p.inverted == q.inverted && p.op == q.op;
    };
    const auto sameMask = [&](const std::optional<LayerMask>& p, const std::optional<LayerMask>& q) {
        if (!p || !q) return !p && !q;
        return sameOne(*p, *q) && std::ranges::equal(p->more, q->more, sameOne);
    };
    return samePlane(a, b) && sameMask(a.mask, b.mask) && sameSeenSettings(a, b);
}

bool sameSeen(const Document& a, const Document& b)
{
    if (a.width() != b.width() || a.height() != b.height() || a.layerCount() != b.layerCount()) return false;
    if (a.light.angle != b.light.angle || a.light.altitude != b.light.altitude || !(a.color == b.color)) return false;
    for (int i = 0; i < a.layerCount(); ++i)
        if (!sameLook(a.layer(i), b.layer(i))) return false;
    return true;
}

// Un document avec les seuls calques de la carte
std::shared_ptr<const Document> seenBy(const Document& doc, int target, DisplaceLink::Source source, const Span& span)
{
    std::vector<Layer> layers;
    const auto add = [&](const Layer& from) -> Layer& {
        Layer l = from;
        l.uid = newLayerUid(); // les calculs gardés par calque ne sont pas ceux du document
        l.name.clear();
        l.selected = false;
        l.color = 0;
        l.link = 0;
        l.shared = {};
        l.video.reset();
        l.psd.reset();
        if (l.smart) { // ses pixels suffisent : ni contenu, ni cartes de ses propres filtres
            static const auto rendered = std::make_shared<const SmartObject>();
            l.smart = rendered;
        }
        if (l.mask) l.mask->each([](LayerMask& m) { m.dynamic.reset(); }); // leurs valeurs suffisent
        layers.push_back(std::move(l));
        return layers.back();
    };
    if (source == DisplaceLink::Source::Layer) {
        const int base = doc.depth(span.end - 1);
        for (int i = span.first; i < span.end; ++i) add(doc.layer(i)).depth -= base;
        layers.back().visible = true;
        layers.back().clipped = false;
    } else {
        for (int i = span.first; i < span.end; ++i) add(doc.layer(i));
        // Les groupes du calque, ouverts autour de ce qu'ils ont dessous ; seul un plan de travail garde son rectangle et son fond
        for (int g = target < doc.layerCount() ? doc.parentOf(target) : -1; g >= 0; g = doc.parentOf(g)) {
            Layer l;
            l.group = true;
            l.blend = BlendMode::PassThrough;
            l.depth = doc.depth(g);
            l.artboard = doc.layer(g).artboard;
            add(l);
        }
    }
    auto seen = std::make_shared<Document>(doc.width(), doc.height());
    seen->color = doc.color;
    seen->light = doc.light;
    if (!layers.empty()) {
        const int last = static_cast<int>(layers.size()) - 1;
        seen->restore(std::move(layers), last);
    }
    return seen;
}

bool fits(const Document& doc) { return DisplaceMap::fits(doc.width(), doc.height(), DisplaceMap::maxReadPixels); }

// La carte de ce lien, et la place du calque, sont-elles encore celles du document ?
bool upToDate(const Document& doc, const DisplaceLink& link, const Rect& frame, const Document& now)
{
    return !link.pending && link.frame == frame && link.seen && sameSeen(*link.seen, now);
}

// La place de la carte dans le repère du lien : celui du document pour un objet, celui du calque pour un calque de filtre
Rect frameFor(const Document& doc, const Layer& l) { return l.filterLayer ? doc.bounds().translated(-l.x, -l.y) : doc.bounds(); }

// Le calque i doit-il être refait ? (sans regarder ceux dont il dépend)
bool stale(const Document& doc, int i)
{
    const Layer& l = doc.layer(i);
    if (!hasDisplaceLink(l)) return false;
    const auto old = [&](const Displacement& d) {
        const auto span = spanOf(doc, i, d.link->source, d.link->layer);
        if (!span || dependsOn(doc, *span, i)) return false;
        return !upToDate(doc, *d.link, frameFor(doc, l), *seenBy(doc, i, d.link->source, *span));
    };
    if (l.filterLayer) return old(*l.filterLayer->displacement);
    if (!l.smart->filtersEnabled) return false;
    return std::ranges::any_of(l.smart->filters, [&](const SmartFilter& f) {
        if (!f.visible || !f.displacement || !f.displacement->link) return false;
        const auto span = spanOf(doc, i, f.displacement->link->source, f.displacement->link->layer);
        // Déplacé : la carte reste en place, l'objet passe dessus
        if (span && (l.x != l.smart->originX || l.y != l.smart->originY) && !dependsOn(doc, *span, i)) return true;
        return old(*f.displacement);
    });
}

// Les calques à lien, chacun après ceux qu'il lit
std::vector<int> inOrder(const Document& doc)
{
    std::vector<int> out;
    std::vector<char> seen(static_cast<size_t>(doc.layerCount()), 0);
    struct Visit {
        int layer;
        bool done;
    };
    for (int first = 0; first < doc.layerCount(); ++first) {
        std::vector<Visit> todo{{first, false}};
        while (!todo.empty()) {
            const Visit v = todo.back();
            todo.pop_back();
            if (v.done) {
                if (hasDisplaceLink(doc.layer(v.layer))) out.push_back(v.layer);
                continue;
            }
            if (std::exchange(seen[static_cast<size_t>(v.layer)], 1) || !readsOthers(doc.layer(v.layer))) continue;
            todo.push_back({v.layer, true});
            for (const Span& s : reads(doc, v.layer))
                for (int i = s.first; i < s.end; ++i)
                    if (!seen[static_cast<size_t>(i)] && readsOthers(doc.layer(i))) todo.push_back({i, false});
        }
    }
    return out;
}

// Refait les cartes du calque i ; rend la zone redessinée
Rect refresh(Document& doc, int i)
{
    Layer& l = doc.layer(i);
    const Rect frame = frameFor(doc, l);
    const auto renew = [&](Displacement& d) {
        const auto span = spanOf(doc, i, d.link->source, d.link->layer);
        if (!span || dependsOn(doc, *span, i)) return false;
        auto now = seenBy(doc, i, d.link->source, *span);
        if (upToDate(doc, *d.link, frame, *now)) return false;
        d.link->seen = std::move(now);
        d.link->frame = frame;
        d.link->pending = false;
        d.map.reset();
        return true;
    };
    if (l.filterLayer) return editLinks(l, renew) ? doc.bounds() : Rect{};
    const Rect before = l.bounds();
    editSmartFilters(l, doc.bounds(), [&](SmartObject& sm) {
        for (SmartFilter& f : sm.filters)
            if (f.visible && f.displacement && f.displacement->link) renew(*f.displacement);
    });
    return before.united(l.bounds());
}

} // namespace

bool sameSeenSettings(const Layer& a, const Layer& b)
{
    const auto settings = [](const Layer& l) {
        return std::tie(l.visible, l.opacity, l.fillOpacity, l.blend, l.clipped, l.vmask, l.shape, l.alignEdges, l.stroke, l.text, l.group, l.frame, l.artboard,
                        l.depth, l.background, l.adjustment, l.filterLayer, l.fill, l.fillRendering, l.style, l.advanced);
    };
    return settings(a) == settings(b);
}

bool layersDependOn(const Document& doc, int first, int end, int target) { return dependsOn(doc, {first, end}, target); }

std::shared_ptr<const DisplaceMap> displaceMapOf(const Document& doc)
{
    const int w = doc.width(), h = doc.height();
    if (!DisplaceMap::fits(w, h, DisplaceMap::maxReadPixels)) return nullptr;
    auto map = std::make_shared<DisplaceMap>();
    map->w = w;
    map->h = h;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    const SampleType sample = doc.color.format.sample;
    for (size_t c = 0; c < 2; ++c) {
        if (sample == SampleType::U8) map->planes[c].resize(n);
        else if (sample == SampleType::U16) map->words[c].resize(n);
        else map->floats[c].resize(n);
    }
    // Par grandes bandes de tuiles : l'image entière en flottants prendrait seize octets par pixel
    const int rows = std::max(1, (1 << 22) / w / kTile) * kTile;
    FloatImage strip(static_cast<size_t>(w) * static_cast<size_t>(std::min(rows, h)) * 4);
    for (int y = 0; y < h; y += rows) {
        const int count = std::min(rows, h - y);
        doc.compositeNative({0, y, w, count}, strip.data());
        parallelFor(static_cast<size_t>(count), [&](size_t row) {
            const float* p = strip.data() + row * static_cast<size_t>(w) * 4;
            for (size_t i = (static_cast<size_t>(y) + row) * static_cast<size_t>(w), end = i + static_cast<size_t>(w); i < end; ++i, p += 4)
                for (size_t c = 0; c < 2; ++c) {
                    if (sample == SampleType::U8) map->planes[c][i] = mapLevel8(p[c], p[3]);
                    else if (sample == SampleType::U16) map->words[c][i] = mapLevel16(p[c], p[3]);
                    else map->floats[c][i] = mapValue(p[c], p[3]);
                }
        });
    }
    return map;
}

std::shared_ptr<const DisplaceMap> displacementMap(const Displacement& d)
{
    if (d.map || !d.link || !d.link->seen) return d.map;
    // Un rendu, l'aperçu et l'enregistrement la demandent tour à tour : les deux dernières restent
    struct Entry {
        std::weak_ptr<const Document> seen;
        std::mutex computing;
        std::shared_ptr<const DisplaceMap> map;
    };
    static std::mutex mutex;
    static std::vector<std::shared_ptr<Entry>> kept; // la plus récente à la fin
    std::shared_ptr<Entry> entry;
    {
        const std::lock_guard lock(mutex);
        std::erase_if(kept, [](const auto& e) { return e->seen.expired(); });
        const auto at = std::ranges::find_if(kept, [&](const auto& e) { return e->seen.lock() == d.link->seen; });
        if (at != kept.end()) {
            entry = *at;
            kept.erase(at);
        } else {
            entry = std::make_shared<Entry>();
            entry->seen = d.link->seen;
            if (kept.size() > 1) kept.erase(kept.begin());
        }
        kept.push_back(entry);
    }
    const std::lock_guard lock(entry->computing);
    if (!entry->map) entry->map = displaceMapOf(*d.link->seen);
    return entry->map;
}

bool canMapDisplacement(const Layer& l) { return !l.adjustment && !l.filterLayer; }

int layerIndex(const Document& doc, uint64_t uid)
{
    if (!uid) return -1;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).uid == uid) return i;
    return -1;
}

std::optional<DisplaceLink> displaceLink(const Document& doc, int target, DisplaceLink::Source source, uint64_t layer)
{
    const auto span = target >= 0 ? spanOf(doc, target, source, layer) : std::nullopt;
    if (!span || !fits(doc)) return std::nullopt;
    DisplaceLink link;
    link.source = source;
    link.layer = source == DisplaceLink::Source::Layer ? layer : target < doc.layerCount() ? doc.layer(target).uid : 0;
    link.frame = target < doc.layerCount() ? frameFor(doc, doc.layer(target)) : doc.bounds();
    link.seen = seenBy(doc, target, source, *span);
    return link;
}

std::string displaceRefusal(const Document& doc, int target, DisplaceLink::Source source, uint64_t layer)
{
    if (!fits(doc)) return translate("core", "Le document dépasse la limite de 67 108 864 pixels d'une carte prise dans ses calques.");
    const auto span = spanOf(doc, target, source, layer);
    if (!span) return translate("core", "Le calque choisi comme carte n'est plus dans le document.");
    if (target < 0 || target >= doc.layerCount()) return {};
    const std::string name = doc.layer(target).name;
    if (span->contains(target)) {
        if (doc.layer(target).uid == layer) return translate("core", "Un calque ne peut pas suivre sa propre image comme carte de déplacement.");
        return arg(translate("core", "Ce groupe contient « %1 » : il ne peut pas être sa carte de déplacement."), name);
    }
    if (dependsOn(doc, *span, target)) return arg(translate("core", "Cette carte dépend déjà de « %1 » : il dépendrait de lui-même."), name);
    return {};
}

bool hasDisplaceLink(const Layer& l)
{
    bool found = false;
    eachLink(l, [&](const Displacement&) { found = true; });
    return found;
}

bool hasDisplaceLinks(const Document& doc)
{
    return std::ranges::any_of(doc.layers(), [](const Layer& l) { return hasDisplaceLink(l); });
}

std::vector<int> staleDisplaceLinks(const Document& doc)
{
    std::vector<int> out;
    if (!hasDisplaceLinks(doc) || !fits(doc)) return out;
    for (const int i : inOrder(doc))
        if (stale(doc, i)) out.push_back(i);
    return out;
}

Rect refreshDisplaceLinks(Document& doc)
{
    Rect dirty;
    if (!hasDisplaceLinks(doc) || !fits(doc)) return dirty;
    // Une carte peut montrer une maquette, dont le fond a lui-même une carte
    const std::vector<int> order = inOrder(doc);
    for (int pass = 0; pass < 16; ++pass) {
        for (const int i : order)
            if (stale(doc, i)) dirty = dirty.united(refresh(doc, i));
        const Rect again = refreshMockups(doc);
        if (again.empty()) break;
        dirty = dirty.united(again);
    }
    return dirty;
}

Rect takeRefreshed(std::vector<Layer>& layers, const Document& before, const Document& made)
{
    Rect dirty;
    for (int i = 0; i < std::min(before.layerCount(), made.layerCount()); ++i) {
        const Layer &was = before.layer(i), &now = made.layer(i);
        if (was.smart == now.smart && was.filterLayer == now.filterLayer) continue;
        for (Layer& l : layers) {
            if (l.uid != was.uid || l.smart != was.smart || l.filterLayer != was.filterLayer || l.x != was.x || l.y != was.y) continue;
            dirty = dirty.united(l.filterLayer ? made.bounds() : l.bounds().united(now.bounds()));
            l.smart = now.smart;
            l.filterLayer = now.filterLayer;
            l.pixels = now.pixels;
            l.x = now.x;
            l.y = now.y;
        }
    }
    return dirty;
}

void adoptDisplaceLinks(Document& doc)
{
    if (!fits(doc)) return;
    for (int i = 0; i < doc.layerCount(); ++i)
        editLinks(doc.layer(i), [&](Displacement& d) {
            if (d.link->seen || d.link->pending) return false;
            const auto span = spanOf(doc, i, d.link->source, d.link->layer);
            if (!span || dependsOn(doc, *span, i)) return false;
            d.link->seen = seenBy(doc, i, d.link->source, *span);
            return true;
        });
}

void remapDisplaceLinks(std::vector<Layer>& layers, const std::unordered_map<uint64_t, uint64_t>& ids)
{
    for (Layer& l : layers)
        editLinks(l, [&](Displacement& d) {
            const auto it = ids.find(d.link->layer);
            if (it == ids.end()) return false;
            d.link->layer = it->second;
            return true;
        });
}

bool resolveDisplaceRanks(std::vector<Layer>& layers)
{
    bool ok = true;
    for (Layer& l : layers)
        editLinks(l, [&](Displacement& d) {
            DisplaceLink& link = *d.link;
            if (link.source == DisplaceLink::Source::Layer && link.layer > layers.size()) ok = false;
            else link.layer = link.source == DisplaceLink::Source::Layer ? layers[link.layer - 1].uid : link.source == DisplaceLink::Source::Below ? l.uid : 0;
            return ok;
        });
    return ok;
}

void freezeBelowLinks(std::vector<Layer>& layers)
{
    for (Layer& l : layers)
        editLinks(l, [](Displacement& d) {
            if (d.link->source != DisplaceLink::Source::Below) return false;
            d.link->source = DisplaceLink::Source::Frozen;
            d.link->layer = 0;
            return true;
        });
}

void scaleDisplaceLinks(Document& doc, double sx, double sy)
{
    const auto edge = [](int v, double s) { return static_cast<int>(std::lround(v * s)); };
    for (int i = 0; i < doc.layerCount(); ++i)
        editLinks(doc.layer(i), [&](Displacement& d) {
            const Rect r = d.link->frame;
            const int x = edge(r.x, sx), y = edge(r.y, sy);
            d.link->frame = {x, y, std::max(1, edge(r.right(), sx) - x), std::max(1, edge(r.bottom(), sy) - y)};
            return true;
        });
}

std::vector<int> embedDisplaceMaps(Document& doc)
{
    std::vector<int> changed;
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.smart || !hasDisplaceLink(l)) continue;
        Rect area = l.smart->filterCanvas.empty() ? doc.bounds() : l.smart->filterCanvas;
        if (const auto plain = withoutSmartFilters(l)) area = area.united(contentBounds(*plain));
        const int dx = l.x - l.smart->originX, dy = l.y - l.smart->originY;
        editLinks(l, [&](Displacement& d) {
            const auto source = displacementMap(d);
            if (source && source->valid()) {
                const Rect frame = d.link->frame.translated(dx, dy);
                // Au-delà de ce que relit un PSD, une carte plus petite, étirée de même
                const double k = std::min(1.0, std::sqrt(static_cast<double>(DisplaceMap::maxPixels) / (static_cast<double>(area.w) * area.h)));
                auto map = std::make_shared<DisplaceMap>();
                map->w = std::max(1, static_cast<int>(area.w * k));
                map->h = std::max(1, static_cast<int>(area.h * k));
                for (auto& plane : map->planes) plane.resize(static_cast<size_t>(map->w) * static_cast<size_t>(map->h));
                parallelFor(static_cast<size_t>(map->h), [&](size_t row) {
                    const auto place = [](double at, int from, int size, int count) {
                        return std::clamp(static_cast<int>(std::floor((at - from) * count / size)), 0, count - 1);
                    };
                    const int y = place(area.y + (static_cast<double>(row) + 0.5) * area.h / map->h, frame.y, frame.h, source->h);
                    for (int x = 0; x < map->w; ++x) {
                        const int sx = place(area.x + (x + 0.5) * area.w / map->w, frame.x, frame.w, source->w);
                        const size_t from = static_cast<size_t>(y) * static_cast<size_t>(source->w) + static_cast<size_t>(sx);
                        for (int c = 0; c < 2; ++c)
                            map->planes[static_cast<size_t>(c)][row * static_cast<size_t>(map->w) + static_cast<size_t>(x)] =
                                static_cast<uint8_t>(std::clamp(std::lround(source->shift(from, c) + 128), 0L, 255L));
                    }
                });
                d.map = std::move(map);
            } else {
                d.map = nullptr;
            }
            d.stretch = true;
            d.link.reset();
            return true;
        });
        changed.push_back(i);
    }
    return changed;
}

namespace {

int floorTo(int v, int step) { return (v >= 0 ? v / step : -((step - 1 - v) / step)) * step; }
// r agrandi jusqu'à la grille de pas step posée en (x, y)
Rect snapped(const Rect& r, int step, int x = 0, int y = 0)
{
    if (r.empty()) return {};
    const int x0 = floorTo(r.x - x, step) + x, y0 = floorTo(r.y - y, step) + y;
    return {x0, y0, floorTo(r.right() - x + step - 1, step) + x - x0, floorTo(r.bottom() - y + step - 1, step) + y - y0};
}
Rect grown(const Rect& r, int dx, int dy) { return {r.x - dx, r.y - dy, r.w + 2 * dx, r.h + 2 * dy}; }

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

// Une carte réduite, posée sur region (un multiple de step)
struct ReducedMap {
    Rect region;
    std::shared_ptr<DisplaceMap> map; // flottants
};

// Les cases de la partie part de la carte, d'après l'image de seen : la moyenne de ce que demandent leurs pixels
void fillMap(ReducedMap& to, const Document& seen, const Rect& part, int step)
{
    const Rect in = part.intersected(seen.bounds());
    if (in.empty()) return;
    const SampleType sample = seen.color.format.sample;
    const auto level = [sample](const float* p, int c) {
        if (sample == SampleType::U8) return static_cast<float>(mapLevel8(p[c], p[3])) - 128;
        if (sample == SampleType::U16) return (static_cast<float>(mapLevel16(p[c], p[3])) - 32768) / 256;
        return (mapValue(p[c], p[3]) - 0.5f) * 256;
    };
    DisplaceMap& map = *to.map;
    // Une rangée de cases ; shift(x, y, c) : ce que demande un pixel du document
    const auto cells = [&](const Rect& r, int row, const auto& shift) {
        const int y0 = std::max(r.y, to.region.y + row * step), y1 = std::min(r.bottom(), to.region.y + (row + 1) * step);
        for (int x = floorTo(r.x - to.region.x, step) + to.region.x; x < r.right(); x += step) {
            const int x0 = std::max(r.x, x), x1 = std::min(r.right(), x + step);
            float sum[2] = {};
            for (int y = y0; y < y1; ++y)
                for (int at = x0; at < x1; ++at)
                    for (int c = 0; c < 2; ++c) sum[c] += shift(at, y, c);
            const size_t i = static_cast<size_t>(row) * static_cast<size_t>(map.w) + static_cast<size_t>((x - to.region.x) / step);
            for (size_t c = 0; c < 2; ++c) map.floats[c][i] = 0.5f + sum[c] / static_cast<float>((x1 - x0) * (y1 - y0)) / 256;
        }
    };
    const auto rowOf = [&](int y) { return (y - to.region.y) / step; };
    if (step > 1 && seen.color.format.plainRgb8() && seen.filterMargin() < 0) { // l'image de 8 bits suffit à une réduction, et se compose bien plus vite
        std::vector<Rect> tiles;
        for (int y = floorTo(in.y, kTile); y < in.bottom(); y += kTile)
            for (int x = floorTo(in.x, kTile); x < in.right(); x += kTile) tiles.push_back(in.intersected({x, y, kTile, kTile}));
        parallelFor(tiles.size(), [&](size_t k) {
            const Rect& r = tiles[k];
            const auto w = static_cast<size_t>(r.w);
            std::vector<uint8_t> px(w * static_cast<size_t>(r.h) * 4);
            seen.composite(r, px.data(), static_cast<std::ptrdiff_t>(w) * 4);
            for (int row = rowOf(r.y); row <= rowOf(r.bottom() - 1); ++row)
                cells(r, row, [&](int x, int y, int c) {
                    const uint8_t* p = &px[(static_cast<size_t>(y - r.y) * w + static_cast<size_t>(x - r.x)) * 4];
                    return static_cast<float>(p[c]) - 128 * static_cast<float>(p[3]) / 255;
                });
        });
        return;
    }
    const int rows = std::max(1, (1 << 22) / in.w / kTile) * kTile;
    FloatImage strip;
    for (int y = in.y; y < in.bottom();) {
        const Rect r = Rect{in.x, y, in.w, floorTo(y, kTile) + rows - y}.intersected(in);
        strip.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
        seen.compositeNative(r, strip.data());
        const int first = rowOf(r.y);
        parallelFor(static_cast<size_t>(rowOf(r.bottom() - 1) - first + 1), [&](size_t row) {
            cells(r, first + static_cast<int>(row), [&](int x, int at, int c) {
                return level(&strip[(static_cast<size_t>(at - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(x - r.x)) * 4], c);
            });
        });
        y = r.bottom();
    }
}

// Hors de la zone de travail, la carte répète ses bords
void repeatEdges(ReducedMap& to, const Rect& canvas, int step)
{
    const Rect in = to.region.intersected(canvas);
    DisplaceMap& map = *to.map;
    if (in == to.region || in.empty()) return;
    const int x0 = (in.x - to.region.x) / step, x1 = (in.right() - 1 - to.region.x) / step, y0 = (in.y - to.region.y) / step, y1 = (in.bottom() - 1 - to.region.y) / step;
    for (auto& plane : map.floats)
        for (int y = 0; y < map.h; ++y)
            for (int x = 0; x < map.w; ++x) {
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1) {
                    x = x1;
                    continue;
                }
                plane[static_cast<size_t>(y) * static_cast<size_t>(map.w) + static_cast<size_t>(x)] =
                    plane[static_cast<size_t>(std::clamp(y, y0, y1)) * static_cast<size_t>(map.w) + static_cast<size_t>(std::clamp(x, x0, x1))];
            }
}

// Où la carte change quand now succède à was ; rien : partout
std::optional<Rect> mapChange(const Document& was, const Document& now)
{
    if (was.layerCount() != now.layerCount() || now.filterMargin() >= 0 || !now.effectFrames().empty()) return std::nullopt;
    Document same = now;
    for (int i = 0; i < same.layerCount(); ++i) same.layer(i).uid = was.layer(i).uid; // seenBy en donne de nouveaux
    const std::optional<Rect> area = paintedArea(was, same);
    if (!area || area->empty()) return area;
    const int m = now.styleMargin();
    return grown(*area, m, m);
}

// L'image de p réduite de step sur area (un multiple de step), non prémultipliée
FloatImage reducedPixels(const Plane& p, const DocumentColor* color, const Rect& area, int step)
{
    const auto w = static_cast<size_t>(area.w / step), h = static_cast<size_t>(area.h / step), wide = static_cast<size_t>(area.w);
    FloatImage out(w * h * 4);
    const size_t band = static_cast<size_t>(std::max(1, 32 / step)); // rangées réduites lues ensemble
    parallelFor((h + band - 1) / band, [&](size_t k) {
        const size_t from = k * band, to = std::min(h, from + band);
        const Rect strip{area.x - p.x, area.y - p.y + static_cast<int>(from) * step, area.w, static_cast<int>(to - from) * step};
        FloatImage px(wide * static_cast<size_t>(strip.h) * 4);
        readRgba(p.pixels, color, strip, px.data());
        if (step == 1) {
            std::ranges::copy(px, out.begin() + static_cast<std::ptrdiff_t>(from * w * 4));
            return;
        }
        for (size_t y = from; y < to; ++y)
            for (size_t x = 0; x < w; ++x) {
                float sum[4] = {};
                for (int sy = 0; sy < step; ++sy) {
                    const float* s = &px[(((y - from) * static_cast<size_t>(step) + static_cast<size_t>(sy)) * wide + x * static_cast<size_t>(step)) * 4];
                    for (int sx = 0; sx < step; ++sx, s += 4) {
                        for (int c = 0; c < 3; ++c) sum[c] += s[c] * s[3];
                        sum[3] += s[3];
                    }
                }
                float* o = &out[(y * w + x) * 4];
                for (int c = 0; c < 3; ++c) o[c] = sum[3] > 0 ? sum[c] / sum[3] : 0;
                o[3] = sum[3] / static_cast<float>(step * step);
            }
    });
    return out;
}

uint8_t toByte(float v) { return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255 + 0.5f); }

// Pose px (réduite de step, sur area) dans la tuile qui commence en (x, y) du document, à l'intérieur de inside ; nulle si elle est vide
std::shared_ptr<Tile> enlargedTile(const FloatImage& px, const Rect& area, int step, const Rect& inside, int x, int y, const DocumentColor* color)
{
    const Rect r = Rect{x, y, kTile, kTile}.intersected(inside).intersected(area);
    if (r.empty()) return nullptr;
    const auto across = static_cast<size_t>(area.w / step);
    const auto cell = [&](int at, int row) { return &px[(static_cast<size_t>(row) * across + static_cast<size_t>((at - area.x) / step)) * 4]; };
    std::shared_ptr<Tile> plain;
    std::shared_ptr<NativePixels> native;
    if (color) native = std::make_shared<NativePixels>(color->format);
    else plain = std::make_shared<Tile>();
    const size_t unit = color ? static_cast<size_t>(color->format.pixelBytes()) : 4;
    bool any = false;
    for (int at = r.y; at < r.bottom(); ++at) {
        uint8_t* const line = color ? native->at(r.x - x, at - y) : plain->at(r.x - x, at - y);
        const int row = (at - area.y) / step;
        if (at > r.y && row == (at - 1 - area.y) / step) {
            std::memcpy(line, line - static_cast<size_t>(kTile) * unit, static_cast<size_t>(r.w) * unit);
            continue;
        }
        const float* last = nullptr;
        for (int i = 0; i < r.w; ++i) {
            uint8_t* const o = line + static_cast<size_t>(i) * unit;
            const float* const p = cell(r.x + i, row);
            if (p == last) {
                std::memcpy(o, o - unit, unit);
                continue;
            }
            last = p;
            const float a = std::clamp(p[3], 0.f, 1.f);
            any = any || a > 0;
            if (color) {
                const float v[4] = {p[0], p[1], p[2], a};
                for (int c = 0; c < 4; ++c) writeSample(o, color->format.sample, c, v[c]);
            } else {
                for (int c = 0; c < 3; ++c) o[c] = toByte(std::clamp(p[c], 0.f, 1.f) * a);
                o[3] = toByte(a);
            }
        }
    }
    if (!any) return nullptr;
    return color ? tileFromNative(std::move(native), *color) : plain;
}

// Le seul lien de l'objet, si c'est son dernier filtre visible, sans fusion ni masque filtrant : son image se calcule alors
// pixel par pixel, là où on la regarde. Rend le rang du filtre, ou −1
int lastLink(const Document& doc, const Layer& l)
{
    if (!l.smart || !l.smart->contents || !l.smart->filtersEnabled || (l.smart->filterMask && l.smart->filterMask->enabled)) return -1;
    if (!doc.color.format.plainRgb8() && doc.color.format.mode != ColorMode::Rgb) return -1;
    int last = -1, links = 0;
    const auto& filters = l.smart->filters;
    for (size_t k = 0; k < filters.size(); ++k) {
        if (!filters[k].visible) continue;
        last = static_cast<int>(k);
        links += filters[k].displacement && filters[k].displacement->link;
    }
    if (last < 0 || links != 1) return -1;
    const SmartFilter& f = filters[static_cast<size_t>(last)];
    return f.displacement && f.displacement->link && f.displacement->link->source != DisplaceLink::Source::Frozen && f.blend == BlendMode::Normal && f.opacity == 255 ? last : -1;
}

} // namespace

struct LiveLinks::Kept {
    LiveLink link;
    LinkView view;
    bool whole = false; // calculé en entier, à taille réelle
    std::vector<std::shared_ptr<const Document>> seen;
    // Un objet dont la Dispersion est le dernier filtre : ce qu'elle reçoit, entier puis réduit sur area
    std::shared_ptr<const Plane> input;
    Rect area;
    std::shared_ptr<const FloatImage> px;
    ReducedMap map;
};

LiveLinks::LiveLinks() = default;
LiveLinks::~LiveLinks() = default;

LiveLinkList LiveLinks::compute(const Document& base, Document now, const LinkView& view)
{
    LiveLinkList out;
    if (base.layerCount() != now.layerCount() || view.area.empty() || !hasDisplaceLinks(now) || !fits(now)) return out;
    const int step = std::clamp(view.step, 1, 32);
    const std::vector<int> order = inOrder(now);
    std::vector<uint64_t> used;
    for (const int i : order) {
        cancellationPoint();
        Layer& l = now.layer(i);
        const Layer& was = base.layer(i);
        // Celui que le geste transforme se montre déjà autrement
        if (l.x != was.x || l.y != was.y || l.pixels.revision() != was.pixels.revision() || (order.size() == 1 && !now.shown(i)) || !stale(now, i)) continue;
        std::vector<std::shared_ptr<const Document>> seen;
        const auto see = [&](const Displacement& d) {
            const auto span = spanOf(now, i, d.link->source, d.link->layer);
            seen.push_back(span && !dependsOn(now, *span, i) ? seenBy(now, i, d.link->source, *span) : d.link->seen);
        };
        if (l.filterLayer) see(*l.filterLayer->displacement);
        else
            for (const SmartFilter& f : l.smart->filters)
                if (f.visible && f.displacement && f.displacement->link) see(*f.displacement);

        const auto at = std::ranges::find_if(kept_, [&](const auto& k) { return k->link.replaces(was) && k->link.x == was.x && k->link.y == was.y && k->seen.size() == seen.size(); });
        const Kept* const before = at == kept_.end() ? nullptr : at->get();
        used.push_back(l.uid);
        if (before && (before->whole || before->view == view) &&
            std::ranges::equal(before->seen, seen, [](const auto& a, const auto& b) { return a == b || (a && b && sameSeen(*a, *b)); })) {
            if (l.filterLayer) l.filterLayer = before->link.made;
            else static_cast<Plane&>(l) = before->link.image;
            out.push_back(before->link);
            continue;
        }

        auto made = std::make_unique<Kept>();
        made->link = {was.uid, was.smart, was.filterLayer, was.x, was.y, was, nullptr};
        made->view = view;
        made->seen = seen;
        const int filter = l.filterLayer ? -1 : lastLink(now, l);
        if (!l.filterLayer && filter < 0) {
            refresh(now, i);
            made->whole = true;
            made->link.image = l;
        } else {
            const Displacement& set = l.filterLayer ? *l.filterLayer->displacement : *l.smart->filters[static_cast<size_t>(filter)].displacement;
            // Les tuiles montrées : du document pour la carte d'un calque de filtre, de l'objet sinon
            const Rect tiles = l.filterLayer ? snapped(view.area, kTile) : snapped(view.area, kTile, l.x, l.y), region = snapped(tiles, step);
            // Rien d'autre n'a changé que la source : seules les tuiles qu'elle touche sont à refaire
            const bool follows = before && !before->whole && before->view == view && before->map.region == region && before->seen.front();
            const std::optional<Rect> change = follows ? mapChange(*before->seen.front(), *seen.front()) : std::nullopt;
            made->map.region = region;
            if (change) {
                made->map.map = std::make_shared<DisplaceMap>(*before->map.map);
            } else {
                auto map = std::make_shared<DisplaceMap>();
                map->w = region.w / step;
                map->h = region.h / step;
                for (auto& plane : map->floats) plane.assign(static_cast<size_t>(map->w) * static_cast<size_t>(map->h), 0.5f);
                made->map.map = std::move(map);
            }
            const Rect cells = change ? snapped(*change, step).intersected(region) : region;
            fillMap(made->map, *seen.front(), cells, step);
            repeatEdges(made->map, now.bounds(), step);
            // Une case du bord se répète au-delà de la zone de travail
            const bool edge = region.intersected(now.bounds()) != region && cells.intersected(grown(now.bounds(), -step, -step)) != cells;
            const Rect dirty = !change || edge ? tiles : cells.empty() ? Rect{} : (l.filterLayer ? snapped(cells, kTile) : snapped(cells, kTile, l.x, l.y)).intersected(tiles);
            if (l.filterLayer) {
                Displacement d = set;
                d.map = made->map.map;
                d.link->frame = region.translated(-l.x, -l.y);
                d.link->seen = seen.front();
                FilterLayer f = *l.filterLayer;
                f.displacement = std::make_shared<const Displacement>(std::move(d));
                made->link.made = std::make_shared<const FilterLayer>(std::move(f));
                if (follows) made->link.from = before->link.made;
                made->link.changed = dirty.intersected(now.bounds());
                l.filterLayer = made->link.made;
            } else {
                const DocumentColor* const color = now.color.format.plainRgb8() ? nullptr : &now.color;
                if (before && before->input) made->input = before->input;
                else {
                    Layer plain = l;
                    changeSmartFilters(plain, now.bounds(), [filter](SmartObject& sm) {
                        sm.filters.resize(static_cast<size_t>(filter));
                        sm.filterMask.reset();
                    });
                    renderSmartObject(plain);
                    made->input = std::make_shared<const Plane>(plain);
                }
                cancellationPoint();
                const Rect extent = now.bounds().united(contentBounds(*made->input));
                const auto reach = [](int percent) { return static_cast<int>(std::ceil(128 * std::min(std::abs(percent), 999) / 100.0)) + 2; };
                const auto around = [&](const Rect& r) { return snapped((set.wrap ? extent : grown(r, reach(set.horizontal) + step, reach(set.vertical) + step)).intersected(extent), step); };
                made->area = around(region);
                if (before && before->input && before->area == made->area && before->view.step == view.step) made->px = before->px;
                else made->px = std::make_shared<const FloatImage>(reducedPixels(*made->input, color, made->area, step));
                cancellationPoint();
                made->link.image = follows && change ? before->link.image : static_cast<const Plane&>(was);
                made->link.image.pixels.setColor(was.pixels.color());
                if (!dirty.empty() && !made->area.empty()) {
                    // La partie à refaire, avec ce qu'elle peut lire autour
                    const Rect part = around(snapped(dirty, step));
                    const auto w = static_cast<size_t>(part.w / step), across = static_cast<size_t>(made->area.w / step);
                    const int px = (part.x - made->area.x) / step, py = (part.y - made->area.y) / step, ph = part.h / step;
                    FloatImage image(w * static_cast<size_t>(ph) * 4);
                    parallelRows(ph, w * static_cast<size_t>(ph), [&](int y) {
                        std::copy_n(&(*made->px)[(static_cast<size_t>(py + y) * across + static_cast<size_t>(px)) * 4], w * 4, &image[static_cast<size_t>(y) * w * 4]);
                    });
                    const auto within = [&](const Rect& r) { // en cases de cette partie
                        const Rect s = snapped(r, step);
                        return Rect{(s.x - part.x) / step, (s.y - part.y) / step, s.w / step, s.h / step};
                    };
                    displacePlaced(image, static_cast<int>(w), ph, within(extent), within(region), *made->map.map, static_cast<float>(set.horizontal), static_cast<float>(set.vertical),
                                   set.wrap, 1.f / static_cast<float>(step));
                    cancellationPoint();
                    const int tx0 = floorTo(dirty.x - l.x, kTile) / kTile, ty0 = floorTo(dirty.y - l.y, kTile) / kTile;
                    const int columns = dirty.w / kTile, rows = dirty.h / kTile;
                    std::vector<std::shared_ptr<Tile>> fresh(static_cast<size_t>(columns) * static_cast<size_t>(rows));
                    parallelFor(fresh.size(), [&](size_t k) {
                        const int tx = tx0 + static_cast<int>(k) % columns, ty = ty0 + static_cast<int>(k) / columns;
                        fresh[k] = enlargedTile(image, part, step, extent, l.x + tx * kTile, l.y + ty * kTile, color);
                    });
                    for (size_t k = 0; k < fresh.size(); ++k) made->link.image.pixels.setTile(tx0 + static_cast<int>(k) % columns, ty0 + static_cast<int>(k) / columns, std::move(fresh[k]));
                }
                static_cast<Plane&>(l) = made->link.image;
            }
        }
        cancellationPoint();
        out.push_back(made->link);
        if (at != kept_.end()) *at = std::move(made);
        else kept_.push_back(std::move(made));
    }
    // Une maquette montre ces calques
    if (!out.empty() && std::ranges::any_of(now.layers(), [](const Layer& l) { return hasMockup(l); })) {
        const std::vector<Layer> layers = now.layers();
        if (!refreshMockups(now).empty())
            for (int i = 0; i < now.layerCount(); ++i) {
                const Layer &l = now.layer(i), &was = base.layer(i);
                if (l.smart == layers[static_cast<size_t>(i)].smart) continue;
                std::erase_if(out, [&](const LiveLink& k) { return k.uid == was.uid; });
                out.push_back({was.uid, was.smart, was.filterLayer, was.x, was.y, l, nullptr});
            }
    }
    std::erase_if(kept_, [&](const auto& k) { return std::ranges::find(used, k->link.uid) == used.end(); });
    return out;
}

Rect liveLinksArea(const Document& doc, const LiveLinkList& before, const LiveLinkList& after)
{
    Rect area;
    const auto shown = [](const LiveLinkList& list, const Layer& l) -> const LiveLink* {
        const auto at = std::ranges::find_if(list, [&](const LiveLink& k) { return k.replaces(l); });
        return at == list.end() ? nullptr : &*at;
    };
    for (const Layer& l : doc.layers()) {
        const LiveLink *a = shown(before, l), *b = shown(after, l);
        if (!a && !b) continue;
        if (l.filterLayer) {
            if ((a ? a->made : l.filterLayer) != (b ? b->made : l.filterLayer)) area = area.united(a && b && b->from == a->made ? b->changed : doc.bounds());
            continue;
        }
        const auto image = [&l](const LiveLink* k) { // un objet que le geste a emmené garde son image d'avant
            Plane p = k ? k->image : static_cast<const Plane&>(l);
            if (k) p.x += l.x - k->x, p.y += l.y - k->y;
            return p;
        };
        area = area.united(tilesApart(image(a), image(b)));
    }
    return area;
}

void showLiveLinks(Document& doc, const LiveLinkList& links)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        const auto k = std::ranges::find_if(links, [&](const LiveLink& one) { return one.replaces(l); });
        if (k == links.end()) continue;
        if (k->made) l.filterLayer = k->made;
        else {
            const int dx = l.x - k->x, dy = l.y - k->y;
            static_cast<Plane&>(l) = k->image;
            l.x += dx;
            l.y += dy;
        }
    }
}

LiveLinkScope::LiveLinkScope(Document& doc, LiveLinkList& links) : doc_(doc)
{
    if (links.empty()) return;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = std::as_const(doc).layer(i);
        const auto k = std::ranges::find_if(links, [&](const LiveLink& one) { return one.replaces(l); });
        if (k != links.end()) shown_.push_back({i, &*k, l.x, l.y});
    }
    for (const Shown& s : shown_) {
        Layer& l = doc_.layer(s.layer);
        LiveLink& k = *s.link;
        if (k.made) {
            std::swap(l.filterLayer, k.made);
            continue;
        }
        std::swap(l.pixels, k.image.pixels);
        l.x = k.image.x + s.x - k.x; // il a pu bouger depuis ce calcul
        l.y = k.image.y + s.y - k.y;
    }
}

LiveLinkScope::~LiveLinkScope()
{
    for (const Shown& s : shown_) {
        Layer& l = doc_.layer(s.layer);
        if (s.link->made) std::swap(l.filterLayer, s.link->made);
        else std::swap(l.pixels, s.link->image.pixels);
        l.x = s.x;
        l.y = s.y;
    }
}

} // namespace img

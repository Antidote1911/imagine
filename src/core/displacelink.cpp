#include "displacelink.h"

#include "dynamicmask.h"
#include "effects.h"
#include "filterlayer.h"
#include "mockup.h"
#include "parallel.h"
#include "smartobject.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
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

} // namespace img

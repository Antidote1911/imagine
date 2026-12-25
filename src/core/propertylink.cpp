#include "propertylink.h"
#include "adjust.h"
#include "displacelink.h"
#include "dynamicmask.h"
#include "fill.h"
#include "filterlayer.h"
#include "geometry.h"
#include "psd/psd.h"
#include "smartobject.h"
#include "effects.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <unordered_map>

namespace img {
namespace {

struct Shift {
    int x = 0, y = 0;
};

bool plainPixels(const Layer& l) { return l.hasPixels() && !l.text && !l.smart && !l.video && !l.shape && !l.background; }

bool placedFilters(const SmartObject& sm)
{
    return std::ranges::any_of(sm.filters, [](const SmartFilter& f) { return f.mockup || followsMoves(f) || (f.displacement && f.displacement->link); });
}

// Ces deux calques peuvent-ils partager cette propriété ?
bool sharable(const Layer& a, const Layer& b, SharedProperty part)
{
    if (a.background || b.background) return false;
    const auto framed = [](const Layer& l) { return l.frame || l.artboard; };
    switch (part) {
    case SharePixels: return plainPixels(a) && plainPixels(b);
    case ShareTransform:
    case ShareOpacity: return true;
    case ShareBlend: return !a.artboard && !b.artboard;
    case ShareSettings:
        if (a.adjustment && b.adjustment) return a.adjustment->kind == b.adjustment->kind;
        if (a.filterLayer && b.filterLayer) return a.filterLayer->kind == b.filterLayer->kind && !hasDisplaceLink(a) && !hasDisplaceLink(b);
        return a.fill && b.fill;
    case ShareFilters: return a.smart && b.smart;
    case ShareStyle: return !a.adjustment && !b.adjustment;
    case ShareMasks: return !framed(a) && !framed(b);
    default: return false;
    }
}

constexpr SharedProperty kParts[] = {SharePixels, ShareTransform, ShareOpacity, ShareBlend, ShareSettings, ShareFilters, ShareStyle, ShareMasks};

bool locked(const Layer& l, SharedProperty part)
{
    switch (part) {
    case SharePixels: return l.pixelsLocked() || l.transparencyLocked();
    case ShareTransform: return l.positionLocked();
    default: return l.allLocks() & LockAll;
    }
}

bool samePixels(const TileBuffer& a, const TileBuffer& b)
{
    return a.revision() == b.revision() || (a.fillValue() == b.fillValue() && a.sameTiles(b));
}

bool sameFilters(const SmartObject& a, const SmartObject& b)
{
    return a.filtersEnabled == b.filtersEnabled &&
           std::ranges::equal(a.filters, b.filters, [](const SmartFilter& f, const SmartFilter& g) { return f.sameSettings(g); });
}

// Le déplacement du calque de was à now, si rien d'autre n'a bougé
Shift movedBy(const Layer& was, const Layer& now)
{
    return samePixels(was.pixels, now.pixels) ? Shift{now.x - was.x, now.y - was.y} : Shift{};
}

// now est-il le masque was, décalé de by avec son calque ?
bool sameMasks(const std::optional<LayerMask>& was, const std::optional<LayerMask>& now, Shift by)
{
    if (was.has_value() != now.has_value()) return false;
    if (!was) return true;
    if (was->count() != now->count()) return false;
    for (int k = 0; k < was->count(); ++k) {
        const LayerMask &a = was->at(k), &b = now->at(k);
        if (a.enabled != b.enabled || a.linked != b.linked || a.density != b.density || a.feather != b.feather || a.inverted != b.inverted || a.op != b.op ||
            a.name != b.name || !a.dynamic != !b.dynamic)
            return false;
        if (a.dynamic) { // ses pixels suivent l'image du calque
            if (!a.dynamic->sameSettings(*b.dynamic)) return false;
            continue;
        }
        if (!samePixels(a.pixels, b.pixels)) return false;
        const Shift s = a.linked ? by : Shift{};
        if ((!b.pixels.tiles().empty() && (b.x != a.x + s.x || b.y != a.y + s.y))) return false;
    }
    return true;
}

bool near(const PathPoint& a, const PathPoint& b, Shift by)
{
    return std::abs(a.x + by.x - b.x) < 1e-4 && std::abs(a.y + by.y - b.y) < 1e-4;
}

bool sameVectorMask(const std::optional<VectorMask>& was, const std::optional<VectorMask>& now, Shift by)
{
    if (was.has_value() != now.has_value()) return false;
    if (!was) return true;
    if (was->enabled != now->enabled || was->inverted != now->inverted || was->linked != now->linked || was->density != now->density || was->feather != now->feather ||
        was->path.rule != now->path.rule)
        return false;
    if (!was->linked) by = {};
    return std::ranges::equal(was->path.subpaths, now->path.subpaths, [by](const Subpath& a, const Subpath& b) {
        return a.closed == b.closed && a.op == b.op && std::ranges::equal(a.knots, b.knots, [by](const Knot& p, const Knot& q) {
                   return p.smooth == q.smooth && near(p.anchor, q.anchor, by) && near(p.in, q.in, by) && near(p.out, q.out, by);
               });
    });
}

bool changed(const Layer& was, const Layer& now, SharedProperty part)
{
    switch (part) {
    case SharePixels: return !samePixels(was.pixels, now.pixels);
    case ShareTransform: {
        const Shift s = movedBy(was, now);
        return s.x || s.y;
    }
    case ShareOpacity: return was.opacity != now.opacity || was.fillOpacity != now.fillOpacity;
    case ShareBlend: return was.blend != now.blend;
    case ShareSettings:
        // Partagés, on les remplace sans les modifier : le même pointeur, la même valeur
        return was.adjustment != now.adjustment || was.filterLayer != now.filterLayer || was.fill != now.fill || was.fillRendering != now.fillRendering;
    case ShareFilters: return was.smart != now.smart && was.smart && now.smart && !sameFilters(*was.smart, *now.smart);
    case ShareStyle: return was.style != now.style || was.advanced != now.advanced;
    case ShareMasks: {
        const Shift s = movedBy(was, now);
        return !sameMasks(was.mask, now.mask, s) || (!now.shape && !sameVectorMask(was.vmask, now.vmask, s));
    }
    default: return false;
    }
}

// L'écart entre la place de l'image de b et celle de la même image dans a
Shift imageOffset(const Layer& a, const Layer& b)
{
    if (!samePixels(a.pixels, b.pixels)) {
        const Rect f = contentBounds(a), g = contentBounds(b);
        // La même image, refaite par une transformation dans un autre tampon
        if (!f.empty() && std::abs(f.w - g.w) <= 2 && std::abs(f.h - g.h) <= 2) return {g.x - f.x, g.y - f.y};
    }
    return {b.x - a.x, b.y - a.y};
}

Shift maskOffset(const Layer& a, const Layer& b, bool pixels)
{
    if (a.mask && b.mask && !a.mask->dynamic && !b.mask->dynamic && samePixels(a.mask->pixels, b.mask->pixels)) return {b.mask->x - a.mask->x, b.mask->y - a.mask->y};
    return pixels ? imageOffset(a, b) : Shift{};
}

Shift vectorOffset(const Layer& a, const Layer& b, bool pixels)
{
    if (a.vmask && b.vmask) {
        const auto f = a.vmask->path.controlBounds(), g = b.vmask->path.controlBounds();
        if (f && g) {
            const Shift s{static_cast<int>(std::lround((*g)[0] - (*f)[0])), static_cast<int>(std::lround((*g)[1] - (*f)[1]))};
            VectorMask moved = *a.vmask;
            translateVectorMask(moved, s.x, s.y);
            if (std::ranges::equal(moved.path.subpaths, b.vmask->path.subpaths, [](const Subpath& p, const Subpath& q) { return p.knots.size() == q.knots.size(); }) &&
                std::abs((*g)[2] - (*f)[2] - s.x) < 1 && std::abs((*g)[3] - (*f)[3] - s.y) < 1)
                return s;
        }
    }
    return pixels ? imageOffset(a, b) : Shift{};
}

// Le masque de a, avec cet écart ; un masque dynamique est à calculer d'après l'image de b
std::optional<LayerMask> maskFor(const Document& doc, int b, const Layer& a, Shift by)
{
    std::optional<LayerMask> m = a.mask;
    if (!m) return m;
    const std::optional<LayerMask>& old = doc.layer(b).mask;
    for (int k = 0; k < m->count(); ++k) {
        LayerMask& one = m->at(k);
        if (one.dynamic) {
            const LayerMask* had = old && k < old->count() ? &old->at(k) : nullptr;
            if (had && had->dynamic && had->dynamic->sameSettings(*one.dynamic)) {
                static_cast<Plane&>(one) = *had;
                one.dynamic = had->dynamic;
            } else setDynamicMask(one, *one.dynamic);
            continue;
        }
        one.x += by.x;
        one.y += by.y;
    }
    return m;
}

bool masksRefused(const Document& doc, int b, const Layer& a)
{
    return a.mask && a.mask->any([&](const LayerMask& m) { return m.dynamic && !dynamicMaskRefusal(doc, b, *m.dynamic).empty(); });
}

// Ce que b reçoit de a, sauf les pixels, la place, les masques et les filtres
void receive(Layer& b, const Layer& a, SharedProperty part)
{
    switch (part) {
    case ShareOpacity:
        b.opacity = a.opacity;
        if (!a.group && !b.group) b.fillOpacity = a.fillOpacity;
        break;
    case ShareBlend: b.blend = a.blend == BlendMode::PassThrough && !b.group ? BlendMode::Normal : a.blend; break;
    case ShareSettings:
        if (a.adjustment) b.adjustment = a.adjustment;
        if (a.filterLayer) b.filterLayer = a.filterLayer;
        if (a.fill) {
            b.fill = a.fill;
            b.fillRendering = a.fillRendering;
        }
        break;
    case ShareStyle:
        if (a.style != b.style) dropPsdStyle(b);
        b.style = a.style;
        b.advanced = a.advanced;
        break;
    default: break;
    }
}

bool contains(const std::vector<uint64_t>& v, uint64_t uid) { return std::ranges::find(v, uid) != v.end(); }

void noteLocked(LinkSpread& out, const Layer& l)
{
    if (!contains(out.locked, l.uid)) out.locked.push_back(l.uid);
}

void copyMasks(Document& doc, int from, int to, Shift mask, Shift vector)
{
    const Layer& a = doc.layer(from);
    std::optional<LayerMask> m = maskFor(doc, to, a, mask);
    Layer& b = doc.layer(to);
    b.mask = std::move(m);
    if (a.shape || b.shape) return;
    b.vmask = a.vmask;
    if (b.vmask) translateVectorMask(*b.vmask, vector.x, vector.y);
}

void copyFilters(Document& doc, int from, int to, bool later, LinkSpread& out)
{
    const std::pair pair{doc.layer(from).uid, doc.layer(to).uid};
    if (sameFilters(*doc.layer(from).smart, *doc.layer(to).smart)) return;
    if (later) out.filters.push_back(pair);
    else if (!shareFilters(doc, pair)) return;
    out.settings = out.changed = true;
}

} // namespace

bool hasPropertyLinks(const std::vector<Layer>& layers)
{
    return std::ranges::any_of(layers, [](const Layer& l) { return l.shared.group != 0; });
}

bool sharesProperties(const std::vector<Layer>& layers)
{
    if (!hasPropertyLinks(layers)) return false;
    std::vector<uint32_t> seen;
    for (const Layer& l : layers) {
        if (!l.shared) continue;
        if (std::ranges::find(seen, l.shared.group) != seen.end()) return true;
        seen.push_back(l.shared.group);
    }
    return false;
}

uint16_t commonParts(const Document& doc, const std::vector<int>& layers)
{
    if (layers.size() < 2) return 0;
    uint16_t out = 0;
    for (const SharedProperty part : kParts) {
        bool all = true;
        for (size_t k = 0; k < layers.size() && all; ++k) {
            all = sharable(doc.layer(layers.front()), doc.layer(layers[k]), part);
            if (part == ShareFilters && all) all = !placedFilters(*doc.layer(layers[k]).smart);
            // Un calque et son groupe se déplacent déjà ensemble
            if (part == ShareTransform)
                for (int p = doc.parentOf(layers[k]); p >= 0 && all; p = doc.parentOf(p)) all = std::ranges::find(layers, p) == layers.end();
        }
        if (all) out |= part;
    }
    return out;
}

std::vector<int> propertyLinkMembers(const Document& doc, uint32_t group)
{
    std::vector<int> out;
    if (!group) return out;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).shared.group == group) out.push_back(i);
    return out;
}

std::vector<int> propertyLinkTargets(const Document& doc)
{
    std::vector<int> out = doc.selectedLayers();
    if (const Layer* active = doc.activeLayer())
        for (const int i : propertyLinkMembers(doc, active->shared.group))
            if (std::ranges::find(out, i) == out.end()) out.push_back(i);
    std::ranges::sort(out);
    return out;
}

bool shareFilters(Document& doc, const std::pair<uint64_t, uint64_t>& fromTo, bool render)
{
    const int from = layerIndex(doc, fromTo.first), to = layerIndex(doc, fromTo.second);
    if (from < 0 || to < 0 || from == to || !doc.layer(from).smart || !doc.layer(to).smart) return false;
    const std::shared_ptr<const SmartObject> source = doc.layer(from).smart;
    const auto edit = [&](SmartObject& sm) {
        sm.filters = source->filters;
        sm.filtersEnabled = source->filtersEnabled;
    };
    return render ? editSmartFilters(doc.layer(to), doc.bounds(), edit) : changeSmartFilters(doc.layer(to), doc.bounds(), edit);
}

LinkSpread spreadLinks(Document& doc, const std::vector<Layer>& before, const LinkMoment& moment)
{
    LinkSpread out;
    if (moment.whole || !hasPropertyLinks(doc.layers())) return out;
    std::map<uint32_t, std::vector<int>> groups;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (const uint32_t g = doc.layer(i).shared.group) groups[g].push_back(i);
    std::unordered_map<uint64_t, const Layer*> old;
    for (const Layer& l : before)
        if (l.shared) old.emplace(l.uid, &l);
    const auto wasOf = [&](int i) {
        const auto it = old.find(doc.layer(i).uid);
        return it == old.end() ? nullptr : it->second;
    };
    const uint64_t active = doc.activeLayer() ? doc.activeLayer()->uid : 0;
    for (const auto& [number, members] : groups) {
        if (members.size() < 2) continue;
        // Un lien créé ou modifié dans cet état a déjà donné ses valeurs
        const bool settled = std::ranges::all_of(members, [&](int i) {
            const Layer* was = wasOf(i);
            return was && was->shared == doc.layer(i).shared;
        });
        if (!settled) continue;
        const uint16_t parts = doc.layer(members.front()).shared.parts;
        // Transformé sans eux : le geste a laissé les calques verrouillés
        if (moment.transformed && (parts & ShareTransform) &&
            std::ranges::any_of(members, [&](int i) { return doc.isSelected(i) || contains(moment.together, doc.layer(i).uid); }))
            for (const int i : members)
                if (!doc.isSelected(i) && !contains(moment.together, doc.layer(i).uid) && locked(doc.layer(i), ShareTransform)) noteLocked(out, doc.layer(i));
        for (const SharedProperty part : kParts) {
            if (!(parts & part)) continue;
            int from = -1, rank = -1;
            std::vector<char> moved(members.size(), 0);
            for (size_t k = 0; k < members.size(); ++k) {
                const int i = members[k];
                const Layer& l = doc.layer(i);
                if (!changed(*wasOf(i), l, part) || !sharable(l, l, part)) continue;
                moved[k] = 1;
                const int r = l.uid == active ? 2 : doc.isSelected(i) ? 1 : 0;
                if (r >= rank) from = i, rank = r;
            }
            if (from < 0) continue;
            const Layer source = doc.layer(from); // copie légère : la pile change ensuite
            const Layer& sourceWas = *wasOf(from);
            if (part == ShareFilters && placedFilters(*source.smart)) {
                out.fixed = true;
                continue;
            }
            const Shift own = movedBy(sourceWas, source);
            for (size_t k = 0; k < members.size(); ++k) {
                const int i = members[k];
                if (i == from || !sharable(source, doc.layer(i), part)) continue;
                const Layer& was = *wasOf(i);
                const bool jointly = contains(moment.together, source.uid) && contains(moment.together, was.uid);
                if (part == ShareTransform) {
                    // Déjà déplacé, avec les autres ou par un groupe
                    if (moved[k] || jointly) continue;
                    bool nested = false;
                    for (int p = doc.parentOf(i); p >= 0; p = doc.parentOf(p)) nested = nested || p == from;
                    for (int p = doc.parentOf(from); p >= 0; p = doc.parentOf(p)) nested = nested || p == i;
                    if (nested) continue;
                    if (locked(doc.layer(i), part)) {
                        noteLocked(out, doc.layer(i));
                        continue;
                    }
                    doc.moveLayerBy(i, own.x, own.y);
                    out.settings = out.changed = true;
                    continue;
                }
                if (jointly && (part == SharePixels || part == ShareMasks)) continue;
                if (part == ShareFilters && placedFilters(*doc.layer(i).smart)) {
                    out.fixed = true;
                    continue;
                }
                if (part == ShareMasks && masksRefused(doc, i, source)) continue;
                if (locked(doc.layer(i), part)) {
                    noteLocked(out, doc.layer(i));
                    continue;
                }
                const bool images = (parts & SharePixels) && sharable(sourceWas, was, SharePixels);
                switch (part) {
                case SharePixels: {
                    const Shift by = imageOffset(sourceWas, was);
                    Layer& b = doc.layer(i);
                    b.pixels = source.pixels;
                    b.x = source.x + by.x;
                    b.y = source.y + by.y;
                    break;
                }
                case ShareFilters: copyFilters(doc, from, i, moment.laterFilters, out); continue;
                case ShareMasks: {
                    Shift m = maskOffset(sourceWas, was, images), v = vectorOffset(sourceWas, was, images);
                    // Le calque s'est aussi déplacé : son masque lié l'a suivi, pas celui de l'autre
                    if (source.mask && source.mask->linked) m = {m.x - own.x, m.y - own.y};
                    if (source.vmask && source.vmask->linked) v = {v.x - own.x, v.y - own.y};
                    const Shift by = movedBy(was, doc.layer(i)); // l'autre aussi
                    if (source.mask && source.mask->linked) m = {m.x + by.x, m.y + by.y};
                    if (source.vmask && source.vmask->linked) v = {v.x + by.x, v.y + by.y};
                    copyMasks(doc, from, i, m, v);
                    break;
                }
                default: receive(doc.layer(i), source, part); break;
                }
                out.changed = true;
                if (part != SharePixels) out.settings = true;
            }
        }
    }
    return out;
}

bool linkByProperty(Document& doc, const std::vector<int>& layers, uint16_t parts, LinkSpread& given, bool laterFilters)
{
    parts &= commonParts(doc, layers);
    const int from = doc.activeOrNone();
    if (!parts || from < 0 || std::ranges::find(layers, from) == layers.end()) return false;
    const PropertyLink now = doc.layer(from).shared;
    if (now && now.parts == parts && propertyLinkMembers(doc, now.group) == layers) return false;
    uint32_t next = 1;
    for (const Layer& l : doc.layers()) next = std::max(next, l.shared.group + 1);
    const Layer source = doc.layer(from);
    for (const int i : layers) {
        const bool together = now && doc.layer(i).shared == now;
        doc.layer(i).shared = {next, parts};
        if (i == from) continue;
        for (const SharedProperty part : kParts) {
            if (!(parts & part) || part == ShareTransform || (part == ShareMasks && masksRefused(doc, i, source))) continue;
            if (!changed(source, doc.layer(i), part)) continue;
            Layer& b = doc.layer(i);
            const bool kept = together && (now.parts & part); // un lien déjà en place garde la place de chacun
            if (locked(b, part)) {
                noteLocked(given, b);
                continue;
            }
            if (part == SharePixels) {
                const Rect f = contentBounds(source), g = contentBounds(b);
                const Shift by = imageOffset(source, b);
                b.pixels = source.pixels;
                b.x = source.x;
                b.y = source.y;
                if (kept) {
                    b.x += by.x;
                    b.y += by.y;
                } else if (!f.empty() && !g.empty()) { // centrée où était l'autre image
                    b.x += g.x + g.w / 2 - (f.x + f.w / 2);
                    b.y += g.y + g.h / 2 - (f.y + f.h / 2);
                }
            } else if (part == ShareFilters) {
                copyFilters(doc, from, i, laterFilters, given);
            } else if (part == ShareMasks) {
                const bool images = parts & SharePixels;
                const Shift by = images ? imageOffset(source, b) : Shift{};
                copyMasks(doc, from, i, kept ? maskOffset(source, b, images) : by, kept ? vectorOffset(source, b, images) : by);
            } else receive(b, source, part);
            given.changed = given.settings = true;
        }
    }
    settlePropertyLinks(doc);
    return true;
}

bool leavePropertyLinks(Document& doc, const std::vector<int>& layers)
{
    bool any = false;
    for (const int i : layers) {
        any = any || doc.layer(i).shared;
        doc.layer(i).shared = {};
    }
    if (any) settlePropertyLinks(doc);
    return any;
}

namespace {
template <class At> void settle(int count, const At& at)
{
    std::map<uint32_t, int> sizes;
    for (int i = 0; i < count; ++i) {
        PropertyLink& p = at(i).shared;
        if (p.group == 0 || p.parts == 0 || at(i).background) p = {};
        if (p) ++sizes[p.group];
    }
    if (sizes.empty()) return;
    for (int i = 0; i < count; ++i)
        if (at(i).shared && sizes[at(i).shared.group] < 2) at(i).shared = {};
}
} // namespace

void settlePropertyLinks(std::vector<Layer>& layers)
{
    settle(static_cast<int>(layers.size()), [&](int i) -> Layer& { return layers[static_cast<size_t>(i)]; });
}

void settlePropertyLinks(Document& doc)
{
    if (hasPropertyLinks(doc.layers())) settle(doc.layerCount(), [&](int i) -> Layer& { return doc.layer(i); });
}

void isolatePropertyLinks(std::vector<Layer>& copies, const std::vector<Layer>& layers)
{
    if (!hasPropertyLinks(copies)) return;
    settlePropertyLinks(copies);
    uint32_t next = 1;
    for (const Layer& l : layers) next = std::max(next, l.shared.group + 1);
    std::map<uint32_t, uint32_t> fresh;
    for (Layer& l : copies)
        if (l.shared) {
            const auto [it, added] = fresh.try_emplace(l.shared.group, next);
            if (added) ++next;
            l.shared.group = it->second;
        }
}

} // namespace img

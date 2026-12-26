#include "depthlink.h"

#include "filterlayer.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace img {

namespace {

bool sameOne(const LayerMask& a, const LayerMask& b)
{
    return a.pixels.revision() == b.pixels.revision() && a.x == b.x && a.y == b.y && a.outside() == b.outside();
}
// Ce que mergedMask en lit
bool sameMask(const LayerMask& a, const LayerMask& b)
{
    const auto same = [](const LayerMask& p, const LayerMask& q) {
        return sameOne(p, q) && p.enabled == q.enabled && p.density == q.density && p.feather == q.feather && p.inverted == q.inverted && p.op == q.op;
    };
    return same(a, b) && std::ranges::equal(a.more, b.more, same);
}

template <class F> bool editLink(Layer& l, const F& edit)
{
    if (!hasDepthLink(l)) return false;
    DepthLink link = *l.filterLayer->depth;
    if (!edit(link)) return false;
    FilterLayer f = *l.filterLayer;
    f.depth = std::make_shared<const DepthLink>(std::move(link));
    l.filterLayer = std::make_shared<const FilterLayer>(std::move(f));
    return true;
}

const Layer* layerOf(const Document& doc, uint64_t uid)
{
    if (!uid) return nullptr;
    const auto it = std::ranges::find(doc.layers(), uid, &Layer::uid);
    return it != doc.layers().end() ? &*it : nullptr;
}

// Où les valeurs diffèrent : les tuiles qui ne sont pas les mêmes
Rect changedArea(const LayerMask& a, const LayerMask& b, Rect all)
{
    if (a.x != b.x || a.y != b.y || a.outside() != b.outside()) return all;
    Rect r;
    const auto scan = [&](const LayerMask& p, const LayerMask& q) {
        for (const auto& [key, t] : p.pixels.tiles()) {
            const int tx = tileKeyX(key), ty = tileKeyY(key);
            if (q.pixels.tile(tx, ty) != p.pixels.tile(tx, ty)) r = r.united({tx * kTile + p.x, ty * kTile + p.y, kTile, kTile});
        }
    };
    scan(a, b);
    scan(b, a);
    return r;
}

} // namespace

std::vector<float> DepthLink::read(Rect area, int atX, int atY) const
{
    std::vector<float> out(static_cast<size_t>(area.w) * static_cast<size_t>(area.h));
    const int left = area.x - (atX - x), top = area.y - (atY - y);
    if (scaleX == 1 && scaleY == 1) {
        for (int row = 0; row < area.h; ++row) readMaskRow(values, left, top + row, area.w, out.data() + static_cast<size_t>(row) * static_cast<size_t>(area.w));
        return out;
    }
    // Au plus proche : une carte agrandie, ou réduite pour l'aperçu, garde ses bords
    const auto place = [](int v, double scale) { return static_cast<int>(std::floor((v + 0.5) / scale)); };
    std::vector<int> column(static_cast<size_t>(area.w));
    for (int i = 0; i < area.w; ++i) column[static_cast<size_t>(i)] = place(left + i, scaleX);
    if (column.empty()) return out;
    const int first = column.front();
    std::vector<float> line(static_cast<size_t>(column.back() - first + 1));
    for (int row = 0; row < area.h; ++row) {
        readMaskRow(values, first, place(top + row, scaleY), static_cast<int>(line.size()), line.data());
        float* to = out.data() + static_cast<size_t>(row) * static_cast<size_t>(area.w);
        for (int i = 0; i < area.w; ++i) to[i] = line[static_cast<size_t>(column[static_cast<size_t>(i)] - first)];
    }
    return out;
}

bool hasDepthLink(const Layer& l) { return l.filterLayer && l.filterLayer->depth; }
bool hasDepthLinks(const Document& doc) { return std::ranges::any_of(doc.layers(), hasDepthLink); }

int depthChannel(const Document& doc, const DepthLink& link)
{
    if (link.source != DepthLink::Source::Alpha) return -1;
    int named = -1, same = -1;
    for (int k = 0; k < static_cast<int>(doc.channels.size()); ++k) {
        const AlphaChannel& c = doc.channels[static_cast<size_t>(k)];
        if (c.quickMask) continue;
        const bool alike = sameOne(c.plane, link.values);
        if (c.name == link.channel && alike) return k;
        if (c.name == link.channel && named < 0) named = k;
        if (alike && same < 0) same = k;
    }
    return named >= 0 ? named : same;
}

std::shared_ptr<const DepthLink> depthLink(const Document& doc, DepthLink::Source source, const std::string& channel, uint64_t layer, int x, int y)
{
    DepthLink link;
    link.source = source;
    link.x = x;
    link.y = y;
    if (source == DepthLink::Source::Alpha) {
        link.channel = channel;
        const auto it = std::ranges::find_if(doc.channels, [&](const AlphaChannel& c) { return !c.quickMask && c.name == channel; });
        if (it == doc.channels.end()) return nullptr;
        link.values = it->plane;
    } else if (source == DepthLink::Source::Mask) {
        const Layer* l = layerOf(doc, layer);
        if (!l || !l->mask) return nullptr;
        link.layer = layer;
        link.seen = std::make_shared<const LayerMask>(*l->mask);
        link.values = mergedMask(*l->mask, doc.bounds());
    } else {
        return nullptr;
    }
    return std::make_shared<const DepthLink>(std::move(link));
}

Rect refreshDepthLinks(Document& doc)
{
    Rect dirty;
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!hasDepthLink(std::as_const(doc).layer(i))) continue;
        Layer& l = doc.layer(i);
        const LayerMask before = l.filterLayer->depth->values;
        bool moved = false;
        const bool changed = editLink(l, [&](DepthLink& link) {
            moved = link.x != l.x || link.y != l.y || link.scaleX != 1 || link.scaleY != 1;
            if (link.source == DepthLink::Source::Alpha) {
                const int k = depthChannel(doc, link);
                if (k < 0) return false;
                const AlphaChannel& c = doc.channels[static_cast<size_t>(k)];
                if (!moved && c.name == link.channel && sameOne(c.plane, link.values)) return false;
                link.channel = c.name;
                link.values = c.plane;
            } else if (link.source == DepthLink::Source::Mask) {
                const Layer* from = layerOf(doc, link.layer);
                if (!from || !from->mask || (!moved && link.seen && sameMask(*from->mask, *link.seen))) return false;
                link.seen = std::make_shared<const LayerMask>(*from->mask);
                link.values = mergedMask(*from->mask, doc.bounds());
            } else {
                return false;
            }
            link.x = l.x;
            link.y = l.y;
            link.scaleX = link.scaleY = 1;
            return true;
        });
        if (!changed) continue;
        const Rect area = moved ? doc.bounds() : changedArea(before, l.filterLayer->depth->values, doc.bounds());
        if (area.empty()) continue;
        const int reach = l.filterLayer->reach();
        dirty = dirty.united(Rect{area.x - reach, area.y - reach, area.w + 2 * reach, area.h + 2 * reach}.intersected(doc.bounds()));
    }
    return dirty;
}

void remapDepthLinks(std::vector<Layer>& layers, const std::unordered_map<uint64_t, uint64_t>& ids)
{
    for (Layer& l : layers)
        editLink(l, [&](DepthLink& link) {
            const auto it = ids.find(link.layer);
            if (link.source != DepthLink::Source::Mask || it == ids.end()) return false;
            link.layer = it->second;
            return true;
        });
}

void freezeDepthLinks(std::vector<Layer>& layers)
{
    for (Layer& l : layers)
        editLink(l, [&](DepthLink& link) {
            // Le masque d'un calque parti avec lui reste sa source
            const bool here = link.source == DepthLink::Source::Mask && std::ranges::find(layers, link.layer, &Layer::uid) != layers.end();
            if (here || link.source == DepthLink::Source::Frozen) return false;
            link.source = DepthLink::Source::Frozen;
            link.channel.clear();
            link.layer = 0;
            link.seen.reset();
            return true;
        });
}

void scaleDepthLinks(Document& doc, double sx, double sy)
{
    for (int i = 0; i < doc.layerCount(); ++i)
        if (hasDepthLink(std::as_const(doc).layer(i)))
            editLink(doc.layer(i), [&](DepthLink& link) {
                link.x = static_cast<int>(std::lround(link.x * sx));
                link.y = static_cast<int>(std::lround(link.y * sy));
                link.scaleX *= sx;
                link.scaleY *= sy;
                return true;
            });
}

std::shared_ptr<const DepthLink> reducedDepth(const DepthLink& link, double scale)
{
    DepthLink out = link;
    out.x = static_cast<int>(std::lround(link.x * scale));
    out.y = static_cast<int>(std::lround(link.y * scale));
    out.scaleX *= scale;
    out.scaleY *= scale;
    return std::make_shared<const DepthLink>(std::move(out));
}

bool resolveDepthRanks(std::vector<Layer>& layers, const std::vector<AlphaChannel>& channels, Rect canvas)
{
    bool ok = true;
    const std::vector<Layer>& from = layers; // seul le lien change
    for (Layer& l : layers)
        editLink(l, [&](DepthLink& link) {
            if (link.source == DepthLink::Source::Frozen) return false;
            const size_t rank = static_cast<size_t>(std::exchange(link.layer, 0));
            if (link.source == DepthLink::Source::Alpha) {
                if (rank < 1 || rank > channels.size()) return ok = false;
                link.channel = channels[rank - 1].name;
                link.values = channels[rank - 1].plane;
            } else {
                if (rank < 1 || rank > from.size() || !from[rank - 1].mask) return ok = false;
                link.layer = from[rank - 1].uid;
                link.seen = std::make_shared<const LayerMask>(*from[rank - 1].mask);
                link.values = mergedMask(*link.seen, canvas);
            }
            link.x = l.x;
            link.y = l.y;
            return true;
        });
    return ok;
}

} // namespace img

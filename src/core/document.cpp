#include "document.h"

#include "artboard.h"

#include "pixelkinds.h"
#include "blendnative.h"
#include "clarity.h"
#include "depthlink.h"
#include "displacelink.h"
#include "propertylink.h"
#include "dynamicmask.h"

#include "fill.h"

#include "layermask.h"
#include "parallel.h"
#include "pathsymmetry.h"
#include "smartobject.h"
#include "transform.h"
#include "translate.h"

#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <system_error>
#include <cstring>
#include <algorithm>
#include <iterator>
#include <map>
#include <tuple>
#include <climits>
#include <unordered_map>
#include <unordered_set>
#include <future>
#include <mutex>
#include <cmath>
#include <utility>
#include <vector>

namespace img {
namespace {
// Au-delà, chercher le cadre des tuiles d'un calque ou d'un masque à chaque rectangle dessiné coûterait plus qu'il ne rapporte
constexpr size_t kReachTiles = 256;
// Couleur droite et opacité du contour à la position du document. La couleur unie
// conserve sa précision, le motif et le dégradé suivent le cadre du tracé entier.
class StrokeRow {
    const ShapeStroke& stroke;
    Rect area, frame;
    std::vector<uint8_t> pixels;
    int last = -1;
public:
    StrokeRow(const ShapeStroke& s, const VectorMask& mask, Rect canvas, Rect r) : stroke(s), area(r)
    {
        if (!s.paint) return;
        Layer source;
        source.fill = s.paint;
        source.vmask = mask;
        frame = fillFrame(source, canvas);
        pixels.resize(size_t(r.w) * 4);
    }
    std::array<float, 3> get(int x, int y, float& alpha)
    {
        if (pixels.empty()) return stroke.color;
        if (last != y) {
            renderFillRow(*stroke.paint, frame, area.x, area.y + y, area.w, pixels.data(), true);
            last = y;
        }
        const auto* p = pixels.data() + size_t(x) * 4;
        alpha *= p[3] / 255.f;
        if (!p[3]) return {};
        return {float(p[0]) / p[3], float(p[1]) / p[3], float(p[2]) / p[3]};
    }
};
} // namespace


void Document::setSize(int width, int height)
{
    w_ = std::max(width, 0);
    h_ = std::max(height, 0);
    selection_ = Mask();
}

void Document::setActive(int i, bool keepSelection)
{
    if (layers_.empty()) return;
    if (!keepSelection) clearSelected();
    active_ = std::clamp(i, 0, layerCount() - 1);
}

void Document::deselectLayers()
{
    clearSelected();
    active_.none = true;
}

void Document::clearSelected()
{
    for (Layer& l : layers_) l.selected = false;
}

void Document::refreshGroupLocks()
{
    // Du haut vers le bas : un groupe vient avant son contenu
    for (int i = layerCount() - 1; i >= 0; --i) {
        const int p = parentOf(i);
        uint8_t held = p < 0 ? 0 : layers_[static_cast<size_t>(p)].allLocks();
        if (p >= 0 && layers_[static_cast<size_t>(p)].artboard) held &= static_cast<uint8_t>(~LockPosition); // elle ne tient que le plan (PhotoCraft #18157)
        layers_[static_cast<size_t>(i)].groupLocks = held;
    }
}

namespace {
// « nom copie », puis « nom copie 2 »… ; `countsOn` : une copie déjà numérotée continue son compte, même si un numéro plus
// petit est libre
template <class Used>
std::string numberedCopy(const std::string& name, const std::string& copy, bool countsOn, const Used& used)
{
    if (copy.empty()) return name;
    const std::string mark = " " + copy;
    std::string root = name;
    std::optional<uint64_t> number;
    if (const size_t at = name.rfind(mark); at != std::string::npos) {
        const std::string rest = name.substr(at + mark.size());
        if (rest.empty() || (rest.size() > 1 && rest[0] == ' ' && rest.find_first_not_of("0123456789", 1) == std::string::npos)) {
            root = name.substr(0, at);
            uint64_t n = 0;
            if (rest.size() > 1 && std::from_chars(rest.data() + 1, rest.data() + rest.size(), n).ec == std::errc()) number = n;
        }
    }
    root += mark;
    // Plus de numéro au-dessus : le compte recommence
    if (countsOn && number)
        for (uint64_t n = *number; n++ < std::numeric_limits<uint64_t>::max();)
            if (std::string out = root + " " + std::to_string(n); !used(out)) return out;
    std::string out = root;
    for (uint64_t n = 2; used(out); ++n) out = root + " " + std::to_string(n);
    return out;
}
} // namespace

// Une copie numérotée continue le compte (PhotoCraft #32914)
std::string Document::copyName(const std::string& name, const std::string& copy) const
{
    return numberedCopy(name, copy, true, [this](const std::string& n) { return std::any_of(layers_.begin(), layers_.end(), [&](const Layer& l) { return l.name == n; }); });
}

std::string Document::channelCopyName(const std::string& name, const std::string& copy) const
{
    return numberedCopy(name, copy, false, [this](const std::string& n) { return std::any_of(channels.begin(), channels.end(), [&](const AlphaChannel& c) { return c.name == n; }); });
}

namespace {
// Un filtre ou un groupe vide ne doit ni couper une chaîne d'écrêtage, ni en prendre la base.
// Les enfants d'un groupe écrêté précèdent ce groupe dans le tableau.
int aboveClipping(const std::vector<Layer>& layers, int at, int depth)
{
    const int n = static_cast<int>(layers.size());
    while (at < n) {
        int i = at;
        while (i < n && layers[static_cast<size_t>(i)].depth > depth) ++i;
        if (i == n || layers[static_cast<size_t>(i)].depth != depth || !layers[static_cast<size_t>(i)].clipped) break;
        at = i + 1;
    }
    return at;
}
} // namespace

bool Document::insertLayers(std::vector<Layer> copies, int into)
{
    if (copies.empty() || (into >= 0 && (into >= layerCount() || !layers_[static_cast<size_t>(into)].group))) return false;
    // Un lien entre plusieurs des calques devient un lien à eux ; un calque seul de son lien le perd
    std::map<uint32_t, int> links;
    uint32_t next = 1;
    for (const Layer& l : layers_) next = std::max(next, l.link + 1);
    for (const Layer& l : copies)
        if (l.link) ++links[l.link];
    std::map<uint32_t, uint32_t> fresh;
    for (const auto& [link, n] : links) fresh[link] = n > 1 ? next++ : 0;
    const std::vector<Layer> before = layers_;
    const ActiveIndex beforeActive = active_;
    // Sans calque actif, en haut de la pile (PhotoCraft)
    // into : en haut du contenu de ce groupe, juste sous sa ligne
    const int top = into >= 0 ? into - 1 : layers_.empty() ? -1 : hasActive() ? active_.index : layerCount() - 1;
    const int base = into >= 0 ? depth(into) + 1 : layers_.empty() ? 0 : depth(top);
    // Dans un groupe vide, rien sous le premier calque à quoi l'écrêter ; les suivants restent écrêtés à lui
    if (into >= 0 && subtreeStart(into) == into) copies.front().clipped = false;
    clearSelected();
    // Venu d'un autre document, un objet ne suit plus ce qui se trouvait sous lui
    if (std::ranges::any_of(copies, hasDisplaceLink) && std::ranges::none_of(copies, [&](const Layer& l) { return layerIndex(*this, l.uid) >= 0; })) freezeBelowLinks(copies);
    if (std::ranges::any_of(copies, hasDepthLink) && std::ranges::none_of(copies, [&](const Layer& l) { return layerIndex(*this, l.uid) >= 0; })) freezeDepthLinks(copies);
    if (grayOnly(color)) paintHueMasks(copies);
    std::unordered_map<uint64_t, uint64_t> ids;
    for (Layer& l : copies) {
        l.background = false;
        const uint64_t uid = newLayerUid();
        ids.try_emplace(l.uid, uid);
        l.uid = uid;
        if (l.link) l.link = fresh[l.link];
        l.selected = l.depth == 0;
        l.depth += base;
    }
    remapDisplaceLinks(copies, ids);
    isolatePropertyLinks(copies, layers_);
    const int n = static_cast<int>(copies.size());
    const bool filter = std::any_of(copies.begin(), copies.end(), [base](const Layer& l) { return l.depth == base && l.filterLayer; });
    const int at = filter && into < 0 ? aboveClipping(layers_, top + 1, base) : top + 1;
    layers_.insert(layers_.begin() + at, std::make_move_iterator(copies.begin()), std::make_move_iterator(copies.end()));
    active_ = at + n - 1;
    if (!validTree()) {
        layers_ = before;
        active_ = beforeActive;
        return false;
    }
    return true;
}

bool Document::duplicateSelected(const std::string& copy, bool withLinks)
{
    std::vector<int> blocks = selectedBlocks();
    if (blocks.empty()) return false;
    if (withLinks) { // les calques liés aussi ; les copies ne sont liées qu'entre elles (PhotoCraft #18137)
        std::vector<uint32_t> links;
        for (const int i : blocks)
            if (const uint32_t link = layer(i).link) links.push_back(link);
        for (int i = 0; i < layerCount(); ++i) {
            if (!layer(i).link || std::ranges::find(links, layer(i).link) == links.end()) continue;
            const bool apart = std::ranges::none_of(blocks, [&](int b) { return (i >= subtreeStart(b) && i <= b) || (b >= subtreeStart(i) && b <= i); });
            if (apart) blocks.push_back(i);
        }
        std::ranges::sort(blocks);
    }
    // Les copies font un seul bloc au-dessus du plus haut des calques. De groupes différents, ou écrêtées sans leur base, elles
    // restent chacune au-dessus de leur original (PhotoCraft #11915)
    const bool block = std::ranges::all_of(blocks, [&](int i) {
        if (blocks.size() == 1 || layer(i).artboard) return true;
        if (parentOf(i) != parentOf(blocks.front())) return false;
        int base = i;
        while (base >= 0 && layer(base).clipped) base = siblingBelow(base);
        return base == i || std::ranges::find(blocks, base) != blocks.end();
    });
    if (!block) {
        const std::vector<Layer> before = layers_;
        const ActiveIndex was = active_;
        std::vector<uint64_t> made;
        for (auto i = blocks.rbegin(); i != blocks.rend(); ++i) { // du haut vers le bas : les rangs qui restent sont les mêmes
            for (Layer& l : layers_) l.selected = false;
            active_ = *i;
            if (!duplicateSelected(copy)) {
                layers_ = before;
                active_ = was;
                return false;
            }
            made.push_back(layers_[static_cast<size_t>(active_)].uid);
        }
        // Les copies de plusieurs calques d'un même lien sont liées entre elles ; une seule garde le lien de son original
        std::map<uint32_t, int> links;
        uint32_t next = 1;
        for (const Layer& l : layers_) next = std::max(next, l.link + 1);
        for (const uint64_t uid : made)
            if (const uint32_t link = layer(indexOfUid(uid)).link) ++links[link];
        for (const auto& [link, n] : links) {
            if (n < 2) continue;
            for (const uint64_t uid : made)
                if (Layer& l = layer(indexOfUid(uid)); l.link == link) l.link = next;
            ++next;
        }
        for (const uint64_t uid : made) layer(indexOfUid(uid)).selected = true;
        active_ = indexOfUid(made.front());
        return true;
    }
    std::vector<Layer> copies;
    uint32_t link = 0; // un calque copié seul garde son lien
    for (const int i : blocks) {
        for (int k = subtreeStart(i); k <= i; ++k) {
            copies.push_back(layers_[static_cast<size_t>(k)]);
            copies.back().depth -= depth(i);
        }
        Layer& l = copies.back();
        l.name = copyName(l.name, copy);
        if (l.background) l.locks = 0;
        if (blocks.size() == 1 && !l.group && !withLinks) link = l.link;
    }
    const ActiveIndex active = active_;
    active_ = blocks.back();
    if (!insertLayers(std::move(copies))) {
        active_ = active;
        return false;
    }
    if (link) layers_[static_cast<size_t>(active_)].link = link;
    return true;
}

void Document::releaseAbove(int i)
{
    if (i < 0 || i >= layerCount() || layers_[static_cast<size_t>(i)].artboard) return;
    for (int k = siblingAbove(i); k >= 0 && layers_[static_cast<size_t>(k)].clipped; k = siblingAbove(k)) layers_[static_cast<size_t>(k)].clipped = false;
}

std::vector<int> Document::selectedLayers() const
{
    std::vector<int> out;
    for (int i = 0; i < layerCount(); ++i)
        if (isSelected(i)) out.push_back(i);
    return out;
}

std::vector<int> Document::selectedBlocks() const
{
    std::vector<int> out;
    for (int i : selectedLayers()) {
        bool inside = false; // dans un groupe déjà sélectionné
        for (int p = parentOf(i); p >= 0 && !inside; p = parentOf(p)) inside = isSelected(p);
        if (!inside) out.push_back(i);
    }
    return out;
}

int Document::groupSelected(std::string name, bool keepLocks)
{
    if (selectedBlocks().empty()) return -1;
    const std::vector<Layer> before = layers_;
    const ActiveIndex beforeActive = active_;
    // Le calque actif garde sa marque pendant que les blocs bougent
    layers_[static_cast<size_t>(active_)].selected = true;
    // Une base emmène les calques qui lui sont écrêtés ; un calque écrêté sans sa base est libéré (PhotoCraft)
    for (int i : selectedBlocks()) {
        Layer& l = layers_[static_cast<size_t>(i)];
        if (!l.clipped)
            for (int k = siblingAbove(i); k >= 0 && layers_[static_cast<size_t>(k)].clipped; k = siblingAbove(k)) layers_[static_cast<size_t>(k)].selected = true;
    }
    std::vector<int> released;
    for (int i : selectedBlocks()) {
        int base = i;
        while (base >= 0 && layers_[static_cast<size_t>(base)].clipped) base = siblingBelow(base);
        if (base < 0 || !layers_[static_cast<size_t>(base)].selected) released.push_back(i);
    }
    for (int i : released) layers_[static_cast<size_t>(i)].clipped = false;
    if (keepLocks) {
        const std::vector<int> blocks = selectedBlocks();
        std::vector<int> kept; // groupes où le nouveau groupe va naître
        for (int p = parentOf(blocks.back()); p >= 0; p = parentOf(p)) kept.push_back(p);
        for (const int i : blocks)
            for (int p = parentOf(i); p >= 0 && std::find(kept.begin(), kept.end(), p) == kept.end(); p = parentOf(p))
                layer(i).locks |= layer(p).locks;
    }
    const auto restore = [&] {
        layers_ = before;
        active_ = beforeActive;
        return -1;
    };
    // Du haut vers le bas, chaque bloc vient se placer juste sous le précédent, à la profondeur du plus haut
    for (;;) {
        const std::vector<int> b = selectedBlocks();
        const int d = depth(b.back());
        int k = static_cast<int>(b.size()) - 2;
        while (k >= 0 && depth(b[static_cast<size_t>(k)]) == d && b[static_cast<size_t>(k)] == subtreeStart(b[static_cast<size_t>(k + 1)]) - 1) --k;
        if (k < 0) break;
        const int i = b[static_cast<size_t>(k)], count = i - subtreeStart(i) + 1;
        if (moveBlock(i, subtreeStart(b[static_cast<size_t>(k + 1)]) - count, d) < 0) return restore();
    }
    const std::vector<int> b = selectedBlocks();
    const int g = groupLayers(subtreeStart(b.front()), b.back(), std::move(name));
    if (g < 0) return restore();
    clearSelected();
    active_ = g;
    return g;
}

namespace {
// Place d'un nouveau calque : au-dessus du calque actif, ou en haut du groupe actif s'il est ouvert.
std::pair<int, int> insertionPoint(const std::vector<Layer>& layers, int active, bool group, unsigned place)
{
    if (layers.empty()) return {0, 0};
    // Un calque pris dans un cadre compte pour son cadre : le nouveau calque va au-dessus du cadre
    for (int k = active + 1; k < static_cast<int>(layers.size()) && layers[static_cast<size_t>(active)].depth > 0; ++k)
        if (layers[static_cast<size_t>(k)].depth < layers[static_cast<size_t>(active)].depth) {
            if (layers[static_cast<size_t>(k)].frame) return insertionPoint(layers, k, group, place);
            break;
        }
    const Layer& a = layers[static_cast<size_t>(active)];
    const bool above = (place & Document::Above) || ((place & Document::Edited) && (a.locks & (LockAll | LockPixels | LockTransparency | LockPosition)));
    if (!above && a.group && (a.expanded || ((place & Document::ClosedBoard) && a.artboard)) && !a.frame && (!group || a.artboard)) return {active, a.depth + 1};
    return {active + 1, a.depth};
}

} // namespace

int Document::addLayer(std::string name, std::shared_ptr<const FilterLayer> filter, unsigned place)
{
    Layer l;
    l.name = std::move(name);
    l.filterLayer = std::move(filter);
    return insertNewLayer(std::move(l), place);
}

int Document::insertNewLayer(Layer l, unsigned place)
{
    int anchor = activeOrNone();
    if (l.group && anchor >= 0) {
        // « Nouveau groupe » prend le frère sélectionné le plus haut (#25799).
        for (int i = siblingAbove(anchor); i >= 0; i = siblingAbove(i))
            if (isSelected(i)) anchor = i;
    }
    auto [at, depth] = anchor >= 0 ? insertionPoint(layers_, anchor, l.group, place) : std::pair<int, int>{layerCount(), 0};
    if (l.filterLayer || l.group) at = aboveClipping(layers_, at, depth);
    l.depth = depth;
    clearSelected();
    layers_.insert(layers_.begin() + at, std::move(l));
    active_ = at;
    settleClipped(at, {});
    return at;
}

int Document::siblingAbove(int i) const
{
    const int d = depth(i);
    for (int k = i + 1; k < layerCount() && depth(k) >= d; ++k)
        if (depth(k) == d) return k;
    return -1;
}

int Document::siblingBelow(int i) const
{
    const int s = subtreeStart(i);
    return s > 0 && depth(s - 1) == depth(i) ? s - 1 : -1;
}

Document::ClipGroup Document::clipGroupOf(int i) const
{
    ClipGroup g;
    int base = i;
    while (base >= 0 && layers_[static_cast<size_t>(base)].clipped) base = siblingBelow(base);
    if (base < 0) return g;
    g.wasClipped = base != i;
    g.members.push_back(layers_[static_cast<size_t>(base)].uid);
    for (int k = siblingAbove(base); k >= 0 && layers_[static_cast<size_t>(k)].clipped; k = siblingAbove(k))
        g.members.push_back(layers_[static_cast<size_t>(k)].uid);
    return g;
}

void Document::settleClipped(int i, const ClipGroup& before)
{
    const auto in = [&](int k) { return std::find(before.members.begin(), before.members.end(), layers_[static_cast<size_t>(k)].uid) != before.members.end(); };
    if (i >= 0) {
        Layer& l = layers_[static_cast<size_t>(i)];
        const int above = siblingAbove(i), below = siblingBelow(i);
        const bool joins = above >= 0 && layers_[static_cast<size_t>(above)].clipped;
        const bool stays = before.wasClipped && below >= 0 && (layers_[static_cast<size_t>(below)].clipped || in(below));
        l.clipped = !l.background && !l.filterLayer && (joins || stays);
    }
    // La base est partie : ceux qui lui étaient écrêtés sont libérés
    if (!before.members.empty() && !before.wasClipped)
        for (int k = 0; k < layerCount(); ++k)
            if (k != i && in(k)) layers_[static_cast<size_t>(k)].clipped = false;
    // Toute la suite écrêtée du bas d'un groupe, sans rien dessous
    std::vector<char> freed(layers_.size(), 0);
    for (int k = 0; k < layerCount(); ++k) {
        Layer& l = layers_[static_cast<size_t>(k)];
        if (!l.clipped) continue;
        const int below = siblingBelow(k);
        if (below >= 0 && !freed[static_cast<size_t>(below)]) continue;
        l.clipped = false;
        freed[static_cast<size_t>(k)] = 1;
    }
}

// La portée des effets de ces calques : ceux d'un groupe s'ajoutent à ceux de ses calques
static int nestedEffectsMargin(const std::vector<Layer>& layers, size_t from, size_t to)
{
    int most = 0;
    std::vector<int> above; // la portée des groupes qui contiennent le calque, par profondeur
    for (size_t k = to; k-- > from;) {
        const Layer& l = layers[k];
        const auto depth = static_cast<size_t>(std::max(l.depth, 0));
        above.resize(depth + 1, 0);
        above[depth] = (depth ? above[depth - 1] : 0) + (l.style && l.style->active() ? effectsMargin(*l.style) : 0);
        most = std::max(most, above[depth]);
    }
    return most;
}

int Document::createStyleLayers(int i)
{
    if (i < 0 || i >= layerCount()) return 0;
    const Layer src = layers_[static_cast<size_t>(i)];
    if (!src.style || !src.style->enabled || src.group) return 0;
    std::vector<Effect> effects;
    for (const Effect& e : src.style->items)
        if (e.enabled) effects.push_back(e);
    if (effects.empty()) return 0;
    const int m = 2 * effectsMargin(*src.style);
    const Rect area{-m, -m, width() + 2 * m, height() + 2 * m};
    const auto below = [](const Effect& e) {
        switch (e.kind) {
        case FxKind::DropShadow:
        case FxKind::OuterGlow: return true;
        case FxKind::Stroke: return e.position == StrokePosition::Outside;
        case FxKind::BevelEmboss: return e.style == BevelStyle::OuterBevel || e.style == BevelStyle::Emboss || e.style == BevelStyle::PillowEmboss;
        default: return false;
        }
    };
    std::vector<Layer> under, over;
    std::vector<uint8_t> buf(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4);
    for (const Effect& e : effects) {
        // Le calque seul, son fond à 0 (ses pixels disparaissent, l'effet reste), l'effet en Normal à 100 %
        Document tmp(width(), height());
        tmp.light = light;
        tmp.color = color;
        tmp.addLayer("fx");
        Layer alone = src;
        alone.visible = true;
        alone.opacity = 255;
        alone.blend = BlendMode::Normal;
        alone.clipped = false;
        alone.background = false;
        alone.mask.reset();
        alone.fillOpacity = 0;
        alone.depth = 0;
        alone.selected = false;
        LayerStyle one;
        Effect e1 = e;
        e1.blend = BlendMode::Normal;
        e1.opacity = 1;
        if (e1.kind == FxKind::BevelEmboss) {
            e1.shadowBlend = BlendMode::Normal;
            e1.shadowOpacity = 1;
        }
        one.items = {e1};
        alone.style = std::make_shared<const LayerStyle>(std::move(one));
        tmp.layers_[0] = std::move(alone);
        Layer nl;
        nl.name = img::arg(img::arg(img::translate("core", "%1 de %2"), effectName(e.kind)), src.name);
        if (color.format.plainRgb8()) {
            std::fill(buf.begin(), buf.end(), uint8_t(0));
            tmp.compositeInto(-1, area, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
            nl.pixels.writeRect(area, buf.data(), static_cast<std::ptrdiff_t>(area.w) * 4);
            nl.pixels.pruneEmpty();
        } else {
            nl.pixels = tmp.nativePixels(area, false);
        }
        nl.blend = e.blend;
        nl.opacity = static_cast<uint8_t>(std::lround(std::clamp(e.opacity, 0.f, 1.f) * 255));
        nl.depth = src.depth;
        if (below(e)) {
            nl.clipped = src.clipped; // dans un masque d'écrêtage, il reste écrêté avec le calque
            under.push_back(std::move(nl));
        }
        else {
            nl.clipped = true;
            over.push_back(std::move(nl));
        }
    }
    const int n = static_cast<int>(under.size() + over.size());
    layers_[static_cast<size_t>(i)].style.reset();
    clearSelected();
    // Le premier effet de la liste est le plus haut dans la pile (Biseautage en haut, Ombre portée en bas)
    std::reverse(under.begin(), under.end());
    std::reverse(over.begin(), over.end());
    // Au-dessus d'abord (les index du dessous ne bougent pas), puis en dessous, sous le bloc du calque
    layers_.insert(layers_.begin() + i + 1, std::make_move_iterator(over.begin()), std::make_move_iterator(over.end()));
    const int start = subtreeStart(i);
    layers_.insert(layers_.begin() + start, std::make_move_iterator(under.begin()), std::make_move_iterator(under.end()));
    active_ = i + static_cast<int>(under.size());
    return n;
}

bool Document::canClip(int i) const
{
    if (i < 0 || i >= layerCount() || layer(i).background || layer(i).filterLayer) return false;
    const auto siblings = childrenOf(parentOf(i));
    return !siblings.empty() && siblings.front() != i;
}

bool Document::setClipped(int i, bool on)
{
    if (on ? !canClip(i) : (i < 0 || i >= layerCount() || !layers_[static_cast<size_t>(i)].clipped)) return false;
    if (on) {
        layers_[static_cast<size_t>(i)].clipped = true;
        return true;
    }
    const auto siblings = childrenOf(parentOf(i));
    bool after = false;
    for (int k : siblings) {
        if (k == i) after = true;
        if (!after) continue;
        if (k != i && !layers_[static_cast<size_t>(k)].clipped) break;
        layers_[static_cast<size_t>(k)].clipped = false;
    }
    return true;
}

int Document::addGroup(std::string name, bool below)
{
    Layer g;
    g.name = std::move(name);
    g.group = true;
    g.blend = BlendMode::PassThrough;
    return below ? insertLayerBelow(std::move(g)) : insertNewLayer(std::move(g), ClosedBoard);
}

int Document::insertLayerBelow(Layer l)
{
    int at = activeOrNone();
    for (int p = at; p >= 0; p = parentOf(p))
        if (layers_[static_cast<size_t>(p)].frame) at = p; // l'image d'un cadre reste seule : sous le cadre
    if (at < 0 || layers_[static_cast<size_t>(at)].background) return insertNewLayer(std::move(l));
    l.depth = depth(at);
    at = subtreeStart(at);
    clearSelected();
    layers_.insert(layers_.begin() + at, std::move(l));
    active_ = at;
    settleClipped(at, {});
    return at;
}

bool Document::removeLayer(int i)
{
    if (i < 0 || i >= layerCount()) return false;
    const int s = subtreeStart(i);
    if (i - s + 1 >= layerCount()) return false; // il reste toujours un calque
    const ClipGroup before = clipGroupOf(i);
    layers_.erase(layers_.begin() + s, layers_.begin() + i + 1);
    // Le calque qui était au-dessus du bloc devient actif (ou le plus haut s'il n'y en avait pas)
    active_ = std::clamp(s, 0, layerCount() - 1);
    clearSelected();
    settleClipped(-1, before);
    return true;
}

int Document::duplicateLayer(int i)
{
    if (i < 0 || i >= layerCount()) return -1;
    const int s = subtreeStart(i);
    clearSelected();
    std::vector<Layer> copy(layers_.begin() + s, layers_.begin() + i + 1);
    std::unordered_map<uint64_t, uint64_t> ids;
    for (Layer& l : copy) {
        l.background = false; // la copie de l'arrière-plan est un calque ordinaire
        const uint64_t uid = newLayerUid();
        ids.try_emplace(l.uid, uid);
        l.uid = uid;
    }
    remapDisplaceLinks(copy, ids);
    isolatePropertyLinks(copy, layers_);
    const int at = copy.back().filterLayer ? aboveClipping(layers_, i + 1, depth(i)) : i + 1;
    layers_.insert(layers_.begin() + at, copy.begin(), copy.end());
    active_ = at + (i - s);
    return active_;
}

Document::Placing Document::placeBlocks(std::vector<int> tops, int at, int newDepth)
{
    const int n = layerCount();
    if (tops.empty() || at < 0 || at > n || newDepth < 0) return Placing::Refused;
    std::sort(tops.begin(), tops.end());
    std::vector<int> shift(static_cast<size_t>(n), 0);
    std::vector<char> moved(static_cast<size_t>(n), 0);
    for (const int top : tops) {
        if (top < 0 || top >= n) return Placing::Refused;
        const int s = subtreeStart(top);
        if (at > s && at <= top) return Placing::Refused; // dans son propre contenu
        for (int k = s; k <= top; ++k) {
            if (moved[static_cast<size_t>(k)]) return Placing::Refused; // blocs imbriqués
            moved[static_cast<size_t>(k)] = 1;
            shift[static_cast<size_t>(k)] = newDepth - depth(top);
        }
    }
    const std::vector<Layer> before = layers_;
    const int activeBefore = active_;
    std::vector<Layer> block, rest;
    int restAt = 0, activeAt = -1;
    bool activeMoved = false;
    for (int k = 0; k < n; ++k) {
        Layer l = layers_[static_cast<size_t>(k)];
        if (moved[static_cast<size_t>(k)]) {
            if (k == active_) activeAt = static_cast<int>(block.size()), activeMoved = true;
            l.depth += shift[static_cast<size_t>(k)];
            block.push_back(std::move(l));
        } else {
            if (k == active_) activeAt = static_cast<int>(rest.size());
            if (k < at) ++restAt;
            rest.push_back(std::move(l));
        }
    }
    const int count = static_cast<int>(block.size());
    rest.insert(rest.begin() + restAt, std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
    bool same = true;
    for (int k = 0; k < n && same; ++k)
        same = rest[static_cast<size_t>(k)].uid == layers_[static_cast<size_t>(k)].uid && rest[static_cast<size_t>(k)].depth == layers_[static_cast<size_t>(k)].depth;
    if (same) return Placing::Same;
    layers_ = std::move(rest);
    if (!validTree()) {
        layers_ = before;
        active_ = activeBefore;
        return Placing::Refused;
    }
    active_ = activeMoved ? restAt + activeAt : activeAt >= restAt ? activeAt + count : activeAt;
    return Placing::Moved;
}

bool Document::moveBlocks(std::vector<int> tops, int at, int newDepth)
{
    std::sort(tops.begin(), tops.end());
    std::vector<uint64_t> uids;
    for (const int top : tops) {
        if (top < 0 || top >= layerCount()) return false;
        uids.push_back(layers_[static_cast<size_t>(top)].uid);
    }
    const MovingClips before = movingClips(uids);
    if (placeBlocks(tops, at, newDepth) != Placing::Moved) return false;
    settleMoved(uids, before);
    return true;
}

int Document::indexOfUid(uint64_t uid) const
{
    for (int i = 0; i < layerCount(); ++i)
        if (layers_[static_cast<size_t>(i)].uid == uid) return i;
    return -1;
}

Document::MovingClips Document::movingClips(const std::vector<uint64_t>& moving) const
{
    const auto among = [&](uint64_t uid) { return std::find(moving.begin(), moving.end(), uid) != moving.end(); };
    MovingClips out{.moving = moving, .clipped = {}, .left = {}, .groups = {}};
    for (const uint64_t uid : moving) {
        const int i = indexOfUid(uid);
        if (i < 0) continue;
        if (layers_[static_cast<size_t>(i)].clipped) out.clipped.push_back(uid);
        ClipGroup g = clipGroupOf(i);
        if (g.members.size() < 2) continue;
        if (!g.wasClipped)
            for (const uint64_t m : g.members)
                if (!among(m)) out.left.push_back(m);
        out.groups.emplace_back(uid, std::move(g.members));
    }
    return out;
}

// Un calque filtre posé dans un groupe d'écrêtage passe au-dessus de lui, avec les calques posés juste au-dessus du
// filtre : le bloc garde son ordre. Rend ceux qui l'ont suivi, du bas vers le haut
std::vector<uint64_t> Document::liftPastClipped(uint64_t uid, const std::vector<uint64_t>& placed)
{
    const int i = indexOfUid(uid);
    if (i < 0) return {};
    std::vector<uint64_t> with;
    int last = i; // le haut du bloc
    for (int k = siblingAbove(i); k >= 0; k = siblingAbove(k)) {
        const uint64_t u = layers_[static_cast<size_t>(k)].uid;
        if (std::find(placed.begin(), placed.end(), u) == placed.end()) break;
        with.push_back(u);
        last = k;
    }
    const auto clippedAbove = [&](int from) {
        int top = from;
        for (int k = siblingAbove(from); k >= 0 && layers_[static_cast<size_t>(k)].clipped; k = siblingAbove(k)) top = k;
        return top;
    };
    const auto rotate = [&](int top, int over) {
        std::rotate(layers_.begin() + subtreeStart(i), layers_.begin() + top + 1, layers_.begin() + over + 1);
    };
    if (const int over = clippedAbove(last); over > last) {
        rotate(last, over);
        return with;
    }
    if (const int over = clippedAbove(i); over > i) rotate(i, over);
    return {};
}

void Document::settleMoved(const std::vector<uint64_t>& placed, const MovingClips& before)
{
    const auto has = [](const std::vector<uint64_t>& v, uint64_t uid) { return std::find(v.begin(), v.end(), uid) != v.end(); };
    const auto groupOf = [&](uint64_t uid) -> const std::vector<uint64_t>& {
        static const std::vector<uint64_t> none;
        for (const auto& [u, g] : before.groups)
            if (u == uid) return g;
        return none;
    };
    const auto at = [&](uint64_t uid) -> Layer& { return layers_[static_cast<size_t>(indexOfUid(uid))]; };
    // Le calque juste au-dessus est écrêté et ne voyage pas avec son groupe : le calque posé y entre
    const auto joins = [&](uint64_t uid) {
        const int above = siblingAbove(indexOfUid(uid));
        if (above < 0 || !layers_[static_cast<size_t>(above)].clipped) return false;
        const uint64_t u = layers_[static_cast<size_t>(above)].uid;
        return !(has(before.moving, u) && has(groupOf(uid), u));
    };
    // Un calque écrêté le reste s'il est encore posé sur un groupe d'écrêtage
    const auto stays = [&](uint64_t uid) {
        const int below = siblingBelow(indexOfUid(uid));
        if (!has(before.clipped, uid) || below < 0) return false;
        const Layer& b = layers_[static_cast<size_t>(below)];
        return b.clipped || has(groupOf(uid), b.uid);
    };
    const uint64_t activeUid = layers_.empty() ? 0 : layers_[static_cast<size_t>(active_.index)].uid;
    const bool none = active_.none;
    std::vector<uint64_t> order, arrived;
    for (const Layer& l : layers_) {
        if (!has(placed, l.uid)) continue;
        order.push_back(l.uid);
        if (l.clipped) arrived.push_back(l.uid);
    }
    for (auto it = order.rbegin(); it != order.rend(); ++it) { // du haut vers le bas
        const uint64_t uid = *it;
        const bool in = joins(uid);
        if (!at(uid).filterLayer) {
            const bool clip = (in || stays(uid)) && !at(uid).background;
            at(uid).clipped = clip;
            continue;
        }
        if (in) {
            const std::vector<uint64_t> lifted = liftPastClipped(uid, placed);
            for (const uint64_t u : lifted) at(u).clipped = has(arrived, u);
            for (auto k = lifted.rbegin(); k != lifted.rend(); ++k) {
                const bool clip = !at(*k).filterLayer && !at(*k).background && (joins(*k) || stays(*k));
                at(*k).clipped = clip;
            }
        }
        at(uid).clipped = false;
    }
    for (Layer& l : layers_)
        if (has(before.left, l.uid) && !has(placed, l.uid)) l.clipped = false;
    settleClipped(-1, {}); // une suite écrêtée sans rien dessous
    if (const int i = indexOfUid(activeUid); i >= 0) active_ = i;
    active_.none = none;
}

namespace {
constexpr int kToFront = std::numeric_limits<int>::max(), kToBack = std::numeric_limits<int>::min();
}

// Le Fond reste en bas, les plans de travail et les cadres gardent leurs calques : avec l'un d'eux, le calque actif bouge
// seul (PhotoCraft moves_as_block)
static bool movesAsBlock(const Document& d, const std::vector<int>& blocks)
{
    if (blocks.size() < 2) return false;
    const auto within = [&](int i, auto&& is) {
        for (int p = d.parentOf(i); p >= 0; p = d.parentOf(p))
            if (is(d.layer(p))) return p;
        return -1;
    };
    int board = -2;
    for (const int i : d.selectedLayers()) {
        const Layer& l = d.layer(i);
        if (l.background || l.artboard || within(i, [](const Layer& p) { return p.frame; }) >= 0) return false;
        const int mine = within(i, [](const Layer& p) { return p.artboard.has_value(); });
        if (board == -2) board = mine;
        else if (board != mine) return false;
    }
    return true;
}

// Le plus petit groupe qui tient tous ces calques, -1 : le document
static int commonGroup(const Document& d, const std::vector<int>& blocks)
{
    for (int g = d.parentOf(blocks.front()); g >= 0; g = d.parentOf(g))
        if (std::all_of(blocks.begin(), blocks.end(), [&](int i) { return i < g && i >= d.subtreeStart(g); })) return g;
    return -1;
}

bool Document::canArrange(int delta) const
{
    if (!hasActive() || delta == 0) return false;
    const std::vector<int> blocks = selectedBlocks();
    if (!movesAsBlock(*this, blocks)) {
        Document d = *this;
        return d.arrangeOne(blocks.size() == 1 ? blocks.front() : active_.index, delta);
    }
    if (delta == 1) return oneRowSlot(blocks, true).kind == RowSlot::Kind::To;
    if (delta == -1) return oneRowSlot(blocks, false).kind != RowSlot::Kind::Refused || !gathered(blocks);
    if (delta != kToBack) return true;
    const int g = commonGroup(*this, blocks), floor = g >= 0 ? subtreeStart(g) : !layers_.empty() && layers_.front().background;
    return std::none_of(blocks.begin(), blocks.end(), [&](int i) { return subtreeStart(i) == floor; });
}

// Le calque actif, ou le groupe choisi avec lui, seul ; le calque actif le reste
bool Document::arrangeOne(int i, int delta)
{
    const uint64_t uid = layers_[static_cast<size_t>(active_.index)].uid;
    if (!(delta == kToFront || delta == kToBack ? moveLayerToEdge(i, delta > 0) : stepLayer(i, delta))) return false;
    active_.index = indexOfUid(uid);
    return true;
}

bool Document::arrange(int delta)
{
    if (!hasActive() || delta == 0) return false;
    const std::vector<int> blocks = selectedBlocks();
    if (!movesAsBlock(*this, blocks)) return arrangeOne(blocks.size() == 1 ? blocks.front() : active_.index, delta); // un groupe emporte ses calques choisis
    if (!canArrange(delta)) return false;
    int at, d;
    if (delta == kToFront || delta == kToBack) {
        const int g = commonGroup(*this, blocks);
        d = g >= 0 ? depth(g) + 1 : 0;
        at = delta > 0 ? (g >= 0 ? g : layerCount()) : g >= 0 ? subtreeStart(g) : layers_.front().background;
    } else { // le premier dans ce sens mène ; en bas, s'il ne peut plus avancer il reste, et les autres viennent à lui
        const RowSlot slot = oneRowSlot(blocks, delta > 0);
        const bool moves = slot.kind == RowSlot::Kind::To;
        d = moves ? slot.depth : depth(blocks.front());
        at = moves ? slot.at : subtreeStart(blocks.front());
    }
    const Document old = *this;
    std::vector<uint64_t> uids;
    for (const int i : blocks) uids.push_back(layers_[static_cast<size_t>(i)].uid);
    const Placing placing = placeBlocks(blocks, at, d);
    if (placing != Placing::Moved) return placing == Placing::Same;
    // Ceux qui ont quitté leur place : tous sauf les premiers, déjà au bout
    const auto place = [&](const Document& doc, uint64_t uid) {
        const int i = doc.indexOfUid(uid), p = doc.parentOf(i), n = delta > 0 ? doc.siblingAbove(i) : doc.siblingBelow(i);
        return std::pair(p >= 0 ? doc.layer(p).uid : 0, n >= 0 ? doc.layer(n).uid : 0);
    };
    std::vector<uint64_t> moved = uids;
    if (delta > 0) std::reverse(moved.begin(), moved.end());
    moved.erase(moved.begin(), std::find_if(moved.begin(), moved.end(), [&](uint64_t u) { return place(old, u) != place(*this, u); }));
    if (moved.empty()) return true;
    MovingClips before = old.movingClips(uids);
    const std::vector<uint64_t> lost = old.movingClips(moved).left;
    std::erase_if(before.left, [&](uint64_t u) { return std::find(lost.begin(), lost.end(), u) == lost.end(); });
    // Au-dessus d'un filtre du bloc, un calque écrêté est libéré, sauf posé sur un calque de son ancien groupe
    bool aboveFilter = false;
    for (size_t k = 1; k < uids.size(); ++k) {
        aboveFilter |= layers_[static_cast<size_t>(indexOfUid(uids[k - 1]))].filterLayer != nullptr;
        if (!aboveFilter) continue;
        const std::vector<uint64_t> members = old.clipGroupOf(old.indexOfUid(uids[k])).members;
        if (members.size() > 1 && std::find(members.begin(), members.end(), uids[k - 1]) != members.end()) continue;
        layers_[static_cast<size_t>(indexOfUid(uids[k]))].clipped = false;
        std::erase(before.clipped, uids[k]);
    }
    settleMoved(moved, before);
    return true;
}

bool Document::moveLayer(int from, int to)
{
    if (from < 0 || from >= layerCount() || to < 0 || to >= layerCount() || from == to) return false;
    const int count = from - subtreeStart(from) + 1;
    return moveSubtree(from, std::min(to, layerCount() - count), depth(from)) >= 0;
}

int Document::moveSubtree(int i, int at, int newDepth)
{
    if (i < 0 || i >= layerCount()) return -1;
    const ClipGroup before = clipGroupOf(i);
    const int to = moveBlock(i, at, newDepth);
    if (to >= 0) settleClipped(to, before);
    return to;
}

int Document::moveBlock(int i, int at, int newDepth)
{
    if (i < 0 || i >= layerCount() || newDepth < 0) return -1;
    const int s = subtreeStart(i), count = i - s + 1;
    if (at < 0 || at > layerCount() - count) return -1;
    if (at == s && newDepth == depth(i)) return -1; // rien ne change
    std::vector<Layer> before = layers_;
    std::vector<Layer> block(std::make_move_iterator(layers_.begin() + s), std::make_move_iterator(layers_.begin() + i + 1));
    layers_.erase(layers_.begin() + s, layers_.begin() + i + 1);
    if (block.back().filterLayer) {
        at = aboveClipping(layers_, at, newDepth);
        if (at == s && newDepth == block.back().depth) {
            layers_ = std::move(before);
            return -1;
        }
    }
    const int shift = newDepth - block.back().depth;
    for (Layer& l : block) l.depth += shift;
    layers_.insert(layers_.begin() + at, std::make_move_iterator(block.begin()), std::make_move_iterator(block.end()));
    if (!validTree()) {
        layers_ = std::move(before);
        return -1;
    }
    active_ = at + count - 1;
    return active_;
}

// Une rangée visible du panneau plus loin (PhotoCraft #27087) : dans un groupe ou un plan de travail ouvert par le bord proche, hors du
// sien au bout. Un groupe fermé est une seule rangée, comme un cadre, ou tout groupe pour un plan de travail. Le Fond reste
// en bas et un cadre garde son image.
Document::RowSlot Document::oneRowSlot(const std::vector<int>& blocks, bool up) const
{
    using Kind = RowSlot::Kind;
    if (blocks.empty()) return {};
    const int i = up ? blocks.back() : blocks.front();
    const auto at = [&](int k) -> const Layer& { return layers_[static_cast<size_t>(k)]; };
    const bool filter = std::ranges::any_of(blocks, [&](int k) { return at(k).filterLayer != nullptr; });
    // Vers le bas, un calque filtre passe tout le groupe d'écrêtage où il tomberait ; refusé quand la base est le Fond
    const auto belowClipping = [&](int row) -> std::optional<RowSlot> {
        if (!at(row).clipped) return std::nullopt;
        int base = row;
        while (base >= 0 && at(base).clipped) base = siblingBelow(base);
        if (base < 0 || at(base).background) return RowSlot{Kind::Refused};
        return RowSlot{Kind::To, subtreeStart(base), depth(base)};
    };
    const int d = depth(i), row = up ? siblingAbove(i) : siblingBelow(i);
    if (row < 0) {
        const int group = parentOf(i);
        if (group < 0) return {};
        for (int g = group; g >= 0; g = parentOf(g))
            if (at(g).frame) return {};
        if (!up && filter)
            if (const auto slot = belowClipping(group)) return *slot;
        return {Kind::To, up ? group + 1 : subtreeStart(group), d - 1};
    }
    if (at(row).background) return {};
    if (at(row).group && at(row).expanded && !at(row).frame && !at(i).artboard) return {Kind::To, up ? subtreeStart(row) : row, d + 1};
    if (!up && filter && (!at(i).filterLayer || gathered(blocks)))
        if (const auto slot = belowClipping(row)) return *slot;
    return {Kind::To, up ? row + 1 : subtreeStart(row), d};
}

bool Document::gathered(const std::vector<int>& blocks) const
{
    for (size_t k = 1; k < blocks.size(); ++k) {
        int next = siblingAbove(blocks[k - 1]);
        // Un calque filtre ne peut pas venir plus près que les calques écrêtés sur celui du dessous
        while (next >= 0 && next != blocks[k] && layers_[static_cast<size_t>(blocks[k])].filterLayer && layers_[static_cast<size_t>(next)].clipped)
            next = siblingAbove(next);
        if (next != blocks[k]) return false;
    }
    return true;
}

bool Document::stepLayer(int i, int delta)
{
    if (i < 0 || i >= layerCount() || delta == 0 || layers_[static_cast<size_t>(i)].background) return false;
    const RowSlot slot = oneRowSlot({i}, delta > 0);
    if (slot.kind != RowSlot::Kind::To) return false;
    return moveSubtree(i, slot.at > i ? slot.at - (i - subtreeStart(i) + 1) : slot.at, slot.depth) >= 0;
}

bool Document::moveLayerToEdge(int i, bool top)
{
    if (i < 0 || i >= layerCount()) return false;
    const int s = subtreeStart(i), count = i - s + 1;
    int holder = parentOf(i); // le groupe au bout duquel il va, -1 : le document
    if (holder >= 0 && !layer(holder).frame) {
        // Déjà au bout de son groupe, un calque passe au bout de celui qui l'entoure ; un groupe va tout de suite au bout du
        // document (PhotoCraft #27025). L'image d'un cadre y reste.
        const bool atEnd = top ? holder - 1 == i : subtreeStart(holder) == s;
        if (layer(i).group && !layer(i).frame) holder = -1;
        else if (atEnd) holder = parentOf(holder);
    }
    const int d = holder >= 0 ? depth(holder) + 1 : 0;
    if (top) {
        const int highest = holder >= 0 ? holder - 1 : layerCount() - 1; // sommet du calque le plus haut
        return (highest != i || d != depth(i)) && moveSubtree(i, highest - count + 1, d) >= 0;
    }
    const int lowest = holder >= 0 ? subtreeStart(holder) : 0; // bas du calque le plus bas
    return (lowest != s || d != depth(i)) && moveSubtree(i, holder < 0 && layers_.front().background ? 1 : lowest, d) >= 0;
}

bool Document::selectedShareParent() const
{
    const std::vector<int> all = selectedLayers();
    return std::ranges::all_of(all, [&](int i) { return parentOf(i) == parentOf(all.front()); });
}

bool Document::reverseSelected()
{
    std::vector<int> tops;
    for (int i : selectedBlocks())
        if (!layers_[static_cast<size_t>(i)].background) tops.push_back(i);
    if (tops.size() < 2 || !selectedShareParent()) return false;
    const uint64_t activeUid = layers_[static_cast<size_t>(active_.index)].uid;
    const bool none = active_.none;
    struct Slot {
        int start, end; // [start, end] dans la pile
    };
    std::vector<Slot> slots;
    for (int t : tops) slots.push_back({subtreeStart(t), t});
    std::vector<std::vector<Layer>> contents;
    for (const Slot& s : slots) contents.emplace_back(layers_.begin() + s.start, layers_.begin() + s.end + 1);
    std::vector<Layer> out;
    out.reserve(layers_.size());
    size_t k = 0;
    for (int i = 0; i < layerCount();) {
        if (k < slots.size() && i == slots[k].start) {
            const std::vector<Layer>& c = contents[slots.size() - 1 - k];
            const int shift = layers_[static_cast<size_t>(slots[k].end)].depth - c.back().depth;
            for (Layer l : c) {
                l.depth += shift;
                out.push_back(std::move(l));
            }
            i = slots[k].end + 1;
            ++k;
            continue;
        }
        out.push_back(std::move(layers_[static_cast<size_t>(i)]));
        ++i;
    }
    layers_ = std::move(out);
    for (int i = 0; i < layerCount(); ++i)
        if (layers_[static_cast<size_t>(i)].uid == activeUid) active_.index = i;
    active_.none = none;
    return true;
}

int Document::parentOf(int i) const
{
    const int d = depth(i);
    if (d == 0) return -1;
    for (int k = i + 1; k < layerCount(); ++k)
        if (depth(k) < d) return k;
    return -1;
}

int Document::subtreeStart(int i) const
{
    if (!isGroup(i)) return i;
    int k = i - 1;
    while (k >= 0 && depth(k) > depth(i)) --k;
    return k + 1;
}

std::vector<int> Document::childrenOf(int group) const
{
    std::vector<int> kids;
    if (group < 0) {
        for (int k = 0; k < layerCount(); ++k)
            if (depth(k) == 0) kids.push_back(k);
        return kids;
    }
    const int d = depth(group);
    for (int k = group - 1; k >= 0 && depth(k) > d; --k)
        if (depth(k) == d + 1) kids.push_back(k);
    std::reverse(kids.begin(), kids.end());
    return kids;
}

bool Document::shown(int i) const
{
    for (int k = i; k >= 0; k = parentOf(k))
        if (!layers_[static_cast<size_t>(k)].visible) return false;
    return true;
}

void Document::hideLayersAbove(int i)
{
    if (i < 0 || i >= layerCount()) return;
    // Dans la pile à plat, chaque groupe vient après ses enfants. Sauter ses parents
    // successifs pour conserver notamment leur opacité, leur masque et leur mode de fusion.
    int parent = parentOf(i);
    for (int k = i + 1; k < layerCount(); ++k) {
        if (k == parent) parent = parentOf(k);
        else layers_[static_cast<size_t>(k)].visible = false;
    }
}

std::vector<uint64_t> Document::hideBeside(uint64_t active, const Document& known)
{
    std::vector<uint64_t> hidden;
    int at = -1;
    for (int k = 0; k < layerCount() && at < 0; ++k)
        if (layers_[static_cast<size_t>(k)].uid == active) at = k;
    if (at < 0) return hidden;
    std::unordered_set<uint64_t> ids;
    for (int k = 0; k < known.layerCount(); ++k) ids.insert(known.layer(k).uid);
    for (int i = at; i >= 0; i = parentOf(i)) {
        int base = i;
        while (base >= 0 && layers_[static_cast<size_t>(base)].clipped) base = siblingBelow(base);
        for (const int k : childrenOf(parentOf(i))) {
            Layer& l = layers_[static_cast<size_t>(k)];
            if (k == i || k == base || !l.visible || !ids.contains(l.uid)) continue;
            l.visible = false;
            hidden.push_back(l.uid);
        }
    }
    return hidden;
}

void Document::isolateLayer(int i)
{
    if (i < 0 || i >= layerCount()) return;
    hideLayersAbove(i);
    for (int k = subtreeStart(i) - 1; k >= 0; --k) layers_[static_cast<size_t>(k)].visible = false;
    for (int k = i; k >= 0; k = parentOf(k)) layers_[static_cast<size_t>(k)].visible = true;
}

bool Document::isolateClipping(int i)
{
    if (i < 0 || i >= layerCount()) return false;
    const std::vector<int> kids = childrenOf(parentOf(i));
    const int at = static_cast<int>(std::ranges::find(kids, i) - kids.begin());
    const auto clipped = [&](int k) { return layers_[static_cast<size_t>(kids[static_cast<size_t>(k)])].clipped; };
    int base = at, end = at + 1;
    while (base > 0 && clipped(base)) --base;
    while (end < static_cast<int>(kids.size()) && clipped(end)) ++end;
    if (clipped(base) || end == base + 1) return false;
    const int bottom = kids[static_cast<size_t>(base)], top = kids[static_cast<size_t>(end - 1)];
    std::vector<bool> shown;
    for (int k = subtreeStart(bottom); k <= top; ++k) shown.push_back(layers_[static_cast<size_t>(k)].visible);
    isolateLayer(top);
    for (int k = subtreeStart(bottom); k <= top; ++k) layers_[static_cast<size_t>(k)].visible = shown[static_cast<size_t>(k - subtreeStart(bottom))];
    Layer& b = layers_[static_cast<size_t>(bottom)];
    b.visible = true;
    layers_[static_cast<size_t>(i)].visible = true; // le calque exporté se voit, même masqué (PhotoCraft #15040)
    b.blend = b.group ? BlendMode::PassThrough : BlendMode::Normal;
    return true;
}

int Document::groupLayers(int lo, int hi, std::string name)
{
    if (lo < 0 || hi >= layerCount() || lo > hi) return -1;
    // [lo, hi] doit être une suite de blocs frères entiers : on les parcourt du haut vers le bas
    const int d = depth(hi);
    int k = hi;
    while (k >= lo) {
        if (depth(k) != d) return -1;
        k = subtreeStart(k) - 1;
    }
    if (k != lo - 1) return -1; // le bloc du bas est coupé
    Layer g;
    g.name = std::move(name);
    g.group = true;
    g.blend = BlendMode::PassThrough;
    g.depth = d;
    for (int k = lo; k <= hi; ++k) ++layers_[static_cast<size_t>(k)].depth;
    layers_.insert(layers_.begin() + hi + 1, std::move(g));
    if (!validTree()) { // ne devrait pas arriver : on revient en arrière
        layers_.erase(layers_.begin() + hi + 1);
        for (int k = lo; k <= hi; ++k) --layers_[static_cast<size_t>(k)].depth;
        return -1;
    }
    active_ = hi + 1;
    return active_;
}

bool Document::ungroup(int g)
{
    if (g < 0 || g >= layerCount() || !isGroup(g)) return false;
    const int s = subtreeStart(g);
    for (int k = s; k < g; ++k) --layers_[static_cast<size_t>(k)].depth;
    layers_.erase(layers_.begin() + g);
    if (layers_.empty()) { // groupe vide, seul dans la pile : il laisse la place à un calque vide
        Layer l;
        l.name = img::translate("core", "Calque 1");
        layers_.push_back(std::move(l));
    }
    active_ = std::clamp(g - 1, 0, layerCount() - 1);
    return true;
}

bool Document::validTree() const
{
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (l.background && (i != 0 || l.depth != 0 || l.group)) return false;
        const int d = depth(i);
        if (d < 0) return false;
        if (d == 0) continue;
        const int p = parentOf(i);
        if (p < 0 || !isGroup(p) || depth(p) != d - 1) return false;
    }
    return true;
}

bool Document::canMergeDown(int i) const
{
    if (i < 0 || i >= layerCount()) return false;
    if (isGroup(i)) return true; // « Fusionner le groupe »
    // Un calque de réglage se fusionne dans un calque de pixels, pas dans un autre calque de réglage
    // Un calque de remplissage du dessous est d'abord pixellisé
    if (i == 0) return false;
    const Layer& down = layers_[static_cast<size_t>(i - 1)];
    return (down.hasPixels() || down.fill) && depth(i - 1) == depth(i);
}

bool Document::mergeDownRefused(int i) const
{
    if (!canMergeDown(i) || isGroup(i)) return !canMergeDown(i);
    const Layer &up = layers_[static_cast<size_t>(i)], &down = layers_[static_cast<size_t>(i - 1)];
    return !up.visible || !down.visible || ((up.locks | down.locks) & LockAll) || (up.text && down.shape);
}

namespace {
Rect paintedBounds(const std::vector<Layer>& layers, Rect canvas);
}

bool Document::canMergeClipping(int i) const
{
    if (i < 0 || i >= layerCount()) return false;
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (!l.visible || l.clipped || l.group || l.adjustment || l.filterLayer || (l.vmask && !l.shape) || !l.advanced.isDefault()) return false;
    const int above = siblingAbove(i);
    return above >= 0 && layers_[static_cast<size_t>(above)].clipped;
}

// PhotoCraft, merge_clipping_mask : les pixels écrêtés se fondent dans ceux de la base et ce qui en dépasse est perdu. Le
// mode, l'opacité, le Fond, les effets, les verrous et la couleur de la base restent sur le résultat, son masque est
// appliqué ; l'image ne change pas. Les calques écrêtés masqués sont abandonnés
bool Document::mergeClipping(int i)
{
    if (!canMergeClipping(i)) return false;
    int last = i;
    for (int k = siblingAbove(i); k >= 0 && layers_[static_cast<size_t>(k)].clipped; k = siblingAbove(k)) last = k;
    std::vector<Layer> part(layers_.begin() + i, layers_.begin() + last + 1);
    const int d = depth(i);
    for (Layer& l : part) l.depth -= d;
    Layer& base = part.front();
    Layer merged;
    merged.uid = base.uid;
    merged.name = base.name;
    merged.depth = d;
    merged.blend = base.blend;
    merged.opacity = base.opacity;
    merged.fillOpacity = base.fillOpacity;
    merged.style = base.style;
    merged.locks = base.locks;
    merged.color = base.color;
    merged.link = base.link;
    merged.background = base.background;
    base.blend = BlendMode::Normal;
    base.opacity = base.fillOpacity = 255;
    base.style.reset();
    const Rect area = base.background ? bounds() : paintedBounds(part, bounds());
    merged.pixels = with(std::move(part)).nativePixels(area, false);
    layers_.erase(layers_.begin() + i, layers_.begin() + last + 1);
    layers_.insert(layers_.begin() + i, std::move(merged));
    clearSelected();
    active_ = i;
    return true;
}

Document Document::with(std::vector<Layer> layers) const
{
    Document d(w_, h_);
    d.color = color;
    d.light = light;
    d.layers_ = std::move(layers);
    d.active_ = 0;
    return d;
}

bool Document::layerPaintsAt(int i, int x, int y) const
{
    if (i < 0 || i >= layerCount() || !bounds().contains(x, y) || !shown(i) || !layer(i).opacity) return false;
    // Isoler le sous-arbre sans sa base d'écrêtage : celle-ci se teste séparément.
    std::vector<Layer> isolated(layers_.begin() + subtreeStart(i), layers_.begin() + i + 1);
    const int depth = isolated.back().depth;
    for (Layer& l : isolated) l.depth -= depth;
    isolated.back().clipped = false;
    const Document one = with(std::move(isolated));
    if (color.format.plainRgb8()) {
        uint8_t pixel[4]{};
        one.composite({x, y, 1, 1}, pixel, 4);
        return pixel[3] > 0;
    }
    float pixel[4]{};
    one.compositeNative({x, y, 1, 1}, pixel);
    return pixel[3] > 0;
}

namespace {

// Le cadre d'un contour, borné pour qu'une épaisseur ou un tracé démesurés d'un fichier abîmé restent des entiers
Rect strokeFrame(const std::array<double, 4>& box, const ShapeStroke& stroke)
{
    const double m = strokeReach(stroke);
    const auto at = [](double v) { return static_cast<int>(std::clamp(v, -1e8, 1e8)); };
    const int x = at(std::floor(box[0] - m)), y = at(std::floor(box[1] - m));
    return {x, y, at(std::ceil(box[2] + m)) - x, at(std::ceil(box[3] + m)) - y};
}

// Ce que peignent des calques, effets et contours compris, au-delà du document aussi
Rect paintedBounds(const std::vector<Layer>& layers, Rect canvas)
{
    Rect area;
    const int margin = nestedEffectsMargin(layers, 0, layers.size());
    for (const Layer& l : layers) {
        if (!l.visible) continue;
        if (l.artboard) area = area.united(l.artboard->rect);
        if (l.stroke && l.vmask)
            if (const auto b = l.vmask->path.controlBounds()) area = area.united(strokeFrame(*b, *l.stroke));
        if (l.filterLayer) area = area.united(canvas);
        else if (!l.group && !l.adjustment) area = area.united(l.fill ? canvas : l.bounds());
    }
    return area.empty() ? area : Rect{area.x - margin, area.y - margin, area.w + 2 * margin, area.h + 2 * margin};
}

} // namespace

// Fusion vers le bas d'un document qui n'est pas en RVB 8 bits (PhotoCraft, merge_down et merged_group) : les calques
// passent par le compositeur natif ; le style du calque du dessous reste appliqué au résultat
bool Document::mergeDownNative(int i)
{
    const bool group = isGroup(i);
    const int from = group ? subtreeStart(i) : i - 1;
    std::vector<Layer> part(layers_.begin() + from, layers_.begin() + i + 1);
    const int d = depth(i);
    for (Layer& l : part) l.depth -= d;
    Layer merged;
    Layer& base = group ? part.back() : part.front();
    merged.name = base.name;
    merged.depth = d;
    if (!group) merged.uid = base.uid; // le calque du bas reste, pour la Forme d'historique (PhotoCraft #17802)
    merged.visible = base.visible;
    merged.locks = base.locks;
    merged.color = base.color;
    merged.clipped = group ? base.clipped : base.clipped && part.back().clipped;
    merged.blend = base.blend == BlendMode::PassThrough ? BlendMode::Normal : base.blend;
    merged.background = base.background;
    merged.opacity = base.opacity;
    base.opacity = 255;
    if (group) {
        merged.mask = base.mask;
        base.mask.reset();
    } else {
        merged.fillOpacity = base.fillOpacity;
        base.fillOpacity = 255;
        merged.style = base.style;
        base.style.reset();
    }
    base.visible = true;
    base.clipped = false;
    if (group) base.blend = BlendMode::Normal;
    const Rect area = paintedBounds(part, bounds());
    merged.pixels = with(std::move(part)).nativePixels(merged.background ? area.intersected(bounds()) : area, false);
    layers_.erase(layers_.begin() + from, layers_.begin() + i + 1);
    layers_.insert(layers_.begin() + from, std::move(merged));
    active_ = from;
    return true;
}

bool Document::mergeDown(int i)
{
    if (!canMergeDown(i)) return false;
    // Les courbes de fusion agissent sur le résultat d'une fusion : elle passe par le compositeur
    const auto curved = [&](int k) { return layers_[static_cast<size_t>(k)].advanced.curves.active(color.format.mode); };
    if (!color.format.plainRgb8() || filterMargin() >= 0 || curved(i) || (!isGroup(i) && curved(i - 1))) return mergeDownNative(i);
    if (isGroup(i)) {
        // Le groupe devient un calque : son contenu fusionné (comme un groupe isolé), avec son masque
        const int s = subtreeStart(i);
        const Layer& g = layers_[static_cast<size_t>(i)];
        Layer merged;
        merged.name = g.name;
        merged.depth = g.depth;
        merged.visible = g.visible;
        merged.opacity = g.opacity;
        merged.blend = g.blend == BlendMode::PassThrough ? BlendMode::Normal : g.blend;
        merged.mask = g.mask;
        Rect area;
        for (int k = s; k < i; ++k)
            if (!isGroup(k)) area = area.united(layers_[static_cast<size_t>(k)].bounds());
        std::vector<uint8_t> buf(static_cast<size_t>(kTile) * kTile * 4);
        for (int y = area.y; y < area.bottom(); y += kTile)
            for (int x = area.x; x < area.right(); x += kTile) {
                const Rect part = Rect{x, y, kTile, kTile}.intersected(area);
                std::fill(buf.begin(), buf.end(), 0);
                compositeInto(i, part, buf.data(), kTile * 4);
                merged.pixels.writeRect(part, buf.data(), kTile * 4);
            }
        merged.pixels.pruneEmpty();
        layers_.erase(layers_.begin() + s, layers_.begin() + i + 1);
        layers_.insert(layers_.begin() + s, std::move(merged));
        active_ = s;
        return true;
    }
    if (layers_[static_cast<size_t>(i)].adjustment) {
        // Le réglage appliqué aux pixels du calque du dessous, dosé comme dans la fusion du document
        const Layer up = layers_[static_cast<size_t>(i)];
        Layer& down = layers_[static_cast<size_t>(i - 1)];
        if (down.fill) rasterizeFill(down, bounds());
        down.text.reset();
        down.video.reset();
        down.smart.reset(); // le résultat est un calque de pixels
        down.shared = {};
        applyLayerMask(down, bounds());
        applyVectorMask(down);
        if (up.visible && up.opacity > 0) {
            std::vector<uint8_t> buf(static_cast<size_t>(kTile) * kTile * 4);
            std::vector<uint64_t> keys;
            for (const auto& [key, t] : down.pixels.tiles()) keys.push_back(key);
            for (uint64_t key : keys) {
                const Rect tile{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile};
                down.pixels.readRect(tile, buf.data(), kTile * 4);
                applyAdjustmentLayer(up, tile.translated(down.x, down.y), buf.data(), kTile * 4, bounds());
                down.pixels.writeRect(tile, buf.data(), kTile * 4);
            }
        }
        layers_.erase(layers_.begin() + i);
        active_ = i - 1;
        return true;
    }
    // Les masques des deux calques sont appliqués avant la fusion (un masque désactivé est abandonné)
    Layer up = layers_[static_cast<size_t>(i)];
    if (up.fill) rasterizeFill(up, bounds());
    if (layers_[static_cast<size_t>(i - 1)].fill) rasterizeFill(layers_[static_cast<size_t>(i - 1)], bounds());
    Layer& down = layers_[static_cast<size_t>(i - 1)];
    applyLayerMask(up, bounds());
    applyLayerMask(down, bounds());
    applyVectorMask(up);
    applyVectorMask(down);
    down.text.reset(); // le résultat est un calque de pixels
    down.smart.reset();
    down.video.reset();
    down.shared = {};
    if (up.visible) {
        // Chaque tuile du calque du haut, ligne par ligne, dans les tuiles du calque du bas (les deux
        // calques n'ont pas forcément la même position).
        const int dx = up.x - down.x, dy = up.y - down.y;
        const float gamma = textGamma(up);
        for (const auto& [key, src] : up.pixels.tiles()) {
            const int left = tileKeyX(key) * kTile + dx, top = tileKeyY(key) * kTile + dy; // dans le calque du bas
            for (int tx = floorDiv(left, kTile); tx <= floorDiv(left + kTile - 1, kTile); ++tx) {
                for (int ty = floorDiv(top, kTile); ty <= floorDiv(top + kTile - 1, kTile); ++ty) {
                    const Rect part = Rect{left, top, kTile, kTile}.intersected({tx * kTile, ty * kTile, kTile, kTile});
                    if (part.empty()) continue;
                    Tile& dst = down.pixels.writable(tx, ty);
                    for (int y = part.y; y < part.bottom(); ++y)
                        blendTextRow(dst.at(part.x - tx * kTile, y - ty * kTile), src->at(part.x - left, y - top), part.w, up.opacity, up.fillOpacity, up.blend,
                                     part.x + down.x, y + down.y, gamma);
                }
            }
        }
    }
    layers_.erase(layers_.begin() + i);
    active_ = i - 1;
    return true;
}

void Document::flatten(std::string name, bool transparent)
{
    if (!layers_.empty() && layers_.front().background && layers_.front().visible) transparent = false; // rien ne transparaît
    // Ce qui dépasse du document est perdu, comme dans Photoshop.
    Layer flat;
    flat.name = std::move(name);
    if (!color.format.plainRgb8()) {
        flat.pixels = nativePixels(bounds(), !transparent);
        flat.background = !transparent;
        layers_.clear();
        layers_.push_back(std::move(flat));
        active_ = 0;
        return;
    }
    flat.pixels = visiblePixels(false);
    if (!transparent) fillBehind(flat, bounds(), {255, 255, 255, 255});
    flat.background = !transparent;
    layers_.clear();
    layers_.push_back(std::move(flat));
    active_ = 0;
}

TileBuffer Document::visiblePixels(bool background) const
{
    if (!color.format.plainRgb8()) {
        TileBuffer out = nativePixels(bounds(), background);
        out.pruneEmpty();
        return out;
    }
    // Chaque tuile dans son fil : Aplatir et Fusionner une image de 100 Mpx ne figent pas la fenêtre (PhotoCraft #32770)
    const int across = (w_ + kTile - 1) / kTile, down = (h_ + kTile - 1) / kTile;
    std::vector<std::shared_ptr<Tile>> tiles(static_cast<size_t>(across) * static_cast<size_t>(down));
    parallelFor(tiles.size(), [&](size_t i) {
        const int tx = static_cast<int>(i) % across, ty = static_cast<int>(i) / across;
        auto tile = std::make_shared<Tile>();
        composite(Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(bounds()), tile->px.data(), kTile * 4);
        if (std::ranges::any_of(tile->px, [](uint8_t v) { return v != 0; })) tiles[i] = std::move(tile);
    });
    TileBuffer out;
    for (size_t i = 0; i < tiles.size(); ++i)
        if (tiles[i]) out.setTile(static_cast<int>(i) % across, static_cast<int>(i) / across, std::move(tiles[i]));
    return out;
}

// Règle de PhotoCraft (is_empty_pixel_layer)
int Document::emptyPixelLayer() const
{
    const Layer* l = activeLayer();
    if (!l || l->background || l->group || !l->hasPixels() || l->text || l->smart || l->shape || l->frame || l->artboard || l->video) return -1;
    if (!l->visible || l->mask || l->vmask || l->clipped || (l->allLocks() & (LockAll | LockPixels | LockTransparency))) return -1;
    return contentBounds(*l).empty() ? active() : -1;
}

bool Document::stampVisible(std::string name)
{
    bool any = false;
    for (int i = 0; i < layerCount() && !any; ++i) any = shown(i) && !layers_[static_cast<size_t>(i)].group;
    if (!any) return false;
    TileBuffer image = visiblePixels(false);
    const int empty = emptyPixelLayer();
    const int at = empty >= 0 ? empty : addLayer(std::move(name), {}, Above);
    Layer& to = layer(at);
    to.x = to.y = 0;
    to.pixels = std::move(image);
    return true;
}

// PhotoCraft, stamp_down (#217, #6999) ; le résultat est celui de Fusionner avec le calque inférieur
Document::Stamp Document::stampDown(int i)
{
    const int below = i >= 0 && i < layerCount() ? siblingBelow(i) : -1;
    if (below < 0) return Stamp::NoneBelow;
    Layer& low = layers_[static_cast<size_t>(below)];
    if (low.group || !low.hasPixels() || low.text || low.smart || low.shape || low.fill || low.video || low.frame) return Stamp::NotPixels;
    if (low.pixelsLocked()) return Stamp::Locked;
    if (!layers_[static_cast<size_t>(i)].visible) return Stamp::Hidden;
    std::vector<Layer> part{low};
    part.insert(part.end(), layers_.begin() + subtreeStart(i), layers_.begin() + i + 1);
    const int d = depth(i);
    for (Layer& l : part) l.depth -= d;
    Layer& base = part.front();
    base.visible = true;
    base.clipped = false;
    base.opacity = base.fillOpacity = 255; // ils restent sur le résultat, comme son mode et ses effets
    base.style.reset();
    const Rect area = paintedBounds(part, bounds());
    low.pixels = with(std::move(part)).nativePixels(low.background ? area.intersected(bounds()) : area, false);
    low.x = low.y = 0;
    low.mask.reset();
    low.vmask.reset();
    low.advanced = {};
    low.shared = {};
    return Stamp::Done;
}

bool Document::mergedVisible() const
{
    int visible = 0, all = 0;
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (l.depth > 0) continue;
        ++all;
        if (l.visible) ++visible;
        if (l.visible && l.group) return false;
    }
    return visible == 1 && all > 1;
}

bool Document::mergeVisible()
{
    std::vector<int> leaves;
    for (int i = 0; i < layerCount(); ++i)
        if (shown(i) && !layers_[static_cast<size_t>(i)].group) leaves.push_back(i);
    if (leaves.size() < 2) return false;
    const int lowest = leaves.front();
    const Layer& base = layers_[static_cast<size_t>(lowest)];
    // Sans arrière-plan, le résultat prend le nom et la place du calque actif affiché (d'un groupe, la place du groupe) ; du plus
    // haut si rien n'est actif ou s'il fait partie de plusieurs choisis ; sinon du plus bas (PhotoCraft #30582)
    int place = lowest;
    std::string name = base.name;
    if (!base.background) {
        const std::vector<int> chosen = selectedLayers();
        int top = layerCount() - 1;
        while (top > lowest && (parentOf(top) >= 0 || !shown(top))) --top;
        if (!hasActive() || (chosen.size() > 1 && std::ranges::count(chosen, top))) {
            place = top;
            name = layers_[static_cast<size_t>(top)].name;
        } else if (chosen.size() <= 1 && shown(active())) {
            place = active();
            name = layers_[static_cast<size_t>(place)].name;
            while (parentOf(place) >= 0) place = parentOf(place);
        }
    }
    // L'image des calques visibles, dans les limites du document (ce qui dépasse est perdu, comme pour Aplatir)
    Layer merged;
    merged.name = name;
    merged.locks = base.locks;
    merged.color = base.color;
    merged.background = base.background;
    const bool native = !color.format.plainRgb8();
    merged.pixels = visiblePixels(merged.background);
    if (merged.background && !native) fillBehind(merged, bounds(), {255, 255, 255, 255});
    // Les entrées affichées partent (groupes compris) ; les masquées restent, remontées hors des groupes partis
    std::vector<Layer> out;
    int active = 0;
    for (int i = 0; i < layerCount(); ++i) {
        if (i == place) {
            active = static_cast<int>(out.size());
            merged.depth = 0;
            out.push_back(merged);
            continue;
        }
        if (shown(i)) continue;
        Layer l = layers_[static_cast<size_t>(i)];
        int depth = 0;
        for (int p = parentOf(i); p >= 0; p = parentOf(p))
            if (!shown(p)) ++depth;
        l.depth = depth;
        out.push_back(std::move(l));
    }
    restore(std::move(out), active, selection());
    return true;
}

bool Document::moveLocked(int i) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    const bool freeBackground = movesInks(i) || (l.background && (color.format.mode == ColorMode::Indexed || color.format.mode == ColorMode::Bitmap));
    return freeBackground ? (l.allLocks() & LockAll) != 0 : l.positionLocked();
}

bool Document::movesInks(int i) const { return color.format.mode == ColorMode::Multichannel && layers_[static_cast<size_t>(i)].background; }

bool Document::moveInks(int dx, int dy, bool wrap)
{
    bool changed = false;
    for (AlphaChannel& c : channels) {
        if (!c.spot) continue;
        if (wrap) {
            changed |= wrapPlane(c.plane, bounds(), dx, dy);
            continue;
        }
        if (c.plane.outside() != 0) {
            // Une encre pleine hors de ses tuiles ne le reste que sur l'image : ce qu'elle découvre est du papier
            std::vector<float> ink(static_cast<size_t>(w_) * static_cast<size_t>(h_));
            for (int y = 0; y < h_; ++y) readMaskRow(c.plane, 0, y, w_, &ink[static_cast<size_t>(y) * static_cast<size_t>(w_)]);
            c.plane.pixels = LayerMask(0).pixels;
            c.plane.x = c.plane.y = 0;
            writeCoverage(c.plane.pixels, color.format.sample, bounds(), ink.data());
        }
        c.plane.x += dx;
        c.plane.y += dy;
        changed = changed || dx || dy;
    }
    return changed;
}

void Document::moveLayerBy(int i, int dx, int dy)
{
    if (i < 0 || i >= layerCount()) return;
    if (movesInks(i)) {
        moveInks(dx, dy, false);
        return;
    }
    // Un groupe déplace tout son contenu
    for (int k = subtreeStart(i); k <= i; ++k) {
        Layer& l = layers_[static_cast<size_t>(k)];
        l.x += dx;
        l.y += dy;
        mapVideoFrames(l, [&](Plane& p) { p.x += dx, p.y += dy; });
        if (l.mask) l.mask->eachLinked([&](LayerMask& m) { m.x += dx, m.y += dy; });
        if (l.vmask && l.vmask->linked) translateVectorMask(*l.vmask, dx, dy);
        if (l.artboard) l.artboard->rect = l.artboard->rect.translated(dx, dy);
        if (l.text) {
            TextContent t = *l.text;
            t.m[4] += dx;
            t.m[5] += dy;
            l.text = std::make_shared<const TextContent>(std::move(t));
        }
    }
}

bool wrapPlane(Plane& p, Rect canvas, int dx, int dy)
{
    if (canvas.empty()) return false;
    const int W = canvas.w, H = canvas.h;
    const int ox = ((dx % W) + W) % W, oy = ((dy % H) + H) % H;
    if (ox == 0 && oy == 0) return false;
    const Rect area = canvas.translated(-p.x, -p.y);
    withPixelKind(p.pixels, [&](auto kind) {
        using T = typename decltype(kind)::T;
        const size_t n = kind.n, stride = static_cast<size_t>(W) * n, left = static_cast<size_t>(W - ox) * n;
        std::vector<T> in(stride * static_cast<size_t>(H)), out(in.size());
        kind.copyFrom(p.pixels, area, in.data());
        for (int y = 0; y < H; ++y) {
            const T* src = in.data() + static_cast<size_t>(y) * stride;
            T* dst = out.data() + static_cast<size_t>((y + oy) % H) * stride;
            // Deux morceaux par ligne : [0, W − ox) va en ox, le reste revient au début
            std::copy_n(src, left, dst + (stride - left));
            std::copy_n(src + left, stride - left, dst);
        }
        kind.copyTo(p.pixels, area, out.data());
    });
    p.pixels.pruneEmpty();
    return true;
}

bool Document::moveLayerWrapped(int i, int dx, int dy)
{
    if (i < 0 || i >= layerCount()) return false;
    if (movesInks(i)) return moveInks(dx, dy, true);
    bool changed = false;
    for (int k = subtreeStart(i); k <= i; ++k) {
        Layer& l = layers_[static_cast<size_t>(k)];
        if (l.group) continue;
        if (!l.hasPixels() || l.text || l.shape) {
            // Texte, forme, calques sans pixels : le décalage brut
            const int before = static_cast<int>(changed);
            l.x += dx;
            l.y += dy;
            if (l.mask) l.mask->eachLinked([&](LayerMask& m) { m.x += dx, m.y += dy; });
            if (l.vmask && l.vmask->linked) translateVectorMask(*l.vmask, dx, dy);
            if (l.text) {
                TextContent t = *l.text;
                t.m[4] += dx;
                t.m[5] += dy;
                l.text = std::make_shared<const TextContent>(std::move(t));
            }
            changed = before || dx || dy;
            continue;
        }
        changed |= wrapPlane(l, bounds(), dx, dy);
        mapVideoFrames(l, [&](Plane& p) {
            p.pixels.setColor(l.pixels.color());
            wrapPlane(p, bounds(), dx, dy);
        });
        if (l.mask) l.mask->eachLinked([&](LayerMask& m) { changed |= wrapPlane(m, bounds(), dx, dy); });
    }
    return changed;
}

bool Document::moveMaskWrapped(int i, int dx, int dy)
{
    if (i < 0 || i >= layerCount() || !layers_[static_cast<size_t>(i)].mask) return false;
    LayerMask& m = *layers_[static_cast<size_t>(i)].mask;
    return wrapPlane(m.at(i == activeOrNone() ? chosenMaskIndex() : 0), bounds(), dx, dy);
}

void Document::moveMaskBy(int i, int dx, int dy)
{
    if (i < 0 || i >= layerCount() || !layers_[static_cast<size_t>(i)].mask) return;
    LayerMask& m = layers_[static_cast<size_t>(i)].mask->at(i == activeOrNone() ? chosenMaskIndex() : 0);
    m.x += dx;
    m.y += dy;
}

int Document::chosenMaskIndex() const
{
    const Layer* l = activeLayer();
    return l && l->mask ? std::max(0, l->mask->indexOf(maskChoice)) : 0;
}

LayerMask* Document::chosenMask()
{
    Layer* l = activeLayer();
    return l && l->mask ? &l->mask->at(chosenMaskIndex()) : nullptr;
}

const LayerMask* Document::chosenMask() const
{
    const Layer* l = activeLayer();
    return l && l->mask ? &l->mask->at(chosenMaskIndex()) : nullptr;
}

void Document::setSelection(Mask mask)
{
    if (mask.width() != w_ || mask.height() != h_) mask = Mask();
    selection_ = std::move(mask);
}

bool Document::hasContent(Rect r) const
{
    r = r.intersected(bounds());
    if (r.empty()) return false;
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (!l.visible || l.opacity == 0) continue;
        if (l.filterLayer) return true; // le filtre peut étendre la couverture des pixels voisins
        // Un style de calque peut peindre autour du calque (ou du groupe)
        if (l.style && l.style->active()) {
            const int m = nestedEffectsMargin(layers_, static_cast<size_t>(l.group ? subtreeStart(i) : i), static_cast<size_t>(i) + 1);
            const Rect grown{r.x - m, r.y - m, r.w + 2 * m, r.h + 2 * m};
            for (int k = l.group ? subtreeStart(i) : i; k <= i; ++k) {
                const Layer& c = layers_[static_cast<size_t>(k)];
                if (c.fill) return true;
                const Rect lc = grown.translated(-c.x, -c.y);
                for (int ty = floorDiv(lc.y, kTile); ty <= floorDiv(lc.bottom() - 1, kTile); ++ty)
                    for (int tx = floorDiv(lc.x, kTile); tx <= floorDiv(lc.right() - 1, kTile); ++tx)
                        if (c.pixels.tile(tx, ty)) return true;
            }
        }
        // Le fond d'un plan de travail remplit son rectangle
        if (l.artboard && l.artboard->fill().a && !r.intersected(l.artboard->rect).empty()) return true;
        if (l.group) continue;
        const Rect local = r.translated(-l.x, -l.y);
        for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
            for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx)
                if (l.pixels.tile(tx, ty)) return true;
    }
    return false;
}

void Document::composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    const Rect full = r;
    r = r.intersected(bounds());
    if (r.empty()) return;
    if ((!color.format.plainRgb8() || filterMargin() >= 0) && color.format.mode != ColorMode::Multichannel) {
        compositeProxy(r, out + (r.y - full.y) * stride + static_cast<std::ptrdiff_t>(r.x - full.x) * 4, stride);
        return;
    }
    uint8_t* origin = out + (r.y - full.y) * stride + static_cast<std::ptrdiff_t>(r.x - full.x) * 4;
    for (int y = 0; y < r.h; ++y) std::memset(origin + y * stride, 0, static_cast<size_t>(r.w) * 4);
    compositeInto(-1, r, origin, stride);
    if (color.format.mode == ColorMode::Multichannel) printInks(*this, r, origin, stride, false); // l'image est dans ses couches
}

namespace {
// Calque de réglage servant de base (règle de PhotoCraft) : sur une copie de ce qui est dessous, le réglage
// sans son masque, puis les calques écrêtés (clip), puis le résultat reposé avec le mode, l'opacité et les
// masques du réglage. Défini plus bas.
void adjustClipBase(const Layer& l, Rect r, uint8_t* out, std::ptrdiff_t stride, Rect canvas, const std::function<void(uint8_t*, std::ptrdiff_t)>& clip);
// Valeurs combinées des masques d'un calque sur r, ligne par ligne (vide : aucun masque). Défini plus bas.
std::vector<uint8_t> layerMaskValues(const Layer& l, Rect r, Rect canvas);
} // namespace

// Fusionne dans out (le rectangle r du document, déjà initialisé) les enfants du groupe parent, du bas vers
// le haut. Un groupe en passe-transmission fusionne ses enfants directement sur ce qui est dessous ; un
// groupe dans un autre mode les fusionne à part, puis se fusionne comme un calque. Un calque de base et ses
// calques écrêtés (masque d'écrêtage) sont fusionnés à part, puis posés avec l'opacité et le mode de la base.
namespace {
// Pile en cours de fusion, pour le masquage : dans un groupe isolé (pas en passe-transmission), un masquage fort
// s'arrête au bas du groupe (règle de PhotoCraft, mesurée sur Photoshop)
thread_local bool insideIsolated = false;
struct IsolatedScope {
    bool saved;
    explicit IsolatedScope(bool on) : saved(insideIsolated) { insideIsolated = on; }
    ~IsolatedScope() { insideIsolated = saved; }
};
// Pour la forme des effets seulement, les remplissages s'arrêtent au bord du document,
// même dans un sous-groupe. Les pixels conservés après recadrage et les ombres restent.
thread_local const Document* effectSource = nullptr;
struct EffectShapeScope {
    const Document* saved = effectSource;
    explicit EffectShapeScope(const Document* doc) { effectSource = doc; }
    ~EffectShapeScope() { effectSource = saved; }
};
} // namespace

bool Document::buildingEffectShape() const { return effectSource == this; }

namespace {

// La partie de r à moins de grow pixels du cadre (x0, y0, x1, y1)
Rect boxReach(const std::array<double, 4>& box, double grow, Rect r)
{
    if (!std::all_of(box.begin(), box.end(), [](double v) { return std::isfinite(v); })) return r;
    const auto at = [](double v) { return static_cast<int>(std::clamp(v, -1e8, 1e8)); };
    const int x0 = at(std::floor(box[0] - grow)), y0 = at(std::floor(box[1] - grow));
    return r.intersected({x0, y0, at(std::ceil(box[2] + grow)) - x0, at(std::ceil(box[3] + grow)) - y0});
}

// Ce que touche un masque vectoriel progressif : loin de son tracé, il est nul. Rien s'il montre aussi le dehors, ou s'il est net
std::optional<Rect> featherReach(const VectorMask& m, Rect r)
{
    const float sigma = featherSigma(m.feather);
    if (sigma <= 0 || m.inverted || !(m.density >= 1.f) || m.path.empty()) return {};
    const auto box = m.path.controlBounds();
    if (!box) return {};
    return boxReach(*box, 2 + std::ceil(3 * (sigma + 2)), r);
}

// La partie de r que montre un masque vectoriel actif
Rect vectorReach(const VectorMask& m, Rect r, bool exact)
{
    if (m.inverted || !(m.density >= 1.f) || m.path.empty()) return r;
    const auto box = m.path.controlBounds();
    if (!box) return r;
    constexpr double around = 2;
    if (const auto soft = featherReach(m, r)) return soft->empty() ? Rect{} : r; // le flou se calcule sur r élargi : rien, ou tout
    const Rect in = boxReach(*box, around, r);
    // À gauche de l'origine, la couverture exacte dépend au dernier bit du bord où commence le calcul
    return exact && r.x < 0 && !in.empty() ? r : in;
}

// La partie de r que montrent les masques de fusion
Rect maskReach(const Layer& l, Rect r)
{
    if (!l.mask) return r;
    const auto alone = [r](const LayerMask& m) {
        if (m.outside() != (m.inverted ? 255 : 0) || !(m.density >= 1.f) || featherSigma(m.feather) > 0) return r;
        if (m.pixels.allocatedTiles() > kReachTiles) return r;
        return r.intersected(m.pixels.bounds().translated(m.x, m.y));
    };
    std::optional<Rect> out;
    l.mask->each([&](const LayerMask& m) {
        if (!m.enabled) return;
        if (m.op == MaskOp::Subtract) { // ne fait que cacher ; en premier, il part de tout
            if (!out) out = r;
            return;
        }
        const Rect b = alone(m);
        if (!out) out = b;
        else out = m.op == MaskOp::Intersect ? out->intersected(b) : out->united(b);
    });
    return out.value_or(r);
}

} // namespace

Rect Document::adjustReach(const Layer& l, Rect r, bool native) const
{
    if (!l.visible || l.opacity == 0) return {};
    const Adjustment& a = *l.adjustment;
    // La couleur du voile est celle de toute l'image, même là où le masque cache le réglage
    if (a.kind == Adjustment::Kind::ClarityDehaze && dehazeReadsImage(a.dehaze)) return r;
    Rect part = maskReach(l, r);
    if (!part.empty() && l.vmask && l.vmask->enabled) part = vectorReach(*l.vmask, part, native);
    // Lumière analyse toute l'image dès qu'elle en montre un pixel. Exposition et Contraste seuls n'analysent rien
    if (!part.empty() && a.needsFullFrame()) return r;
    if (part.empty() || a.kind != Adjustment::Kind::ClarityDehaze) return part;
    // La Clarté lit le voisinage de chaque pixel, en sommes exactes : le résultat ne dépend pas du rectangle
    const int around = clarityReach(a.clarity, a.reduced);
    return r.intersected({part.x - around, part.y - around, part.w + 2 * around, part.h + 2 * around});
}

Rect Document::paintReach(int i, Rect r, bool native, bool alone, bool top) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (!l.visible || l.opacity == 0) return {};
    const bool limits = l.advanced.limits(color.format.mode);
    // En 8 bits, Couches et Fusion si rendent les mêmes octets là où le calque ne peint rien. En profondeur native, un pixel à
    // demi transparent y change au dernier bit : la pile s'en charge pour ses propres calques (NativeCompositor::stack)
    if (native && limits && !alone && !top) return r;
    // Un masquage ne remplace ce qui est dessous que dans la forme du calque ; la cible est l'arrière-plan
    if (l.advanced.knockout && (l.adjustment || !plainGround())) return r;
    // Dans un groupe, des calques écrêtés un à un ramènent partout les valeurs de 32 bits entre 0 et 1 (childReach le voit dans la pile même)
    if ((l.advanced.knockout || !l.advanced.transparencyShapes) && native && !top && (!l.advanced.blendClipped || (l.group && l.blend == BlendMode::PassThrough))) return r;
    // En 8 bits, la forme d'un plan de travail est celle de ses calques, sans ses bords
    if (l.advanced.knockout && !native && l.artboard) return r;
    if (l.adjustment) return alone ? Rect{} : native && !top ? r : adjustReach(l, r, native); // dans un groupe, l'arrondi qui suit un réglage passe partout
    if (l.filterLayer || l.frame || (l.style && l.style->active())) return r;
    const Rect area = contentReach(i, r, native, alone);
    if (!l.advanced.knockout || l.advanced.transparencyShapes || area == r) return area;
    // Sans « Les calques transparents définissent la forme », celle d'un masquage est faite des masques seuls
    return area.united(shownReach(l, r, native));
}

bool Document::plainGround() const
{
    if (!hasBackground() || layers_.empty()) return true;
    const Layer& l = layers_.front();
    return !l.mask && !l.vmask && !l.group && !(l.style && l.style->active());
}

Rect Document::shownReach(const Layer& l, Rect r, bool native) const
{
    const Rect part = maskReach(l, r);
    if (part.empty() || !l.vmask || !l.vmask->enabled) return part;
    const std::optional<VectorMask> aligned = alignedShapeMask(l);
    return vectorReach(aligned ? *aligned : *l.vmask, part, native);
}

bool Document::readsAround(int i) const
{
    for (int k = i; k >= 0 && (k == i || depth(k) > depth(i)); --k) {
        const Layer& l = layers_[static_cast<size_t>(k)];
        if (l.visible && (l.filterLayer || (l.adjustment && l.adjustment->spatial()) || (l.style && l.style->active()))) return true;
        if (l.vmask && l.vmask->enabled && featherSigma(l.vmask->feather) > 0) return true;
    }
    return false;
}

Rect Document::contentReach(int i, Rect r, bool native, bool alone) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (l.artboard) return r.intersected(l.artboard->rect);
    const bool masked = l.vmask && l.vmask->enabled;
    std::optional<VectorMask> aligned;
    if (masked && l.shape) aligned = alignedShapeMask(l);
    const VectorMask* const shape = !masked ? nullptr : aligned ? &*aligned : &*l.vmask;
    const auto visible = [&](Rect area, bool exact) { return shape && !area.empty() ? vectorReach(*shape, area, exact) : area; };
    if (l.group) {
        if (!alone && l.blend == BlendMode::PassThrough && (l.opacity < 255 || l.fillOpacity < 255 || masked || (l.mask && l.mask->shown())))
            return native ? r : visible(maskReach(l, r), false); // ailleurs, le mélange de deux pixels égaux n'arrondit pas toujours pareil
        const bool apart = alone || l.blend != BlendMode::PassThrough;
        const Rect most = visible(maskReach(l, r), native);
        Rect area;
        for (int k = i - 1; k >= 0 && depth(k) > l.depth && area != most; --k)
            if (depth(k) == l.depth + 1) area = area.united(paintReach(k, most, native, apart));
        return area;
    }
    const Rect most = maskReach(l, r);
    if (most.empty()) return most;
    const auto pixels = [&](const TileBuffer& p, int x, int y) {
        if (p.allocatedTiles() > kReachTiles || p.fillValue().a) return visible(most, native); // le cadre de tant de tuiles coûte trop
        return visible(most.intersected(p.bounds().translated(x, y)), native);
    };
    if (!l.fill) return pixels(l.pixels, l.x, l.y);
    const bool stroked = l.shape && masked && l.stroke && l.stroke->width > 0 && l.stroke->opacity > 0;
    if (l.showsFillRendering()) return stroked ? r : pixels(l.fillRendering->pixels.pixels, l.x + l.fillRendering->pixels.x, l.y + l.fillRendering->pixels.y);
    Rect area = visible(most, native || stroked);
    if (!stroked || area == most) return area;
    // Le contour déborde du tracé ; il n'est tracé que s'il peut atteindre r
    const auto far = strokeBounds(shape->path, *l.stroke, !native, true);
    if (!far) return most;
    if (boxReach(*far, 3, most).empty()) return area;
    if (r.x < 0) return most;
    const auto box = strokeBounds(shape->path, *l.stroke, !native, false);
    return box ? area.united(boxReach(*box, 2, most)) : most;
}

Rect Document::childReach(const std::vector<int>& children, size_t k, size_t end, Rect r, bool native) const
{
    const Layer& l = layers_[static_cast<size_t>(children[k])];
    if (l.filterLayer) return r;
    // Un réglage ou un filtre qui lit les pixels voisins, ou toute l'image, voit tout ce que voit la pile. Un style aussi : ses
    // cartes, communes à tout le calque, savent déjà ne rien faire loin de lui. Le flou d'un contour progressif dépend du
    // rectangle où il se calcule : tout ou rien, sauf en 8 bits pour un simple calque, où il part de zéros des deux côtés
    bool fixed = false;
    std::optional<Rect> soft;
    if (!native && !l.group && !l.fill && !l.adjustment && !l.advanced.knockout && l.vmask && l.vmask->enabled) soft = featherReach(*l.vmask, r);
    for (size_t c = k; c < end; ++c)
        for (int i = children[c]; i >= 0 && (i == children[c] || depth(i) > depth(children[c])); --i) {
            const Layer& in = layers_[static_cast<size_t>(i)];
            // Un réglage qui lit les pixels voisins compte lui-même ce qu'il lit (adjustReach)
            const bool spatial = in.adjustment && in.adjustment->spatial() && i != children[k];
            if (in.visible && (in.filterLayer || spatial || (in.style && in.style->active()))) return r;
            fixed = fixed || (in.vmask && in.vmask->enabled && featherSigma(in.vmask->feather) > 0 && !(soft && i == children[k]));
        }
    if (end > k + 1 && native && ((l.group && l.blend == BlendMode::PassThrough) || (!l.advanced.blendClipped && !l.adjustment))) return r;
    const Rect part = paintReach(children[k], r, native, false, true);
    if (part.empty()) return part;
    return fixed ? r : soft.value_or(part);
}

void Document::compositeInto(int parent, Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    const std::vector<int> children = childrenOf(parent);
    std::optional<IsolatedScope> top;
    if (parent < 0) top.emplace(false);
    const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
    // Bas de la pile (masquage faible dans un groupe) : copie de ce qui était dessous au départ
    std::vector<uint8_t> floor;
    for (int c : children) {
        const Layer& cl = layers_[static_cast<size_t>(c)];
        if (parent >= 0 && cl.visible && !cl.clipped && cl.advanced.knockout == 1) {
            floor.resize(static_cast<size_t>(r.w) * r.h * 4);
            for (int y = 0; y < r.h; ++y) std::memcpy(floor.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
            break;
        }
    }
    for (size_t k = 0; k < children.size(); ++k) {
        const int i = children[k];
        const Layer& l = layers_[static_cast<size_t>(i)];
        size_t end = k + 1;
        while (end < children.size() && layers_[static_cast<size_t>(children[end])].clipped) ++end;
        // Un calque ne coûte que ce qu'il couvre
        const Rect part = childReach(children, k, end, r, false);
        if (part.empty()) {
            k = end - 1;
            continue;
        }
        uint8_t* const at = out + (part.y - r.y) * stride + static_cast<std::ptrdiff_t>(part.x - r.x) * 4;
        // Couches et Fusion si (Options de fusion) : appliquées au calque avec ses calques écrêtés, d'après ce
        // qui était dessous (règles de PhotoCraft)
        // Calques écrêtés fusionnés un à un : ces options n'agissent que sur leur propre calque, comme en profondeur native (compositeChild)
        const bool alone = !l.advanced.blendClipped && !l.adjustment && end > k + 1;
        const bool advanced = !alone && l.visible && l.opacity > 0 && ((l.advanced.excluded & 7) || l.advanced.limits(color.format.mode));
        std::vector<uint8_t> before;
        if (advanced) {
            before.resize(static_cast<size_t>(part.w) * part.h * 4);
            for (int y = 0; y < part.h; ++y) std::memcpy(before.data() + static_cast<size_t>(y) * part.w * 4, at + y * stride, static_cast<size_t>(part.w) * 4);
        }
        if (l.visible && l.opacity > 0 && l.advanced.knockout) {
            std::vector<uint8_t> target;
            if (l.advanced.knockout == 1 && !floor.empty()) {
                const size_t row = static_cast<size_t>(part.w) * 4;
                target.resize(row * static_cast<size_t>(part.h));
                for (int y = 0; y < part.h; ++y) std::memcpy(target.data() + static_cast<size_t>(y) * row, floor.data() + (part.y - r.y + y) * ts + static_cast<std::ptrdiff_t>(part.x - r.x) * 4, row);
            } else {
                target = knockoutTarget(part);
            }
            knockout(i, part, target.data(), at, stride, [&] { k = compositeChild(children, k, part, at, stride); });
        } else {
            k = compositeChild(children, k, part, at, stride);
        }
        if (advanced) finishAdvanced(i, part, before.data(), at, stride);
    }
}

namespace {
// Couleur d'un pixel prémultiplié, sur 0..255
inline unsigned straight(unsigned c, unsigned a) { return a ? std::min(255u, (c * 255u + a / 2) / a) : 0; }
// Gris de Fusion si : (30 R + 59 V + 11 B) / 100, arrondi vers le bas à la moitié (mesure de PhotoCraft)
inline float blendIfGray(unsigned r, unsigned g, unsigned b) { return static_cast<float>((30 * r + 59 * g + 11 * b + 49) / 100); }
thread_local int blendIfGroups = 0; // groupes rendus pour leur propre couleur (Fusion si), imbriqués
} // namespace

void Document::finishAdvanced(int i, Rect r, const uint8_t* before, uint8_t* out, std::ptrdiff_t stride) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    const AdvancedBlending& a = l.advanced;
    const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
    // Couches décochées : la couleur de dessous, avec l'alpha du résultat
    if (a.excluded & 7)
        for (int y = 0; y < r.h; ++y) {
            uint8_t* o = out + y * stride;
            const uint8_t* b = before + y * ts;
            for (int x = 0; x < r.w; ++x)
                for (int c = 0; c < 3; ++c)
                    if (a.excluded & (1 << c)) o[x * 4 + c] = std::min<uint8_t>(mul255(straight(b[x * 4 + c], b[x * 4 + 3]), o[x * 4 + 3]), o[x * 4 + 3]);
        }
    if (!a.limits(color.format.mode)) return;
    // « Ce calque » : sa propre couleur (un réglage : son résultat à pleine force ; un groupe : ses enfants seuls,
    // sauf trop d'imbrication, où c'est le résultat)
    std::vector<uint8_t> own(static_cast<size_t>(r.w) * r.h * 4, 0);
    bool ownIsResult = false;
    if (l.adjustment) {
        const AdjustmentRows rows(*l.adjustment);
        for (int y = 0; y < r.h; ++y) {
            std::memcpy(own.data() + y * ts, before + y * ts, static_cast<size_t>(ts));
            rows.apply(own.data() + y * ts, r.w, r.x, r.y + y);
        }
    } else if (l.group && blendIfGroups >= 2) {
        ownIsResult = true;
    } else if (l.group) {
        ++blendIfGroups;
        compositeInto(i, r, own.data(), ts);
        --blendIfGroups;
    } else {
        drawLayer(i, r, own.data(), ts, 255, BlendMode::Normal, false);
    }
    const std::array<BlendCurveReader, 2> curves{BlendCurveReader(a.curves, color.format.mode, 0), BlendCurveReader(a.curves, color.format.mode, 1)};
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        const uint8_t* b = before + y * ts;
        const uint8_t* m = own.data() + y * ts;
        for (int x = 0; x < r.w; ++x) {
            float k = 1;
            for (int side = 0; side < 2 && k > 0; ++side) {
                const uint8_t* p = side == 1 ? b + x * 4 : ownIsResult ? o + x * 4 : m + x * 4;
                if (p[3] == 0) continue;
                const unsigned cr = straight(p[0], p[3]), cg = straight(p[1], p[3]), cb = straight(p[2], p[3]);
                k *= a.blendIf[0][static_cast<size_t>(side)].weight(blendIfGray(cr, cg, cb));
                k *= a.blendIf[1][static_cast<size_t>(side)].weight(static_cast<float>(cr));
                k *= a.blendIf[2][static_cast<size_t>(side)].weight(static_cast<float>(cg));
                k *= a.blendIf[3][static_cast<size_t>(side)].weight(static_cast<float>(cb));
                if (const BlendCurveReader& curve = curves[static_cast<size_t>(side)]; curve.any()) {
                    const float c[4] = {static_cast<float>(cr), static_cast<float>(cg), static_cast<float>(cb), 0};
                    k *= curve.weight(blendIfGray(cr, cg, cb), c);
                }
            }
            if (k >= 1) continue;
            // Mélange vers ce qui était dessous (prémultiplié : comme le calque à k fois son alpha)
            for (int c = 0; c < 4; ++c)
                o[x * 4 + c] = static_cast<uint8_t>(std::lround(b[x * 4 + c] + (o[x * 4 + c] - b[x * 4 + c]) * std::max(k, 0.f)));
        }
    }
}

// Groupe écrêté dont les enfants agissent sur la base : en passe-transmission, avec un réglage à l'intérieur, et rien de ce
// qui isole aussi un groupe non écrêté (PhotoCraft, clipped_group_passes_through)
bool Document::clippedGroupPassesThrough(int i) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (!l.group || l.artboard || l.frame || l.blend != BlendMode::PassThrough || l.fillOpacity < 255 || (l.style && l.style->active()) ||
        l.advanced.limits(color.format.mode))
        return false;
    const std::function<bool(int)> holdsAdjustment = [&](int g) {
        const std::vector<int> inside = childrenOf(g);
        return std::any_of(inside.begin(), inside.end(), [&](int c) {
            const Layer& cl = layers_[static_cast<size_t>(c)];
            return cl.visible && (cl.adjustment || cl.filterLayer || (cl.group && cl.blend == BlendMode::PassThrough && holdsAdjustment(c)));
        });
    };
    return holdsAdjustment(i);
}

// PhotoCraft, adjustments_reaching_above (#32979)
std::vector<int> Document::actingAbove(int i) const
{
    std::vector<int> out;
    const auto at = [this](int k) -> const Layer& { return layers_[static_cast<size_t>(k)]; };
    // Un groupe non écrêté dont le contenu se pose directement sur ce qui est dessous
    const auto passes = [&](const std::vector<int>& stack, size_t j) {
        const Layer& g = at(stack[j]);
        if (!g.group || g.artboard || g.frame || g.blend != BlendMode::PassThrough || g.fillOpacity < 255 || (g.style && g.style->active()) || g.advanced.limits(color.format.mode)) return false;
        bool base = false; // d'un groupe d'écrêtage visible
        for (size_t k = j + 1; k < stack.size() && at(stack[k]).clipped; ++k) base = base || at(stack[k]).visible;
        const std::vector<int> inside = childrenOf(stack[j]);
        return std::none_of(inside.begin(), inside.end(), [&](int c) { return at(c).visible && (at(c).filterLayer || (base && at(c).adjustment)); });
    };
    const std::function<void(int)> within = [&](int g) {
        const std::vector<int> stack = childrenOf(g);
        for (size_t j = 0; j < stack.size(); ++j) {
            const Layer& l = at(stack[j]);
            if (l.clipped) continue;
            if (l.adjustment || l.filterLayer) out.push_back(stack[j]);
            else if (passes(stack, j)) within(stack[j]);
        }
    };
    for (int k = i; k >= 0; k = parentOf(k)) {
        const std::vector<int> stack = childrenOf(parentOf(k));
        bool run = true; // écrêté avec le nouveau calque
        for (size_t j = static_cast<size_t>(std::find(stack.begin(), stack.end(), k) - stack.begin()) + 1; j < stack.size(); ++j) {
            const Layer& l = at(stack[j]);
            run = run && l.clipped;
            if (l.clipped && !run) continue;
            if (l.adjustment || l.filterLayer) out.push_back(stack[j]);
            else if (l.clipped ? clippedGroupPassesThrough(stack[j]) : passes(stack, j)) within(stack[j]);
        }
    }
    return out;
}

// Le contenu d'un calque (src, sans marge) posé dans son mode, à son opacité
static void blendRows(const Layer& l, uint8_t* out, std::ptrdiff_t stride, const uint8_t* src, Rect r)
{
    const BlendMode mode = l.blend == BlendMode::PassThrough ? BlendMode::Normal : l.blend;
    const float gamma = textGamma(l);
    for (int y = 0; y < r.h; ++y, out += stride, src += static_cast<std::ptrdiff_t>(r.w) * 4) {
        if (gamma == 1.f) blendRow(out, src, r.w, l.opacity, mode, r.x, r.y + y);
        else blendTextRow(out, src, r.w, l.opacity, 255, mode, r.x, r.y + y, gamma);
    }
}

// Un enfant de la pile (children[k]) et ses calques écrêtés ; rend l'indice du dernier traité
size_t Document::compositeChild(const std::vector<int>& children, size_t k, Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    const int i = children[k];
    const Layer& l = layers_[static_cast<size_t>(i)];
    // Les calques écrêtés qui suivent la base
    size_t end = k + 1;
    while (end < children.size() && layers_[static_cast<size_t>(children[end])].clipped) ++end;
    if (l.artboard) {
        // Le fond est sous le groupe, et ne fait pas partie de la forme de ses effets.
        // Limiter la fusion au plan conserve le fond déjà peint en passe-transmission
        // et laisse les pixels extérieurs intacts, y compris avec un masque ou un réglage.
        const Rect in = r.intersected(l.artboard->rect);
        if (!l.visible || l.opacity == 0 || in.empty()) return end - 1;
        out += (in.y - r.y) * stride + static_cast<std::ptrdiff_t>(in.x - r.x) * 4;
        r = in;
        const Rgba8 bg = l.artboard->fill();
        if (bg.a) {
            const std::vector<Rgba8> row(static_cast<size_t>(r.w), bg);
            for (int y = 0; y < r.h; ++y)
                blendRow(out + y * stride, reinterpret_cast<const uint8_t*>(row.data()), r.w, 255, BlendMode::Normal, r.x, r.y + y);
        }
    }
    if (end == k + 1) {
        if (l.visible && l.opacity > 0) drawLayer(i, r, out, stride, l.opacity, l.blend);
        return k;
    }
    const size_t first = k + 1;
    k = end - 1;
    if (!l.visible || l.opacity == 0) return k; // base masquée : ses calques écrêtés aussi
    // Chaque calque écrêté posé sur buf, pris comme opaque, en gardant son alpha (PhotoCraft, composite_atop)
    const auto clipAtop = [&](uint8_t* buf, std::ptrdiff_t ts, Rect area) {
        const size_t pixels = static_cast<size_t>(area.w) * static_cast<size_t>(area.h);
        std::vector<uint8_t> opaque(pixels * 4), src, before;
        for (size_t c = first; c < end; ++c) {
            const int ci = children[c];
            const Layer& cl = layers_[static_cast<size_t>(ci)];
            if (!cl.visible || cl.opacity == 0) continue;
            const bool limited = (cl.advanced.excluded & 7) || cl.advanced.limits(color.format.mode);
            if (cl.adjustment && !limited) {
                applyAdjustmentLayer(cl, area, buf, ts, bounds());
                continue;
            }
            for (size_t p = 0; p < pixels; ++p) {
                const uint8_t* b = buf + p * 4;
                const unsigned alpha = b[3];
                for (size_t ch = 0; ch < 3; ++ch) opaque[p * 4 + ch] = alpha ? static_cast<uint8_t>(std::min(255u, (b[ch] * 255u + alpha / 2) / alpha)) : 0;
                opaque[p * 4 + 3] = 255;
            }
            if (limited) before = opaque;
            if (cl.adjustment) {
                applyAdjustmentLayer(cl, area, opaque.data(), ts, bounds());
            } else if (clippedGroupPassesThrough(ci)) {
                // Groupe en passe-transmission qui contient un réglage : ses enfants agissent sur la base, puis
                // l'opacité et les masques du groupe dosent le résultat (PhotoCraft, #12612)
                src = opaque;
                {
                    const IsolatedScope scope(true);
                    compositeInto(ci, area, src.data(), ts);
                }
                const std::vector<uint8_t> masks = layerMaskValues(cl, area, bounds());
                for (size_t p = 0; p < pixels; ++p) {
                    const unsigned f = mul255(cl.opacity, masks.empty() ? 255u : masks[p]), keep = 255 - mul255(f, src[p * 4 + 3]);
                    for (size_t ch = 0; ch < 3; ++ch)
                        opaque[p * 4 + ch] = static_cast<uint8_t>(std::min(255u, unsigned(mul255(opaque[p * 4 + ch], keep)) + mul255(src[p * 4 + ch], f)));
                }
            } else if ((cl.style && cl.style->active()) || (fillIsSpecial(cl.blend) && (cl.fillOpacity < 255 || !cl.advanced.transparencyShapes))) {
                // Les effets et les huit modes spéciaux se mélangent directement à la base opaque.
                // Un passage intermédiaire sur du transparent transformerait le Fond en opacité.
                drawLayer(ci, area, opaque.data(), ts, cl.opacity, cl.blend);
            } else {
                src.assign(pixels * 4, 0);
                drawLayer(ci, area, src.data(), ts, 255, BlendMode::Normal);
                blendRows(cl, opaque.data(), ts, src.data(), area);
            }
            if (limited) finishAdvanced(ci, area, before.data(), opaque.data(), ts);
            for (size_t p = 0; p < pixels; ++p) {
                uint8_t* b = buf + p * 4;
                if (b[3] == 0) continue;
                for (size_t ch = 0; ch < 3; ++ch) b[ch] = mul255(opaque[p * 4 + ch], b[3]);
            }
        }
    };
    if (l.adjustment) {
        adjustClipBase(l, r, out, stride, bounds(), [&](uint8_t* buf, std::ptrdiff_t ts) { clipAtop(buf, ts, r); });
        return k;
    }
    if (!l.advanced.blendClipped) {
        // « Fusionner les calques écrêtés en tant que groupe » décochée (règle de PhotoCraft) : la base seule,
        // puis chaque calque écrêté dans son propre mode sur le résultat, dans la forme de la base (son alpha,
        // masques compris, fois son opacité)
        const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
        std::vector<uint8_t> shape(static_cast<size_t>(r.w) * r.h * 4, 0), before(shape.size());
        const auto keep = [&] {
            for (int y = 0; y < r.h; ++y) std::memcpy(before.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
        };
        const auto limited = [&](const Layer& of) { return (of.advanced.excluded & 7) || of.advanced.limits(color.format.mode); };
        if (limited(l)) keep();
        drawLayer(i, r, out, stride, l.opacity, l.blend);
        if (limited(l)) finishAdvanced(i, r, before.data(), out, stride);
        drawLayer(i, r, shape.data(), ts, 255, BlendMode::Normal, false);
        for (size_t c = first; c < end; ++c) {
            const int ci = children[c];
            const Layer& cl = layers_[static_cast<size_t>(ci)];
            if (!cl.visible || cl.opacity == 0) continue;
            keep();
            drawLayer(ci, r, out, stride, cl.opacity, cl.blend);
            if (limited(cl)) finishAdvanced(ci, r, before.data(), out, stride);
            for (int y = 0; y < r.h; ++y) {
                uint8_t* o = out + y * stride;
                const uint8_t* b = before.data() + y * ts;
                const uint8_t* m = shape.data() + y * ts;
                for (int x = 0; x < r.w; ++x) {
                    const unsigned f = mul255(m[x * 4 + 3], l.opacity);
                    if (f >= 255) continue;
                    for (int ch = 0; ch < 4; ++ch) o[x * 4 + ch] = static_cast<uint8_t>(mul255(b[x * 4 + ch], 255 - f) + mul255(o[x * 4 + ch], f));
                }
            }
        }
        return k;
    }
    // Base avec un style : le groupe d'écrêtage est le contenu du style
    const bool styled = l.style && l.style->active() && !l.adjustment;
    if (styled) {
        const int use = 3 & ~hiddenMasks(l);
        std::vector<int> clipRun; // les calques écrêtés : leur contenu fait partie de celui du style
        for (size_t c = first; c < end; ++c) clipRun.push_back(children[c]);
        compositeStyled(
            i,
            [&](Rect area, uint8_t* buf) {
                const std::ptrdiff_t at = static_cast<std::ptrdiff_t>(area.w) * 4;
                drawLayer(i, area, buf, at, 255, BlendMode::Normal, false, use);
                clipAtop(buf, at, area);
            },
            clipRun, l.blend, l.opacity, out, stride, r);
        return k;
    }
    const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
    std::vector<uint8_t> base(static_cast<size_t>(r.w) * r.h * 4, 0);
    drawLayer(i, r, base.data(), ts, 255, BlendMode::Normal, true, 3);
    clipAtop(base.data(), ts, r);
    blendRows(l, out, stride, base.data(), r);
    return k;
}

namespace {

// Valeurs combinées du masque de fusion et du masque vectoriel d'un calque sur le rectangle r : row(y) donne r.w
// valeurs pour la ligne y du document, depuis r.x (nullptr : aucun masque)
class MaskRows {
public:
    MaskRows(const Layer& l, Rect r, Rect canvas, int use = 3) : r_(r), canvas_(canvas)
    {
        if ((use & 1) && l.mask && l.mask->shown()) pixel_ = &*l.mask;
        if ((use & 2) && l.vmask && l.vmask->enabled) vector_ = vectorMaskCoverage(renderedMask(l), r, canvas);
        if (pixel_ || !vector_.empty()) values_.resize(static_cast<size_t>(r.w));
    }
    const VectorMask& renderedMask(const Layer& layer)
    {
        if (!prepared_) {
            aligned_ = alignedShapeMask(layer);
            prepared_ = true;
        }
        return aligned_ ? *aligned_ : *layer.vmask;
    }
    bool any() const { return !values_.empty(); }
    const uint8_t* row(int y)
    {
        if (values_.empty()) return nullptr;
        if (pixel_) readEffectiveMaskRow(*pixel_, canvas_, r_.x, y, r_.w, values_.data());
        else std::fill(values_.begin(), values_.end(), uint8_t(255));
        if (!vector_.empty()) {
            const uint8_t* v = vector_.data() + static_cast<size_t>(y - r_.y) * static_cast<size_t>(r_.w);
            for (int x = 0; x < r_.w; ++x) values_[static_cast<size_t>(x)] = mul255(values_[static_cast<size_t>(x)], v[x]);
        }
        return values_.data();
    }

private:
    Rect r_, canvas_;
    bool prepared_ = false;
    std::optional<VectorMask> aligned_;
    const LayerMask* pixel_ = nullptr;
    std::vector<uint8_t> vector_, values_;
};

std::vector<uint8_t> layerMaskValues(const Layer& l, Rect r, Rect canvas)
{
    MaskRows rows(l, r, canvas);
    if (!rows.any()) return {};
    std::vector<uint8_t> out;
    for (int y = 0; y < r.h; ++y) {
        const uint8_t* m = rows.row(r.y + y);
        out.insert(out.end(), m, m + r.w);
    }
    return out;
}

// Un calque de réglage appliqué à out, dosé par son opacité et ses masques
void adjustWithMasks(const Layer& l, MaskRows& masks, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    const AdjustmentRows rows(*l.adjustment);
    std::vector<uint8_t> adjusted(static_cast<size_t>(r.w) * 4), blended(static_cast<size_t>(r.w) * 4);
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        std::memcpy(adjusted.data(), o, adjusted.size());
        rows.apply(adjusted.data(), r.w, r.x, r.y + y);
        const uint8_t* result = adjusted.data();
        if (l.blend != BlendMode::Normal && l.blend != BlendMode::PassThrough) {
            std::memcpy(blended.data(), o, blended.size());
            blendRow(blended.data(), adjusted.data(), r.w, 255, l.blend, r.x, r.y + y);
            result = blended.data();
        }
        const uint8_t* values = masks.row(r.y + y);
        for (int x = 0; x < r.w; ++x) {
            const unsigned f = mul255(mul255(l.opacity, l.fillOpacity), values ? values[x] : 255u), inv = 255 - f;
            if (f == 0 || o[x * 4 + 3] == 0) continue;
            for (int k = 0; k < 3; ++k)
                o[x * 4 + k] = static_cast<uint8_t>(std::min<unsigned>(mul255(result[x * 4 + k], f) + mul255(o[x * 4 + k], inv), o[x * 4 + 3]));
        }
    }
}

void adjustClipBase(const Layer& l, Rect r, uint8_t* out, std::ptrdiff_t stride, Rect canvas, const std::function<void(uint8_t*, std::ptrdiff_t)>& clip)
{
    const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
    std::vector<uint8_t> adjusted(static_cast<size_t>(r.w) * r.h * 4);
    const AdjustmentRows rows(*l.adjustment);
    for (int y = 0; y < r.h; ++y) {
        std::memcpy(adjusted.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
        rows.apply(adjusted.data() + y * ts, r.w, r.x, r.y + y);
    }
    clip(adjusted.data(), ts);
    MaskRows masks(l, r, canvas);
    std::vector<uint8_t> blended(static_cast<size_t>(ts));
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        const uint8_t* result = adjusted.data() + y * ts;
        if (l.blend != BlendMode::Normal && l.blend != BlendMode::PassThrough) {
            std::memcpy(blended.data(), o, blended.size());
            blendRow(blended.data(), result, r.w, 255, l.blend, r.x, r.y + y);
            result = blended.data();
        }
        const uint8_t* values = masks.row(r.y + y);
        for (int x = 0; x < r.w; ++x) {
            const unsigned f = mul255(mul255(l.opacity, l.fillOpacity), values ? values[x] : 255u), inv = 255 - f;
            if (f == 0 || o[x * 4 + 3] == 0) continue;
            for (int k = 0; k < 3; ++k)
                o[x * 4 + k] = static_cast<uint8_t>(std::min<unsigned>(mul255(result[x * 4 + k], f) + mul255(o[x * 4 + k], inv), o[x * 4 + 3]));
        }
    }
}

} // namespace

std::vector<uint8_t> Document::knockoutTarget(Rect r) const
{
    // Masquage fort (et faible au niveau supérieur) : jusqu'à l'arrière-plan, la transparence sans lui ; dans un
    // groupe isolé, son bas transparent
    std::vector<uint8_t> t(static_cast<size_t>(r.w) * r.h * 4, 0);
    if (!insideIsolated && hasBackground() && layers_.front().visible)
        drawLayer(0, r, t.data(), static_cast<std::ptrdiff_t>(r.w) * 4, layers_.front().opacity, BlendMode::Normal);
    return t;
}

void Document::knockout(int i, Rect r, const uint8_t* target, uint8_t* out, std::ptrdiff_t stride, const std::function<void()>& draw) const
{
    // Règle de PhotoCraft (knockout_with) : dans la forme du calque, ce qui est dessous devient la cible, puis le
    // calque se pose (à son opacité de fond) ; l'opacité du calque dose tout le masquage
    const Layer& l = layers_[static_cast<size_t>(i)];
    const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
    // Forme : l'alpha du contenu (masques compris) ; sans « Les calques transparents définissent la forme », ou
    // pour un réglage, les masques seuls
    std::vector<uint8_t> shape(static_cast<size_t>(r.w) * r.h, 255);
    if (l.advanced.transparencyShapes && !l.adjustment) {
        std::vector<uint8_t> content(static_cast<size_t>(r.w) * r.h * 4, 0);
        if (l.group) {
            const IsolatedScope scope(true);
            compositeInto(i, r, content.data(), ts);
        } else {
            drawLayer(i, r, content.data(), ts, 255, BlendMode::Normal, false);
        }
        for (size_t p = 0; p < shape.size(); ++p) shape[p] = content[p * 4 + 3];
        if (l.group) { // compositeInto rend les calques du groupe, sans les masques du groupe lui-même
            MaskRows masks(l, r, bounds());
            for (int y = 0; masks.any() && y < r.h; ++y) {
                const uint8_t* m = masks.row(r.y + y);
                uint8_t* s = shape.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w);
                for (int x = 0; x < r.w; ++x) s[x] = mul255(s[x], m[x]);
            }
        }
    } else {
        MaskRows masks(l, r, bounds());
        for (int y = 0; y < r.h; ++y)
            if (const uint8_t* m = masks.row(r.y + y)) std::memcpy(shape.data() + static_cast<size_t>(y) * r.w, m, static_cast<size_t>(r.w));
    }
    std::vector<uint8_t> before(static_cast<size_t>(r.w) * r.h * 4);
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        std::memcpy(before.data() + y * ts, o, static_cast<size_t>(ts));
        const uint8_t* t = target + y * ts;
        const uint8_t* s = shape.data() + static_cast<size_t>(y) * r.w;
        for (int x = 0; x < r.w; ++x) {
            if (!s[x]) continue;
            for (int c = 0; c < 4; ++c) o[x * 4 + c] = static_cast<uint8_t>(mul255(o[x * 4 + c], 255 - s[x]) + mul255(t[x * 4 + c], s[x]));
        }
    }
    std::vector<uint8_t> knocked;
    if (l.opacity < 255) {
        knocked.resize(before.size());
        for (int y = 0; y < r.h; ++y) std::memcpy(knocked.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
    }
    draw();
    if (knocked.empty()) return;
    const float rest = 1.f - l.opacity / 255.f;
    for (int y = 0; y < r.h; ++y) {
        uint8_t* o = out + y * stride;
        const uint8_t* b = before.data() + y * ts;
        const uint8_t* kn = knocked.data() + y * ts;
        const uint8_t* s = shape.data() + static_cast<size_t>(y) * r.w;
        for (int x = 0; x < r.w; ++x) {
            if (!s[x]) continue;
            float pm[4];
            for (int c = 0; c < 4; ++c) pm[c] = o[x * 4 + c] + rest * (b[x * 4 + c] - kn[x * 4 + c]);
            const float a = std::clamp(pm[3], 0.f, 255.f);
            o[x * 4 + 3] = static_cast<uint8_t>(std::lround(a));
            for (int c = 0; c < 3; ++c) o[x * 4 + c] = static_cast<uint8_t>(std::lround(std::clamp(pm[c], 0.f, a)));
        }
    }
}

static std::vector<float> maskCoverage(const VectorMask& m, Rect r, Rect canvas, bool eightBit)
{
    std::vector<float> out(static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)));
    const float d = std::isfinite(m.density) ? std::clamp(m.density, 0.f, 1.f) : 1.f;
    const auto dens = [d](float v) { return 1.f - d * (1.f - v); };
    // Couverture du tracé (inversée au besoin) puis densité, sur le rectangle a
    const auto cover = [&](Rect a) {
        std::vector<float> c;
        if (m.path.empty()) c.assign(static_cast<size_t>(a.w) * static_cast<size_t>(a.h), m.inverted ? 0.f : 1.f);
        else {
            c = eightBit ? maskPathCoverage8(m.path, a) : pathCoverage(m.path, a);
            if (m.inverted)
                for (float& v : c) v = 1.f - v;
        }
        for (float& v : c) v = dens(v);
        return c;
    };
    if (out.empty()) return out;
    const float sigma = featherSigma(m.feather);
    if (sigma <= 0 || m.path.empty()) {
        out = cover(r);
        for (float& v : out) v = std::clamp(v, 0.f, 1.f);
        return out;
    }
    // Contour progressif (PhotoCraft, masks::build_mask) : la couverture sur r élargie de la portée du flou, bornée par
    // la zone de travail, floutée avec ses bords prolongés ; ce qui dépasse la zone prend la valeur du bord
    const int halo = static_cast<int>(std::ceil(3 * (sigma + 2)));
    Rect a{r.x - halo, r.y - halo, r.w + 2 * halo, r.h + 2 * halo};
    if (!canvas.empty()) {
        const Rect in = a.intersected(canvas);
        if (!in.empty()) a = in;
    }
    // Loin du tracé, une couverture de 0 ou de 1 se floute en elle-même : la calculer jusqu'à halo pixels de lui donne tout le reste,
    // au bit près
    if (const auto box = m.path.controlBounds(); box && d >= 1.f) {
        a = boxReach(*box, 2 + halo, a);
        if (a.empty()) {
            std::ranges::fill(out, m.inverted ? 1.f : 0.f);
            return out;
        }
    }
    std::vector<float> c = cover(a);
    featherPlane(c, a.w, a.h, sigma);
    for (float& v : c) v = std::clamp(v, 0.f, 1.f);
    const int before = std::clamp(a.x - r.x, 0, r.w), inside = std::clamp(r.right(), a.x, a.right()) - std::clamp(r.x, a.x, a.right());
    for (int y = 0; y < r.h; ++y) {
        const float* const from = &c[static_cast<size_t>(std::clamp(r.y + y, a.y, a.bottom() - 1) - a.y) * static_cast<size_t>(a.w)];
        float* o = std::fill_n(&out[static_cast<size_t>(y) * static_cast<size_t>(r.w)], before, from[0]);
        o = std::copy_n(from + (std::clamp(r.x, a.x, a.right()) - a.x), inside, o);
        std::fill_n(o, r.w - before - inside, from[a.w - 1]);
    }
    return out;
}

std::vector<float> vectorMaskCoverageExact(const VectorMask& m, Rect r, Rect canvas)
{
    return maskCoverage(m, r, canvas, false);
}

std::vector<uint8_t> vectorMaskCoverage(const VectorMask& m, Rect r, Rect canvas)
{
    const std::vector<float> v = maskCoverage(m, r, canvas, true);
    std::vector<uint8_t> out(v.size());
    // L'arrondi de std::lround, exact en double, que le compilateur sait faire plusieurs valeurs à la fois
    for (size_t i = 0; i < v.size(); ++i) out[i] = static_cast<uint8_t>(static_cast<int>(static_cast<double>(v[i] * 255.f) + 0.5));
    return out;
}

int Document::filterMargin(int below, bool whole) const
{
    int margin = -1, clarity = 0;
    const int count = below < 0 ? layerCount() : std::min(below, layerCount());
    for (int i = 0; i < count; ++i) {
        const Layer& l = layer(i);
        if (l.adjustment && l.adjustment->spatial() && l.opacity && shown(i)) {
            if (l.adjustment->needsFullFrame()) return std::max(w_, h_);
            // Les Clartés empilées lisent chacune ce que rend celle du dessous : leurs portées s'ajoutent, à 512 px au plus
            // (PhotoCraft spatial_margin). Au-delà, plus de quatre Clartés, les tuiles peuvent laisser des coutures.
            const int before = clarity;
            clarity += l.adjustment->kind == Adjustment::Kind::ClarityDehaze ? clarityReach(l.adjustment->clarity, l.adjustment->reduced) : 0;
            if (!whole) clarity = std::min(clarity, kMaxClarityMargin);
            margin = std::min(std::max(w_, h_), std::max(0, margin) + clarity - before);
        }
        if (l.filterLayer && l.opacity && shown(i))
            margin = std::min(std::max(w_, h_), std::max(margin, 0) + l.filterLayer->reach());
    }
    return margin;
}

bool Document::readsWholeImage() const
{
    for (int i = 0; i < layerCount(); ++i)
        if (const Layer& l = layer(i); l.adjustment && l.adjustment->needsFullFrame() && l.opacity && shown(i)) return true;
    return false;
}

int Document::retouchReach() const
{
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layer(i);
        if (!l.opacity || !shown(i)) continue;
        if (l.filterLayer || (l.adjustment && (l.adjustment->needsFullFrame() || (l.adjustment->kind == Adjustment::Kind::ClarityDehaze && dehazeReadsImage(l.adjustment->dehaze))))) return -1;
    }
    return std::max(0, filterMargin(-1, true));
}

int Document::filterMarginAt(Rect r, int margin) const
{
    if (margin <= 0) return margin;
    int clarity = 0;
    const Rect wide = Rect{r.x - margin, r.y - margin, r.w + 2 * margin, r.h + 2 * margin}.intersected(bounds());
    bool filtered = false, styled = false;
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layer(i);
        if (!shown(i)) continue;
        // Le flou d'un masque vectoriel dépend du rectangle où il se calcule ; un filtre lit toute sa portée, là où ses masques le montrent
        if (l.vmask && l.vmask->enabled && featherSigma(l.vmask->feather) > 0) return margin;
        if (l.filterLayer && l.opacity && !shownReach(l, wide, true).empty()) return margin;
        filtered = filtered || (l.filterLayer && l.opacity);
        styled = styled || (l.style && l.style->active());
        if (!l.adjustment || !l.adjustment->spatial() || !l.opacity) continue;
        if (dehazeReadsImage(l.adjustment->dehaze)) return margin;
        if (adjustReach(l, wide, true).empty()) continue;
        if (l.adjustment->needsFullFrame()) return margin;
        clarity += clarityReach(l.adjustment->clarity, l.adjustment->reduced);
    }
    // Le dernier bit d'un style à demi transparent dépend des pixels du rectangle entier (NativeCompositor::styled)
    return filtered && styled ? margin : std::min(margin, clarity);
}

int Document::styleMargin() const
{
    return 2 * nestedEffectsMargin(layers_, 0, layers_.size());
}

std::vector<Document::EffectFrame> Document::effectFrames() const
{
    const auto follows = [](const Effect& e) {
        if (!e.enabled) return false;
        if (e.kind == FxKind::GradientOverlay) return e.gradient.align;
        if (e.kind == FxKind::PatternOverlay) return e.link;
        return e.fill != FxFill::Color || (e.kind == FxKind::BevelEmboss && e.texture && e.link);
    };
    std::vector<EffectFrame> frames;
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (l.style && l.style->active() && std::any_of(l.style->items.begin(), l.style->items.end(), follows))
            frames.push_back({l.uid, styleFrame(i), styleFrame(i, true)});
    }
    return frames;
}

Rect Document::styleFrame(int i, bool opaque) const
{
    // Cadre serré des pixels (gardé par identifiant du calque et tuiles, le calcul parcourt tout le calque)
    // Le cadre de chaque tuile est gardé aussi : un coup de pinceau ne fait relire que les siennes
    struct TileFrame {
        std::weak_ptr<const Tile> tile; // l'adresse n'est pas réutilisée tant qu'il existe
        Rect visible, half;             // dans la tuile
    };
    struct Entry {
        std::vector<const void*> tiles;
        int x, y;
        Rect frame, opaque;
        std::unordered_map<const Tile*, TileFrame> each;
    };
    static std::mutex lock, reading;
    static std::unordered_map<uint64_t, Entry> cache;
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (l.group) {
        // Un masque qui révèle tout, sans pixels : les effets du groupe s'étendent sur tout le document, comme dans
        // Photoshop (PhotoCraft, effects_frame)
        if (l.mask && maskRevealsAll(*l.mask)) return bounds();
        Rect f;
        for (int k = subtreeStart(i); k < i; ++k)
            if (!layers_[static_cast<size_t>(k)].group) f = f.united(styleFrame(k));
        return f.empty() ? bounds() : f;
    }
    if (l.fill) return fillFrame(l, bounds());
    // Le cadre à demi opaque ne vaut que pour un calque de pixels (PhotoCraft gradient_overlay_frame_in)
    std::vector<const void*> tiles;
    for (const auto& [key, t] : l.pixels.tiles()) tiles.push_back(t.get());
    std::optional<Entry> kept;
    const auto known = [&](bool take) {
        const std::lock_guard g(lock);
        const auto it = cache.find(l.uid);
        if (it == cache.end()) return false;
        if (it->second.tiles == tiles && it->second.x == l.x && it->second.y == l.y) {
            kept.emplace(Entry{{}, l.x, l.y, it->second.frame, it->second.opaque, {}});
            return true;
        }
        if (take) kept.emplace(std::move(it->second)), cache.erase(it);
        return false;
    };
    const auto result = [&] { return opaque ? kept->opaque : kept->frame; };
    if (known(false)) return result();
    // Un seul fil lit ce calque ; les autres tuiles de l'écran attendent son résultat
    const std::lock_guard once(reading);
    if (known(true)) return result();
    // Les pixels visibles, et ceux d'au moins la moitié de l'opacité
    struct Item {
        const Tile* tile;
        int ox, oy;
        TileFrame frame;
        bool read;
    };
    std::vector<Item> items;
    items.reserve(tiles.size());
    for (const auto& [key, t] : l.pixels.tiles()) {
        Item item{t.get(), tileKeyX(key) * kTile, tileKeyY(key) * kTile, {t, {}, {}}, false};
        if (kept)
            if (const auto it = kept->each.find(t.get()); it != kept->each.end() && it->second.tile.lock() == t) item.frame = it->second, item.read = true;
        items.push_back(std::move(item));
    }
    const auto read = [&](size_t n) {
        Item& item = items[n];
        if (item.read) return;
        int x0[2] = {kTile, kTile}, y0[2] = {kTile, kTile}, x1[2] = {0, 0}, y1[2] = {0, 0};
        const uint8_t* px = item.tile->at(0, 0);
        for (int y = 0; y < kTile; ++y)
            for (int x = 0; x < kTile; ++x)
                if (const uint8_t a = px[(static_cast<size_t>(y) * kTile + static_cast<size_t>(x)) * 4 + 3])
                    for (int k = 0; k < (a >= 128 ? 2 : 1); ++k) {
                        x0[k] = std::min(x0[k], x);
                        x1[k] = std::max(x1[k], x + 1);
                        y0[k] = std::min(y0[k], y);
                        y1[k] = std::max(y1[k], y + 1);
                    }
        if (x0[0] < x1[0]) item.frame.visible = {x0[0], y0[0], x1[0] - x0[0], y1[0] - y0[0]};
        if (x0[1] < x1[1]) item.frame.half = {x0[1], y0[1], x1[1] - x0[1], y1[1] - y0[1]};
    };
    if (std::count_if(items.begin(), items.end(), [](const Item& item) { return !item.read; }) > 8) parallelFor(items.size(), read);
    else
        for (size_t n = 0; n < items.size(); ++n) read(n);
    Rect f, solid;
    std::unordered_map<const Tile*, TileFrame> each;
    for (Item& item : items) {
        const int ox = item.ox + l.x, oy = item.oy + l.y;
        if (!item.frame.visible.empty()) f = f.united(item.frame.visible.translated(ox, oy));
        if (!item.frame.half.empty()) solid = solid.united(item.frame.half.translated(ox, oy));
        each.emplace(item.tile, std::move(item.frame));
    }
    const std::lock_guard g(lock);
    if (cache.size() > 4096) cache.clear();
    cache[l.uid] = {std::move(tiles), l.x, l.y, f, solid, std::move(each)};
    return opaque ? solid : f;
}

int Document::hiddenMasks(const Layer& l) const
{
    if (!l.style || !l.style->active() || l.adjustment) return 0;
    int m = 0;
    if (l.advanced.maskHidesEffects && l.mask && l.mask->shown()) m |= 1;
    if (l.advanced.vmaskHidesEffects && l.vmask && l.vmask->enabled) m |= 2;
    return m;
}

namespace {

// Empreinte d'un calque pour le cache des cartes d'effets : tout ce dont dépend son contenu (pixels et masques par
// leurs tuiles partagées, qu'une modification remplace ; texte, remplissage, réglage et style par leurs pointeurs
// partagés, remplacés eux aussi)
struct MaskSig {
    int x = 0, y = 0;
    bool enabled = false, linked = false, inverted = false;
    MaskOp op = MaskOp::Intersect;
    float density = 1, feather = 0;
    Rgba8 fill{};
    TileBuffer::Map tiles;
    uint64_t revision = 0;
    bool operator==(const MaskSig&) const = default;
};
struct LayerSig {
    uint64_t uid = 0;
    int x = 0, y = 0, depth = 0;
    bool visible = true, group = false, clipped = false, background = false, shape = false, frame = false, unfilled = false;
    uint8_t opacity = 255, fillOpacity = 255;
    BlendMode blend = BlendMode::Normal;
    TileBuffer::Map tiles;
    Rgba8 fillValue{};
    std::vector<MaskSig> masks;
    std::optional<VectorMask> vmask;
    std::optional<ShapeStroke> stroke;
    std::shared_ptr<const TextContent> text;
    std::shared_ptr<const Adjustment> adjustment;
    std::shared_ptr<const FilterLayer> filterLayer;
    std::shared_ptr<const FillContent> fill;
    std::shared_ptr<const LayerStyle> style;
    AdvancedBlending advanced;
    std::optional<Artboard> artboard;
    // Empreinte légère : les révisions des tampons à la place de leurs tables de tuiles
    uint64_t revision = 0;
    bool operator==(const LayerSig&) const = default;
};

// light : sans copier les tables de tuiles, pour une empreinte refaite à chaque tuile
LayerSig layerSig(const Layer& l, bool light = false)
{
    LayerSig g;
    g.uid = l.uid;
    g.x = l.x;
    g.y = l.y;
    g.depth = l.depth;
    g.visible = l.visible;
    g.group = l.group;
    g.clipped = l.clipped;
    g.background = l.background;
    g.shape = l.shape;
    g.frame = l.frame;
    g.opacity = l.opacity;
    g.fillOpacity = l.fillOpacity;
    g.unfilled = l.unfilled();
    g.blend = l.blend;
    if (light) g.revision = l.pixels.revision();
    else g.tiles = l.pixels.tiles();
    g.fillValue = l.pixels.fillValue();
    if (l.mask)
        l.mask->each([&](const LayerMask& m) {
            MaskSig s{m.x, m.y, m.enabled, m.linked, m.inverted, m.op, m.density, m.feather, m.pixels.fillValue(), {}, 0};
            if (light) s.revision = m.pixels.revision();
            else s.tiles = m.pixels.tiles();
            g.masks.push_back(std::move(s));
        });
    g.vmask = l.vmask;
    g.stroke = l.stroke;
    g.text = l.text;
    g.adjustment = l.adjustment;
    g.filterLayer = l.filterLayer;
    g.fill = l.fill;
    g.style = l.style;
    g.advanced = l.advanced;
    g.artboard = l.artboard;
    return g;
}

// Cartes des effets d'un calque, gardées d'une tuile à l'autre : le style, la zone et l'empreinte des calques qui
// font son contenu (le calque, ses enfants, ses calques écrêtés)
struct StyleMapsEntry {
    uint64_t uid = 0, kind = 0;
    bool clipBase = false;
    Rect area, frame, canvas;
    std::vector<uint8_t> style;
    std::vector<LayerSig> layers;
    std::shared_future<std::shared_ptr<const EffectMaps>> maps;
};

} // namespace

// Lumière lit toute l'image : elle se compose d'un bloc, et les demandes simultanées de la pyramide partagent ce rendu, invalidé
// comme les cartes de style. Les dernières compositions de documents différents sont gardées, dans une limite de mémoire ; une
// seule par document et par taille. Une composition écartée se retrouve tant que quelqu'un la tient (spatialHold).
struct Document::SpatialEntry {
    Rect bounds;
    DocumentColor color;
    std::vector<uint8_t> light;
    std::vector<LayerSig> layers;
    float gamma; // celui des textes
    std::mutex computing;
    std::shared_ptr<const CompositePixels> result; // vide : à calculer, sous computing
    size_t bytes() const { return static_cast<size_t>(bounds.w) * static_cast<size_t>(bounds.h) * sizeof(CompositePixels::value_type); }
};

std::shared_ptr<Document::SpatialEntry> Document::spatialEntry() const
{
    constexpr size_t kMostEntries = 6, kMostBytes = size_t(1) << 30; // la dernière est toujours gardée
    static std::mutex mutex;
    static std::vector<std::shared_ptr<SpatialEntry>> kept; // la plus récente à la fin
    static std::vector<std::weak_ptr<SpatialEntry>> known;
    auto fresh = std::make_shared<SpatialEntry>();
    fresh->bounds = bounds();
    fresh->color = color;
    fresh->light = encodeLight(light);
    fresh->gamma = textBlendGamma();
    fresh->layers.reserve(layers_.size());
    for (const Layer& layer : layers_) fresh->layers.push_back(layerSig(layer));
    const auto sameDocument = [&](const SpatialEntry& e) {
        return e.bounds == fresh->bounds && std::ranges::any_of(e.layers, [&](const LayerSig& a) {
                   return std::ranges::any_of(fresh->layers, [&](const LayerSig& b) { return a.uid == b.uid; });
               });
    };
    std::vector<std::shared_ptr<SpatialEntry>> dropped; // libérées hors du verrou
    const std::lock_guard guard(mutex);
    std::erase_if(known, [](const auto& e) { return e.expired(); });
    std::shared_ptr<SpatialEntry> entry;
    for (const auto& w : known)
        if (auto e = w.lock(); e && e->bounds == fresh->bounds && e->color == fresh->color && e->light == fresh->light && e->gamma == fresh->gamma && e->layers == fresh->layers) {
            entry = std::move(e);
            break;
        }
    if (!entry) {
        entry = fresh;
        known.push_back(entry);
    }
    if (!kept.empty() && kept.back() == entry) return entry;
    size_t bytes = entry->bytes(), count = 1;
    std::vector<std::shared_ptr<SpatialEntry>> next;
    for (auto it = kept.rbegin(); it != kept.rend(); ++it) {
        if (*it == entry) continue;
        if (sameDocument(**it) || count >= kMostEntries || bytes + (*it)->bytes() > kMostBytes) {
            dropped.push_back(std::move(*it));
            continue;
        }
        ++count;
        bytes += (*it)->bytes();
        next.insert(next.begin(), std::move(*it));
    }
    next.push_back(entry);
    kept = std::move(next);
    return entry;
}

std::shared_ptr<const Document::CompositePixels> Document::spatialComposite(const std::function<CompositePixels()>& render) const
{
    const auto entry = spatialEntry();
    // Un seul fil calcule, les autres l'attendent. S'il est abandonné ou manque de mémoire, le suivant recommence
    const std::lock_guard one(entry->computing);
    if (!entry->result) entry->result = std::make_shared<const CompositePixels>(render());
    return entry->result;
}

std::shared_ptr<const void> Document::spatialHold() const
{
    return readsWholeImage() ? spatialEntry() : nullptr;
}

// Ce dont dépend une couleur du voile (PhotoCraft haze_key) : les calques jusqu'au plus haut calque Correction du voile
// visible, avec le reste de son bloc du premier niveau et les calques qui y sont écrêtés (un groupe qui en porte est
// rendu isolé, ce qui change ce que lit un réglage à l'intérieur). Une retouche au-dessus laisse les couleurs comme
// elles étaient ; les curseurs de ce plus haut calque aussi, qui ne changent pas ce qu'il reçoit.
std::shared_ptr<const Document::HazeColors> Document::hazeColors() const
{
    using Result = std::shared_ptr<const HazeColors>;
    const auto dehazes = [&](int i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        return l.adjustment && l.adjustment->kind == Adjustment::Kind::ClarityDehaze && dehazeReadsImage(l.adjustment->dehaze) && l.opacity && shown(i);
    };
    int top = layerCount() - 1;
    while (top >= 0 && !dehazes(top)) --top;
    static const Result none = std::make_shared<const HazeColors>();
    if (top < 0) return none;
    // Sous un calque Lumière, chaque rendu couvre déjà toute la zone de travail : chaque calque y voit tout ce qu'il reçoit
    if (readsWholeImage()) return none;
    int end = top;
    while (parentOf(end) >= 0) end = parentOf(end);
    while (end + 1 < layerCount()) {
        // Le bloc suivant du premier niveau, s'il est écrêté
        int next = end + 1;
        while (parentOf(next) >= 0) next = parentOf(next);
        if (!layers_[static_cast<size_t>(next)].clipped) break;
        end = next;
    }
    std::vector<LayerSig> signatures;
    signatures.reserve(static_cast<size_t>(end) + 1);
    for (int i = 0; i <= end; ++i) {
        signatures.push_back(layerSig(layers_[static_cast<size_t>(i)], true));
        if (i == top) signatures.back().adjustment = nullptr;
    }
    struct Entry {
        Rect bounds;
        DocumentColor color;
        std::vector<uint8_t> light;
        std::vector<LayerSig> layers;
        float gamma; // celui des textes
        std::shared_future<Result> result;
    };
    static std::mutex mutex;
    static std::vector<std::shared_ptr<Entry>> cache;
    const auto lighting = encodeLight(light);
    std::shared_ptr<Entry> entry;
    std::promise<Result> pending;
    bool compute = false;
    {
        const std::lock_guard guard(mutex);
        for (const auto& e : cache)
            if (e->bounds == bounds() && e->color == color && e->light == lighting && e->layers == signatures && e->gamma == textBlendGamma()) {
                entry = e;
                break;
            }
        if (!entry) {
            entry = std::make_shared<Entry>(Entry{bounds(), color, lighting, std::move(signatures), textBlendGamma(), pending.get_future().share()});
            // Peu de documents ouverts à la fois montrent un tel calque
            if (cache.size() >= 4) cache.erase(cache.begin());
            cache.push_back(entry);
            compute = true;
        }
    }
    if (compute) {
        try {
            pending.set_value(std::make_shared<const HazeColors>(findHazeColors()));
        } catch (...) {
            // Un calcul abandonné n'est pas gardé : le prochain rendu le refait
            pending.set_exception(std::current_exception());
            const std::lock_guard guard(mutex);
            std::erase(cache, entry);
        }
    }
    try {
        return entry->result.get();
    } catch (const Cancelled&) { // le fil qui calculait est abandonné, pas forcément celui-ci
        cancellationPoint();
        return hazeColors();
    }
}

bool Document::inArtboard(int i) const
{
    for (int up = parentOf(i); up >= 0; up = parentOf(up)) i = up;
    return layer(i).artboard || layer(i).fromArtboard;
}

bool Document::strokeOnCanvas(int i) const { return layer(i).group && !inArtboard(i); }

std::optional<Rect> Document::styleGradientBox(int i) const
{
    // Une Incrustation en dégradé alignée sur un calque de pixels s'étend sur ses pixels d'au moins 50 % d'opacité
    // (PhotoCraft, gradient_overlay_frame_in)
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (l.group || l.fill || l.text || l.smart || !l.advanced.transparencyShapes || color.format.sample == SampleType::F32) return std::nullopt;
    const Rect solid = styleFrame(i, true);
    return solid.empty() ? std::nullopt : std::optional<Rect>(solid);
}

namespace {

// Les tuiles qui diffèrent d'une table à l'autre, en coordonnées du document
void changedTiles(const TileBuffer::Map& was, const TileBuffer::Map& now, int x, int y, std::vector<Rect>& out)
{
    const auto add = [&](uint64_t key) { out.push_back({tileKeyX(key) * kTile + x, tileKeyY(key) * kTile + y, kTile, kTile}); };
    for (const auto& [key, t] : now)
        if (const auto it = was.find(key); it == was.end() || it->second != t) add(key);
    for (const auto& [key, t] : was)
        if (!now.contains(key)) add(key);
}

// Les cartes d'une entrée neuve. Pendant un trait, seules quelques tuiles du calque diffèrent de celles des cartes d'avant :
// la forme n'est relue que là, et si elle n'a pas changé (peinture sur des pixels opaques), ces cartes servent encore
std::shared_ptr<const EffectMaps> makeStyleMaps(const Document& doc, const Layer& l, bool alone, const StyleMapsEntry& e, std::shared_ptr<StyleMapsEntry> previous,
                                                const std::function<void(Rect, float*)>& shapeOf,
                                                const std::function<std::shared_ptr<const EffectMaps>(std::vector<float>, Rect, Rect)>& make)
{
    const Rect area = e.area;
    const auto w = static_cast<size_t>(std::max(area.w, 0));
    const size_t cells = w * static_cast<size_t>(std::max(area.h, 0));
    std::vector<float> shape;
    const auto at = [&](int x, int y) { return shape.data() + static_cast<size_t>(y - area.y) * w + (x - area.x); };
    // Un calque de pixels seul : sa forme en un point ne dépend que de ses pixels et de ses masques en ce point
    const bool local = alone && !l.group && !l.fill && !l.text && !l.adjustment && !l.filterLayer && !l.frame && !l.shape;
    std::shared_ptr<const EffectMaps> before;
    std::vector<Rect> changed;
    if (local && previous && previous->canvas == e.canvas && previous->style == e.style && previous->layers.size() == 1 && e.layers.size() == 1 &&
        !e.layers[0].fillValue.a && previous->maps.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        LayerSig was = previous->layers[0];
        const LayerSig& now = e.layers[0];
        changedTiles(was.tiles, now.tiles, l.x, l.y, changed);
        was.tiles = now.tiles;
        for (size_t k = 0; k < now.masks.size() && was.masks.size() == now.masks.size(); ++k) {
            const MaskSig& m = now.masks[k];
            if (m.feather != 0) continue;
            changedTiles(was.masks[k].tiles, m.tiles, m.x, m.y, changed);
            was.masks[k].tiles = m.tiles;
        }
        // Sans l'alpha du calque, la forme vaut 1 hors des masques : la zone est alors toujours la même
        if (was == now && (previous->area == area || l.advanced.transparencyShapes)) {
            try {
                before = previous->maps.get();
            } catch (...) {
            }
        }
    }
    if (before) {
        // La forme n'est relue que dans ces tuiles, et les cartes ne sont refaites qu'autour de ce qu'elle a de nouveau
        const Rect both = area.united(previous->area);
        // Le cadre vient des pixels de 8 bits : des valeurs plus faibles, en 16 et 32 bits, restent hors de lui. Quand la zone
        // grandit, les tuiles qu'elle découvre se lisent donc aussi
        if (area.intersected(previous->area) != area) {
            for (const auto& [key, t] : l.pixels.tiles()) {
                const Rect tile{tileKeyX(key) * kTile + l.x, tileKeyY(key) * kTile + l.y, kTile, kTile}, seen = tile.intersected(area);
                if (seen.intersected(previous->area) != seen) changed.push_back(tile);
            }
        }
        std::vector<std::vector<float>> values(changed.size());
        const auto read = [&](size_t n) {
            const Rect part = changed[n] = changed[n].intersected(both);
            if (part.empty()) return;
            const EffectShapeScope shapeScope(&doc);
            values[n].resize(static_cast<size_t>(part.w) * static_cast<size_t>(part.h));
            shapeOf(part, values[n].data());
            for (int y = 0; y < part.h; ++y)
                for (int x = 0; x < part.w; ++x)
                    if (!area.contains(part.x + x, part.y + y)) values[n][static_cast<size_t>(y) * static_cast<size_t>(part.w) + static_cast<size_t>(x)] = 0;
        };
        if (changed.size() > 2) parallelFor(changed.size(), read);
        else
            for (size_t n = 0; n < changed.size(); ++n) read(n);
        if (auto maps = updateEffectMaps(before, area, e.frame, changed, values)) return maps;
        before.reset();
    }
    shape.assign(cells, 0.f);
    // Les tuiles de 8 bits d'un groupe se dessinent d'un bloc ; en flottant, par bandes : le calque entier prendrait trop de mémoire
    const int band = local ? 64 : e.kind ? 256 : std::max(area.h, 1);
    const auto fill = [&](size_t n) {
        const int y = static_cast<int>(n) * band;
        const EffectShapeScope shapeScope(&doc);
        shapeOf({area.x, area.y + y, area.w, std::min(band, area.h - y)}, at(area.x, area.y + y));
    };
    const auto bands = static_cast<size_t>((area.h + band - 1) / band);
    if (local) parallelFor(bands, fill);
    else
        for (size_t n = 0; n < bands; ++n) fill(n);
    previous.reset();
    const EffectShapeScope shapeScope(&doc);
    return make(std::move(shape), area, e.frame);
}

} // namespace

// Le cadre d'un remplissage non aligné, ou d'un groupe qui en contient un, est toute la zone de travail : les cartes n'ont
// besoin que de ce qu'il montre et de la portée des effets. Le cadre lui-même, où se posent dégradés et motifs, ne change pas.
Rect Document::styleMapsArea(int i, const std::vector<int>& clipRun, Rect all, bool native) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    if ((!l.fill && !l.group) || l.artboard || l.frame || hiddenMasks(l) || (!l.advanced.transparencyShapes && (l.group || l.showsFillRendering()))) return all;
    // Le flou d'un masque vectoriel dépend du rectangle où il se calcule
    const auto feathered = [&](int top) {
        for (int k = subtreeStart(top); k <= top; ++k)
            if (const Layer& in = layers_[static_cast<size_t>(k)]; in.vmask && in.vmask->enabled && featherSigma(in.vmask->feather) > 0) return true;
        return false;
    };
    if (feathered(i) || std::any_of(clipRun.begin(), clipRun.end(), feathered)) return all;
    const auto around = effectMapsAround(*l.style, all);
    if (!around) return all;
    const Rect beyond{all.x, all.y, std::max(0, std::min(0, all.right()) - all.x), all.h}, rest{all.x + beyond.w, all.y, all.w - beyond.w, all.h};
    Rect seen;
    for (const Rect& part : {beyond, rest})
        if (!part.empty()) seen = seen.united(contentReach(i, part, native, true));
    if (seen.empty()) return {all.x, all.y, 1, 1}; // une forme vide
    return all.intersected({seen.x - *around, seen.y - *around, seen.w + 2 * *around, seen.h + 2 * *around});
}

// Ce dont se forment les effets d'un groupe : ses calques et leurs propres effets, qui débordent du cadre de leurs pixels (PhotoCraft #3274)
Rect Document::effectsSource(int i, Rect frame) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    if (!l.group || l.artboard || l.frame) return frame;
    for (int c : childrenOf(i)) {
        const Layer& child = layers_[static_cast<size_t>(c)];
        if (!child.visible || child.adjustment || child.filterLayer) continue;
        const bool styled = child.style && child.style->active();
        if (!styled && !child.group) continue; // déjà dans le cadre
        const Rect own = effectsSource(c, styleFrame(c));
        if (own.empty()) continue;
        const int m = styled ? effectsMargin(*child.style) : 0;
        frame = frame.united({own.x - m, own.y - m, own.w + 2 * m, own.h + 2 * m});
    }
    return frame;
}

std::shared_ptr<const EffectMaps> Document::styleMaps(int i, const std::vector<int>& clipRun, Rect frame, Rect r, uint64_t kind, bool around,
                                                      const std::function<void(Rect, float*)>& shapeOf,
                                                      const std::function<std::shared_ptr<const EffectMaps>(std::vector<float>, Rect, Rect)>& make) const
{
    const Layer& l = layers_[static_cast<size_t>(i)];
    const bool clipBase = !clipRun.empty(), overrideShape = !l.advanced.transparencyShapes;
    // Les effets d'un pixel viennent de la forme à moins de leur portée : ils sont calculés une fois sur le calque
    // agrandi de cette portée et gardés pour les rectangles suivants (sans quoi chaque tuile refait les ombres,
    // lueurs et distances de tout son voisinage)
    // La zone des cartes : la forme et la portée des effets (effectsMargin compte déjà deux pixels de plus)
    const Rect extent = overrideShape || frame.empty() ? bounds() : effectsSource(i, frame);
    const int reach = effectsMargin(*l.style);
    const Rect all{extent.x - reach, extent.y - reach, extent.w + 2 * reach, extent.h + 2 * reach};
    const Rect area = styleMapsArea(i, clipRun, all, kind != 0);
    // Au-delà de la portée des effets, un remplissage peut encore peindre hors
    // de la zone de travail, sauf lors du calcul de la forme d'un groupe.
    if ((around ? all : area).intersected(r).empty()) {
        if (buildingEffectShape() || r.intersected(bounds()) == r) return nullptr;
        if (std::none_of(layers_.begin() + subtreeStart(i), layers_.begin() + i + 1, [](const Layer& child) { return child.fill != nullptr; })) return nullptr;
    }
    // L'empreinte des calques du contenu : sans redessiner la zone, on sait si les cartes gardées valent encore
    std::vector<LayerSig> layers;
    const auto addSubtree = [&](int k) {
        for (int j = subtreeStart(k); j <= k; ++j) layers.push_back(layerSig(layers_[static_cast<size_t>(j)]));
    };
    addSubtree(i);
    for (int c : clipRun) addSubtree(c);
    // Le style et l'éclairage global (encodeStyle ne l'écrit pas)
    std::vector<uint8_t> style = encodeStyle(*l.style);
    const std::vector<uint8_t> lit = encodeLight(light);
    style.insert(style.end(), lit.begin(), lit.end());
    static std::mutex lock;
    static std::vector<std::shared_ptr<StyleMapsEntry>> cache;
    std::shared_future<std::shared_ptr<const EffectMaps>> maps;
    std::promise<std::shared_ptr<const EffectMaps>> made;
    std::shared_ptr<StyleMapsEntry> mine, previous; // l'entrée à calculer, et les cartes qu'elle remplace
    {
        const std::lock_guard g(lock);
        for (const auto& e : cache)
            if (e->uid == l.uid && e->kind == kind && e->clipBase == clipBase && e->area == area && e->frame == frame && e->canvas == bounds() && e->style == style &&
                e->layers == layers) {
                maps = e->maps;
                break;
            }
        if (!maps.valid()) {
            auto e = std::make_shared<StyleMapsEntry>();
            *e = {l.uid, kind, clipBase, area, frame, bounds(), style, std::move(layers), made.get_future().share()};
            maps = e->maps;
            // Une entrée par calque, et peu de calques : la mémoire d'une grande zone compte
            std::erase_if(cache, [&](const auto& c) {
                if (c->uid != l.uid || c->kind != kind || c->clipBase != clipBase) return false;
                previous = c;
                return true;
            });
            if (cache.size() >= 6) cache.erase(cache.begin());
            cache.push_back(e);
            mine = std::move(e);
        }
    }
    if (mine) {
        // Cette tuile calcule ; les autres l'attendent
        // À gauche de l'origine, la couverture exacte d'un tracé dépend au dernier bit du bord où commence le calcul : la forme
        // se lit alors depuis celui de la zone entière
        const auto fromEdge = [&](Rect part, float* values) {
            const Rect wide{all.x, part.y, part.right() - all.x, part.h};
            std::vector<float> read(static_cast<size_t>(wide.w) * static_cast<size_t>(wide.h));
            shapeOf(wide, read.data());
            for (int y = 0; y < part.h; ++y)
                std::copy_n(read.data() + static_cast<size_t>(y + 1) * static_cast<size_t>(wide.w) - part.w, part.w, values + static_cast<size_t>(y) * static_cast<size_t>(part.w));
        };
        const bool shifted = kind && all.x < 0 && area.x != all.x;
        try {
            made.set_value(makeStyleMaps(*this, l, clipRun.empty(), *mine, std::move(previous), shifted ? std::function<void(Rect, float*)>(fromEdge) : shapeOf, make));
        } catch (...) {
            // Un calcul abandonné n'est pas gardé : le prochain rendu le refait
            made.set_exception(std::current_exception());
            const std::lock_guard g(lock);
            std::erase(cache, mine);
        }
    }
    try {
        return maps.get();
    } catch (const Cancelled&) { // le fil qui calculait est abandonné, pas forcément celui-ci
        cancellationPoint();
        return styleMaps(i, clipRun, frame, r, kind, around, shapeOf, make);
    }
}

void Document::compositeStyled(int i, const std::function<void(Rect, uint8_t*)>& render, const std::vector<int>& clipRun, BlendMode blend, uint8_t opacity,
                               uint8_t* out, std::ptrdiff_t stride, Rect r) const
{
    // Règles de PhotoCraft : sans « Les calques transparents définissent la forme », les effets couvrent tout le
    // calque (ses masques) ; un masque qui masque les effets s'applique au calque et à ses effets finis
    const Layer& l = layers_[static_cast<size_t>(i)];
    const int hidden = hiddenMasks(l);
    const EffectShape from = hidden & 2 && l.advanced.transparencyShapes ? EffectShape::Content : effectShape(l, bounds());
    const bool overrideShape = from == EffectShape::Layer;
    const auto shapeOf = [&](Rect area, float* shape) {
        const size_t w = static_cast<size_t>(area.w);
        if (overrideShape) {
            MaskRows masks(l, area, bounds(), 3 & ~hidden);
            for (int y = 0; y < area.h; ++y, shape += w) {
                const uint8_t* m = masks.row(area.y + y);
                for (size_t x = 0; x < w; ++x) shape[x] = m ? m[x] / 255.f : 1.f;
            }
            return;
        }
        if (from == EffectShape::Path) {
            const Rect wide{area.x - 1, area.y - 1, area.w + 2, area.h + 2};
            std::vector<uint8_t> pixels(static_cast<size_t>(wide.w) * static_cast<size_t>(wide.h) * 4, 0);
            drawLayer(i, wide, pixels.data(), static_cast<std::ptrdiff_t>(wide.w) * 4, 255, BlendMode::Normal, false, 2);
            std::vector<float> alpha(pixels.size() / 4);
            for (size_t p = 0; p < alpha.size(); ++p) alpha[p] = pixels[p * 4 + 3] / 255.f;
            const std::vector<float> all = pathEffectShape(l, area, bounds(), alpha);
            MaskRows masks(l, area, bounds(), 1 & ~hidden);
            for (int y = 0; y < area.h; ++y) {
                const uint8_t* m = masks.row(area.y + y);
                for (size_t x = 0, p = static_cast<size_t>(y) * w; x < w; ++x, ++p) shape[p] = all[p] * (m ? m[x] / 255.f : 1.f);
            }
            return;
        }
        // L'alpha du contenu
        std::vector<uint8_t> content(w * static_cast<size_t>(area.h) * 4, 0);
        render(area, content.data());
        for (size_t p = 0; p < content.size() / 4; ++p) shape[p] = content[p * 4 + 3] / 255.f;
    };
    const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
    std::vector<uint8_t> before;
    if (hidden) {
        before.resize(static_cast<size_t>(r.w) * r.h * 4);
        for (int y = 0; y < r.h; ++y) std::memcpy(before.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
    }
    const BlendMode mode = blend == BlendMode::PassThrough ? BlendMode::Normal : blend;
    const Rect frame = styleFrame(i);
    const auto make = [&](std::vector<float> shape, Rect area, Rect on) {
        return computeEffectMaps(*l.style, light, std::move(shape), area, on, {}, true, l.fill && overrideShape ? std::optional<Rect>(bounds()) : std::nullopt);
    };
    if (const auto maps = styleMaps(i, clipRun, frame, r, 0, false, shapeOf, make)) {
        const auto tile = cropEffectMaps(*maps, r, from, softEdge(l));
        std::vector<uint8_t> local(static_cast<size_t>(r.w) * r.h * 4, 0);
        render(r, local.data());
        // Le contour d'un calque de forme, repeint par-dessus les effets intérieurs (dosé par le seul masque de fusion). Celui d'une
        // forme sans fond est tout le calque : ils le couvrent (PhotoCraft #16271)
        std::vector<float> vstroke;
        if (!l.unfilled() && l.fill && l.shape && l.stroke && l.vmask && l.vmask->enabled && l.stroke->width > 0 && l.stroke->opacity > 0) {
            const ShapeStroke& st = *l.stroke;
            const auto aligned = alignedShapeMask(l);
            const auto& mask = aligned ? *aligned : *l.vmask;
            const std::vector<float> cov = strokeCoverage8(mask.path, st, r);
            StrokeRow brush(st, mask, bounds(), r);
            MaskRows pixelMask(l, r, bounds(), 1 & ~hidden);
            vstroke.resize(static_cast<size_t>(r.w) * r.h * 4);
            for (int y = 0; y < r.h; ++y) {
                const uint8_t* pv = pixelMask.row(r.y + y);
                for (int x = 0; x < r.w; ++x) {
                    float* o = vstroke.data() + (static_cast<size_t>(y) * r.w + x) * 4;
                    o[3] = cov[static_cast<size_t>(y) * r.w + x] * st.opacity * (pv ? pv[x] / 255.f : 1.f);
                    const auto color = brush.get(x, y, o[3]);
                    for (int k = 0; k < 3; ++k) o[k] = std::clamp(color[k], 0.f, 1.f);
                }
            }
        }
        paintEffects(*tile, *l.style, mode, opacity, l.unfilled() ? uint8_t(255) : l.fillOpacity, local.data(), frame, bounds(), out, stride, r,
                     from, l.advanced.blendInterior, styleGradientBox(i),
                     vstroke.empty() ? nullptr : vstroke.data(), strokeOnCanvas(i), textGamma(l));
    }
    if (!hidden) return;
    MaskRows hide(l, r, bounds(), hidden);
    for (int y = 0; y < r.h; ++y) {
        const uint8_t* m = hide.row(r.y + y);
        if (!m) continue;
        uint8_t* o = out + y * stride;
        const uint8_t* b = before.data() + y * ts;
        for (int x = 0; x < r.w; ++x)
            for (int c = 0; c < 4; ++c) o[x * 4 + c] = static_cast<uint8_t>(mul255(b[x * 4 + c], 255 - m[x]) + mul255(o[x * 4 + c], m[x]));
    }
}

void Document::drawLayer(int i, Rect r, uint8_t* out, std::ptrdiff_t stride, uint8_t opacity, BlendMode blend, bool withStyle, int maskUse) const
{
    if (withStyle) {
        const Layer& sl = layers_[static_cast<size_t>(i)];
        if (sl.style && sl.style->active() && !sl.adjustment) {
            // Style de calque : le contenu du calque (masques compris, sauf ceux qui masquent les effets) sur le
            // rectangle agrandi, puis ses effets
            const int use = 3 & ~hiddenMasks(sl);
            compositeStyled(
                i, [&](Rect area, uint8_t* buf) { drawLayer(i, area, buf, static_cast<std::ptrdiff_t>(area.w) * 4, 255, BlendMode::Normal, false, use); }, {},
                blend, opacity, out, stride, r);
            return;
        }
    }
    const auto row = [&](uint8_t* base, std::ptrdiff_t st, int x, int y) { return base + (y - r.y) * st + static_cast<std::ptrdiff_t>(x - r.x) * 4; };
    std::vector<uint8_t> masked(static_cast<size_t>(std::max(r.w, kTile)) * 4);
    std::optional<Layer> rendering;
    if (layers_[static_cast<size_t>(i)].showsFillRendering()) rendering = renderedFillLayer(layers_[static_cast<size_t>(i)]);
    const Layer& l = rendering ? *rendering : layers_[static_cast<size_t>(i)];
    MaskRows rows(l, r, bounds(), maskUse);

    if (l.adjustment) {
        adjustWithMasks(l, rows, r, out, stride);
        return;
    }
    if (l.fill) {
        // Calque de remplissage : son contenu calculé ligne par ligne, dosé par le masque
        const Rect frame = fillFrame(l, bounds());
        const Rect input = buildingEffectShape() && !l.fillsPastCanvas() ? r.intersected(bounds()) : r;
        // Calque de forme avec un contour : le contour par-dessus le fond, dosé par le seul masque de fusion ; le
        // Fond du panneau Calques ne dose que le fond (PhotoCraft, merge_shape_stroke)
        const bool stroked = l.shape && l.stroke && l.vmask && l.vmask->enabled && l.stroke->width > 0 && l.stroke->opacity > 0;
        std::vector<float> strokeCov;
        std::optional<StrokeRow> brush;
        std::optional<MaskRows> pixelMask;
        if (stroked) {
            const auto& mask = rows.renderedMask(l);
            strokeCov = strokeCoverage8(mask.path, *l.stroke, r);
            brush.emplace(*l.stroke, mask, bounds(), r);
            pixelMask.emplace(l, r, bounds(), maskUse & 1);
        }
        const uint8_t fillOpacity = withStyle || l.unfilled() ? l.fillOpacity : uint8_t(255);
        // Une couleur unie donne la même ligne partout
        std::vector<uint8_t> plain;
        if (l.fill->kind == FillContent::Kind::Solid && !input.empty()) {
            plain.resize(static_cast<size_t>(input.w) * 4);
            renderFillRow(*l.fill, frame, input.x, input.y, input.w, plain.data());
        }
        const bool inBlend = fillOpacity > 0 && fillOpacity < 255 && fillIsSpecial(blend);
        for (int y = 0; y < r.h; ++y) {
            if (input != r) std::fill_n(masked.data(), static_cast<size_t>(r.w) * 4, uint8_t(0));
            if (!input.empty() && r.y + y >= input.y && r.y + y < input.bottom()) {
                uint8_t* const at = masked.data() + static_cast<size_t>(input.x - r.x) * 4;
                if (plain.empty()) renderFillRow(*l.fill, frame, input.x, r.y + y, input.w, at, static_cast<bool>(l.shape));
                else std::copy(plain.begin(), plain.end(), at);
            }
            if (const uint8_t* values = rows.row(r.y + y))
                for (int x = 0; x < r.w; ++x)
                    for (int k = 0; k < 4; ++k) masked[static_cast<size_t>(x) * 4 + k] = mul255(masked[static_cast<size_t>(x) * 4 + k], values[x]);
            if (!stroked) {
                blendRowFill(out + y * stride, masked.data(), r.w, opacity, fillOpacity, blend, r.x, r.y + y);
                continue;
            }
            const uint8_t* pv = pixelMask->row(r.y + y);
            const float* cov = strokeCov.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w);
            const ShapeStroke& st = *l.stroke;
            for (int x = 0; x < r.w; ++x) {
                uint8_t* m = masked.data() + static_cast<size_t>(x) * 4;
                if (!inBlend && fillOpacity != 255)
                    for (int k = 0; k < 4; ++k) m[k] = mul255(m[k], fillOpacity);
                float a = cov[x] * st.opacity * (pv ? pv[x] / 255.0f : 1.0f);
                const auto color = brush->get(x, y, a);
                if (a <= 0) continue;
                const float keep = 1 - a;
                for (int k = 0; k < 3; ++k)
                    m[k] = static_cast<uint8_t>(std::lround(std::clamp(color[static_cast<size_t>(k)], 0.0f, 1.0f) * 255 * a + m[k] * keep));
                m[3] = static_cast<uint8_t>(std::lround(255 * a + m[3] * keep));
            }
            blendRowFill(out + y * stride, masked.data(), r.w, opacity, inBlend ? fillOpacity : 255, blend, r.x, r.y + y);
        }
        return;
    }

    if (l.group) {
        const std::ptrdiff_t ts = static_cast<std::ptrdiff_t>(r.w) * 4;
        // Une opacité de fond réduite ou Fusion si isolent le groupe du plan, comme en profondeur native.
        if (l.artboard && withStyle) {
            if (blend == BlendMode::PassThrough && (l.fillOpacity < 255 || l.advanced.blendIfActive())) blend = BlendMode::Normal;
            opacity = mul255(opacity, l.fillOpacity);
        }
        if (blend == BlendMode::PassThrough && l.advanced.curves.active(color.format.mode)) blend = BlendMode::Normal; // comme en profondeur native
        if (blend == BlendMode::PassThrough && opacity == 255 && !rows.any()) {
            compositeInto(i, r, out, stride);
            return;
        }
        std::vector<uint8_t> tmp(static_cast<size_t>(r.w) * r.h * 4, 0);
        const bool pass = blend == BlendMode::PassThrough;
        if (pass) // passe-transmission : les enfants sur une copie de ce qui est dessous
            for (int y = 0; y < r.h; ++y) std::memcpy(tmp.data() + y * ts, out + y * stride, static_cast<size_t>(ts));
        const IsolatedScope scope(pass ? insideIsolated : true);
        compositeInto(i, r, tmp.data(), ts);
        for (int y = 0; y < r.h; ++y) {
            uint8_t* t = tmp.data() + y * ts;
            uint8_t* o = out + y * stride;
            const uint8_t* values = rows.row(r.y + y);
            if (pass) {
                // Mélange de ce qui était dessous et du résultat, selon l'opacité et le masque du groupe
                for (int x = 0; x < r.w; ++x) {
                    const unsigned f = mul255(opacity, values ? values[x] : 255u), inv = 255 - f;
                    for (int k = 0; k < 4; ++k) o[x * 4 + k] = static_cast<uint8_t>(mul255(t[x * 4 + k], f) + mul255(o[x * 4 + k], inv));
                }
            } else {
                if (values)
                    for (int x = 0; x < r.w; ++x)
                        for (int k = 0; k < 4; ++k) t[x * 4 + k] = mul255(t[x * 4 + k], values[x]);
                blendRow(o, t, r.w, opacity, blend, r.x, r.y + y);
            }
        }
        // Cadre : son contour par-dessus son image, le long de sa forme (PhotoCraft)
        if (l.frame && l.stroke && l.vmask && l.vmask->enabled && l.stroke->width > 0 && l.stroke->opacity > 0) {
            const ShapeStroke& st = *l.stroke;
            const std::vector<float> cov = strokeCoverage8(l.vmask->path, st, r);
            StrokeRow brush(st, *l.vmask, bounds(), r);
            std::vector<uint8_t> row(static_cast<size_t>(r.w) * 4);
            for (int y = 0; y < r.h; ++y) {
                for (int x = 0; x < r.w; ++x) {
                    float a = cov[static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)] * st.opacity;
                    const auto color = brush.get(x, y, a);
                    uint8_t* m = row.data() + static_cast<size_t>(x) * 4;
                    m[3] = static_cast<uint8_t>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255));
                    for (int k = 0; k < 3; ++k) m[k] = mul255(static_cast<unsigned>(std::lround(std::clamp(color[static_cast<size_t>(k)], 0.0f, 1.0f) * 255)), m[3]);
                }
                blendRow(out + y * stride, row.data(), r.w, opacity, BlendMode::Normal, r.x, r.y + y);
            }
        }
        return;
    }

    const Rect local = r.translated(-l.x, -l.y); // le rectangle dans le calque
    const float gamma = textGamma(l);
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty) {
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Tile* t = l.pixels.tile(tx, ty);
            if (!t) continue; // tuile vide : rien à fusionner
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            for (int y = part.y; y < part.bottom(); ++y) {
                const uint8_t* src = t->at(part.x - tx * kTile, y - ty * kTile);
                const uint8_t* values = rows.row(y + l.y);
                if (values) values += part.x + l.x - r.x;
                if (withStyle && !l.advanced.transparencyShapes && fillIsSpecial(blend)) {
                    // Huit modes spéciaux sans « Les calques transparents définissent la forme » (PhotoCraft, mesuré
                    // sur Photoshop) : un pixel d'alpha a se pose opaque, à l'opacité de fond a × fond, couvert par
                    // les masques seuls
                    for (int x = 0; x < part.w; ++x) {
                        const unsigned a = src[x * 4 + 3], m = values ? values[x] : 255u;
                        if (!a || !m) continue;
                        uint8_t px[4];
                        for (int k = 0; k < 3; ++k) px[k] = mul255(std::min(255u, (src[x * 4 + k] * 255u + a / 2) / a), m);
                        px[3] = static_cast<uint8_t>(m);
                        blendTextRow(row(out, stride, part.x + l.x + x, y + l.y), px, 1, opacity, mul255(l.fillOpacity, a), blend, part.x + l.x + x, y + l.y, gamma);
                    }
                    continue;
                }
                if (gamma != 1.f) {
                    blendTextRow(row(out, stride, part.x + l.x, y + l.y), src, part.w, opacity, withStyle ? l.fillOpacity : uint8_t(255), blend, part.x + l.x, y + l.y, gamma, values);
                    continue;
                }
                // En mode Normal les deux couleurs prémultipliées contribuent au même
                // pixel. Arrondir leur somme une seule fois évite un biais de ±1 sur
                // les aplats d'un masque de densité intermédiaire.
                if (values && blend == BlendMode::Normal) {
                    constexpr unsigned scale = 255 * 255;
                    const unsigned op = withStyle ? mul255(opacity, l.fillOpacity) : opacity;
                    uint8_t* dst = row(out, stride, part.x + l.x, y + l.y);
                    for (int x = 0; x < part.w; ++x, dst += 4, src += 4) {
                        const unsigned coverage = mul255(values[x], op);
                        const unsigned behind = scale - coverage * src[3];
                        for (int k = 0; k < 4; ++k)
                            dst[k] = static_cast<uint8_t>((src[k] * coverage * 255 + dst[k] * behind + scale / 2) / scale);
                    }
                    continue;
                }
                if (values) {
                    for (int x = 0; x < part.w; ++x)
                        for (int k = 0; k < 4; ++k) masked[static_cast<size_t>(x) * 4 + k] = mul255(src[x * 4 + k], values[x]);
                    src = masked.data();
                }
                blendRowFill(row(out, stride, part.x + l.x, y + l.y), src, part.w, opacity, withStyle ? l.fillOpacity : uint8_t(255), blend, part.x + l.x, y + l.y);
            }
        }
    }
}

Layer& Document::tagged(Layer& l) const
{
    if (l.mask)
        l.mask->each([&](LayerMask& m) {
            if (const auto& c = coverageColor(color.format.sample); m.pixels.color() != c) m.pixels.setColor(c);
        });
    const std::shared_ptr<const DocumentColor>& had = l.pixels.color();
    if (color.format.plainRgb8()) {
        if (had) l.pixels.setColor(nullptr);
        return l;
    }
    if (had && *had == color) return l;
    // La même description pour tous les calques
    for (const Layer& o : layers_)
        if (o.pixels.color() && *o.pixels.color() == color) {
            l.pixels.setColor(o.pixels.color());
            return l;
        }
    l.pixels.setColor(std::make_shared<const DocumentColor>(color));
    return l;
}

std::optional<std::array<int, 2>> patternAnchor(const Layer& l, Rect canvas)
{
    if (!l.fill || l.fill->kind != FillContent::Kind::Pattern) return std::nullopt;
    if (!l.fill->align) return std::array<int, 2>{0, 0};
    const Rect f = fillFrame(l, canvas);
    return std::array<int, 2>{f.x, f.y};
}

void keepPatternTiles(Layer& l, std::optional<std::array<int, 2>> before, Rect canvas)
{
    const auto after = patternAnchor(l, canvas);
    if (!before || !after || *before == *after) return;
    FillContent f = *l.fill;
    f.patternX = static_cast<float>(static_cast<double>(f.patternX) + (*before)[0] - (*after)[0]);
    f.patternY = static_cast<float>(static_cast<double>(f.patternY) + (*before)[1] - (*after)[1]);
    l.fill = std::make_shared<const FillContent>(std::move(f));
}

// pixelMask faux : sans le masque de fusion ; snap : un bord de tracé à moins de 1/64 px d'un pixel entier est dessus, car un
// PSD arrondit ses points
static Rect frameOf(const Layer& l, Rect canvas, bool pixelMask, bool snap)
{
    // « Aligner sur le calque » : la zone que montre un masque qui cache tout le reste (PhotoCraft, fill_frame)
    if (!l.fill || !l.fill->align) return canvas;
    // et le cadre du tracé d'un masque vectoriel ou d'une forme
    const auto withPath = [&l, snap](Rect frame) {
        if (!l.vmask || !l.vmask->enabled || l.vmask->inverted) return frame;
        const auto c = l.vmask->path.controlBounds();
        if (!c) return frame;
        const auto edge = [snap](double v, bool far) {
            const double near = std::round(v);
            return static_cast<int>(snap && std::abs(v - near) < 1.0 / 64 ? near : far ? std::ceil(v) : std::floor(v));
        };
        const int x0 = edge((*c)[0], false), y0 = edge((*c)[1], false);
        const Rect b = Rect{x0, y0, edge((*c)[2], true) - x0, edge((*c)[3], true) - y0}.intersected(frame);
        return b.empty() ? frame : b;
    };
    if (!pixelMask || !l.mask || !l.mask->shown()) return withPath(canvas);
    if (l.mask->composed() || l.mask->inverted) {
        const Rect shown = maskShapeBounds(*l.mask).value_or(canvas).intersected(canvas);
        return withPath(shown.empty() ? canvas : shown);
    }
    if (l.mask->outside() != 0) return withPath(canvas);
    Rect b;
    for (const auto& [key, t] : l.mask->pixels.tiles()) {
        const int x0 = tileKeyX(key) * kTile + l.mask->x, y0 = tileKeyY(key) * kTile + l.mask->y;
        int minX = kTile, minY = kTile, maxX = -1, maxY = -1;
        std::array<float, kTile> row;
        for (int y = 0; y < kTile; ++y) {
            readCoverage(l.mask->pixels, tileKeyX(key) * kTile, tileKeyY(key) * kTile + y, kTile, row.data());
            for (int x = 0; x < kTile; ++x)
                if (row[static_cast<size_t>(x)] > 0.f) {
                    minX = std::min(minX, x);
                    maxX = std::max(maxX, x);
                    minY = std::min(minY, y);
                    maxY = std::max(maxY, y);
                }
        }
        if (maxX >= 0) b = b.united({x0 + minX, y0 + minY, maxX - minX + 1, maxY - minY + 1});
    }
    b = b.intersected(canvas);
    return withPath(b.empty() ? canvas : b);
}

Rect fillFrame(const Layer& l, Rect canvas) { return frameOf(l, canvas, true, false); }

std::array<float, 2> maskPhaseShift(const Layer& l, Rect canvas)
{
    if (!l.fill || l.shape || l.fill->kind != FillContent::Kind::Pattern || !l.fill->align || !l.mask) return {};
    const Rect masked = frameOf(l, canvas, true, true), bare = frameOf(l, canvas, false, true);
    return {static_cast<float>(masked.x - bare.x), static_cast<float>(masked.y - bare.y)};
}

void rasterizeShapeStroke(Layer& l, Rect canvas)
{
    if (auto aligned = alignedShapeMask(l)) l.vmask = std::move(aligned);
    l.alignEdges = l.noFill = false;
    const std::optional<ShapeStroke> stroke = l.stroke;
    l.stroke.reset();
    const std::optional<VectorMask> vm = l.vmask;
    applyVectorMask(l);
    if (!stroke || !vm || !vm->enabled || !(stroke->width > 0) || stroke->opacity <= 0) return;
    const ShapeStroke& st = *stroke;
    const auto cb = vm->path.controlBounds();
    if (!cb) return;
    // Le contour se garde aussi hors du canevas, tant qu'il reste d'une taille raisonnable
    constexpr int64_t kMaxPixels = int64_t{64} << 20;
    Rect b = strokeFrame(*cb, st);
    if (static_cast<int64_t>(b.w) * b.h > kMaxPixels) b = b.intersected(canvas);
    if (b.empty()) return;
    const std::vector<float> cov = l.pixels.color() ? strokeCoverage(vm->path, st, b) : strokeCoverage8(vm->path, st, b);
    StrokeRow brush(st, *vm, b, b);
    if (const std::shared_ptr<const DocumentColor> c = l.pixels.color()) {
        const Rect local = b.translated(-l.x, -l.y);
        if (c->format.mode == ColorMode::Cmyk && !st.paint) {
            // Une couleur unie se pose dans les encres, les siennes quand elle en a
            const auto* held = st.inks.find(st.color);
            const std::array<float, 4> ink = held ? *held : rgbToCmyk(st.color, c->cmyk.get());
            std::vector<float> px(cov.size() * 5);
            readNative(l.pixels, *c, local, px.data());
            for (size_t i = 0; i < cov.size(); ++i) {
                const float a = std::clamp(cov[i] * st.opacity, 0.f, 1.f);
                if (a <= 0.f) continue;
                float* p = px.data() + i * 5;
                const float under = p[4] * (1 - a), all = a + under;
                for (size_t k = 0; k < 4; ++k) p[k] = (ink[k] * a + p[k] * under) / all;
                p[4] = all;
            }
            writeNative(l.pixels, *c, local, px.data());
            return;
        }
        const std::array<float, 3> v = documentRgb(c.get(), st.color);
        std::vector<PxF> px(cov.size());
        readRgba(l.pixels, c.get(), local, px.front().data());
        const std::vector<PxF> before = px;
        for (size_t i = 0; i < px.size(); ++i) {
            float a = std::clamp(cov[i] * st.opacity, 0.f, 1.f);
            if (a <= 0.f) continue;
            const auto ink = st.paint ? documentRgb(c.get(), brush.get(int(i % b.w), int(i / b.w), a)) : v;
            px[i] = compositeExact(BlendMode::Normal, px[i], {ink[0], ink[1], ink[2], a}, 1.f, BlendSpace::of(c->format));
        }
        writeRgba(l.pixels, c.get(), local, px.front().data(), before.front().data());
        return;
    }
    Layer paint;
    std::vector<uint8_t> row(static_cast<size_t>(b.w) * 4);
    for (int y = 0; y < b.h; ++y) {
        for (int x = 0; x < b.w; ++x) {
            float a = cov[static_cast<size_t>(y) * static_cast<size_t>(b.w) + static_cast<size_t>(x)] * st.opacity;
            const auto color = brush.get(x, y, a);
            for (int k = 0; k < 3; ++k) row[static_cast<size_t>(x) * 4 + k] = static_cast<uint8_t>(std::lround(std::clamp(color[static_cast<size_t>(k)], 0.0f, 1.0f) * 255 * a));
            row[static_cast<size_t>(x) * 4 + 3] = static_cast<uint8_t>(std::lround(255 * a));
        }
        paint.pixels.writeRect({b.x, b.y + y, b.w, 1}, row.data(), b.w * 4);
    }
    paint.pixels.pruneEmpty();
    compositeOver(l, paint);
}

bool Layer::showsFillRendering() const
{
    return fill && fillRendering && fillRendering->fill && (fillRendering->fill == fill || encodeFill(*fillRendering->fill) == encodeFill(*fill));
}

Layer renderedFillLayer(const Layer& layer)
{
    Layer out = layer;
    if (!layer.fillRendering) return out;
    out.pixels = layer.fillRendering->pixels.pixels;
    out.x = layer.x + layer.fillRendering->pixels.x;
    out.y = layer.y + layer.fillRendering->pixels.y;
    out.fill.reset();
    out.fillRendering.reset();
    return out;
}

void rasterizeFill(Layer& l, Rect canvas, std::optional<Rect> area)
{
    if (!l.fill) return;
    if (l.showsFillRendering()) {
        l = renderedFillLayer(l);
        return;
    }
    l.fillRendering.reset();
    const Rect frame = fillFrame(l, canvas), r = area.value_or(canvas);
    std::vector<uint8_t> row(static_cast<size_t>(r.w) * 4);
    const std::shared_ptr<const DocumentColor> c = l.pixels.color();
    l.pixels = TileBuffer();
    l.x = l.y = 0;
    if (c) {
        l.pixels.setColor(c);
        std::vector<float> px;
        for (int y = r.y; y < r.bottom(); y += kTile) {
            const Rect band = Rect{r.x, y, r.w, kTile}.intersected(r);
            px.resize(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * static_cast<size_t>(c->format.channels()));
            fillNative(l, canvas, *c, band, px.data());
            writeNative(l.pixels, *c, band, px.data());
        }
        l.fill.reset();
        return;
    }
    for (int y = r.y; y < r.bottom(); ++y) {
        renderFillRow(*l.fill, frame, r.x, y, r.w, row.data(), static_cast<bool>(l.shape));
        l.pixels.writeRect({r.x, y, r.w, 1}, row.data(), r.w * 4);
    }
    l.fill.reset();
}

// Calque de réglage : ce qui est dessous (out), réglé, puis mélangé selon le mode, l'opacité et le masque ; l'alpha
// de dessous ne change pas
void Document::applyAdjustmentLayer(const Layer& l, Rect r, uint8_t* out, std::ptrdiff_t stride, Rect canvas)
{
    MaskRows masks(l, r, canvas);
    adjustWithMasks(l, masks, r, out, stride);
}


void Document::restore(std::vector<Layer> layers, int active, Mask selection, bool repair)
{
    layers_ = std::move(layers);
    // active < 0 : aucun calque actif ; le repère reste où il était
    if (active < 0) active_ = {layers_.empty() ? 0 : std::clamp(active_.index, 0, layerCount() - 1), true};
    else active_ = layers_.empty() ? 0 : std::clamp(active, 0, layerCount() - 1);
    if (repair && !validTree())
        for (Layer& l : layers_) l.depth = 0;
    setSelection(std::move(selection));
}

namespace {

bool emptyPixels(const Layer& l)
{
    const Rect b = l.pixels.bounds();
    for (int y = b.y; y < b.bottom(); ++y)
        for (int x = b.x; x < b.right(); ++x)
            if (l.pixels.pixel(x, y).a > 0) return false;
    return true;
}

} // namespace

int deleteEmptyLayers(Document& doc)
{
    // Vide : calque de pixels sans pixel ; groupe dont tous les enfants sont vides. Tout verrouiller garde
    // le calque, et sur un groupe tout ce qu'il contient ; un groupe sans aucun calque part même verrouillé (PhotoCraft #30018)
    // Un masque ou un style ne sont pas un contenu, sauf avec des plans de travail, en 32 bits, Lab ou Couleurs indexées (PhotoCraft #30021)
    const int n = doc.layerCount();
    bool dressed = doc.color.format.sample == SampleType::F32 || doc.color.format.mode == ColorMode::Lab || doc.color.format.mode == ColorMode::Indexed;
    for (int i = 0; i < n; ++i) dressed = dressed || doc.layer(i).artboard;
    std::vector<uint8_t> empty(static_cast<size_t>(n), 0);
    for (int i = 0; i < n; ++i) {
        const Layer& l = doc.layer(i);
        if (l.group) continue;
        // Un objet dynamique incorporé et sans filtre dont le rendu n'a aucun pixel part aussi (PhotoCraft #30024)
        const bool candidate = l.smart ? l.smart->contents && !l.smart->linked() && l.smart->filters.empty()
                                       : l.hasPixels() && !l.text && !l.shape && !l.video && (!dressed || (!l.mask && !l.style));
        empty[static_cast<size_t>(i)] = candidate && !(l.allLocks() & LockAll) && emptyPixels(l);
    }
    // Groupes : leurs enfants sont plus bas dans la pile ; du bas vers le haut, un groupe vient après eux
    for (int i = 0; i < n; ++i) {
        if (!doc.isGroup(i)) continue;
        const std::vector<int> children = doc.childrenOf(i);
        bool all = !((children.empty() ? doc.layer(i).groupLocks : doc.layer(i).allLocks()) & LockAll);
        for (int c : children) all = all && empty[static_cast<size_t>(c)];
        empty[static_cast<size_t>(i)] = all && !doc.layer(i).frame; // un cadre vide attend son image : il reste
    }
    const uint64_t activeUid = doc.activeLayer() ? doc.activeLayer()->uid : 0;
    int removed = 0;
    // Tout est vide : le calque du dessus reste, vidé de ce qu'un groupe contenait (PhotoCraft #30025)
    bool everything = n > 0;
    for (int i = 0; i < n; ++i) everything = everything && (doc.parentOf(i) >= 0 || empty[static_cast<size_t>(i)]);
    if (everything) empty[static_cast<size_t>(n - 1)] = 0;
    // Du haut vers le bas : un groupe vide part avec son contenu ; sinon on descend dans ses enfants
    for (int i = n - 1; i >= 0;) {
        const int start = doc.subtreeStart(i);
        if (empty[static_cast<size_t>(i)] && doc.removeLayer(i)) {
            removed += i - start + 1;
            i = start - 1;
        } else {
            --i;
        }
    }
    if (removed == 0) return 0;
    // Les calques écrêtés sur un calque supprimé sont libérés
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).clipped && !doc.canClip(i)) doc.layer(i).clipped = false;
    int active = doc.layerCount() - 1;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).uid == activeUid) active = i;
    doc.setActive(active);
    return removed;
}

int flattenAllMasks(Document& doc)
{
    int n = 0;
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!l.hasPixels() || !l.mask || !l.mask->shown()) continue;
        applyLayerMask(l, doc.bounds());
        ++n;
    }
    return n;
}

void Document::newRulerFrame()
{
    static std::atomic<uint64_t> last = 0;
    rulerFrame = ++last;
}

void mapDocumentPoints(Document& doc, const std::function<std::pair<double, double>(double, double)>& f, const std::optional<std::array<double, 9>>& projection)
{
    if (projection || f(0, 0) != std::pair(0., 0.) || f(1, 0) != std::pair(1., 0.) || f(0, 1) != std::pair(0., 1.)) {
        doc.newRulerFrame();
        if (doc.ruler) {
            Document::RulerLine& r = *doc.ruler;
            std::tie(r.x1, r.y1) = f(r.x1, r.y1);
            std::tie(r.x2, r.y2) = f(r.x2, r.y2);
            if (r.protractor) std::tie(r.px, r.py) = f(r.px, r.py);
        }
    }
    if (doc.fromOpened) {
        std::array<double, 9> by{};
        if (projection) by = *projection;
        else {
            const auto [ox, oy] = f(0, 0);
            const auto [ax, ay] = f(1, 0);
            const auto [bx, by2] = f(0, 1);
            by = {ax - ox, bx - ox, ox, ay - oy, by2 - oy, oy, 0, 0, 1};
        }
        const std::array<double, 9> was = *doc.fromOpened;
        for (size_t i = 0; i < 3; ++i)
            for (size_t j = 0; j < 3; ++j) (*doc.fromOpened)[i * 3 + j] = by[i * 3] * was[j] + by[i * 3 + 1] * was[3 + j] + by[i * 3 + 2] * was[6 + j];
    }
    // Repères : un repère vertical suit l'image de son abscisse (au milieu de la hauteur), un horizontal celle de
    // son ordonnée ; après un quart de tour, un repère change d'orientation, comme dans Photoshop
    {
        const auto [ox, oy] = f(0, 0);
        const auto [ax, ay] = f(1, 0);
        const bool swaps = std::abs(ay - oy) > std::abs(ax - ox); // l'axe des x devient vertical
        for (Guide& g : doc.guides) {
            const auto [mx, my] = g.vertical ? f(g.position, 0) : f(0, g.position);
            if (swaps) g.vertical = !g.vertical;
            g.position = g.vertical ? mx : my;
        }
    }
    // Plans de travail : comme les tranches, le rectangle qui contient l'image des quatre coins
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!doc.layer(i).artboard) continue;
        Rect& b = doc.layer(i).artboard->rect;
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (const auto& [cx, cy] : {std::pair<double, double>{b.x, b.y}, {b.x + b.w, b.y}, {b.x, b.y + b.h}, {b.x + b.w, b.y + b.h}}) {
            const auto [mx, my] = f(cx, cy);
            x0 = std::min(x0, mx);
            y0 = std::min(y0, my);
            x1 = std::max(x1, mx);
            y1 = std::max(y1, my);
        }
        const int ix = static_cast<int>(std::lround(x0)), iy = static_cast<int>(std::lround(y0));
        b = {ix, iy, std::max(1, static_cast<int>(std::lround(x1)) - ix), std::max(1, static_cast<int>(std::lround(y1)) - iy)};
    }
    // Tranches : le rectangle qui contient l'image des quatre coins, arrondi aux pixels
    for (Slice& s : doc.slices) {
        double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
        for (const auto& [cx, cy] : {std::pair<double, double>{s.rect.x, s.rect.y}, {s.rect.x + s.rect.w, s.rect.y}, {s.rect.x, s.rect.y + s.rect.h}, {s.rect.x + s.rect.w, s.rect.y + s.rect.h}}) {
            const auto [mx, my] = f(cx, cy);
            x0 = std::min(x0, mx);
            y0 = std::min(y0, my);
            x1 = std::max(x1, mx);
            y1 = std::max(y1, my);
        }
        const int ix = static_cast<int>(std::lround(x0)), iy = static_cast<int>(std::lround(y0));
        s.rect = {ix, iy, std::max(1, static_cast<int>(std::lround(x1)) - ix), std::max(1, static_cast<int>(std::lround(y1)) - iy)};
    }
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).vmask) mapVectorMask(*doc.layer(i).vmask, f);
    // Calques de texte : la transformation affine qui correspond à f (l'interface les redessine ensuite)
    const auto [x0, y0] = f(0, 0);
    const auto [x1, y1] = f(1, 0);
    const auto [x2, y2] = f(0, 1);
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).text) {
            TextContent t = *doc.layer(i).text;
            t.transform({x1 - x0, y1 - y0, x2 - x0, y2 - y0, x0, y0});
            doc.layer(i).text = std::make_shared<const TextContent>(std::move(t));
        }
    const auto symmetry = activeSymmetry(doc);
    for (NamedPath& np : doc.paths) mapPath(np.path, f);
    redrawSymmetryPath(doc, symmetry, f, doc.width(), doc.height());
    const auto mapF = [&](PointF& p) {
        const auto [x, y] = f(p.x, p.y);
        p = {static_cast<float>(x), static_cast<float>(y)};
    };
    for (Note& n : doc.notes) mapF(n.position);
    // Les repères de comptage gardent leurs coordonnées dans le document (PhotoCraft #11762, #33353)
}

bool placeNotes(std::vector<Note>& notes, int width, int height, double sourceHeight, bool& outside)
{
    outside = false;
    if (!std::isfinite(sourceHeight) || sourceHeight <= 0) return false;
    const double scale = height / sourceHeight;
    for (Note& n : notes) {
        n.position = {static_cast<float>(n.position.x * scale), static_cast<float>(n.position.y * scale)};
        outside |= !(n.position.x >= 0 && n.position.x < width && n.position.y >= 0 && n.position.y < height);
    }
    return true;
}

bool sameLayerSettings(const Layer& a, const Layer& b)
{
    const auto settings = [](const Layer& l) {
        return std::tie(l.uid, l.name, l.visible, l.opacity, l.blend, l.locks, l.vmask, l.shape, l.alignEdges, l.noFill, l.stroke, l.text, l.smart, l.group, l.frame,
                        l.artboard, l.depth, l.background, l.adjustment, l.filterLayer, l.fill, l.clipped, l.fillOpacity, l.color, l.link, l.shared.group, l.shared.parts, l.style, l.advanced, l.psd);
    };
    return settings(a) == settings(b);
}

} // namespace img

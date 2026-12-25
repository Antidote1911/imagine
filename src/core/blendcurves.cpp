#include "blendcurves.h"

#include "document.h"
#include "dynamicmask.h"
#include "effects.h"
#include "layermask.h"
#include "nativepixels.h"
#include "translate.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace img {

bool BlendCurve::valid() const
{
    const auto in = [](float v) { return v >= 0.f && v <= 1.f; }; // faux pour une valeur non finie
    return points.size() != 1 && points.size() <= kMaxPoints && std::ranges::all_of(points, [&](const auto& p) { return in(p.first) && in(p.second); });
}

std::array<float, 256> BlendCurve::table() const
{
    std::array<float, 256> t;
    if (points.empty()) t.fill(1.f);
    else t = curveOutputs(points, linear);
    return t;
}

bool BlendCurveSet::valid() const
{
    return blendCurveFamily(mode) == mode && std::ranges::all_of(curves, [](const auto& pair) { return pair[0].valid() && pair[1].valid(); });
}

ColorMode blendCurveFamily(ColorMode m)
{
    switch (m) {
    case ColorMode::Cmyk:
    case ColorMode::Lab: return m;
    case ColorMode::Grayscale:
    case ColorMode::Duotone:
    case ColorMode::Bitmap: return ColorMode::Grayscale;
    default: return ColorMode::Rgb;
    }
}

int blendCurveChannels(ColorMode m)
{
    const ColorMode f = blendCurveFamily(m);
    return f == ColorMode::Grayscale ? 0 : f == ColorMode::Cmyk ? 4 : 3;
}

BlendCurves::BlendCurves(BlendCurveSet set)
{
    auto made = std::make_shared<Made>();
    bool any = false;
    const auto count = static_cast<size_t>(blendCurveChannels(set.mode)) + 1;
    for (size_t c = 0; c < BlendCurveSet::kChannels; ++c)
        for (size_t s = 0; s < 2; ++s) {
            BlendCurve& curve = set.curves[c][s];
            Table& t = made->tables[c][s];
            t = curve.table();
            const bool used = c < count && std::ranges::any_of(t, [](float v) { return v < 1.f; });
            if (!used) curve = {};
            made->used[c][s] = used;
            any |= used;
        }
    if (!any) return;
    made->set = std::move(set);
    made_ = std::move(made);
}

const BlendCurveSet& BlendCurves::set() const
{
    static const BlendCurveSet none;
    return made_ ? made_->set : none;
}

const BlendCurves::Table* BlendCurves::table(size_t channel, size_t side, ColorMode m) const
{
    if (!made_ || !made_->used[channel][side] || (channel > 0 && made_->set.mode != blendCurveFamily(m))) return nullptr;
    return &made_->tables[channel][side];
}

bool BlendCurves::active(ColorMode m, BlendCurveSet::Side side) const
{
    if (!made_) return false;
    for (size_t c = 0; c < BlendCurveSet::kChannels; ++c)
        if (table(c, side, m)) return true;
    return false;
}

bool BlendCurves::active(ColorMode m) const { return made_ && (active(m, BlendCurveSet::ThisLayer) || active(m, BlendCurveSet::Below)); }

bool BlendCurves::channels(ColorMode m) const
{
    if (!made_) return false;
    for (size_t c = 1; c < BlendCurveSet::kChannels; ++c)
        if (table(c, 0, m) || table(c, 1, m)) return true;
    return false;
}

BlendCurves BlendCurves::without(bool whole, bool channels) const
{
    if (!made_) return {};
    BlendCurveSet s = made_->set;
    for (size_t c = 0; c < BlendCurveSet::kChannels; ++c)
        if (c == 0 ? whole : channels) s.curves[c] = {};
    return BlendCurves(std::move(s));
}

BlendCurveReader::BlendCurveReader(const BlendCurves& c, ColorMode m, size_t side) : whole_(c.table(0, side, m))
{
    for (size_t k = 0; k < channel_.size(); ++k)
        if ((channel_[k] = c.table(k + 1, side, m))) channels_ = static_cast<int>(k) + 1;
}

bool hasBlendCurves(const Document& doc)
{
    return std::ranges::any_of(doc.layers(), [](const Layer& l) { return static_cast<bool>(l.advanced.curves); });
}

std::optional<BlendRange> blendRangeOf(const BlendCurves::Table& t, bool levels)
{
    constexpr float close = 1e-4f;
    const auto zero = [&](int v) { return t[static_cast<size_t>(v)] <= close; };
    const auto full = [&](int v) { return t[static_cast<size_t>(v)] >= 1.f - close; };
    BlendRange r;
    int first = 0, last = 255; // les niveaux gardés en entier
    while (first < 256 && !full(first)) ++first;
    while (last >= 0 && !full(last)) --last;
    if (first > last) {
        r.black[0] = r.black[1] = 255, r.white[0] = r.white[1] = 0; // tout caché, le seul cas sans palier
    } else {
        // La rampe d'un point commence au dernier niveau caché, ou juste après dans un document RVB 8 bits
        const auto start = [&](int hidden, int plateau) { return static_cast<uint8_t>(hidden < 0 ? 0 : std::min(hidden + (levels ? 1 : 0), plateau)); };
        int low = first - 1, high = last + 1;
        while (low >= 0 && !zero(low)) --low;
        while (high < 256 && !zero(high)) ++high;
        if (first > 0) r.black[0] = start(low, first), r.black[1] = static_cast<uint8_t>(first);
        if (last < 255) r.white[1] = static_cast<uint8_t>(255 - start(255 - high, 255 - last)), r.white[0] = static_cast<uint8_t>(last);
    }
    for (int v = 0; v < 256; ++v)
        if (std::abs(r.weight(static_cast<float>(v), levels) - t[static_cast<size_t>(v)]) > close) return std::nullopt;
    return r;
}

namespace {

// Ce que ces courbes gardent du calque i aujourd'hui, en un masque de tout le document
LayerMask curvesMask(const Document& doc, int i, const BlendCurves& curves)
{
    Document seen = doc;
    seen.layer(i).advanced.curves = curves;
    LayerMask m(255);
    const SampleType s = doc.color.format.sample;
    m.pixels.setColor(coverageColor(s));
    const Rect all = doc.bounds();
    const int rows = std::max(1, (1 << 24) / std::max(all.w, 1) / kTile) * kTile; // la mémoire de travail reste bornée
    std::vector<float> v, tile;
    for (int y = 0; y < all.h; y += rows) {
        const Rect band = Rect{0, y, all.w, rows}.intersected(all);
        v.assign(static_cast<size_t>(band.w) * static_cast<size_t>(band.h), 1.f);
        seen.blendCurveWeights(i, band, v.data());
        for (int ty = band.y; ty < band.bottom(); ty += kTile)
            for (int tx = 0; tx < band.w; tx += kTile) {
                const Rect r = Rect{tx, ty, kTile, kTile}.intersected(band);
                tile.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
                for (int k = 0; k < r.h; ++k)
                    std::copy_n(v.data() + static_cast<size_t>(r.y - band.y + k) * static_cast<size_t>(band.w) + static_cast<size_t>(r.x), r.w, tile.data() + static_cast<size_t>(k) * static_cast<size_t>(r.w));
                if (std::ranges::all_of(tile, [](float p) { return p >= 1.f; })) continue;
                writeCoverage(m.pixels, s, r, tile.data());
            }
    }
    m.pixels.packGray();
    return m;
}

bool styled(const Layer& l) { return l.style && l.style->active() && !l.adjustment; }
bool masked(const Layer& l) { return l.mask && l.mask->shown(); }

// Le même masque sur le calque donne-t-il le même résultat que sur tout ce qu'il pose, effets et mode compris ?
bool maskTells(const std::vector<Layer>& layers, size_t i)
{
    const Layer& l = layers[i];
    if (!l.advanced.blendClipped && i + 1 < layers.size() && layers[i + 1].clipped && layers[i + 1].depth == l.depth) return false;
    if (l.advanced.knockout || l.frame || l.artboard || l.blend == BlendMode::Dissolve) return false;
    if (fillIsSpecial(l.blend) && (l.fillOpacity < 255 || !l.advanced.transparencyShapes)) return false;
    if (l.fill && masked(l)) return false; // un dégradé suit le cadre de son masque
    if (textGamma(l) != 1.f) return false; // le masque d'un texte se fond avec son gamma
    return !styled(l) || !masked(l) || l.advanced.maskHidesEffects;
}

// Le masque s'ajoute à ceux du calque, qui cachent alors aussi ses effets s'il n'en avait pas
void addMask(Layer& l, LayerMask extra)
{
    if (styled(l) && !masked(l)) l.advanced.maskHidesEffects = true;
    if (!l.mask) l.mask = std::move(extra);
    else l.mask->more.push_back(std::move(extra));
}

// Un groupe en passe-transmission, sous ce masque, autour du calque i et de ses calques écrêtés : il mélange ce qui était dessous et
// ce qu'ils y ont posé, la règle même des courbes
void wrapLayer(std::vector<Layer>& layers, size_t i, LayerMask extra)
{
    const int depth = layers[i].depth;
    size_t first = i, last = i;
    while (first > 0 && layers[first - 1].depth > depth) --first;
    for (size_t next = i + 1; next < layers.size(); ++next) {
        if (layers[next].depth > depth) continue; // le contenu d'un groupe, avant sa ligne
        if (layers[next].depth < depth || !layers[next].clipped) break;
        last = next;
    }
    Layer around;
    around.group = true;
    around.name = layers[i].name;
    around.visible = layers[i].visible;
    around.blend = BlendMode::PassThrough;
    around.depth = depth;
    around.mask = std::move(extra);
    for (size_t k = first; k <= last; ++k) ++layers[k].depth;
    layers.insert(layers.begin() + static_cast<std::ptrdiff_t>(last) + 1, std::move(around));
}

} // namespace

std::vector<std::pair<std::string, std::string>> foldBlendCurves(Document& doc)
{
    std::vector<std::pair<std::string, std::string>> notes;
    if (!hasBlendCurves(doc)) return notes;
    const Document before = doc;
    const ColorMode mode = doc.color.format.mode, family = blendCurveFamily(mode);
    const bool levels = doc.color.format.plainRgb8();
    // En CMJN, en Lab et en 32 bits, les curseurs n'ont pas d'effet ou ne lisent pas la même valeur
    const bool sliders = doc.color.format.sample != SampleType::F32 && (family == ColorMode::Rgb || family == ColorMode::Grayscale);
    std::vector<Layer> layers = before.layers();
    const uint64_t active = before.activeOrNone() >= 0 ? before.layer(before.activeOrNone()).uid : 0;
    for (int i = before.layerCount() - 1; i >= 0; --i) { // de haut en bas : un groupe ajouté ne décale que le haut
        Layer& l = layers[static_cast<size_t>(i)];
        const BlendCurves curves = std::exchange(l.advanced.curves, {});
        if (!curves || l.filterLayer) continue; // un calque de filtre n'est pas enregistré
        const auto note = [&](const std::string& text) { notes.emplace_back(l.name, text); };
        if (!curves.active(mode)) {
            note(translate("core", "ses courbes de fusion viennent d'un autre mode de couleur et n'agissent pas ici : elles ne sont pas enregistrées"));
            continue;
        }
        if (l.group && l.blend == BlendMode::PassThrough) l.blend = BlendMode::Normal; // les courbes l'isolaient
        BlendCurveSet rest = curves.set();
        for (size_t c = 0; sliders && c < BlendCurveSet::kChannels; ++c)
            for (size_t s = 0; s < 2; ++s) {
                const BlendCurves::Table* t = curves.table(c, s, mode);
                if (!t) continue;
                BlendCurves::Table both = *t;
                for (size_t v = 0; v < both.size(); ++v) both[v] *= l.advanced.blendIf[c][s].weight(static_cast<float>(v), levels);
                if (const auto range = blendRangeOf(both, levels)) l.advanced.blendIf[c][s] = *range, rest.curves[c][s] = {};
            }
        const BlendCurves left(std::move(rest));
        if (!left.active(mode)) continue;
        LayerMask extra = curvesMask(before, i, left);
        const bool tells = maskTells(layers, static_cast<size_t>(i));
        // Dans un groupe, un masquage léger s'arrêterait à ce groupe ; à la racine, il vaut un masquage fort
        const bool wrap = !tells && !l.clipped && !l.artboard && !(l.advanced.knockout == 1 && l.depth > 0);
        std::string text = wrap ? translate("core", "un PSD ne connaît pas les courbes de fusion : leur effet d'aujourd'hui est fondu dans le masque d'un groupe ajouté autour de ce calque")
                                : translate("core", "un PSD ne connaît pas les courbes de fusion : leur effet d'aujourd'hui est fondu dans le masque de fusion de ce calque");
        if (left.active(mode, BlendCurveSet::Below)) text += translate("core", ", qui ne suivra plus ce qui se trouve dessous");
        text += translate("core", ". Conservez un fichier Imagine pour les garder modifiables");
        note(text);
        if (!wrap && !tells) note(translate("core", "ce masque n'agit pas sur son style, son masquage ou son mode de fusion exactement comme ses courbes : l'image peut changer un peu à la réouverture"));
        if (wrap) {
            if (l.advanced.knockout) l.advanced.knockout = 2;
            wrapLayer(layers, static_cast<size_t>(i), std::move(extra));
            continue;
        }
        if (l.mask && !l.mask->shown()) {
            note(translate("core", "son masque désactivé n'est pas enregistré"));
            l.mask.reset();
        }
        if (hasDynamicMask(l)) note(translate("core", "un PSD ne connaît pas les masques dynamiques : il garde leurs valeurs d'aujourd'hui. Conservez un fichier Imagine pour qu'ils suivent l'image"));
        const bool composed = l.mask && l.mask->composed();
        addMask(l, std::move(extra));
        if (!composed && !l.mask->more.empty()) l.mask = mergedMask(*l.mask, doc.bounds()); // sans parler de masques composés
    }
    int at = -1;
    for (size_t k = 0; k < layers.size(); ++k)
        if (active && layers[k].uid == active) at = static_cast<int>(k);
    doc.restore(std::move(layers), at, before.selection());
    std::ranges::reverse(notes);
    return notes;
}

void freezeChannelCurves(Document& doc, ColorMode to)
{
    const ColorMode mode = doc.color.format.mode;
    if (blendCurveFamily(to) == blendCurveFamily(mode)) return;
    const Document before = doc;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const BlendCurves& curves = before.layer(i).advanced.curves;
        if (!curves.channels(mode)) continue;
        LayerMask extra = curvesMask(before, i, curves.without(true, false));
        extra.name = translate("core", "Courbes de fusion");
        Layer& l = doc.layer(i);
        l.advanced.curves = curves.without(false, true);
        if (!l.advanced.curves && l.group && !l.artboard && l.blend == BlendMode::PassThrough) l.blend = BlendMode::Normal; // les courbes l'isolaient
        addMask(l, std::move(extra));
        if (l.mask->count() > LayerMask::kMaxCount) l.mask = mergedMask(*l.mask, doc.bounds());
    }
}

std::vector<double> blendCurveNumbers(const BlendCurves& c)
{
    std::vector<double> n;
    if (!c) return n;
    n.push_back(static_cast<double>(c.set().mode));
    for (size_t k = 0; k < BlendCurveSet::kChannels; ++k)
        for (size_t s = 0; s < 2; ++s) {
            const BlendCurve& curve = c.set().curves[k][s];
            if (curve.points.empty()) continue;
            n.insert(n.end(), {static_cast<double>(k), static_cast<double>(s), curve.linear ? 1. : 0., static_cast<double>(curve.points.size())});
            for (const auto& [in, out] : curve.points) n.push_back(in), n.push_back(out);
        }
    return n;
}

std::optional<BlendCurves> blendCurvesFrom(const double* v, size_t n)
{
    if (n == 0) return BlendCurves();
    const auto whole = [](double x, double most) { return x >= 0 && x <= most && x == std::floor(x); };
    if (!whole(v[0], 255)) return std::nullopt;
    BlendCurveSet set;
    set.mode = static_cast<ColorMode>(static_cast<int>(v[0]));
    for (size_t at = 1; at < n;) {
        if (n - at < 4 || !whole(v[at], BlendCurveSet::kChannels - 1) || !whole(v[at + 1], 1) || !whole(v[at + 2], 1) || !whole(v[at + 3], BlendCurve::kMaxPoints)) return std::nullopt;
        BlendCurve& curve = set.curves[static_cast<size_t>(v[at])][static_cast<size_t>(v[at + 1])];
        const auto count = static_cast<size_t>(v[at + 3]);
        if (!curve.points.empty() || count < 2 || n - at - 4 < 2 * count) return std::nullopt;
        curve.linear = v[at + 2] != 0;
        at += 4;
        for (size_t k = 0; k < count; ++k, at += 2) curve.points.emplace_back(static_cast<float>(v[at]), static_cast<float>(v[at + 1]));
    }
    if (!set.valid()) return std::nullopt;
    return BlendCurves(std::move(set));
}

} // namespace img

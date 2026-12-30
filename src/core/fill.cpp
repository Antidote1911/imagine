#include "fill.h"

#include "colormode.h"
#include "nativepixels.h"
#include "filllayer.h"
#include "geometry.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <limits>
#include <mutex>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>

namespace img {

namespace {

inline uint8_t toOpacity(float v)
{
    return static_cast<uint8_t>(std::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f);
}

// Zone utile : limitée au rectangle englobant de la sélection s'il y en a une.
Rect usefulArea(Rect area, const Mask& selection)
{
    return selection.empty() ? area : area.intersected(selection.bounds());
}

// Le pixel d va vers s (prémultipliés) de k, transparence comprise ; keep garde son alpha
void restorePixel(uint8_t* d, const uint8_t* s, float k, bool keep)
{
    const float was = d[3], now = was + (static_cast<float>(s[3]) - was) * k;
    if (keep && (was <= 0 || now <= 0)) return;
    const float scale = keep ? was / now : 1.f, top = keep ? was : std::floor(now + 0.5f);
    for (int c = 0; c < 3; ++c) {
        const float v = static_cast<float>(d[c]) + (static_cast<float>(s[c]) - static_cast<float>(d[c])) * k;
        d[c] = static_cast<uint8_t>(std::clamp(v * scale + 0.5f, 0.f, top));
    }
    d[3] = static_cast<uint8_t>(top);
}

// Un remplissage en Couleurs indexées (o.table) : paint le fait avec la sélection et les options données, chaque pixel rempli ou
// laissé, au seuil de 50 %, sauf en Fondu ; puis les pixels changés prennent l'entrée la plus proche. À moins de la moitié
// d'opacité, ils prennent l'entrée transparente s'il y en a une, sauf quand la transparence est conservée
template <class Paint>
Rect paintInTable(Plane& layer, const Mask& selection, const FillOptions& o, Paint paint)
{
    FillOptions how = o;
    how.table.reset();
    Mask hard;
    if (o.mode != BlendMode::Dissolve) {
        if (o.opacity < 0.5f) return {};
        how.opacity = 1;
        if (!selection.empty()) {
            const Rect all = selection.extent();
            std::vector<uint8_t> v(static_cast<size_t>(all.w) * all.h);
            for (int y = 0; y < all.h; ++y) selection.readRow(y, 0, all.w, v.data() + static_cast<size_t>(y) * all.w);
            for (uint8_t& k : v) k = k >= 128 ? 255 : 0;
            if (std::ranges::find(v, 255) == v.end()) return {};
            hard = Mask::fromBytes(all.w, all.h, v.data(), all.w);
        }
    }
    const TileBuffer before = layer.pixels;
    const Rect changed = paint(hard.empty() ? selection : hard, how);
    if (changed.empty()) return changed;
    const ColorTable& table = *o.table;
    std::unordered_map<uint32_t, std::array<uint8_t, 3>> known;
    const auto snap = [&](uint8_t* p) {
        if (!o.preserveTransparency && table.transparent >= 0 && p[3] < 128) return static_cast<void>(std::fill_n(p, 4, uint8_t(0)));
        if (!p[3]) return;
        std::array<uint8_t, 3> c;
        for (size_t i = 0; i < 3; ++i) c[i] = static_cast<uint8_t>(std::min(255, (p[i] * 255 + p[3] / 2) / p[3]));
        const auto [it, fresh] = known.try_emplace(static_cast<uint32_t>(c[0] << 16 | c[1] << 8 | c[2]), c);
        if (fresh)
            if (const auto entry = opaqueEntry(table, c)) it->second = *entry;
        if (!o.preserveTransparency && table.transparent >= 0) p[3] = 255;
        for (size_t i = 0; i < 3; ++i) p[i] = mul255(it->second[i], p[3]);
    };
    const Rect local = changed.translated(-layer.x, -layer.y);
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Tile *now = std::as_const(layer.pixels).tile(tx, ty), *old = before.tile(tx, ty);
            if (!now || now == old) continue;
            Tile next = *now;
            for (size_t i = 0; i < next.px.size(); i += 4)
                if (old ? std::memcmp(&next.px[i], &old->px[i], 4) != 0 : next.px[i + 3] != 0) snap(&next.px[i]);
            if (std::memcmp(next.px.data(), now->px.data(), next.px.size()) != 0) layer.pixels.setTile(tx, ty, std::make_shared<Tile>(std::move(next)));
        }
    return changed;
}

} // namespace

Rect paintRows(Plane& layer, Rect area, const Mask& selection, const FillOptions& o, const RowSource& source)
{
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color())
        return paintRowsExact(layer, area, selection, o, PaintMix::Fill, [&](int y, int x, int n, PaintColor* out) {
            // Source en 8 bits (motif) : sa couleur droite, dans les valeurs du document
            std::vector<uint8_t> row(static_cast<size_t>(n) * 4);
            source(y, x, n, row.data());
            for (size_t i = 0; i < row.size(); i += 4, ++out) {
                const uint8_t* p = row.data() + i;
                *out = i && std::memcmp(p, p - 4, 4) == 0 ? out[-1] : PaintColor::fromProxy(*c, {p[0], p[1], p[2], p[3]});
            }
        });
    if (o.table) return paintInTable(layer, selection, o, [&](const Mask& where, const FillOptions& how) { return paintRows(layer, area, where, how, source); });
    area = usefulArea(area, selection);
    const uint8_t opacity = toOpacity(o.opacity);
    if (area.empty() || opacity == 0) return {};
    const bool masked = !selection.empty();
    const size_t n = static_cast<size_t>(area.w);
    // Règle de Fond : la force de chaque pixel (opacité × sélection) entre dans le mélange ; à pleine force, rien ne change
    const bool restore = o.restore && o.mode == BlendMode::Normal;
    const bool inBlend = (o.fillRule && fillIsSpecial(o.mode)) || restore; // restore se sert aussi de la source entière et de la force
    // Un fil par rangée de tuiles ; seule la recherche d'une tuile passe par le verrou, une autre rangée pouvant en ajouter
    const int left = floorDiv(area.x - layer.x, kTile), across = floorDiv(area.right() - 1 - layer.x, kTile) - left + 1;
    const int top = floorDiv(area.y - layer.y, kTile), down = floorDiv(area.bottom() - 1 - layer.y, kTile) - top + 1;
    std::mutex lock;
    std::optional<SerialScope> alone;
    if (n * static_cast<size_t>(area.h) < 40000) alone.emplace(); // lancer des fils coûterait plus que calculer
    parallelFor(static_cast<size_t>(down), [&](size_t band) {
        std::vector<uint8_t> src(n * 4), sel(n), whole(inBlend ? n * 4 : 0);
        std::vector<float> force(inBlend ? n : 0, std::clamp(o.opacity, 0.0f, 1.0f));
        std::vector<Tile*> open(static_cast<size_t>(across)); // celles où la rangée a déjà écrit
        const auto held = [&](int tx, int ty) {
            const std::scoped_lock one(lock);
            return std::as_const(layer.pixels).tile(tx, ty) != nullptr;
        };
        const auto writable = [&](int tx, int ty) -> Tile& {
            Tile*& tile = open[static_cast<size_t>(tx - left)];
            if (!tile) {
                std::shared_ptr<Tile>* place = nullptr;
                {
                    const std::scoped_lock one(lock);
                    place = &layer.pixels.slot(tx, ty);
                }
                tile = &layer.pixels.open(*place);
            }
            return *tile;
        };
        const int from = std::max(area.y, (top + static_cast<int>(band)) * kTile + layer.y), to = std::min(area.bottom(), (top + static_cast<int>(band) + 1) * kTile + layer.y);
        for (int y = from; y < to; ++y) {
            source(y, area.x, area.w, src.data());
            if (inBlend) whole = src;
            if (masked) {
                selection.readRow(y, area.x, area.w, sel.data());
                if (inBlend)
                    for (size_t i = 0; i < n; ++i) force[i] = std::clamp(o.opacity, 0.0f, 1.0f) * static_cast<float>(sel[i]) / 255.0f;
                for (size_t i = 0; i < n; ++i) {
                    if (sel[i] == 255) continue;
                    uint8_t* p = src.data() + i * 4;
                    p[0] = mul255(p[0], sel[i]);
                    p[1] = mul255(p[1], sel[i]);
                    p[2] = mul255(p[2], sel[i]);
                    p[3] = mul255(p[3], sel[i]);
                }
            }
            BlendMode mode = o.mode;
            uint8_t strength = opacity;
            if (mode == BlendMode::Dissolve) {
                // Fondu : un pixel est peint en entier ou pas du tout, selon un seuil fixe par position ; la force compte
                // en niveaux de 8 bits (PhotoCraft, dissolve_paints)
                for (size_t i = 0; i < n; ++i) {
                    uint8_t* p = src.data() + i * 4;
                    const float level = std::floor(std::clamp(o.opacity, 0.0f, 1.0f) * static_cast<float>(p[3]) + 0.5f + 1e-4f);
                    const bool paints = p[3] && std::floor((fillDither(area.x + static_cast<int>(i), y) + 0.5f) * 255) + 1 <= level;
                    for (int c = 0; c < 3; ++c) p[c] = paints ? static_cast<uint8_t>(std::min(255, (p[c] * 255 + p[3] / 2) / p[3])) : uint8_t(0);
                    p[3] = paints ? 255 : 0;
                }
                mode = BlendMode::Normal;
                strength = 255;
            }
            // La ligne, coupée selon les tuiles du calque (qui a sa propre position)
            const int ly = y - layer.y, ty = floorDiv(ly, kTile);
            const int lx0 = area.x - layer.x, lx1 = lx0 + area.w;
            for (int tx = floorDiv(lx0, kTile); tx <= floorDiv(lx1 - 1, kTile); ++tx) {
                const int a = std::max(lx0, tx * kTile), b = std::min(lx1, (tx + 1) * kTile);
                const uint8_t* s = src.data() + static_cast<size_t>(a - lx0) * 4;
                bool any = false;
                for (int i = 0; i < b - a && !any; ++i) any = s[i * 4 + 3] != 0;
                if (!any && !(restore && held(tx, ty))) continue;
                if (o.preserveTransparency && !held(tx, ty)) continue; // rien à conserver : tout est transparent
                uint8_t* dst = writable(tx, ty).at(a - tx * kTile, ly - ty * kTile);
                if (restore) {
                    for (int i = 0; i < b - a; ++i) {
                        const size_t at = static_cast<size_t>(a - lx0 + i);
                        if (force[at] > 0) restorePixel(dst + i * 4, whole.data() + at * 4, force[at], o.preserveTransparency);
                    }
                    continue;
                }
                if (inBlend && std::any_of(force.begin() + (a - lx0), force.begin() + (b - lx0), [](float k) { return k < 1; })) {
                    for (int i = 0; i < b - a; ++i) {
                        const size_t at = static_cast<size_t>(a - lx0 + i);
                        uint8_t* p = dst + i * 4;
                        const uint8_t* from = whole.data() + at * 4;
                        if (force[at] < 1) {
                            blendPixelFill(p, from, force[at], mode, o.preserveTransparency);
                            continue;
                        }
                        // Pleine force : la fusion ordinaire
                        (o.preserveTransparency ? blendRowKeep : blendRow)(p, from, 1, 255, mode, a + layer.x + i, y);
                    }
                    continue;
                }
                (o.preserveTransparency ? blendRowKeep : blendRow)(dst, s, b - a, strength, mode, a + layer.x, y);
            }
        }
    });
    return area;
}

Rect paintRowsExact(Plane& layer, Rect area, const Mask& selection, const FillOptions& o, PaintMix mix, const ExactSource& source, const PaintColor* solid)
{
    const std::shared_ptr<const DocumentColor> c = layer.pixels.color();
    area = usefulArea(area, selection);
    float opacity = std::clamp(o.opacity, 0.f, 1.f);
    // Un document Bitmap ne contient que du noir et du blanc : l'opacité y est un interrupteur à 50 % (Fondu garde ses
    // chances) et chaque pixel peint devient noir sous le gris moyen, blanc à partir de lui (PhotoCraft #17475, #29262)
    const bool bitmap = c && c->format.mode == ColorMode::Bitmap;
    if (bitmap && o.mode != BlendMode::Dissolve) opacity = opacity >= 0.5f ? 1.f : 0.f;
    if (!c || area.empty() || opacity <= 0) return {};
    const Rect local = area.translated(-layer.x, -layer.y);
    const auto n = static_cast<size_t>(c->format.channels());
    const bool dissolve = o.mode == BlendMode::Dissolve;
    const bool inBlend = o.fillRule && mix == PaintMix::Fill && fillIsSpecial(o.mode) && c->format.sample != SampleType::F32;
    const bool restore = o.restore && o.mode == BlendMode::Normal && !bitmap;
    const bool belowZero = o.belowZero && o.mode == BlendMode::Subtract && c->format.sample == SampleType::F32;
    // Une couleur opaque qui remplace tout : les tuiles entières en partagent une seule
    std::shared_ptr<Tile> whole;
    if (solid && o.mode == BlendMode::Normal && opacity >= 1 && !o.preserveTransparency && solid->rgba[3] >= 1) {
        auto flat = std::make_shared<NativePixels>(c->format);
        for (int i = 0; i < kTile * kTile; ++i)
            for (size_t k = 0; k < n; ++k) {
                const float v = solid->covered && k < 3 ? (*solid->covered)[k] : solid->native[k];
                writeSample(flat->at(i % kTile, i / kTile), c->format.sample, static_cast<int>(k), bitmap && k == 0 ? (v >= 0.5f ? 1.f : 0.f) : v);
            }
        whole = tileFromNative(std::move(flat), *c);
    }
    std::vector<std::pair<int, int>> keys;
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx)
            if (!(o.preserveTransparency && !layer.pixels.tile(tx, ty))) keys.emplace_back(tx, ty); // rien à conserver : tout est transparent
    std::vector<std::shared_ptr<Tile>> made(keys.size());
    parallelFor(keys.size(), [&](size_t at) {
        const auto [tx, ty] = keys[at];
        const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
        const auto w = static_cast<size_t>(part.w);
        std::vector<uint8_t> sel(w * static_cast<size_t>(part.h), 255);
        if (!selection.empty()) {
            for (int y = 0; y < part.h; ++y) selection.readRow(part.y + y + layer.y, part.x + layer.x, part.w, sel.data() + static_cast<size_t>(y) * w);
            if (std::all_of(sel.begin(), sel.end(), [](uint8_t v) { return v == 0; })) return;
        }
        if (whole && sel.size() == static_cast<size_t>(kTile) * kTile && std::all_of(sel.begin(), sel.end(), [](uint8_t v) { return v == 255; })) {
            made[at] = whole;
            return;
        }
        const std::shared_ptr<const NativePixels> old = nativeOf(layer.pixels, tx, ty, *c);
        auto t = old ? std::make_shared<NativePixels>(*old) : std::make_shared<NativePixels>(c->format);
        std::vector<PaintColor> src(w);
        std::array<float, 5> px;
        bool any = false;
        for (int y = 0; y < part.h; ++y) {
            const int dy = part.y + y + layer.y, dx = part.x + layer.x;
            source(dy, dx, part.w, src.data());
            uint8_t* p = t->at(part.x - tx * kTile, part.y + y - ty * kTile);
            for (size_t x = 0; x < w; ++x, p += c->format.pixelBytes()) {
                PaintColor& s = src[x];
                float k = static_cast<float>(sel[static_cast<size_t>(y) * w + x]) / 255.f * opacity;
                if (dissolve) {
                    // Fondu : un pixel est peint en entier ou pas du tout (PhotoCraft, dissolve_paints)
                    const float level = std::floor(std::clamp(s.rgba[3] * k, 0.f, 1.f) * 255 + 0.5f + 1e-4f);
                    if (std::floor((fillDither(dx + static_cast<int>(x), dy) + 0.5f) * 255) + 1 > level) continue;
                    k = 1;
                    s.rgba[3] = s.native[n - 1] = 1;
                }
                const bool toClear = restore && k > 0 && s.native[n - 1] < 1; // une source opaque se pose comme toute couleur
                if (k <= 0 || (s.rgba[3] <= 0 && !toClear)) continue;
                for (size_t i = 0; i < n; ++i) px[i] = readSample(p, c->format.sample, static_cast<int>(i));
                if (toClear) {
                    // Le reste du pixel, (1 - k) de son alpha, passe sous la source : le mélange ordinaire fait la moyenne voulue
                    const float was = px[n - 1], over = std::max(s.native[n - 1], 0.f) * k, left = was * (1 - k);
                    if (was <= 0 && over <= 0) continue;
                    if (o.preserveTransparency && was <= 0) continue;
                    px[n - 1] = left / (1 - over);
                    if (over > 0) paintPixel(*c, px.data(), s, k, o.mode, false, mix);
                    if (o.preserveTransparency && left + over > 0) px[n - 1] = was;
                    else if (o.preserveTransparency) continue;
                    else if (px[n - 1] <= 0) px.fill(0);
                    for (size_t i = 0; i < n; ++i) writeSample(p, c->format.sample, static_cast<int>(i), px[i]);
                    any = true;
                    continue;
                }
                if (belowZero && k >= 1 && s.rgba[3] >= 1) // la simple différence, bornée pour que des remplissages répétés restent finis
                    for (size_t i = 0; i + 1 < n; ++i) px[i] = std::clamp(px[i] - s.native[i], -std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
                else if (inBlend && k < 1) paintPixelFill(*c, px.data(), s, k, o.mode, o.preserveTransparency);
                else paintPixel(*c, px.data(), s, k, o.mode, o.preserveTransparency, mix);
                if (bitmap) px[0] = px[0] >= 0.5f ? 1.f : 0.f;
                for (size_t i = 0; i < n; ++i) writeSample(p, c->format.sample, static_cast<int>(i), px[i]);
                any = true;
            }
        }
        if (any) made[at] = tileFromNative(std::move(t), *c);
    });
    for (size_t i = 0; i < keys.size(); ++i)
        if (made[i]) layer.pixels.setTile(keys[i].first, keys[i].second, made[i]);
    return area;
}

Rect fillColor(Plane& layer, Rect area, const ToolColor& c, const Mask& selection, const FillOptions& options)
{
    if (const std::shared_ptr<const DocumentColor> doc = layer.pixels.color()) {
        PaintColor color = PaintColor::fromTool(*doc, c);
        if (options.exact && !doc->format.coverage) {
            std::copy_n(options.exact->begin(), doc->format.colors(), color.native.begin());
            color.picked = true;
        }
        if (options.lab8 && options.mode == BlendMode::Normal && options.opacity >= 1) lab8Levels(*doc, color);
        return paintRowsExact(layer, area, selection, options, PaintMix::Fill, [&color](int, int, int n, PaintColor* out) { std::fill_n(out, n, color); }, &color);
    }
    if (options.table) { // la couleur entière prend l'entrée la plus proche ; son opacité reste
        const auto entry = opaqueEntry(*options.table, {c.r, c.g, c.b});
        const Rgba8 color = entry ? Rgba8{(*entry)[0], (*entry)[1], (*entry)[2], c.a} : static_cast<const Rgba8&>(c);
        return paintInTable(layer, selection, options, [&](const Mask& where, const FillOptions& how) { return fillColor(layer, area, color, where, how); });
    }
    const uint8_t px[4] = {mul255(c.r, c.a), mul255(c.g, c.a), mul255(c.b, c.a), c.a};
    // Une couleur opaque qui remplace tout : les tuiles entières en partagent une seule
    if (options.mode == BlendMode::Normal && toOpacity(options.opacity) == 255 && !options.preserveTransparency && c.a == 255) {
        area = usefulArea(area, selection);
        if (area.empty()) return {};
        const Rect local = area.translated(-layer.x, -layer.y);
        if (selection.empty()) {
            layer.pixels.fillRect(local, {c.r, c.g, c.b, 255});
            return area;
        }
        std::vector<uint8_t> sel(kTile);
        std::shared_ptr<Tile> whole;
        for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
            for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
                const Rect tile{tx * kTile, ty * kTile, kTile, kTile}, part = local.intersected(tile), here = part.translated(layer.x, layer.y);
                bool full = part == tile;
                for (int y = here.y; y < here.bottom() && full; ++y) {
                    selection.readRow(y, here.x, kTile, sel.data());
                    full = std::all_of(sel.begin(), sel.end(), [](uint8_t v) { return v == 255; });
                }
                if (!full) {
                    paintRows(layer, here, selection, options, [&px](int, int, int n, uint8_t* out) {
                        for (int i = 0; i < n; ++i) std::memcpy(out + i * 4, px, 4);
                    });
                    continue;
                }
                if (!whole) {
                    whole = std::make_shared<Tile>();
                    for (size_t i = 0; i < whole->px.size(); i += 4) std::memcpy(whole->px.data() + i, px, 4);
                }
                layer.pixels.setTile(tx, ty, whole);
            }
        return area;
    }
    return paintRows(layer, area, selection, options, [&px](int, int, int n, uint8_t* out) {
        for (int i = 0; i < n; ++i) std::memcpy(out + i * 4, px, 4);
    });
}

// Les masques et les couches représentent une valeur de couverture, même là où aucune
// tuile n'est stockée. Une inversion peut changer la valeur de fond sans créer de tuile.
Rect fadeCoverage(Plane& out, const Plane& before, const Plane& after, Rect canvas, SampleType depth, float opacity,
                  BlendMode mode, const Mask& selection)
{
    const Rect r = before.pixels.fillValue() == after.pixels.fillValue() ? before.bounds().united(after.bounds()) : canvas;
    const float k = std::clamp(opacity, 0.f, 1.f);
    if (k == 1.f && (mode == BlendMode::Normal || mode == BlendMode::Dissolve)) {
        out = after;
        return r;
    }
    out = before;
    if (k == 0.f || r.empty()) return r;
    // Bandes bornées, y compris pour un grand PSB.
    const int width = std::min(r.w, 2048);
    std::vector<float> result(static_cast<size_t>(width) * kTile), next(static_cast<size_t>(width));
    std::vector<uint8_t> selected(static_cast<size_t>(width), 255);
    for (int y = r.y; y < r.bottom(); y += kTile)
        for (int x = r.x; x < r.right(); x += width) {
            const Rect band{x, y, std::min(width, r.right() - x), std::min(kTile, r.bottom() - y)};
            for (int row = 0; row < band.h; ++row) {
                float* old = result.data() + static_cast<size_t>(row) * static_cast<size_t>(band.w);
                readCoverage(before.pixels, x - before.x, y + row - before.y, band.w, old);
                readCoverage(after.pixels, x - after.x, y + row - after.y, band.w, next.data());
                if (mode != BlendMode::Normal && mode != BlendMode::Dissolve && !selection.empty())
                    selection.readRow(y + row, x, band.w, selected.data());
                for (int i = 0; i < band.w; ++i) {
                    const float a = old[i], b = next[static_cast<size_t>(i)];
                    if (mode == BlendMode::Normal) old[i] = std::lerp(a, b, k);
                    else if (mode == BlendMode::Dissolve) old[i] = dissolveNoise(x + i, y + row) < k ? b : a;
                    else {
                        const float weight = selected[static_cast<size_t>(i)] / 255.f;
                        if (weight > 0) old[i] = std::lerp(a, blendColors(mode, {a, a, a}, {b, b, b})[0], k * weight);
                    }
                }
            }
            writeCoverage(out.pixels, depth, band.translated(-out.x, -out.y), result.data());
        }
    return r;
}

Rect fadePixels(Plane& out, const Plane& before, const Plane& after, uint8_t opacity, BlendMode mode, const Mask& selection)
{
    out.x = before.x;
    out.y = before.y;
    out.pixels = before.pixels;
    const Rect r = before.bounds().united(after.bounds());
    if (r.empty()) return r;
    if (const std::shared_ptr<const DocumentColor> c = before.pixels.color()) {
        // Sur les couches du document ; un autre mode que Normal passe par le RVB (PhotoCraft, fade_surface_in)
        const auto n = static_cast<size_t>(c->format.channels());
        const float k = opacity / 255.0f;
        std::vector<float> was(static_cast<size_t>(r.w) * kTile * n), now(was.size());
        std::vector<uint8_t> cover(static_cast<size_t>(r.w), 255);
        for (int y = r.y; y < r.bottom(); y += kTile) {
            const Rect band{r.x, y, r.w, std::min(kTile, r.bottom() - y)};
            readNative(before.pixels, *c, band.translated(-before.x, -before.y), was.data());
            readNative(after.pixels, *c, band.translated(-after.x, -after.y), now.data());
            for (int row = 0; row < band.h; ++row) {
                if (mode != BlendMode::Normal && !selection.empty()) selection.readRow(y + row, r.x, r.w, cover.data());
                for (int x = 0; x < r.w; ++x) {
                    const size_t i = (static_cast<size_t>(row) * static_cast<size_t>(r.w) + static_cast<size_t>(x)) * n;
                    float *b = &was[i], *a = &now[i];
                    if (std::equal(a, a + n, b) && (mode == BlendMode::Normal || mode == BlendMode::Dissolve)) continue;
                    if (mode == BlendMode::Normal) mixPixel(*c, b, a, k);
                    else if (mode == BlendMode::Dissolve) {
                        if (opacity == 255 || dissolveNoise(r.x + x, y + row) < k) std::copy_n(a, n, b);
                    } else {
                        const float s = cover[static_cast<size_t>(x)] ? cover[static_cast<size_t>(x)] / 255.0f : std::equal(a, a + n, b) ? 0.f : 1.f;
                        if (s <= 0.f) continue;
                        std::array<float, 5> blended;
                        std::copy_n(b, n, blended.data());
                        PaintColor over;
                        over.rgba = pixelToRgba(c->format, a, c->cmyk.get());
                        std::copy_n(a, n, over.native.begin());
                        paintPixel(*c, blended.data(), over, 1, mode, false, PaintMix::Fill);
                        mixPixel(*c, b, blended.data(), s * k);
                    }
                }
            }
            writeNative(out.pixels, *c, band.translated(-out.x, -out.y), was.data());
        }
        out.pixels.pruneEmpty();
        return r;
    }
    std::vector<uint8_t> b(static_cast<size_t>(r.w) * 4), a(b.size()), blended, sel(static_cast<size_t>(r.w), 255);
    for (int y = r.y; y < r.y + r.h; ++y) {
        before.pixels.readRect({r.x - before.x, y - before.y, r.w, 1}, b.data(), static_cast<std::ptrdiff_t>(b.size()));
        after.pixels.readRect({r.x - after.x, y - after.y, r.w, 1}, a.data(), static_cast<std::ptrdiff_t>(a.size()));
        if (mode == BlendMode::Normal) {
            for (size_t i = 0; i < b.size(); ++i) b[i] = static_cast<uint8_t>((b[i] * (255 - opacity) + a[i] * opacity + 127) / 255);
        } else if (mode == BlendMode::Dissolve) { // chaque pixel entier, d'un côté ou de l'autre (PhotoCraft)
            for (int x = 0; x < r.w; ++x)
                if (opacity == 255 || dissolveNoise(r.x + x, y) < opacity / 255.0f) std::memcpy(b.data() + x * 4, a.data() + x * 4, 4);
        } else {
            // L'effet du mode, pesé par la sélection : ce qu'elle a gardé hors de l'opération ne change pas
            if (!selection.empty()) selection.readRow(y, r.x, r.w, sel.data());
            blended = b;
            blendRow(blended.data(), a.data(), r.w, 255, mode, r.x, y);
            // Densité couleur + et −, lumière vive, mélange maximal et différence : sous 100 %, l'opacité agit comme le Fond
            // d'un calque dans ces modes, pas comme un mélange avec le résultat à 100 % (PhotoCraft #13807, mesuré en RVB 8 bits)
            const bool asFill = mode == BlendMode::ColorBurn || mode == BlendMode::ColorDodge || mode == BlendMode::VividLight ||
                                mode == BlendMode::HardMix || mode == BlendMode::Difference;
            for (int x = 0; x < r.w; ++x) {
                uint8_t* p = b.data() + x * 4;
                const unsigned s = sel[static_cast<size_t>(x)] ? sel[static_cast<size_t>(x)] : std::memcmp(p, a.data() + x * 4, 4) ? 255u : 0u;
                const unsigned k = s * opacity;
                if (asFill && k < 65025u) {
                    if (k) blendRowFill(p, a.data() + x * 4, 1, 255, static_cast<uint8_t>((k + 127) / 255), mode, r.x + x, y);
                    continue;
                }
                for (int c = 0; c < 4; ++c) p[c] = static_cast<uint8_t>((p[c] * (65025u - k) + blended[static_cast<size_t>(x) * 4 + c] * k + 32512u) / 65025u);
            }
        }
        out.pixels.writeRect({r.x - out.x, y - out.y, r.w, 1}, b.data(), static_cast<std::ptrdiff_t>(b.size()));
    }
    out.pixels.pruneEmpty();
    return r;
}

// Pixel prémultiplié ramené à l'alpha a (au plus le sien), couleur gardée.
static void scaleAlpha(uint8_t* p, unsigned a)
{
    const unsigned was = p[3];
    if (!was || a >= was) return;
    for (int c = 0; c < 4; ++c) p[c] = static_cast<uint8_t>((p[c] * a + was / 2) / was);
}

Rect clearPixels(Plane& layer, Rect area, const Mask& selection, bool coverage)
{
    area = usefulArea(area, selection).intersected(layer.bounds());
    if (area.empty()) return {};
    const bool masked = !selection.empty();
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        const int n = c->format.channels();
        mapNativeRows(layer.pixels, *c, area.translated(-layer.x, -layer.y), [&](float* px, int count, int x, int y) {
            std::vector<uint8_t> s(static_cast<size_t>(count), 255);
            if (masked) selection.readRow(y + layer.y, x + layer.x, count, s.data());
            for (int i = 0; i < count; ++i, px += n) {
                const float k = static_cast<float>(s[static_cast<size_t>(i)]) / 255.f;
                if (k <= 0) continue;
                float& a = px[n - 1];
                a = coverage ? std::max(a - k, 0.f) : a * (1 - k);
                if (a <= 0) std::fill_n(px, n, 0.f);
            }
            return true;
        });
        return area;
    }
    std::vector<uint8_t> sel(static_cast<size_t>(area.w), 255);
    for (int y = area.y; y < area.bottom(); ++y) {
        if (masked) selection.readRow(y, area.x, area.w, sel.data());
        const int ly = y - layer.y, ty = floorDiv(ly, kTile);
        const int lx0 = area.x - layer.x, lx1 = lx0 + area.w;
        for (int tx = floorDiv(lx0, kTile); tx <= floorDiv(lx1 - 1, kTile); ++tx) {
            if (!layer.pixels.tile(tx, ty)) continue;
            const int a = std::max(lx0, tx * kTile), b = std::min(lx1, (tx + 1) * kTile);
            const uint8_t* s = sel.data() + (a - lx0);
            bool any = false;
            for (int i = 0; i < b - a && !any; ++i) any = s[i] != 0;
            if (!any) continue;
            uint8_t* dst = layer.pixels.writable(tx, ty).at(a - tx * kTile, ly - ty * kTile);
            for (int i = 0; i < b - a; ++i, dst += 4) {
                const unsigned keep = 255u - s[i];
                if (coverage && dst[3] && dst[3] < 255) {
                    const unsigned left = dst[3] > s[i] ? dst[3] - s[i] : 0u;
                    scaleAlpha(dst, left);
                    continue;
                }
                dst[0] = mul255(dst[0], keep);
                dst[1] = mul255(dst[1], keep);
                dst[2] = mul255(dst[2], keep);
                dst[3] = mul255(dst[3], keep);
            }
        }
    }
    return area;
}

void averageSample(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int x, int y, int size, uint8_t out[4])
{
    const int r = std::max(0, size / 2);
    unsigned long sum[4] = {0, 0, 0, 0}, n = 0;
    for (int yy = std::max(0, y - r); yy <= std::min(h - 1, y + r); ++yy)
        for (int xx = std::max(0, x - r); xx <= std::min(w - 1, x + r); ++xx, ++n)
            for (int c = 0; c < 4; ++c) sum[c] += rgba[yy * stride + static_cast<std::ptrdiff_t>(xx) * 4 + c];
    for (int c = 0; c < 4; ++c) out[c] = n ? static_cast<uint8_t>((sum[c] + n / 2) / n) : 0;
}

namespace {

// Région de proche en proche (ou globale) : far(x, y) est l'écart à la couleur cherchée (0 à 255, au-delà de
// tolerance : hors région), inside(x, y) dit si un pixel peut être traversé (sélection en cours).
template <class Far, class Fringe, class Inside>
Mask regionBy(int w, int h, int seedX, int seedY, int tolerance, bool contiguous, bool antialias, Far far, Fringe fringe, Inside inside)
{
    const auto matches = [&](int x, int y) { return far(x, y) <= tolerance; };
    std::vector<uint8_t> cov(static_cast<size_t>(w) * h, 0);
    const auto c = [&](int x, int y) -> uint8_t& { return cov[static_cast<size_t>(y) * w + x]; };
    if (!contiguous) {
        parallelRows(h, cov.size(), [&](int y) {
            for (int x = 0; x < w; ++x)
                if (matches(x, y)) c(x, y) = 255;
        });
    } else {
        // Un pixel est regardé d'à côté, d'au-dessus et d'au-dessous : ce qu'on en sait se garde le temps du remplissage
        constexpr uint8_t kIn = 1, kOut = 2;
        const auto ok = [&](int x, int y) {
            uint8_t& known = c(x, y);
            if (!known) known = matches(x, y) && inside(x, y) ? kIn : kOut;
            return known == kIn;
        };
        // Remplissage par segments horizontaux
        std::vector<std::pair<int, int>> stack{{seedX, seedY}};
        while (!stack.empty()) {
            const auto [sx, sy] = stack.back();
            stack.pop_back();
            if (!ok(sx, sy)) continue;
            int x0 = sx, x1 = sx;
            while (x0 > 0 && ok(x0 - 1, sy)) --x0;
            while (x1 < w - 1 && ok(x1 + 1, sy)) ++x1;
            for (int x = x0; x <= x1; ++x) c(x, sy) = 255;
            for (int ny : {sy - 1, sy + 1}) {
                if (ny < 0 || ny >= h) continue;
                bool open = false; // un seul départ par suite de pixels à remplir
                for (int x = x0; x <= x1; ++x) {
                    const bool want = ok(x, ny);
                    if (want && !open) stack.emplace_back(x, ny);
                    open = want;
                }
            }
        }
        parallelRows(h, cov.size(), [&](int y) {
            uint8_t* const row = &c(0, y);
            for (int x = 0; x < w; ++x) row[x] = row[x] == 255 ? 255 : 0;
        });
    }
    if (antialias) {
        // La région reste entière ; ses voisins, diagonales comprises, sont pris en partie, d'autant plus que leur couleur est proche
        std::vector<std::pair<size_t, uint8_t>> soft;
        std::vector<char> filled(static_cast<size_t>(h) + 2); // rangées qui ont un pixel de la région, décalées d'une
        for (int y = 0; y < h; ++y) filled[static_cast<size_t>(y) + 1] = std::memchr(&c(0, y), 255, static_cast<size_t>(w)) != nullptr;
        for (int y = 0; y < h; ++y) {
            if (!filled[static_cast<size_t>(y)] && !filled[static_cast<size_t>(y) + 1] && !filled[static_cast<size_t>(y) + 2]) continue;
            for (int x = 0; x < w; ++x) {
                if (c(x, y) == 255) continue;
                bool near = false;
                for (int v = std::max(y - 1, 0); v <= std::min(y + 1, h - 1) && !near; ++v)
                    for (int u = std::max(x - 1, 0); u <= std::min(x + 1, w - 1) && !near; ++u) near = c(u, v) == 255;
                if (!near) continue;
                if (const uint8_t v = fringe(x, y)) soft.emplace_back(static_cast<size_t>(y) * w + x, v);
            }
        }
        for (const auto& [i, v] : soft) cov[i] = v;
    }
    return Mask::fromBytes(w, h, cov.data(), w);
}

// Lissage de la baguette et du pot (PhotoCraft, mesuré sur Photoshop : #11776) : un voisin de la région dont la couleur est
// à over niveaux au-delà de la tolérance est pris en partie, jusqu'à rien 216 niveaux plus loin, et à l'opacité alpha
inline uint8_t fringeCoverage(int over, int alpha)
{
    const float k = std::clamp(1 - static_cast<float>(std::max(over, 0)) / 216, 0.0f, 1.0f) * static_cast<float>(std::clamp(alpha, 0, 255)) / 255;
    return static_cast<uint8_t>(std::lround(k * 255));
}

// Couleur non prémultipliée d'un pixel prémultiplié
inline void straight(const uint8_t* p, int out[4])
{
    out[3] = p[3];
    for (int i = 0; i < 3; ++i) out[i] = p[3] ? std::min(255, (p[i] * 255 + p[3] / 2) / p[3]) : 0;
}

} // namespace

Mask floodRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias,
                 const uint8_t* reference)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h) return Mask(w, h);
    const auto at = [&](int x, int y) { return rgba + y * stride + static_cast<std::ptrdiff_t>(x) * 4; };
    uint8_t seed[4];
    std::memcpy(seed, reference ? reference : at(seedX, seedY), 4);
    // Écart à la couleur de départ : la composante qui diffère le plus
    const auto far = [&](int x, int y) {
        const uint8_t* p = at(x, y);
        int d = 0;
        for (int c = 0; c < 4; ++c) d = std::max(d, std::abs(static_cast<int>(p[c]) - static_cast<int>(seed[c])));
        return d;
    };
    const auto fringe = [&](int x, int y) { return fringeCoverage(far(x, y) - tolerance, 255); };
    return regionBy(w, h, seedX, seedY, tolerance, contiguous, antialias, far, fringe, [](int, int) { return true; });
}

namespace {

// Ecart de couleur de PhotoCraft (ColorDistance::HalvedPairs, mesuré sur Photoshop) : la plus grande
// différence d'une couche, ou deux fois le plus grand changement d'un demi-écart entre couches
// ⌊(R − G) / 2⌋, ⌊(G − B) / 2⌋, ⌊(B − R) / 2⌋ ; seulement entre couleurs opaques
int halvedPairs(const int p[4], const int s[4])
{
    const auto half = [](const int c[4], int i, int j) {
        const int d = c[i] - c[j];
        return d >= 0 ? d / 2 : -((-d + 1) / 2); // arrondi vers moins l'infini
    };
    int pairs = 0;
    for (const auto& [i, j] : {std::pair{0, 1}, std::pair{1, 2}, std::pair{2, 0}}) pairs = std::max(pairs, std::abs(half(p, i, j) - half(s, i, j)));
    return 2 * pairs;
}

int bucketColour(const int p[4], const int s[4], bool band = false) // band : la seule plus grande différence
{
    int largest = 0;
    for (int c = 0; c < 3; ++c) largest = std::max(largest, std::abs(p[c] - s[c]));
    return band || p[3] != 255 || s[3] != 255 ? largest : std::max(largest, halvedPairs(p, s));
}

int bucketDistance(const uint8_t* rgba, const int t[4], int tolerance, BucketRule rule)
{
    int p[4];
    straight(rgba, p);
    if (rule == BucketRule::Wand) {
        // Baguette sur la fusion : l'alpha compte comme une composante.
        int d = 0;
        for (int c = 0; c < 4; ++c) d = std::max(d, std::abs(p[c] - t[c]));
        return d;
    }
    constexpr int kNo = 256; // hors région, quel que soit l'écart
    const bool visible = p[3] != 0;
    // Règle du pot de PhotoCraft (#12529, #17733) : un point de départ transparent ne prend que les pixels
    // transparents (leur couleur cachée ne compte pas)
    if (t[3] == 0) return visible ? kNo : 0;
    const bool band = rule == BucketRule::Band || rule == BucketRule::BandClear;
    if (!band && rule != BucketRule::Locked) return visible ? bucketColour(p, t) : kNo;
    // Pixels transparents verrouillés, ou document que PhotoCraft n'a pas mesuré : l'alpha compte aussi, dans une bande de la tolérance
    if (!visible && t[3] != 255) return kNo;
    const int d = bucketColour(p, t, band);
    const bool sameColour = p[0] == t[0] && p[1] == t[1] && p[2] == t[2];
    if (std::abs(p[3] - t[3]) <= tolerance || (t[3] != 255 && sameColour)) return d;
    return kNo;
}

// Part prise par un voisin de la région du pot
uint8_t bucketFringe(const uint8_t* rgba, const int t[4], int tolerance, BucketRule rule)
{
    int p[4];
    straight(rgba, p);
    // Clic sur le transparent : le voisin prend la couleur dans sa propre transparence, le bord doux laissé par un effacement
    // remonte donc en partie (PhotoCraft #11354)
    if ((rule == BucketRule::Color || rule == BucketRule::Band) && t[3] == 0) return static_cast<uint8_t>(255 - p[3]);
    int d = 0;
    if (rule == BucketRule::Wand)
        for (int c = 0; c < 3; ++c) d = std::max(d, std::abs(p[c] - t[c]));
    else d = bucketColour(p, t, rule == BucketRule::Band || rule == BucketRule::BandClear);
    return fringeCoverage(d - tolerance, std::min(p[3], t[3]));
}

} // namespace

Mask bucketRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias,
                  bool transparencyLocked)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h) return Mask(w, h);
    const auto at = [&](int x, int y) { return rgba + y * stride + static_cast<std::ptrdiff_t>(x) * 4; };
    int t[4];
    straight(at(seedX, seedY), t);
    const auto rule = transparencyLocked ? BucketRule::Locked : BucketRule::Color;
    const auto far = [&](int x, int y) { return bucketDistance(at(x, y), t, tolerance, rule); };
    const auto fringe = [&](int x, int y) { return bucketFringe(at(x, y), t, tolerance, rule); };
    return regionBy(w, h, seedX, seedY, tolerance, contiguous, antialias, far, fringe, [](int, int) { return true; });
}

Mask bucketRegion(int w, int h, int seedX, int seedY, int tolerance, bool contiguous, bool antialias, BucketRule rule, const BucketSource& read)
{
    Mask region(w, h);
    if (!region.extent().contains(seedX, seedY)) return region;
    uint8_t seed[4];
    read({seedX, seedY, 1, 1}, seed, 4);
    int target[4];
    straight(seed, target);
    // Une seule tuile source, avec une bordure d'un pixel pour le lissage non contigu.
    constexpr int side = kTile + 2, stride = side * 4;
    std::vector<uint8_t> pixels(static_cast<size_t>(stride) * side);
    std::shared_ptr<MaskTile> solid;
    const auto store = [&](int tx, int ty, std::shared_ptr<MaskTile> tile) {
        if (std::all_of(tile->v.begin(), tile->v.end(), [](uint8_t v) { return v == 255; })) {
            if (!solid) solid = tile;
            tile = solid;
        }
        region.setTile(tx, ty, std::move(tile));
    };
    const auto area = [&](int tx, int ty) { return Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(region.extent()); };
    const auto far = [&](int x, int y) { return bucketDistance(pixels.data() + y * stride + x * 4, target, tolerance, rule); };
    if (!contiguous) {
        // Toutes les couleurs proches comptent. La bordure permet de décider du lissage
        // de chaque pixel avant de passer à la tuile suivante, sans image intermédiaire.
        const int border = antialias ? 1 : 0;
        std::vector<uint8_t> close(static_cast<size_t>(side) * side); // 1 : dans la région
        for (int ty = 0; ty < region.tilesY(); ++ty) {
            for (int tx = 0; tx < region.tilesX(); ++tx) {
                const Rect r = area(tx, ty);
                const Rect sample = Rect{r.x - border, r.y - border, r.w + 2 * border, r.h + 2 * border}.intersected(region.extent());
                read(sample, pixels.data(), stride);
                std::fill(close.begin(), close.end(), uint8_t(0));
                for (int v = 0; v < sample.h; ++v)
                    for (int u = 0; u < sample.w; ++u)
                        close[static_cast<size_t>(v + sample.y - r.y + 1) * side + static_cast<size_t>(u + sample.x - r.x + 1)] = far(u, v) <= tolerance;
                auto tile = std::make_shared<MaskTile>();
                bool any = false;
                for (int y = 0; y < r.h; ++y) {
                    for (int x = 0; x < r.w; ++x) {
                        const uint8_t* m = &close[static_cast<size_t>(y + 1) * side + static_cast<size_t>(x) + 1];
                        uint8_t value = 255;
                        if (!*m) {
                            if (!antialias || !(m[-side - 1] | m[-side] | m[-side + 1] | m[-1] | m[1] | m[side - 1] | m[side] | m[side + 1])) continue;
                            value = bucketFringe(pixels.data() + (y + r.y - sample.y) * stride + (x + r.x - sample.x) * 4, target, tolerance, rule);
                            if (!value) continue;
                        }
                        tile->v[static_cast<size_t>(y * kTile + x)] = value;
                        any = true;
                    }
                }
                if (any) store(tx, ty, std::move(tile));
            }
        }
    } else {
        // Une tuile peut être rejointe par plusieurs côtés, notamment si la région
        // en sort puis y revient. Ses pixels à 255 sont déjà visités.
        const int cols = region.tilesX();
        std::vector<bool> queued(static_cast<size_t>(cols) * region.tilesY());
        std::deque<int> pending;
        const auto enqueue = [&](int x, int y) {
            if (!region.extent().contains(x, y) || region.at(x, y)) return;
            const int key = y / kTile * cols + x / kTile;
            if (queued[static_cast<size_t>(key)]) return;
            queued[static_cast<size_t>(key)] = true;
            pending.push_back(key);
        };
        enqueue(seedX, seedY);
        std::vector<int> stack;
        while (!pending.empty()) {
            const int key = pending.front();
            pending.pop_front();
            queued[static_cast<size_t>(key)] = false;
            const int tx = key % cols, ty = key / cols;
            const Rect r = area(tx, ty);
            read(r, pixels.data(), stride);
            auto tile = std::make_shared<MaskTile>();
            if (const auto* old = region.tile(tx, ty)) *tile = *old;
            bool changed = false;
            const auto visit = [&](int x, int y) {
                if (x < 0 || x >= r.w || y < 0 || y >= r.h) {
                    enqueue(r.x + x, r.y + y);
                    return;
                }
                const int index = y * kTile + x;
                uint8_t& value = tile->v[static_cast<size_t>(index)];
                if (value || far(x, y) > tolerance) return;
                value = 255;
                stack.push_back(index);
                changed = true;
            };
            if (r.contains(seedX, seedY)) visit(seedX - r.x, seedY - r.y);
            for (int x = 0; x < r.w; ++x) {
                if (region.at(r.x + x, r.y - 1) == 255) visit(x, 0);
                if (region.at(r.x + x, r.bottom()) == 255) visit(x, r.h - 1);
            }
            for (int y = 0; y < r.h; ++y) {
                if (region.at(r.x - 1, r.y + y) == 255) visit(0, y);
                if (region.at(r.right(), r.y + y) == 255) visit(r.w - 1, y);
            }
            while (!stack.empty()) {
                const int index = stack.back();
                stack.pop_back();
                const int x = index % kTile, y = index / kTile;
                visit(x - 1, y);
                visit(x + 1, y);
                visit(x, y - 1);
                visit(x, y + 1);
            }
            if (changed) store(tx, ty, std::move(tile));
        }
        if (antialias) {
            // Lissage une fois la région connue : on ne relit, dans chaque tuile, que le rectangle des voisins
            const Mask hard = region;
            const Rect box = hard.bounds();
            const Rect ring = Rect{box.x - 1, box.y - 1, box.w + 2, box.h + 2}.intersected(region.extent());
            std::vector<uint8_t> around(static_cast<size_t>(side) * side);
            std::vector<std::pair<int, int>> near;
            for (int ty = ring.y / kTile; !box.empty() && ty <= (ring.bottom() - 1) / kTile; ++ty) {
                for (int tx = ring.x / kTile; tx <= (ring.right() - 1) / kTile; ++tx) {
                    const MaskTile* own = hard.tile(tx, ty);
                    if (own && own == solid.get()) continue;
                    bool beside = false;
                    for (int j = std::max(ty - 1, 0); j <= std::min(ty + 1, region.tilesY() - 1); ++j)
                        for (int i = std::max(tx - 1, 0); i <= std::min(tx + 1, cols - 1); ++i) beside |= hard.tile(i, j) != nullptr;
                    if (!beside) continue;
                    const Rect r = area(tx, ty);
                    std::fill(around.begin(), around.end(), uint8_t(0));
                    const Rect seen = Rect{r.x - 1, r.y - 1, r.w + 2, r.h + 2}.intersected(region.extent());
                    for (int y = seen.y; y < seen.bottom(); ++y)
                        hard.readRow(y, seen.x, seen.w, &around[static_cast<size_t>(y - r.y + 1) * side + (seen.x - r.x + 1)]);
                    near.clear();
                    Rect wanted;
                    for (int y = 0; y < r.h; ++y)
                        for (int x = 0; x < r.w; ++x) {
                            const uint8_t* m = &around[static_cast<size_t>(y + 1) * side + x + 1];
                            if (*m || !(m[-side - 1] | m[-side] | m[-side + 1] | m[-1] | m[1] | m[side - 1] | m[side] | m[side + 1])) continue;
                            near.emplace_back(x, y);
                            wanted = wanted.united({r.x + x, r.y + y, 1, 1});
                        }
                    if (near.empty()) continue;
                    read(wanted, pixels.data(), stride);
                    auto tile = own ? std::make_shared<MaskTile>(*own) : std::make_shared<MaskTile>();
                    bool any = false;
                    for (const auto& [x, y] : near) {
                        const uint8_t v = bucketFringe(pixels.data() + (r.y + y - wanted.y) * stride + (r.x + x - wanted.x) * 4, target, tolerance, rule);
                        tile->v[static_cast<size_t>(y * kTile + x)] = v;
                        any |= v != 0;
                    }
                    if (any) store(tx, ty, std::move(tile));
                }
            }
        }
    }
    region.normalize();
    return region;
}

Mask wandRegion(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, bool contiguous, bool antialias,
                const uint8_t* reference, const Mask* within, WandDistance distance, bool anyOpacity)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h) return Mask(w, h);
    const auto at = [&](int x, int y) { return rgba + y * stride + static_cast<std::ptrdiff_t>(x) * 4; };
    // Sur les pixels d'un calque, la moyenne ne donne que la couleur : visible ou non se lit au pixel cliqué
    if (anyOpacity && reference && (at(seedX, seedY)[3] == 0 || reference[3] == 0)) reference = nullptr;
    int target[4];
    straight(reference ? reference : at(seedX, seedY), target);
    // Règle de la baguette (PhotoCraft, MatchRule::Wand) : couleurs non prémultipliées, la composante RGB qui
    // diffère le plus et l'alpha chacun dans la tolérance ; deux pixels entièrement transparents se valent
    const auto colour = [&](const int p[4]) {
        int d = 0;
        for (int c = 0; c < 3; ++c) d = std::max(d, std::abs(p[c] - target[c]));
        if (anyOpacity) {
            // Une couleur gardée prémultipliée n'est sue qu'à 127,5 / alpha près, plus l'arrondi : cet écart-là ne compte pas
            const auto unsure = [](int a) { return a > 0 && a < 255 ? 127.5f / static_cast<float>(a) + 0.5f : 0.0f; };
            const float slack = unsure(p[3]) + unsure(target[3]);
            const auto past = [](float v) { return std::max(0, static_cast<int>(std::ceil(v - 1e-3f))); };
            const int one = past(static_cast<float>(d) - slack);
            // Un écart entre deux couches porte l'erreur des deux
            const bool pairs = distance == WandDistance::HalvedPairsVisible && p[3] > 0 && target[3] > 0;
            return pairs ? std::max(one, past(static_cast<float>(halvedPairs(p, target)) - 2 * slack)) : one;
        }
        if (distance == WandDistance::HalvedPairsVisible && p[3] > 0 && target[3] > 0) return std::max(d, halvedPairs(p, target));
        if (p[3] != 255 || target[3] != 255) return d;
        if (distance == WandDistance::Spread) {
            int hi = 0, lo = 0;
            for (int c = 0; c < 3; ++c) {
                hi = std::max(hi, p[c] - target[c]);
                lo = std::min(lo, p[c] - target[c]);
            }
            return hi - lo;
        }
        if (distance == WandDistance::HalvedPairs) return bucketColour(p, target);
        return d;
    };
    const auto far = [&](int x, int y) {
        int p[4];
        straight(at(x, y), p);
        if (p[3] == 0 && target[3] == 0) return 0;
        if (anyOpacity) return (p[3] == 0) != (target[3] == 0) ? 256 : colour(p); // 256 : hors région
        return std::max(std::abs(p[3] - target[3]), colour(p));
    };
    const auto fringe = [&](int x, int y) {
        int p[4];
        straight(at(x, y), p);
        const int low = std::min(p[3], target[3]);
        return fringeCoverage(colour(p) - tolerance, anyOpacity && low > 0 ? 255 : low);
    };
    if (far(seedX, seedY) > tolerance) return Mask(w, h); // le pixel cliqué n'est pas proche de la moyenne
    // Soustraire, intersection : la région ne passe que par les pixels sélectionnés à 50 % au moins
    if (contiguous && within && within->at(seedX, seedY) < 128) return Mask(w, h);
    const auto inside = [&](int x, int y) { return !contiguous || !within || within->at(x, y) >= 128; };
    return regionBy(w, h, seedX, seedY, tolerance, contiguous, antialias, far, fringe, inside);
}

Mask wandRegionStored(const uint8_t* levels, int channels, int w, int h, int seedX, int seedY, int sampleSize, unsigned colors, int tolerance,
                      bool contiguous, bool antialias, const Mask* within)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h || channels < 2 || channels > 5) return Mask(w, h);
    const int alpha = channels - 1;
    const auto at = [&](int x, int y) { return levels + (static_cast<size_t>(y) * w + x) * channels; };
    const uint8_t* seed = at(seedX, seedY);
    std::array<int, 5> target{};
    std::copy_n(seed, channels, target.begin());
    if (sampleSize > 1) {
        // Moyenne pesée par l'alpha : le vide ne la tire pas ; l'opacité reste celle du pixel cliqué
        const int r = sampleSize / 2;
        std::array<uint64_t, 5> sum{};
        uint64_t weight = 0;
        for (int y = std::max(0, seedY - r); y <= std::min(h - 1, seedY + r); ++y)
            for (int x = std::max(0, seedX - r); x <= std::min(w - 1, seedX + r); ++x) {
                const uint8_t* p = at(x, y);
                for (int c = 0; c < alpha; ++c) sum[static_cast<size_t>(c)] += uint64_t(p[c]) * p[alpha];
                weight += p[alpha];
            }
        for (int c = 0; weight && c < alpha; ++c) target[static_cast<size_t>(c)] = static_cast<int>((sum[static_cast<size_t>(c)] + weight / 2) / weight);
    }
    const int most = std::clamp(tolerance - 1, 0, 255);
    const auto colour = [&](const uint8_t* p) {
        int d = 0;
        for (int c = 0; c < alpha; ++c)
            if (colors >> c & 1) d = std::max(d, std::abs(p[c] - target[static_cast<size_t>(c)]));
        return d;
    };
    const auto far = [&](int x, int y) {
        const uint8_t* p = at(x, y);
        if (!p[alpha] || !target[static_cast<size_t>(alpha)]) return (p[alpha] != 0) != (target[static_cast<size_t>(alpha)] != 0) ? 256 : 0; // 256 : hors région
        return colour(p);
    };
    const auto fringe = [&](int x, int y) {
        const uint8_t* p = at(x, y);
        return fringeCoverage(colour(p) - most, p[alpha] && target[static_cast<size_t>(alpha)] ? 255 : 0);
    };
    if (far(seedX, seedY) > most || (contiguous && within && within->at(seedX, seedY) < 128)) return Mask(w, h);
    const auto inside = [&](int x, int y) { return !contiguous || !within || within->at(x, y) >= 128; };
    return regionBy(w, h, seedX, seedY, most, contiguous, antialias, far, fringe, inside);
}

int floatWandLevel(float v, bool gray)
{
    if (!(v > 0)) return 0; // NaN aussi
    const double level = gray ? static_cast<double>(v * 255.0f + 0.5f) : 255.0 * std::pow(static_cast<double>(v), 1 / 2.2) + 0.5;
    return static_cast<int>(std::min(std::floor(level), 1e6));
}

Mask wandRegionLevels(const int* levels, int w, int h, int seedX, int seedY, int tolerance, bool contiguous, bool antialias, bool spread)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h) return Mask(w, h);
    const auto at = [&](int x, int y) { return levels + (static_cast<size_t>(y) * w + x) * 4; };
    const int* target = at(seedX, seedY);
    const auto colour = [&](const int* p) {
        int hi = 0, lo = 0;
        for (int c = 0; c < 3; ++c) {
            hi = std::max(hi, p[c] - target[c]);
            lo = std::min(lo, p[c] - target[c]);
        }
        return spread && p[3] == 255 && target[3] == 255 ? hi - lo : std::max(hi, -lo);
    };
    const auto far = [&](int x, int y) {
        const int* p = at(x, y);
        return p[3] == 0 && target[3] == 0 ? 0 : std::max(std::abs(p[3] - target[3]), colour(p));
    };
    const auto fringe = [&](int x, int y) { return fringeCoverage(colour(at(x, y)) - tolerance, std::min(at(x, y)[3], target[3])); };
    return regionBy(w, h, seedX, seedY, tolerance, contiguous, antialias, far, fringe, [](int, int) { return true; });
}

void magicEraserFringe(const uint8_t* rgba, int w, int h, std::ptrdiff_t stride, int seedX, int seedY, int tolerance, Mask& region)
{
    if (w <= 0 || h <= 0 || seedX < 0 || seedY < 0 || seedX >= w || seedY >= h) return;
    const Rect box = region.bounds();
    if (box.empty()) return;
    int target[4];
    straight(rgba + seedY * stride + static_cast<std::ptrdiff_t>(seedX) * 4, target);
    const float tol = static_cast<float>(std::max(tolerance, 0));
    // Couleurs opaques : l'étendue de {0, dR, dG, dB} au-delà de la tolérance s'efface sur 106 + tol / 4 niveaux pour un
    // écart d'une composante (ou de sens opposés), jusqu'à 255 niveaux pour des écarts de même sens ; sinon, la
    // composante qui diffère le plus sur 216 niveaux, dosée par l'alpha (mesures de PhotoCraft)
    const auto fringe = [&](const int* p) -> uint8_t {
        if (p[3] == 255 && target[3] == 255) {
            const int d[3] = {p[0] - target[0], p[1] - target[1], p[2] - target[2]};
            const int spread = std::max({0, d[0], d[1], d[2]}) - std::min({0, d[0], d[1], d[2]});
            const float over = std::max(static_cast<float>(spread) - tol, 0.0f);
            const float sum = static_cast<float>(std::abs(d[0] + d[1] + d[2]));
            const float co = spread > 0 ? std::clamp((sum - static_cast<float>(spread)) / static_cast<float>(spread), 0.0f, 1.0f) : 0.0f;
            const float single = 106 + 0.25f * tol;
            const float width = single + (255 - single) * co;
            return static_cast<uint8_t>(std::lround(std::clamp(1 - over / width, 0.0f, 1.0f) * 255));
        }
        int largest = 0;
        for (int c = 0; c < 3; ++c) largest = std::max(largest, std::abs(p[c] - target[c]));
        const float over = std::max(static_cast<float>(largest) - tol, 0.0f);
        const float k = std::clamp(1 - over / 216, 0.0f, 1.0f) * static_cast<float>(std::min(p[3], target[3])) / 255;
        return static_cast<uint8_t>(std::lround(k * 255));
    };
    const Rect area = Rect{box.x - 1, box.y - 1, box.w + 2, box.h + 2}.intersected({0, 0, w, h});
    std::vector<uint8_t> cov(static_cast<size_t>(area.w) * area.h);
    for (int y = 0; y < area.h; ++y) region.readRow(area.y + y, area.x, area.w, &cov[static_cast<size_t>(y) * area.w]);
    std::vector<uint8_t> full(static_cast<size_t>(w) * h, 0);
    parallelRows(area.h, cov.size(), [&](int y) {
        const auto width = static_cast<size_t>(area.w);
        const uint8_t* const row = &cov[static_cast<size_t>(y) * width];
        uint8_t* const out = &full[static_cast<size_t>(area.y + y) * static_cast<size_t>(w) + static_cast<size_t>(area.x)];
        std::copy_n(row, width, out);
        // Les colonnes qu'une des trois lignes touche, une de plus de chaque côté
        thread_local std::vector<uint8_t> around;
        around.assign(width + 2, 0);
        for (int near = std::max(y - 1, 0); near <= std::min(y + 1, area.h - 1); ++near) {
            const uint8_t* const from = &cov[static_cast<size_t>(near) * width];
            for (size_t x = 0; x < width; ++x) around[x + 1] |= from[x];
        }
        for (size_t x = 0; x < width; ++x) {
            if (row[x] || !(around[x] | around[x + 1] | around[x + 2])) continue;
            int p[4];
            straight(rgba + (area.y + y) * stride + (static_cast<std::ptrdiff_t>(area.x) + static_cast<std::ptrdiff_t>(x)) * 4, p);
            out[x] = fringe(p);
        }
    });
    region = Mask::fromBytes(w, h, full.data(), w);
}

Rect magicErase(Plane& layer, Rect docBounds, const Mask& region, float amount, const Mask& selection, const Rgba8* lockColor)
{
    amount = std::clamp(amount, 0.0f, 1.0f);
    const Rect box = region.bounds().intersected(docBounds);
    if (box.empty() || amount <= 0) return {};
    const bool masked = !selection.empty();
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        const auto n = static_cast<size_t>(c->format.channels());
        const PaintColor color = lockColor ? PaintColor::fromSrgb(*c, {lockColor->r / 255.f, lockColor->g / 255.f, lockColor->b / 255.f, 1.f}) : PaintColor{};
        const TileBuffer before = layer.pixels;
        mapNativeRows(layer.pixels, *c, box.translated(-layer.x, -layer.y), [&](float* px, int count, int x, int y) {
            for (int i = 0; i < count; ++i, px += n) {
                const int dx = x + i + layer.x, dy = y + layer.y;
                const float k = region.at(dx, dy) / 255.0f * amount * (masked ? selection.at(dx, dy) / 255.0f : 1.0f);
                if (k <= 0) continue;
                if (lockColor) paintPixel(*c, px, color, k, BlendMode::Normal, true, PaintMix::Brush);
                else if (px[n - 1] *= 1 - k; px[n - 1] <= 0) std::fill_n(px, n, 0.f);
            }
            return true;
        });
        return before.sameTiles(layer.pixels) ? Rect{} : box;
    }
    // Tuile par tuile, réparties : chacune ne s'écrit que si un de ses pixels change
    const Rect inside = box.translated(-layer.x, -layer.y);
    const int tx0 = floorDiv(inside.x, kTile), ty0 = floorDiv(inside.y, kTile);
    const int across = floorDiv(inside.right() - 1, kTile) - tx0 + 1, down = floorDiv(inside.bottom() - 1, kTile) - ty0 + 1;
    std::vector<Rect> changes(static_cast<size_t>(across) * static_cast<size_t>(down));
    std::mutex lock;
    // Seule une tuile absente, que l'effacement ne change pas d'ordinaire, prendrait une place pendant que d'autres fils cherchent la leur
    std::optional<SerialScope> alone;
    if (layer.pixels.fillValue() != Rgba8{}) alone.emplace();
    parallelFor(changes.size(), [&](size_t i) {
        const int tx = tx0 + static_cast<int>(i % static_cast<size_t>(across)), ty = ty0 + static_cast<int>(i / static_cast<size_t>(across));
        const Rect part = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(inside);
        const auto width = static_cast<size_t>(part.w);
        thread_local std::vector<uint8_t> px, cov, sel;
        px.resize(width * static_cast<size_t>(part.h) * 4);
        cov.resize(width);
        sel.resize(width);
        Rect& dirty = changes[i];
        bool read = false;
        for (int y = 0; y < part.h; ++y) {
            region.readRow(part.y + y + layer.y, part.x + layer.x, part.w, cov.data());
            if (std::ranges::none_of(cov, [](uint8_t v) { return v != 0; })) continue;
            if (masked) selection.readRow(part.y + y + layer.y, part.x + layer.x, part.w, sel.data());
            if (!std::exchange(read, true)) std::as_const(layer.pixels).readRect(part, px.data(), static_cast<std::ptrdiff_t>(width) * 4);
            uint8_t* q = &px[static_cast<size_t>(y) * width * 4];
            for (size_t x = 0; x < width; ++x, q += 4) {
                if (!cov[x]) continue;
                const float k = cov[x] / 255.0f * amount * (masked ? sel[x] / 255.0f : 1.0f);
                if (k <= 0) continue;
                uint8_t p[4];
                std::memcpy(p, q, 4);
                if (lockColor) {
                    // Vers la couleur, alpha gardé (en prémultiplié : couleur × alpha du pixel)
                    const float a = p[3] / 255.0f;
                    const uint8_t src[3] = {lockColor->r, lockColor->g, lockColor->b};
                    for (int c = 0; c < 3; ++c) q[c] = static_cast<uint8_t>(std::lround(p[c] + (src[c] * a - p[c]) * k));
                } else {
                    const float keep = 1 - k;
                    for (int c = 0; c < 4; ++c) q[c] = static_cast<uint8_t>(std::lround(p[c] * keep));
                }
                if (std::memcmp(p, q, 4) != 0) dirty = dirty.united({part.x + static_cast<int>(x) + layer.x, part.y + y + layer.y, 1, 1});
            }
        }
        if (dirty.empty()) return;
        std::shared_ptr<Tile>* place = nullptr;
        {
            const std::scoped_lock one(lock);
            place = &layer.pixels.slot(tx, ty);
        }
        Tile& tile = layer.pixels.open(*place);
        for (int y = 0; y < part.h; ++y) std::memcpy(tile.at(part.x - tx * kTile, part.y + y - ty * kTile), &px[static_cast<size_t>(y) * width * 4], width * 4);
    });
    Rect dirty;
    for (const Rect& r : changes) dirty = dirty.united(r);
    return dirty;
}

float gradientPosition(GradientType type, PointF p0, PointF p1, float x, float y)
{
    const float dx = p1.x - p0.x, dy = p1.y - p0.y;
    const float len = std::max(std::sqrt(dx * dx + dy * dy), 1e-6f);
    const float ux = dx / len, uy = dy / len;
    const float px = x - p0.x, py = y - p0.y;
    const float along = px * ux + py * uy, across = -px * uy + py * ux;
    float t = 0;
    switch (type) {
    case GradientType::Linear: t = along / len; break;
    case GradientType::Radial: t = std::sqrt(px * px + py * py) / len; break;
    case GradientType::Reflected: t = std::fabs(along) / len; break;
    case GradientType::Diamond: t = (std::fabs(along) + std::fabs(across)) / len; break;
    case GradientType::Angle: {
        // Sans normaliser : un point juste sur le rayon de départ donne zéro en travers et prend la couleur de
        // départ, comme Photoshop (PhotoCraft #13061)
        const float a = px * dx + py * dy, c = -px * dy + py * dx;
        if (c == 0 && a >= 0) return 0;
        t = std::atan2(c, a) / 6.2831853f;
        t -= std::floor(t);
        break;
    }
    }
    return std::clamp(t, 0.0f, 1.0f);
}

// Noir et blanc opaques sur les pixels d'un document 32 bits (PhotoCraft #17541, #25531).
// Les quatre méthodes partagent une seule rampe par méthode, lue dans l'un ou l'autre sens.
bool setLinearToolGradient(GradientOptions& o, PixelFormat format, const GradientPreset& g, std::array<float, 3> foreground,
                           std::array<float, 3> background, GradientMethod method, bool transparency)
{
    if (!linearLight(format) || method == GradientMethod::Stripes || g.colors.size() != 2) return false;
    constexpr float tolerance = 0.5f / 255;
    if (std::abs(g.colors[0].location) > tolerance || std::abs(g.colors[1].location - 1) > tolerance) return false;
    if (!g.colorMidpoints.empty() && g.colorMidpoints.front() != 0.5f) return false;
    if (transparency)
        for (const auto& [t, alpha] : g.opacity)
            if (alpha <= 1 - tolerance || (std::abs(t) > tolerance && std::abs(t - 1) > tolerance)) return false;
    const auto is = [&](const GradientPreset::ColorStop& stop, float v) {
        using Source = GradientPreset::Source;
        const auto& c = stop.source == Source::Foreground ? foreground : stop.source == Source::Background ? background : stop.rgb;
        return std::all_of(c.begin(), c.end(), [=](float x) { return std::abs(v - x) <= tolerance; });
    };
    const bool swapped = is(g.colors[0], 1) && is(g.colors[1], 0);
    if (!swapped && !(is(g.colors[0], 0) && is(g.colors[1], 1))) return false;
    o.reverse ^= swapped;
    o.linearStops = true;
    o.stops.clear();
    if (method == GradientMethod::Smooth && g.smoothness >= 1) {
        // Valeurs linéaires mesurées tous les dixièmes, à Lissage 100 % uniquement.
        constexpr float ramp[] = {0, 0, 0.006f, 0.023f, 0.062f, 0.125f, 0.221f, 0.363f, 0.554f, 0.781f, 1};
        for (size_t i = 0; i < std::size(ramp); ++i) {
            const float v = ramp[i];
            o.stops.push_back({static_cast<float>(i) / 10, {v, v, v, 1}});
        }
    } else {
        // En 32 bits Linéaire et Classique donnent la même courbe. Pour Lisse et Perceptive,
        // retirer le codage sRVB avant l'interpolation, sans teinte sur la rampe de gris.
        if (method == GradientMethod::Linear) method = GradientMethod::Classic;
        const auto colors = bakeGradientColors({{0, {0, 0, 0}}, {1, {1, 1, 1}}}, {}, g.smoothness, method);
        o.stops.reserve(colors.size());
        for (const auto& [t, c] : colors) {
            const float v = method == GradientMethod::Classic ? c[0] : srgbToLinear(c[0]);
            o.stops.push_back({t, {v, v, v, 1}});
        }
    }
    return true;
}

bool setInkToolGradient(GradientOptions& o, const DocumentColor& c, const GradientPreset& g, std::array<float, 3> foreground,
                        std::array<float, 3> background, GradientMethod method, bool transparency)
{
    using Source = GradientPreset::Source;
    if (c.format.mode != ColorMode::Cmyk || c.format.sample == SampleType::F32 || method != GradientMethod::Classic || g.smoothness < 1 || g.colors.size() < 2)
        return false;
    bool picked = false;
    const auto inks = [&](const GradientPreset::ColorStop& stop) {
        const std::array<float, 3> rgb = stop.source == Source::Foreground ? foreground : stop.source == Source::Background ? background : stop.rgb;
        if (stop.source != Source::Rgb) {
            const auto level = [](float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
            if (const auto kept = keptInk(c, {level(rgb[0]), level(rgb[1]), level(rgb[2]), 255})) {
                picked = true;
                return *kept;
            }
        }
        return rgbToCmyk(rgb, c.cmyk.get());
    };
    const bool measured = !o.dither && o.fill.mode == BlendMode::Normal && g.colors.size() == 2 && g.colors[0].location != g.colors[1].location &&
                          (g.colorMidpoints.empty() || g.colorMidpoints.front() == 0.5f) &&
                          !(transparency && std::ranges::any_of(g.opacity, [](const auto& s) { return s.second < 1; }));
    if (!measured) {
        // Le tramage, un mode, un milieu, de la transparence ou d'autres arrêts : non mesuré. Les encres ne servent que si l'une a été choisie
        std::vector<std::pair<float, std::array<float, 3>>> cmy, black;
        for (const auto& stop : g.colors) {
            const std::array<float, 4> v = inks(stop);
            cmy.push_back({stop.location, {v[0], v[1], v[2]}});
            black.push_back({stop.location, {v[3], v[3], v[3]}});
        }
        if (!picked) return false;
        cmy = bakeGradientColors(std::move(cmy), g.colorMidpoints, g.smoothness, GradientMethod::Classic);
        black = bakeGradientColors(std::move(black), g.colorMidpoints, g.smoothness, GradientMethod::Classic);
        const GradientStops shown = std::exchange(o.stops, {}); // leur opacité reste
        GradientStops mixed;
        std::set<float> at;
        for (const auto& s : shown) at.insert(s.first);
        for (size_t i = 0; i < cmy.size(); ++i) {
            mixed.push_back({cmy[i].first, {cmy[i].second[0], cmy[i].second[1], cmy[i].second[2], black[i].second[0]}});
            at.insert(cmy[i].first);
        }
        o.inkStops.clear();
        for (const float t : at) {
            std::array<float, 4> ink = sampleGradient(mixed, t);
            for (float& v : ink) v = std::clamp(v, 0.f, 1.f);
            const std::array<float, 3> rgb = cmykToRgb(ink, c.cmyk.get());
            o.stops.push_back({t, {rgb[0], rgb[1], rgb[2], shown.empty() ? 1.f : sampleGradient(shown, t)[3]}});
            o.inkStops.push_back({t, ink});
        }
        return true;
    }
    const auto &first = g.colors[0].location < g.colors[1].location ? g.colors[0] : g.colors[1], &second = &first == g.colors.data() ? g.colors[1] : g.colors[0];
    const std::array<float, 4> a = inks(first), b = inks(second);
    constexpr int kSteps = 96;
    o.stops.clear();
    o.inkStops.clear();
    for (int k = 0; k <= kSteps; ++k) {
        const float u = static_cast<float>(k) / kSteps, w = classicWeight(u), t = first.location + (second.location - first.location) * u;
        std::array<float, 4> ink{};
        for (size_t i = 0; i < 4; ++i) ink[i] = a[i] + (b[i] - a[i]) * w;
        const std::array<float, 3> rgb = cmykToRgb(ink, c.cmyk.get());
        o.stops.push_back({t, {rgb[0], rgb[1], rgb[2], 1}});
        o.inkStops.push_back({t, ink});
    }
    return true;
}

Rect fillGradient(Plane& layer, Rect area, PointF p0, PointF p1, const GradientOptions& o, const Mask& selection)
{
    // Angulaire : les points du tracé passent au centre de leur pixel, et la couture tombe sur la rangée de Photoshop
    // dans les deux sens (PhotoCraft #13061 ; les autres formes n'ont pas été mesurées)
    if (o.type == GradientType::Angle) {
        p0 = {std::floor(p0.x) + 0.5f, std::floor(p0.y) + 0.5f};
        p1 = {std::floor(p1.x) + 0.5f, std::floor(p1.y) + 0.5f};
    }
    // Lu un pixel en haut à gauche du centre de chaque pixel, comme PhotoCraft (paint_gradient)
    const Rgba8 a = o.reverse ? o.to : o.from, b = o.reverse ? o.from : o.to;
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        // Sans bruit en RVB et en gris 16 bits, où rien ne fait de bandes (PhotoCraft, #17544)
        const bool dither = o.dither && !(c->format.sample == SampleType::U16 && (c->format.mode == ColorMode::Rgb || c->format.mode == ColorMode::Grayscale));
        const auto mix = [](uint8_t from, uint8_t to, float t) { return (from + (static_cast<float>(to) - from) * t) / 255.f; };
        return paintRowsExact(layer, area, selection, o.fill, PaintMix::Gradient, [&](int y, int x, int count, PaintColor* out) {
            for (int i = 0; i < count; ++i, ++out) {
                const float t = gradientPosition(o.type, p0, p1, static_cast<float>(x + i) - 0.5f, static_cast<float>(y) - 0.5f);
                std::array<float, 4> v{mix(a.r, b.r, t), mix(a.g, b.g, t), mix(a.b, b.b, t), mix(a.a, b.a, t)};
                if (!o.stops.empty()) v = sampleGradient(o.stops, o.reverse ? 1.0f - t : t);
                if (!o.linearStops || !linearLight(c->format) || o.stops.empty()) {
                    const auto rgb = documentRgb(c.get(), {v[0], v[1], v[2]});
                    std::copy_n(rgb.begin(), 3, v.begin());
                }
                if (dither)
                    for (size_t k = 0; k < 3; ++k) v[k] = std::clamp(v[k] + fillDither(x + i, y) / 255.f, 0.f, 1.f);
                *out = PaintColor::of(*c, v);
                if (!o.inkStops.empty() && c->format.mode == ColorMode::Cmyk) {
                    auto ink = sampleGradient(o.inkStops, o.reverse ? 1.0f - t : t);
                    if (dither)
                        for (float& k : ink) k = std::clamp(k + fillDither(x + i, y) / 255.f, 0.f, 1.f);
                    std::copy(ink.begin(), ink.end(), out->native.begin());
                    out->picked = true;
                }
            }
        });
    }
    return paintRows(layer, area, selection, o.fill, [&](int y, int x, int n, uint8_t* out) {
        for (int i = 0; i < n; ++i, out += 4) {
            const float t = gradientPosition(o.type, p0, p1, static_cast<float>(x + i) - 0.5f, static_cast<float>(y) - 0.5f);
            // Bruit d'un niveau au plus, le même sur les trois couleurs (PhotoCraft, dither_noise)
            float noise = 0;
            if (o.dither) noise = fillDither(x + i, y);
            if (!o.stops.empty()) {
                const auto c = sampleGradient(o.stops, o.reverse ? 1.0f - t : t);
                const float alpha = std::clamp(c[3], 0.0f, 1.0f) * 255.0f;
                for (int k = 0; k < 3; ++k)
                    out[k] = static_cast<uint8_t>(std::clamp(std::clamp(c[static_cast<size_t>(k)], 0.0f, 1.0f) * alpha + noise + 0.5f, 0.0f, alpha));
                out[3] = static_cast<uint8_t>(alpha + 0.5f);
                continue;
            }
            const auto mix = [t](uint8_t from, uint8_t to) { return static_cast<float>(from) + (static_cast<float>(to) - static_cast<float>(from)) * t; };
            const float alpha = mix(a.a, b.a);
            const auto channel = [&](uint8_t from, uint8_t to) {
                return static_cast<uint8_t>(std::clamp(mix(from, to) * alpha / 255.0f + noise + 0.5f, 0.0f, alpha));
            };
            out[0] = channel(a.r, b.r);
            out[1] = channel(a.g, b.g);
            out[2] = channel(a.b, b.b);
            out[3] = static_cast<uint8_t>(alpha + 0.5f);
        }
    });
}

Rect fillGradientInk(Plane& ink, Rect area, PointF p0, PointF p1, const GradientOptions& o, const Mask& selection, SampleType sample)
{
    return paintInkTone(ink, area, selection, sample, [&](const Rect& band) { return fillGradient(ink, band, p0, p1, o, selection); });
}

Rect paintInkTone(Plane& ink, Rect area, const Mask& selection, SampleType sample, const std::function<Rect(const Rect& band)>& paint)
{
    if (!selection.empty()) area = area.intersected(selection.bounds());
    Rect changed;
    // Une rangée de tuiles à la fois : la copie reste petite, si haute que soit l'image
    for (int y = area.y; y < area.bottom();) {
        const int next = std::min(area.bottom(), ink.y + (floorDiv(y - ink.y, kTile) + 1) * kTile);
        const Rect band{area.x, y, area.w, next - y}, local = band.translated(-ink.x, -ink.y);
        y = next;
        const auto w = static_cast<size_t>(band.w);
        std::vector<float> stored(w * static_cast<size_t>(band.h)), tone(stored.size()), now(stored.size());
        const auto read = [&](std::vector<float>& to) {
            for (int i = 0; i < band.h; ++i) readCoverage(ink.pixels, local.x, local.y + i, band.w, &to[static_cast<size_t>(i) * w]);
        };
        read(stored);
        for (size_t i = 0; i < stored.size(); ++i) tone[i] = 1.f - stored[i];
        writeCoverage(ink.pixels, sample, local, tone.data());
        read(tone);
        changed = changed.united(paint(band));
        read(now);
        for (size_t i = 0; i < now.size(); ++i) now[i] = now[i] == tone[i] ? stored[i] : 1.f - now[i];
        writeCoverage(ink.pixels, sample, local, now.data());
    }
    return changed;
}

void maskPixels(uint8_t* rgba, Rect r, std::ptrdiff_t stride, const Mask& selection, bool coverage)
{
    if (selection.empty() || r.empty()) return;
    std::vector<uint8_t> sel(static_cast<size_t>(r.w));
    for (int y = 0; y < r.h; ++y) {
        selection.readRow(r.y + y, r.x, r.w, sel.data());
        uint8_t* p = rgba + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4) {
            if (coverage) {
                scaleAlpha(p, sel[static_cast<size_t>(x)]);
                continue;
            }
            p[0] = mul255(p[0], sel[static_cast<size_t>(x)]);
            p[1] = mul255(p[1], sel[static_cast<size_t>(x)]);
            p[2] = mul255(p[2], sel[static_cast<size_t>(x)]);
            p[3] = mul255(p[3], sel[static_cast<size_t>(x)]);
        }
    }
}

} // namespace img

namespace img {

void fillBehind(Plane& plane, Rect r, Rgba8 color)
{
    const Rect local = r.translated(-plane.x, -plane.y);
    if (local.empty()) return;
    if (const std::shared_ptr<const DocumentColor> doc = plane.pixels.color()) {
        // Valeurs exactes : la couleur du document sous les pixels translucides
        const auto n = static_cast<size_t>(doc->format.channels());
        std::vector<float> paper(n), px;
        nativePixel(*doc, {color.r, color.g, color.b, 255}, paper.data());
        for (int y = local.y; y < local.bottom(); y += kTile) {
            const Rect band = Rect{local.x, y, local.w, kTile}.intersected(local);
            px.resize(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * n);
            readNative(plane.pixels, *doc, band, px.data());
            for (size_t i = 0; i < px.size(); i += n) {
                const float a = px[i + n - 1];
                if (a >= 1.f) continue;
                for (size_t k = 0; k + 1 < n; ++k) px[i + k] = px[i + k] * a + paper[k] * (1 - a);
                px[i + n - 1] = 1.f;
            }
            writeNative(plane.pixels, *doc, band, px.data());
        }
        return;
    }
    const uint8_t c[4] = {color.r, color.g, color.b, 255};
    for (int ty = floorDiv(local.y, kTile); ty <= floorDiv(local.bottom() - 1, kTile); ++ty)
        for (int tx = floorDiv(local.x, kTile); tx <= floorDiv(local.right() - 1, kTile); ++tx) {
            const Rect part = local.intersected({tx * kTile, ty * kTile, kTile, kTile});
            const Tile* t = plane.pixels.tile(tx, ty);
            if (!t && part.w == kTile && part.h == kTile) { // tuile vide entière : une seule couleur
                plane.pixels.fillRect(part, {color.r, color.g, color.b, 255});
                continue;
            }
            Tile& dst = plane.pixels.writable(tx, ty);
            for (int y = part.y; y < part.bottom(); ++y) {
                uint8_t* px = dst.at(part.x - tx * kTile, y - ty * kTile);
                for (int x = 0; x < part.w; ++x, px += 4) {
                    const unsigned inv = 255u - px[3];
                    if (inv == 0) continue;
                    for (int k = 0; k < 4; ++k) px[k] = static_cast<uint8_t>(px[k] + mul255(c[k], inv));
                }
            }
        }
}

Rect fillFromPlane(Plane& layer, Rect area, const Plane& source, const Mask& selection, const FillOptions& options)
{
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        const int n = std::min(c->format.channels(), 5);
        return paintRowsExact(layer, area, selection, options, PaintMix::Fill, [&](int y, int x, int w, PaintColor* out) {
            std::vector<float> row(static_cast<size_t>(w) * static_cast<size_t>(c->format.channels()));
            readNative(source.pixels, *c, Rect{x - source.x, y - source.y, w, 1}, row.data());
            for (int i = 0; i < w; ++i, ++out) {
                const float* px = row.data() + static_cast<size_t>(i) * static_cast<size_t>(c->format.channels());
                std::copy(px, px + n, out->native.begin());
                out->rgba = pixelToRgba(c->format, out->native.data(), c->cmyk.get());
            }
        });
    }
    return paintRows(layer, area, selection, options, [&](int y, int x, int n, uint8_t* out) {
        for (int i = 0; i < n; ++i, out += 4) {
            const Rgba8 p = source.pixelAt(x + i, y);
            out[0] = p.r;
            out[1] = p.g;
            out[2] = p.b;
            out[3] = p.a;
        }
    });
}

} // namespace img

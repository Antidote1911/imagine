#include "smartobject.h"

#include "colormanage.h"
#include "colormode.h"
#include "depthlink.h"
#include "displacelink.h"
#include "propertylink.h"
#include "fill.h"
#include "geometry.h"
#include "nativepixels.h"
#include "paintnative.h"
#include "parallel.h"
#include "pixelsource.h"
#include "projection.h"
#include "smartadjustment.h"
#include "smartwarp.h"
#include "transform.h"

#include <algorithm>
#include <charconv>
#include <atomic>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <unordered_map>

namespace img {

uint64_t newContentsId()
{
    static std::atomic<uint64_t> next{0};
    return ++next;
}

static constexpr const char* kMoved = "x:moved=";

bool followsMoves(const SmartFilter& f)
{
    static constexpr std::array<std::string_view, 7> known{"filter.liquify", "filter.adaptiveWideAngle", "filter.render.flame", "filter.render.pictureFrame",
                                                           "filter.render.tree", kPuppetFilter, kPerspectiveFilter};
    return std::ranges::find(known, f.command) != known.end();
}

std::array<int, 2> filterMove(const std::vector<std::string>& values)
{
    for (const std::string& v : values) {
        if (!v.starts_with(kMoved)) continue;
        const char *at = v.data() + std::string_view(kMoved).size(), *end = v.data() + v.size();
        std::array<int, 2> d{};
        const auto x = std::from_chars(at, end, d[0]);
        if (x.ec != std::errc() || x.ptr == end || *x.ptr != ',') return {};
        const auto y = std::from_chars(x.ptr + 1, end, d[1]);
        const auto far = [](int n) { return n < -(1 << 28) || n > (1 << 28); };
        if (y.ec != std::errc() || y.ptr != end || far(d[0]) || far(d[1])) return {};
        return d;
    }
    return {};
}

void moveFilter(std::vector<std::string>& values, int dx, int dy)
{
    const auto [x, y] = filterMove(values);
    std::erase_if(values, [](const std::string& v) { return v.starts_with(kMoved); });
    if (x + dx || y + dy) values.push_back(kMoved + std::to_string(x + dx) + ',' + std::to_string(y + dy));
}

bool workableFrame(const Rect& frame, const Rect& canvas)
{
    const int64_t area = int64_t(frame.w) * frame.h;
    return area > 0 && area <= std::max<int64_t>(100'000'000, 9 * int64_t(canvas.w) * canvas.h);
}

Homography homographyOf(const Affine& m)
{
    Homography h;
    h.m = {m.a, m.c, m.tx, m.b, m.d, m.ty, 0, 0, 1};
    return h;
}

namespace {

bool isAffine(const Homography& h)
{
    return std::abs(h.m[6]) < 1e-12 && std::abs(h.m[7]) < 1e-12 && std::abs(h.m[8] - 1) < 1e-12;
}

Affine affineOf(const Homography& h)
{
    return {h.m[0], h.m[3], h.m[1], h.m[4], h.m[2], h.m[5]};
}

// Un déplacement entier : (dx, dy)
std::optional<std::pair<int, int>> wholeShift(const Homography& h)
{
    if (!isAffine(h)) return std::nullopt;
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    if (!near(h.m[0], 1) || !near(h.m[1], 0) || !near(h.m[3], 0) || !near(h.m[4], 1)) return std::nullopt;
    const double tx = std::round(h.m[2]), ty = std::round(h.m[5]);
    if (!near(h.m[2], tx) || !near(h.m[5], ty)) return std::nullopt;
    return std::pair{static_cast<int>(tx), static_cast<int>(ty)};
}

// Arrondit le bruit d'un produit (0,1 puis 10 doit redonner exactement 1), pour retomber sur un placement exact
Homography snapped(Homography h)
{
    if (std::abs(h.m[8]) > 1e-12)
        for (double& v : h.m) v /= h.m[8];
    for (double& v : h.m)
        if (std::abs(v - std::round(v)) < 1e-9) v = std::round(v);
    return h;
}

void appendStep(std::vector<std::variant<Homography, Warp>>& steps, const Homography& h)
{
    if (!steps.empty())
        if (auto* last = std::get_if<Homography>(&steps.back())) {
            *last = snapped(h * *last);
            return;
        }
    steps.emplace_back(snapped(h));
}

// Le décalage entier du calque depuis le dernier rendu rejoint le placement
SmartObject folded(const Layer& l)
{
    SmartObject sm = *l.smart;
    const int dx = l.x - sm.originX, dy = l.y - sm.originY;
    if (dx || dy) appendStep(sm.steps, homographyOf(Affine::translation(dx, dy)));
    if ((dx || dy) && sm.filterMask) { // le masque filtrant suit l'objet
        sm.filterMask->x += dx;
        sm.filterMask->y += dy;
    }
    if (dx || dy)
        for (SmartFilter& f : sm.filters) {
            if (followsMoves(f)) moveFilter(f.values, dx, dy);
            // La carte suit l'objet ; un lien vivant la remet sur la zone de travail (refreshDisplaceLinks)
            if (f.displacement && f.displacement->link) f.displacement->link->frame = f.displacement->link->frame.translated(dx, dy);
        }
    sm.originX = l.x;
    sm.originY = l.y;
    return sm;
}

// Les valeurs d'un document de ce format sont son image même ; une bichromie ou une image multicouche se montre par ses encres
bool keepsExact(const DocumentColor& c)
{
    const ColorMode m = c.format.mode;
    return !c.format.plainRgb8() && (m == ColorMode::Rgb || m == ColorMode::Cmyk || m == ColorMode::Lab || m == ColorMode::Grayscale);
}

// Une bichromie ou une image multicouche dans un document plus précis que le RVB 8 bits : sa fusion en flottant, gardée
// en RVB 16 bits, ou 32 bits en lumière linéaire si le contenu ou le document l'est
bool fusesDeep(const DocumentColor& c, const DocumentColor* host)
{
    return host && !host->format.plainRgb8() && (c.format.mode == ColorMode::Duotone || c.format.mode == ColorMode::Multichannel);
}
DocumentColor contentsColor(const DocumentColor& c, const DocumentColor* host)
{
    if (keepsExact(c)) return c;
    DocumentColor o;
    if (fusesDeep(c, host)) o.format.sample = linearLight(c.format) || linearLight(host->format) ? SampleType::F32 : SampleType::U16;
    return o;
}
// RVBA de compositeNative dans le format de contentsColor
void compositeDeep(const Document& doc, const DocumentColor& to, Rect r, float* out)
{
    doc.compositeNative(r, out);
    if (!linearLight(to.format) || linearLight(doc.color.format)) return;
    for (float *p = out, *end = out + static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4; p < end; p += 4)
        for (int k = 0; k < 3; ++k) p[k] = srgbToLinear(p[k]);
}

// L'image du contenu (au format from) dans celui du document qui porte l'objet (PhotoCraft, convert_source) : les mêmes
// valeurs dans le même format ; vers le gris, par les profils ; ailleurs, les formules sans profil
// Le profil des valeurs d'un document : un document 32 bits sans profil est aussi en lumière linéaire
IccProfilePtr valuesProfile(const DocumentColor& c)
{
    const IccProfilePtr p = documentProfile(c);
    return linearLight(c.format) ? linearVariant(p) : p;
}
bool sameProfile(const IccProfilePtr& a, const IccProfilePtr& b) { return a == b || (a && b && a->bytes() == b->bytes()); }

// source, wanted : les profils des deux côtés, quand ils sont connus ; différents, les couleurs sont converties (#23742)
void toHost(TileBuffer& b, const DocumentColor& from, const std::shared_ptr<const DocumentColor>& host, const IccProfilePtr& source = nullptr, const IccProfilePtr& wanted = nullptr)
{
    static const DocumentColor plain;
    const DocumentColor& to = host ? *host : plain;
    if (source && wanted && !sameColors(source, wanted)) {
        // Le sRVB et sa forme linéaire ne diffèrent que par la courbe : les formules la suivent exactement
        const auto srgb = [](const IccProfilePtr& p) { return sameColors(p, IccProfile::builtin("srgb")) || sameColors(p, IccProfile::builtin("linear-srgb")); };
        const bool curveOnly = from.format.mode == ColorMode::Rgb && to.format.mode == ColorMode::Rgb && srgb(source) && srgb(wanted);
        if (const auto t = curveOnly ? nullptr : ColorTransform::make(source, wanted, RenderingIntent::RelativeColorimetric, true)) {
            const bool exact = from.format.sample == SampleType::F32 && to.format.sample == SampleType::F32; // les tons au-delà du blanc restent
            convertNative(b, from, to, [&](const float* in, float* out) { exact ? t->exact(in, out) : t->fast(in, out); });
            b.setColor(to.format.plainRgb8() ? nullptr : host);
            return;
        }
    }
    if (!(from.format == to.format) || (from.format.mode == ColorMode::Cmyk && from.cmyk != to.cmyk)) {
        if (from.format == to.format) { // mêmes encres, montrées par un autre profil
            TileBuffer same;
            same.setColor(host);
            for (const auto& [key, t] : b.tiles()) same.setTile(tileKeyX(key), tileKeyY(key), tileFromNative(std::make_shared<NativePixels>(*nativeOf(t.get(), from)), to));
            b = std::move(same);
        } else {
            std::shared_ptr<const ColorTransform> t;
            if (to.format.mode == ColorMode::Grayscale && from.format.mode != ColorMode::Grayscale && !linearLight(from.format) && !linearLight(to.format))
                t = ColorTransform::make(documentProfile(from), workingProfile(ColorMode::Grayscale));
            convertNative(b, from, to, t.get());
        }
    }
    b.setColor(to.format.plainRgb8() ? nullptr : host);
}

// Pixels de tout le document doc, en un calque (origine (0, 0))
Layer compositeLayer(const Document& doc, const DocumentColor* host = nullptr)
{
    Layer out;
    const Rect b = doc.bounds();
    if (b.empty()) return out;
    if (keepsExact(doc.color)) {
        out.pixels = mergedPlane(doc).pixels;
        return out;
    }
    // Par bandes de la hauteur d'une tuile : la mémoire reste bornée
    if (fusesDeep(doc.color, host)) {
        const DocumentColor to = contentsColor(doc.color, host);
        out.pixels.setColor(std::make_shared<const DocumentColor>(to));
        constexpr int kRows = kTile * 4;
        std::vector<float> px(static_cast<size_t>(b.w) * kRows * 4);
        for (int y0 = 0; y0 < b.h; y0 += kRows) {
            const Rect part{0, y0, b.w, std::min(kRows, b.h - y0)};
            compositeDeep(doc, to, part, px.data());
            writeNative(out.pixels, to, part, px.data());
        }
        return out;
    }
    std::vector<uint8_t> band(static_cast<size_t>(b.w) * kTile * 4);
    for (int y0 = 0; y0 < b.h; y0 += kTile) {
        const int rows = std::min(kTile, b.h - y0);
        doc.composite({0, y0, b.w, rows}, band.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
        out.pixels.writeRect({0, y0, b.w, rows}, band.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    }
    return out;
}

// Mode d'empilement : chaque bloc du niveau supérieur (ou de l'unique groupe) rendu seul, puis combinés
// host : format du document qui porte l'objet, s'il n'est pas en RVB 8 bits ; from reçoit le format du résultat
Layer stackLayer(const Document& doc, StackStat stat, const DocumentColor* host, DocumentColor& from)
{
    const std::vector<int> tops = stackFrames(doc);
    const int w = doc.width(), h = doc.height();
    const size_t pixels = static_cast<size_t>(w) * static_cast<size_t>(h);
    // En 8 bits de bout en bout, sinon en flottant dans les couleurs du contenu
    const bool exact = keepsExact(doc.color), deep = exact || host;
    const bool fused = fusesDeep(doc.color, host);
    from = contentsColor(doc.color, host);
    std::vector<std::vector<uint8_t>> frames;
    std::vector<std::vector<float>> values;
    for (int t : tops) {
        const int s = doc.subtreeStart(t);
        std::vector<Layer> block(doc.layers().begin() + s, doc.layers().begin() + t + 1);
        const int base = doc.depth(t);
        for (Layer& l : block) l.depth -= base;
        block.back().clipped = false; // chacun pour lui-même (PhotoCraft #770)
        block.back().blend = BlendMode::Normal;
        Document one = doc;
        one.restore(std::move(block), t - s);
        if (exact || fused) {
            std::vector<float> v(pixels * 4);
            compositeDeep(one, from, one.bounds(), v.data());
            values.push_back(std::move(v));
            continue;
        }
        std::vector<uint8_t> px(pixels * 4);
        one.composite(one.bounds(), px.data(), static_cast<std::ptrdiff_t>(w) * 4);
        if (deep) {
            std::vector<float> v(px.size());
            for (size_t i = 0; i < v.size(); i += 4) {
                const float a = px[i + 3];
                for (size_t c = 0; c < 3 && a > 0; ++c) v[i + c] = std::min(px[i + c] / a, 1.f);
                v[i + 3] = a / 255.f;
            }
            values.push_back(std::move(v));
            continue;
        }
        frames.push_back(std::move(px));
    }
    Layer out;
    if (deep) {
        if (values.empty()) return out;
        const std::vector<float> v = stackCombine(values, pixels, stat, host && host->format.sample == SampleType::F32);
        if (!exact && !fused) from.format.sample = SampleType::U16; // une moyenne d'images 8 bits ne l'est plus
        const auto n = static_cast<size_t>(from.format.channels());
        std::vector<float> px(pixels * n);
        for (size_t i = 0; i < pixels; ++i) {
            const PaintColor c = PaintColor::of(from, {v[i * 4], v[i * 4 + 1], v[i * 4 + 2], v[i * 4 + 3]});
            std::copy_n(c.native.begin(), n, &px[i * n]);
        }
        out.pixels.setColor(std::make_shared<const DocumentColor>(from));
        writeNative(out.pixels, from, {0, 0, w, h}, px.data());
        return out;
    }
    if (frames.empty()) return out;
    const std::vector<uint8_t> combined = stackCombine(frames, pixels, stat);
    out.pixels.writeRect({0, 0, w, h}, combined.data(), static_cast<std::ptrdiff_t>(w) * 4);
    return out;
}

struct CacheEntry {
    std::weak_ptr<const Document> contents;
    std::optional<StackStat> stack;
    std::shared_ptr<const DocumentColor> host;
    IccProfilePtr profile; // celui du document qui porte l'objet
    Layer image;
};
std::mutex cacheMutex;
std::vector<CacheEntry> cache; // le plus récent à la fin

// Tout le calque, avec son masque lié, son masque vectoriel lié et son texte, déplacé de (dx, dy)
void shiftLayer(Layer& l, int dx, int dy)
{
    l.x += dx;
    l.y += dy;
    if (l.mask) l.mask->each([&](LayerMask& m) { m.x += dx, m.y += dy; });
    if (l.vmask) translateVectorMask(*l.vmask, dx, dy);
    if (l.artboard) l.artboard->rect = l.artboard->rect.translated(dx, dy);
    if (l.text) {
        TextContent t = *l.text;
        t.m[4] += dx;
        t.m[5] += dy;
        l.text = std::make_shared<const TextContent>(std::move(t));
    }
    // Un objet dynamique imbriqué suit par son origine : son placement se décale avec ses pixels
}

void shiftDocument(Document& doc, int dx, int dy)
{
    if (!dx && !dy) return;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) shiftLayer(l, dx, dy);
    doc.restore(std::move(layers), doc.activeOrNone(), {}, false);
}

// Un calque du contenu porté par une transformation du placement (Convertir en calques), avec la méthode qui
// dessinait l'objet. Une variante du bicubique le dessine sur des pixels entiers : ses pixels et les masques des calques et des
// groupes y vont aussi, sans rien au-delà (PhotoCraft #28339)
void transformWhole(Layer& l, const Homography& exact, const Rect& canvas, Resample method)
{
    const bool raster = !l.smart && !l.text && !l.shape && !l.fill && !l.adjustment && !l.filterLayer;
    const Homography h = raster ? snappedPlacement(canvas, exact, method).value_or(exact) : exact;
    if (l.smart) {
        const Resample own = placementMethod(l.smart->sampling(), l.pixels.color().get());
        mapFilterMask(l, [&](LayerMask& m) { projectMask(m, h, own); });
        transformSmartObject(l, h);
        if (l.mask) l.mask->each([&](LayerMask& m) { projectMask(m, h, own); });
        if (l.vmask) mapVectorMask(*l.vmask, [&h](double x, double y) { return h.apply(x, y); });
        return;
    }
    if (isAffine(h)) {
        const Affine m = affineOf(h);
        const bool boxed = raster && snappedPlacement(canvas, exact, method);
        // Sur des pixels entiers, ce qui dépasse de la zone de travail et un masque ne vont pas au-delà de leur propre boîte
        const auto within = [&](const Layer& part) {
            const Rect b = contentBounds(part);
            const auto low = [](double v) { return static_cast<int>(std::floor(v + 1e-6)); };
            const auto high = [](double v) { return static_cast<int>(std::ceil(v - 1e-6)); };
            ProjectionOptions o;
            o.canvas = canvas;
            const int x = low(m.a * b.x + m.tx), y = low(m.d * b.y + m.ty);
            if (!b.empty()) o.clip = Rect{x, y, high(m.a * b.right() + m.tx) - x, high(m.d * b.bottom() + m.ty) - y};
            return projectPixels(part, h, method, o);
        };
        if (l.hasPixels()) {
            const Rect b = contentBounds(l);
            const Layer moved = boxed && b.united(canvas) != canvas ? within(l) : transformedLayer(l, m, method, canvas);
            l.pixels = moved.pixels;
            l.x = moved.x;
            l.y = moved.y;
        }
        if (l.mask) l.mask->each([&](LayerMask& one) { boxed ? setMaskFromLayer(one, within(maskAsLayer(one))) : transformMask(one, m, method, canvas); });
        if (l.vmask) mapVectorMask(*l.vmask, [&h](double x, double y) { return h.apply(x, y); });
        transformText(l, m);
        if (l.artboard) l.artboard->rect = mappedBounds(l.artboard->rect, m);
        return;
    }
    if (l.hasPixels()) {
        const Layer moved = projectedLayer(l, h, method);
        l.pixels = moved.pixels;
        l.x = moved.x;
        l.y = moved.y;
    }
    l.text.reset(); // la perspective ne se garde pas dans un texte : ses pixels restent
    if (l.mask) l.mask->each([&](LayerMask& m) { projectMask(m, h, method); });
    if (l.vmask) mapVectorMask(*l.vmask, [&h](double x, double y) { return h.apply(x, y); });
}

} // namespace

TileBuffer flattenedFor(const Document& doc, const std::shared_ptr<const DocumentColor>& host)
{
    Layer image = compositeLayer(doc, host.get());
    toHost(image.pixels, contentsColor(doc.color, host.get()), host);
    return std::move(image.pixels);
}

// Le profil des valeurs de l'image d'un contenu, faite au format image par contentsColor
static IccProfilePtr contentsProfile(const DocumentColor& c, const DocumentColor& image)
{
    if (c.format.mode == ColorMode::Duotone || c.format.mode == ColorMode::Multichannel) return IccProfile::builtin(linearLight(image.format) ? "linear-srgb" : "srgb");
    return valuesProfile(c);
}

void adoptSmartProfiles(Document& doc)
{
    IccProfilePtr profile;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const auto& smart = std::as_const(doc).layer(i).smart;
        if (!smart) continue;
        if (!profile) profile = valuesProfile(doc.color);
        if (sameProfile(smart->hostProfile, profile)) continue;
        auto next = std::make_shared<SmartObject>(*smart);
        next->hostProfile = profile;
        doc.layer(i).smart = std::move(next);
    }
}

Layer smartContentsImage(const SmartObject& sm, const std::shared_ptr<const DocumentColor>& host)
{
    if (!sm.contents) return {};
    const auto sameHost = [&host](const std::shared_ptr<const DocumentColor>& o) { return o == host || (o && host && *o == *host); };
    {
        const std::lock_guard lock(cacheMutex);
        for (auto it = cache.begin(); it != cache.end(); ++it)
            if (it->contents.lock() == sm.contents && it->stack == sm.stackMode && sameProfile(it->profile, sm.hostProfile) && sameHost(it->host)) {
                CacheEntry e = std::move(*it);
                cache.erase(it);
                cache.push_back(std::move(e));
                return cache.back().image;
            }
    }
    DocumentColor from = contentsColor(sm.contents->color, host.get());
    Layer image = sm.stackMode ? stackLayer(*sm.contents, *sm.stackMode, host.get(), from) : compositeLayer(*sm.contents, host.get());
    toHost(image.pixels, from, host, sm.hostProfile ? contentsProfile(sm.contents->color, from) : nullptr, sm.hostProfile);
    const std::lock_guard lock(cacheMutex);
    std::erase_if(cache, [](const CacheEntry& e) { return e.contents.expired(); });
    cache.push_back({sm.contents, sm.stackMode, host, sm.hostProfile, image});
    if (cache.size() > 16) cache.erase(cache.begin());
    return image;
}

std::vector<int> stackFrames(const Document& doc)
{
    std::vector<int> tops = doc.childrenOf(-1);
    if (tops.size() == 1 && doc.isGroup(tops.front())) tops = doc.childrenOf(tops.front());
    std::erase_if(tops, [&](int i) { return !doc.layer(i).visible; });
    return tops;
}

std::vector<std::shared_ptr<const void>> forgetSmartContents(const std::vector<const Document*>& contents)
{
    std::vector<std::shared_ptr<const void>> out;
    const std::lock_guard lock(cacheMutex);
    std::erase_if(cache, [&](CacheEntry& e) {
        const auto held = e.contents.lock();
        if (held && std::ranges::find(contents, held.get()) == contents.end()) return false;
        out.push_back(std::make_shared<const Layer>(std::move(e.image)));
        return true;
    });
    return out;
}

Resample placementMethod(Resample method, const DocumentColor* host)
{
    static const DocumentColor plain;
    const PixelFormat f = (host ? *host : plain).format;
    const bool measured = f.mode == ColorMode::Rgb && (f.sample == SampleType::U8 || f.sample == SampleType::U16);
    return measured ? method : withoutVariants(method);
}

std::optional<Homography> snappedPlacement(const Rect& source, const Homography& h, Resample method)
{
    const auto near = [](double v, double to) { return std::abs(v - to) < 1e-9; };
    const double sx = h.m[0], sy = h.m[4];
    if (method == withoutVariants(method) || source.empty() || !isAffine(h) || !near(h.m[1], 0) || !near(h.m[3], 0)) return std::nullopt;
    if (!(sx > 0) || !(sy > 0) || (near(sx, 1) && near(sy, 1))) return std::nullopt;
    const auto whole = [](double v) { return std::floor(v + 0.5 + 1e-6); };
    const double x0 = whole(sx * source.x + h.m[2]), y0 = whole(sy * source.y + h.m[5]);
    const double kx = (whole(sx * source.right() + h.m[2]) - x0) / source.w, ky = (whole(sy * source.bottom() + h.m[5]) - y0) / source.h;
    if (!std::isfinite(kx) || !std::isfinite(ky) || !(kx > 0) || !(ky > 0)) return std::nullopt;
    return Homography{{kx, 0, x0 - kx * source.x, 0, ky, y0 - ky * source.y, 0, 0, 1}};
}

// Le contenu de l'objet, placé, avant ses filtres
static Layer placedContents(const SmartObject& sm, const std::shared_ptr<const DocumentColor>& host, bool placing, std::optional<Rect> clip)
{
    Layer cur = smartContentsImage(sm, host);
    Resample method = placementMethod(sm.sampling(), host.get());
    // Une déformation ne connaît qu'un filtre lisse
    if (std::ranges::any_of(sm.steps, [](const auto& step) { return std::holds_alternative<Warp>(step); })) method = withoutVariants(method);
    // Tant que l'image est celle du contenu, ses bords sont ceux de sa zone de travail : opaque jusque-là, elle le reste
    ProjectionOptions canvas;
    if (sm.contents) canvas.source = canvas.canvas = sm.contents->bounds();
    for (const auto& step : sm.steps) {
        if (const auto* h = std::get_if<Homography>(&step)) {
            // À l'importation, le placement centré reste exact dans l'objet. Seule
            // la translation des pixels déjà ajustés à la taille est arrondie (#14114).
            Homography matrix = *h;
            if (placing && isAffine(matrix) && matrix.m[1] == 0 && matrix.m[3] == 0 && matrix.m[0] == matrix.m[4] && matrix.m[0] > 0) {
                matrix.m[2] = std::round(matrix.m[2]);
                matrix.m[5] = std::round(matrix.m[5]);
            }
            if (const auto shift = wholeShift(matrix)) {
                cur.x += shift->first;
                cur.y += shift->second;
                if (canvas.source) canvas.source = canvas.canvas = canvas.source->translated(shift->first, shift->second);
            } else {
                // Seule la dernière projection sans filtre peut être limitée à la zone d’aperçu.
                if (&step == &sm.steps.back() && sm.filters.empty()) canvas.clip = clip;
                if (canvas.source) matrix = snappedPlacement(*canvas.source, matrix, method).value_or(matrix);
                cur = projectPixels(cur, matrix, method, canvas);
                canvas = {};
            }
        } else if (const auto* w = std::get_if<Warp>(&step)) {
            cur = warpedLayerMesh(cur, *w, method);
            canvas = {};
        }
    }
    return cur;
}

namespace {
// Ce dont dépend une étape d'un rendu, en plus de ses filtres
struct StageSource {
    std::weak_ptr<const Document> contents;
    std::optional<StackStat> stack;
    Resample sampling;
    std::vector<std::variant<Homography, Warp>> steps;
    IccProfilePtr profile;
    std::shared_ptr<const DocumentColor> host;
    Rect canvas;
    bool placing;
    ColorSettings colors;

    bool operator==(const StageSource& o) const
    {
        const auto sameStep = [](const auto& s, const auto& t) {
            if (s.index() != t.index()) return false;
            if (const auto* h = std::get_if<Homography>(&s)) return h->m == std::get<Homography>(t).m;
            return std::get<Warp>(s) == std::get<Warp>(t);
        };
        const auto held = contents.lock();
        return held && held == o.contents.lock() && stack == o.stack && sampling == o.sampling && canvas == o.canvas && placing == o.placing &&
               (host == o.host || (host && o.host && *host == *o.host)) && sameProfile(profile, o.profile) && colors == o.colors &&
               std::ranges::equal(steps, o.steps, sameStep);
    }
};

struct SmartStage {
    Plane image;
    Rect extent; // où les filtres suivants répètent les bords
};

struct StageEntry {
    std::shared_ptr<const StageSource> source;
    std::vector<std::shared_ptr<const SmartFilter>> filters; // déjà appliqués ; aucun : l'objet placé
    SmartStage stage;
    size_t bytes = 0;
    bool last = false; // le résultat de toute la pile, pas encore resservi
};

std::mutex stageMutex;
std::vector<StageEntry> stages; // la plus récente à la fin
size_t stageBudget = size_t(768) << 20; // comme PhotoCraft
std::atomic<uint64_t> filtersRun = 0;

// Le calcul de ce filtre ne dépend que de ce que compare sameStep : ni d'une carte liée à un autre calque, ni d'un module externe
bool keepsStage(const SmartFilter& f)
{
    if (f.displacement) return !f.displacement->link;
    return f.mockup || (f.fn.id() && f.command != "plugin.run");
}

bool sameStep(const SmartFilter& f, const SmartFilter& g)
{
    if (f.mockup || g.mockup || f.displacement || g.displacement) return f.sameSettings(g);
    return f.fn.id() == g.fn.id() && f.command == g.command && f.blend == g.blend && f.opacity == g.opacity && filterMove(f.values) == filterMove(g.values);
}

size_t stageSize(const Plane& p)
{
    size_t n = 0;
    for (const auto& [key, t] : p.pixels.tiles()) {
        n += t->px.size();
        if (t->native) n += t->native->px.size();
        if (t->nativeProxy) n += t->nativeProxy->size();
    }
    return n;
}

// L'étape la plus avancée qui convient à ces filtres, et combien elle en a déjà
std::optional<std::pair<size_t, SmartStage>> keptStage(const StageSource& source, const std::vector<const SmartFilter*>& filters, size_t most)
{
    const std::lock_guard lock(stageMutex);
    size_t best = stages.size();
    for (size_t i = 0; i < stages.size(); ++i) {
        const StageEntry& e = stages[i];
        if (e.filters.size() > most || (best < stages.size() && e.filters.size() <= stages[best].filters.size())) continue;
        if (!std::ranges::equal(e.filters, std::span(filters).first(e.filters.size()), [](const auto& f, const SmartFilter* g) { return sameStep(*f, *g); })) continue;
        if (*e.source == source) best = i;
    }
    if (best == stages.size()) return std::nullopt;
    StageEntry e = std::move(stages[best]);
    stages.erase(stages.begin() + static_cast<std::ptrdiff_t>(best));
    e.last = false;
    stages.push_back(std::move(e));
    return std::pair(stages.back().filters.size(), stages.back().stage);
}

void keepStage(const std::shared_ptr<const StageSource>& source, std::vector<std::shared_ptr<const SmartFilter>> filters, const SmartStage& stage, bool last)
{
    StageEntry e{source, std::move(filters), stage, stageSize(stage.image), last};
    std::vector<StageEntry> gone; // libérées hors du verrou
    const std::lock_guard lock(stageMutex);
    if (e.bytes > stageBudget) return;
    const auto drop = [&gone](std::vector<StageEntry>::iterator it) {
        gone.push_back(std::move(*it));
        return stages.erase(it);
    };
    // Les résultats successifs d'un même réglage ne s'accumulent pas
    for (auto it = stages.begin(); it != stages.end();)
        it = it->source->contents.expired() || (last && it->last && *it->source == *source) ? drop(it) : it + 1;
    // Celui de toute la pile part le premier : c'est en général l'image du calque
    stages.insert(last ? stages.begin() : stages.end(), std::move(e));
    size_t held = 0;
    for (const StageEntry& s : stages) held += s.bytes;
    while (held > stageBudget || stages.size() > 64) {
        held -= stages.front().bytes;
        drop(stages.begin());
    }
}
} // namespace

uint64_t SmartCalculation::newId()
{
    static std::atomic<uint64_t> next = 0;
    return ++next;
}

size_t smartStageBytes()
{
    const std::lock_guard lock(stageMutex);
    size_t held = 0;
    for (const StageEntry& e : stages) held += e.bytes;
    return held;
}

size_t smartStageBudget(std::optional<size_t> set)
{
    const std::lock_guard lock(stageMutex);
    return set ? std::exchange(stageBudget, *set) : stageBudget;
}

uint64_t smartFiltersRun() { return filtersRun; }

std::vector<std::shared_ptr<const void>> forgetSmartStages(bool unused)
{
    std::vector<std::shared_ptr<const void>> out;
    const std::lock_guard lock(stageMutex);
    std::erase_if(stages, [&](StageEntry& e) {
        if (unused && !e.source->contents.expired()) return false;
        out.push_back(std::make_shared<const StageEntry>(std::move(e)));
        return true;
    });
    return out;
}

static std::optional<std::pair<Plane, Rect>> filteredContents(Layer& out, const SmartObject& sm, const std::shared_ptr<const DocumentColor>& host, bool placing,
                                                              std::optional<Rect> clip, bool given = false);
static void maskSmartFilters(Layer& placed, const std::pair<Plane, Rect>& run, const SmartObject& sm);

static void renderSmart(Layer& l, bool placing, std::optional<Rect> clip = {})
{
    if (!l.smart) return;
    SmartObject sm = folded(l);
    Layer cur;
    if (const auto run = filteredContents(cur, sm, l.pixels.color(), placing, clip)) maskSmartFilters(cur, *run, sm);
    l.pixels = cur.pixels;
    l.x = cur.x;
    l.y = cur.y;
    sm.originX = l.x;
    sm.originY = l.y;
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
}

void renderSmartObject(Layer& l) { renderSmart(l, false); }

std::optional<Layer> withoutSmartFilters(const Layer& l)
{
    if (!l.smart || !l.smart->contents || !l.smart->filtersEnabled ||
        std::none_of(l.smart->filters.begin(), l.smart->filters.end(), [](const SmartFilter& f) { return f.visible; }))
        return std::nullopt;
    Layer bare = l;
    auto sm = std::make_shared<SmartObject>(*l.smart);
    sm->filters.clear();
    sm->filterMask.reset();
    bare.smart = std::move(sm);
    renderSmartObject(bare);
    return contentBounds(bare).empty() ? std::nullopt : std::optional(std::move(bare));
}

namespace {
std::function<PlaneFilter(const SmartFilter&)> smartFilterResolver;

// Un objet imbriqué ou rechargé en dehors de la fenêtre n'est pas forcément passé par le cache.
PlaneFilter resolveFilter(const SmartFilter& f)
{
    if (smartFilterResolver)
        if (auto fn = smartFilterResolver(f)) return fn;
    if (auto fn = recordedWarpFilter(f)) return fn;
    return recordedAdjustmentFilter(f);
}
}

void setSmartFilterResolver(std::function<PlaneFilter(const SmartFilter&)> resolver)
{
    smartFilterResolver = std::move(resolver);
}

bool resolveSmartFilters(SmartObject& sm)
{
    for (SmartFilter& f : sm.filters)
        if (f.visible && !f.fn && !f.mockup && !f.displacement && !(f.fn = resolveFilter(f))) return false;
    return true;
}

bool canSetSmartInterpolation(const Layer& l)
{
    if (!l.smart || !l.smart->contents || (l.allLocks() & LockAll)) return false;
    if (!l.smart->filtersEnabled) return true;
    for (const SmartFilter& f : l.smart->filters)
        if (f.visible && !f.mockup && !f.displacement && !f.fn && !resolveFilter(f)) return false;
    return true;
}

std::vector<std::string> skippedSmartFilters(const Layer& l)
{
    std::vector<std::string> names;
    if (!l.smart || !l.smart->filtersEnabled) return names;
    for (const SmartFilter& f : l.smart->filters)
        if (f.visible && !f.mockup && !f.displacement && !f.fn && !resolveFilter(f)) names.push_back(f.name.empty() ? f.command : f.name);
    return names;
}

namespace {
// Le contenu de l'objet tel que method le dessine, et si c'est dans une boîte de pixels entiers ; vide s'il est déformé
std::optional<std::pair<Homography, bool>> drawnPlacement(const SmartObject& sm, Resample method)
{
    if (!sm.contents) return std::nullopt;
    Homography total;
    for (const auto& step : sm.steps) {
        const auto* h = std::get_if<Homography>(&step);
        if (!h) return std::nullopt;
        total = *h * total;
    }
    total = snapped(total);
    if (const auto box = snappedPlacement(sm.contents->bounds(), total, method)) return std::pair{*box, true};
    return std::pair{total, false};
}

// Où vont les masques d'un objet dessiné avec from, qui l'est ensuite avec to : des pixels de l'un à ceux de l'autre ; vide si
// aucun n'est dans une boîte de pixels entiers. fit : du contenu de to à celui de from, quand il a changé de taille
std::optional<Homography> boxMove(const SmartObject& from, const SmartObject& to, const DocumentColor* host, const Homography& fit = {})
{
    const auto was = drawnPlacement(from, placementMethod(from.sampling(), host)), now = drawnPlacement(to, placementMethod(to.sampling(), host));
    if (!was || !now || (!was->second && !now->second)) return std::nullopt;
    const auto back = (was->first * fit).inverted();
    if (!back) return std::nullopt;
    const Homography h = snapped(now->first * *back);
    return std::ranges::all_of(h.m, [](double v) { return std::isfinite(v); }) ? std::optional(h) : std::nullopt;
}

// Les masques liés et le masque filtrant de l'objet, avant qu'il soit redessiné
void moveSmartMasks(Layer& l, const Homography& h, Resample method)
{
    if (h.m == Homography{}.m) return;
    const auto move = [&](LayerMask& m) { isAffine(h) ? transformMask(m, affineOf(h), method) : projectMask(m, h, method); };
    mapFilterMask(l, move);
    if (l.mask) l.mask->eachLinked(move);
    if (l.vmask && l.vmask->linked) {
        if (isAffine(h)) transformVectorMask(l, affineOf(h));
        else mapVectorMask(*l.vmask, [&h](double x, double y) { return h.apply(x, y); });
    }
}
} // namespace

bool setSmartInterpolation(Layer& l, Resample method)
{
    if (method != Resample::Nearest && method != Resample::Bilinear && method != Resample::Bicubic) return false;
    if (!canSetSmartInterpolation(l) || l.smart->method == method) return false;
    auto sm = std::make_shared<SmartObject>(*l.smart);
    sm->method = method;
    const DocumentColor* host = l.pixels.color().get();
    const SmartObject was = folded(l);
    SmartObject now = was;
    now.method = method;
    if (const auto to = boxMove(was, now, host)) moveSmartMasks(l, *to, placementMethod(method, host));
    sm->filterMask = l.smart->filterMask;
    l.smart = std::move(sm);
    renderSmartObject(l);
    return true;
}

std::vector<std::string> smartFilterValues(const Layer& l, int index)
{
    if (!l.smart || index < 0 || static_cast<size_t>(index) >= l.smart->filters.size()) return {};
    return folded(l).filters[static_cast<size_t>(index)].values;
}

static PlaneFilter filterCalculation(const SmartFilter& f)
{
    if (f.mockup) return [m = f.mockup](Plane& p, const Rect& r, const Mask&) {
        applyMockup(p, r, *m);
        return r;
    };
    if (f.displacement && f.displacement->link) return [settings = *f.displacement](Plane& p, const Rect& r, const Mask&) {
        const auto map = displacementMap(settings);
        if (!map) return Rect{};
        return applyFilter(p, r, {}, false, [&](FloatImage& px, int w, int h, int x0, int y0) {
            displacePlaced(px, w, h, {0, 0, w, h}, settings.link->frame.translated(-x0, -y0), *map, static_cast<float>(settings.horizontal),
                           static_cast<float>(settings.vertical), settings.wrap);
        }, false, FilterReach::Source, {FilterSamples::Channels, {}, {}});
    };
    if (f.displacement) return [settings = *f.displacement](Plane& p, const Rect& r, const Mask&) {
        return applyFilter(p, r, {}, false, [&](FloatImage& px, int w, int h, int, int) {
            displace(px, w, h, {0, 0, w, h}, settings);
        }, false, FilterReach::Source, {FilterSamples::Channels, {}, {}});
    };
    if (f.fn) return f.fn;
    return resolveFilter(f);
}

// Le contenu placé et ses filtres visibles, sans le masque filtrant. Rend les pixels d'avant et la zone que dose le masque ; rien
// si aucun filtre ne s'est appliqué. given : out est déjà le contenu placé, et rien n'est gardé
static std::optional<std::pair<Plane, Rect>> filteredContents(Layer& out, const SmartObject& sm, const std::shared_ptr<const DocumentColor>& host, bool placing,
                                                              std::optional<Rect> clip, bool given)
{
    std::vector<const SmartFilter*> filters;
    if (sm.filtersEnabled)
        for (const SmartFilter& f : sm.filters)
            if (f.visible) filters.push_back(&f);
    if (filters.empty()) {
        if (!given) out = placedContents(sm, host, placing, clip);
        return {};
    }
    // Les étapes gardées : jusqu'au premier filtre dont le résultat peut changer sans ses réglages
    const bool keeps = !given && sm.contents;
    const size_t kept = !keeps ? 0 : static_cast<size_t>(std::ranges::find_if(filters, [](const SmartFilter* f) { return !keepsStage(*f); }) - filters.begin());
    const auto source = std::make_shared<const StageSource>(
        StageSource{sm.contents, sm.stackMode, sm.sampling(), sm.steps, sm.hostProfile, host, sm.filterCanvas, placing, colorSettings()});
    const auto deepest = kept ? keptStage(*source, filters, kept) : std::nullopt;
    SmartStage placed;
    if (auto first = keeps ? keptStage(*source, filters, 0) : std::nullopt) {
        placed = std::move(first->second);
        static_cast<Plane&>(out) = placed.image;
    } else {
        if (!given) out = placedContents(sm, host, placing, clip);
        placed = {out, contentBounds(out).united(sm.filterCanvas)};
        if (keeps && !deepest) keepStage(source, {}, placed, false); // elle ne chasse pas l'étape dont on part
    }
    const Rect content = contentBounds(out);
    Rect extent = placed.extent;
    if (extent.empty()) return {};
    size_t done = 0;
    if (deepest && deepest->first) {
        done = deepest->first;
        static_cast<Plane&>(out) = deepest->second.image;
        extent = deepest->second.extent;
    }
    bool any = done > 0;
    std::vector<std::shared_ptr<const SmartFilter>> applied;
    for (size_t i = 0; i < filters.size(); ++i) {
        const SmartFilter& f = *filters[i];
        if (i < kept) applied.push_back(std::make_shared<const SmartFilter>(f));
        if (i < done) continue;
        const auto fn = filterCalculation(f);
        if (!fn) continue;
        any = true;
        ++filtersRun;
        const Plane before = out;
        // Les textures remplissent le cadre du contenu placé, même s’il déborde du document.
        // Comme dans PhotoCraft (filter_bounds), le motif ne dépend pas des filtres précédents.
        const bool texture = f.command == "filter.render.clouds" || f.command == "filter.render.differenceClouds" || f.command == "filter.render.fibers";
        const Rect area = texture && !content.empty() ? content : extent;
        const auto [dx, dy] = followsMoves(f) ? filterMove(f.values) : std::array<int, 2>{0, 0};
        if (dx || dy) { // comme à la place du réglage
            out.x -= dx, out.y -= dy;
            fn(out, FilterArea(area.translated(-dx, -dy), content.translated(-dx, -dy), sm.filterCanvas), Mask{});
            out.x += dx, out.y += dy;
        } else {
            fn(out, FilterArea(area, content, sm.filterCanvas), Mask{});
        }
        if (f.blend != BlendMode::Normal || f.opacity != 255) {
            // Options de fusion : le résultat fondu sur ce que le filtre a reçu, comme Édition › Atténuer
            Plane faded = before;
            fadePixels(faded, before, out, f.opacity, f.blend);
            static_cast<Plane&>(out) = faded; // une déformation peut avoir changé l'origine
        }
        // Elle emmène des pixels hors du cadre : le masque filtrant les dose aussi, et les filtres suivants les voient
        if (isWarpFilter(f)) extent = extent.united(contentBounds(out));
        if (i < kept) keepStage(source, applied, {out, extent}, i + 1 == filters.size());
    }
    if (!any) return {};
    return std::pair(placed.image, extent.united(placed.image.bounds()));
}

// Masque filtrant : entre les pixels d'avant les filtres (noir) et ceux d'après (blanc), sur la partie area. Rend cette partie,
// prête à être écrite dans la seconde image
static std::vector<float> maskedNative(const Plane& original, const Plane& filtered, const LayerMask& m, const DocumentColor& c, const Rect& area)
{
    const auto n = static_cast<size_t>(c.format.channels()), w = static_cast<size_t>(area.w);
    std::vector<float> after(w * static_cast<size_t>(area.h) * n), was(after.size()), k(w);
    readNative(filtered.pixels, c, area.translated(-filtered.x, -filtered.y), after.data());
    readNative(original.pixels, c, area.translated(-original.x, -original.y), was.data());
    for (int row = 0; row < area.h; ++row) {
        readMaskRow(m, area.x, area.y + row, area.w, k.data());
        for (size_t x = 0; x < w; ++x) {
            const size_t i = (static_cast<size_t>(row) * w + x) * n;
            if (k[x] >= 1.f) continue;
            if (k[x] > 0.f) mixPixel(c, &was[i], &after[i], k[x]);
            std::copy_n(&was[i], n, &after[i]);
        }
    }
    return after;
}

static bool allWhite(const LayerMask& m, const Rect& area)
{
    std::vector<uint8_t> gray(static_cast<size_t>(area.w));
    for (int y = area.y; y < area.bottom(); ++y) {
        readMaskRow(m, area.x, y, area.w, gray.data());
        if (std::ranges::any_of(gray, [](uint8_t k) { return k != 255; })) return false;
    }
    return true;
}

static std::vector<uint8_t> masked8(const Plane& original, const Plane& filtered, const LayerMask& m, const Rect& area)
{
    std::vector<uint8_t> done(static_cast<size_t>(area.w) * static_cast<size_t>(area.h) * 4), before(done.size()), gray(static_cast<size_t>(area.w));
    const std::ptrdiff_t stride = static_cast<std::ptrdiff_t>(area.w) * 4;
    filtered.pixels.readRect(area.translated(-filtered.x, -filtered.y), done.data(), stride);
    original.pixels.readRect(area.translated(-original.x, -original.y), before.data(), stride);
    size_t i = 0;
    for (int row = 0; row < area.h; ++row) {
        readMaskRow(m, area.x, area.y + row, area.w, gray.data());
        for (const uint8_t k : gray) {
            if (k != 255)
                for (size_t c = i; c < i + 4; ++c) done[c] = static_cast<uint8_t>((before[c] * (255 - k) + done[c] * k + 127) / 255);
            i += 4;
        }
    }
    return done;
}

// out reçoit les parties parts (des rectangles du document, sans recouvrement) ; whole : c'est encore l'image filtrée, et parts la couvre
static void mixFilterMask(TileBuffer& out, const Plane& original, const Plane& filtered, const LayerMask& m, const std::vector<Rect>& parts, bool whole)
{
    constexpr size_t kBatch = 64; // parties calculées ensemble, puis écrites l'une après l'autre
    const std::shared_ptr<const DocumentColor> c = filtered.pixels.color();
    for (size_t from = 0; from < parts.size(); from += kBatch) {
        const size_t n = std::min(kBatch, parts.size() - from);
        std::vector<std::vector<float>> deep(c ? n : 0);
        std::vector<std::vector<uint8_t>> plain(c ? 0 : n);
        parallelFor(n, [&](size_t i) {
            if (c) deep[i] = maskedNative(original, filtered, m, *c, parts[from + i]);
            else if (!whole || !allWhite(m, parts[from + i])) plain[i] = masked8(original, filtered, m, parts[from + i]);
        });
        for (size_t i = 0; i < n; ++i) {
            const Rect r = parts[from + i].translated(-filtered.x, -filtered.y);
            if (c) writeNative(out, *c, r, deep[i].data());
            else if (!plain[i].empty()) out.writeRect(r, plain[i].data(), static_cast<std::ptrdiff_t>(r.w) * 4);
        }
    }
    out.pruneEmpty();
}

// area découpée selon les tuiles d'un tampon posé en (x, y)
static std::vector<Rect> tileParts(const Rect& area, int x, int y)
{
    std::vector<Rect> parts;
    if (area.empty()) return parts;
    for (int ty = floorDiv(area.y - y, kTile); ty <= floorDiv(area.bottom() - 1 - y, kTile); ++ty)
        for (int tx = floorDiv(area.x - x, kTile); tx <= floorDiv(area.right() - 1 - x, kTile); ++tx)
            parts.push_back(area.intersected({x + tx * kTile, y + ty * kTile, kTile, kTile}));
    return parts;
}

// placed : l'objet filtré, dosé ici par son masque filtrant
static void maskSmartFilters(Layer& placed, const std::pair<Plane, Rect>& run, const SmartObject& sm)
{
    if (!sm.filterMask || !sm.filterMask->enabled) return;
    const Plane filtered = placed;
    mixFilterMask(placed.pixels, run.first, filtered, *sm.filterMask, tileParts(run.second, placed.x, placed.y), true);
}

void applySmartFilters(Layer& placed, const SmartObject& sm)
{
    if (const auto run = filteredContents(placed, sm, placed.pixels.color(), false, {}, true)) maskSmartFilters(placed, *run, sm);
}

FilterMaskRender::FilterMaskRender(const Layer& l, const Rect& canvas)
{
    static_cast<Plane&>(object_) = l;
    if (!l.smart) return;
    SmartObject sm = folded(l);
    if (!canvas.empty()) sm.filterCanvas = canvas;
    object_.smart = std::make_shared<const SmartObject>(std::move(sm));
}

bool FilterMaskRender::fits(const Layer& l, const Rect& canvas) const
{
    if (!l.smart || !object_.smart) return false;
    const SmartObject& a = *object_.smart;
    const SmartObject& b = *l.smart;
    const auto &ca = object_.pixels.color(), &cb = l.pixels.color();
    const auto sameStep = [](const auto& s, const auto& t) {
        if (s.index() != t.index()) return false;
        if (const auto* h = std::get_if<Homography>(&s)) return h->m == std::get<Homography>(t).m;
        return std::get<Warp>(s) == std::get<Warp>(t);
    };
    return l.x == b.originX && l.y == b.originY && a.contents == b.contents && a.stackMode == b.stackMode && a.sampling() == b.sampling() &&
           a.filtersEnabled == b.filtersEnabled && a.filterCanvas == (canvas.empty() ? b.filterCanvas : canvas) &&
           (ca == cb || (ca && cb && *ca == *cb)) && std::ranges::equal(a.steps, b.steps, sameStep) &&
           std::ranges::equal(a.filters, b.filters, [](const SmartFilter& f, const SmartFilter& g) { return f.sameSettings(g); });
}

// Les tuiles de b égales à celles de from, à la même place, deviennent les mêmes : une seule copie en mémoire
static void shareTiles(TileBuffer& b, const TileBuffer& from)
{
    std::vector<uint64_t> keys;
    for (const auto& [key, t] : b.tiles())
        if (const Tile* o = from.tile(tileKeyX(key), tileKeyY(key)); o && o != t.get()) keys.push_back(key);
    std::vector<uint8_t> same(keys.size());
    parallelFor(keys.size(), [&](size_t i) {
        const Tile &p = *b.tiles().at(keys[i]), &q = *from.tiles().at(keys[i]);
        if (p.gray || q.gray || p.nativeProxy || q.nativeProxy || !p.native != !q.native || p.px != q.px) return;
        same[i] = !p.native || (p.native->format == q.native->format && p.native->px == q.native->px);
    });
    for (size_t i = 0; i < keys.size(); ++i)
        if (same[i]) b.setTile(tileKeyX(keys[i]), tileKeyY(keys[i]), from.tiles().at(keys[i]));
}

void FilterMaskRender::prepare()
{
    if (!object_.smart) return;
    Layer placed;
    if (auto run = filteredContents(placed, *object_.smart, object_.pixels.color(), false, {})) {
        without_ = std::move(run->first);
        area_ = run->second;
    }
    with_ = static_cast<const Plane&>(placed);
    // L'image du calque est presque toujours déjà ce rendu : la partager, et ne changer ensuite que ce qui est peint
    TileBuffer image = std::exchange(object_.pixels, {});
    object_.pixels.setColor(image.color());
    const bool still = object_.x == with_.x && object_.y == with_.y;
    if (still) shareTiles(with_.pixels, image);
    if (without_ && object_.smart->filterMask) mask_ = *object_.smart->filterMask;
    shown_ = with_.pixels;
    if (without_) mix(mask_);
    if (still) shareTiles(shown_, image);
}

void FilterMaskRender::mix(const LayerMask& mask)
{
    shown_ = with_.pixels;
    mixFilterMask(shown_, *without_, with_, mask, tileParts(area_, with_.x, with_.y), true);
}

Layer FilterMaskRender::render(Layer l, LayerMask mask)
{
    TileBuffer out = with_.pixels;
    if (mask.enabled && without_) {
        if (mask.x != mask_.x || mask.y != mask_.y || mask.pixels.fillValue() != mask_.pixels.fillValue()) mix(mask);
        else { // les tuiles du masque qui ne sont plus celles du dernier rendu
            std::vector<Rect> parts;
            const auto add = [&](uint64_t key) {
                const Rect r = Rect{mask.x + tileKeyX(key) * kTile, mask.y + tileKeyY(key) * kTile, kTile, kTile}.intersected(area_);
                if (!r.empty()) parts.push_back(r);
            };
            const auto &now = mask.pixels.tiles(), &was = mask_.pixels.tiles();
            for (const auto& [key, t] : now)
                if (const auto it = was.find(key); it == was.end() || it->second != t) add(key);
            for (const auto& [key, t] : was)
                if (!now.contains(key)) add(key);
            const TileBuffer before = shown_;
            mixFilterMask(shown_, *without_, with_, mask, parts, false);
            shareTiles(shown_, before); // une tuile du masque en couvre jusqu'à quatre de l'image
        }
        mask_ = mask;
        out = shown_;
    }
    SmartObject sm = folded(l);
    sm.filterCanvas = object_.smart->filterCanvas;
    sm.originX = with_.x;
    sm.originY = with_.y;
    if (sm.filters.empty()) sm.filterMask.reset();
    else sm.filterMask = std::move(mask);
    l.pixels = std::move(out);
    l.x = with_.x;
    l.y = with_.y;
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
    return l;
}

Rect FilterMaskRender::show(Layer& l, const LayerMask& mask, const Rect& area) const
{
    if (!without_ || !mask.enabled || l.x != with_.x || l.y != with_.y) return {};
    const Rect part = area.intersected(area_);
    if (!part.empty()) mixFilterMask(l.pixels, *without_, with_, mask, tileParts(part, with_.x, with_.y), false);
    return part;
}

LayerMask placedFilterMask(const Layer& l)
{
    LayerMask m = *l.smart->filterMask;
    m.x += l.x - l.smart->originX;
    m.y += l.y - l.smart->originY;
    return m;
}

void mapFilterMask(Layer& l, const std::function<void(LayerMask&)>& map)
{
    if (!l.smart || !l.smart->filterMask) return;
    LayerMask m = placedFilterMask(l);
    map(m);
    auto sm = std::make_shared<SmartObject>(*l.smart);
    m.x -= l.x - sm->originX;
    m.y -= l.y - sm->originY;
    sm->filterMask = std::move(m);
    l.smart = std::move(sm);
}

bool changeSmartFilters(Layer& l, const Rect& canvas, const std::function<void(SmartObject&)>& edit)
{
    if (!l.smart) return false;
    SmartObject sm = folded(l);
    edit(sm);
    if (!canvas.empty()) sm.filterCanvas = canvas;
    if (sm.filters.empty()) sm.filterMask.reset(); // sans filtre, plus de masque filtrant (Photoshop)
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
    return true;
}

bool editSmartFilters(Layer& l, const Rect& canvas, const std::function<void(SmartObject&)>& edit)
{
    if (!changeSmartFilters(l, canvas, edit)) return false;
    renderSmartObject(l);
    return true;
}

const SmartFilter* keptFilter(const SmartObject& sm)
{
    if (!sm.filtersEnabled) return nullptr;
    const auto f = std::ranges::find_if(sm.filters, [](const SmartFilter& o) { return o.visible && o.command == "psd.unsupportedFilter"; });
    return f == sm.filters.end() ? nullptr : &*f;
}

// Les pixels de l'objet, déjà déplacés, prennent la place de ceux que son contenu ne sait plus donner
static void keepPixels(Layer& l, const Plane& moved)
{
    static_cast<Plane&>(l) = moved;
    auto sm = std::make_shared<SmartObject>(*l.smart);
    sm->originX = l.x;
    sm->originY = l.y;
    l.smart = std::move(sm);
}

bool transformSmartObject(Layer& l, const Homography& h, std::optional<Rect> clip, std::optional<Resample> preference)
{
    if (!l.smart) return false;
    SmartObject sm = folded(l);
    appendStep(sm.steps, h);
    // Un simple déplacement par la transformation, comme par l'outil Déplacement ; les épingles et les plans suivent aussi une
    // échelle ou une rotation
    if (const auto by = wholeShift(snapped(h))) {
        for (SmartFilter& f : sm.filters)
            if (followsMoves(f)) moveFilter(f.values, by->first, by->second);
    } else {
        for (SmartFilter& f : sm.filters) placeWarpFilter(f, h);
    }
    if (preference) sm.drawn = drawnWith(*preference);
    const bool kept = keptFilter(sm);
    const Resample method = placementMethod(sm.sampling(), l.pixels.color().get());
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
    if (!kept) {
        renderSmart(l, false, clip);
    } else if (const auto by = wholeShift(snapped(h))) {
        Plane moved = l;
        moved.x += by->first;
        moved.y += by->second;
        keepPixels(l, moved);
    } else {
        keepPixels(l, projectPixels(l, snapped(h), method));
    }
    return true;
}

bool transformSmartLayer(Layer& l, const Homography& h, std::optional<Resample> preference)
{
    if (!l.smart) return false;
    const DocumentColor* host = l.pixels.color().get();
    const SmartObject was = folded(l);
    SmartObject now = was;
    appendStep(now.steps, h);
    if (preference) now.drawn = drawnWith(*preference);
    const Resample method = placementMethod(now.sampling(), host);
    // Un objet qui garde ses pixels les déplace selon h, et ses masques avec eux
    const Homography masks = snapped(keptFilter(was) ? h : boxMove(was, now, host).value_or(h));
    moveSmartMasks(l, masks, method);
    return transformSmartObject(l, h, {}, preference);
}

bool warpSmartObject(Layer& l, const Warp& w, Resample masks)
{
    if (!l.smart) return false;
    mapFilterMask(l, [&](LayerMask& m) { warpLayerMask(m, w, masks); }); // comme les masques liés du calque (PhotoCraft)
    SmartObject sm = folded(l);
    sm.steps.emplace_back(w);
    const bool kept = keptFilter(sm);
    const Resample method = withoutVariants(sm.sampling());
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
    if (kept) keepPixels(l, warpedLayerMesh(l, w, method));
    else renderSmartObject(l);
    return true;
}

namespace {
// Rang de la dernière déformation, et le placement fait depuis
std::optional<std::pair<size_t, Homography>> lastWarp(const SmartObject& sm)
{
    Homography after;
    for (size_t k = sm.steps.size(); k-- > 0;) {
        const auto* h = std::get_if<Homography>(&sm.steps[k]);
        if (!h) return std::pair{k, after};
        after = after * *h;
    }
    return std::nullopt;
}

P2 through(const Homography& h, P2 p)
{
    const auto [x, y] = h.apply(p[0], p[1]);
    return {x, y};
}

std::array<P2, 4> cornersOf(const Box& b) { return {{{b[0], b[1]}, {b[2], b[1]}, {b[2], b[3]}, {b[0], b[3]}}}; }
Box hullOf(const Homography& h, const Box& b)
{
    Box out{std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const P2& corner : cornersOf(b)) {
        const P2 p = through(h, corner);
        out = {std::min(out[0], p[0]), std::min(out[1], p[1]), std::max(out[2], p[0]), std::max(out[3], p[1])};
    }
    return out;
}
bool nearSide(double a, double b) { return std::abs(a - b) < 1e-6 * (1 + std::abs(b)); }
// L'arrondi d'un côté de boîte à v ; plafonné, pour qu'une fraction de pixel en reste une loin de l'origine
double boxNoise(double v) { return std::min(1e-6 * (1 + std::abs(v)), 1e-3); }

// La boîte droite du document dont l'image par inv a stored pour cadre, si les côtés haut, droit, bas et gauche de stored
// passent par ces coins de l'image. Dans le document, chacun de ces coins est sur un côté de stored placé par place :
// quatre droites pour quatre côtés
std::optional<Box> boxThrough(const std::array<int, 4>& corners, const Box& stored, const Homography& place, const Homography& inv)
{
    std::array<P2, 4> sides = cornersOf(stored);
    for (P2& p : sides) p = through(place, p);
    std::array<std::array<double, 5>, 4> rows{};
    for (size_t k = 0; k < 4; ++k) {
        const P2 p = sides[k], q = sides[(k + 1) % 4];
        const double length = std::hypot(q[0] - p[0], q[1] - p[1]), nx = (q[1] - p[1]) / length, ny = (p[0] - q[0]) / length;
        const int corner = corners[k]; // le coin 0 est (x0, y0), puis dans le sens horaire
        rows[k][corner == 1 || corner == 2 ? 2 : 0] = nx;
        rows[k][corner >= 2 ? 3 : 1] = ny;
        rows[k][4] = nx * p[0] + ny * p[1];
    }
    for (size_t c = 0; c < 4; ++c) {
        size_t pivot = c;
        for (size_t r = c + 1; r < 4; ++r)
            if (std::abs(rows[r][c]) > std::abs(rows[pivot][c])) pivot = r;
        std::swap(rows[c], rows[pivot]);
        if (!(std::abs(rows[c][c]) >= 1e-6)) return std::nullopt; // à 45° juste, plusieurs boîtes ont le même cadre
        for (size_t r = 0; r < 4; ++r) {
            if (r == c) continue;
            const double k = rows[r][c] / rows[c][c];
            for (size_t i = 0; i < 5; ++i) rows[r][i] -= k * rows[c][i];
        }
    }
    Box b;
    for (size_t i = 0; i < 4; ++i) {
        b[i] = rows[i][4] / rows[i][i];
        if (std::abs(b[i] - std::round(b[i])) <= boxNoise(b[i])) b[i] = std::round(b[i]);
    }
    if (!(b[2] > b[0] && b[3] > b[1])) return std::nullopt;
    const Box back = hullOf(inv, b);
    double most = 0;
    for (const double v : stored) most = std::max(most, std::abs(v));
    for (size_t i = 0; i < 4; ++i)
        if (!(std::abs(back[i] - stored[i]) <= boxNoise(most))) return std::nullopt;
    return b;
}

// La boîte du document sur laquelle une déformation a été faite, quand le fichier n'en garde que le cadre stored dans l'objet
// (PhotoCraft warped_box). Les coins sont ceux de la boîte placée ; en perspective, une plus petite peut en avoir d'autres
std::optional<Box> warpedBox(const Box& stored, const Homography& place)
{
    const auto inv = place.inverted();
    if (!inv) return std::nullopt;
    std::array<P2, 4> image = cornersOf(hullOf(place, stored));
    for (P2& p : image) p = through(*inv, p);
    std::array<int, 4> corners{};
    for (size_t k = 0; k < 4; ++k) { // haut, droite, bas, gauche
        const size_t axis = k % 2 == 0 ? 1 : 0;
        const double sign = k == 1 || k == 2 ? -1 : 1;
        for (int i = 1; i < 4; ++i)
            if (sign * image[static_cast<size_t>(i)][axis] < sign * image[static_cast<size_t>(corners[k])][axis]) corners[k] = i;
    }
    if (const auto b = boxThrough(corners, stored, place, *inv)) return b;
    if (place.m[6] == 0 && place.m[7] == 0) return std::nullopt;
    for (int n = 0; n < 256; ++n)
        if (const auto b = boxThrough({n >> 6, (n >> 4) & 3, (n >> 2) & 3, n & 3}, stored, place, *inv)) return b;
    return std::nullopt;
}

// Un réajustement, pas la grille de quelqu'un : plus fine que le menu n'en propose, ou les 4 × 4 carreaux réguliers dont part
// l'enregistrement en PSD, sur tout le contenu ou sur le cadre d'une boîte de pixels entiers (made)
bool fittedGrid(const Warp& w, const Box& contents, const std::optional<Box>& made)
{
    if (w.style != WarpStyle::Custom || !w.mesh || !w.mesh->valid() || !w.corners.empty()) return false; // un fichier ne garde pas les points d'angle
    const auto& [us, vs, points] = *w.mesh;
    if (us.size() > 6 || vs.size() > 6) return true;
    const std::vector<double> quarters{0, 0.25, 0.5, 0.75, 1};
    return std::ranges::equal(us, quarters, nearSide) && std::ranges::equal(vs, quarters, nearSide) &&
           (std::ranges::equal(w.bounds, contents, nearSide) || (made && std::ranges::all_of(*made, [](double v) { return v == std::round(v); })));
}

// La grille régulière la plus grossière, jusqu'à 5 × 5 carreaux, qui sur la boîte b du document pose le contenu (c, avant
// la déformation w) placé par place là où w le pose, à un pixel près. Seul le contenu compte : au-delà, w ne dit rien de
// la grille dont elle vient (PhotoCraft even_grid). Rien s'il n'y en a pas
std::optional<Warp> evenGrid(const Warp& w, const Homography& place, const Box& c, const Box& b)
{
    constexpr int kSamples = 32;
    constexpr double kTolerance = 1;
    const double bw = b[2] - b[0], bh = b[3] - b[1];
    if (!(bw > 0 && bh > 0)) return std::nullopt;
    std::vector<std::pair<P2, P2>> samples;
    const auto sample = [&](std::vector<std::pair<P2, P2>>& into, double x, double y) {
        const P2 p = through(place, {x, y}), at{(p[0] - b[0]) / bw, (p[1] - b[1]) / bh};
        // Les coins transparents du contenu sortent d'une boîte prise sur ses pixels : aucune grille ne les atteint
        if (!(at[0] >= 0 && at[0] <= 1 && at[1] >= 0 && at[1] <= 1)) return;
        const auto [tx, ty] = w.map(x, y);
        into.emplace_back(at, through(place, {tx, ty}));
    };
    for (int j = 0; j <= kSamples; ++j)
        for (int i = 0; i <= kSamples; ++i) sample(samples, c[0] + (c[2] - c[0]) * i / kSamples, c[1] + (c[3] - c[1]) * j / kSamples);
    // Un carreau étroit peut tomber entre ces points : la grille se vérifie aussi dans chacun
    std::vector<std::pair<P2, P2>> checked = samples;
    const auto quarters = [](const std::vector<double>& k) {
        std::vector<double> out;
        for (size_t i = 0; i + 1 < k.size(); ++i)
            for (const double q : {0.25, 0.5, 0.75}) out.push_back(k[i] + q * (k[i + 1] - k[i]));
        return out;
    };
    const Box& s = w.bounds;
    for (const double v : quarters(w.mesh->vs))
        for (const double u : quarters(w.mesh->us)) {
            const double x = s[0] + u * (s[2] - s[0]), y = s[1] + v * (s[3] - s[1]);
            if (x >= c[0] && x <= c[2] && y >= c[1] && y <= c[3]) sample(checked, x, y);
        }
    std::vector<std::pair<size_t, size_t>> grids;
    for (size_t rows = 1; rows <= 5; ++rows)
        for (size_t cols = 1; cols <= 5; ++cols) grids.emplace_back(cols, rows);
    std::ranges::stable_sort(grids, {}, [](const auto& g) { return std::pair{g.first * g.second, std::max(g.first, g.second) - std::min(g.first, g.second)}; });
    for (const auto& [cols, rows] : grids) {
        auto mesh = BezierMesh::identity(b, cols, rows).fittedTo(samples);
        if (!mesh || !std::ranges::all_of(checked, [&](const auto& one) {
                const P2 got = mesh->eval(one.first[0], one.first[1]);
                return std::hypot(got[0] - one.second[0], got[1] - one.second[1]) <= kTolerance;
            }))
            continue;
        Warp out;
        out.bounds = b;
        out.mesh = std::move(mesh);
        return out;
    }
    return std::nullopt;
}
} // namespace

// Les pixels gardés de l'objet sans sa dernière déformation w : dans la boîte de w, ou, avec placed, là où le placement la pose.
// Le contenu ne sait plus donner l'effet d'un filtre non pris en charge : on relit celui des pixels déformés
static Layer unwarpedPixels(const Layer& l, const Warp& w, const Homography& t, bool placed)
{
    const auto back = t.inverted();
    if (!back) return l;
    const Box& b = w.bounds;
    Box to = b;
    if (placed) {
        to = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
        for (const P2 corner : {P2{b[0], b[1]}, P2{b[2], b[1]}, P2{b[2], b[3]}, P2{b[0], b[3]}}) {
            const P2 p = through(t, corner);
            to = {std::min(to[0], p[0]), std::min(to[1], p[1]), std::max(to[2], p[0]), std::max(to[3], p[1])};
        }
    }
    constexpr double kLimit = 1 << 15;
    for (double& v : to) v = std::isfinite(v) ? std::clamp(v, -kLimit, kLimit) : 0;
    const int x0 = static_cast<int>(std::floor(to[0] + 1e-6)), y0 = static_cast<int>(std::floor(to[1] + 1e-6));
    const Rect dst{x0, y0, static_cast<int>(std::ceil(to[2] - 1e-6)) - x0, static_cast<int>(std::ceil(to[3] - 1e-6)) - y0};
    if (dst.empty()) return l;
    Layer flat = warpedLayer(l, dst, [&](double x, double y) {
        const P2 q = placed ? through(*back, P2{x, y}) : P2{x, y};
        const auto [u, v] = w.map(q[0], q[1]);
        const P2 p = through(t, P2{u, v});
        return std::pair{p[0], p[1]};
    }, l.smart->sampling() == Resample::Nearest ? Resample::Nearest : Resample::Bicubic);
    Layer out = l;
    keepPixels(out, flat);
    return out;
}

std::optional<StoredWarp> storedWarp(const Layer& l)
{
    if (!l.smart || !l.smart->contents) return std::nullopt;
    SmartObject sm = folded(l);
    const auto last = lastWarp(sm);
    if (!last || !last->second.inverted()) return std::nullopt;
    const Warp w = std::get<Warp>(sm.steps[last->first]);
    const Homography& t = last->second;
    const auto& m = t.m;
    const Box& b = w.bounds;
    StoredWarp out;
    out.box = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(), std::numeric_limits<double>::lowest()};
    for (const P2 corner : {P2{b[0], b[1]}, P2{b[2], b[1]}, P2{b[2], b[3]}, P2{b[0], b[3]}}) {
        const P2 p = through(t, corner);
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return std::nullopt;
        out.box = {std::min(out.box[0], p[0]), std::min(out.box[1], p[1]), std::max(out.box[2], p[0]), std::max(out.box[3], p[1])};
    }
    const double sx = m[0] / m[8], sy = m[4] / m[8];
    out.overSource = m[1] != 0 || m[3] != 0 || m[6] != 0 || m[7] != 0 || !(sx > 0 && sy > 0);
    const bool even = std::abs(sx - sy) <= 1e-9 * std::max(sx, sy);
    // Les styles de la famille de l'arc dépendent des proportions de leur boîte : une échelle inégale en fait une grille
    const bool arcs = w.style == WarpStyle::Arc || w.style == WarpStyle::Arch || w.style == WarpStyle::Bulge || w.style == WarpStyle::ArcLower ||
                      w.style == WarpStyle::ArcUpper || w.style == WarpStyle::ShellLower || w.style == WarpStyle::ShellUpper;
    const bool preset = w.style != WarpStyle::None && w.style != WarpStyle::Custom && w.style != WarpStyle::Cylinder;
    std::optional<Warp> kept;
    if (!out.overSource && w.style == WarpStyle::Cylinder && w.values.size() == 7) {
        const auto& v = w.values;
        const double tx = m[2] / m[8], ty = m[5] / m[8], k = sy / sx;
        kept = Warp::cylinder({sx * v[0] + tx, sy * v[1] + ty, sx * v[2] + tx, sy * v[3] + ty, v[4] * k, v[5] * k, v[6]}, out.box);
    } else if (!out.overSource && preset && (even || !arcs)) {
        kept = w;
        kept->bounds = out.box;
    }
    if (kept) {
        out.warp = *kept;
    } else {
        out.warp.mesh = w.toMesh();
        for (P2& p : out.warp.mesh->points) {
            p = through(t, p);
            if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return std::nullopt;
        }
        out.warp.bounds = out.overSource ? b : out.box;
        out.warp.keepCorners(w.corners);
    }
    const std::vector<double> one{0, 1};
    const bool grid = w.style == WarpStyle::Custom && w.mesh;
    out.plain = BezierMesh::fit([&b](double s, double v) { return P2{b[0] + s * (b[2] - b[0]), b[1] + v * (b[3] - b[1])}; },
                                grid ? w.mesh->us : one, grid ? w.mesh->vs : one);
    for (P2& p : out.plain.points) p = through(t, p);
    const bool effect = keptFilter(sm); // seuls les pixels gardés le portent
    const auto flatten = [&](SmartObject object, size_t steps, const Homography* placed) {
        Layer flat = effect ? unwarpedPixels(l, w, t, placed != nullptr) : l;
        object.steps.resize(steps);
        if (placed) appendStep(object.steps, *placed);
        if (effect) object.originX = flat.x, object.originY = flat.y;
        flat.smart = std::make_shared<const SmartObject>(std::move(object));
        if (!effect) renderSmartObject(flat);
        return flat;
    };
    if (out.overSource) {
        // La grille fine d'un fichier : celle dont elle vient, sur la boîte où elle a été faite, ou à défaut celle des pixels
        Homography before;
        bool alone = true;
        for (size_t k = 0; k < last->first; ++k) {
            const auto* h = std::get_if<Homography>(&sm.steps[k]);
            alone = alone && h && h->m[1] == 0 && h->m[3] == 0 && h->m[6] == 0 && h->m[7] == 0;
            if (alone) before = *h * before;
        }
        const P2 c0 = through(before, {0, 0}), c1 = through(before, {double(sm.contents->width()), double(sm.contents->height())});
        const Box c{std::min(c0[0], c1[0]), std::min(c0[1], c1[1]), std::max(c0[0], c1[0]), std::max(c0[1], c1[1])};
        // Le cadre du contenu entier ne dit rien : c'est celui qu'Imagine et Photoshop écrivent, quelle que soit la boîte
        const auto made = alone && !std::ranges::equal(b, c, nearSide) ? warpedBox(b, t) : std::nullopt;
        if (alone && fittedGrid(w, c, made)) {
            Layer flat = flatten(sm, last->first, &t);
            const Rect r = contentBounds(flat);
            const Box box = made.value_or(Box{double(r.x), double(r.y), double(r.x + r.w), double(r.y + r.h)});
            if (auto grid = r.empty() ? std::nullopt : evenGrid(w, t, c, box)) {
                out.warp = std::move(*grid);
                out.box = box;
                out.overSource = false;
                out.flat = std::move(flat);
                out.plain = BezierMesh::fit([&box](double s, double v) { return P2{box[0] + s * (box[2] - box[0]), box[1] + v * (box[3] - box[1])}; },
                                            out.warp.mesh->us, out.warp.mesh->vs);
                return out;
            }
        }
    }
    out.flat = flatten(std::move(sm), last->first, out.overSource ? nullptr : &t);
    return out;
}

bool replaceStoredWarp(Layer& l, const Warp& w, bool overSource)
{
    if (!l.smart) return false;
    SmartObject sm = folded(l);
    const auto last = lastWarp(sm);
    if (!last) return false;
    const Homography& t = last->second;
    // Avec un filtre non pris en charge, les pixels gardés quittent l'ancienne déformation et prennent la nouvelle (PhotoCraft
    // garde aussi leur effet, mais déforme une seconde fois des pixels déjà déformés)
    std::optional<Layer> kept;
    if (keptFilter(sm)) {
        kept = unwarpedPixels(l, std::get<Warp>(sm.steps[last->first]), t, !overSource);
        if (overSource || !w.isIdentity()) keepPixels(*kept, warpedLayerMesh(*kept, w, withoutVariants(sm.sampling())));
    }
    sm.steps.resize(last->first);
    if (overSource) {
        const auto inverse = t.inverted();
        if (!inverse) return false;
        Warp back;
        back.bounds = w.bounds;
        back.mesh = w.toMesh();
        for (P2& p : back.mesh->points) p = through(*inverse, p);
        back.keepCorners(w.corners);
        if (!back.isIdentity()) sm.steps.emplace_back(std::move(back));
        appendStep(sm.steps, t);
    } else {
        appendStep(sm.steps, t);
        if (!w.isIdentity()) sm.steps.emplace_back(w);
    }
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
    if (kept) keepPixels(l, *kept);
    else renderSmartObject(l);
    return true;
}

bool smartTransformIsIdentity(const Layer& l)
{
    if (!l.smart) return true;
    const SmartObject sm = folded(l);
    for (const auto& step : sm.steps)
        if (const auto* h = std::get_if<Homography>(&step); !h || !wholeShift(*h)) return false;
    return true;
}

std::optional<Homography> smartPose(const Layer& l)
{
    if (!l.smart) return std::nullopt;
    Homography total;
    for (const auto& step : folded(l).steps) {
        const auto* h = std::get_if<Homography>(&step);
        if (!h) return std::nullopt;
        total = *h * total;
    }
    return total;
}

std::optional<std::array<int, 2>> smartShift(const Layer& from, const Layer& to)
{
    if (!from.smart || !to.smart) return std::nullopt;
    auto a = folded(from).steps, b = folded(to).steps;
    // La dernière homographie de chacun, puis les étapes d'avant, qui doivent être les mêmes
    const auto last = [](std::vector<std::variant<Homography, Warp>>& steps) {
        Homography h;
        if (!steps.empty())
            if (const auto* one = std::get_if<Homography>(&steps.back())) {
                h = *one;
                steps.pop_back();
            }
        return h;
    };
    const Homography p = last(a), q = last(b);
    const bool same = std::ranges::equal(a, b, [](const auto& s, const auto& t) {
        if (s.index() != t.index()) return false;
        const auto* h = std::get_if<Homography>(&s);
        return h ? h->m == std::get<Homography>(t).m : std::get<Warp>(s) == std::get<Warp>(t);
    });
    const auto back = same ? p.inverted() : std::nullopt;
    const auto by = back ? wholeShift(snapped(q * *back)) : std::nullopt;
    return by ? std::optional(std::array{by->first, by->second}) : std::nullopt;
}

bool resetSmartTransform(Layer& l)
{
    if (!l.smart || !l.smart->contents) return false;
    SmartObject sm = folded(l);
    const double cw = sm.contents->width(), ch = sm.contents->height();
    // Le centre des quatre coins du contenu, là où le placement les met (après une déformation : le centre de l'objet)
    double cx = 0, cy = 0;
    bool warped = false;
    for (const auto& step : sm.steps) warped = warped || std::holds_alternative<Warp>(step);
    if (warped) {
        const Rect b = contentBounds(l);
        cx = b.x + b.w / 2.0;
        cy = b.y + b.h / 2.0;
    } else {
        Homography total;
        for (const auto& step : sm.steps) total = std::get<Homography>(step) * total;
        for (const auto [u, v] : {std::pair{0.0, 0.0}, {cw, 0.0}, {cw, ch}, {0.0, ch}}) {
            const auto [px, py] = total.apply(u, v);
            cx += px / 4;
            cy += py / 4;
        }
    }
    const auto was = warped ? std::nullopt : smartPose(l);
    const SmartObject before = sm;
    const Homography straight = homographyOf(Affine::translation(std::round(cx - cw / 2), std::round(cy - ch / 2)));
    if (const auto back = was ? was->inverted() : std::nullopt) // les épingles et les plans restent sur l'image
        if (const Homography change = snapped(straight * *back); change.m != Homography().m)
            for (SmartFilter& f : sm.filters) placeWarpFilter(f, change);
    sm.steps.clear();
    sm.steps.emplace_back(straight);
    // Les masques liés et le masque filtrant reviennent avec le placement ; ce que faisait une déformation ne leur est pas repris
    Homography placed;
    for (const auto& step : before.steps)
        if (const auto* h = std::get_if<Homography>(&step)) placed = *h * placed;
    if (const auto back = placed.inverted()) {
        const DocumentColor* host = l.pixels.color().get();
        moveSmartMasks(l, boxMove(before, sm, host).value_or(snapped(straight * *back)), placementMethod(sm.sampling(), host));
        sm.filterMask = folded(l).filterMask;
    }
    l.smart = std::make_shared<const SmartObject>(std::move(sm));
    // Le rendu repart du contenu : l'origine n'a plus de sens, elle suit le nouveau rendu
    l.x = l.smart->originX;
    l.y = l.smart->originY;
    renderSmartObject(l);
    return true;
}

// Une composition (ou le dernier état du document) retient le calque avec une opacité plus haute que opacity
static bool compSavesHigherOpacity(const LayerComps& comps, uint64_t uid, uint8_t opacity)
{
    const auto higher = [&](const LayerComp& c) {
        return std::ranges::any_of(c.states, [&](const CompLayerState& st) { return st.layer == uid && st.appearance && st.appearance->opacity > opacity; });
    };
    return std::ranges::any_of(comps.list, higher) || (comps.lastState && higher(*comps.lastState));
}

namespace {

bool shown(const Document& doc, int i)
{
    for (int k = i; k >= 0; k = doc.parentOf(k))
        if (!doc.layer(k).visible) return false;
    return true;
}

// Le cadre où se règlent, dans ce canevas, chaque dégradé et chaque motif visibles : le même cadre, le même dessin
std::vector<Rect> paintFrames(const Document& doc, Rect canvas)
{
    std::vector<Rect> out;
    const auto laid = [](const FillContent& f) { return f.kind != FillContent::Kind::Solid; };
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        if (l.group || !shown(doc, i)) continue;
        if (l.fill && laid(*l.fill)) out.push_back(fillFrame(l, canvas));
        if (l.shape && l.stroke && l.stroke->paint && laid(*l.stroke->paint)) {
            Layer s;
            s.fill = l.stroke->paint;
            s.vmask = l.vmask;
            out.push_back(fillFrame(s, canvas));
        }
    }
    return out;
}

// Ce que montre un calque de remplissage : son tracé et son contour, même hors du canevas (PhotoCraft #22093)
Rect paintedBounds(const Layer& l, Rect canvas)
{
    if (!l.vmask || !l.vmask->enabled || l.vmask->inverted || l.vmask->density < 1.f) return canvas;
    auto box = l.vmask->path.controlBounds();
    if (!box) return canvas;
    if (l.shape && l.stroke)
        if (const auto s = strokeBounds(l.vmask->path, *l.stroke, false, false))
            box = {std::min((*box)[0], (*s)[0]), std::min((*box)[1], (*s)[1]), std::max((*box)[2], (*s)[2]), std::max((*box)[3], (*s)[3])};
    const double soft = 3.0 * l.vmask->feather + 1;
    static constexpr double kLimit = 1 << 24;
    const auto at = [](double v) { return static_cast<int>(std::clamp(v, -kLimit, kLimit)); };
    const int x0 = at(std::floor((*box)[0] - soft)), y0 = at(std::floor((*box)[1] - soft));
    return {x0, y0, at(std::ceil((*box)[2] + soft)) - x0, at(std::ceil((*box)[3] + soft)) - y0};
}

} // namespace

bool convertToSmartObject(Document& doc, const std::string& backgroundName, bool foldPresentation, bool keepEmpty)
{
    if (doc.layerCount() == 0) return false;
    std::vector<int> blocks = doc.selectedBlocks();
    if (blocks.empty()) blocks = {doc.active()};
    const int top = blocks.back();
    const Layer original = doc.layer(top);
    const bool single = blocks.size() == 1;
    // Un calque seul garde son opacité et son mode dans le contenu, l'objet reste à 100 % (PhotoCraft #18463) ; pas si une
    // composition retient une opacité plus haute, qu'elle ne pourrait plus rendre, ni en Fondu, dont le grain compterait deux fois
    const bool fold = foldPresentation && single && original.blend != BlendMode::Dissolve && !compSavesHigherOpacity(doc.comps, original.uid, original.opacity);
    // Le contenu : les blocs, ramenés au niveau supérieur
    std::vector<Layer> inner;
    std::vector<bool> removed(static_cast<size_t>(doc.layerCount()), false);
    for (int b : blocks) {
        const int s = doc.subtreeStart(b), base = doc.depth(b);
        for (int k = s; k <= b; ++k) {
            Layer c = doc.layer(k);
            c.depth -= base;
            c.selected = false;
            if (c.background && !inner.empty()) c.background = false;
            if (k == b) c.fromArtboard = !c.artboard && c.group && doc.inArtboard(b);
            inner.push_back(std::move(c));
            removed[static_cast<size_t>(k)] = true;
        }
    }
    const bool fromBackground = single && original.background;
    // Plusieurs calques écrêtés sur une même base, qui reste dehors : l'objet prend leur place sur elle (PhotoCraft #30215)
    const auto sharesBase = [&] {
        const int depth = doc.depth(top), parent = doc.parentOf(top);
        for (int b : blocks)
            if (doc.depth(b) != depth || doc.parentOf(b) != parent) return false;
        for (int k = top; k >= blocks.front(); --k) {
            if (doc.depth(k) != depth) continue;
            if (!doc.layer(k).clipped) return false;
        }
        return true;
    };
    const bool clipped = foldPresentation && !single && sharesBase();
    if (clipped)
        for (Layer& c : inner)
            if (c.depth == 0) c.clipped = false;
    if (single) {
        Layer& c = inner.back();
        c.visible = true;
        c.clipped = false;
        c.locks = 0;
        c.color = 0;
        c.link = 0;
        c.shared = {};
        if (!fold) {
            c.opacity = 255;
            if (!(c.group && c.blend == BlendMode::PassThrough)) c.blend = BlendMode::Normal;
        }
        if (c.background) {
            c.background = false;
            c.name = backgroundName;
        }
    }
    Document sub(doc.width(), doc.height());
    sub.color = doc.color; // le contenu garde le mode, la profondeur et le profil (PhotoCraft)
    sub.light = doc.light;
    sub.resolution = doc.resolution;
    const int count = static_cast<int>(inner.size());
    freezeBelowLinks(inner); // le dessous n'est plus le même
    freezeDepthLinks(inner);
    settlePropertyLinks(inner);
    sub.restore(std::move(inner), count - 1);
    // Tout ce que les calques montrent, même hors de la zone de travail, et la portée de leurs styles
    Rect region = doc.bounds(), painted = region;
    bool filters = false;
    for (int i = 0; i < sub.layerCount(); ++i) {
        const Layer& l = sub.layer(i);
        if (l.group) continue;
        const bool visible = shown(sub, i);
        filters = filters || (l.filterLayer && visible);
        if (l.fill && visible) painted = painted.united(paintedBounds(l, doc.bounds()));
        const Rect b = (l.adjustment || l.filterLayer || l.fill) ? doc.bounds() : contentBounds(l);
        if (!b.empty()) region = region.united(b);
    }
    // Une forme trop loin ou trop grande s'arrête au canevas, comme avant
    constexpr int64_t kMaxPixels = int64_t{64} << 20;
    if (const Rect all = region.united(painted); static_cast<int64_t>(all.w) * all.h <= kMaxPixels) region = all;
    const int margin = sub.styleMargin();
    region = {region.x - margin, region.y - margin, region.w + 2 * margin, region.h + 2 * margin};
    // Un dégradé ou un motif réglé sur le canevas s'étirerait ou glisserait dans un contenu plus grand, et un calque de
    // filtre changerait de grille et de bords : ils gardent le canevas (PhotoCraft 7b0cb97390, #22116)
    const std::vector<Rect> frames = paintFrames(sub, doc.bounds());
    if (filters || paintFrames(sub, region) != frames) region = doc.bounds();
    shiftDocument(sub, -region.x, -region.y);
    sub.setSize(region.w, region.h);
    Layer image = compositeLayer(sub);
    Rect b = contentBounds(image);
    if (b.empty() && std::ranges::any_of(sub.layers(), [](const Layer& l) { return l.opacity == 0; })) {
        // Un calque à 0 % ne rend rien mais a un contenu : ses bornes comme s'il était opaque
        Document probe = sub;
        for (int k = 0; k < probe.layerCount(); ++k) probe.layer(k).opacity = 255;
        b = contentBounds(compositeLayer(probe));
    }
    // Un réglage, seul ou dans un groupe, ne montre rien par lui-même : la commande le prend, à la taille du canevas (#30215)
    if (b.empty() && foldPresentation && std::ranges::any_of(sub.layers(), [](const Layer& l) { return bool(l.adjustment); }))
        b = doc.bounds().translated(-region.x, -region.y);
    if (b.empty() && keepEmpty) b = doc.bounds().translated(-region.x, -region.y);
    if (b.empty()) return false;
    // De même, pas de recadrage sur ce qui se voit
    const Rect whole = sub.bounds();
    if (filters || paintFrames(sub, b) != paintFrames(sub, whole)) b = whole;
    shiftDocument(sub, -b.x, -b.y);
    sub.setSize(b.w, b.h);
    const int x = region.x + b.x, y = region.y + b.y;

    Layer out;
    out.name = fromBackground ? backgroundName : original.name;
    out.depth = original.depth;
    if (single) {
        out.visible = original.visible;
        out.opacity = fold ? 255 : original.opacity;
        out.blend = original.blend == BlendMode::PassThrough ? BlendMode::Normal : original.blend;
        out.clipped = original.clipped;
        out.color = original.color;
        out.link = original.link;
        out.shared = original.shared;
        if (!fromBackground) out.locks = original.locks;
    }
    out.clipped = out.clipped || clipped;
    SmartObject sm;
    sm.contents = std::make_shared<const Document>(std::move(sub));
    sm.fileName = out.name + ".imagine";
    sm.steps.emplace_back(homographyOf(Affine::translation(x, y)));
    out.smart = std::make_shared<const SmartObject>(std::move(sm));
    // Les pixels : l'image déjà calculée, recadrée
    {
        if (image.pixels.color()) {
            out.pixels = copyPixels(image, b, {}).plane.pixels;
        } else {
            std::vector<uint8_t> px(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * 4);
            image.pixels.readRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
            out.pixels.writeRect({0, 0, b.w, b.h}, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
        }
        out.x = x;
        out.y = y;
        SmartObject s = *out.smart;
        s.originX = x;
        s.originY = y;
        out.smart = std::make_shared<const SmartObject>(std::move(s));
    }
    std::vector<Layer> layers;
    int active = 0;
    for (int k = 0; k < doc.layerCount(); ++k) {
        if (!removed[static_cast<size_t>(k)]) layers.push_back(doc.layer(k));
        if (k == top) {
            active = static_cast<int>(layers.size());
            layers.push_back(out);
        }
    }
    for (Layer& l : layers) l.selected = false;
    // Les compositions suivent l'objet ; l'opacité retenue est rapportée à celle passée dans le contenu
    if (single) {
        const auto retarget = [&](LayerComp& c) {
            for (CompLayerState& st : c.states) {
                if (st.layer != original.uid) continue;
                st.layer = out.uid;
                if (!st.appearance) continue;
                if (fold)
                    st.appearance->opacity = original.opacity ? static_cast<uint8_t>(std::min(255, (st.appearance->opacity * 255 + original.opacity / 2) / original.opacity)) : 255;
                st.appearance->fillOpacity = out.fillOpacity;
                st.appearance->style = out.style;
            }
        };
        for (LayerComp& c : doc.comps.list) retarget(c);
        if (doc.comps.lastState) retarget(*doc.comps.lastState);
        retargetMockups(layers, original.uid, out.uid); // une maquette garde son fond (PhotoCraft retarget_inputs)
        remapDisplaceLinks(layers, {{original.uid, out.uid}});
        // Ses variables et ses tranches le suivent aussi (PhotoCraft retarget_layer_refs)
        for (VariableDef& v : doc.variables.defs)
            if (v.layer == original.uid) v.layer = out.uid;
        for (Slice& s : doc.slices)
            if (s.layerUid == original.uid) s.layerUid = out.uid;
    }
    doc.restore(std::move(layers), active);
    return true;
}

bool placementTransforms(const Layer& l)
{
    if (!l.smart || !l.smart->contents) return false;
    const SmartObject sm = folded(l);
    Homography total;
    for (const auto& step : sm.steps) {
        const auto* h = std::get_if<Homography>(&step);
        if (!h) return false; // une déformation est refusée avant toute question
        total = *h * total;
    }
    const auto near = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    return !isAffine(total) || !near(total.m[0], 1) || !near(total.m[1], 0) || !near(total.m[3], 0) || !near(total.m[4], 1);
}

bool placementWarps(const Layer& l)
{
    return l.smart && l.smart->contents && std::ranges::any_of(folded(l).steps, [](const auto& step) { return std::holds_alternative<Warp>(step); });
}

bool loneSmartContents(const Layer& l)
{
    return l.smart && l.smart->contents && l.smart->contents->layerCount() == 1 && !l.smart->contents->layer(0).group;
}

bool rasterizeSmartObjects(Document& doc)
{
    bool any = false;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).smart) {
            doc.layer(i).smart.reset();
            any = true;
        }
    return any;
}

// Le calque c, seul dans l'objet so, en prend les masques, le style et l'opacité du fond sans changer l'image : des pixels sans
// masque ni style à eux ; le style lit l'image de l'objet, donc c à pleine opacité (PhotoCraft #18467)
static bool takesSmartProperties(const Layer& so, const Layer& c)
{
    const bool pixels = !c.group && !c.fill && !c.text && !c.smart && !c.adjustment && !c.filterLayer && !c.video;
    return pixels && !c.mask && !c.vmask && (!c.style || c.style->items.empty()) &&
           (!(so.style && so.style->active()) || (c.opacity == 255 && c.fillOpacity == 255));
}

int convertSmartToLayers(Document& doc, int i, bool keepFilters, int* discarded, bool retainTransform, const std::string& groupName)
{
    if (i < 0 || i >= doc.layerCount() || !doc.layer(i).smart || !doc.layer(i).smart->contents) return -1;
    const Layer so = doc.layer(i);
    const SmartObject sm = folded(so);
    // Garder les filtres : ils entrent dans les pixels d'un contenu d'un seul calque, les autres sont perdus (PhotoCraft)
    if (keepFilters && !sm.filters.empty() && loneSmartContents(so)) {
        if (discarded) *discarded += static_cast<int>(std::count_if(sm.filters.begin(), sm.filters.end(), [&sm](const SmartFilter& f) { return !sm.filtersEnabled || !f.visible; }));
        doc.layer(i).smart.reset();
        return i;
    }
    const bool warped = placementWarps(so);
    if (warped && retainTransform) {
        if (!loneSmartContents(so)) return -1; // une déformation ne se reporte pas sur plusieurs calques
        if (discarded) *discarded += static_cast<int>(sm.filters.size());
        Layer& l = doc.layer(i);
        if (auto plain = withoutSmartFilters(l)) l = std::move(*plain);
        l.smart.reset();
        return i;
    }
    std::vector<Layer> layers = sm.contents->layers();
    std::unordered_map<uint64_t, uint64_t> ids;
    for (Layer& l : layers) {
        l.fromArtboard = false;
        if (l.background) {
            l.background = false;
            l.name = "Calque 0";
            l.locks = 0;
        }
        const uint64_t uid = newLayerUid();
        ids.try_emplace(l.uid, uid);
        l.uid = uid;
        l.selected = false;
    }
    remapDisplaceLinks(layers, ids);
    if (discarded) *discarded += static_cast<int>(sm.filters.size());
    // Les liaisons du contenu ont leurs propres numéros : d'autres, pour ne pas rejoindre celles du document
    uint32_t free = 0;
    for (const Layer& l : doc.layers()) free = std::max(free, l.link);
    std::map<uint32_t, uint32_t> links;
    for (Layer& l : layers)
        if (l.link) l.link = links.try_emplace(l.link, free + static_cast<uint32_t>(links.size()) + 1).first->second;
    isolatePropertyLinks(layers, doc.layers());
    // Au placement de l'objet : un déplacement exact, sinon la transformation de chaque calque
    Homography total;
    if (!warped)
        for (const auto& step : sm.steps) total = std::get<Homography>(step) * total;
    if (warped) { // sans la déformation : le contenu centré sur l'objet, comme par Réinitialiser les transformations
        const auto plain = withoutSmartFilters(so);
        const Rect b = contentBounds(plain ? *plain : so), c = sm.contents->bounds();
        const int dx = static_cast<int>(std::round(b.x + b.w / 2.0 - c.w / 2.0)), dy = static_cast<int>(std::round(b.y + b.h / 2.0 - c.h / 2.0));
        for (Layer& l : layers) shiftLayer(l, dx, dy);
    } else if (const auto shift = wholeShift(total)) {
        for (Layer& l : layers) shiftLayer(l, shift->first, shift->second);
    } else if (!retainTransform && placementTransforms(so)) {
        // Sans la transformation (PhotoCraft #18468) : le contenu garde sa taille et se déplace, au pixel près, pour que
        // son centre tombe sur la moyenne des quatre coins placés
        const Rect c = sm.contents->bounds();
        double sx = 0, sy = 0;
        for (const auto& [u, v] : {std::pair{c.x, c.y}, {c.x + c.w, c.y}, {c.x + c.w, c.y + c.h}, {c.x, c.y + c.h}}) {
            const auto [px, py] = total.apply(u, v);
            sx += px, sy += py;
        }
        const double dx = std::round(sx / 4 - (c.x + c.w / 2.0)), dy = std::round(sy / 4 - (c.y + c.h / 2.0));
        if (!std::isfinite(dx) || !std::isfinite(dy)) return -1;
        for (Layer& l : layers) shiftLayer(l, static_cast<int>(dx), static_cast<int>(dy));
    } else {
        for (Layer& l : layers) transformWhole(l, total, sm.contents->bounds(), placementMethod(sm.sampling(), &doc.color));
    }
    // Au format du document, si le contenu en a un autre
    if (!(sm.contents->color == doc.color)) {
        const auto host = doc.color.format.plainRgb8() ? nullptr : std::make_shared<const DocumentColor>(doc.color);
        for (Layer& l : layers) {
            static const DocumentColor plain;
            if (l.hasPixels()) toHost(l.pixels, l.pixels.color() ? *l.pixels.color() : plain, host, valuesProfile(sm.contents->color), valuesProfile(doc.color));
            if (l.mask) l.mask->each([&](LayerMask& m) { fitCoverage(m.pixels, doc.color.format.sample); });
            fitFilterMask(l, doc.color.format.sample);
        }
    }
    // Un seul calque, qui peut porter ce que l'objet a sur son image : il prend la place de l'objet ; sinon un groupe
    // du nom de l'objet, qui en garde les propriétés
    const bool carries = so.mask || so.vmask || (so.style && so.style->active()) || so.fillOpacity < 255;
    const bool foldable = layers.size() == 1 && (!carries || takesSmartProperties(so, layers.front())) && so.advanced.isDefault() &&
                          !layers.front().clipped && layers.front().advanced.isDefault() &&
                          // Le mode de l'objet resté dans le contenu (#18463) se replie aussi, sauf sous un style : dans l'objet,
                          // les effets se posent sur du transparent
                          (layers.front().blend == BlendMode::Normal ||
                           (layers.front().blend == so.blend && so.blend != BlendMode::Dissolve && layers.front().fillOpacity == 255 &&
                            !(layers.front().style && layers.front().style->active())));
    std::vector<Layer> replacement;
    if (foldable) {
        Layer l = std::move(layers.front());
        l.name = so.name;
        l.visible = l.visible && so.visible;
        l.opacity = static_cast<uint8_t>((l.opacity * so.opacity + 127) / 255);
        l.fillOpacity = static_cast<uint8_t>((l.fillOpacity * so.fillOpacity + 127) / 255);
        if (so.mask) l.mask = so.mask;
        if (so.vmask) l.vmask = so.vmask;
        if (so.style && !so.style->items.empty() && (!l.style || l.style->items.empty())) l.style = so.style;
        l.blend = so.blend;
        l.clipped = so.clipped;
        l.locks = so.locks;
        l.color = so.color;
        l.link = so.link;
        l.shared = so.shared;
        l.depth = so.depth;
        replacement.push_back(std::move(l));
    } else {
        Layer g = so;
        g.uid = newLayerUid();
        g.name = groupName;
        if (const size_t at = g.name.find("%1"); at != std::string::npos) g.name.replace(at, 2, so.name);
        g.smart.reset();
        g.pixels.clear();
        g.x = g.y = 0;
        g.group = true;
        g.expanded = true;
        for (Layer& l : layers) {
            l.depth += so.depth + 1;
            replacement.push_back(std::move(l));
        }
        replacement.push_back(std::move(g));
    }
    std::vector<Layer> all = doc.layers();
    all.erase(all.begin() + i);
    const int at = i;
    all.insert(all.begin() + at, replacement.begin(), replacement.end());
    for (Layer& l : all) l.selected = false;
    const int result = at + static_cast<int>(replacement.size()) - 1;
    doc.restore(std::move(all), result);
    return result;
}

bool convertSelectedSmartToLayers(Document& doc, bool keepFilters, int* discarded, bool retainTransform, bool dropWarp, const std::string& groupName)
{
    std::vector<int> smart;
    for (int i : doc.selectedLayers())
        if (doc.layer(i).smart) smart.push_back(i);
    if (smart.empty()) smart.push_back(doc.active());
    std::sort(smart.begin(), smart.end());
    Document out = doc;
    // De haut en bas : les rangs des suivants ne changent pas ; le plus haut reste le calque actif
    int top = -1;
    for (auto it = smart.rbegin(); it != smart.rend(); ++it) {
        const int count = out.layerCount();
        const Layer& l = out.layer(*it);
        const bool retain = retainTransform && !(dropWarp && placementWarps(l) && !loneSmartContents(l));
        const int at = convertSmartToLayers(out, *it, keepFilters, discarded, retain, groupName);
        if (at < 0) return false;
        top = top < 0 ? at : top + out.layerCount() - count;
    }
    out.setActive(top);
    doc = std::move(out);
    return true;
}

int replaceSmartContents(Document& doc, uint64_t contentsId, std::shared_ptr<const Document> c, bool keepPlacement, std::optional<Resample> preference)
{
    int changed = 0;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        if (!l.smart || l.smart->contentsId != contentsId) continue;
        doc.tagged(l);
        SmartObject sm = folded(l);
        const SmartObject was = sm;
        Homography into; // du nouveau contenu à l'ancien
        if (!keepPlacement && sm.contents && c->width() > 0 && c->height() > 0 && (sm.contents->width() != c->width() || sm.contents->height() != c->height())) {
            // Le nouveau contenu remplit exactement le cadre de l'ancien (PhotoCraft, fit_map) : une mise à l'échelle
            // avant tout le placement, déformations comprises
            const Homography fit = homographyOf({static_cast<double>(sm.contents->width()) / c->width(), 0, 0, static_cast<double>(sm.contents->height()) / c->height(), 0, 0});
            auto* first = sm.steps.empty() ? nullptr : std::get_if<Homography>(&sm.steps.front());
            if (first) *first = snapped(*first * fit);
            else sm.steps.insert(sm.steps.begin(), fit);
            into = fit;
        }
        sm.raw.reset();
        sm.contents = c;
        if (preference) sm.drawn = drawnWith(*preference);
        if (!keepPlacement) {
            const DocumentColor* host = l.pixels.color().get();
            if (const auto to = boxMove(was, sm, host, into)) moveSmartMasks(l, *to, placementMethod(sm.sampling(), host));
            sm.filterMask = folded(l).filterMask;
        }
        l.smart = std::make_shared<const SmartObject>(std::move(sm));
        l.x = l.smart->originX;
        l.y = l.smart->originY;
        renderSmartObject(l);
        ++changed;
    }
    if (changed) doc.restore(std::move(layers), doc.activeOrNone(), doc.selection(), false);
    return changed;
}

Layer smartLayerFromDocument(Document contents, const std::string& name, const std::string& fileName, const Homography& placement,
                             const std::string& linkedPath, LinkedFileStamp linkedStamp, const DocumentColor* host)
{
    Layer out;
    out.name = name;
    SmartObject sm;
    contents.clearSelection();
    sm.contents = std::make_shared<const Document>(std::move(contents));
    sm.fileName = fileName;
    sm.linkedPath = linkedPath;
    sm.linkedStamp = linkedStamp;
    sm.steps.emplace_back(snapped(placement));
    if (host) sm.hostProfile = valuesProfile(*host);
    out.smart = std::make_shared<const SmartObject>(std::move(sm));
    out.x = out.smart->originX;
    out.y = out.smart->originY;
    if (host && !host->format.plainRgb8()) out.pixels.setColor(std::make_shared<const DocumentColor>(*host));
    renderSmart(out, true);
    return out;
}

int relinkSmartObjects(Document& doc, const std::string& path, std::shared_ptr<const Document> c, LinkedFileStamp stamp)
{
    int changed = 0;
    std::vector<Layer> layers = doc.layers();
    for (Layer& l : layers) {
        if (!l.smart || l.smart->linkedPath != path) continue;
        doc.tagged(l);
        SmartObject sm = folded(l);
        // Un objet seulement placé, à l'échelle 1, garde son centre quand son fichier change de taille ; sinon l'échelle
        // reste la sienne, depuis le même coin (PhotoCraft #27064)
        if (auto* h = sm.steps.size() == 1 ? std::get_if<Homography>(&sm.steps.front()) : nullptr; h && sm.contents && h->m == std::array<double, 9>{1, 0, h->m[2], 0, 1, h->m[5], 0, 0, 1}) {
            h->m[2] += (sm.contents->width() - c->width()) / 2.0;
            h->m[5] += (sm.contents->height() - c->height()) / 2.0;
        }
        sm.raw.reset();
        sm.contents = c;
        sm.linkedStamp = stamp;
        l.smart = std::make_shared<const SmartObject>(std::move(sm));
        l.x = l.smart->originX;
        l.y = l.smart->originY;
        renderSmartObject(l);
        ++changed;
    }
    if (changed) doc.restore(std::move(layers), doc.activeOrNone(), doc.selection(), false);
    return changed;
}

} // namespace img

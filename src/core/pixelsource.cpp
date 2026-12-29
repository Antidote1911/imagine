#include "pixelsource.h"

#include "document.h"
#include "paintnative.h"

#include <algorithm>
#include <atomic>
#include <bit>

namespace img {

void convertPixel(const DocumentColor& from, const float* px, const DocumentColor& to, float* out)
{
    std::array<float, 4> v = pixelToRgba(from.format, px, from.cmyk.get());
    const bool was = linearLight(from.format), now = linearLight(to.format);
    if (was != now)
        for (size_t i = 0; i < 3; ++i) v[i] = was ? linearToSrgb(std::max(v[i], 0.f)) : srgbToLinear(v[i]);
    const PaintColor p = PaintColor::of(to, v);
    std::copy_n(p.native.begin(), to.format.channels(), out);
}

Plane mergedPlane(const Document& doc) { return mergedPart(doc, doc.bounds()); }

Plane mergedPart(const Document& doc, Rect r)
{
    Plane image;
    r = r.intersected(doc.bounds());
    if (r.empty()) return image;
    const int x = r.x / kTile * kTile, y = r.y / kTile * kTile;
    const Rect b = Rect{x, y, (r.right() + kTile - 1) / kTile * kTile - x, (r.bottom() + kTile - 1) / kTile * kTile - y}.intersected(doc.bounds());
    if (!doc.color.format.plainRgb8()) {
        image.pixels = doc.nativePixels(b, false);
        return image;
    }
    std::vector<uint8_t> px(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * 4);
    doc.composite(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    image.pixels.writeRect(b, px.data(), static_cast<std::ptrdiff_t>(b.w) * 4);
    return image;
}

PixelClip copyPixels(const Plane& image, Rect r, const Mask& selection)
{
    PixelClip clip;
    const std::shared_ptr<const DocumentColor> c = image.pixels.color();
    if (!c || r.empty()) return clip;
    const auto n = static_cast<size_t>(c->format.channels());
    std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
    readNative(image.pixels, *c, r.translated(-image.x, -image.y), px.data());
    for (int y = 0; y < r.h && !selection.empty(); ++y)
        for (int x = 0; x < r.w; ++x) {
            float* p = &px[(static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)) * n];
            p[n - 1] *= static_cast<float>(selection.at(r.x + x, r.y + y)) / 255.f;
            if (p[n - 1] <= 0.f) std::fill_n(p, n, 0.f);
        }
    clip.plane.x = r.x;
    clip.plane.y = r.y;
    clip.plane.pixels.setColor(c);
    writeNative(clip.plane.pixels, *c, {0, 0, r.w, r.h}, px.data());
    clip.size = {0, 0, r.w, r.h};
    return clip;
}

std::vector<uint8_t> clipBytes(const PixelClip& clip)
{
    const std::shared_ptr<const DocumentColor> c = clip.plane.pixels.color();
    if (!c || clip.empty()) return {};
    const auto bytes = static_cast<size_t>(c->format.pixelBytes()), w = static_cast<size_t>(clip.size.w);
    std::vector<uint8_t> out(w * static_cast<size_t>(clip.size.h) * bytes, 0);
    for (int ty = 0; ty * kTile < clip.size.h; ++ty)
        for (int tx = 0; tx * kTile < clip.size.w; ++tx) {
            const std::shared_ptr<const NativePixels> t = nativeOf(clip.plane.pixels, tx, ty, *c);
            if (!t) continue;
            const Rect r = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(clip.size);
            for (int y = 0; y < r.h; ++y)
                std::copy_n(t->at(0, y), static_cast<size_t>(r.w) * bytes, &out[(static_cast<size_t>(r.y + y) * w + static_cast<size_t>(r.x)) * bytes]);
        }
    return out;
}

static void put32(std::vector<uint8_t>& o, size_t v)
{
    for (int k = 0; k < 4; ++k) o.push_back(static_cast<uint8_t>(v >> (8 * k)));
}

std::vector<uint8_t> encodeClip(const PixelClip& clip)
{
    const std::shared_ptr<const DocumentColor> c = clip.plane.pixels.color();
    if (!c || clip.empty()) return {};
    std::vector<uint8_t> o;
    put32(o, 1); // version
    o.push_back(static_cast<uint8_t>(c->format.mode));
    o.push_back(static_cast<uint8_t>(c->format.sample));
    put32(o, static_cast<size_t>(clip.size.w));
    put32(o, static_cast<size_t>(clip.size.h));
    // Le profil dit la couleur des encres ; les autres modes s'en passent
    const bool profile = c->format.mode == ColorMode::Cmyk && c->profile;
    put32(o, profile ? c->profile->bytes().size() : 0);
    if (profile) o.insert(o.end(), c->profile->bytes().begin(), c->profile->bytes().end());
    const std::vector<uint8_t> px = clipBytes(clip);
    o.insert(o.end(), px.begin(), px.end());
    return o;
}

std::shared_ptr<const PixelClip> decodeClip(const uint8_t* p, size_t size)
{
    constexpr size_t kHead = 18;
    if (size < kHead) return nullptr;
    const auto get32 = [](const uint8_t* q) {
        return static_cast<uint32_t>(q[0]) | static_cast<uint32_t>(q[1]) << 8 | static_cast<uint32_t>(q[2]) << 16 | static_cast<uint32_t>(q[3]) << 24;
    };
    const uint32_t w = get32(p + 6), h = get32(p + 10), icc = get32(p + 14);
    if (get32(p) != 1 || p[4] > static_cast<uint8_t>(ColorMode::Duotone) || p[5] > static_cast<uint8_t>(SampleType::F32) || !w || !h || w > 30000 || h > 30000)
        return nullptr;
    DocumentColor c;
    c.format = {static_cast<ColorMode>(p[4]), static_cast<SampleType>(p[5])};
    const size_t row = static_cast<size_t>(w) * static_cast<size_t>(c.format.pixelBytes());
    if (icc > size - kHead || size - kHead - icc != row * h) return nullptr;
    p += kHead;
    if (icc) {
        IccProfilePtr profile = IccProfile::parse({p, p + icc});
        if (!profile || profile->space() != IccSpace::Cmyk) return nullptr;
        c.setProfile(std::move(profile));
    }
    p += icc;
    auto clip = std::make_shared<PixelClip>();
    clip->size = {0, 0, static_cast<int>(w), static_cast<int>(h)};
    const auto color = std::make_shared<const DocumentColor>(std::move(c));
    clip->plane.pixels.setColor(color);
    const auto bytes = static_cast<size_t>(color->format.pixelBytes());
    for (int ty = 0; ty * kTile < clip->size.h; ++ty)
        for (int tx = 0; tx * kTile < clip->size.w; ++tx) {
            const Rect r = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(clip->size);
            auto t = std::make_shared<NativePixels>(color->format);
            for (int y = 0; y < r.h; ++y)
                std::copy_n(p + static_cast<size_t>(r.y + y) * row + static_cast<size_t>(r.x) * bytes, static_cast<size_t>(r.w) * bytes, t->at(0, y));
            clip->plane.pixels.setTile(tx, ty, tileFromNative(std::move(t), *color));
        }
    return clip;
}

bool sameClip(const std::shared_ptr<const PixelClip>& a, const std::shared_ptr<const PixelClip>& b)
{
    if (a == b) return true;
    if (!a || !b || a->size.w != b->size.w || a->size.h != b->size.h) return false;
    const auto ca = a->plane.pixels.color(), cb = b->plane.pixels.color();
    return ca && cb && ca->format == cb->format && clipBytes(*a) == clipBytes(*b);
}

void pastePixels(Plane& layer, const DocumentColor& c, const PixelClip& clip)
{
    const PixelSource from = PixelSource::of(clip.plane);
    const auto n = static_cast<size_t>(c.format.channels());
    std::vector<float> px(static_cast<size_t>(clip.size.w) * static_cast<size_t>(clip.size.h) * n);
    for (int y = 0; y < clip.size.h; ++y)
        for (int x = 0; x < clip.size.w; ++x)
            from.read(c, clip.plane.x + x, clip.plane.y + y, &px[(static_cast<size_t>(y) * static_cast<size_t>(clip.size.w) + static_cast<size_t>(x)) * n]);
    writeNative(layer.pixels, c, clip.size, px.data());
}

static DocumentColor grayOf(const DocumentColor& c)
{
    DocumentColor gray;
    gray.format.mode = ColorMode::Grayscale;
    gray.format.sample = c.format.sample;
    return gray;
}

PixelClip copyChannels(const Plane& layer, const DocumentColor& c, Rect r, const Mask& selection, uint8_t targets)
{
    PixelClip clip;
    if (r.empty()) return clip;
    const auto n = static_cast<size_t>(c.format.channels()), count = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
    std::vector<int> chosen;
    for (int k = 0; k < c.format.colors(); ++k)
        if ((targets >> k) & 1) chosen.push_back(k);
    if (chosen.empty()) return clip;
    const bool single = chosen.size() == 1, ink = c.format.mode == ColorMode::Cmyk;
    const auto to = std::make_shared<const DocumentColor>(single ? grayOf(c) : c);
    const auto m = static_cast<size_t>(to->format.channels());
    std::vector<float> px(count * n), out(count * m, 0.f);
    readNative(layer.pixels, c, r.translated(-layer.x, -layer.y), px.data());
    bool any = false;
    for (size_t i = 0; i < count; ++i) {
        const float* p = &px[i * n];
        float a = p[n - 1];
        if (!selection.empty()) a *= static_cast<float>(selection.at(r.x + static_cast<int>(i % static_cast<size_t>(r.w)), r.y + static_cast<int>(i / static_cast<size_t>(r.w)))) / 255.f;
        if (a <= 0.f) continue;
        any = true;
        float* o = &out[i * m];
        for (const int k : chosen) o[single ? 0 : k] = single && ink ? 1.f - p[k] : p[k];
        o[m - 1] = a;
    }
    if (!any) return clip;
    clip.plane.x = r.x;
    clip.plane.y = r.y;
    clip.plane.pixels.setColor(to);
    writeNative(clip.plane.pixels, *to, {0, 0, r.w, r.h}, out.data());
    clip.size = {0, 0, r.w, r.h};
    if (!single) clip.components = std::move(chosen);
    return clip;
}

void pasteChannels(Plane& layer, const DocumentColor& c, Rect canvas, const PixelClip& clip, int x, int y, uint8_t targets, const Mask* limit, bool inside)
{
    const Rect area = Rect{x, y, clip.size.w, clip.size.h}.intersected(canvas);
    if (area.empty()) return;
    const std::shared_ptr<const DocumentColor> own = clip.plane.pixels.color();
    const DocumentColor gray = grayOf(c);
    const bool ink = c.format.mode == ColorMode::Cmyk, several = std::popcount(targets) > 1;
    // Une copie en gris n'a que son ton à donner, à chaque couche ciblée
    const bool parts = several && own && !clip.components.empty();
    const bool tone = !several || (own && own->format.colors() == 1);
    const PixelSource from = PixelSource::of(clip.plane);
    const auto n = static_cast<size_t>(c.format.channels()), w = static_cast<size_t>(area.w), h = static_cast<size_t>(area.h);
    std::vector<float> px(w * h * n), raw;
    readNative(layer.pixels, c, area.translated(-layer.x, -layer.y), px.data());
    const size_t m = parts ? static_cast<size_t>(own->format.channels()) : 0;
    if (parts) { // les couches copiées, telles quelles : une encre ne passe pas par le RVB
        raw.resize(w * h * m);
        readNative(clip.plane.pixels, *own, area.translated(-x, -y), raw.data());
    }
    const bool was = own && linearLight(own->format), now = linearLight(c.format);
    std::array<float, 5> v{};
    for (size_t i = 0; i < w * h; ++i) {
        const int dx = area.x + static_cast<int>(i % w), dy = area.y + static_cast<int>(i / w);
        const float* s = nullptr;
        float a = 0;
        if (parts) {
            s = &raw[i * m];
            a = s[m - 1];
        } else {
            const DocumentColor& as = tone ? gray : c;
            from.read(as, clip.plane.x + dx - x, clip.plane.y + dy - y, v.data());
            s = v.data();
            a = s[as.format.channels() - 1];
        }
        if (limit) {
            const float in = static_cast<float>(limit->at(dx, dy)) / 255.f;
            a *= inside ? in : 1.f - in;
        }
        if (a <= 0.f) continue;
        float* p = &px[i * n];
        size_t part = 0;
        for (int k = 0; k < c.format.colors(); ++k) {
            if (!((targets >> k) & 1)) continue;
            float value = 0;
            if (parts) {
                value = part < clip.components.size() ? s[clip.components[part]] : p[k];
                ++part;
                if (was != now) value = was ? linearToSrgb(std::max(value, 0.f)) : srgbToLinear(value);
            } else {
                value = tone ? (ink ? 1.f - s[0] : s[0]) : s[k];
            }
            p[k] += (value - p[k]) * std::min(a, 1.f);
        }
    }
    const Rect at = area.translated(-layer.x, -layer.y);
    if (!c.format.plainRgb8()) return writeNative(layer.pixels, c, at, px.data());
    std::vector<uint8_t> bytes(w * h * 4);
    const auto byte = [](float f) { return static_cast<int>(std::clamp(f, 0.f, 1.f) * 255.f + 0.5f); };
    for (size_t i = 0; i < w * h; ++i) {
        const int a = byte(px[i * n + 3]);
        for (size_t k = 0; k < 3; ++k) bytes[i * 4 + k] = static_cast<uint8_t>((byte(px[i * n + k]) * a + 127) / 255);
        bytes[i * 4 + 3] = static_cast<uint8_t>(a);
    }
    layer.pixels.writeRect(at, bytes.data(), static_cast<std::ptrdiff_t>(w) * 4);
}

PixelSource PixelSource::of(Plane plane)
{
    const auto image = std::make_shared<const Plane>(std::move(plane));
    Rgba rgba = [image](int x, int y) { return image->pixelAt(x, y); };
    const std::shared_ptr<const DocumentColor> own = image->pixels.color();
    const auto made = [&](PixelSource s) {
        s.concurrent_ = true;
        s.image_ = image;
        return s;
    };
    if (!own) return made(PixelSource(std::move(rgba)));
    // Les pixels demandés se suivent : la dernière tuile lue et la dernière comparaison des formats sont gardées
    struct Last {
        uint64_t source = 0; // la source lue par ce fil ; 0 : aucune
        uint64_t key = 0;
        std::shared_ptr<const NativePixels> tile;
        const DocumentColor* color = nullptr;
        bool same = false;
    };
    Exact exact = [image, own, id = newId()](const DocumentColor& c, int x, int y, float* px) {
        static thread_local Last kept;
        Last* const last = &kept;
        if (last->source != id) *last = {};
        const int lx = x - image->x, ly = y - image->y, tx = floorDiv(lx, kTile), ty = floorDiv(ly, kTile);
        const uint64_t key = tileKey(tx, ty);
        if (last->source != id || last->key != key) {
            last->tile = nativeOf(image->pixels, tx, ty, *own);
            last->key = key;
            last->source = id;
        }
        if (last->color != &c) {
            last->color = &c;
            last->same = c.format == own->format; // deux documents du même format : les encres mêmes, quel que soit leur profil
        }
        std::fill_n(px, c.format.channels(), 0.f);
        if (!last->tile) return;
        const uint8_t* in = last->tile->at(lx - tx * kTile, ly - ty * kTile);
        float v[5] = {};
        const int n = own->format.channels();
        for (int i = 0; i < n; ++i) v[i] = readSample(in, own->format.sample, i);
        if (last->same) std::copy_n(v, n, px);
        else if (v[n - 1] > 0.f) convertPixel(*own, v, c, px);
    };
    return made(PixelSource(std::move(rgba), std::move(exact)));
}

PixelSource PixelSource::shifted(int dx, int dy) const
{
    PixelSource out([read = *this, dx, dy](int x, int y) { return read(x - dx, y - dy); },
                    [read = *this, dx, dy](const DocumentColor& c, int x, int y, float* px) { read.read(c, x - dx, y - dy, px); });
    out.concurrent_ = concurrent_;
    out.pattern_ = pattern_;
    out.image_ = image_;
    out.dx_ = dx_ + dx;
    out.dy_ = dy_ + dy;
    return out;
}

PixelSource PixelSource::wrapped(Rect canvas, int dx, int dy) const
{
    const auto back = [canvas, dx, dy](int x, int y) {
        const auto in = [](int v, int n) { return (v % n + n) % n; };
        return std::pair{canvas.x + in(x - dx - canvas.x, canvas.w), canvas.y + in(y - dy - canvas.y, canvas.h)};
    };
    PixelSource out(
        [read = *this, back](int x, int y) {
            const auto [u, v] = back(x, y);
            return read(u, v);
        },
        [read = *this, back](const DocumentColor& c, int x, int y, float* px) {
            const auto [u, v] = back(x, y);
            read.read(c, u, v, px);
        });
    out.concurrent_ = concurrent_;
    out.pattern_ = pattern_;
    return out;
}

std::optional<Plane> PixelSource::image(const DocumentColor* c) const
{
    if (!image_ || image_->pixels.fillValue() != Rgba8{}) return std::nullopt;
    const std::shared_ptr<const DocumentColor> own = image_->pixels.color();
    if (c ? !own || !(own->format == c->format) : own != nullptr) return std::nullopt;
    Plane out = *image_;
    out.x += dx_;
    out.y += dy_;
    return out;
}

uint64_t PixelSource::newId()
{
    static std::atomic<uint64_t> next{0};
    return ++next;
}

void PixelSource::read(const DocumentColor& c, int x, int y, float* px) const
{
    if (exact_) return exact_(c, x, y, px);
    const Rgba8 p = rgba_(x, y);
    std::fill_n(px, c.format.channels(), 0.f);
    if (!p.a) return;
    // Dernière couleur 8 bits convertie : les pixels voisins d'un motif se ressemblent
    struct Last {
        uint64_t source = 0;
        const DocumentColor* to = nullptr;
        Rgba8 from{};
        std::array<float, 5> px{};
    };
    static thread_local Last last;
    if (last.source != id_ || last.to != &c || last.from != p) last = {id_, &c, p, PaintColor::fromProxy(c, p).native};
    std::copy_n(last.px.begin(), c.format.channels(), px);
}

} // namespace img

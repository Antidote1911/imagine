#include "imagefile.h"

#include "effects.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include <zlib.h>

namespace img {

bool FlatImage::allocate(int w, int h, PixelFormat f)
{
    if (w <= 0 || h <= 0 || w > 300000 || h > 300000) return false;
    const double bytes = static_cast<double>(w) * h * f.pixelBytes();
    if (bytes > 32e9) return false;
    try {
        px.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(f.pixelBytes()), 0);
    } catch (const std::bad_alloc&) {
        return false;
    }
    width = w;
    height = h;
    format = f;
    return true;
}

bool FlatImage::opaque() const
{
    if (!alpha) return true;
    const int a = format.colors();
    for (size_t i = 0, n = pixels(); i < n; ++i)
        if (readSample(at(i), format.sample, a) < 1.f) return false;
    return true;
}

void FlatImage::turnUpright(int o)
{
    if (o < 2 || o > 8) return;
    const auto turn = [&](std::vector<uint8_t>& data, size_t unit) {
        std::vector<uint8_t> out(data.size());
        const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height), ow = o >= 5 ? h : w;
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const size_t mx = w - 1 - x, my = h - 1 - y;
                size_t nx = x, ny = y;
                switch (o) {
                case 2: nx = mx; break;
                case 3: nx = mx, ny = my; break;
                case 4: ny = my; break;
                case 5: nx = y, ny = x; break;
                case 6: nx = my, ny = x; break;
                case 7: nx = my, ny = mx; break;
                case 8: nx = y, ny = mx; break;
                }
                std::memcpy(&out[(ny * ow + nx) * unit], &data[(y * w + x) * unit], unit);
            }
        data = std::move(out);
    };
    turn(px, static_cast<size_t>(format.pixelBytes()));
    for (Extra& e : extras) turn(e.a, 1);
    if (o >= 5) std::swap(width, height);
}

std::vector<uint8_t> encodeGrayAlphaPng(const FlatImage& image)
{
    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const auto u32 = [](std::vector<uint8_t>& v, uint32_t x) {
        for (int k = 24; k >= 0; k -= 8) v.push_back(static_cast<uint8_t>(x >> k));
    };
    const auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        u32(out, static_cast<uint32_t>(data.size()));
        const size_t from = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        u32(out, static_cast<uint32_t>(crc32(0, out.data() + from, static_cast<uInt>(out.size() - from))));
    };
    const auto pack = [](const std::vector<uint8_t>& raw) {
        uLongf len = compressBound(static_cast<uLong>(raw.size()));
        std::vector<uint8_t> z(len);
        compress2(z.data(), &len, raw.data(), static_cast<uLong>(raw.size()), 6);
        z.resize(len);
        return z;
    };
    const bool deep = image.format.sample != SampleType::U8;
    const size_t unit = deep ? 4 : 2, row = static_cast<size_t>(image.width) * unit;
    std::vector<uint8_t> head;
    u32(head, static_cast<uint32_t>(image.width));
    u32(head, static_cast<uint32_t>(image.height));
    head.insert(head.end(), {static_cast<uint8_t>(deep ? 16 : 8), 4, 0, 0, 0});
    chunk("IHDR", head);
    if (!image.icc.empty()) {
        std::vector<uint8_t> icc{'i', 'c', 'c', 0, 0};
        const std::vector<uint8_t> z = pack(image.icc);
        icc.insert(icc.end(), z.begin(), z.end());
        chunk("iCCP", icc);
    }
    if (image.dpi > 0) {
        std::vector<uint8_t> phys;
        for (int k = 0; k < 2; ++k) u32(phys, static_cast<uint32_t>(std::lround(image.dpi / 0.0254)));
        phys.push_back(1);
        chunk("pHYs", phys);
    }
    std::vector<uint8_t> raw;
    raw.reserve((row + 1) * static_cast<size_t>(image.height));
    std::vector<uint8_t> line(row);
    for (size_t y = 0; y < static_cast<size_t>(image.height); ++y) {
        for (size_t x = 0; x < static_cast<size_t>(image.width); ++x)
            for (int c = 0; c < 2; ++c) {
                const float v = std::clamp(readSample(image.at(y * static_cast<size_t>(image.width) + x), image.format.sample, c), 0.f, 1.f);
                if (deep) {
                    const auto q = static_cast<uint16_t>(v * 65535.f + 0.5f);
                    line[x * 4 + static_cast<size_t>(c) * 2] = static_cast<uint8_t>(q >> 8);
                    line[x * 4 + static_cast<size_t>(c) * 2 + 1] = static_cast<uint8_t>(q);
                } else {
                    line[x * 2 + static_cast<size_t>(c)] = static_cast<uint8_t>(v * 255.f + 0.5f);
                }
            }
        raw.push_back(1); // filtre « différence avec le pixel de gauche »
        for (size_t i = 0; i < row; ++i) raw.push_back(static_cast<uint8_t>(line[i] - (i >= unit ? line[i - unit] : 0)));
    }
    chunk("IDAT", pack(raw));
    chunk("IEND", {});
    return out;
}

// ---------------------------------------------------------------- image vers document

Document documentFromFlat(const FlatImage& image, const std::string& background, const std::string& layer)
{
    Document doc(image.width, image.height);
    doc.color.format = image.format;
    doc.color.table = image.table;
    if (!image.icc.empty())
        if (const IccProfilePtr p = IccProfile::parse(image.icc)) {
            // Un profil d'un autre modèle que l'image ne dit rien de ses couleurs
            const IccSpace want = image.format.mode == ColorMode::Cmyk ? IccSpace::Cmyk : image.format.mode == ColorMode::Lab ? IccSpace::Lab : image.format.colors() == 1 ? IccSpace::Gray : IccSpace::Rgb;
            if (p->space() == want) doc.color.setProfile(p);
        }
    if (image.dpi > 0) doc.resolution = image.dpi;
    const bool opaque = image.opaque();
    doc.addLayer(opaque ? background : layer);
    Layer& l = doc.layer(0);
    l.background = opaque;
    const auto bytes = static_cast<size_t>(image.format.pixelBytes());
    const int across = (image.width + kTile - 1) / kTile, down = (image.height + kTile - 1) / kTile;
    std::vector<std::shared_ptr<Tile>> tiles(static_cast<size_t>(across) * static_cast<size_t>(down));
    parallelFor(tiles.size(), [&](size_t k) {
        const int tx = static_cast<int>(k) % across, ty = static_cast<int>(k) / across;
        const int w = std::min(kTile, image.width - tx * kTile), h = std::min(kTile, image.height - ty * kTile);
        auto native = std::make_shared<NativePixels>(image.format);
        for (int y = 0; y < h; ++y)
            std::memcpy(native->at(0, y), image.at((static_cast<size_t>(ty) * kTile + static_cast<size_t>(y)) * static_cast<size_t>(image.width) + static_cast<size_t>(tx) * kTile), static_cast<size_t>(w) * bytes);
        if (!image.format.plainRgb8()) {
            tiles[k] = tileFromNative(std::move(native), doc.color);
            return;
        }
        auto t = std::make_shared<Tile>();
        for (size_t i = 0; i < static_cast<size_t>(kTile) * kTile; ++i) {
            const uint8_t* p = native->px.data() + i * 4;
            uint8_t* o = t->px.data() + i * 4;
            for (int c = 0; c < 3; ++c) o[c] = mul255(p[c], p[3]);
            o[3] = p[3];
        }
        tiles[k] = std::move(t);
    });
    for (size_t k = 0; k < tiles.size(); ++k) l.pixels.setTile(static_cast<int>(k) % across, static_cast<int>(k) / across, std::move(tiles[k]));
    int n = 0;
    for (const FlatImage::Extra& e : image.extras) {
        AlphaChannel c;
        c.name = e.name.empty() ? "Alpha " + std::to_string(++n) : e.name;
        std::vector<uint8_t> gray(static_cast<size_t>(image.width) * 4);
        for (int y = 0; y < image.height; ++y) {
            for (int x = 0; x < image.width; ++x) {
                const uint8_t v = e.a[static_cast<size_t>(y) * static_cast<size_t>(image.width) + static_cast<size_t>(x)];
                const uint8_t px[4] = {v, v, v, 255};
                std::memcpy(&gray[static_cast<size_t>(x) * 4], px, 4);
            }
            c.plane.pixels.writeRect({0, y, image.width, 1}, gray.data(), image.width * 4);
        }
        doc.channels.push_back(std::move(c));
    }
    return doc;
}

// ---------------------------------------------------------------- document vers image

namespace {
// Un calque visible, sans masque, sans style ni option de fusion : ses pixels sont l'image (PhotoCraft plain_layer)
bool plainLayer(const Layer& l)
{
    return l.hasPixels() && l.visible && l.opacity == 255 && l.fillOpacity == 255 && !l.mask && !(l.vmask && l.vmask->enabled) && !l.style && l.blend == BlendMode::Normal &&
           !l.advanced.excluded && !l.advanced.blendIfActive();
}

} // namespace

void mergedNative(const Document& doc, Rect r, float* out)
{
    if (r.empty()) return;
    if (doc.layerCount() == 1 && plainLayer(doc.layer(0)) && !doc.color.format.plainRgb8()) {
        readNative(doc.layer(0).pixels, doc.color, r.translated(-doc.layer(0).x, -doc.layer(0).y), out);
        return;
    }
    if (!doc.color.format.plainRgb8()) return doc.compositeChannels(r, out, false);
    std::vector<uint8_t> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    doc.composite(r, px.data(), r.w * 4);
    const auto n = static_cast<size_t>(doc.color.format.channels());
    uint32_t last = 0;
    std::vector<float> value(n, 0.f);
    bool have = false;
    for (size_t i = 0; i < px.size() / 4; ++i) {
        uint32_t w;
        std::memcpy(&w, &px[i * 4], 4);
        if (!have || w != last) {
            nativePixel(doc.color, {px[i * 4], px[i * 4 + 1], px[i * 4 + 2], px[i * 4 + 3]}, value.data());
            last = w;
            have = true;
        }
        std::copy(value.begin(), value.end(), out + i * n);
    }
}

FlatImage flatFromDocument(const Document& doc)
{
    FlatImage out;
    if (!out.allocate(doc.width(), doc.height(), doc.color.format)) return out;
    out.dpi = doc.resolution;
    out.table = doc.color.table;
    if (doc.color.profile) out.icc = doc.color.profile->bytes();
    const auto n = static_cast<size_t>(out.format.channels());
    constexpr int kBand = 64;
    parallelFor(static_cast<size_t>((out.height + kBand - 1) / kBand), [&](size_t k) {
        const Rect r{0, static_cast<int>(k) * kBand, out.width, std::min(kBand, out.height - static_cast<int>(k) * kBand)};
        std::vector<float> v(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
        mergedNative(doc, r, v.data());
        uint8_t* o = out.at(static_cast<size_t>(r.y) * static_cast<size_t>(out.width));
        for (size_t i = 0; i < v.size(); ++i) writeSample(o, out.format.sample, static_cast<int>(i), v[i]);
    });
    out.alpha = true;
    out.alpha = !out.opaque();
    for (const AlphaChannel& c : doc.channels) {
        if (c.quickMask) continue;
        FlatImage::Extra e{c.name, std::vector<uint8_t>(out.pixels())};
        std::vector<uint8_t> row(static_cast<size_t>(out.width) * 4);
        for (int y = 0; y < out.height; ++y) {
            c.plane.pixels.readRect({-c.plane.x, y - c.plane.y, out.width, 1}, row.data(), out.width * 4);
            for (size_t x = 0; x < static_cast<size_t>(out.width); ++x) e.a[static_cast<size_t>(y) * static_cast<size_t>(out.width) + x] = row[x * 4];
        }
        out.extras.push_back(std::move(e));
    }
    return out;
}

// ---------------------------------------------------------------- conversions

namespace {
// Refait chaque pixel dans un nouveau format ; f reçoit et rend des valeurs normalisées (couleurs puis alpha)
template <class F> void remap(FlatImage& image, PixelFormat to, F f)
{
    FlatImage out;
    if (!out.allocate(image.width, image.height, to)) return;
    const auto w = static_cast<size_t>(image.width);
    const int n = image.format.channels(), m = to.channels();
    parallelFor(static_cast<size_t>(image.height), [&](size_t y) {
        float in[8] = {}, v[8] = {};
        for (size_t x = 0; x < w; ++x) {
            const uint8_t* p = image.at(y * w + x);
            if (x && !std::memcmp(p, p - image.format.pixelBytes(), static_cast<size_t>(image.format.pixelBytes()))) { // même couleur que le voisin
                std::memcpy(out.at(y * w + x), out.at(y * w + x - 1), static_cast<size_t>(to.pixelBytes()));
                continue;
            }
            for (int i = 0; i < n; ++i) in[i] = readSample(p, image.format.sample, i);
            f(in, v);
            uint8_t* o = out.at(y * w + x);
            for (int i = 0; i < m; ++i) writeSample(o, to.sample, i, v[i]);
        }
    });
    image.px = std::move(out.px);
    image.format = to;
}

IccProfilePtr profileOf(const FlatImage& image, IccSpace space, const char* otherwise)
{
    if (!image.icc.empty())
        if (IccProfilePtr p = IccProfile::parse(image.icc); p && p->space() == space) return p;
    return IccProfile::builtin(otherwise);
}

// Couleurs d'un profil à l'autre, même modèle ; faux si c'est déjà ce profil
bool convertProfile(FlatImage& image, const IccProfilePtr& src, const IccProfilePtr& dst, RenderingIntent intent, bool blackPoint, SampleType sample)
{
    if (!src || !dst || src->hash() == dst->hash()) return false;
    const ColorTransformPtr t = ColorTransform::make(src, dst, intent, blackPoint);
    if (!t) return false;
    const int n = image.format.colors();
    const bool exact = sample == SampleType::F32; // les tables bornent les valeurs au-delà de 1
    remap(image, {image.format.mode, sample}, [&](const float* in, float* out) {
        exact ? t->exact(in, out) : t->fast(in, out);
        out[n] = in[n];
    });
    image.icc.clear();
    return true;
}

// Les pixels d'un document 32 bits sans profil, ou au profil non linéaire, sont pourtant en lumière linéaire
// (linearLight) : l'étiquette doit le dire
void tagLinear(FlatImage& image)
{
    if (!linearLight(image.format)) return;
    image.icc = IccProfile::builtin(image.format.colors() == 1 ? "linear-gray" : "linear-srgb")->bytes();
}
} // namespace

void toSample(FlatImage& image, SampleType s)
{
    if (image.format.sample == s) return;
    const bool was = linearLight(image.format), is = linearLight({image.format.mode, s});
    const int colors = image.format.colors(), n = image.format.channels();
    remap(image, {image.format.mode, s}, [&](const float* in, float* out) {
        for (int i = 0; i < n; ++i) out[i] = i < colors && was != is ? (was ? linearToSrgb(std::clamp(in[i], 0.f, 1.f)) : srgbToLinear(in[i])) : in[i];
    });
}

void matteOverWhite(FlatImage& image)
{
    if (!image.alpha) return;
    const int n = image.format.colors();
    const bool lab = image.format.mode == ColorMode::Lab;
    const float white = image.format.mode == ColorMode::Cmyk ? 0.f : 1.f;
    remap(image, image.format, [&](const float* in, float* out) {
        const float a = std::clamp(in[n], 0.f, 1.f);
        for (int i = 0; i < n; ++i) out[i] = in[i] * a + (lab && i ? 128.f / 255.f : white) * (1 - a);
        out[n] = 1.f;
    });
    image.alpha = false;
}

bool convertFlatToSrgb(FlatImage& image)
{
    const IccProfilePtr srgb = IccProfile::builtin("srgb");
    const SampleType s = image.format.sample == SampleType::F32 ? SampleType::U16 : image.format.sample;
    switch (image.format.mode) {
    case ColorMode::Cmyk: {
        // Calcul exact, pas les tables de l'affichage : un fichier garde la couleur du profil
        ColorTransformPtr t = ColorTransform::make(profileOf(image, IccSpace::Cmyk, "coated-cmyk"), srgb);
        if (!t) t = ColorTransform::make(IccProfile::builtin("coated-cmyk"), srgb);
        remap(image, {ColorMode::Rgb, s}, [&](const float* in, float* out) {
            t->exact(in, out);
            out[3] = in[4];
        });
        image.icc = srgb->bytes();
        return true;
    }
    case ColorMode::Lab:
        remap(image, {ColorMode::Rgb, s}, [&](const float* in, float* out) {
            const std::array<float, 4> c = pixelToRgba({ColorMode::Lab, SampleType::F32}, in);
            std::copy(c.begin(), c.end(), out);
        });
        image.icc = srgb->bytes();
        return true;
    case ColorMode::Bitmap:
    case ColorMode::Grayscale:
    case ColorMode::Duotone:
        if (image.format.sample == SampleType::F32) {
            toSample(image, SampleType::U16); // la lumière linéaire encodée en sRVB est du sGray
            image.icc.clear();
            return true;
        }
        return convertProfile(image, profileOf(image, IccSpace::Gray, "sgray"), IccProfile::builtin("sgray"), RenderingIntent::RelativeColorimetric, false, s);
    default: {
        const IccProfilePtr src = profileOf(image, IccSpace::Rgb, linearLight(image.format) ? "linear-srgb" : "srgb");
        if (convertProfile(image, src, srgb, RenderingIntent::Perceptual, true, s)) return true;
        const bool deep = image.format.sample == SampleType::F32;
        toSample(image, s);
        return deep;
    }
    }
}

FlatImage forFile(const Document& doc, FileTraits traits)
{
    FlatImage image = flatFromDocument(doc);
    if (image.px.empty()) return image;
    if (doc.color.format.mode == ColorMode::Duotone) { // les encres imprimées, en RVB sans profil
        const std::shared_ptr<const Duotone> d = doc.color.duotone;
        const bool linear = linearLight(image.format);
        remap(image, {ColorMode::Rgb, linear ? SampleType::U16 : image.format.sample}, [&](const float* in, float* out) {
            const float g = linear ? linearToSrgb(std::clamp(in[0], 0.f, 1.f)) : in[0];
            const std::array<float, 3> c = d ? d->render(g) : std::array<float, 3>{g, g, g};
            std::copy(c.begin(), c.end(), out);
            out[3] = in[1];
        });
        image.icc.clear();
    }
    if (image.format.mode == ColorMode::Indexed && !traits.palette) {
        image.format.mode = ColorMode::Rgb;
        image.table.reset();
    }
    if (image.format.mode == ColorMode::Multichannel) image.format.mode = ColorMode::Rgb;
    if (image.alpha && !traits.alpha) matteOverWhite(image);
    const ColorMode mode = image.format.mode;
    if ((mode == ColorMode::Cmyk && !traits.cmyk) || (mode == ColorMode::Lab && !traits.lab)) convertFlatToSrgb(image);
    const bool gray = image.format.colors() == 1;
    if (traits.linear) {
        if (linearLight(image.format) && image.icc.empty()) tagLinear(image);
        const IccProfilePtr src = profileOf(image, gray ? IccSpace::Gray : IccSpace::Rgb, gray ? "sgray" : "srgb");
        const IccProfilePtr dst = IccProfile::builtin(gray ? "linear-gray" : "linear-srgb");
        if (!convertProfile(image, src, dst, RenderingIntent::RelativeColorimetric, false, SampleType::F32) && image.format.sample != SampleType::F32) toSample(image, SampleType::F32);
        image.icc.clear();
        image.table.reset();
        return image;
    }
    // Un fichier à 8 bits prend des valeurs encodées : la lumière linéaire y perdrait ses ombres
    if (linearLight(image.format) && !traits.deep16) convertFlatToSrgb(image);
    if (!traits.icc) {
        convertFlatToSrgb(image);
        image.icc.clear();
    } else if (image.icc.empty()) {
        if (linearLight(image.format)) tagLinear(image);
        else if (image.format.mode == ColorMode::Rgb || image.format.mode == ColorMode::Indexed) image.icc = IccProfile::builtin("srgb")->bytes();
        else if (image.format.mode == ColorMode::Cmyk && !(doc.layerCount() == 1 && plainLayer(doc.layer(0)))) image.icc = IccProfile::builtin("coated-cmyk")->bytes(); // une composition vient de ce profil
        else if (gray) image.icc = IccProfile::builtin("dot-gain-20-compat")->bytes();
    }
    // La profondeur que le format sait garder ; les valeurs restent celles du profil
    const SampleType s = image.format.sample;
    const SampleType best = s == SampleType::F32 && traits.deep32 ? s : s != SampleType::U8 && traits.deep16 ? SampleType::U16 : SampleType::U8;
    if (best != s) {
        const int n = image.format.channels();
        remap(image, {image.format.mode, best}, [n](const float* in, float* out) { std::copy(in, in + n, out); });
    }
    return image;
}

} // namespace img

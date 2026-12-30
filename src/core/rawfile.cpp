#include "rawfile.h"
#include "cameralook.h"
#include "color.h"
#include "dngopcodes.h"
#include "jpegpixels.h"
#include "transform.h"
#include <numbers>
#include "translate.h"
#include "gps.h"
#include "parallel.h"
#include <libraw/libraw.h>

#include <cmath>
#include <cstring>
#include <numeric>

namespace img
{
bool RawCrop::valid() const
{
    return left >= 0 && top >= 0 && right <= 1 && bottom <= 1 && right > left && bottom > top && std::abs(angle) <= 45;
}

// Sur l’unique calque développé, une seule interpolation, à la profondeur native.
void cropRaw(Document& doc, const RawCrop& crop)
{
    if (!crop.valid() || crop == RawCrop{} || doc.layerCount() != 1) return;
    const int w = doc.width(), h = doc.height();
    const double cx = (crop.left + crop.right) * w / 2, cy = (crop.top + crop.bottom) * h / 2;
    const int width = std::max(1, int(std::round((crop.right - crop.left) * w)));
    const int height = std::max(1, int(std::round((crop.bottom - crop.top) * h)));
    if (!crop.angle) {
        cropDocument(doc, {int(std::round(crop.left * w)), int(std::round(crop.top * h)), width, height}, true);
        return;
    }
    const double a = crop.angle * std::numbers::pi / 180, co = std::cos(a), si = std::sin(a);
    auto layer = warpedLayer(doc.layer(0), {0, 0, width, height}, [=](double x, double y) {
        x -= width * .5;
        y -= height * .5;
        return std::pair{cx + co * x - si * y, cy + si * x + co * y};
    }, Resample::Bicubic);
    layer.background = false;
    doc.setSize(width, height);
    doc.restore({std::move(layer)}, 0);
}

bool rawSuffix(std::string_view suffix)
{
    return std::ranges::any_of(rawExtensions, [&](std::string_view x) { return x == suffix; });
}

// Les DNG et de nombreux RAW sont des TIFF. Les reconnaître avant d’ouvrir leur vignette comme image principale.
bool rawSignature(std::span<const uint8_t> bytes)
{
    if (bytes.size() < 12) return false;
    const auto* p = bytes.data();
    if (std::memcmp(p, "FUJIFILMCCD-RAW", std::min<size_t>(15, bytes.size())) == 0 || !std::memcmp(p + 4, "ftypcrx ", 8)) return true;
    const bool be = p[0] == 'M' && p[1] == 'M';
    if (!be && !(p[0] == 'I' && p[1] == 'I')) return false;
    const auto u16 = [&](size_t i) -> unsigned { return unsigned(p[i + !be]) << 8 | p[i + be]; };
    if (u16(2) == 0x55 || u16(2) == 0x4f52 || u16(2) == 0x5352) return true;
    if (u16(2) != 42) return false;
    if (!std::memcmp(p + 8, "CR\2\0", 4)) return true;
    size_t dir = (u16(be ? 4 : 6) << 16) | u16(be ? 6 : 4);
    if (dir < 8 || dir > bytes.size() - 2) return false;
    const size_t count = std::min<size_t>(u16(dir), (bytes.size() - dir - 2) / 12);
    for (size_t i = 0; i < count; ++i) {
        size_t e = dir + 2 + i * 12;
        if (u16(e) == 50706 && u16(e + 2) == 1) return true;
        if (u16(e) == 262 && u16(e + 2) == 3 && (u16(e + 8) == 32803 || u16(e + 8) == 34892)) return true;
    }
    return false;
}

namespace
{
// Table de PhotoCraft, crates/raw/src/develop.rs, GammaLut. Les valeurs d’entrée sont en lumière linéaire.
uint16_t proPhoto(float v)
{
    static const auto lut = [] {
        std::array<float, 4098> t{};
        for (size_t i = 0; i < t.size(); ++i) {
            float s = std::min(1.f, float(i) / 4096);
            t[i] = std::pow(s * s, 1.f / 1.8f) * 65535.f;
        }
        return t;
    }();
    if (!std::isfinite(v)) return 0;
    const float x = std::sqrt(std::clamp(v, 0.f, 1.f)) * 4096;
    size_t i = size_t(x);
    return uint16_t(lut[i] + (lut[i + 1] - lut[i]) * (x - float(i)) + .5f);
}

// Les noyaux bilinéaire et Malvar–He–Cutler de PhotoCraft (demosaic.rs) lisent la mosaïque
// après soustraction du noir et balance des blancs. La réflexion aux bords conserve la phase Bayer.
class Decoder : public LibRaw
{
  public:
    void interpolation(RawDemosaic method)
    {
        if (method == RawDemosaic::Ahd || imgdata.idata.filters < 1000 || imgdata.idata.colors != 3) return;
        mhc_ = method == RawDemosaic::Mhc;
        callbacks.interpolate_bayer_cb = [](void* context) { static_cast<Decoder*>(static_cast<LibRaw*>(context))->interpolate(); };
    }

    // Un photosite saturé : ses voisins des autres couleurs, ramenés par la balance des blancs au-dessus de lui, disent de
    // combien il a manqué (PhotoCraft #16532). Sans aucun photosite saturé, le développement reste celui de LibRaw.
    void rebuildHighlights(RawDemosaic method)
    {
        const unsigned mosaic = imgdata.idata.filters;
        if (method == RawDemosaic::Mhc || (mosaic < 1000 && mosaic != LIBRAW_XTRANS) || imgdata.idata.colors != 3) return;
        stated_ = imgdata.color.maximum > imgdata.color.black ? imgdata.color.maximum - imgdata.color.black : 0;
        callbacks.pre_scalecolors_cb = [](void* context) { static_cast<Decoder*>(static_cast<LibRaw*>(context))->beforeBalance(); };
        callbacks.pre_interpolate_cb = [](void* context) { static_cast<Decoder*>(static_cast<LibRaw*>(context))->rebuild(); };
    }
    // Le blanc du fichier dans les valeurs développées : plus haut que 1 quand elles ont gardé de la place au-dessus de lui
    float headroom() const { return headroom_; }

    // Les corrections écrites dans un DNG : les niveaux avant la balance des blancs, la distorsion une fois les couleurs
    // retrouvées, dans l'espace de l'appareil
    void corrections(std::span<const uint8_t> file)
    {
        if (!imgdata.idata.dng_version) return;
        const auto lists = dngOpcodeLists(file); // LibRaw ne les donne que depuis la 0.22
        for (size_t i = 0; i < lists.size(); ++i)
            if (!lists[i].empty()) readDngOpcodes(lists[i], i == 2, fixes_);
        if (fixes_.levels()) callbacks.pre_scalecolors_cb = [](void* context) { static_cast<Decoder*>(static_cast<LibRaw*>(context))->beforeBalance(); };
        if (!fixes_.warps.empty()) callbacks.post_interpolate_cb = [](void* context) { static_cast<Decoder*>(static_cast<LibRaw*>(context))->straighten(); };
    }

  private:
    bool mhc_ = false;
    DngCorrections fixes_;
    static constexpr float kClip = 0.99f; // de PhotoCraft
    unsigned stated_ = 0;                 // le blanc annoncé, avant que LibRaw l'ajuste à l'image
    float headroom_ = 1;
    std::vector<uint8_t> clipped_; // 1 : photosite saturé, avant toute correction ; vide : aucun
    // Un pixel par pixel du capteur : ni image réduite, ni capteur tourné
    bool whole() const { return imgdata.sizes.width == imgdata.sizes.iwidth && imgdata.sizes.height == imgdata.sizes.iheight; }
    int channel(int y, int x)
    {
        const int c = COLOR(y, x);
        return c == 3 ? 1 : c;
    }
    void beforeBalance()
    {
        findClipped();
        if (fixes_.levels()) levels();
        // Le plus grand facteur de la balance vaut alors 1 au lieu du plus petit : rien ne dépasse
        if (!clipped_.empty()) imgdata.params.highlight = 1;
    }
    void findClipped()
    {
        const auto w = static_cast<size_t>(imgdata.sizes.width), h = static_cast<size_t>(imgdata.sizes.height);
        const unsigned white = imgdata.color.maximum;
        if (!stated_ || !white || !whole()) return;
        const auto from = static_cast<unsigned>(std::ceil(kClip * static_cast<float>(white)));
        std::vector<uint8_t> mask(w * h);
        const unsigned under = 2 * from > white ? 2 * from - white : 0;
        std::vector<size_t> high(h), top(h), next(h);
        parallelFor(h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) {
                const unsigned v = imgdata.image[y * w + x][COLOR(static_cast<int>(y), static_cast<int>(x))];
                if (v < from) {
                    next[y] += v >= under;
                    continue;
                }
                mask[y * w + x] = 1;
                ++high[y];
                top[y] += v >= white;
            }
        });
        const auto sum = [](const std::vector<size_t>& rows) { return std::accumulate(rows.begin(), rows.end(), size_t{0}); };
        const size_t count = sum(high), many = std::max<size_t>(100, w * h / 10000);
        // LibRaw ramène le blanc au plus haut de l'image : c'est une saturation si beaucoup de photosites s'y arrêtent, ou
        // s'entassent juste dessous sans rien de comparable plus bas (le capteur les sature à quelques niveaux près)
        const bool lowered = static_cast<double>(white) < kClip * static_cast<double>(stated_);
        if (!count || (lowered && sum(top) < many && (count < many || count < 4 * sum(next)))) return;
        clipped_ = std::move(mask);
    }
    // La couleur manquante d'après la moyenne des deux autres autour, plus l'écart moyen entre elles relevé près des zones
    // saturées. Là où tout est saturé : le blanc.
    void rebuild()
    {
        const int w = imgdata.sizes.width, h = imgdata.sizes.height;
        if (clipped_.empty() || !whole()) return;
        const auto at = [w](int y, int x) { return static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x); };
        const float least = *std::min_element(imgdata.color.pre_mul, imgdata.color.pre_mul + 3);
        if (!(least > 0)) return;
        headroom_ *= 1 / least;
        // Les trois moyennes de 3 × 3, par leur racine cubique ; full : tout y est saturé, some : une partie
        struct Around {
            std::array<float, 3> mean{};
            bool full = true, some = false; // « near » est une macro des en-têtes de Windows
        };
        const auto around = [&](int y, int x) {
            Around a;
            std::array<int, 3> n{};
            for (int j = std::max(0, y - 1); j <= std::min(h - 1, y + 1); ++j)
                for (int i = std::max(0, x - 1); i <= std::min(w - 1, x + 1); ++i) {
                    const auto c = static_cast<size_t>(channel(j, i));
                    a.mean[c] += imgdata.image[at(j, i)][c];
                    ++n[c];
                    (clipped_[at(j, i)] ? a.some : a.full) = clipped_[at(j, i)] != 0;
                }
            for (size_t c = 0; c < 3; ++c) a.mean[c] = std::cbrt(a.mean[c] / static_cast<float>(std::max(n[c], 1)));
            return a;
        };
        const auto others = [](const Around& a, int c) {
            const float m = (a.mean[static_cast<size_t>((c + 1) % 3)] + a.mean[static_cast<size_t>((c + 2) % 3)]) / 2;
            return m * m * m;
        };
        // L'écart de chaque couleur, à deux ou trois photosites d'une zone saturée
        struct Sum {
            std::array<double, 3> gap{};
            std::array<size_t, 3> n{};
        };
        std::vector<Sum> rows(static_cast<size_t>(h));
        parallelFor(static_cast<size_t>(h), [&](size_t row) {
            const int y = static_cast<int>(row);
            for (int x = 0; x < w; ++x) {
                const int c = channel(y, x);
                const float v = imgdata.image[at(y, x)][c];
                if (clipped_[at(y, x)] || v < 0.2f * 65535 * imgdata.color.pre_mul[c]) continue;
                bool close = false;
                for (int j = std::max(0, y - 3); j <= std::min(h - 1, y + 3) && !close; ++j)
                    close = std::memchr(&clipped_[at(j, std::max(0, x - 3))], 1, static_cast<size_t>(std::min(w - 1, x + 3) - std::max(0, x - 3) + 1)) != nullptr;
                if (!close) continue;
                const Around a = around(y, x);
                if (a.some) continue;
                rows[row].gap[static_cast<size_t>(c)] += v - others(a, c);
                ++rows[row].n[static_cast<size_t>(c)];
            }
        });
        std::array<float, 3> gap{};
        for (size_t c = 0; c < 3; ++c) {
            double sum = 0;
            size_t n = 0;
            for (const Sum& r : rows) sum += r.gap[c], n += r.n[c];
            if (n) gap[c] = static_cast<float>(sum / static_cast<double>(n));
        }
        std::vector<ushort> made(static_cast<size_t>(w) * static_cast<size_t>(h));
        parallelFor(static_cast<size_t>(h), [&](size_t row) {
            const int y = static_cast<int>(row);
            for (int x = 0; x < w; ++x) {
                if (!clipped_[at(y, x)]) continue;
                const int c = channel(y, x);
                const Around a = around(y, x);
                const float v = imgdata.image[at(y, x)][c];
                made[at(y, x)] = static_cast<ushort>(std::clamp(a.full ? v / imgdata.color.pre_mul[c] : std::max(v, others(a, c) + gap[static_cast<size_t>(c)]), 0.f, 65535.f) + .5f);
            }
        });
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                if (clipped_[at(y, x)]) imgdata.image[at(y, x)][channel(y, x)] = made[at(y, x)];
    }
    void levels()
    {
        const auto w = static_cast<size_t>(imgdata.sizes.width), h = static_cast<size_t>(imgdata.sizes.height);
        const unsigned white = imgdata.color.maximum;
        if (!whole() || !white || white > 65535) return;
        // Le blanc monte au plus haut des 16 bits, pour ne pas perdre de finesse
        const unsigned fine = 65535 / white;
        imgdata.color.maximum = white * fine;
        const bool mosaic = imgdata.idata.filters != 0;
        const auto corrected = [&](size_t x, size_t y, int c) {
            return dngLevel(fixes_, static_cast<float>(imgdata.image[y * w + x][c]) / static_cast<float>(white), x, y, mosaic ? 0 : static_cast<size_t>(c), w, h);
        };
        float room = 1; // des photosites saturés gardent ce qu'un gain d'ombrage met au-dessus du blanc
        if (!clipped_.empty()) {
            std::vector<float> most(h, 1.f);
            parallelFor(h, [&](size_t y) {
                for (size_t x = 0; x < w; ++x) most[y] = std::max(most[y], corrected(x, y, COLOR(static_cast<int>(y), static_cast<int>(x))));
            });
            room = std::clamp(*std::ranges::max_element(most), 1.f, 4.f);
            headroom_ *= room;
        }
        parallelFor(h, [&](size_t y) {
            for (size_t x = 0; x < w; ++x) {
                ushort* px = imgdata.image[y * w + x];
                const int own = mosaic ? COLOR(static_cast<int>(y), static_cast<int>(x)) : -1;
                for (int c = 0; c < 4; ++c) {
                    if (own >= 0 ? c != own : c >= imgdata.idata.colors) continue;
                    px[c] = static_cast<ushort>(std::clamp(corrected(x, y, c) / room * static_cast<float>(white * fine) + 0.5f, 0.f, 65535.f));
                }
            }
        });
    }
    void straighten()
    {
        const auto w = static_cast<size_t>(imgdata.sizes.width), h = static_cast<size_t>(imgdata.sizes.height);
        if (!whole()) return;
        std::vector<std::array<uint16_t, 4>> pixels(w * h);
        std::memcpy(pixels.data(), imgdata.image, w * h * 8);
        for (const DngWarp& warp : fixes_.warps) warpDng(warp, pixels, w, h, static_cast<size_t>(std::clamp(imgdata.idata.colors, 1, 4)));
        std::memcpy(imgdata.image, pixels.data(), w * h * 8);
    }
    void interpolate()
    {
        const int w = imgdata.sizes.width, h = imgdata.sizes.height;
        if (w < 4 || h < 4 || w != imgdata.sizes.iwidth || h != imgdata.sizes.iheight) {
            lin_interpolate();
            return;
        }
        auto channel = [&](int y, int x) {
            int c = COLOR(y, x);
            return c == 3 ? 1 : c;
        };
        if (channel(0, 0) + channel(0, 1) + channel(1, 0) + channel(1, 1) != 4 || (channel(0, 0) == 1) == (channel(0, 1) == 1)) {
            lin_interpolate();
            return;
        }
        std::vector<float> d(size_t(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                size_t i = size_t(y) * w + x;
                d[i] = imgdata.image[i][channel(y, x)] / 65535.f;
            }
        auto mirror = [](int x, int n) { return x < 0 ? -x : x >= n ? 2 * n - x - 2 : x; };
        parallelFor(size_t(h), [&](size_t row) {
            int y = int(row);
            for (int x = 0; x < w; ++x) {
                auto at = [&](int dx, int dy) { return d[size_t(mirror(y + dy, h)) * w + mirror(x + dx, w)]; };
                float v = at(0, 0), a = at(-1, 0) + at(1, 0), b = at(0, -1) + at(0, 1);
                float diag = at(-1, -1) + at(1, -1) + at(-1, 1) + at(1, 1);
                float a2 = at(-2, 0) + at(2, 0), b2 = at(0, -2) + at(0, 2);
                int own = channel(y, x);
                float rgb[3] = {};
                rgb[own] = v;
                if (own == 1) {
                    int hc = channel(y, x ^ 1);
                    if (hc != 0 && hc != 2) continue;
                    rgb[hc] = a * .5f + (mhc_ ? .625f * v - .125f * (diag + a2) + .0625f * b2 : 0);
                    rgb[2 - hc] = b * .5f + (mhc_ ? .625f * v - .125f * (diag + b2) + .0625f * a2 : 0);
                } else {
                    rgb[1] = (a + b) * .25f + (mhc_ ? .5f * v - .125f * (a2 + b2) : 0);
                    rgb[2 - own] = diag * .25f + (mhc_ ? .75f * v - .1875f * (a2 + b2) : 0);
                }
                for (int k = 0; k < 3; ++k)
                    imgdata.image[row * w + x][k] = uint16_t(std::clamp(rgb[k], 0.f, 1.f) * 65535.f + .5f);
            }
        });
    }
};

// Le JPEG que l'appareil a mis dans le fichier, à l'endroit et en sRVB, pour y caler le rendu
std::optional<CameraLook> cameraLookOf(LibRaw& decoder, int w, int h, const std::function<Rgb3(int, int)>& photo)
{
    if (decoder.unpack_thumb() != LIBRAW_SUCCESS) return std::nullopt;
    const auto& thumb = decoder.imgdata.thumbnail;
    if (thumb.tformat != LIBRAW_THUMBNAIL_JPEG || !thumb.thumb) return std::nullopt;
    const std::span bytes(reinterpret_cast<const uint8_t*>(thumb.thumb), size_t(thumb.tlength));
    SmallJpeg jpeg;
    if (!decodeSmallJpeg(bytes, 512, jpeg)) return std::nullopt;
    // Les boîtiers en Adobe RVB n'écrivent pas de profil dans ce JPEG : l'EXIF du RAW le dit
    IccProfilePtr profile = !jpeg.icc.empty() ? IccProfile::parse(jpeg.icc) : decoder.imgdata.color.ExifColorSpace == LIBRAW_COLORSPACE_AdobeRGB ? IccProfile::builtin("adobe-rgb-compat") : nullptr;
    if (!jpeg.icc.empty() && (!profile || profile->space() != IccSpace::Rgb)) return std::nullopt;
    const auto srgb = IccProfile::builtin("srgb");
    const auto convert = profile && !sameColors(profile, srgb) ? ColorTransform::make(profile, srgb) : nullptr;
    FlatImage image;
    if (!image.allocate(jpeg.width, jpeg.height, {ColorMode::Rgb, SampleType::U8})) return std::nullopt;
    parallelFor(size_t(jpeg.height), [&](size_t y) {
        for (size_t i = y * size_t(jpeg.width), end = i + size_t(jpeg.width); i < end; ++i) {
            uint8_t* to = image.at(i);
            std::copy_n(jpeg.rgb.data() + i * 3, 3, to);
            to[3] = 255;
            if (!convert) continue;
            const float in[3] = {to[0] / 255.f, to[1] / 255.f, to[2] / 255.f};
            float out[3];
            convert->fast(in, out);
            for (int c = 0; c < 3; ++c) writeSample(to, SampleType::U8, c, out[c]);
        }
    });
    // Sans orientation à lui, il est tourné comme le capteur, sauf s'il a déjà la forme de la photo
    int turn = readCameraInfo(metadataBlocks(bytes).exif.data(), metadataBlocks(bytes).exif.size()).orientation;
    const int flip = decoder.imgdata.sizes.flip;
    if (turn <= 1 && (flip == 3 || ((flip == 5 || flip == 6) && (jpeg.width > jpeg.height) != (w > h)))) turn = flip == 5 ? 8 : flip;
    if (turn > 1) image.turnUpright(turn);
    std::vector<uint8_t> rgb(image.pixels() * 3);
    for (size_t i = 0; i < image.pixels(); ++i) std::copy_n(image.at(i), 3, rgb.data() + i * 3);
    return fitCameraLook(w, h, photo, {image.width, image.height, rgb});
}
} // namespace

CameraInfo rawCameraInfo(std::span<const uint8_t> bytes)
{
    auto info = readCameraInfo(bytes.data(), bytes.size());
    auto decoder = std::make_unique<LibRaw>();
    if (bytes.size() >= 16 && !decoder->open_buffer(const_cast<uint8_t*>(bytes.data()),bytes.size())) {
        const auto& data = decoder->imgdata;
        if (info.make.empty()) info.make = data.idata.make;
        if (info.model.empty()) info.model = data.idata.model;
        if (info.lensMake.empty()) info.lensMake = data.lens.LensMake;
        if (info.lensModel.empty()) info.lensModel = data.lens.Lens;
        if (!info.focal) info.focal = data.other.focal_len;
        if (!info.fNumber) info.fNumber = data.other.aperture;
    }
    return info;
}

bool decodeRaw(std::span<const uint8_t> bytes, FlatImage& out, RawDemosaic method, std::string& error, CameraInfo* info, bool* cameraLook, RawFailure* failure, RawCurve* curve)
{
    if (failure) *failure = RawFailure::None;
    if (curve) curve->reset();
    auto fail = [&](int rc) {
        if (failure)
            *failure = rc == LIBRAW_FILE_UNSUPPORTED || rc == LIBRAW_NOT_IMPLEMENTED                         ? RawFailure::Unsupported
                       : rc == LIBRAW_DATA_ERROR || rc == LIBRAW_IO_ERROR || rc == LIBRAW_UNSPECIFIED_ERROR ? RawFailure::Damaged
                                                                                                             : RawFailure::Other;
        cancellationPoint(); // arrêté à la demande
        error = arg(translate("core", "Lecture RAW impossible (%1)."), libraw_strerror(rc));
        return false;
    };
    if (bytes.size() < 16 || bytes.size() > size_t{2} * 1024 * 1024 * 1024) return fail(LIBRAW_IO_ERROR);
    auto decoder = std::make_unique<Decoder>();
    auto& data = decoder->imgdata;
    decoder->set_progress_handler([](void* stop, enum LibRaw_progress, int, int) { return int(stop && *static_cast<const std::atomic<bool>*>(stop)); },
                                  const_cast<std::atomic<bool>*>(detail::cancelFlag));
    int rc = decoder->open_buffer(const_cast<uint8_t*>(bytes.data()), bytes.size());
    if (rc) return fail(rc);
    if (!data.idata.raw_count) return fail(LIBRAW_FILE_UNSUPPORTED);
    if (uint64_t(data.sizes.raw_width) * data.sizes.raw_height > 256ull * 1024 * 1024) return fail(LIBRAW_TOO_BIG);
    if (info) {
        info->make = data.idata.make;
        info->model = data.idata.model;
        info->focal = data.other.focal_len;
        info->exposureTime = data.other.shutter;
        info->fNumber = data.other.aperture;
        info->iso = data.other.iso_speed;
    }
    auto& p = data.params;
    p.use_camera_wb = 1;
    p.output_bps = 16;
    p.output_color = 4; // ProPhoto, sans courbe jusqu'au codage final
    p.gamm[0] = p.gamm[1] = 1;
    p.no_auto_bright = 1;
    p.user_qual = method == RawDemosaic::Bilinear ? 0 : 3;
    decoder->interpolation(method);
    if ((rc = decoder->unpack()) != 0) return fail(rc);
    cancellationPoint();
    decoder->corrections(bytes);
    decoder->rebuildHighlights(method);
    if ((rc = decoder->dcraw_process()) != 0) return fail(rc);
    std::unique_ptr<libraw_processed_image_t, decltype(&LibRaw::dcraw_clear_mem)> image(decoder->dcraw_make_mem_image(&rc), LibRaw::dcraw_clear_mem);
    if (!image || rc) return fail(rc ? rc : LIBRAW_IO_ERROR);
    const int w = image->width, h = image->height, n = image->colors;
    if (image->type != LIBRAW_IMAGE_BITMAP || image->bits != 16 || (n != 1 && n != 3) || uint64_t(w) * h * n * 2 > image->data_size)
        return fail(LIBRAW_DATA_ERROR);
    FlatImage result;
    if (!result.allocate(w, h, {ColorMode::Rgb, SampleType::U16})) return fail(LIBRAW_TOO_BIG);
    result.icc = IccProfile::builtin("prophoto-compat")->bytes();
    float gain = 1;
    const float base = data.color.dng_levels.baseline_exposure;
    if (data.idata.dng_version && std::isfinite(base) && std::abs(base) <= 10) gain = std::exp2(base);
    gain *= decoder->headroom();
    std::optional<CameraLook> look;
    if (cameraLook && *cameraLook) {
        if (n == 3)
            look = cameraLookOf(*decoder, w, h, [&](int x, int y) {
                uint16_t v[3];
                std::memcpy(v, image->data + (size_t(y) * size_t(w) + size_t(x)) * 6, 6);
                return Rgb3{v[0] * (gain / 65535.), v[1] * (gain / 65535.), v[2] * (gain / 65535.)};
            });
        *cameraLook = look.has_value();
        if (look && curve) *curve = std::make_shared<const ToneKnots>(look->knots);
    }
    parallelFor(size_t(h), [&](size_t y) {
        for (int x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            uint16_t samples[3] = {}, rgba[4] = {0, 0, 0, 65535};
            std::memcpy(samples, image->data + i * n * 2, size_t(n) * 2);
            if (look) {
                const Rgb3 c = look->apply({samples[0] * (gain / 65535.), samples[1] * (gain / 65535.), samples[2] * (gain / 65535.)});
                for (size_t k = 0; k < 3; ++k) rgba[k] = proPhoto(float(c[k]));
                std::memcpy(result.at(i), rgba, 8);
                continue;
            }
            for (int c = 0; c < 3; ++c)
                rgba[c] = proPhoto(samples[n == 1 ? 0 : c] * (gain / 65535.f));
            std::memcpy(result.at(i), rgba, 8);
        }
    });
    out = std::move(result);
    return true;
}
} // namespace img

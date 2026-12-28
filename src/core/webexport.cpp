#include "webexport.h"
#include "colormode.h"
#include "number.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <unordered_map>

namespace img::web {

namespace {


// Table inverse de la palette, remplie à la demande : chaque case de 4 × 4 × 4 niveaux (6 bits par couche) prend
// l'entrée la plus proche de son centre (InverseMap de PhotoCraft) ; l'entrée transparente n'est jamais rendue
struct InverseMap {
    const std::vector<Rgb8>& pal;
    int t;
    std::vector<uint16_t> lut;
    InverseMap(const std::vector<Rgb8>& p, int transparent) : pal(p), t(transparent), lut(size_t(1) << 18, 0xffff) {}
    int get(const std::array<float, 3>& c)
    {
        std::array<size_t, 3> q{};
        for (int k = 0; k < 3; ++k) q[static_cast<size_t>(k)] = static_cast<size_t>(std::lround(std::clamp(c[static_cast<size_t>(k)], 0.f, 1.f) * 255.f)) >> 2;
        const size_t key = q[0] << 12 | q[1] << 6 | q[2];
        if (lut[key] != 0xffff) return lut[key];
        float best = 3e38f;
        int at = 0;
        for (size_t i = 0; i < pal.size(); ++i) {
            if (static_cast<int>(i) == t) continue;
            float d = 0;
            for (size_t k = 0; k < 3; ++k) {
                const float e = static_cast<float>(q[k] * 4 + 2) - pal[i][k];
                d += e * e;
            }
            if (d < best) best = d, at = static_cast<int>(i);
        }
        lut[key] = static_cast<uint16_t>(at);
        return at;
    }
};

// Bruit de tramage de PhotoCraft (hash01), de 0 à 1
float hash01(size_t x, size_t y)
{
    uint32_t h = static_cast<uint32_t>(x) * 0x8da6b343u ^ static_cast<uint32_t>(y) * 0xd8163841u ^ 0x2545f491u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return static_cast<float>(h & 0xffff) / 65535.f;
}

// Réduction ligne par ligne (quantize_band de PhotoCraft) : diffusion de Floyd-Steinberg, matrice de Bayer 8 × 8 ou
// bruit ; les pixels d'alpha sous ½ prennent l'entrée t
std::vector<uint8_t> quantizeRows(std::vector<RgbaF>& px, size_t w, const std::vector<Rgb8>& pal, DitherKind dither, float amount, int t)
{
    const size_t h = w ? px.size() / w : 0;
    InverseMap map(pal, t);
    std::vector<uint8_t> idx(px.size(), 0);
    const size_t opaque = pal.size() - (t >= 0 ? 1 : 0);
    const float a = std::clamp(amount, 0.f, 1.f);
    const float spread = std::min(1.f / std::max(std::cbrt(static_cast<float>(opaque)), 1.f), 0.5f) * a;
    std::vector<std::array<float, 3>> cur(dither == DitherKind::Diffusion ? w + 2 : 0, {0, 0, 0}), next = cur;
    for (size_t y = 0; y < h; ++y) {
        if (dither == DitherKind::Diffusion) {
            std::swap(cur, next);
            std::fill(next.begin(), next.end(), std::array<float, 3>{0, 0, 0});
        }
        for (size_t x = 0; x < w; ++x) {
            const size_t i = y * w + x;
            const RgbaF& p = px[i];
            if (p[3] < 0.5f && t >= 0) {
                idx[i] = static_cast<uint8_t>(t);
                continue;
            }
            std::array<float, 3> c{p[0], p[1], p[2]};
            switch (dither) {
            case DitherKind::None: break;
            case DitherKind::Diffusion:
                for (size_t k = 0; k < 3; ++k) c[k] += cur[x + 1][k];
                break;
            case DitherKind::Pattern: {
                const float d = bayer8(static_cast<int>(x), static_cast<int>(y)) * spread;
                for (float& v : c) v += d;
                break;
            }
            case DitherKind::Noise: {
                const float d = (hash01(x, y) - 0.5f) * spread;
                for (float& v : c) v += d;
                break;
            }
            }
            for (float& v : c) v = std::clamp(v, 0.f, 1.f);
            const int k = map.get(c);
            idx[i] = static_cast<uint8_t>(k);
            if (dither == DitherKind::Diffusion) {
                for (size_t q = 0; q < 3; ++q) {
                    const float d = (c[q] - pal[static_cast<size_t>(k)][q] / 255.f) * a;
                    cur[x + 2][q] += d * 7.f / 16.f;
                    next[x][q] += d * 3.f / 16.f;
                    next[x + 1][q] += d * 5.f / 16.f;
                    next[x + 2][q] += d / 16.f;
                }
            }
        }
    }
    return idx;
}

// Tramage de la transparence (GIF, PNG-8) : l'alpha passe à 0 ou 1 par seuil à ½, motif, bruit ou diffusion
void ditherAlpha(std::vector<RgbaF>& px, size_t w, DitherKind kind, float amount)
{
    const size_t h = w ? px.size() / w : 0;
    std::vector<float> cur(w + 2, 0), next(w + 2, 0);
    for (size_t y = 0; y < h; ++y) {
        std::swap(cur, next);
        std::fill(next.begin(), next.end(), 0.f);
        for (size_t x = 0; x < w; ++x) {
            float& alpha = px[y * w + x][3];
            if (alpha <= 0 || alpha >= 1) continue;
            float v = alpha;
            if (kind == DitherKind::Pattern) v += bayer8(static_cast<int>(x), static_cast<int>(y));
            else if (kind == DitherKind::Noise) v += hash01(x, y) - 0.5f;
            else if (kind == DitherKind::Diffusion) v += cur[x + 1];
            const float out = v >= 0.5f ? 1.f : 0.f;
            if (kind == DitherKind::Diffusion) {
                const float d = (v - out) * std::clamp(amount, 0.f, 1.f);
                cur[x + 2] += d * 7.f / 16.f;
                next[x] += d * 3.f / 16.f;
                next[x + 1] += d * 5.f / 16.f;
                next[x + 2] += d / 16.f;
            }
            // Gardé opaque : le cache s'y mêle d'après l'alpha d'origine, comme sans tramage
            if (out == 0) alpha = 0;
        }
    }
}

void put32(std::vector<uint8_t>& v, uint32_t x)
{
    for (int k = 24; k >= 0; k -= 8) v.push_back(static_cast<uint8_t>(x >> k));
}

struct PngWriter {
    std::vector<uint8_t> out{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    void chunk(const char* type, const std::vector<uint8_t>& data)
    {
        put32(out, static_cast<uint32_t>(data.size()));
        const size_t from = out.size();
        out.insert(out.end(), type, type + 4);
        out.insert(out.end(), data.begin(), data.end());
        put32(out, static_cast<uint32_t>(crc32(0, out.data() + from, static_cast<uInt>(out.size() - from))));
    }
    static std::vector<uint8_t> pack(const std::vector<uint8_t>& raw)
    {
        uLongf len = compressBound(static_cast<uLong>(raw.size()));
        std::vector<uint8_t> z(len);
        compress2(z.data(), &len, raw.data(), static_cast<uLong>(raw.size()), 9);
        z.resize(len);
        return z;
    }
};

uint8_t paeth(int a, int b, int c)
{
    const int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return static_cast<uint8_t>(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}

// Lignes filtrées d'une image (ou d'une passe Adam7) : pour chaque ligne, le filtre qui donne la plus petite somme
// absolue (heuristique habituelle) ; bpp : octets par pixel (1 pour les profondeurs de moins de 8 bits)
void filterRows(std::vector<uint8_t>& raw, const std::vector<std::vector<uint8_t>>& rows, size_t bpp)
{
    std::vector<uint8_t> prev, best, trial;
    for (const std::vector<uint8_t>& line : rows) {
        if (prev.size() != line.size()) prev.assign(line.size(), 0);
        long bestSum = -1;
        uint8_t bestType = 0;
        for (uint8_t type = 0; type < 5; ++type) {
            trial.resize(line.size());
            long sum = 0;
            for (size_t i = 0; i < line.size(); ++i) {
                const int a = i >= bpp ? line[i - bpp] : 0, b = prev[i], c = i >= bpp ? prev[i - bpp] : 0;
                int pred = 0;
                switch (type) {
                case 1: pred = a; break;
                case 2: pred = b; break;
                case 3: pred = (a + b) / 2; break;
                case 4: pred = paeth(a, b, c); break;
                default: break;
                }
                trial[i] = static_cast<uint8_t>(line[i] - pred);
                sum += trial[i] < 128 ? trial[i] : 256 - trial[i];
            }
            if (bestSum < 0 || sum < bestSum) bestSum = sum, bestType = type, best = trial;
        }
        raw.push_back(bestType);
        raw.insert(raw.end(), best.begin(), best.end());
        prev = line;
    }
}

// Données IDAT : pixels (samples par pixel de bits bits), entrelacés Adam7 ou non
std::vector<uint8_t> imageData(int w, int h, int samples, int bits, const std::vector<uint8_t>& data, bool interlaced)
{
    const auto line = [&](int y, int x0, int dx) {
        std::vector<uint8_t> out;
        if (bits == 8) {
            for (int x = x0; x < w; x += dx) {
                const size_t at = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * static_cast<size_t>(samples);
                out.insert(out.end(), data.begin() + static_cast<std::ptrdiff_t>(at), data.begin() + static_cast<std::ptrdiff_t>(at) + samples);
            }
            return out;
        }
        int acc = 0, n = 0;
        for (int x = x0; x < w; x += dx) {
            acc = acc << bits | data[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)];
            n += bits;
            if (n == 8) out.push_back(static_cast<uint8_t>(acc)), acc = 0, n = 0;
        }
        if (n) out.push_back(static_cast<uint8_t>(acc << (8 - n)));
        return out;
    };
    const size_t bpp = bits == 8 ? static_cast<size_t>(samples) : 1;
    std::vector<uint8_t> raw;
    if (!interlaced) {
        std::vector<std::vector<uint8_t>> rows;
        for (int y = 0; y < h; ++y) rows.push_back(line(y, 0, 1));
        filterRows(raw, rows, bpp);
        return raw;
    }
    static constexpr int pass[7][4] = {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}};
    for (const auto& p : pass) {
        if (p[0] >= w || p[1] >= h) continue;
        std::vector<std::vector<uint8_t>> rows;
        for (int y = p[1]; y < h; y += p[3]) rows.push_back(line(y, p[0], p[2]));
        filterRows(raw, rows, bpp);
    }
    return raw;
}

void addExtras(PngWriter& png, const PngExtras& e)
{
    if (!e.icc.empty()) {
        std::vector<uint8_t> icc{'i', 'c', 'c', 0, 0};
        const std::vector<uint8_t> z = PngWriter::pack(e.icc);
        icc.insert(icc.end(), z.begin(), z.end());
        png.chunk("iCCP", icc);
    }
    if (e.dpi > 0) {
        std::vector<uint8_t> phys;
        for (int k = 0; k < 2; ++k) put32(phys, static_cast<uint32_t>(std::lround(e.dpi / 0.0254)));
        phys.push_back(1);
        png.chunk("pHYs", phys);
    }
}

void addXmp(PngWriter& png, const PngExtras& e)
{
    if (!e.exif.empty()) png.chunk("eXIf", e.exif);
    if (e.xmp.empty()) return;
    const std::string key = "XML:com.adobe.xmp";
    std::vector<uint8_t> t(key.begin(), key.end());
    t.insert(t.end(), {0, 0, 0, 0, 0});
    t.insert(t.end(), e.xmp.begin(), e.xmp.end());
    png.chunk("iTXt", t);
}

} // namespace

const std::vector<std::string>& presetNames()
{
    static const std::vector<std::string> names{"GIF 128 Dithered", "GIF 128 No Dither", "GIF 32 Dithered", "GIF 32 No Dither",
                                                "GIF 64 Dithered",  "GIF 64 No Dither",  "GIF Restrictive", "JPEG High",
                                                "JPEG Low",         "JPEG Medium",       "PNG-24",          "PNG-8 128 Dithered"};
    return names;
}

std::optional<Settings> preset(const std::string& name)
{
    const Settings d;
    const auto gif = [&](int colors, bool dither) {
        Settings s;
        s.format = Format::Gif;
        s.colors = colors;
        s.dither = dither ? DitherKind::Diffusion : DitherKind::None;
        return s;
    };
    const auto jpeg = [&](int q) {
        Settings s;
        s.format = Format::Jpeg;
        s.quality = q;
        return s;
    };
    if (name == "GIF 128 Dithered") return gif(128, true);
    if (name == "GIF 128 No Dither") return gif(128, false);
    if (name == "GIF 32 Dithered") return gif(32, true);
    if (name == "GIF 32 No Dither") return gif(32, false);
    if (name == "GIF 64 Dithered") return gif(64, true);
    if (name == "GIF 64 No Dither") return gif(64, false);
    if (name == "GIF Restrictive") {
        Settings s = gif(256, true);
        s.table = Table::Restrictive;
        return s;
    }
    if (name == "JPEG High") return jpeg(60);
    if (name == "JPEG Low") return jpeg(10);
    if (name == "JPEG Medium") return jpeg(30);
    if (name == "JPEG Maximum") return jpeg(100);
    if (name == "JPEG Very High") return jpeg(80);
    if (name == "PNG-24") return d;
    if (name == "PNG-8 128 Dithered") {
        Settings s;
        s.format = Format::Png8;
        s.colors = 128;
        return s;
    }
    return std::nullopt;
}

bool indexed(Format f) { return f == Format::Gif || f == Format::Png8; }

const char* extension(Format f)
{
    switch (f) {
    case Format::Gif: return "gif";
    case Format::Png8:
    case Format::Png24: return "png";
    case Format::Jpeg: return "jpg";
    case Format::Webp: return "webp";
    case Format::Wbmp: return "wbmp";
    }
    return "png";
}

std::optional<Indexed> keepEntries(const uint8_t* px, int w, int h, size_t stride, const DocumentColor& color, int x0, int y0)
{
    if (color.format.mode != ColorMode::Indexed || !color.table || color.table->colors.empty() || color.table->colors.size() > 256 || w < 1 || h < 1) return std::nullopt;
    Indexed out;
    out.palette = color.table->colors;
    out.transparent = color.table->transparent;
    // Une entrée transparente au-delà de la table a sa place dans le fichier
    if (out.transparent >= static_cast<int>(out.palette.size())) out.palette.resize(static_cast<size_t>(out.transparent) + 1);
    if (out.palette.size() > 256) return std::nullopt;
    const auto add = [&](const Rgb8& c) {
        if (out.palette.size() >= 256) return -1;
        out.palette.push_back(c);
        return static_cast<int>(out.palette.size()) - 1;
    };
    constexpr Rgb8 white{255, 255, 255};
    std::unordered_map<uint32_t, int> nearest;
    out.indices.resize(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = px + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
            int entry = -1;
            if (p[3] < 128) {
                if (out.transparent < 0) out.transparent = add(out.palette.front());
                entry = out.transparent;
            } else {
                const Rgb8 c{p[0], p[1], p[2]};
                if (const auto known = knownEntry(color, x + x0, y + y0, c); known && *known != out.transparent && *known < static_cast<int>(out.palette.size())) entry = *known;
                else if (const auto [it, fresh] = nearest.try_emplace(static_cast<uint32_t>(c[0] << 16 | c[1] << 8 | c[2]), -1); !fresh) entry = it->second;
                else {
                    int best = 1 << 30;
                    for (size_t k = 0; k < out.palette.size(); ++k) {
                        if (static_cast<int>(k) == out.transparent) continue;
                        int d = 0;
                        for (size_t j = 0; j < 3; ++j) d += (out.palette[k][j] - c[j]) * (out.palette[k][j] - c[j]);
                        if (d < best) best = d, entry = static_cast<int>(k);
                    }
                    if (best && c == white) entry = add(white);
                    it->second = entry;
                }
            }
            if (entry < 0) return std::nullopt;
            out.indices[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = static_cast<uint8_t>(entry);
        }
    out.table = out.palette;
    return out;
}

// GIF avec perte (lossy_runs de PhotoCraft) : sur chaque ligne, un pixel dont la couleur est à moins de lossy de celle de la suite
// en cours en prend l'entrée, et la compression trouve des répétitions plus longues. Chaque pixel se compare à la couleur même
// de la suite : l'écart ne s'accumule pas. L'entrée transparente ne commence ni ne prolonge une suite
static void lossyRuns(std::vector<uint8_t>& indices, size_t w, const std::vector<Rgb8>& pal, int transparent, int lossy)
{
    if (lossy <= 0 || w == 0) return;
    const auto close = [&](uint8_t a, uint8_t b) {
        int sum = 0;
        for (size_t k = 0; k < 3; ++k) sum += (pal[a][k] - pal[b][k]) * (pal[a][k] - pal[b][k]);
        return sum <= lossy * lossy;
    };
    for (size_t row = 0; row < indices.size(); row += w) {
        int run = -1;
        for (size_t i = row; i < std::min(row + w, indices.size()); ++i) {
            if (indices[i] == transparent) run = -1;
            else if (run >= 0 && close(static_cast<uint8_t>(run), indices[i])) indices[i] = static_cast<uint8_t>(run);
            else run = indices[i];
        }
    }
}

Indexed reduce(std::vector<RgbaF> px, int width, const Settings& s, const std::vector<Rgb8>& fixed, const std::vector<std::pair<int, Rgb8>>& edits,
               std::string* error)
{
    Indexed r;
    const size_t w = static_cast<size_t>(std::max(width, 1));
    if (s.transparency && s.transparencyDither != DitherKind::None) ditherAlpha(px, w, s.transparencyDither, s.transparencyAmount / 100.f);
    const bool transparent = s.transparency && std::any_of(px.begin(), px.end(), [](const RgbaF& p) { return p[3] < 0.5f; });
    const Rgb8 m8 = s.matte.value_or(Rgb8{255, 255, 255});
    const std::array<float, 3> matte{m8[0] / 255.f, m8[1] / 255.f, m8[2] / 255.f};
    // Bords à demi transparents mêlés au cache ; sans transparence, tout s'y mêle
    for (RgbaF& p : px) {
        if (s.transparency && p[3] < 0.5f) p = {0, 0, 0, 0};
        else if (s.transparency && !s.matte) p[3] = 1;
        else {
            for (size_t k = 0; k < 3; ++k) p[k] = p[k] * p[3] + matte[k] * (1 - p[3]);
            p[3] = 1;
        }
    }
    const int room = transparent ? std::max(s.colors - 1, 2) : s.colors;
    std::vector<Rgb8> pal;
    if (!fixed.empty()) {
        if (fixed.size() > (transparent ? 255u : 256u)) {
            if (error) *error = "colorTable has too many entries for this image's transparency";
            return {};
        }
        pal = fixed;
    } else if (s.table == Table::BlackWhite) {
        pal = {{0, 0, 0}, {255, 255, 255}};
    } else if (s.table == Table::Grayscale) {
        const int n = std::clamp(room, 2, 256);
        for (int i = 0; i < n; ++i) {
            const auto v = static_cast<uint8_t>(std::lround(i * 255.0 / (n - 1)));
            pal.push_back({v, v, v});
        }
    } else {
        // Grandes images : palette tirée d'un échantillon régulier d'environ un million de pixels (Exacte : tous)
        const size_t opaque = static_cast<size_t>(std::count_if(px.begin(), px.end(), [](const RgbaF& p) { return p[3] >= 0.5f; }));
        const size_t step = opaque > (size_t(1) << 20) && s.table != Table::Exact ? opaque / (size_t(1) << 20) + 1 : 1;
        std::vector<RgbaF> sample;
        size_t k = 0;
        for (const RgbaF& p : px)
            if (p[3] >= 0.5f && k++ % step == 0) sample.push_back(p);
        if (sample.empty() && !px.empty()) sample.push_back(px.front()); // image entièrement transparente
        static constexpr PaletteKind kinds[] = {PaletteKind::Perceptual, PaletteKind::Selective, PaletteKind::Adaptive, PaletteKind::Web, PaletteKind::Exact};
        pal = buildPalette(sample, kinds[static_cast<int>(s.table)], room, ForcedColors::None, error);
        if (pal.empty()) return {};
    }
    if (s.webSnap > 0 && fixed.empty()) {
        const int tol = static_cast<int>(s.webSnap / 100.f * 255.f);
        for (Rgb8& c : pal) {
            Rgb8 snap{};
            bool near = true;
            for (size_t k = 0; k < 3; ++k) {
                snap[k] = static_cast<uint8_t>(std::lround(c[k] / 51.f) * 51);
                near = near && std::abs(c[k] - snap[k]) <= tol;
            }
            if (near) c = snap;
        }
    }
    if (transparent && pal.size() > 255) pal.resize(255);
    if (pal.empty()) {
        if (error) *error = "empty colour table";
        return {};
    }
    r.table = pal;
    if (transparent) {
        pal.push_back(pal.front());
        r.transparent = static_cast<int>(pal.size()) - 1;
    }
    r.indices = quantizeRows(px, w, pal, s.dither, s.ditherAmount / 100.f, r.transparent);
    if (s.format == Format::Gif) lossyRuns(r.indices, w, pal, r.transparent, s.lossy); // avant les couleurs retouchées
    for (const auto& [index, color] : edits)
        if (index >= 0 && index < static_cast<int>(pal.size()) && index != r.transparent) pal[static_cast<size_t>(index)] = color;
    r.palette = std::move(pal);
    return r;
}

std::vector<bool> toWbmp(const std::vector<RgbaF>& px, int width, const Settings& s)
{
    const Rgb8 m8 = s.matte.value_or(Rgb8{255, 255, 255});
    std::vector<float> gray(px.size());
    for (size_t i = 0; i < px.size(); ++i) {
        const RgbaF& p = px[i];
        float q[3];
        for (size_t k = 0; k < 3; ++k) q[k] = p[k] * p[3] + m8[k] / 255.f * (1 - p[3]);
        gray[i] = 0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2];
    }
    BitmapScreen screen;
    screen.method = s.dither == DitherKind::None ? BitmapMethod::Threshold : s.dither == DitherKind::Pattern ? BitmapMethod::Pattern : BitmapMethod::Diffusion;
    toBitmap(gray, width, screen);
    std::vector<bool> white(gray.size());
    for (size_t i = 0; i < gray.size(); ++i) white[i] = gray[i] > 0.5f;
    return white;
}

std::vector<uint8_t> encodeWbmp(int w, int h, const std::vector<bool>& white)
{
    std::vector<uint8_t> out{0, 0};
    const auto multibyte = [&](uint32_t v) {
        std::vector<uint8_t> g{static_cast<uint8_t>(v & 0x7f)};
        for (v >>= 7; v > 0; v >>= 7) g.push_back(static_cast<uint8_t>((v & 0x7f) | 0x80));
        out.insert(out.end(), g.rbegin(), g.rend());
    };
    multibyte(static_cast<uint32_t>(w));
    multibyte(static_cast<uint32_t>(h));
    const size_t stride = (static_cast<size_t>(w) + 7) / 8;
    for (int y = 0; y < h; ++y) {
        std::vector<uint8_t> row(stride, 0);
        for (int x = 0; x < w; ++x)
            if (white[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)]) row[static_cast<size_t>(x) / 8] |= static_cast<uint8_t>(0x80 >> (x % 8));
        out.insert(out.end(), row.begin(), row.end());
    }
    return out;
}

std::vector<uint8_t> encodePng(int w, int h, int channels, const std::vector<uint8_t>& data, bool interlaced, const PngExtras& extras)
{
    PngWriter png;
    std::vector<uint8_t> head;
    put32(head, static_cast<uint32_t>(w));
    put32(head, static_cast<uint32_t>(h));
    head.insert(head.end(), {8, static_cast<uint8_t>(channels == 4 ? 6 : 2), 0, 0, static_cast<uint8_t>(interlaced ? 1 : 0)});
    png.chunk("IHDR", head);
    addExtras(png, extras);
    png.chunk("IDAT", PngWriter::pack(imageData(w, h, channels, 8, data, interlaced)));
    addXmp(png, extras);
    png.chunk("IEND", {});
    return png.out;
}

std::vector<uint8_t> encodeIndexedPng(int w, int h, const std::vector<uint8_t>& indices, const std::vector<Rgb8>& palette, int transparent, bool interlaced,
                                      const PngExtras& extras)
{
    // La plus petite profondeur qui tient la palette
    const int bits = palette.size() <= 2 ? 1 : palette.size() <= 4 ? 2 : palette.size() <= 16 ? 4 : 8;
    PngWriter png;
    std::vector<uint8_t> head;
    put32(head, static_cast<uint32_t>(w));
    put32(head, static_cast<uint32_t>(h));
    head.insert(head.end(), {static_cast<uint8_t>(bits), 3, 0, 0, static_cast<uint8_t>(interlaced ? 1 : 0)});
    png.chunk("IHDR", head);
    addExtras(png, extras);
    std::vector<uint8_t> plte;
    for (const Rgb8& c : palette) plte.insert(plte.end(), c.begin(), c.end());
    png.chunk("PLTE", plte);
    if (transparent >= 0 && transparent < static_cast<int>(palette.size())) {
        std::vector<uint8_t> trns(static_cast<size_t>(transparent) + 1, 255);
        trns.back() = 0;
        png.chunk("tRNS", trns);
    }
    png.chunk("IDAT", PngWriter::pack(imageData(w, h, 1, bits, indices, interlaced)));
    addXmp(png, extras);
    png.chunk("IEND", {});
    return png.out;
}

std::string htmlEscape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += c;
        }
    }
    return out;
}

bool safeSliceUrl(const std::string& url)
{
    if (url.empty()) return false;
    if (std::isspace(static_cast<unsigned char>(url.front())) || std::isspace(static_cast<unsigned char>(url.back()))) return false;
    for (unsigned char c : url)
        if (c < 0x20 || c == 0x7f || c == '\\') return false;
    const size_t delimiter = std::min(url.find_first_of("/?#"), url.size());
    const size_t colon = url.find(':');
    if (colon == std::string::npos || colon >= delimiter) return true;
    std::string scheme = url.substr(0, colon);
    for (char& c : scheme) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string rest = url.substr(colon + 1);
    if (scheme == "http" || scheme == "https" || scheme == "ftp" || scheme == "ftps")
        return rest.rfind("//", 0) == 0 && rest.size() > 2 && rest[2] != '/';
    if (scheme == "mailto" || scheme == "tel") return !rest.empty();
    return false;
}

std::string sliceFileName(const std::string& name)
{
    std::string out;
    for (size_t i = 0; i < name.size();) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c < 0x80) {
            out += std::isalnum(c) || c == '-' || c == '_' ? static_cast<char>(c) : '_';
            ++i;
            continue;
        }
        // Lettre non ASCII : gardée entière (PhotoCraft garde tout caractère alphanumérique)
        size_t len = (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : (c & 0xf8) == 0xf0 ? 4 : 1;
        out += name.substr(i, len);
        i += len;
    }
    if (out.empty()) out = "slice";
    // Noms de périphériques de Windows : suivis de « _ »
    std::string upper;
    for (char c : out) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    static const char* devices[] = {"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                    "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    for (const char* d : devices)
        if (upper == d) return out + "_";
    return out;
}

std::string pageLines(const std::string& markup, const std::string& eol)
{
    std::string out;
    for (char c : markup)
        if (c == '\n') out += eol;
        else out += c;
    return out;
}

bool needsSpacer(const std::vector<Rect>& rects)
{
    const auto open = [](std::vector<std::pair<int, int>> sides) {
        std::vector<int> edges;
        for (const auto& [from, to] : sides) edges.push_back(from), edges.push_back(to);
        std::sort(edges.begin(), edges.end());
        edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
        for (size_t i = 0; i + 1 < edges.size(); ++i)
            if (std::find(sides.begin(), sides.end(), std::pair{edges[i], edges[i + 1]}) == sides.end()) return true;
        return false;
    };
    std::vector<std::pair<int, int>> across, down;
    for (const Rect& r : rects) across.emplace_back(r.x, r.right()), down.emplace_back(r.y, r.bottom());
    return open(std::move(across)) || open(std::move(down));
}

std::string htmlTable(const std::string& title, int w, int h, const std::vector<HtmlCell>& cells, const std::string& spacer, const std::string& eol)
{
    const auto lines = [&](const std::string& markup) { return pageLines(markup, eol); };
    std::vector<int> xs, ys;
    for (const HtmlCell& c : cells) {
        xs.push_back(c.rect.x), xs.push_back(c.rect.right());
        ys.push_back(c.rect.y), ys.push_back(c.rect.bottom());
    }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());
    const auto col = [&](int x) { return static_cast<size_t>(std::lower_bound(xs.begin(), xs.end(), x) - xs.begin()); };
    const auto row = [&](int y) { return static_cast<size_t>(std::lower_bound(ys.begin(), ys.end(), y) - ys.begin()); };
    const size_t nc = xs.empty() ? 0 : xs.size() - 1, nr = ys.empty() ? 0 : ys.size() - 1;
    std::vector<bool> taken(nc * nr, false);
    std::vector<std::vector<std::pair<size_t, std::string>>> byRow(nr);
    for (const HtmlCell& cell : cells) {
        const size_t c0 = col(cell.rect.x), c1 = col(cell.rect.right()), r0 = row(cell.rect.y), r1 = row(cell.rect.bottom());
        bool overlap = false;
        for (size_t j = r0; j < r1 && !overlap; ++j)
            for (size_t i = c0; i < c1 && !overlap; ++i) overlap = taken[j * nc + i];
        if (overlap) continue;
        for (size_t j = r0; j < r1; ++j)
            for (size_t i = c0; i < c1; ++i) taken[j * nc + i] = true;
        std::string td = "\t\t<td";
        if (c1 - c0 > 1) td += " colspan=\"" + std::to_string(c1 - c0) + "\"";
        if (r1 - r0 > 1) td += " rowspan=\"" + std::to_string(r1 - r0) + "\"";
        td += cell.attributes + ">" + cell.body + "</td>" + eol;
        if (r0 < nr) byRow[r0].push_back({c0, td});
    }
    const std::string t = htmlEscape(title);
    std::string s = lines("<html>\n<head>\n<title>" + t +
                    "</title>\n<meta http-equiv=\"Content-Type\" content=\"text/html; charset=utf-8\">\n</head>\n<body bgcolor=\"#FFFFFF\" leftmargin=\"0\" "
                    "topmargin=\"0\" marginwidth=\"0\" marginheight=\"0\">\n<!-- Save for Web Slices (" +
                    t + ") -->\n<table id=\"Table_01\" width=\"" + std::to_string(w) + "\" height=\"" + std::to_string(h) +
                    "\" border=\"0\" cellpadding=\"0\" cellspacing=\"0\">\n");
    for (size_t j = 0; j < nr; ++j) {
        auto& tds = byRow[j];
        std::stable_sort(tds.begin(), tds.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        s += lines("\t<tr>\n");
        for (const auto& [c, td] : tds) s += td;
        if (!spacer.empty())
            s += lines("\t\t<td>\n\t\t\t<img src=\"" + htmlEscape(spacer) + "\" width=\"1\" height=\"" + std::to_string(ys[j + 1] - ys[j]) + "\" alt=\"\"></td>\n");
        s += lines("\t</tr>\n");
    }
    if (!spacer.empty()) {
        s += lines("\t<tr>\n");
        for (size_t i = 0; i < nc; ++i)
            s += lines("\t\t<td>\n\t\t\t<img src=\"" + htmlEscape(spacer) + "\" width=\"" + std::to_string(xs[i + 1] - xs[i]) + "\" height=\"1\" alt=\"\"></td>\n");
        s += lines("\t\t<td></td>\n\t</tr>\n");
    }
    s += lines("</table>\n<!-- End Save for Web Slices -->\n</body>\n</html>\n");
    return s;
}

// ---------------------------------------------------------------- Générer › Fichiers d'image

namespace {
std::string trimmed(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return std::string(s);
}

std::string lower(std::string s)
{
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::optional<double> number(std::string_view s)
{
    const std::string t = trimmed(s);
    if (t.empty()) return std::nullopt;
    double v = 0;
    if (!parseDecimal(t, v) || !std::isfinite(v)) return std::nullopt;
    return v;
}

// Une longueur : « ? » (proportions), px, in, cm, mm ; rien si illisible
std::optional<std::optional<double>> unitPx(std::string_view tok, double dpi)
{
    if (tok == "?") return std::optional<double>();
    double k = 1;
    if (tok.ends_with("px")) tok.remove_suffix(2);
    else if (tok.ends_with("in")) tok.remove_suffix(2), k = dpi;
    else if (tok.ends_with("cm")) tok.remove_suffix(2), k = dpi / 2.54;
    else if (tok.ends_with("mm")) tok.remove_suffix(2), k = dpi / 25.4;
    const auto v = number(tok);
    if (!v || *v <= 0) return std::nullopt;
    return std::optional<double>(*v * k);
}

std::vector<std::string_view> words(std::string_view s)
{
    std::vector<std::string_view> out;
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        const size_t start = i;
        while (i < s.size() && !std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        if (i > start) out.push_back(s.substr(start, i - start));
    }
    return out;
}

struct Size {
    std::optional<double> scale, width, height;
    std::string rest;
};

// « 200% » ou « LxH » (unités px, in, cm, mm ; « ? ») au début de item
Size parseSize(std::string_view raw, double dpi)
{
    const std::string item = trimmed(raw);
    const std::string_view it(item);
    size_t sp = 0;
    while (sp < it.size() && !std::isspace(static_cast<unsigned char>(it[sp]))) ++sp;
    const std::string_view first = it.substr(0, sp);
    const std::string rest = trimmed(it.substr(sp));
    if (first.ends_with('%'))
        if (const auto pc = number(first.substr(0, first.size() - 1)); pc && *pc > 0) return {*pc / 100, {}, {}, rest};
    if (const size_t x = first.find_first_of("xX"); x != std::string_view::npos && x > 0 && x + 1 < first.size()) {
        const auto w = unitPx(first.substr(0, x), dpi), h = unitPx(first.substr(x + 1), dpi);
        if (w && h) return {{}, *w, *h, rest};
    }
    // « 2in x 1in nom.png » : trois mots de taille
    const auto toks = words(it);
    if (toks.size() >= 4 && lower(std::string(toks[1])) == "x") {
        const auto w = unitPx(toks[0], dpi), h = unitPx(toks[2], dpi);
        if (w && h) {
            const size_t after = static_cast<size_t>(toks[2].data() + toks[2].size() - it.data());
            return {{}, *w, *h, trimmed(it.substr(after))};
        }
    }
    return {{}, {}, {}, item};
}

std::vector<std::string_view> items(std::string_view s)
{
    std::vector<std::string_view> out;
    size_t start = 0;
    for (size_t i = 0; i <= s.size(); ++i)
        if (i == s.size() || s[i] == ',' || s[i] == '+') {
            out.push_back(s.substr(start, i - start));
            start = i + 1;
        }
    return out;
}
} // namespace

std::vector<AssetSpec> parseAssetName(const std::string& name, double dpi, std::vector<std::string>* why)
{
    std::vector<AssetSpec> out;
    const auto impossible = [why](const char* text, const std::string& value) { // chaque raison une fois (PhotoCraft #29962)
        if (!why) return;
        if (std::string s = arg(translate("core", text), value); std::ranges::find(*why, s) == why->end()) why->push_back(std::move(s));
    };
    for (std::string_view item : items(name)) {
        // « 0% nom.png » ne fait pas de fichier ; sans nom de fichier derrière, c'est un nom de calque comme un autre
        const auto toks = words(item);
        const bool zero = !toks.empty() && toks[0].ends_with('%') && number(toks[0].substr(0, toks[0].size() - 1)) == 0.0;
        if (zero) {
            std::string_view rest = item;
            for (const std::string_view t : toks) {
                if (!t.ends_with('%') || number(t.substr(0, t.size() - 1)) != 0.0) break;
                rest = item.substr(static_cast<size_t>(t.data() + t.size() - item.data()));
            }
            std::vector<std::string> inside;
            if (!parseAssetName(std::string(rest), dpi, &inside).empty() || !inside.empty()) {
                impossible("échelle non valide : %1", std::string(toks[0]));
                continue;
            }
        }
        const Size size = parseSize(item, dpi);
        const std::string file = trimmed(size.rest);
        const size_t dot = file.rfind('.');
        if (dot == std::string::npos || dot == 0) continue;
        const std::string stem = file.substr(0, dot), ext = lower(file.substr(dot + 1));
        AssetSpec spec;
        std::string outExt = file.substr(dot + 1); // telle que tapée, sans le nombre derrière (PhotoCraft #29967)
        while (!outExt.empty() && !std::isalpha(static_cast<unsigned char>(outExt.back()))) outExt.pop_back();
        if (ext.starts_with("jpeg") || ext.starts_with("jpg")) {
            const std::string q = trimmed(std::string_view(ext).substr(ext.starts_with("jpeg") ? 4 : 3));
            if (!q.empty()) {
                if (q.ends_with('%')) {
                    const auto v = number(std::string_view(q).substr(0, q.size() - 1));
                    if (!v || *v < 0 || *v != std::floor(*v)) continue;
                    spec.quality = std::clamp(static_cast<int>(*v), 1, 100);
                } else {
                    const auto v = number(q);
                    if (!v || *v < 0 || *v != std::floor(*v)) continue;
                    if (*v < 1 || *v > 10) { // échelle de 1 à 10
                        impossible("qualité non valide : %1", std::to_string(static_cast<int64_t>(std::min(*v * 10, 4294967295.0))));
                        continue;
                    }
                    spec.quality = static_cast<int>(*v) * 10;
                }
            }
            spec.format = "jpg";
        } else if (ext == "png" || ext == "png32") {
            spec.format = "png32";
        } else if (ext == "png24") {
            spec.format = "png24";
        } else if (ext == "png8") {
            spec.format = "png8";
        } else if (ext == "gif" || ext == "webp") {
            spec.format = ext;
        } else {
            continue;
        }
        // Un « ? » qui n'est pas une taille fait partie du nom, et tous les systèmes ne l'acceptent pas (PhotoCraft #29970)
        std::string named = stem;
        std::ranges::replace(named, '?', '_');
        spec.file = named + "." + outExt;
        spec.scale = size.scale;
        spec.width = size.width;
        spec.height = size.height;
        out.push_back(std::move(spec));
    }
    return out;
}

std::optional<std::vector<AssetDefault>> parseAssetDefaults(const std::string& name, double dpi)
{
    const std::string t = trimmed(name);
    if (!t.starts_with("default")) return std::nullopt;
    const std::string_view rest = std::string_view(t).substr(7);
    if (!rest.empty() && !std::isspace(static_cast<unsigned char>(rest.front()))) return std::nullopt;
    std::vector<AssetDefault> out;
    for (std::string_view item : items(rest)) {
        const Size size = parseSize(item, dpi);
        const std::string tail = trimmed(size.rest);
        AssetDefault d{size.scale, size.width, size.height, {}, tail};
        if (const size_t slash = tail.rfind('/'); slash != std::string::npos) {
            d.folder = tail.substr(0, slash + 1);
            d.suffix = tail.substr(slash + 1);
        }
        if (!d.scale && !d.width && !d.height && d.folder.empty() && d.suffix.empty()) continue;
        out.push_back(std::move(d));
    }
    return out;
}

Settings assetSettings(const AssetSpec& spec)
{
    Settings s;
    s.transparency = true;
    s.matte.reset();
    s.metadata = Metadata::None;
    s.convertToSrgb = true;
    if (spec.format == "jpg") {
        s.format = Format::Jpeg;
        s.quality = spec.quality.value_or(90);
        s.matte = Rgb8{255, 255, 255};
    } else if (spec.format == "png8") {
        s.format = Format::Png8;
        s.dither = DitherKind::None;
    } else if (spec.format == "png24") {
        s.format = Format::Png24;
        s.transparency = false;
        s.matte = Rgb8{255, 255, 255};
    } else if (spec.format == "gif") {
        s.format = Format::Gif;
        s.dither = DitherKind::None;
    } else if (spec.format == "webp") {
        s.format = Format::Webp;
        s.lossless = true;
    } else {
        s.format = Format::Png24;
    }
    return s;
}

bool assetPathSafe(const std::string& relative, std::vector<std::string>* parts)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (size_t i = 0; i <= relative.size(); ++i) {
        if (i < relative.size() && relative[i] != '/' && relative[i] != '\\') continue;
        const std::string part = relative.substr(start, i - start);
        start = i + 1;
        if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ' || part.find(':') != std::string::npos ||
            part.find('\0') != std::string::npos)
            return false;
        // Noms de périphérique de Windows, avec ou sans extension
        std::string stem = lower(part.substr(0, part.find('.')));
        while (!stem.empty() && stem.back() == ' ') stem.pop_back();
        static const char* const devices[] = {"con", "prn", "aux", "nul"};
        if (std::any_of(std::begin(devices), std::end(devices), [&](const char* d) { return stem == d; })) return false;
        if (stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '1' && stem[3] <= '9') return false;
        out.push_back(part);
    }
    if (parts) *parts = std::move(out);
    return true;
}

} // namespace img::web

#include "imagefile.h"
#include "memory.h"
#include "tilescratch.h"

#include "effects.h"
#include "parallel.h"
#include "translate.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <new>
#include <utility>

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
    const auto turn = [&]<class T>(std::vector<T>& data, size_t unit) {
        std::vector<T> out(data.size());
        const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height), ow = o >= 5 ? h : w;
        parallelRows(height, w * h, [&](int row) {
            const auto y = static_cast<size_t>(row);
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
                std::memcpy(&out[(ny * ow + nx) * unit], &data[(y * w + x) * unit], unit * sizeof(T));
            }
        });
        data = std::move(out);
    };
    turn(px, static_cast<size_t>(format.pixelBytes()));
    for (Extra& e : extras) turn(e.a, 1);
    if (o >= 5) std::swap(width, height);
}

FlatImage FlatImage::described() const
{
    FlatImage out;
    out.width = width;
    out.height = height;
    out.format = format;
    out.alpha = alpha;
    out.icc = icc;
    out.ownPrimaries = ownPrimaries;
    out.dpi = dpi;
    out.scale = scale;
    out.table = table;
    out.indices = indices;
    for (const Extra& e : extras) out.extras.push_back({e.name, {}});
    out.xmp = xmp;
    out.exif = exif;
    out.textMetadata = textMetadata;
    out.warnings = warnings;
    return out;
}

std::optional<std::string> unequalResolution(double x, double y)
{
    if (!(x > 0 && y > 0) || !std::isfinite(x) || !std::isfinite(y) || std::abs(x - y) < 0.01) return std::nullopt;
    const auto decimal = [](double v) { // deux décimales, avec la virgule
        char buf[400];
        std::snprintf(buf, sizeof buf, "%.2f", v);
        std::string s(buf);
        std::replace(s.begin(), s.end(), '.', ',');
        return s;
    };
    return arg(arg(translate("core", "la résolution verticale (%1 ppp) diffère de l'horizontale (%2 ppp) ; le document garde %2 ppp dans les deux sens"), decimal(y)), decimal(x));
}

void FlatImage::setRows(int y, const FlatImage& band)
{
    const size_t from = static_cast<size_t>(y) * static_cast<size_t>(width);
    std::copy(band.px.begin(), band.px.end(), at(from));
    for (size_t k = 0; k < extras.size(); ++k) std::copy(band.extras[k].a.begin(), band.extras[k].a.end(), extras[k].a.begin() + static_cast<std::ptrdiff_t>(from));
}

FlatSink wholeSink(FlatImage& out)
{
    const auto y = std::make_shared<int>(0);
    return {[&out](const FlatImage& head) {
                FlatImage whole = head.described();
                if (!whole.allocate(head.width, head.height, head.format)) return false;
                out = std::move(whole);
                return true;
            },
            [&out, y](const FlatImage& band) {
                out.setRows(*y, band);
                *y += band.height;
                return true;
            }};
}

FlatRows::FlatRows(const FlatImage& head, const FlatSink& to) : head_(head.described()), to_(to)
{
    bands_.resize((static_cast<size_t>(head.height) + kFlatBand - 1) / kFlatBand);
    for (size_t i = 0; i < bands_.size(); ++i) {
        const int rows = std::min(kFlatBand, head.height - static_cast<int>(i) * kFlatBand);
        bands_[i].left = static_cast<int64_t>(rows) * head.width;
    }
}

bool FlatRows::prepare(size_t i)
{
    Band& b = bands_[i];
    if (b.image) return true;
    b.image = std::make_unique<FlatImage>(head_.described());
    if (!b.image->allocate(head_.width, std::min(kFlatBand, head_.height - static_cast<int>(i) * kFlatBand), head_.format)) return ok_ = false;
    if (!head_.alpha)
        for (size_t k = 0, n = b.image->pixels(); k < n; ++k) writeSample(b.image->at(k), head_.format.sample, head_.format.colors(), 1.f);
    return true;
}

uint8_t* FlatRows::row(int y)
{
    const auto i = static_cast<size_t>(y / kFlatBand);
    if (!ok_ || y < 0 || y >= head_.height || i < next_ || !prepare(i)) return nullptr;
    return bands_[i].image->at(static_cast<size_t>(y % kFlatBand) * static_cast<size_t>(head_.width));
}

void FlatRows::wrote(int y, int pixels)
{
    bands_[static_cast<size_t>(y / kFlatBand)].left -= pixels;
    send(false);
}

void FlatRows::send(bool all)
{
    while (ok_ && next_ < bands_.size() && (all || bands_[next_].left <= 0)) {
        if (!prepare(next_) || !to_.add(*bands_[next_].image)) ok_ = false;
        std::unique_ptr<FlatImage> gone = std::move(bands_[next_++].image);
        if (gone) dropPages(gone->px.data(), gone->px.size()); // l'allocateur les garderait
    }
}

bool FlatRows::finish()
{
    send(true);
    return ok_;
}

int bandRows(const FlatImage& head)
{
    const int64_t row = std::max<int64_t>(1, static_cast<int64_t>(head.width) * head.format.pixelBytes());
    return static_cast<int>(std::clamp<int64_t>((int64_t{64} << 20) / row / kFlatBand, 1, 16)) * kFlatBand;
}

FlatImage FlatBands::whole() const
{
    FlatImage out = head;
    if (!out.allocate(head.width, head.height, head.format)) return head;
    for (FlatImage::Extra& e : out.extras) e.a.resize(out.pixels());
    FlatImage band;
    const int step = bandRows(head);
    for (int y = 0; y < head.height; y += step) {
        const int n = std::min(step, head.height - y);
        if (!rows(y, n, band)) return head;
        out.setRows(y, band);
    }
    return out;
}

FlatBands bandsOf(const FlatImage& image)
{
    return {image.described(), [&image](int y, int n, FlatImage& out) {
                const size_t w = static_cast<size_t>(image.width), from = static_cast<size_t>(y) * w, count = static_cast<size_t>(n) * w;
                out.width = image.width;
                out.height = n;
                out.format = image.format;
                out.alpha = image.alpha;
                out.px.assign(image.at(from), image.at(from) + count * static_cast<size_t>(image.format.pixelBytes()));
                out.extras.resize(image.extras.size());
                for (size_t k = 0; k < image.extras.size(); ++k) {
                    const auto a = image.extras[k].a.begin() + static_cast<std::ptrdiff_t>(from);
                    out.extras[k].a.assign(a, a + static_cast<std::ptrdiff_t>(count));
                }
                return true;
            }};
}

namespace {
// Une rangée filtrée par le filtre PNG kind (0 à 4) ; above : celle d'avant. Rend la somme des écarts, que la bibliothèque PNG cherche
// aussi à rendre la plus petite ; au-delà de most, elle s'arrête
uint64_t filterPngRow(int kind, const uint8_t* p, const uint8_t* above, size_t n, size_t unit, uint8_t* out, uint64_t most)
{
    uint64_t sum = 0;
    for (size_t from = 0; from < n && sum < most; from += 4096) {
        const size_t to = std::min(n, from + 4096);
        size_t i = from;
        if (from == 0)
            for (; i < std::min(unit, n); ++i) { // rien à gauche
                const int up = above[i];
                out[i] = static_cast<uint8_t>(p[i] - (kind == 2 || kind == 4 ? up : kind == 3 ? up / 2 : 0));
            }
        if (kind == 0) std::copy(p + i, p + to, out + i);
        else if (kind == 1)
            for (; i < to; ++i) out[i] = static_cast<uint8_t>(p[i] - p[i - unit]);
        else if (kind == 2)
            for (; i < to; ++i) out[i] = static_cast<uint8_t>(p[i] - above[i]);
        else if (kind == 3)
            for (; i < to; ++i) out[i] = static_cast<uint8_t>(p[i] - (p[i - unit] + above[i]) / 2);
        else
            for (; i < to; ++i) {
                const int a = p[i - unit], b = above[i], c = above[i - unit];
                const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
                out[i] = static_cast<uint8_t>(p[i] - (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
            }
        uint32_t part = 0;
        for (size_t k = from; k < to; ++k) part += static_cast<uint32_t>(std::abs(static_cast<int8_t>(out[k])));
        sum += part;
    }
    return sum;
}
} // namespace

void setPngHeight(std::span<uint8_t> png, int height)
{
    if (png.size() < 33) return;
    const auto u32 = [&png](size_t at, uint32_t x) {
        for (size_t b = 0; b < 4; ++b) png[at + b] = static_cast<uint8_t>(x >> (24 - 8 * b));
    };
    u32(20, static_cast<uint32_t>(height));
    u32(29, static_cast<uint32_t>(crc32(0, png.data() + 12, 17)));
}

bool writePngRows(SinkWriter& out, const PngRows& rows)
{
    constexpr size_t kWindow = 32768; // ce qu'un groupe peut reprendre de celui d'avant
    const size_t row = rows.row, line = row + 1;
    // Rangées demandées à la fois : la mémoire en tient environ cinq copies
    const int step = static_cast<int>(std::clamp<size_t>((size_t{24} << 20) / line / kFlatBand, 1, 16)) * kFlatBand;
    const int group = static_cast<int>(std::clamp<size_t>((size_t{1} << 20) / line, 1, 256)); // rangées d'un groupe, environ 1 Mio
    std::vector<uint8_t> raw, filtered, above(row), tail; // tail : la fin des données filtrées déjà parties
    uLong sum = adler32(0, nullptr, 0);
    bool first = true;
    for (int y0 = 0; y0 < rows.height; y0 += step) {
        const int n = std::min(step, rows.height - y0);
        const bool last = y0 + n == rows.height;
        raw.resize(static_cast<size_t>(n) * row);
        if (!out.ok() || !rows.fill(y0, n, raw.data())) return false;
        const size_t kept = tail.size();
        filtered.resize(kept + static_cast<size_t>(n) * line);
        std::copy(tail.begin(), tail.end(), filtered.begin());
        parallelFor(static_cast<size_t>(n), [&](size_t y) {
            const uint8_t *p = raw.data() + y * row, *before = y ? p - row : above.data();
            uint8_t* o = filtered.data() + kept + y * line;
            if (!rows.filter) {
                *o = 0;
                std::copy_n(p, row, o + 1);
                return;
            }
            std::vector<uint8_t> trial(row);
            uint64_t best = UINT64_MAX;
            for (const int kind : {0, 1, 2, 3, 4})
                if (const uint64_t s = filterPngRow(kind, p, before, row, rows.unit, trial.data(), best); s < best) {
                    best = s;
                    *o = static_cast<uint8_t>(kind);
                    std::copy(trial.begin(), trial.end(), o + 1);
                }
        });
        above.assign(raw.end() - static_cast<std::ptrdiff_t>(row), raw.end());
        struct Part {
            std::vector<uint8_t> chunk; // le bloc IDAT entier
            uLong sum = 0;
            size_t size = 0;
        };
        std::vector<Part> parts(static_cast<size_t>((n + group - 1) / group));
        std::atomic<bool> failed{false};
        parallelFor(parts.size(), [&](size_t k) {
            Part& part = parts[k];
            const size_t from = kept + k * static_cast<size_t>(group) * line, to = std::min(filtered.size(), from + static_cast<size_t>(group) * line);
            part.size = to - from;
            part.sum = adler32_z(adler32(0, nullptr, 0), filtered.data() + from, part.size);
            z_stream z{};
            if (deflateInit2(&z, 6, Z_DEFLATED, -15, 8, rows.filter ? Z_FILTERED : Z_DEFAULT_STRATEGY) != Z_OK) {
                failed = true;
                return;
            }
            if (const size_t known = std::min(from, kWindow)) deflateSetDictionary(&z, filtered.data() + from - known, static_cast<uInt>(known));
            const size_t head = 8 + (first && k == 0 ? 2 : 0), room = deflateBound(&z, static_cast<uLong>(part.size)) + 16; // la fin d'un groupe tient en quelques octets
            part.chunk.resize(head + room);
            if (head > 8) {
                part.chunk[8] = 0x78; // en-tête de zlib : fenêtre de 32 Kio, compression ordinaire
                part.chunk[9] = 0x9c;
            }
            z.next_in = filtered.data() + from;
            z.avail_in = static_cast<uInt>(part.size);
            z.next_out = part.chunk.data() + head;
            z.avail_out = static_cast<uInt>(room);
            const bool end = last && k + 1 == parts.size();
            const int status = deflate(&z, end ? Z_FINISH : Z_SYNC_FLUSH);
            if (z.avail_in || (end ? status != Z_STREAM_END : status != Z_OK || !z.avail_out)) failed = true;
            part.chunk.resize(head + room - z.avail_out);
            deflateEnd(&z);
        });
        if (failed) return false;
        for (size_t k = 0; k < parts.size(); ++k) {
            std::vector<uint8_t>& c = parts[k].chunk;
            sum = adler32_combine(sum, parts[k].sum, static_cast<z_off_t>(parts[k].size));
            const auto u32 = [](uint8_t* o, uLong x) {
                for (int b = 0; b < 4; ++b) o[b] = static_cast<uint8_t>(x >> (24 - 8 * b));
            };
            if (last && k + 1 == parts.size()) {
                c.resize(c.size() + 4);
                u32(c.data() + c.size() - 4, sum);
            }
            u32(c.data(), static_cast<uLong>(c.size() - 8));
            std::copy_n("IDAT", 4, c.data() + 4);
            std::array<uint8_t, 4> check{};
            u32(check.data(), crc32_z(0, c.data() + 4, c.size() - 4));
            out.put(c);
            out.put(check);
            c = {};
        }
        first = false;
        tail.assign(filtered.end() - static_cast<std::ptrdiff_t>(std::min(filtered.size(), kWindow)), filtered.end());
    }
    return out.ok();
}

std::vector<uint8_t> encodeGrayAlphaPng(const FlatImage& image)
{
    std::vector<uint8_t> out;
    encodeGrayAlphaPng(bandsOf(image), memorySink(out));
    return out;
}

bool encodeGrayAlphaPng(const FlatBands& image, const FileSink& sink)
{
    SinkWriter out(sink);
    const FlatImage& h = image.head;
    const auto u32 = [](std::vector<uint8_t>& v, uint32_t x) {
        for (int k = 24; k >= 0; k -= 8) v.push_back(static_cast<uint8_t>(x >> k));
    };
    const auto chunk = [&](const char* type, const std::vector<uint8_t>& data) {
        std::vector<uint8_t> c;
        u32(c, static_cast<uint32_t>(data.size()));
        c.insert(c.end(), type, type + 4);
        c.insert(c.end(), data.begin(), data.end());
        u32(c, static_cast<uint32_t>(crc32(0, c.data() + 4, static_cast<uInt>(c.size() - 4))));
        out.put(c);
    };
    const bool deep = h.format.sample != SampleType::U8;
    const size_t unit = deep ? 4 : 2, w = static_cast<size_t>(h.width), row = w * unit;
    out.put(std::array<uint8_t, 8>{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'});
    std::vector<uint8_t> head;
    u32(head, static_cast<uint32_t>(h.width));
    u32(head, static_cast<uint32_t>(h.height));
    head.insert(head.end(), {static_cast<uint8_t>(deep ? 16 : 8), 4, 0, 0, 0});
    chunk("IHDR", head);
    if (!h.icc.empty()) {
        std::vector<uint8_t> icc{'i', 'c', 'c', 0, 0};
        uLongf len = compressBound(static_cast<uLong>(h.icc.size()));
        std::vector<uint8_t> z(len);
        compress2(z.data(), &len, h.icc.data(), static_cast<uLong>(h.icc.size()), 6);
        icc.insert(icc.end(), z.begin(), z.begin() + static_cast<std::ptrdiff_t>(len));
        chunk("iCCP", icc);
    }
    if (h.dpi > 0) {
        std::vector<uint8_t> phys;
        for (int k = 0; k < 2; ++k) u32(phys, static_cast<uint32_t>(std::lround(h.dpi / 0.0254)));
        phys.push_back(1);
        chunk("pHYs", phys);
    }
    FlatImage band;
    PngRows rows{h.height, row, unit, true, [&](int y0, int n, uint8_t* to) {
                     if (!image.rows(y0, n, band)) return false;
                     parallelFor(static_cast<size_t>(n), [&](size_t y) {
                         uint8_t* line = to + y * row;
                         for (size_t x = 0; x < w; ++x)
                             for (int c = 0; c < 2; ++c) {
                                 const float v = std::clamp(readSample(band.at(y * w + x), h.format.sample, c), 0.f, 1.f);
                                 if (deep) {
                                     const auto q = static_cast<uint16_t>(v * 65535.f + 0.5f);
                                     line[x * 4 + static_cast<size_t>(c) * 2] = static_cast<uint8_t>(q >> 8);
                                     line[x * 4 + static_cast<size_t>(c) * 2 + 1] = static_cast<uint8_t>(q);
                                 } else {
                                     line[x * 2 + static_cast<size_t>(c)] = static_cast<uint8_t>(v * 255.f + 0.5f);
                                 }
                             }
                     });
                     return true;
                 }};
    if (!writePngRows(out, rows)) return false;
    chunk("IEND", {});
    return out.ok();
}

// ---------------------------------------------------------------- image vers document

namespace {
// Le format et le profil d'une image deviennent ceux du document
void colorFromFlat(Document& doc, const FlatImage& image)
{
    doc.color.format = image.format;
    doc.color.table = image.table;
    if (!image.icc.empty())
        if (const IccProfilePtr p = IccProfile::parse(image.icc)) {
            // Un profil d'un autre modèle que l'image ne dit rien de ses couleurs
            const IccSpace want = image.format.mode == ColorMode::Cmyk ? IccSpace::Cmyk : image.format.mode == ColorMode::Lab ? IccSpace::Lab : image.format.colors() == 1 ? IccSpace::Gray : IccSpace::Rgb;
            if (p->space() == want) doc.color.setProfile(p);
        }
    if (image.dpi > 0) doc.resolution = image.dpi;
}

// Les pixels d'une image dans un calque, au format du document : ses rangées 0 à n - 1 à partir de la tuile (left, top)
void pixelsFromFlat(Layer& l, const Document& doc, const FlatImage& image, const uint8_t* px, int n, int left, int top, PlainTiles& plain)
{
    const auto bytes = static_cast<size_t>(image.format.pixelBytes());
    const int across = (image.width + kTile - 1) / kTile, down = (n + kTile - 1) / kTile;
    std::vector<std::shared_ptr<Tile>> tiles(static_cast<size_t>(across) * static_cast<size_t>(down));
    parallelFor(tiles.size(), [&](size_t k) {
        const int tx = static_cast<int>(k) % across, ty = static_cast<int>(k) / across;
        const int w = std::min(kTile, image.width - tx * kTile), h = std::min(kTile, n - ty * kTile);
        auto native = std::make_shared<NativePixels>(image.format);
        for (int y = 0; y < h; ++y)
            std::memcpy(native->at(0, y), px + ((static_cast<size_t>(ty) * kTile + static_cast<size_t>(y)) * static_cast<size_t>(image.width) + static_cast<size_t>(tx) * kTile) * bytes, static_cast<size_t>(w) * bytes);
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
    for (size_t k = 0; k < tiles.size(); ++k) l.pixels.setTile(left + static_cast<int>(k) % across, top + static_cast<int>(k) / across, plain.shared(std::move(tiles[k])));
}
} // namespace

Document documentFromFlat(const FlatImage& image, const std::string& background, const std::string& layer)
{
    FlatReader reader(image.described());
    reader.add(image);
    return reader.finish(background, layer);
}

FlatReader::FlatReader(const FlatImage& head, bool pixels, bool across)
    : doc_(across ? head.height : head.width, across ? head.width : head.height), held_(head), pixels_(pixels), across_(across)
{
    colorFromFlat(doc_, head);
    doc_.textMetadata = head.textMetadata;
    doc_.addLayer({});
    int n = 0;
    for (const FlatImage::Extra& e : head.extras) {
        AlphaChannel c;
        c.name = e.name.empty() ? "Alpha " + std::to_string(++n) : e.name;
        doc_.channels.push_back(std::move(c));
    }
}

void FlatReader::place(const FlatImage& from, int y, int n)
{
    const size_t w = static_cast<size_t>(from.width), first = static_cast<size_t>(y) * w;
    if (across_) {
        FlatImage turned;
        turned.width = from.width;
        turned.height = n;
        turned.format = from.format;
        const auto end = static_cast<std::ptrdiff_t>(first + static_cast<size_t>(n) * w), bytes = static_cast<std::ptrdiff_t>(from.format.pixelBytes());
        const auto start = static_cast<std::ptrdiff_t>(first);
        turned.px.assign(from.px.begin() + start * bytes, from.px.begin() + end * bytes);
        for (const FlatImage::Extra& e : from.extras) turned.extras.push_back({{}, {e.a.begin() + start, e.a.begin() + end}});
        turned.turnUpright(5); // lignes et colonnes échangées
        if (pixels_) pixelsFromFlat(doc_.layer(0), doc_, turned, turned.px.data(), turned.height, rows_ / kTile, 0, plain_);
        for (size_t k = 0; k < doc_.channels.size(); ++k)
            writeCoverage(doc_.channels[k].plane.pixels, held_.format.sample, {rows_, 0, n, turned.height}, turned.extras[k].a.data());
        rows_ += n;
        return;
    }
    if (pixels_) pixelsFromFlat(doc_.layer(0), doc_, from, from.at(first), n, 0, rows_ / kTile, plain_);
    for (size_t k = 0; k < doc_.channels.size(); ++k) writeCoverage(doc_.channels[k].plane.pixels, held_.format.sample, {0, rows_, from.width, n}, from.extras[k].a.data() + first);
    rows_ += n;
}

void FlatReader::add(const FlatImage& band)
{
    opaque_ = opaque_ && band.opaque();
    const size_t w = static_cast<size_t>(band.width), bytes = static_cast<size_t>(band.format.pixelBytes());
    for (int y = 0; y < band.height;) {
        const int left = band.height - y, room = std::min(kTile, held_.height - rows_);
        if (!waiting_ && left >= room) {
            place(band, y, room);
            y += room;
            continue;
        }
        if (!waiting_) {
            held_.px.resize(w * kTile * bytes);
            for (FlatImage::Extra& e : held_.extras) e.a.resize(w * kTile);
        }
        const int n = std::min(left, room - waiting_);
        const size_t from = static_cast<size_t>(y) * w, to = static_cast<size_t>(waiting_) * w, count = static_cast<size_t>(n) * w;
        std::memcpy(held_.at(to), band.at(from), count * bytes);
        for (size_t k = 0; k < held_.extras.size(); ++k) std::copy_n(band.extras[k].a.begin() + static_cast<std::ptrdiff_t>(from), count, held_.extras[k].a.begin() + static_cast<std::ptrdiff_t>(to));
        y += n;
        waiting_ += n;
        if (waiting_ < room) continue;
        place(held_, 0, room);
        waiting_ = 0;
    }
}

Document FlatReader::finish(const std::string& background, const std::string& layer)
{
    Layer& l = doc_.layer(0);
    l.name = opaque_ ? background : layer;
    l.background = opaque_;
    return std::move(doc_);
}

Document documentFromLayers(const std::vector<NamedFlat>& layers)
{
    int w = 1, h = 1;
    for (const NamedFlat& l : layers) {
        w = std::max(w, l.image.width);
        h = std::max(h, l.image.height);
    }
    Document doc(w, h);
    if (layers.empty()) return doc;
    colorFromFlat(doc, layers.front().image);
    PlainTiles plain;
    for (const NamedFlat& l : layers) {
        const int i = doc.addLayer(l.name);
        pixelsFromFlat(doc.layer(i), doc, l.image, l.image.px.data(), l.image.height, 0, 0, plain);
    }
    return doc;
}

// ---------------------------------------------------------------- document vers image

namespace {
// Un calque visible, sans masque, sans style ni option de fusion : ses pixels sont l'image (PhotoCraft plain_layer)
bool plainLayer(const Layer& l)
{
    return l.hasPixels() && l.visible && l.opacity == 255 && l.fillOpacity == 255 && !l.mask && !(l.vmask && l.vmask->enabled) && !l.style && l.blend == BlendMode::Normal &&
           !l.advanced.excluded && !l.advanced.blendIfActive() && !l.advanced.curves;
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

namespace {
// Ce qui décrit l'image d'un document, sans ses pixels
FlatImage describe(const Document& doc)
{
    FlatImage out;
    out.width = doc.width();
    out.height = doc.height();
    out.format = doc.color.format;
    out.dpi = doc.resolution;
    out.textMetadata = doc.textMetadata;
    out.table = doc.color.table;
    if (out.format.mode == ColorMode::Indexed) out.indices = doc.color.indices;
    if (doc.color.profile) out.icc = doc.color.profile->bytes();
    for (const AlphaChannel& c : doc.channels)
        if (!c.quickMask) out.extras.push_back({c.name, {}});
    return out;
}

// L'image composée pour en chercher la transparence, gardée pour ne pas la composer une seconde fois
struct Composed {
    std::vector<uint8_t> px; // au format du document ; vide : rien n'est gardé
    size_t row = 0;          // octets d'une rangée
};

// Les rangées du document à partir de y0 : autant que out en a
void documentRows(const Document& doc, int y0, FlatImage& out, const Composed* composed = nullptr)
{
    const auto n = static_cast<size_t>(out.format.channels());
    if (composed && !composed->px.empty()) std::copy_n(composed->px.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(y0) * composed->row), static_cast<size_t>(out.height) * composed->row, out.px.begin());
    else parallelFor(static_cast<size_t>((out.height + 31) / 32), [&](size_t k) {
        constexpr int kBand = 32;
        const int top = static_cast<int>(k) * kBand;
        const Rect r{0, y0 + top, out.width, std::min(kBand, out.height - top)};
        std::vector<float> v(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
        mergedNative(doc, r, v.data());
        uint8_t* o = out.at(static_cast<size_t>(top) * static_cast<size_t>(out.width));
        for (size_t i = 0; i < v.size(); ++i) writeSample(o, out.format.sample, static_cast<int>(i), v[i]);
    });
    size_t k = 0;
    for (const AlphaChannel& c : doc.channels) {
        if (c.quickMask) continue;
        std::vector<float>& a = out.extras[k++].a;
        a.resize(out.pixels());
        parallelRows(out.height, a.size(), [&](int y) { readMaskRow(c.plane, 0, y0 + y, out.width, &a[static_cast<size_t>(y) * static_cast<size_t>(out.width)]); });
    }
}
} // namespace

FlatImage flatFromDocument(const Document& doc)
{
    FlatImage out;
    if (!out.allocate(doc.width(), doc.height(), doc.color.format)) return out;
    std::vector<uint8_t> px = std::move(out.px);
    out = describe(doc);
    out.px = std::move(px);
    documentRows(doc, 0, out);
    out.alpha = true;
    out.alpha = !out.opaque();
    return out;
}

// keep : si l'image est opaque, elle y reste, quand un quart de la mémoire libre y suffit
static bool opaqueImage(const Document& doc, Composed* keep)
{
    const int w = doc.width(), h = doc.height();
    std::atomic<bool> clear{false};
    if (doc.layerCount() == 1 && plainLayer(doc.layer(0)) && doc.color.format.plainRgb8()) { // l'alpha des tuiles
        const Layer& l = doc.layer(0);
        const Rect r = doc.bounds().translated(-l.x, -l.y);
        const int first = floorDiv(r.y, kTile), last = floorDiv(r.bottom() - 1, kTile);
        parallelFor(static_cast<size_t>(last - first + 1), [&](size_t k) {
            for (int ty = first + static_cast<int>(k), tx = floorDiv(r.x, kTile); tx <= floorDiv(r.right() - 1, kTile) && !clear; ++tx) {
                const Rect part = r.intersected({tx * kTile, ty * kTile, kTile, kTile});
                const Tile* t = l.pixels.tile(tx, ty);
                bool full = t || l.pixels.fillValue().a == 255;
                for (int y = part.y; t && y < part.bottom() && full; ++y) {
                    const uint8_t* p = t->at(part.x - tx * kTile, y - ty * kTile);
                    uint8_t all = 255;
                    for (int x = 0; x < part.w; ++x) all &= p[x * 4 + 3];
                    full = all == 255;
                }
                if (!full) clear = true;
            }
        });
        return !clear;
    }
    const auto n = static_cast<size_t>(doc.color.format.channels());
    const SampleType sample = doc.color.format.sample;
    constexpr int kBand = 64;
    if (keep) {
        keep->row = static_cast<size_t>(w) * static_cast<size_t>(doc.color.format.pixelBytes());
        const uint64_t bytes = static_cast<uint64_t>(keep->row) * static_cast<uint64_t>(h);
        try {
            if (bytes <= measureMemory().available / 4) keep->px.resize(static_cast<size_t>(bytes));
        } catch (const std::bad_alloc&) { // composée deux fois
        }
    }
    parallelFor(static_cast<size_t>((h + kBand - 1) / kBand), [&](size_t k) {
        if (clear) return;
        const Rect r{0, static_cast<int>(k) * kBand, w, std::min(kBand, h - static_cast<int>(k) * kBand)};
        std::vector<float> v(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
        mergedNative(doc, r, v.data());
        uint8_t one[4];
        for (size_t i = n - 1; i < v.size(); i += n) {
            if (v[i] >= 1.f) continue;
            writeSample(one, sample, 0, v[i]); // arrondi comme dans l'image
            if (!(readSample(one, sample, 0) < 1.f)) continue;
            clear = true;
            return;
        }
        if (keep && !keep->px.empty()) {
            uint8_t* const o = keep->px.data() + static_cast<size_t>(r.y) * keep->row;
            for (size_t i = 0; i < v.size(); ++i) writeSample(o, sample, static_cast<int>(i), v[i]);
        }
    });
    if (keep && clear) keep->px = {};
    return !clear;
}

bool documentOpaque(const Document& doc) { return opaqueImage(doc, nullptr); }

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

// D'une bande à l'autre, les mêmes conversions : fileBands les garde ici, sinon chacune serait refaite
thread_local std::vector<ColorTransformPtr>* keptTransforms = nullptr;
template <class... A> ColorTransformPtr transformOf(const IccProfilePtr& src, const IccProfilePtr& dst, A... how)
{
    ColorTransformPtr t = ColorTransform::make(src, dst, how...);
    if (t && keptTransforms && std::find(keptTransforms->begin(), keptTransforms->end(), t) == keptTransforms->end()) keptTransforms->push_back(t);
    return t;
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
    const ColorTransformPtr t = transformOf(src, dst, intent, blackPoint);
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

static void flattenAlpha(FlatImage& image, const float* background)
{
    if (!image.alpha) return;
    const int n = image.format.colors();
    remap(image, image.format, [&](const float* in, float* out) {
        const float a = std::clamp(in[n], 0.f, 1.f);
        for (int i = 0; i < n; ++i) out[i] = background ? in[i] * a + background[i] * (1 - a) : in[i];
        out[n] = 1.f;
    });
    image.alpha = false;
}

void matteOverWhite(FlatImage& image)
{
    const bool lab = image.format.mode == ColorMode::Lab;
    const float white = image.format.mode == ColorMode::Cmyk ? 0.f : 1.f;
    const float paper[] = {white, lab ? 128.f / 255.f : white, lab ? 128.f / 255.f : white, white};
    flattenAlpha(image, paper);
}

bool convertFlatToSrgb(FlatImage& image)
{
    const IccProfilePtr srgb = IccProfile::builtin("srgb");
    const SampleType s = image.format.sample == SampleType::F32 ? SampleType::U16 : image.format.sample;
    switch (image.format.mode) {
    case ColorMode::Cmyk: {
        // Calcul exact, pas les tables de l'affichage : un fichier garde la couleur du profil
        ColorTransformPtr t = transformOf(profileOf(image, IccSpace::Cmyk, "coated-cmyk"), srgb);
        if (!t) t = transformOf(IccProfile::builtin("coated-cmyk"), srgb);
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

// Chaque pixel est traité seul : une bande donne ce que donnerait l'image entière
static void prepareFlat(FlatImage& image, const Document& doc, const FileTraits& traits)
{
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
    if (image.alpha && traits.alpha && traits.clear) {
        DocumentColor color = doc.color;
        color.format = image.format;
        float under[5]{};
        nativePixel(color, *traits.clear, under);
        const int n = image.format.colors();
        remap(image, image.format, [&](const float* in, float* out) {
            std::copy(in[n] > 0.f ? in : under, (in[n] > 0.f ? in : under) + n, out);
            out[n] = in[n];
        });
    }
    if (image.alpha && !traits.alpha) {
        if (traits.matte == Rgba8{255, 255, 255, 255}) {
            matteOverWhite(image);
            image.warnings.push_back(img::translate("core", "La transparence a été remplacée par un fond blanc."));
        } else {
            DocumentColor color = doc.color;
            color.format = image.format;
            float background[5]{};
            nativePixel(color, traits.matte, background);
            flattenAlpha(image, traits.matte.a ? background : nullptr);
            image.warnings.push_back(img::translate("core", "La transparence a été supprimée."));
        }
    }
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
        return;
    }
    // Un FITS ne porte pas de profil. PhotoCraft (prepare_flat) convertit les nombres du profil
    // en sRVB ou sGray sans passer par des entiers. Sans profil source, les mesures restent inchangées.
    if (!traits.icc && traits.deep32 && linearLight(image.format)) {
        if (!image.icc.empty()) {
            const char* target = gray ? "sgray" : "srgb";
            const auto src = profileOf(image, gray ? IccSpace::Gray : IccSpace::Rgb, target);
            if (convertProfile(image, src, IccProfile::builtin(target), gray ? RenderingIntent::RelativeColorimetric : RenderingIntent::Perceptual, !gray, SampleType::F32))
                image.warnings.push_back(gray ? img::translate("core", "Niveaux de gris convertis en sGray car ce format ne conserve pas le profil.")
                                              : img::translate("core", "Couleurs converties en sRVB car ce format ne conserve pas le profil."));
            image.icc.clear();
        }
        return;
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
}

FlatImage forFile(const Document& doc, FileTraits traits)
{
    FlatImage image = flatFromDocument(doc);
    if (!image.px.empty()) prepareFlat(image, doc, traits);
    return image;
}

FlatBands fileBands(const Document& doc, FileTraits traits)
{
    auto raw = std::make_shared<FlatImage>(describe(doc));
    const auto composed = std::make_shared<Composed>();
    raw->alpha = !opaqueImage(doc, composed.get());
    auto kept = std::make_shared<std::vector<ColorTransformPtr>>();
    FlatBands bands;
    const auto make = [&doc, traits, raw, kept, composed](int y, int n, FlatImage& out) {
        std::vector<uint8_t> px = std::move(out.px);
        std::vector<FlatImage::Extra> extras = std::move(out.extras);
        out = *raw;
        out.px = std::move(px);
        if (extras.size() == out.extras.size()) out.extras = std::move(extras);
        if (!out.allocate(raw->width, n, raw->format)) return false;
        documentRows(doc, y, out, composed.get());
        struct Keeping {
            std::vector<ColorTransformPtr>* was;
            ~Keeping() { keptTransforms = was; }
        } const keeping{std::exchange(keptTransforms, kept.get())};
        prepareFlat(out, doc, traits);
        return true;
    };
    if (make(0, 1, bands.head)) {
        bands.head = bands.head.described();
        bands.head.height = doc.height();
    } else {
        bands.head = {};
    }
    bands.rows = make;
    return bands;
}

// ---------------------------------------------------------------- options d'enregistrement

int jpegQualityPercent(int quality)
{
    return static_cast<int>(std::lround(std::clamp(quality, 0, 12) / 12.0 * 99.0 + 1.0));
}

int jpegQualityStep(int percent)
{
    return static_cast<int>(std::lround((std::clamp(percent, 1, 100) - 1.0) / 99.0 * 12.0));
}

int jpegQualityPreset(int quality)
{
    return quality <= 4 ? 3 : quality <= 7 ? 5 : quality <= 9 ? 8 : 10;
}

namespace {
// Les tables de l'annexe K de la norme JPEG, dans l'ordre en zigzag où le segment DQT les donne
constexpr uint16_t kAnnexLuma[64] = {16, 11, 12, 14, 12, 10, 16, 14, 13, 14, 18, 17, 16, 19, 24, 40, 26, 24, 22, 22, 24, 49,
                                     35, 37, 29, 40, 58, 51, 61, 60, 57, 51, 56, 55, 64, 72, 92, 78, 64, 68, 87, 69, 55, 56,
                                     80, 109, 81, 87, 95, 98, 103, 104, 103, 62, 77, 113, 121, 112, 100, 120, 92, 101, 103, 99};
constexpr uint16_t kAnnexChroma[64] = {17, 18, 18, 24, 21, 24, 47, 26, 26, 47, 99, 66, 56, 66, 99, 99, 99, 99, 99, 99, 99, 99,
                                       99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                                       99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
struct QuantTable {
    bool present = false, wide = false;
    uint16_t v[64] = {};
};
// L'échelle de qualité de l'IJG (jpeg_quality_scaling, jpeg_add_quant_table)
uint32_t scaledQuant(uint16_t base, int q, bool wide)
{
    q = std::clamp(q, 1, 100);
    const uint32_t scale = q < 50 ? static_cast<uint32_t>(5000 / q) : static_cast<uint32_t>(200 - 2 * q);
    return std::clamp<uint32_t>((base * scale + 50) / 100, 1, wide ? 32767 : 255);
}
} // namespace

int jpegFileQuality(std::span<const uint8_t> b)
{
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return 0;
    QuantTable tables[4];
    size_t i = 2;
    while (i + 1 < b.size() && b[i] == 0xFF) {
        const uint8_t marker = b[i + 1];
        if (marker == 0xFF) {
            ++i;
            continue;
        }
        if (marker == 0xD8 || (marker >= 0xD0 && marker <= 0xD7) || marker == 0x01) {
            i += 2;
            continue;
        }
        if (marker == 0xDA || marker == 0xD9 || i + 4 > b.size()) break;
        const size_t len = static_cast<size_t>(b[i + 2]) << 8 | b[i + 3];
        if (len < 2 || i + 2 + len > b.size()) break;
        if (marker == 0xDB) { // une ou plusieurs tables : précision (4 bits), place (4 bits), 64 valeurs
            size_t at = i + 4;
            const size_t end = i + 2 + len;
            while (at < end) {
                const bool wide = b[at] >> 4;
                const int slot = b[at] & 15;
                const size_t size = wide ? 128 : 64;
                if (at + 1 + size > end || slot > 3) break;
                QuantTable& t = tables[slot];
                t = {true, wide, {}};
                for (size_t k = 0; k < 64; ++k)
                    t.v[k] = wide ? static_cast<uint16_t>(b[at + 1 + 2 * k] << 8 | b[at + 2 + 2 * k]) : b[at + 1 + k];
                at += 1 + size;
            }
        }
        i += 2 + len;
    }
    if (!tables[0].present) return 0;
    const auto error = [](const QuantTable& t, const uint16_t* base, int q) {
        uint64_t e = 0;
        for (int k = 0; k < 64; ++k) {
            const uint32_t want = scaledQuant(base[k], q, t.wide);
            e += t.v[k] > want ? t.v[k] - want : want - t.v[k];
        }
        return e;
    };
    int best = 0;
    uint64_t bestError = 0;
    for (int q = 1; q <= 100; ++q) {
        uint64_t e = error(tables[0], kAnnexLuma, q);
        if (tables[1].present) e += error(tables[1], kAnnexChroma, q);
        if (!best || e < bestError) {
            best = q;
            bestError = e;
        }
    }
    return best;
}

namespace {

// Décodeur booléen de VP8 (RFC 6386, 7), avec des zéros au-delà des données
struct Vp8Bits {
    std::span<const uint8_t> data;
    size_t at = 0, over = 0;
    uint32_t value = 0, range = 255;
    int shifted = 0;

    explicit Vp8Bits(std::span<const uint8_t> d) : data(d)
    {
        value = next() << 8;
        value |= next();
    }
    uint32_t next()
    {
        if (at < data.size()) return data[at++];
        ++over;
        return 0;
    }
    bool flag()
    {
        const uint32_t split = 1 + (((range - 1) * 128) >> 8), big = split << 8;
        const bool bit = value >= big;
        if (bit) range -= split, value -= big;
        else range = split;
        while (range < 128) {
            value <<= 1;
            range <<= 1;
            if (++shifted == 8) {
                shifted = 0;
                value |= next();
            }
        }
        return bit;
    }
    int bits(int n)
    {
        int v = 0;
        while (n--) v = v << 1 | int(flag());
        return v;
    }
    int withSign(int n)
    {
        const int v = bits(n);
        return flag() ? -v : v;
    }
};

// La qualité de libwebp (config par défaut, SNS 50) qui donne ces indices de quantification, chacun avec sa part de l'image.
// Le codeur range les blocs par complexité a, de moyenne nulle et d'étendue 255 avant d'être bornée à ± 127, et chaque zone prend
// l'indice 127 (1 - c^(1 - kStep a)), où c = QualityToCompression(qualité) : un des deux bouts est donc toujours à sa borne
int webpEncoderQuality(const std::map<int, double>& parts)
{
    constexpr double kStep = .9 * 50 / 100 / 128;
    const auto compression = [](int quality) {
        const double c = quality / 100.;
        return std::cbrt(c < .75 ? c * 2 / 3 : 2 * c - 1);
    };
    double total = 0;
    for (const auto& [index, part] : parts) total += part;
    int best = 1;
    double least = HUGE_VAL;
    for (int quality = 1; quality < 100; ++quality) {
        const double c = compression(quality), whole = std::log(c);
        const auto complexity = [&](int index) { return (1 - std::log(std::max(1 - (index + .5) / 127, 1e-3)) / whole) / kStep; };
        double off = 0;
        if (parts.size() == 1) off = std::abs(127 * (1 - c) - (parts.begin()->first + .5));
        else {
            const double high = complexity(parts.begin()->first), low = complexity(parts.rbegin()->first);
            double mean = 0;
            for (const auto& [index, part] : parts) mean += complexity(index) * part / total;
            const double ifHigh = std::abs(high - 127) + std::abs(mean + (low + 255 - high) * parts.begin()->second / total);
            const double ifLow = std::abs(low + 127) + std::abs(mean + (high - 255 - low) * parts.rbegin()->second / total);
            off = std::min(ifHigh, ifLow) + std::max(0., high - 127) + std::max(0., -127 - low);
        }
        if (off < least) least = off, best = quality;
    }
    // Deux qualités voisines donnent parfois le même indice : la ronde est la plus probable (75 plutôt que 74)
    const auto index = [&](int quality) { return static_cast<int>(127 * (1 - compression(quality))); };
    for (const int quality : {best - 1, best + 1})
        if (best % 5 && quality > 0 && quality < 100 && quality % 5 == 0 && index(quality) == index(best)) return quality;
    return best;
}

// La qualité probable de cette image clé, d'après ses indices de quantification (RFC 6386, 9.2 à 9.6)
int vp8Quality(std::span<const uint8_t> frame)
{
    if (frame.size() < 10 || (frame[0] & 1) || frame[3] != 0x9D || frame[4] != 0x01 || frame[5] != 0x2A) return -1;
    Vp8Bits d(frame.subspan(10));
    d.bits(2);
    std::array<int, 4> segments{};
    std::array<double, 3> tree{1, 1, 1}; // l'arbre qui dit la zone d'un bloc : les chances du premier choix
    bool split = false, absolute = false;
    if (d.flag()) {
        split = true;
        const bool map = d.flag();
        if (d.flag()) {
            absolute = d.flag();
            for (int& s : segments) s = d.flag() ? d.withSign(7) : 0;
            for (int i = 0; i < 4; ++i)
                if (d.flag()) d.withSign(6);
        }
        if (map)
            for (double& chance : tree) chance = d.flag() ? d.bits(8) / 255. : 1;
    }
    d.bits(10); // filtre : sorte, force, netteté
    if (d.flag() && d.flag())
        for (int i = 0; i < 8; ++i)
            if (d.flag()) d.withSign(6);
    d.bits(2);
    if (d.over > 2) return -1;
    const int base = d.bits(7);
    const std::array<double, 4> shares{tree[0] * tree[1], tree[0] * (1 - tree[1]), (1 - tree[0]) * tree[2], (1 - tree[0]) * (1 - tree[2])};
    std::map<int, double> parts;
    if (!split) parts[base] = 1;
    else
        for (size_t i = 0; i < 4; ++i)
            if (shares[i] > 0) parts[std::clamp(absolute ? segments[i] : base + segments[i], 0, 127)] += shares[i];
    return webpEncoderQuality(parts);
}

int webpImage(std::span<const uint8_t> b, bool inFrame)
{
    while (b.size() >= 8) {
        const auto is = [&](const char* tag) { return std::memcmp(b.data(), tag, 4) == 0; };
        const uint64_t size = uint64_t{b[4]} | uint64_t{b[5]} << 8 | uint64_t{b[6]} << 16 | uint64_t{b[7]} << 24;
        const auto body = b.subspan(8, static_cast<size_t>(std::min<uint64_t>(size, b.size() - 8)));
        if (is("VP8L")) return 100;
        if (is("VP8 ")) return vp8Quality(body);
        if (is("ANMF") && !inFrame && body.size() > 16)
            if (const int q = webpImage(body.subspan(16), true); q >= 0) return q;
        const uint64_t step = 8 + size + size % 2;
        if (step >= b.size()) break;
        b = b.subspan(static_cast<size_t>(step));
    }
    return -1;
}

} // namespace

int webpFileQuality(std::span<const uint8_t> b)
{
    if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WEBP", 4)) return -1;
    return webpImage(b.subspan(12), false);
}

int tgaDefaultBits(const Document& doc)
{
    for (const AlphaChannel& c : doc.channels)
        if (!c.spot && !c.quickMask) return 32;
    return 24;
}

} // namespace img

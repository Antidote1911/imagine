#include "pngreader.h"

#include "imageio.h"

#include "core/imagefile.h"
#include "core/parallel.h"

#include <QtEndian>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <zlib.h>

namespace imageio {
namespace {

struct Chunk {
    std::array<char, 4> kind{};
    std::span<const uint8_t> body;
    bool is(const char* k) const { return std::equal(kind.begin(), kind.end(), k); }
};

// Le bloc à l'octet at, qui avance ; rien si le fichier est coupé ou si la somme de contrôle est fausse
std::optional<Chunk> chunkAt(std::span<const uint8_t> f, size_t& at, bool check)
{
    if (at > f.size() || f.size() - at < 12) return std::nullopt;
    const size_t n = qFromBigEndian<quint32>(f.data() + at);
    if (n > f.size() - at - 12) return std::nullopt;
    Chunk c;
    std::copy_n(f.data() + at + 4, 4, c.kind.begin());
    c.body = f.subspan(at + 8, n);
    if (check && crc32_z(0, f.data() + at + 4, n + 4) != qFromBigEndian<quint32>(f.data() + at + 8 + n)) return std::nullopt;
    at += n + 12;
    return c;
}

// La suite des blocs IDAT, décompressée
struct Inflater {
    std::span<const uint8_t> file;
    size_t at;
    z_stream z{};
    bool open = false, ended = false;

    Inflater(std::span<const uint8_t> f, size_t first) : file(f), at(first) { open = inflateInit(&z) == Z_OK; }
    ~Inflater()
    {
        if (open) inflateEnd(&z);
    }
    // Remplit out ; faux si les données manquent ou sont abîmées
    bool read(std::span<uint8_t> out)
    {
        z.next_out = out.data();
        z.avail_out = static_cast<uInt>(out.size());
        while (z.avail_out && !ended)
            if (!step()) return false;
        return !z.avail_out;
    }
    // Plus aucun pixel après le dernier : le flux doit finir là
    bool finish()
    {
        uint8_t more;
        z.next_out = &more;
        z.avail_out = 1;
        while (!ended)
            if (!z.avail_out || !step()) return false;
        if (!z.avail_out || z.avail_in) return false;
        const std::optional<Chunk> next = chunkAt(file, at, false);
        return next && !next->is("IDAT");
    }

private:
    bool step()
    {
        while (!z.avail_in) {
            const std::optional<Chunk> c = chunkAt(file, at, true);
            if (!c || !c->is("IDAT")) return false;
            z.next_in = const_cast<Bytef*>(c->body.data());
            z.avail_in = static_cast<uInt>(c->body.size());
        }
        const int r = inflate(&z, Z_NO_FLUSH);
        ended = r == Z_STREAM_END;
        return ended || r == Z_OK;
    }
};

// Rangée filtrée vers rangée ; up est la précédente, unit le nombre d'octets d'un pixel
bool unfilter(int filter, uint8_t* p, const uint8_t* up, size_t n, size_t unit)
{
    switch (filter) {
    case 0: return true;
    case 1:
        for (size_t i = unit; i < n; ++i) p[i] = static_cast<uint8_t>(p[i] + p[i - unit]);
        return true;
    case 2:
        for (size_t i = 0; i < n; ++i) p[i] = static_cast<uint8_t>(p[i] + up[i]);
        return true;
    case 3:
        for (size_t i = 0; i < unit; ++i) p[i] = static_cast<uint8_t>(p[i] + up[i] / 2);
        for (size_t i = unit; i < n; ++i) p[i] = static_cast<uint8_t>(p[i] + (p[i - unit] + up[i]) / 2);
        return true;
    case 4:
        for (size_t i = 0; i < unit; ++i) p[i] = static_cast<uint8_t>(p[i] + up[i]);
        for (size_t i = unit; i < n; ++i) {
            const int a = p[i - unit], b = up[i], c = up[i - unit];
            const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
            p[i] = static_cast<uint8_t>(p[i] + (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
        }
        return true;
    default: return false;
    }
}

} // namespace

PngRead readPngBands(const QByteArray& data, img::Document& doc, const std::string& background, const std::string& layer, const QByteArray& icc, double dpi,
                     uint64_t budget)
{
    using namespace img;
    const std::span file(reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size()));
    if (!data.startsWith("\x89PNG\r\n\x1a\n")) return PngRead::UseQt;
    size_t at = 8, pixels = 0;
    const std::optional<Chunk> first = chunkAt(file, at, true);
    if (!first || !first->is("IHDR") || first->body.size() != 13) return PngRead::UseQt;
    const uint8_t* h = first->body.data();
    const uint32_t width = qFromBigEndian<quint32>(h), height = qFromBigEndian<quint32>(h + 4);
    const int depth = h[8], type = h[9];
    if (!width || !height || width > 300000 || height > 300000 || (depth != 8 && depth != 16) || (type != 0 && type != 2 && type != 4 && type != 6) || h[10] || h[11] || h[12])
        return PngRead::UseQt;
    // Avant les pixels, les seuls blocs qui ne les changent pas (l'appelant a vérifié l'orientation EXIF) ; après, rien que Qt lirait encore (des textes)
    for (;;) {
        const size_t start = at;
        const std::optional<Chunk> c = chunkAt(file, at, false);
        if (!c) return PngRead::UseQt;
        if (c->is("IDAT")) {
            if (!pixels) pixels = start;
            continue;
        }
        if (pixels && c->is("IEND")) break;
        if (c->is("tIME")) continue;
        if (pixels || !std::ranges::any_of(std::array{"iCCP", "sRGB", "gAMA", "cHRM", "pHYs", "tEXt", "zTXt", "iTXt", "eXIf", "bKGD", "sBIT", "hIST", "sPLT"}, [&](const char* k) { return c->is(k); })) return PngRead::UseQt;
    }
    const int w = static_cast<int>(width), rows = static_cast<int>(height);
    const bool gray = type == 0 || type == 4, alpha = type >= 4, deep = depth == 16;
    FlatImage band;
    band.format = {gray ? ColorMode::Grayscale : ColorMode::Rgb, deep ? SampleType::U16 : SampleType::U8};
    const bool plain = band.format.plainRgb8();
    const size_t channels = (gray ? 1u : 3u) + (alpha ? 1u : 0u), unit = channels * (deep ? 2 : 1), row = width * unit + 1;
    const auto padded = [](uint64_t side) { return (side + kTile - 1) / kTile * kTile; };
    if (padded(width) * padded(height) * static_cast<uint64_t>(plain ? 4 : 4 + band.format.pixelBytes()) + 2 * row * kTile > budget) return PngRead::TooLarge;
    band.width = w;
    band.height = rows;
    band.alpha = alpha;
    band.dpi = dpi;
    band.icc.assign(icc.begin(), icc.end());

    std::optional<FlatReader> reader; // gris et 16 bits
    std::optional<ImageRows> colors;  // RVB 8 bits
    if (plain) colors.emplace(w, rows);
    else reader.emplace(band);
    Inflater in(file, pixels);
    if (!in.open) return PngRead::UseQt;
    std::vector<uint8_t> raw(row * kTile), above(row);
    for (int y0 = 0; y0 < rows; y0 += kTile) {
        const int n = std::min(kTile, rows - y0);
        if (!in.read(std::span(raw).first(row * static_cast<size_t>(n)))) return PngRead::UseQt;
        for (int y = 0; y < n; ++y) {
            uint8_t* p = raw.data() + static_cast<size_t>(y) * row;
            if (!unfilter(p[0], p + 1, y ? p - row + 1 : above.data() + 1, row - 1, unit)) return PngRead::UseQt;
        }
        std::copy_n(raw.begin() + static_cast<std::ptrdiff_t>(static_cast<size_t>(n - 1) * row), row, above.begin());
        const auto line = [&](size_t y) { return raw.data() + y * row + 1; };
        if (plain) {
            // Le format même que donne Qt, qui multiplie ensuite les couleurs par l'alpha
            QImage image(w, n, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
            if (image.isNull()) return PngRead::UseQt;
            uchar* bits = image.bits();
            const auto stride = static_cast<size_t>(image.bytesPerLine());
            parallelFor(static_cast<size_t>(n), [&](size_t y) {
                const uint8_t* s = line(y);
                auto* o = reinterpret_cast<QRgb*>(bits + y * stride);
                for (int x = 0; x < w; ++x, s += channels) o[x] = qRgba(s[0], s[1], s[2], alpha ? s[3] : 255);
            });
            colors->add(image, y0);
            continue;
        }
        if (!band.allocate(w, n, band.format)) return PngRead::UseQt;
        parallelFor(static_cast<size_t>(n), [&](size_t y) {
            const uint8_t* s = line(y);
            uint8_t* o = band.at(y * width);
            const size_t samples = gray ? 1 : 3;
            for (int x = 0; x < w; ++x, s += unit)
                for (size_t c = 0; c <= samples; ++c) {
                    const bool there = c < channels;
                    if (deep) {
                        const quint16 v = there ? qFromBigEndian<quint16>(s + 2 * c) : quint16(65535);
                        std::memcpy(o, &v, 2);
                        o += 2;
                    } else *o++ = there ? s[c] : 255;
                }
        });
        reader->add(band);
    }
    if (!in.finish()) return PngRead::UseQt;
    if (reader) {
        doc = reader->finish(background, layer);
        return PngRead::Read;
    }
    doc = colors->finish(background, layer);
    if (!icc.isEmpty())
        if (const IccProfilePtr p = IccProfile::parse(band.icc); p && p->space() == IccSpace::Rgb) doc.color.setProfile(p);
    if (dpi > 0) doc.resolution = dpi;
    return PngRead::Read;
}

} // namespace imageio

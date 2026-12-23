// TIFF à plat (règles de craft image-codecs, codecs/tiff) : lecture de la première image, en bandes ou en tuiles, 1 à 64
// bits par couche, entiers ou flottants, RVB, gris, palette, CMJN et Lab ; écriture classique dans les deux ordres, avec ou sans calques Photoshop.
#include "imagefile.h"
#include "jpegpixels.h"
#include "tifflayers.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>
#include <map>
#include <unordered_set>

namespace img {

namespace {

struct Entry {
    uint16_t type = 0;
    uint64_t count = 0;
    uint64_t at = 0; // position des valeurs dans le fichier
};

size_t typeSize(uint16_t t)
{
    switch (t) {
    case 1: case 2: case 6: case 7: return 1;
    case 3: case 8: return 2;
    case 4: case 9: case 11: case 13: return 4;
    case 5: case 10: case 12: case 16: case 17: case 18: return 8;
    default: return 0;
    }
}

struct Reader {
    const std::vector<uint8_t>& b;
    bool big = false, bigTiff = false;
    std::map<uint16_t, Entry> tags;

    bool has(uint64_t at, uint64_t n) const { return at <= b.size() && n <= b.size() - at; }
    uint64_t uint(uint64_t at, size_t n) const
    {
        if (!has(at, n)) return 0;
        uint64_t v = 0;
        for (size_t i = 0; i < n; ++i) v |= static_cast<uint64_t>(b[at + i]) << (8 * (big ? n - 1 - i : i));
        return v;
    }
    // Répertoire posé en at ; rend la position du suivant (0 : dernier), ~0 s'il est illisible
    uint64_t directory(uint64_t at)
    {
        tags.clear();
        const size_t head = bigTiff ? 8 : 2, size = bigTiff ? 20 : 12, inl = bigTiff ? 8 : 4;
        if (!has(at, head)) return ~0ull;
        const uint64_t n = uint(at, head);
        if (n > 65535 || !has(at + head, n * size)) return ~0ull;
        for (uint64_t i = 0; i < n; ++i) {
            const uint64_t e = at + head + i * size;
            Entry en;
            en.type = static_cast<uint16_t>(uint(e + 2, 2));
            en.count = uint(e + 4, bigTiff ? 8 : 4);
            const uint64_t unit = typeSize(en.type);
            if (!unit || en.count > b.size() / unit) continue;
            en.at = en.count * unit <= inl ? e + 4 + (bigTiff ? 8 : 4) : uint(e + 4 + (bigTiff ? 8 : 4), inl);
            if (has(en.at, en.count * unit)) tags[static_cast<uint16_t>(uint(e, 2))] = en;
        }
        const uint64_t next = at + head + n * size;
        return has(next, inl) ? uint(next, inl) : 0;
    }
    double value(uint16_t tag, double otherwise = 0, uint64_t i = 0) const
    {
        const auto it = tags.find(tag);
        if (it == tags.end() || i >= it->second.count) return otherwise;
        const Entry& e = it->second;
        const size_t n = typeSize(e.type);
        const uint64_t at = e.at + i * n;
        if (e.type == 5 || e.type == 10) {
            const double den = static_cast<double>(uint(at + 4, 4));
            return den > 0 ? static_cast<double>(uint(at, 4)) / den : otherwise;
        }
        if (e.type == 11) {
            const auto v = static_cast<uint32_t>(uint(at, 4));
            float f;
            std::memcpy(&f, &v, 4);
            return f;
        }
        if (e.type == 12) {
            const uint64_t v = uint(at, 8);
            double f;
            std::memcpy(&f, &v, 8);
            return f;
        }
        return static_cast<double>(uint(at, n));
    }
    uint64_t count(uint16_t tag) const
    {
        const auto it = tags.find(tag);
        return it == tags.end() ? 0 : it->second.count;
    }
};

// ---------------------------------------------------------------- compressions

bool packBits(const uint8_t* in, size_t n, std::vector<uint8_t>& out)
{
    size_t o = 0, i = 0;
    while (i < n && o < out.size()) {
        const int c = static_cast<int8_t>(in[i++]);
        if (c >= 0) {
            const size_t k = std::min({static_cast<size_t>(c) + 1, n - i, out.size() - o});
            std::memcpy(out.data() + o, in + i, k);
            o += k;
            i += k;
        } else if (c != -128 && i < n) {
            const size_t k = std::min(static_cast<size_t>(1 - c), out.size() - o);
            std::memset(out.data() + o, in[i++], k);
            o += k;
        }
    }
    return o == out.size();
}

// LZW du TIFF : codes de 9 à 12 bits, poids fort d'abord, largeur augmentée un code plus tôt
bool lzw(const uint8_t* in, size_t n, std::vector<uint8_t>& out)
{
    struct Item {
        uint16_t prev;
        uint16_t length;
        uint8_t first, last;
    };
    std::vector<Item> table(4096);
    for (int i = 0; i < 256; ++i) table[static_cast<size_t>(i)] = {0, 1, static_cast<uint8_t>(i), static_cast<uint8_t>(i)};
    // L'ancienne variante (poids faible d'abord) commence par 00 puis 01
    const bool old = n >= 2 && in[0] == 0 && (in[1] & 1);
    int next = 258, bits = 9, prev = -1;
    uint64_t acc = 0;
    int have = 0;
    size_t i = 0, o = 0;
    while (o < out.size()) {
        while (have < bits && i < n) {
            if (old) acc |= static_cast<uint64_t>(in[i++]) << have;
            else acc = (acc << 8) | in[i++];
            have += 8;
        }
        if (have < bits) return false;
        int code;
        if (old) {
            code = static_cast<int>(acc & ((1u << bits) - 1));
            acc >>= bits;
        } else {
            code = static_cast<int>((acc >> (have - bits)) & ((1u << bits) - 1));
        }
        have -= bits;
        if (code == 257) break;
        if (code == 256) {
            next = 258;
            bits = 9;
            prev = -1;
            continue;
        }
        if (code > next || (prev < 0 && code > 255) || (code == next && prev < 0)) return false;
        const bool fresh = code == next; // le code en cours de création : la chaîne d'avant et sa première lettre
        const Item& it = table[static_cast<size_t>(fresh ? prev : code)];
        const size_t len = it.length + (fresh ? 1u : 0u);
        const uint8_t first = it.first;
        size_t at = o + len;
        if (fresh && --at < out.size()) out[at] = first;
        for (int c = fresh ? prev : code; at > o; c = table[static_cast<size_t>(c)].prev)
            if (--at < out.size()) out[at] = table[static_cast<size_t>(c)].last;
        o = std::min(o + len, out.size());
        if (prev >= 0 && next < 4096) {
            table[static_cast<size_t>(next)] = {static_cast<uint16_t>(prev), static_cast<uint16_t>(table[static_cast<size_t>(prev)].length + 1), table[static_cast<size_t>(prev)].first, first};
            ++next;
        }
        const int edge = old ? next : next + 1;
        bits = edge >= 4096 ? 12 : edge >= 2048 ? 12 : edge >= 1024 ? 11 : edge >= 512 ? 10 : 9;
        prev = code;
    }
    return o == out.size();
}

std::vector<uint8_t> lzwEncode(const std::vector<uint8_t>& in)
{
    std::vector<uint8_t> out;
    uint32_t acc = 0;
    int have = 0, bits = 9, next = 258;
    const auto put = [&](int code) {
        acc = (acc << bits) | static_cast<uint32_t>(code);
        have += bits;
        while (have >= 8) {
            out.push_back(static_cast<uint8_t>(acc >> (have - 8)));
            have -= 8;
        }
    };
    std::vector<int> key(1 << 14, -1), code(1 << 14); // table de hachage (préfixe, octet)
    put(256);
    int cur = -1;
    for (uint8_t c : in) {
        if (cur < 0) {
            cur = c;
            continue;
        }
        const int k = (cur << 8) | c;
        size_t h = (static_cast<size_t>(k) * 2654435761u >> 12) & (key.size() - 1);
        while (key[h] >= 0 && key[h] != k) h = (h + 1) & (key.size() - 1);
        if (key[h] == k) {
            cur = code[h];
            continue;
        }
        put(cur);
        key[h] = k;
        code[h] = next++;
        if (next == 4094) { // table pleine : on repart
            put(256);
            std::fill(key.begin(), key.end(), -1);
            next = 258;
            bits = 9;
        } else {
            bits = next + 1 > 2048 ? 12 : next + 1 > 1024 ? 11 : next + 1 > 512 ? 10 : 9;
        }
        cur = c;
    }
    if (cur >= 0) {
        put(cur);
        ++next;
        bits = next + 1 > 2048 ? 12 : next + 1 > 1024 ? 11 : next + 1 > 512 ? 10 : 9;
    }
    put(257);
    if (have) out.push_back(static_cast<uint8_t>(acc << (8 - have)));
    return out;
}

bool inflateTo(const uint8_t* in, size_t n, std::vector<uint8_t>& out)
{
    uLongf len = static_cast<uLongf>(out.size());
    const int r = uncompress(out.data(), &len, in, static_cast<uLong>(n));
    return (r == Z_OK || r == Z_BUF_ERROR) && len == out.size();
}

float halfToFloat(uint16_t h)
{
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(static_cast<float>(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(static_cast<float>(m + 1024), e - 25);
    return h & 0x8000 ? -v : v;
}

// a et b du Lab entre le fichier et la forme de PhotoCraft ((a + 128) · 257 sur 16 bits)
uint16_t labFromFile(uint16_t v, bool isSigned)
{
    const double a256 = isSigned ? static_cast<double>(static_cast<int16_t>(v)) : v - 32768.0;
    return static_cast<uint16_t>(std::clamp(std::round(a256 * 257.0 / 256.0 + 32896.0), 0.0, 65535.0));
}
uint16_t labToFile(uint16_t v)
{
    return static_cast<uint16_t>(static_cast<int16_t>(std::clamp(std::round((v - 32896.0) * 256.0 / 257.0), -32768.0, 32767.0)));
}
} // namespace

bool isTiff(const std::vector<uint8_t>& f)
{
    if (f.size() < 8) return false;
    const bool le = f[0] == 'I' && f[1] == 'I' && (f[2] == 42 || f[2] == 43) && f[3] == 0;
    return le || (f[0] == 'M' && f[1] == 'M' && f[2] == 0 && (f[3] == 42 || f[3] == 43));
}

bool decodeTiff(const std::vector<uint8_t>& file, FlatImage& out, std::string& error)
{
    return decodeTiff(file, out, error, nullptr);
}

std::vector<uint64_t> tiffPages(const std::vector<uint8_t>& file, bool& complete)
{
    std::vector<uint64_t> pages;
    complete = true;
    if (!isTiff(file)) return pages;
    Reader r{file, file[0] == 'M', false, {}};
    r.bigTiff = r.uint(2, 2) == 43;
    std::unordered_set<uint64_t> seen;
    for (uint64_t at = r.bigTiff ? r.uint(8, 8) : r.uint(4, 4); at;) {
        const uint64_t next = seen.size() < 10'000 && seen.insert(at).second ? r.directory(at) : ~0ull;
        if (next == ~0ull) {
            complete = false;
            break;
        }
        if (!(static_cast<int>(r.value(254)) & 5) && static_cast<int>(r.value(255)) != 2) pages.push_back(at);
        at = next;
    }
    return pages;
}

bool decodeTiff(const std::vector<uint8_t>& file, FlatImage& out, std::string& error, TiffLayers* layers, uint64_t page)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    if (!isTiff(file)) return fail(translate("core", "Ce n'est pas un fichier TIFF."));
    Reader r{file, file[0] == 'M', false, {}};
    r.bigTiff = r.uint(2, 2) == 43;
    // La première image en pleine résolution (NewSubfileType : bit 0, vignette)
    uint64_t at = r.bigTiff ? r.uint(8, 8) : r.uint(4, 4);
    uint64_t chosen = 0;
    int pages = 0;
    for (int i = 0; i < 4096 && at; ++i) {
        const uint64_t next = r.directory(at);
        if (next == ~0ull) break;
        if (!(static_cast<int>(r.value(254)) & 1) && static_cast<int>(r.value(255)) != 2) {
            if (!chosen) chosen = at;
            ++pages;
        } else if (!chosen && !next) {
            chosen = at;
        }
        if (next <= at) { // un répertoire en arrière : le suivre une fois suffit pour les fichiers sains, une boucle s'arrête
            if (!next || pages > 1000) break;
        }
        at = next;
    }
    if (page) {
        chosen = page;
        pages = 1;
    }
    if (!chosen) return fail(translate("core", "Le fichier TIFF ne contient aucune image lisible."));
    r.directory(chosen);
    if (layers) {
        *layers = {};
        auto get = [&](uint16_t tag, std::vector<uint8_t>& dst) {
            const auto it = r.tags.find(tag);
            if (it == r.tags.end() || typeSize(it->second.type) != 1) return;
            const auto& entry = it->second;
            dst.assign(file.data() + entry.at, file.data() + entry.at + entry.count);
        };
        get(37724, layers->layers);
        if (!layers->layers.empty()) get(34377, layers->resources);
    }
    const int w = static_cast<int>(std::min(r.value(256), 1e9)), h = static_cast<int>(std::min(r.value(257), 1e9));
    const int spp = static_cast<int>(std::clamp(r.value(277, 1), 0.0, 1e6));
    const int bits = static_cast<int>(r.value(258, 1));
    for (int i = 1; i < spp && static_cast<uint64_t>(i) < r.count(258); ++i)
        if (static_cast<int>(r.value(258, 1, static_cast<uint64_t>(i))) != bits) return fail(translate("core", "TIFF dont les couches n'ont pas toutes la même profondeur : non pris en charge."));
    const int kind = static_cast<int>(r.value(339, 1)); // 1 entier, 2 entier signé, 3 flottant
    const int compression = static_cast<int>(r.value(259, 1)), photometric = static_cast<int>(r.value(262, spp >= 3 ? 2 : 1));
    const bool planar = static_cast<int>(r.value(284, 1)) == 2 && spp > 1;
    const int predictor = static_cast<int>(r.value(317, 1));
    if (w <= 0 || h <= 0 || spp <= 0 || spp > 64) return fail(translate("core", "Dimensions du TIFF invalides."));
    const bool jpeg = compression == 7;
    if (compression != 1 && compression != 5 && !jpeg && compression != 8 && compression != 32946 && compression != 32773)
        return fail(compression == 6 ? translate("core", "Ancienne compression JPEG du TIFF non prise en charge.") : translate("core", "Compression du TIFF non prise en charge."));
    if (jpeg && (kind != 1 || bits != 8 || predictor != 1 || (photometric != 0 && photometric != 1 && photometric != 2 && photometric != 5 && photometric != 6)))
        return fail(translate("core", "Le TIFF compressé en JPEG doit être en gris, RVB ou CMJN 8 bits."));
    const bool isFloat = kind == 3;
    if (isFloat ? bits != 16 && bits != 32 && bits != 64 : bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16 && bits != 32 && bits != 64)
        return fail(translate("core", "Profondeur du TIFF non prise en charge."));
    if (kind == 2 && photometric != 8) return fail(translate("core", "TIFF à valeurs signées : non pris en charge."));

    PixelFormat f;
    f.sample = isFloat ? SampleType::F32 : bits <= 8 ? SampleType::U8 : SampleType::U16;
    const bool palette = photometric == 3;
    int colors = 0;
    switch (photometric) {
    case 0:
    case 1: f.mode = bits == 1 && spp == 1 ? ColorMode::Bitmap : ColorMode::Grayscale; colors = 1; break;
    case 6: // YCbCr converti en RVB par libjpeg
        if (!jpeg || planar) return fail(translate("core", "Modèle de couleur du TIFF non pris en charge."));
        [[fallthrough]];
    case 2: f.mode = ColorMode::Rgb; colors = 3; break;
    case 3: f.mode = ColorMode::Rgb; colors = 1; f.sample = SampleType::U8; break; // la palette s'ouvre en RVB, comme dans PhotoCraft
    case 5: f.mode = ColorMode::Cmyk; colors = 4; break;
    case 8:
    case 9: f.mode = ColorMode::Lab; colors = 3; break;
    default: return fail(translate("core", "Modèle de couleur du TIFF non pris en charge."));
    }
    if (f.mode == ColorMode::Lab && (isFloat || bits < 8)) return fail(translate("core", "TIFF Lab de cette profondeur : non pris en charge."));
    if (palette && (isFloat || bits > 8 || r.count(320) < 3ull << bits)) return fail(translate("core", "Palette du TIFF illisible."));
    if (spp < colors) return fail(translate("core", "Le TIFF n'a pas assez de couches pour son modèle de couleur."));
    if (jpeg && !planar && spp != colors)
        return fail(translate("core", "Couches supplémentaires entrelacées dans un TIFF JPEG non prises en charge."));
    std::span<const uint8_t> jpegTables;
    if (jpeg) {
        if (const auto it = r.tags.find(347); it != r.tags.end()) {
            const auto& t = it->second;
            if (typeSize(t.type) != 1) return fail(translate("core", "Tables JPEG du TIFF illisibles."));
            jpegTables = {file.data() + t.at, size_t(t.count)};
        }
    }
    // Couches en plus : la première qui est une transparence, les autres deviennent des couches alpha
    int alphaAt = -1;
    bool premultiplied = false;
    const auto extraKinds = static_cast<int>(r.count(338));
    for (int i = 0; i < extraKinds && colors + i < spp && alphaAt < 0; ++i)
        if (const int k = static_cast<int>(r.value(338, 0, static_cast<uint64_t>(i))); k == 1 || k == 2) {
            alphaAt = colors + i;
            premultiplied = k == 1;
        }
    if (alphaAt < 0 && !extraKinds && spp == colors + 1) alphaAt = colors; // sans précision : de la transparence
    std::vector<int> extraAt;
    for (int i = colors; i < spp && extraAt.size() < 53; ++i)
        if (i != alphaAt) extraAt.push_back(i);

    // Bandes ou tuiles
    const bool tiled = r.count(322) > 0;
    const int cw = tiled ? static_cast<int>(std::clamp(r.value(322), 0.0, 1e6)) : w;
    const int ch = static_cast<int>(std::clamp(tiled ? r.value(323) : r.value(278, h), 0.0, 1e9));
    const uint16_t offs = tiled ? 324 : 273, sizes = tiled ? 325 : 279;
    if (cw <= 0 || ch <= 0) return fail(translate("core", "Découpage du TIFF invalide."));
    const int rows = std::min(ch, tiled ? ch : h);
    const int chunkSpp = planar ? 1 : spp;
    const size_t rowBytes = (static_cast<size_t>(cw) * static_cast<size_t>(chunkSpp) * static_cast<size_t>(bits) + 7) / 8;
    const uint64_t across = (static_cast<uint64_t>(w) + static_cast<uint64_t>(cw) - 1) / static_cast<uint64_t>(cw);
    const uint64_t down = (static_cast<uint64_t>(h) + static_cast<uint64_t>(rows) - 1) / static_cast<uint64_t>(rows);
    const uint64_t perPlane = across * down;
    if (rowBytes * static_cast<size_t>(rows) > (size_t{1} << 31) || r.count(offs) < perPlane * static_cast<uint64_t>(planar ? spp : 1)) return fail(translate("core", "Découpage du TIFF invalide."));
    // Un fichier minuscule qui annonce une image énorme est refusé avant de réserver la mémoire
    if (static_cast<double>(w) * h * spp * bits / 8 > static_cast<double>(file.size()) * 70000.0 + 65536.0) return fail(translate("core", "Les données du TIFF sont incomplètes."));
    // Un lecteur par lot peut réutiliser sa destination. Ni les couches supplémentaires ni le profil
    // de la page précédente ne doivent survivre à la nouvelle lecture.
    out = {};
    if (!out.allocate(w, h, f)) return fail(translate("core", "Image trop grande."));
    out.alpha = alphaAt >= 0;
    for (size_t i = 0; i < extraAt.size(); ++i) out.extras.push_back({{}, std::vector<float>(out.pixels(), 0.f)});

    std::vector<std::array<uint8_t, 3>> table;
    if (palette) {
        const uint64_t n = 1ull << bits;
        for (uint64_t i = 0; i < n; ++i) {
            std::array<uint8_t, 3> c{};
            for (uint64_t k = 0; k < 3; ++k) {
                c[k] = static_cast<uint8_t>(static_cast<int>(r.value(320, 0, k * n + i)) >> 8);
            }
            table.push_back(c);
        }
    }

    const int dstBytes = sampleBytes(f.sample);
    const int dstAlpha = f.colors();
    const size_t stride = static_cast<size_t>(f.pixelBytes());
    if (alphaAt < 0)
        for (size_t i = 0; i < out.pixels(); ++i) writeSample(out.at(i), f.sample, dstAlpha, 1.f);
    bool missing = false, any = false;
    std::vector<uint8_t> raw;
    for (int plane = 0; plane < (planar ? spp : 1); ++plane)
        for (uint64_t c = 0; c < perPlane; ++c) {
            const uint64_t index = static_cast<uint64_t>(plane) * perPlane + c;
            const int cy = static_cast<int>(c / across) * rows, cx = static_cast<int>(c % across) * cw;
            const int chunkRows = tiled ? ch : std::min(rows, h - cy);
            const auto start = static_cast<uint64_t>(r.value(offs, 0, index));
            auto size = static_cast<uint64_t>(r.value(sizes, 0, index));
            raw.assign(rowBytes * static_cast<size_t>(chunkRows), 0);
            if (!r.count(sizes) && compression == 1) size = raw.size();
            if (start >= file.size()) {
                missing = true;
                continue;
            }
            size = std::min<uint64_t>(size, file.size() - start);
            const uint8_t* in = file.data() + start;
            bool whole = true;
            if (compression == 1) {
                whole = size >= raw.size();
                std::memcpy(raw.data(), in, std::min<size_t>(size, raw.size()));
            } else if (compression == 5) {
                whole = lzw(in, size, raw);
            } else if (jpeg) {
                if (!decodeTiffJpeg({in, size_t(size)}, jpegTables, cw, chunkRows, chunkSpp, photometric == 6, raw))
                    return fail(translate("core", "Bande ou tuile JPEG du TIFF illisible."));
            } else if (compression == 32773) {
                whole = packBits(in, size, raw);
            } else {
                whole = inflateTo(in, size, raw);
            }
            missing = missing || !whole;
            any = any || size > 0;

            // Prédicteurs : 2, différence avec le pixel de gauche ; 3, flottants en plans d'octets
            const int unit = bits / 8;
            if (predictor == 3 && isFloat) {
                std::vector<uint8_t> line(rowBytes);
                for (int y = 0; y < chunkRows; ++y) {
                    uint8_t* p = raw.data() + static_cast<size_t>(y) * rowBytes;
                    for (size_t i = static_cast<size_t>(chunkSpp); i < rowBytes; ++i) p[i] = static_cast<uint8_t>(p[i] + p[i - static_cast<size_t>(chunkSpp)]);
                    const size_t n = rowBytes / static_cast<size_t>(unit);
                    for (size_t i = 0; i < n; ++i)
                        for (int k = 0; k < unit; ++k) // plans du poids fort au poids faible
                            line[i * static_cast<size_t>(unit) + static_cast<size_t>(r.big ? k : unit - 1 - k)] = p[static_cast<size_t>(k) * n + i];
                    std::memcpy(p, line.data(), rowBytes);
                }
            } else if (predictor == 2 && unit > 0) {
                for (int y = 0; y < chunkRows; ++y) {
                    uint8_t* p = raw.data() + static_cast<size_t>(y) * rowBytes;
                    const size_t n = rowBytes / static_cast<size_t>(unit);
                    for (size_t i = static_cast<size_t>(chunkSpp); i < n; ++i) {
                        unsigned carry = 0; // addition sur « unit » octets, dans l'ordre du fichier
                        for (int k = 0; k < unit; ++k) {
                            const size_t o = static_cast<size_t>(r.big ? unit - 1 - k : k);
                            uint8_t& d = p[i * static_cast<size_t>(unit) + o];
                            carry += d + p[(i - static_cast<size_t>(chunkSpp)) * static_cast<size_t>(unit) + o];
                            d = static_cast<uint8_t>(carry);
                            carry >>= 8;
                        }
                    }
                }
            } else if (predictor > 1) {
                return fail(translate("core", "Prédicteur du TIFF non pris en charge."));
            }

            const auto sampleAt = [&](const uint8_t* line, size_t i) -> double {
                if (bits < 8) return (line[i * static_cast<size_t>(bits) / 8] >> (8 - bits - static_cast<int>(i * static_cast<size_t>(bits) % 8))) & ((1 << bits) - 1);
                const uint8_t* p = line + i * static_cast<size_t>(unit);
                uint64_t v = 0;
                for (int k = 0; k < unit; ++k) v |= static_cast<uint64_t>(p[k]) << (8 * (r.big ? unit - 1 - k : k));
                if (!isFloat) return unit == 1 ? static_cast<double>(v) : static_cast<double>(v >> (8 * (unit - 2))); // au-delà de 16 bits : les 16 du haut
                if (unit == 2) return halfToFloat(static_cast<uint16_t>(v));
                if (unit == 4) {
                    const auto u = static_cast<uint32_t>(v);
                    float x;
                    std::memcpy(&x, &u, 4);
                    return x;
                }
                double x;
                std::memcpy(&x, &v, 8);
                return x;
            };
            const double full = isFloat ? 1.0 : bits < 8 ? (1 << bits) - 1 : bits == 8 ? 255.0 : 65535.0;
            for (int y = 0; y < chunkRows && cy + y < h; ++y) {
                const uint8_t* line = raw.data() + static_cast<size_t>(y) * rowBytes;
                for (int x = 0; x < cw && cx + x < w; ++x) {
                    const size_t pixel = static_cast<size_t>(cy + y) * static_cast<size_t>(w) + static_cast<size_t>(cx + x);
                    uint8_t* dst = out.px.data() + pixel * stride;
                    for (int s = 0; s < chunkSpp; ++s) {
                        const int channel = planar ? plane : s;
                        double v = sampleAt(line, static_cast<size_t>(x) * static_cast<size_t>(chunkSpp) + static_cast<size_t>(s));
                        if (channel < colors) {
                            if (palette) {
                                const size_t k = static_cast<size_t>(v);
                                if (k < table.size()) std::memcpy(dst, table[k].data(), 3);
                                continue;
                            }
                            if (bits < 8) v = std::round(v * 255.0 / full);
                            if (photometric == 0) v = isFloat ? 1.0 - v : (bits <= 8 ? 255.0 : 65535.0) - v;
                            if (f.mode == ColorMode::Lab && channel > 0) v = bits == 8 ? (photometric == 8 ? static_cast<int>(v) ^ 0x80 : v) : labFromFile(static_cast<uint16_t>(v), photometric == 8);
                        } else if (channel != alphaAt) {
                            const auto e = std::find(extraAt.begin(), extraAt.end(), channel);
                            if (e != extraAt.end()) {
                                const double n = std::clamp(v / full, 0.0, 1.0);
                                out.extras[static_cast<size_t>(e - extraAt.begin())].a[pixel] = static_cast<float>(n);
                            }
                            continue;
                        } else if (bits < 8) {
                            v = std::round(v * 255.0 / full);
                        }
                        const int to = channel == alphaAt ? dstAlpha : channel;
                        uint8_t* o = dst + to * dstBytes;
                        if (f.sample == SampleType::U8) *o = static_cast<uint8_t>(v);
                        else if (f.sample == SampleType::U16) {
                            const auto u = static_cast<uint16_t>(v);
                            std::memcpy(o, &u, 2);
                        } else {
                            const auto x32 = static_cast<float>(v);
                            std::memcpy(o, &x32, 4);
                        }
                    }
                }
            }
        }
    if (!any) return fail(translate("core", "Les données du TIFF sont absentes."));
    if (missing) out.warnings.emplace_back(translate("core", "Le fichier TIFF est incomplet : les zones manquantes sont vides."));
    if (premultiplied && alphaAt >= 0 && !palette)
        for (size_t i = 0; i < out.pixels(); ++i) {
            uint8_t* p = out.at(i);
            const float a = readSample(p, f.sample, dstAlpha);
            for (int k = 0; a > 0 && a < 1 && k < dstAlpha; ++k) writeSample(p, f.sample, k, isFloat ? readSample(p, f.sample, k) / a : std::min(1.f, readSample(p, f.sample, k) / a));
        }
    if (const auto it = r.tags.find(34675); it != r.tags.end()) out.icc.assign(file.begin() + static_cast<std::ptrdiff_t>(it->second.at), file.begin() + static_cast<std::ptrdiff_t>(it->second.at + it->second.count));
    const double res = r.value(282), unit = r.value(296, 2);
    if (res > 0 && std::isfinite(res) && (unit == 2 || unit == 3)) out.dpi = unit == 3 ? res * 2.54 : res;
    out.turnUpright(static_cast<int>(r.value(274, 1)));
    if (pages > 1) out.warnings.emplace_back(translate("core", "Ce TIFF a plusieurs pages : seule la première est ouverte."));
    return true;
}

// ---------------------------------------------------------------- écriture

namespace {

// Ajoute une image et son répertoire à out ; link : où écrire le décalage de ce répertoire. Rend où écrire celui du
// suivant, 0 au-delà de 4 Go (il faudrait un BigTIFF). reduced : niveau de pyramide (NewSubfileType 1).
size_t appendTiffImage(std::vector<uint8_t>& out, const FlatImage* image, double dpiOf, TiffCompression compression, bool reduced, size_t link,
                       TiffLayout layout, TiffLayers* layers = nullptr)
{
    const PixelFormat f = image->format;
    const bool planar = layout.planar, jpeg = compression == TiffCompression::Jpeg;
    if (jpeg && (planar || image->alpha || !image->extras.empty() || !supportsTiffJpeg(f, image->width))) return 0;
    const int colors = f.colors(), bytes = sampleBytes(f.sample);
    const bool lab = f.mode == ColorMode::Lab;
    const int spp = colors + (image->alpha ? 1 : 0) + static_cast<int>(image->extras.size());
    const auto w = static_cast<size_t>(image->width), h = static_cast<size_t>(image->height);
    const int stride = planar ? 1 : spp;
    const size_t row = w * static_cast<size_t>(stride * bytes);
    const bool predict = f.sample != SampleType::F32 && (compression == TiffCompression::Lzw || compression == TiffCompression::Deflate);

    const bool big = out[0] == 'M';
    const auto u16 = [big](std::vector<uint8_t>& v, unsigned x) {
        v.push_back(static_cast<uint8_t>(big ? x >> 8 : x));
        v.push_back(static_cast<uint8_t>(big ? x : x >> 8));
    };
    const auto u32 = [&u16, big](std::vector<uint8_t>& v, uint32_t x) {
        u16(v, big ? x >> 16 : x & 0xffff);
        u16(v, big ? x & 0xffff : x >> 16);
    };
    // Bandes d'environ 256 Ko avec une compression, une seule sans
    const size_t target = (size_t{1} << 18) / std::max<size_t>(row, 1);
    size_t perStrip = compression == TiffCompression::None ? h : std::clamp<size_t>(target, 1, h);
    // Une bande JPEG complète contient des blocs de 8 ou 16 lignes, dans la limite de libjpeg.
    if (jpeg) perStrip = std::clamp<size_t>(target, 16, 65500) / 16 * 16;
    std::vector<uint32_t> offsets, sizes;
    // Ordre des bandes TIFF en mode séparé : toutes celles de la première couche avant la suivante.
    const int base = colors + (image->alpha ? 1 : 0);
    const size_t bands = (h + perStrip - 1) / perStrip;
    for (size_t band = 0; band < bands * (planar ? spp : 1); ++band) {
        const int first = int(band / bands), last = first + stride;
        const size_t y0 = (band % bands) * perStrip;
        const size_t n = std::min(perStrip, h - y0);
        std::vector<uint8_t> strip(row * n);
        for (size_t y = 0; y < n; ++y) {
            uint8_t* o = strip.data() + y * row;
            const auto put = [&](uint32_t v) {
                for (int k = 0; k < bytes; ++k) *o++ = static_cast<uint8_t>(v >> (8 * k));
            };
            for (size_t x = 0; x < w; ++x) {
                const size_t i = (y0 + y) * w + x;
                const uint8_t* p = image->at(i);
                for (int c = first; c < std::min(last, base); ++c) {
                    const uint8_t* s = p + c * bytes;
                    if (bytes == 1) put(lab && (c == 1 || c == 2) ? *s ^ 0x80u : *s);
                    else if (bytes == 2) {
                        uint16_t v;
                        std::memcpy(&v, s, 2);
                        put(lab && (c == 1 || c == 2) ? labToFile(v) : v);
                    } else {
                        uint32_t v;
                        std::memcpy(&v, s, 4);
                        put(v);
                    }
                }
                for (int c = std::max(first, base); c < last; ++c) {
                    const auto& e = image->extras[size_t(c - base)];
                    const float x32 = std::clamp(e.a[i], 0.f, 1.f);
                    if (bytes == 1) put(static_cast<uint32_t>(std::lround(x32 * 255.f)));
                    else if (bytes == 2) put(static_cast<uint32_t>(std::lround(x32 * 65535.f)));
                    else {
                        uint32_t u;
                        std::memcpy(&u, &x32, 4);
                        put(u);
                    }
                }
            }
            if (predict) {
                uint8_t* p = strip.data() + y * row;
                const auto step = static_cast<size_t>(stride);
                for (size_t i = row / static_cast<size_t>(bytes); i-- > step;) {
                    if (bytes == 1) p[i] = static_cast<uint8_t>(p[i] - p[i - step]);
                    else {
                        const unsigned v = static_cast<unsigned>(p[2 * i] | p[2 * i + 1] << 8) - static_cast<unsigned>(p[2 * (i - step)] | p[2 * (i - step) + 1] << 8);
                        p[2 * i] = static_cast<uint8_t>(v);
                        p[2 * i + 1] = static_cast<uint8_t>(v >> 8);
                    }
                }
            }
        }
        // Les différences horizontales sont calculées en petit-boutiste avant le changement d’ordre.
        if (big && bytes > 1)
            for (size_t i = 0; i < strip.size(); i += size_t(bytes)) std::reverse(strip.data() + i, strip.data() + i + bytes);
        if (jpeg) {
            strip = encodeTiffJpeg(strip, image->width, int(n), colors, layout.jpegQuality);
            if (strip.empty()) return 0;
        } else if (compression == TiffCompression::Lzw) {
            strip = lzwEncode(strip);
        } else if (compression == TiffCompression::Deflate) {
            uLongf len = compressBound(static_cast<uLong>(strip.size()));
            std::vector<uint8_t> z(len);
            compress2(z.data(), &len, strip.data(), static_cast<uLong>(strip.size()), 6);
            z.resize(len);
            strip = std::move(z);
        } else if (compression == TiffCompression::PackBits) {
            std::vector<uint8_t> z;
            for (size_t y = 0; y < n; ++y) { // une ligne ne partage pas de suite avec la suivante
                const uint8_t* p = strip.data() + y * row;
                for (size_t i = 0; i < row;) {
                    size_t run = 1;
                    while (i + run < row && run < 128 && p[i + run] == p[i]) ++run;
                    if (run > 1) {
                        z.push_back(static_cast<uint8_t>(257 - run));
                        z.push_back(p[i]);
                        i += run;
                        continue;
                    }
                    size_t k = 1;
                    while (i + k < row && k < 128 && !(i + k + 1 < row && p[i + k] == p[i + k + 1])) ++k;
                    z.push_back(static_cast<uint8_t>(k - 1));
                    z.insert(z.end(), p + i, p + i + k);
                    i += k;
                }
            }
            strip = std::move(z);
        }
        if (out.size() + strip.size() > 0xfff00000u) return 0; // au-delà de 4 Go il faudrait un BigTIFF
        offsets.push_back(static_cast<uint32_t>(out.size()));
        sizes.push_back(static_cast<uint32_t>(strip.size()));
        out.insert(out.end(), strip.begin(), strip.end());
        if (out.size() % 2) out.push_back(0);
    }

    // Répertoire : étiquettes triées ; les valeurs de plus de 4 octets vont avant lui
    struct Tag {
        uint16_t id, type;
        uint32_t count;
        std::vector<uint8_t> data;
    };
    std::vector<Tag> tags;
    const auto shorts = [&](uint16_t id, const std::vector<unsigned>& v) {
        Tag t{id, 3, static_cast<uint32_t>(v.size()), {}};
        for (unsigned x : v) u16(t.data, x);
        tags.push_back(std::move(t));
    };
    const auto longs = [&](uint16_t id, const std::vector<uint32_t>& v) {
        Tag t{id, 4, static_cast<uint32_t>(v.size()), {}};
        for (uint32_t x : v) u32(t.data, x);
        tags.push_back(std::move(t));
    };
    const int photometric = f.mode == ColorMode::Cmyk ? 5 : lab ? 8 : colors == 1 ? 1 : jpeg ? 6 : 2;
    const int code = jpeg ? 7 : compression == TiffCompression::Lzw ? 5 : compression == TiffCompression::Deflate ? 8 : compression == TiffCompression::PackBits ? 32773 : 1;
    if (reduced) longs(254, {1}); // NewSubfileType : image en résolution réduite
    longs(256, {static_cast<uint32_t>(w)});
    longs(257, {static_cast<uint32_t>(h)});
    shorts(258, std::vector<unsigned>(static_cast<size_t>(spp), static_cast<unsigned>(bytes * 8)));
    shorts(259, {static_cast<unsigned>(code)});
    shorts(262, {static_cast<unsigned>(photometric)});
    longs(273, offsets);
    shorts(277, {static_cast<unsigned>(spp)});
    longs(278, {static_cast<uint32_t>(perStrip)});
    longs(279, sizes);
    const auto dpi = static_cast<uint32_t>(std::lround(std::clamp(dpiOf > 0 ? dpiOf : 72.0, 0.001, 1e6) * 1000.0));
    for (uint16_t id : {uint16_t{282}, uint16_t{283}}) {
        Tag t{id, 5, 1, {}};
        u32(t.data, dpi);
        u32(t.data, 1000);
        tags.push_back(std::move(t));
    }
    shorts(284, {planar ? 2u : 1u});
    shorts(296, {2});
    if (predict) shorts(317, {2});
    if (spp > colors) {
        std::vector<unsigned> kinds(static_cast<size_t>(spp - colors), 0);
        if (image->alpha) kinds[0] = 2; // transparence non prémultipliée
        shorts(338, kinds);
    }
    shorts(339, std::vector<unsigned>(static_cast<size_t>(spp), f.sample == SampleType::F32 ? 3u : 1u));
    if (photometric == 6) shorts(530, {1, 1});
    if (layers && (out.size() + layers->resources.size() + layers->layers.size() > 0xfff00000u)) return 0;
    if (!reduced && !image->xmp.empty()) tags.push_back({700, 1, static_cast<uint32_t>(image->xmp.size()), {image->xmp.begin(), image->xmp.end()}});
    if (layers && !layers->resources.empty()) tags.push_back({34377, 1, static_cast<uint32_t>(layers->resources.size()), std::move(layers->resources)});
    if (!image->icc.empty()) tags.push_back({34675, 7, static_cast<uint32_t>(image->icc.size()), image->icc});
    if (layers && !layers->layers.empty()) tags.push_back({37724, 7, static_cast<uint32_t>(layers->layers.size()), std::move(layers->layers)});
    std::vector<uint8_t> dir;
    u16(dir, static_cast<unsigned>(tags.size()));
    for (Tag& t : tags) {
        u16(dir, t.id);
        u16(dir, t.type);
        u32(dir, t.count);
        if (t.data.size() > 4) {
            u32(dir, static_cast<uint32_t>(out.size()));
            out.insert(out.end(), t.data.begin(), t.data.end());
            if (out.size() % 2) out.push_back(0);
        } else {
            for (size_t i = 0; i < 4; ++i) dir.push_back(i < t.data.size() ? t.data[i] : uint8_t{0});
        }
    }
    u32(dir, 0);
    if (out.size() + dir.size() > 0xfff00000u) return 0;
    const auto first = static_cast<uint32_t>(out.size());
    for (int k = 0; k < 4; ++k) out[link + static_cast<size_t>(k)] = static_cast<uint8_t>(first >> (8 * (big ? 3 - k : k)));
    out.insert(out.end(), dir.begin(), dir.end());
    return out.size() - 4;
}

} // namespace

FlatImage halfSize(const FlatImage& image)
{
    FlatImage out;
    const int nw = std::max(1, (image.width + 1) / 2), nh = std::max(1, (image.height + 1) / 2);
    if (!out.allocate(nw, nh, image.format)) return out;
    out.alpha = image.alpha;
    out.icc = image.icc;
    out.dpi = image.dpi;
    out.table = image.table;
    const int colors = image.format.colors(), n = image.format.channels();
    const SampleType s = image.format.sample;
    std::vector<double> sums(static_cast<size_t>(n));
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) {
            std::fill(sums.begin(), sums.end(), 0.0);
            double count = 0, weight = 0;
            for (int sy = 2 * y; sy < std::min(2 * y + 2, image.height); ++sy)
                for (int sx = 2 * x; sx < std::min(2 * x + 2, image.width); ++sx) {
                    const uint8_t* p = image.at(static_cast<size_t>(sy) * static_cast<size_t>(image.width) + static_cast<size_t>(sx));
                    const double a = image.alpha ? readSample(p, s, colors) : 1.0;
                    for (int c = 0; c < n; ++c) sums[static_cast<size_t>(c)] += c == colors ? readSample(p, s, c) : readSample(p, s, c) * a;
                    count += 1;
                    weight += a;
                }
            uint8_t* o = out.at(static_cast<size_t>(y) * static_cast<size_t>(nw) + static_cast<size_t>(x));
            for (int c = 0; c < n; ++c) {
                const double v = c == colors ? sums[static_cast<size_t>(c)] / std::max(count, 1.0) : weight > 0 ? sums[static_cast<size_t>(c)] / weight : 0.0;
                writeSample(o, s, c, static_cast<float>(v));
            }
        }
    return out;
}

std::vector<uint8_t> encodeTiff(const FlatImage& src, TiffCompression compression, bool pyramid)
{
    return encodeTiff(src, compression, pyramid, nullptr);
}

std::vector<uint8_t> encodeTiff(const FlatImage& src, TiffCompression compression, bool pyramid, TiffLayers* layers, TiffLayout layout, std::string* error)
{
    if (src.width <= 0 || src.height <= 0 || src.px.empty()) return {};
    FlatImage converted;
    const FlatImage* image = &src;
    if (src.format.mode == ColorMode::Lab && src.format.sample == SampleType::F32) { // le TIFF n'a pas de Lab flottant
        converted = src;
        toSample(converted, SampleType::U16);
        image = &converted;
    }
    std::vector<uint8_t> out{'I', 'I', 42, 0, 0, 0, 0, 0};
    const bool bigEndian = layout.bigEndian(layers != nullptr);
    if (layers && !setTiffLayerByteOrder(*layers, bigEndian)) {
        if (error) *error = translate("core", "Impossible de convertir les calques TIFF dans cet ordre d’octets. Choisissez l’ordre Macintosh.");
        return {};
    }
    if (bigEndian) out = {'M', 'M', 0, 42, 0, 0, 0, 0};
    size_t link = appendTiffImage(out, image, src.dpi, compression, false, 4, layout, layers);
    if (!link) return {};
    // La pyramide d'images : chaque niveau la moitié du précédent, jusqu'à 64 pixels sur le grand côté
    FlatImage level;
    const FlatImage* previous = image;
    while (pyramid && std::max(previous->width, previous->height) > 64) {
        FlatImage next = halfSize(*previous);
        if (next.px.empty()) return {};
        level = std::move(next);
        previous = &level;
        link = appendTiffImage(out, &level, level.dpi, compression, true, link, layout);
        if (!link) return {};
    }
    return out;
}

} // namespace img

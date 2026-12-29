#include "gif.h"

#include <algorithm>
#include <iterator>
#include <string_view>
#include <unordered_map>

namespace img {

namespace {

struct BitWriter {
    std::vector<uint8_t> bytes;
    uint32_t acc = 0;
    int bits = 0;
    void put(uint32_t code, int size)
    {
        acc |= code << bits;
        bits += size;
        while (bits >= 8) {
            bytes.push_back(static_cast<uint8_t>(acc & 0xff));
            acc >>= 8;
            bits -= 8;
        }
    }
    void flush()
    {
        if (bits > 0) bytes.push_back(static_cast<uint8_t>(acc & 0xff));
        acc = 0, bits = 0;
    }
};

void put16(std::vector<uint8_t>& o, int v)
{
    o.push_back(static_cast<uint8_t>(v & 0xff));
    o.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

// Table des couleurs : une puissance de deux, au moins 4 entrées (taille minimale des codes LZW : 2)
int tableDepth(const std::vector<Rgba8>& palette)
{
    int depth = 1;
    while ((1 << depth) < static_cast<int>(std::max<size_t>(palette.size(), 2)) && depth < 8) ++depth;
    return std::max(depth, 2);
}

void putTable(std::vector<uint8_t>& out, const std::vector<Rgba8>& palette, int depth)
{
    for (int i = 0; i < 1 << depth; ++i) {
        const Rgba8 c = i < static_cast<int>(palette.size()) ? palette[static_cast<size_t>(i)] : Rgba8{0, 0, 0, 255};
        out.push_back(c.r), out.push_back(c.g), out.push_back(c.b);
    }
}

// Les n premiers indices, en sous-blocs
void putPixels(std::vector<uint8_t>& out, const std::vector<uint8_t>& indices, size_t n, int depth)
{
    const int tableSize = 1 << depth;
    // LZW à longueur de code variable
    const int minCode = depth;
    const uint32_t clear = 1u << minCode, end = clear + 1;
    BitWriter bw;
    int size = minCode + 1;
    uint32_t next = end + 1;
    std::unordered_map<uint32_t, uint32_t> dict; // (préfixe << 8 | octet) → code
    dict.reserve(8192);
    bw.put(clear, size);
    uint32_t prefix = std::min<uint32_t>(indices[0], static_cast<uint32_t>(tableSize - 1));
    for (size_t i = 1; i < n; ++i) {
        const uint32_t k = std::min<uint32_t>(indices[i], static_cast<uint32_t>(tableSize - 1));
        const uint32_t key = (prefix << 8) | k;
        if (const auto it = dict.find(key); it != dict.end()) {
            prefix = it->second;
            continue;
        }
        bw.put(prefix, size);
        if (next < 4096) {
            dict.emplace(key, next++);
            if (next > (1u << size) && size < 12) ++size;
        } else { // table pleine : on repart
            bw.put(clear, size);
            dict.clear();
            size = minCode + 1;
            next = end + 1;
        }
        prefix = k;
    }
    bw.put(prefix, size);
    bw.put(end, size);
    bw.flush();
    out.push_back(static_cast<uint8_t>(minCode));
    for (size_t i = 0; i < bw.bytes.size(); i += 255) { // sous-blocs de 255 octets au plus
        const size_t len = std::min<size_t>(255, bw.bytes.size() - i);
        out.push_back(static_cast<uint8_t>(len));
        out.insert(out.end(), bw.bytes.begin() + static_cast<std::ptrdiff_t>(i), bw.bytes.begin() + static_cast<std::ptrdiff_t>(i + len));
    }
    out.push_back(0);
}

void putHeader(std::vector<uint8_t>& out, int w, int h, int flags)
{
    const char header[] = "GIF89a";
    out.insert(out.end(), header, header + 6);
    put16(out, w);
    put16(out, h);
    out.push_back(static_cast<uint8_t>(flags));
    out.push_back(0); // couleur de fond
    out.push_back(0); // rapport d'aspect
}

void putDescriptor(std::vector<uint8_t>& out, int w, int h, int flags)
{
    out.push_back(0x2c);
    put16(out, 0);
    put16(out, 0);
    put16(out, w);
    put16(out, h);
    out.push_back(static_cast<uint8_t>(flags));
}

} // namespace

std::vector<uint8_t> encodeGif(int w, int h, const std::vector<uint8_t>& source, const std::vector<Rgba8>& palette, int transparent, bool interlaced)
{
    std::vector<uint8_t> out;
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535 || source.size() < static_cast<size_t>(w) * static_cast<size_t>(h)) return out;
    std::vector<uint8_t> reordered;
    if (interlaced) { // lignes 0, 8, 16… ; 4, 12… ; 2, 6… ; 1, 3…
        reordered.reserve(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (const auto [start, step] : {std::pair{0, 8}, std::pair{4, 8}, std::pair{2, 4}, std::pair{1, 2}})
            for (int y = start; y < h; y += step)
                reordered.insert(reordered.end(), source.begin() + static_cast<std::ptrdiff_t>(y) * w, source.begin() + static_cast<std::ptrdiff_t>(y + 1) * w);
    }
    const std::vector<uint8_t>& indices = interlaced ? reordered : source;
    const int depth = tableDepth(palette), tableSize = 1 << depth;
    putHeader(out, w, h, 0x80 | ((depth - 1) << 4) | (depth - 1)); // table globale, résolution, taille
    putTable(out, palette, depth);
    if (transparent >= 0 && transparent < tableSize) { // extension de contrôle graphique
        const uint8_t gce[] = {0x21, 0xf9, 0x04, 0x01, 0, 0, static_cast<uint8_t>(transparent), 0};
        out.insert(out.end(), gce, gce + 8);
    }
    putDescriptor(out, w, h, interlaced ? 0x40 : 0);
    putPixels(out, indices, static_cast<size_t>(w) * static_cast<size_t>(h), depth);
    out.push_back(0x3b); // fin
    return out;
}

GifAnimation::GifAnimation(int w, int h) : w_(w), h_(h)
{
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535) return;
    putHeader(out_, w, h, 0x70); // chaque image a sa table
    const uint8_t loop[] = {0x21, 0xff, 0x0b, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 3, 1, 0, 0, 0};
    out_.insert(out_.end(), std::begin(loop), std::end(loop));
}

bool GifAnimation::add(const std::vector<uint8_t>& indices, const std::vector<Rgba8>& palette, int transparent, int delay)
{
    const size_t n = static_cast<size_t>(w_) * static_cast<size_t>(h_);
    if (out_.empty() || indices.size() < n) return false;
    const int depth = tableDepth(palette);
    const bool clear = transparent >= 0 && transparent < 1 << depth;
    // Une image à trous s'efface avant la suivante, sinon elle se verrait à travers (PhotoCraft #3061)
    const uint8_t control[] = {0x21, 0xf9, 0x04, static_cast<uint8_t>(((clear ? 2 : 1) << 2) | (clear ? 1 : 0))};
    out_.insert(out_.end(), std::begin(control), std::end(control));
    put16(out_, std::clamp(delay, 1, 65535));
    out_.push_back(static_cast<uint8_t>(clear ? transparent : 0));
    out_.push_back(0);
    putDescriptor(out_, w_, h_, 0x80 | (depth - 1));
    putTable(out_, palette, depth);
    putPixels(out_, indices, n, depth);
    return true;
}

std::vector<uint8_t> GifAnimation::finish()
{
    if (!out_.empty()) out_.push_back(0x3b);
    return std::move(out_);
}

bool gifFirstFrame(const std::vector<uint8_t>& d, int& x, int& y, int& w, int& h)
{
    if (d.size() < 13 || std::string_view(reinterpret_cast<const char*>(d.data()), 4) != "GIF8") return false;
    size_t p = 13 + (d[10] & 0x80 ? size_t(3) << ((d[10] & 7) + 1) : 0);
    while (p + 1 < d.size() && d[p] == 0x21) { // extensions
        p += 2;
        while (p < d.size() && d[p]) p += d[p] + 1u;
        ++p;
    }
    if (p + 9 > d.size() || d[p] != 0x2c) return false;
    const auto u16 = [&](size_t at) { return d[at] | (d[at + 1] << 8); };
    x = u16(p + 1), y = u16(p + 3), w = u16(p + 5), h = u16(p + 7);
    return true;
}

bool decodeGif(const std::vector<uint8_t>& d, int& w, int& h, std::vector<uint8_t>& indices, std::vector<Rgba8>& palette, int& transparent)
{
    transparent = -1;
    if (d.size() < 13 || std::string_view(reinterpret_cast<const char*>(d.data()), 6) != "GIF89a") return false;
    size_t p = 6;
    const auto u16 = [&](size_t at) { return d[at] | (d[at + 1] << 8); };
    w = u16(p), h = u16(p + 2);
    const uint8_t flags = d[p + 4];
    p += 7;
    palette.clear();
    if (flags & 0x80) {
        const int count = 1 << ((flags & 7) + 1);
        if (p + static_cast<size_t>(count) * 3 > d.size()) return false;
        for (int i = 0; i < count; ++i, p += 3) palette.push_back({d[p], d[p + 1], d[p + 2], 255});
    }
    while (p < d.size()) {
        const uint8_t b = d[p++];
        if (b == 0x21) { // extension
            const uint8_t label = d[p++];
            if (label == 0xf9 && p + 5 < d.size() && (d[p + 1] & 1)) transparent = d[p + 4];
            while (p < d.size() && d[p]) p += d[p] + 1u;
            ++p;
        } else if (b == 0x2c) {
            if (p + 9 > d.size()) return false;
            p += 9;
            const int minCode = d[p++];
            std::vector<uint8_t> data;
            while (p < d.size() && d[p]) {
                const size_t len = d[p++];
                data.insert(data.end(), d.begin() + static_cast<std::ptrdiff_t>(p), d.begin() + static_cast<std::ptrdiff_t>(std::min(p + len, d.size())));
                p += len;
            }
            const uint32_t clear = 1u << minCode, end = clear + 1;
            std::vector<std::vector<uint8_t>> table;
            const auto reset = [&] {
                table.assign(clear + 2, {});
                for (uint32_t i = 0; i < clear; ++i) table[i] = {static_cast<uint8_t>(i)};
            };
            reset();
            int size = minCode + 1;
            uint32_t acc = 0;
            int bits = 0;
            size_t at = 0;
            std::vector<uint8_t> prev;
            indices.clear();
            while (true) {
                while (bits < size && at < data.size()) acc |= static_cast<uint32_t>(data[at++]) << bits, bits += 8;
                if (bits < size) break;
                const uint32_t code = acc & ((1u << size) - 1);
                acc >>= size, bits -= size;
                if (code == clear) {
                    reset();
                    size = minCode + 1;
                    prev.clear();
                    continue;
                }
                if (code == end) break;
                std::vector<uint8_t> entry;
                if (code < table.size()) entry = table[code];
                else if (code == table.size() && !prev.empty()) entry = prev, entry.push_back(prev[0]);
                else return false;
                indices.insert(indices.end(), entry.begin(), entry.end());
                if (!prev.empty() && table.size() < 4096) {
                    std::vector<uint8_t> add = prev;
                    add.push_back(entry[0]);
                    table.push_back(std::move(add));
                    if (table.size() == (1u << size) && size < 12) ++size;
                }
                prev = std::move(entry);
            }
            return indices.size() >= static_cast<size_t>(w) * static_cast<size_t>(h);
        } else {
            break;
        }
    }
    return false;
}

} // namespace img

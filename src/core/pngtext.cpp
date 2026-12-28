#include "pngtext.h"

#include <cstring>
#include <zlib.h>

namespace img {

namespace {

const uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

void put32(std::vector<uint8_t>& o, uint32_t v)
{
    for (int s = 24; s >= 0; s -= 8) o.push_back(static_cast<uint8_t>(v >> s));
}

std::optional<std::string> inflateAll(const uint8_t* data, size_t size)
{
    z_stream z{};
    if (inflateInit(&z) != Z_OK) return std::nullopt;
    z.next_in = const_cast<Bytef*>(data);
    z.avail_in = static_cast<uInt>(size);
    std::string out;
    char buf[16384];
    int r = Z_OK;
    while (r == Z_OK) {
        z.next_out = reinterpret_cast<Bytef*>(buf);
        z.avail_out = sizeof buf;
        r = inflate(&z, Z_NO_FLUSH);
        out.append(buf, sizeof buf - z.avail_out);
        if (out.size() > (64u << 20)) break; // au plus 64 Mo de texte
    }
    inflateEnd(&z);
    if (r != Z_STREAM_END) return std::nullopt;
    return out;
}

} // namespace

// Un bloc ajouté après l'en-tête IHDR
static std::vector<uint8_t> pngWithChunk(const std::vector<uint8_t>& png, const char* type, const std::vector<uint8_t>& body)
{
    if (png.size() < 33 || std::memcmp(png.data(), kSignature, 8) != 0 || std::memcmp(png.data() + 12, "IHDR", 4) != 0) return {};
    const size_t afterHeader = 8 + 12 + be32(png.data() + 8);
    if (afterHeader > png.size()) return {};
    std::vector<uint8_t> chunk;
    put32(chunk, static_cast<uint32_t>(body.size()));
    chunk.insert(chunk.end(), type, type + 4);
    chunk.insert(chunk.end(), body.begin(), body.end());
    put32(chunk, static_cast<uint32_t>(crc32(0, chunk.data() + 4, static_cast<uInt>(body.size() + 4))));
    std::vector<uint8_t> out(png.begin(), png.begin() + static_cast<std::ptrdiff_t>(afterHeader));
    out.insert(out.end(), chunk.begin(), chunk.end());
    out.insert(out.end(), png.begin() + static_cast<std::ptrdiff_t>(afterHeader), png.end());
    return out;
}

std::vector<uint8_t> pngWithText(const std::vector<uint8_t>& png, const std::string& key, const std::string& utf8)
{
    // iTXt : clé, 0, compression (0), méthode (0), langue vide, 0, clé traduite vide, 0, texte UTF-8
    std::vector<uint8_t> body(key.begin(), key.end());
    for (uint8_t b : {0, 0, 0, 0, 0}) body.push_back(b);
    body.insert(body.end(), utf8.begin(), utf8.end());
    return pngWithChunk(png, "iTXt", body);
}

std::vector<uint8_t> pngWithExif(const std::vector<uint8_t>& png, const std::vector<uint8_t>& exif) { return pngWithChunk(png, "eXIf", exif); }
std::vector<uint8_t> pngWithStereo(const std::vector<uint8_t>& png, int mode) { return pngWithChunk(png, "sTER", {static_cast<uint8_t>(mode)}); }

std::optional<std::string> pngText(std::span<const uint8_t> png, const std::string& key)
{
    if (png.size() < 8 || std::memcmp(png.data(), kSignature, 8) != 0) return std::nullopt;
    size_t p = 8;
    while (p + 12 <= png.size()) {
        const uint32_t len = be32(png.data() + p);
        if (len > png.size() - p - 12) break;
        const uint8_t* type = png.data() + p + 4;
        const uint8_t* data = png.data() + p + 8;
        const bool itxt = std::memcmp(type, "iTXt", 4) == 0, text = std::memcmp(type, "tEXt", 4) == 0;
        if ((itxt || text) && len > key.size() && std::memcmp(data, key.data(), key.size()) == 0 && data[key.size()] == 0) {
            size_t q = key.size() + 1;
            if (text) return std::string(reinterpret_cast<const char*>(data + q), len - q);
            if (q + 2 > len) return std::nullopt;
            const bool compressed = data[q] != 0;
            q += 2;
            for (int skip = 0; skip < 2; ++skip) { // langue, clé traduite
                while (q < len && data[q] != 0) ++q;
                ++q;
            }
            if (q > len) return std::nullopt;
            if (!compressed) return std::string(reinterpret_cast<const char*>(data + q), len - q);
            return inflateAll(data + q, len - q);
        }
        if (std::memcmp(type, "IEND", 4) == 0) break;
        p += 12 + len;
    }
    return std::nullopt;
}

} // namespace img

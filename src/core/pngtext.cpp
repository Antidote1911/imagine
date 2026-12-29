#include "pngtext.h"

#include <algorithm>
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

std::optional<std::string> inflateAll(const uint8_t* data, size_t size, size_t most = size_t{64} << 20, bool* over = nullptr)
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
        if (out.size() > most) { // au plus 64 Mo de texte
            if (over) *over = true;
            break;
        }
    }
    inflateEnd(&z);
    if (r != Z_STREAM_END || out.size() > most) return std::nullopt;
    return out;
}

const char kXmpKeyword[] = "XML:com.adobe.xmp";

std::string fromLatin1(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80) out += ch;
        else out += static_cast<char>(0xC0 | c >> 6), out += static_cast<char>(0x80 | (c & 0x3F));
    }
    return out;
}

// nullopt : un caractère hors du latin-1
std::optional<std::string> toLatin1(std::string_view s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out += s[i];
            continue;
        }
        if ((c != 0xC2 && c != 0xC3) || i + 1 >= s.size() || (static_cast<unsigned char>(s[i + 1]) & 0xC0) != 0x80) return std::nullopt;
        out += static_cast<char>((c & 3) << 6 | (static_cast<unsigned char>(s[++i]) & 0x3F));
    }
    return out;
}

bool validUtf8(std::string_view s)
{
    for (size_t i = 0; i < s.size();) {
        const auto c = static_cast<unsigned char>(s[i]);
        const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        if (!n || n > s.size() - i) return false;
        uint32_t code = n == 1 ? c : c & (0x7F >> n);
        for (size_t k = 1; k < n; ++k) {
            const auto next = static_cast<unsigned char>(s[i + k]);
            if ((next & 0xC0) != 0x80) return false;
            code = code << 6 | (next & 0x3F);
        }
        if ((n == 3 && (code < 0x800 || (code >= 0xD800 && code < 0xE000))) || (n == 4 && (code < 0x10000 || code > 0x10FFFF))) return false;
        i += n;
    }
    return true;
}

// De 1 à 79 caractères visibles du latin-1, espace comprise
bool pngKeyword(std::string_view latin1)
{
    return !latin1.empty() && latin1.size() <= 79 && std::ranges::all_of(latin1, [](char ch) {
        const auto c = static_cast<unsigned char>(ch);
        return (c >= 32 && c <= 126) || c >= 161;
    });
}

constexpr std::pair<const char*, std::string Document::FileInfo::*> kInfoTexts[] = {{"Title", &Document::FileInfo::title},
                                                                                    {"Author", &Document::FileInfo::author},
                                                                                    {"Description", &Document::FileInfo::description},
                                                                                    {"Copyright", &Document::FileInfo::copyright}};

} // namespace

static void addChunk(std::vector<uint8_t>& out, const char* type, std::string_view body)
{
    put32(out, static_cast<uint32_t>(body.size()));
    const size_t at = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), body.begin(), body.end());
    put32(out, static_cast<uint32_t>(crc32(0, out.data() + at, static_cast<uInt>(body.size() + 4))));
}

// Des blocs ajoutés après l'en-tête IHDR
static std::vector<uint8_t> pngWithChunks(const std::vector<uint8_t>& png, const std::vector<uint8_t>& chunks)
{
    if (png.size() < 33 || std::memcmp(png.data(), kSignature, 8) != 0 || std::memcmp(png.data() + 12, "IHDR", 4) != 0) return {};
    const size_t afterHeader = 8 + 12 + be32(png.data() + 8);
    if (afterHeader > png.size()) return {};
    std::vector<uint8_t> out(png.begin(), png.begin() + static_cast<std::ptrdiff_t>(afterHeader));
    out.insert(out.end(), chunks.begin(), chunks.end());
    out.insert(out.end(), png.begin() + static_cast<std::ptrdiff_t>(afterHeader), png.end());
    return out;
}

static std::vector<uint8_t> pngWithChunk(const std::vector<uint8_t>& png, const char* type, const std::vector<uint8_t>& body)
{
    std::vector<uint8_t> chunk;
    addChunk(chunk, type, {reinterpret_cast<const char*>(body.data()), body.size()});
    return pngWithChunks(png, chunk);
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
        const bool itxt = std::memcmp(type, "iTXt", 4) == 0, text = std::memcmp(type, "tEXt", 4) == 0, packed = std::memcmp(type, "zTXt", 4) == 0;
        if ((itxt || text || packed) && len > key.size() && std::memcmp(data, key.data(), key.size()) == 0 && data[key.size()] == 0) {
            size_t q = key.size() + 1;
            if (text) return std::string(reinterpret_cast<const char*>(data + q), len - q);
            if (packed) return q < len && data[q] == 0 ? inflateAll(data + q + 1, len - q - 1) : std::nullopt;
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

PngTexts pngTexts(std::span<const uint8_t> png, size_t most)
{
    PngTexts out;
    if (png.size() < 8 || std::memcmp(png.data(), kSignature, 8) != 0) return out;
    size_t left = most;
    for (size_t p = 8; png.size() - p >= 12;) {
        const uint32_t len = be32(png.data() + p);
        if (len > png.size() - p - 12) break;
        const uint8_t* type = png.data() + p + 4;
        const std::string_view body(reinterpret_cast<const char*>(type + 4), len);
        p += 12 + size_t{len};
        if (std::memcmp(type, "IEND", 4) == 0) break;
        const bool itxt = std::memcmp(type, "iTXt", 4) == 0, packed = std::memcmp(type, "zTXt", 4) == 0;
        if (!itxt && !packed && std::memcmp(type, "tEXt", 4) != 0) continue;
        if (crc32(0, type, static_cast<uInt>(len + 4)) != be32(type + 4 + len)) continue;
        const size_t zero = body.find('\0');
        if (zero == std::string_view::npos || zero == 0 || zero > 79) continue;
        const std::string_view key = body.substr(0, zero);
        if (key == kXmpKeyword) continue;
        std::string_view value = body.substr(zero + 1);
        bool deflated = packed;
        if (packed) {
            if (value.empty() || value[0] != 0) continue;
            value.remove_prefix(1);
        } else if (itxt) {
            if (value.size() < 2 || static_cast<unsigned char>(value[0]) > 1 || (value[0] && value[1])) continue;
            deflated = value[0] != 0;
            value.remove_prefix(2);
            const size_t language = value.find('\0'), translated = language == std::string_view::npos ? language : value.find('\0', language + 1);
            if (translated == std::string_view::npos) continue;
            value.remove_prefix(translated + 1);
        }
        std::string text, name = fromLatin1(key);
        bool over = !deflated && value.size() > left;
        if (deflated) {
            auto all = inflateAll(reinterpret_cast<const uint8_t*>(value.data()), value.size(), left, &over);
            if (!all && !over) continue; // coupé ou abîmé : jamais une partie du texte
            if (all) text = std::move(*all);
        } else if (!over) {
            text.assign(value);
        }
        if (!over && itxt && !validUtf8(text)) continue;
        if (!over && !itxt) text = fromLatin1(text);
        if (over || name.size() + text.size() > left) {
            out.cut = true;
            continue;
        }
        left -= name.size() + text.size();
        out.entries.emplace_back(std::move(name), std::move(text));
    }
    return out;
}

std::vector<uint8_t> pngWithTexts(const std::vector<uint8_t>& png, const TextMetadata& texts)
{
    std::vector<uint8_t> chunks;
    for (const auto& [key, value] : texts) {
        const std::optional<std::string> name = toLatin1(key), plain = toLatin1(value);
        if (!name || !pngKeyword(*name) || *name == kXmpKeyword || value.size() > (size_t{1} << 30)) continue;
        const bool latin = plain && plain->find('\0') == std::string::npos;
        if (!latin && !validUtf8(value)) continue;
        addChunk(chunks, latin ? "tEXt" : "iTXt", *name + std::string(latin ? 1 : 5, '\0') + (latin ? *plain : value));
    }
    return pngWithChunks(png, chunks);
}

void fillFileInfo(Document::FileInfo& info, const TextMetadata& texts)
{
    for (const auto& [key, field] : kInfoTexts)
        if ((info.*field).empty())
            if (const auto it = std::ranges::find(texts, key, &TextMetadata::value_type::first); it != texts.end()) info.*field = it->second;
}

TextMetadata textsWithFileInfo(TextMetadata texts, const Document::FileInfo& info)
{
    for (const auto& [key, field] : kInfoTexts) {
        const std::string& now = info.*field;
        if (std::ranges::any_of(texts, [&, k = key](const auto& t) { return t.first == k && t.second == now; })) continue;
        bool first = !now.empty(); // le premier prend la nouvelle valeur, ses doublons partent ; un champ vidé n'en garde aucun
        std::erase_if(texts, [&, k = key](auto& t) {
            if (t.first != k) return false;
            if (!std::exchange(first, false)) return true;
            t.second = now;
            return false;
        });
    }
    return texts;
}

} // namespace img

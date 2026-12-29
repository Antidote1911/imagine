// Radiance HDR (RGBE) et OpenEXR à plat, en lumière linéaire sur 32 bits (règles de craft image-codecs, codecs/exr et
// craft-hdr). OpenEXR : lignes ou tuiles, sans compression, RLE, ZIP ou PIZ, et parties profondes fondues ; écrit en ZIP par 16 lignes.
#include "imagefile.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstring>
#include <numeric>
#include <string_view>
#include <utility>

namespace img {

namespace {
constexpr uint8_t kExrMagic[4] = {0x76, 0x2f, 0x31, 0x01};

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint64_t le64(const uint8_t* p) { return le32(p) | static_cast<uint64_t>(le32(p + 4)) << 32; }
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }

float half(uint16_t h)
{
    const int e = (h >> 10) & 31, m = h & 1023;
    const float v = e == 0 ? std::ldexp(static_cast<float>(m), -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(static_cast<float>(m + 1024), e - 25);
    return h & 0x8000 ? -v : v;
}
} // namespace

// ================================================================ Radiance HDR

bool isHdr(const std::vector<uint8_t>& f) { return f.size() > 10 && (!std::memcmp(f.data(), "#?RADIANCE", 10) || !std::memcmp(f.data(), "#?RGBE", 6)); }

bool decodeHdr(const std::vector<uint8_t>& f, FlatImage& out, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    if (!isHdr(f)) return fail(translate("core", "Ce n'est pas un fichier Radiance HDR."));
    size_t at = 0;
    const auto line = [&](std::string& l) {
        l.clear();
        while (at < f.size() && f[at] != '\n' && l.size() < 4096) l += static_cast<char>(f[at++]);
        return at < f.size() && f[at++] == '\n';
    };
    std::string l;
    for (;;) {
        if (!line(l)) return fail(translate("core", "En-tête du fichier HDR incomplet."));
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (l.empty()) break;
        if (l.rfind("FORMAT=", 0) == 0 && l.find("32-bit_rle_rgbe") == std::string::npos) return fail(translate("core", "Ce fichier HDR n'est pas en RGBE : non pris en charge."));
    }
    if (!line(l)) return fail(translate("core", "Dimensions du fichier HDR absentes."));
    char s1 = 0, a1 = 0, s2 = 0, a2 = 0;
    int n1 = 0, n2 = 0;
    if (std::sscanf(l.c_str(), " %c%c %d %c%c %d", &s1, &a1, &n1, &s2, &a2, &n2) != 6 || n1 <= 0 || n2 <= 0 || a1 == a2 || (a1 != 'X' && a1 != 'Y') || (a2 != 'X' && a2 != 'Y'))
        return fail(translate("core", "Dimensions du fichier HDR invalides."));
    // Le premier axe compte les lignes du fichier, le second les pixels de chaque ligne
    const bool rowsAreY = a1 == 'Y';
    const int w = rowsAreY ? n2 : n1, h = rowsAreY ? n1 : n2;
    if (static_cast<double>(n1) * n2 > static_cast<double>(f.size()) * 64 + 65536) return fail(translate("core", "Le fichier HDR est incomplet."));
    if (!out.allocate(w, h, {ColorMode::Rgb, SampleType::F32})) return fail(translate("core", "Image trop grande."));
    std::vector<uint8_t> row(static_cast<size_t>(n2) * 4);
    for (int j = 0; j < n1; ++j) {
        if (n2 >= 8 && n2 <= 32767 && at + 4 <= f.size() && f[at] == 2 && f[at + 1] == 2 && (f[at + 2] << 8 | f[at + 3]) == n2) {
            at += 4;
            for (size_t c = 0; c < 4; ++c)
                for (size_t i = 0; i < static_cast<size_t>(n2);) {
                    if (at >= f.size()) return fail(translate("core", "Le fichier HDR est incomplet."));
                    size_t k = f[at++];
                    const bool run = k > 128;
                    if (run) k -= 128;
                    if (!k || i + k > static_cast<size_t>(n2) || at + (run ? 1 : k) > f.size()) return fail(translate("core", "Données du fichier HDR invalides."));
                    for (size_t e = i + k; i < e; ++i) row[i * 4 + c] = run ? f[at] : f[at++];
                    if (run) ++at;
                }
        } else { // pixels entiers, une suite notée 1 1 1 n
            int shift = 0;
            for (size_t i = 0; i < static_cast<size_t>(n2);) {
                if (at + 4 > f.size()) return fail(translate("core", "Le fichier HDR est incomplet."));
                const uint8_t* p = f.data() + at;
                at += 4;
                if (p[0] == 1 && p[1] == 1 && p[2] == 1) {
                    const size_t k = shift < 24 ? static_cast<size_t>(p[3]) << shift : 0;
                    if (!i || i + k > static_cast<size_t>(n2)) return fail(translate("core", "Données du fichier HDR invalides."));
                    for (size_t e = i + k; i < e; ++i) std::memcpy(&row[i * 4], &row[i * 4 - 4], 4);
                    shift += 8;
                } else {
                    std::memcpy(&row[i++ * 4], p, 4);
                    shift = 0;
                }
            }
        }
        for (int i = 0; i < n2; ++i) {
            int x = rowsAreY ? i : j, y = rowsAreY ? j : i;
            if ((rowsAreY ? s2 : s1) == '-') x = w - 1 - x;
            if ((rowsAreY ? s1 : s2) == '+') y = h - 1 - y;
            const uint8_t* p = &row[static_cast<size_t>(i) * 4];
            const float k = p[3] ? std::ldexp(1.f, p[3] - 136) : 0.f;
            const float v[4] = {static_cast<float>(p[0]) * k, static_cast<float>(p[1]) * k, static_cast<float>(p[2]) * k, 1.f};
            std::memcpy(out.at(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)), v, 16);
        }
    }
    out.icc = IccProfile::builtin("linear-srgb")->bytes(); // ces fichiers n'ont pas de profil : lumière linéaire
    return true;
}

std::vector<uint8_t> encodeHdr(const FlatImage& image)
{
    const std::string head = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " + std::to_string(image.height) + " +X " + std::to_string(image.width) + "\n";
    std::vector<uint8_t> out(head.begin(), head.end());
    const auto w = static_cast<size_t>(image.width);
    const bool gray = image.format.colors() == 1, rle = w >= 8 && w <= 32767;
    std::vector<uint8_t> row(w * 4);
    for (size_t y = 0; y < static_cast<size_t>(image.height); ++y) {
        for (size_t x = 0; x < w; ++x) {
            const uint8_t* p = image.at(y * w + x);
            float v[3], most = 0;
            for (int c = 0; c < 3; ++c) {
                v[c] = readSample(p, image.format.sample, gray ? 0 : c);
                if (!(v[c] > 0)) v[c] = 0; // ni négatif ni NaN dans ce format
                v[c] = std::min(v[c], 1.6e38f);
                most = std::max(most, v[c]);
            }
            int e = 0;
            if (most > 0) std::frexp(most, &e); // most = m · 2^e, m de 0,5 à 1
            uint8_t* o = &row[x * 4];
            if (!(most > 0) || e < -127) {
                std::memset(o, 0, 4);
                continue;
            }
            for (int c = 0; c < 3; ++c) o[c] = static_cast<uint8_t>(std::min(255.f, std::trunc(std::ldexp(v[c], 8 - e))));
            o[3] = static_cast<uint8_t>(e + 128);
        }
        if (!rle) {
            out.insert(out.end(), row.begin(), row.end());
            continue;
        }
        out.insert(out.end(), {2, 2, static_cast<uint8_t>(w >> 8), static_cast<uint8_t>(w)});
        for (size_t c = 0; c < 4; ++c)
            for (size_t i = 0; i < w;) {
                const auto same = [&](size_t from) { // longueur de la suite qui commence là
                    size_t k = 1;
                    while (from + k < w && k < 127 && row[(from + k) * 4 + c] == row[from * 4 + c]) ++k;
                    return k;
                };
                if (const size_t k = same(i); k >= 4) {
                    out.push_back(static_cast<uint8_t>(128 + k));
                    out.push_back(row[i * 4 + c]);
                    i += k;
                } else {
                    size_t n = 1;
                    while (i + n < w && n < 128 && same(i + n) < 4) ++n;
                    out.push_back(static_cast<uint8_t>(n));
                    for (size_t q = 0; q < n; ++q) out.push_back(row[(i + q) * 4 + c]);
                    i += n;
                }
            }
    }
    return out;
}

// ================================================================ OpenEXR

namespace {

struct ExrChannel {
    std::string name;
    int type = 1; // 0 entier, 1 flottant 16 bits, 2 flottant 32 bits
    int xs = 1, ys = 1;
    size_t bytes() const { return type == 1 ? 2 : 4; }
};
struct ExrPart {
    std::vector<ExrChannel> channels;
    int compression = 0;
    int data[4] = {0, 0, -1, -1}, display[4] = {0, 0, -1, -1};
    bool tiled = false, deep = false;
    uint32_t tileW = 0, tileH = 0;
    int tileMode = 0;
    uint32_t chunkCount = 0;
    IccProfilePtr space; // l'espace linéaire de l'attribut « chromaticities »
    std::string name, view; // attributs « name » et « view » (fichiers à plusieurs parties, stéréo)
    int width() const { return static_cast<int>(static_cast<int64_t>(data[2]) - data[0] + 1); }
    int height() const { return static_cast<int>(static_cast<int64_t>(data[3]) - data[1] + 1); }
};

int linesPerChunk(int c) { return c == 3 ? 16 : c == 4 ? 32 : 1; }

// Zip et RLE : différences remises, puis les deux moitiés d'octets entrelacées
void unpredict(std::vector<uint8_t>& v)
{
    for (size_t i = 1; i < v.size(); ++i) v[i] = static_cast<uint8_t>(v[i - 1] + v[i] - 128);
    const std::vector<uint8_t> t = v;
    const size_t mid = (v.size() + 1) / 2;
    for (size_t i = 0; i < v.size(); ++i) v[i] = i % 2 ? t[mid + i / 2] : t[i / 2];
}

// ---------------------------------------------------------------- PIZ : Huffman puis ondelette de Haar sur 16 bits

bool huffman(const uint8_t* in, size_t n, std::vector<uint16_t>& out)
{
    if (n < 20) return false;
    const uint32_t lo = le32(in), hi = le32(in + 4), bits = le32(in + 12);
    if (lo > 65536 || hi > 65536 || lo > hi) return false;
    size_t at = 20;
    uint64_t acc = 0;
    int have = 0;
    const auto get = [&](int k) -> int {
        while (have < k) {
            acc = (acc << 8) | (at < n ? in[at] : 0);
            ++at;
            have += 8;
        }
        have -= k;
        return static_cast<int>((acc >> have) & ((1u << k) - 1));
    };
    std::vector<uint8_t> length(65537, 0);
    for (uint32_t s = lo; s <= hi; ++s) {
        if (at > n + 8) return false;
        const int l = get(6);
        if (l >= 59) {
            const uint32_t run = l == 63 ? static_cast<uint32_t>(get(8)) + 6 : static_cast<uint32_t>(l) - 59 + 2;
            if (s + run > hi + 1) return false;
            s += run - 1;
        } else {
            length[s] = static_cast<uint8_t>(l);
        }
    }
    // Codes canoniques : les plus longs ont les plus petites valeurs
    uint64_t count[60] = {}, first[60] = {};
    for (uint32_t s = lo; s <= hi; ++s) ++count[length[s]];
    uint64_t c = 0;
    for (int i = 58; i > 0; --i) {
        first[i] = c;
        c = (c + count[i]) >> 1;
    }
    size_t start[60] = {};
    for (int i = 1, sum = 0; i < 59; ++i) {
        start[i] = static_cast<size_t>(sum);
        sum += static_cast<int>(count[i]);
    }
    std::vector<uint32_t> symbols(65537);
    {
        size_t next[60];
        std::copy(std::begin(start), std::end(start), next);
        for (uint32_t s = lo; s <= hi; ++s)
            if (length[s]) symbols[next[length[s]]++] = s;
    }
    at -= static_cast<size_t>(have / 8); // les codes reprennent au début d'un octet
    if (at > n) return false;
    const uint8_t* data = in + at;
    const uint64_t total = std::min<uint64_t>(bits, static_cast<uint64_t>(n - at) * 8);
    size_t o = 0;
    uint64_t b = 0;
    while (o < out.size()) {
        uint64_t code = 0;
        int l = 0;
        for (;;) {
            if (b >= total || ++l > 58) return false;
            code = code << 1 | ((data[b >> 3] >> (7 - (b & 7))) & 1u);
            ++b;
            if (count[l] && code >= first[l] && code - first[l] < count[l]) break;
        }
        const uint32_t s = symbols[start[l] + static_cast<size_t>(code - first[l])];
        if (s == hi) { // répétition de la dernière valeur
            if (!o || b + 8 > total) return false;
            size_t k = 0;
            for (int i = 0; i < 8; ++i, ++b) k = k << 1 | ((data[b >> 3] >> (7 - (b & 7))) & 1u);
            if (o + k > out.size()) return false;
            std::fill_n(out.begin() + static_cast<std::ptrdiff_t>(o), k, out[o - 1]);
            o += k;
        } else {
            out[o++] = static_cast<uint16_t>(s);
        }
    }
    return true;
}

void wavelet(uint16_t* in, int nx, int ox, int ny, int oy, uint16_t most)
{
    const bool small = most < (1 << 14);
    const auto dec = [small](uint16_t l, uint16_t h, uint16_t& a, uint16_t& b) {
        if (small) {
            const int hi = static_cast<int16_t>(h), ai = static_cast<int16_t>(l) + (hi & 1) + (hi >> 1);
            a = static_cast<uint16_t>(ai);
            b = static_cast<uint16_t>(ai - hi);
        } else {
            const int bb = (l - (h >> 1)) & 0xffff;
            a = static_cast<uint16_t>((h + bb - 0x8000) & 0xffff);
            b = static_cast<uint16_t>(bb);
        }
    };
    const int n = std::min(nx, ny);
    int p = 1;
    while (p <= n) p <<= 1;
    p >>= 1;
    int p2 = p;
    p >>= 1;
    const auto at = [&](int x, int y) -> uint16_t& { return in[static_cast<std::ptrdiff_t>(y) * oy + static_cast<std::ptrdiff_t>(x) * ox]; };
    for (; p >= 1; p2 = p, p >>= 1) {
        int y = 0;
        for (; y + p2 <= ny; y += p2) {
            int x = 0;
            for (; x + p2 <= nx; x += p2) {
                uint16_t i00, i01, i10, i11;
                dec(at(x, y), at(x, y + p), i00, i10);
                dec(at(x + p, y), at(x + p, y + p), i01, i11);
                dec(i00, i01, at(x, y), at(x + p, y));
                dec(i10, i11, at(x, y + p), at(x + p, y + p));
            }
            if (nx & p) {
                uint16_t i00;
                dec(at(x, y), at(x, y + p), i00, at(x, y + p));
                at(x, y) = i00;
            }
        }
        if (ny & p)
            for (int x = 0; x + p2 <= nx; x += p2) {
                uint16_t i00;
                dec(at(x, y), at(x + p, y), i00, at(x + p, y));
                at(x, y) = i00;
            }
    }
}

bool piz(const uint8_t* in, size_t n, const std::vector<ExrChannel>& channels, int w, int h, std::vector<uint8_t>& out)
{
    if (n < 4) return false;
    const int lo = le16(in), hi = le16(in + 2);
    size_t at = 4;
    std::vector<uint8_t> bitmap(8192, 0);
    if (hi >= 8192) return false;
    if (lo <= hi) {
        const size_t k = static_cast<size_t>(hi - lo + 1);
        if (at + k > n) return false;
        std::memcpy(&bitmap[static_cast<size_t>(lo)], in + at, k);
        at += k;
    }
    std::vector<uint16_t> lut(65536, 0);
    size_t used = 0;
    for (size_t i = 0; i < 65536; ++i)
        if (!i || (bitmap[i >> 3] >> (i & 7) & 1)) lut[used++] = static_cast<uint16_t>(i);
    if (at + 4 > n) return false;
    const size_t len = le32(in + at);
    at += 4;
    if (len > n - at) return false;
    std::vector<uint16_t> t(out.size() / 2);
    if (!huffman(in + at, len, t)) return false;
    size_t start = 0;
    std::vector<size_t> starts;
    for (const ExrChannel& c : channels) {
        const int size = static_cast<int>(c.bytes() / 2);
        starts.push_back(start);
        for (int j = 0; j < size; ++j) wavelet(t.data() + start + j, w, size, h, w * size, static_cast<uint16_t>(used - 1));
        start += static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(size);
    }
    for (uint16_t& v : t) v = lut[v];
    uint8_t* o = out.data();
    for (int y = 0; y < h; ++y)
        for (size_t c = 0; c < channels.size(); ++c) {
            const size_t k = static_cast<size_t>(w) * channels[c].bytes() / 2;
            for (size_t i = 0; i < k; ++i) {
                const uint16_t v = t[starts[c] + static_cast<size_t>(y) * k + i];
                *o++ = static_cast<uint8_t>(v);
                *o++ = static_cast<uint8_t>(v >> 8);
            }
        }
    return true;
}

bool expand(const uint8_t* in, size_t n, int compression, const std::vector<ExrChannel>& channels, int w, int h, std::vector<uint8_t>& out)
{
    if (compression == 0 || n == out.size()) { // une bande qui ne gagne rien est écrite telle quelle
        if (n < out.size()) return false;
        std::memcpy(out.data(), in, out.size());
        return true;
    }
    if (compression == 1) {
        size_t o = 0, i = 0;
        while (i < n && o < out.size()) {
            const int c = static_cast<int8_t>(in[i++]);
            const size_t k = static_cast<size_t>(c < 0 ? -c : c + 1);
            if (o + k > out.size() || i + (c < 0 ? k : 1) > n) return false;
            if (c < 0) {
                std::memcpy(&out[o], in + i, k);
                i += k;
            } else {
                std::memset(&out[o], in[i++], k);
            }
            o += k;
        }
        if (o != out.size()) return false;
        unpredict(out);
        return true;
    }
    if (compression == 4) return piz(in, n, channels, w, h, out);
    uLongf len = static_cast<uLongf>(out.size());
    if (uncompress(out.data(), &len, in, static_cast<uLong>(n)) != Z_OK || len != out.size()) return false;
    unpredict(out);
    return true;
}

// Les couches de couleur d'une image : R V B (A), ou Y (A) ; le premier groupe « calque.R » s'il n'y en a pas sans nom
std::vector<int> colorsOf(const std::vector<ExrChannel>& channels)
{
    const auto find = [&](const std::string& name) {
        for (size_t i = 0; i < channels.size(); ++i)
            if (channels[i].name == name) return static_cast<int>(i);
        return -1;
    };
    std::vector<std::string> groups{""};
    for (const ExrChannel& c : channels)
        if (const size_t dot = c.name.rfind('.'); dot != std::string::npos && std::find(groups.begin(), groups.end(), c.name.substr(0, dot + 1)) == groups.end())
            groups.push_back(c.name.substr(0, dot + 1));
    for (const std::string& g : groups) {
        const int r = find(g + "R"), v = find(g + "G"), b = find(g + "B"), y = find(g + "Y"), a = find(g + "A");
        if (r >= 0 && v >= 0 && b >= 0) return a >= 0 ? std::vector<int>{r, v, b, a} : std::vector<int>{r, v, b};
        if (y >= 0) return a >= 0 ? std::vector<int>{y, a} : std::vector<int>{y};
    }
    return {};
}
} // namespace

bool isExr(const std::vector<uint8_t>& f) { return f.size() > 8 && !std::memcmp(f.data(), kExrMagic, 4); }

namespace {

// En-têtes d'un fichier OpenEXR : les parties, et la position de la table des blocs de la première
bool readExrHeaders(const std::vector<uint8_t>& f, std::vector<ExrPart>& parts, size_t& at, bool& multi, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    if (!isExr(f)) return fail(translate("core", "Ce n'est pas un fichier OpenEXR."));
    const uint32_t version = le32(&f[4]);
    multi = version & 0x1000;
    if ((version & 0xff) > 2) return fail(translate("core", "Version d'OpenEXR inconnue."));
    at = 8;
    const auto text = [&](std::string& s) {
        s.clear();
        while (at < f.size() && f[at] && s.size() < 1024) s += static_cast<char>(f[at++]);
        return at < f.size() && !f[at++];
    };
    parts.clear();
    for (;;) {
        ExrPart p;
        p.tiled = !multi && (version & 0x200);
        p.deep = !multi && (version & 0x800);
        std::string name, type;
        for (;;) {
            if (!text(name)) return fail(translate("core", "En-tête OpenEXR incomplet."));
            if (name.empty()) break;
            if (!text(type) || at + 4 > f.size()) return fail(translate("core", "En-tête OpenEXR incomplet."));
            const size_t size = le32(&f[at]);
            at += 4;
            if (size > f.size() - at) return fail(translate("core", "En-tête OpenEXR incomplet."));
            const size_t v = at, end = at + size;
            if (name == "channels") {
                while (at < end && f[at]) {
                    ExrChannel c;
                    if (!text(c.name) || at + 16 > end) return fail(translate("core", "Couches OpenEXR illisibles."));
                    c.type = static_cast<int>(le32(&f[at]));
                    c.xs = static_cast<int>(le32(&f[at + 8]));
                    c.ys = static_cast<int>(le32(&f[at + 12]));
                    at += 16;
                    if (c.type < 0 || c.type > 2) return fail(translate("core", "Couches OpenEXR illisibles."));
                    p.channels.push_back(std::move(c));
                }
            } else if (name == "compression" && size >= 1) {
                p.compression = f[v];
            } else if ((name == "dataWindow" || name == "displayWindow") && size >= 16) {
                for (size_t i = 0; i < 4; ++i) (name[1] == 'a' ? p.data : p.display)[i] = static_cast<int>(le32(&f[v + i * 4]));
            } else if (name == "tiles" && size >= 9) {
                p.tileW = le32(&f[v]);
                p.tileH = le32(&f[v + 4]);
                p.tileMode = f[v + 8];
            } else if (name == "type") {
                const std::string t(f.begin() + static_cast<std::ptrdiff_t>(v), f.begin() + static_cast<std::ptrdiff_t>(end));
                p.deep = t.rfind("deep", 0) == 0;
                p.tiled = t.find("tile") != std::string::npos;
            } else if ((name == "name" || name == "view") && type == "string") {
                (name == "name" ? p.name : p.view).assign(f.begin() + static_cast<std::ptrdiff_t>(v), f.begin() + static_cast<std::ptrdiff_t>(end));
            } else if (name == "chromaticities" && size >= 32) {
                std::array<float, 8> xy; // rouge, vert, bleu et blanc
                for (size_t i = 0; i < 8; ++i) {
                    const uint32_t u = le32(&f[v + i * 4]);
                    std::memcpy(&xy[i], &u, 4);
                }
                p.space = linearRgb(xy);
                if (!p.space) p.space = IccProfile::builtin("linear-srgb"); // des primaires impossibles : l'usage d'OpenEXR
            } else if (name == "chunkCount" && size >= 4) {
                p.chunkCount = le32(&f[v]);
            }
            at = end;
        }
        if (multi && p.channels.empty() && p.data[2] < p.data[0]) break; // en-tête vide : fin de la liste
        parts.push_back(std::move(p));
        if (!multi || parts.size() > 1000) break;
        if (at < f.size() && !f[at]) {
            ++at;
            break;
        }
    }
    return true;
}

// La fenêtre des données posée dans celle d'affichage quand elle y tient ; sinon, elle seule
struct ExrStage {
    int width, height, x = 0, y = 0;
};
ExrStage exrStage(const ExrPart& p)
{
    if (p.display[2] >= p.display[0] && p.display[3] >= p.display[1] && p.data[0] >= p.display[0] && p.data[1] >= p.display[1] && p.data[2] <= p.display[2] && p.data[3] <= p.display[3] &&
        static_cast<int64_t>(p.display[2]) - p.display[0] < 300000 && static_cast<int64_t>(p.display[3]) - p.display[1] < 300000)
        return {p.display[2] - p.display[0] + 1, p.display[3] - p.display[1] + 1, p.data[0] - p.display[0], p.data[1] - p.display[1]};
    return {p.width(), p.height()};
}

uint64_t exrBlocks(const ExrPart& p)
{
    if (p.chunkCount) return p.chunkCount;
    if (!p.tiled) return (static_cast<uint64_t>(std::max(p.height(), 0)) + static_cast<uint64_t>(linesPerChunk(p.compression)) - 1) / static_cast<uint64_t>(linesPerChunk(p.compression));
    return 0;
}

int exrChannel(const ExrPart& p, std::string_view name)
{
    for (size_t i = 0; i < p.channels.size(); ++i)
        if (p.channels[i].name == name) return static_cast<int>(i);
    return -1;
}

float exrSample(const uint8_t* s, int type)
{
    if (type == 1) return half(le16(s));
    const uint32_t u = le32(s);
    if (type == 0) return static_cast<float>(u);
    float v;
    std::memcpy(&v, &u, 4);
    return v;
}

// Une partie profonde a une couleur : R, V et B, Y, ou sa seule couche
bool deepColors(const ExrPart& p)
{
    return p.deep && ((exrChannel(p, "R") >= 0 && exrChannel(p, "G") >= 0 && exrChannel(p, "B") >= 0) || exrChannel(p, "Y") >= 0 || p.channels.size() == 1);
}

// Une partie profonde (« deepscanline », « deeptile ») : chaque pixel a sa liste d'échantillons. Triés par Z, ils sont posés
// l'un derrière l'autre, couleurs prémultipliées, puis l'image reçoit un alpha simple : la profondeur n'est pas gardée
// (PhotoCraft image-codecs/deep_exr.rs)
bool decodeExrDeep(const std::vector<uint8_t>& f, const std::vector<ExrPart>& parts, size_t at, bool multi, size_t chosen, const FlatSink& to, std::vector<std::string> notes,
                   std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    const auto shorter = [&] { return fail(translate("core", "Le fichier OpenEXR est incomplet.")); };
    const auto invalid = [&] { return fail(translate("core", "Données OpenEXR invalides.")); };
    const ExrPart& p = parts[chosen];
    const int w = p.width(), h = p.height();
    if (p.compression > 2) return fail(translate("core", "Compression OpenEXR non prise en charge pour des données profondes (Sans, RLE et ZIPS le sont)."));
    for (const ExrChannel& c : p.channels)
        if (c.xs != 1 || c.ys != 1) return fail(translate("core", "OpenEXR à couches sous-échantillonnées : non pris en charge."));
    if (w <= 0 || h <= 0 || static_cast<int64_t>(p.data[2]) - p.data[0] > 300000 || static_cast<int64_t>(p.data[3]) - p.data[1] > 300000) return fail(translate("core", "Dimensions OpenEXR invalides."));
    if (p.tiled && (!p.tileW || !p.tileH || p.tileW > 65536 || p.tileH > 65536 || (p.tileMode & 15))) return fail(translate("core", "Tuiles OpenEXR invalides."));
    const int tileW = p.tiled ? static_cast<int>(p.tileW) : w, tileH = p.tiled ? static_cast<int>(p.tileH) : 1;
    const uint64_t across = (static_cast<uint64_t>(w) + static_cast<uint64_t>(tileW) - 1) / static_cast<uint64_t>(tileW);
    const uint64_t needed = across * ((static_cast<uint64_t>(h) + static_cast<uint64_t>(tileH) - 1) / static_cast<uint64_t>(tileH));
    uint64_t table = at;
    for (size_t i = 0; i < chosen; ++i) table += 8 * exrBlocks(parts[i]);
    if (table > f.size() || needed > (f.size() - table) / 8) return shorter();

    const bool rgb = exrChannel(p, "R") >= 0 && exrChannel(p, "G") >= 0 && exrChannel(p, "B") >= 0;
    const int gray = std::max(exrChannel(p, "Y"), 0), z = exrChannel(p, "Z"), all = exrChannel(p, "A");
    const std::array<int, 3> color = rgb ? std::array{exrChannel(p, "R"), exrChannel(p, "G"), exrChannel(p, "B")} : std::array{gray, gray, gray};
    std::array<int, 3> cover{exrChannel(p, "AR"), exrChannel(p, "AG"), exrChannel(p, "AB")}; // un alpha par couleur, sinon celui de toutes
    for (int& c : cover)
        if (c < 0) c = all;
    const bool alpha = std::ranges::any_of(cover, [](int c) { return c >= 0; });
    size_t sampleBytes = 0;
    std::vector<size_t> before; // octets des couches qui précèdent, par échantillon
    for (const ExrChannel& c : p.channels) {
        before.push_back(sampleBytes);
        sampleBytes += c.bytes();
    }
    const ExrStage stage = exrStage(p);
    FlatImage out;
    out.width = stage.width;
    out.height = stage.height;
    out.format = {ColorMode::Rgb, SampleType::F32};
    out.alpha = alpha;
    out.icc = (p.space ? p.space : IccProfile::builtin("linear-srgb"))->bytes();
    out.ownPrimaries = p.space != nullptr;
    out.warnings = std::move(notes);
    out.warnings.emplace_back(translate("core", "Les échantillons profonds de ce fichier OpenEXR ont été fondus en une image à plat : la profondeur de chaque pixel n'est pas gardée."));
    if (!to.begin(out)) return fail(translate("core", "Image trop grande."));
    FlatRows rows(out, to);
    const int channels = out.format.channels();

    // Un bloc ne se déplie pas plus que ne le permet Zip : un fichier abîmé ne réserve pas la mémoire qu'il annonce
    const auto unpacked = [&](const uint8_t* in, uint64_t packed, uint64_t size, std::vector<uint8_t>& raw) {
        if (size > packed * 1100 + 64) return false;
        raw.assign(static_cast<size_t>(size), 0);
        return !size || expand(in, static_cast<size_t>(packed), p.compression, p.channels, 0, 0, raw);
    };
    std::vector<bool> seen(static_cast<size_t>(needed));
    std::vector<uint8_t> counts, raw;
    std::vector<uint32_t> order;
    for (uint64_t i = 0; i < needed; ++i) {
        uint64_t c = le64(&f[table + 8 * i]);
        const size_t head = (multi ? 4u : 0u) + (p.tiled ? 16u : 4u) + 24u;
        if (c > f.size() || f.size() - c < head) return shorter();
        if (multi) c += 4;
        int64_t x0 = 0, y0;
        if (p.tiled) {
            const uint64_t tx = le32(&f[c]), ty = le32(&f[c + 4]);
            if (le32(&f[c + 8]) || le32(&f[c + 12]) || tx >= across || ty >= needed / across) return fail(translate("core", "Tuiles OpenEXR invalides."));
            x0 = static_cast<int64_t>(tx) * tileW;
            y0 = static_cast<int64_t>(ty) * tileH;
            c += 16;
        } else {
            y0 = static_cast<int64_t>(static_cast<int>(le32(&f[c]))) - p.data[1];
            if (y0 < 0 || y0 >= h) return fail(translate("core", "Lignes OpenEXR invalides."));
            c += 4;
        }
        const auto slot = static_cast<size_t>(static_cast<uint64_t>(y0 / tileH) * across + static_cast<uint64_t>(x0 / tileW));
        if (seen[slot]) return invalid();
        seen[slot] = true;
        const int cw = static_cast<int>(std::min<int64_t>(tileW, w - x0)), ch = static_cast<int>(std::min<int64_t>(tileH, h - y0));
        const uint64_t packedCounts = le64(&f[c]), packedData = le64(&f[c + 8]), size = le64(&f[c + 16]);
        c += 24;
        if (packedCounts > f.size() - c || packedData > f.size() - c - packedCounts) return shorter();
        // Au bord, la table d'une tuile garde parfois la taille d'une tuile entière, ses pixels en premier
        const uint64_t clipped = static_cast<uint64_t>(cw) * static_cast<uint64_t>(ch) * 4, whole = static_cast<uint64_t>(tileW) * static_cast<uint64_t>(tileH) * 4;
        if (!(whole > clipped && unpacked(&f[c], packedCounts, whole, counts)) && !unpacked(&f[c], packedCounts, clipped, counts)) return invalid();
        // Le compte repart de zéro à chaque rangée du bloc
        uint64_t total = 0;
        for (int y = 0; y < ch; ++y) {
            uint32_t last = 0;
            for (int x = 0; x < cw; ++x) {
                const uint32_t n = le32(&counts[(static_cast<size_t>(y) * static_cast<size_t>(cw) + static_cast<size_t>(x)) * 4]);
                if (n < last) return invalid();
                last = n;
            }
            total += last;
        }
        // Par division : le produit déborderait avec des comptes fabriqués
        if (size % sampleBytes || total != size / sampleBytes || !unpacked(f.data() + c + packedCounts, packedData, size, raw)) return invalid();
        size_t from = 0; // le début de la rangée : ses échantillons, couche par couche
        for (int y = 0; y < ch; ++y) {
            uint8_t* const line = rows.row(stage.y + static_cast<int>(y0) + y);
            if (!line) return invalid();
            uint8_t* const to0 = line + static_cast<size_t>(stage.x + x0) * static_cast<size_t>(out.format.pixelBytes());
            const uint8_t* const ends = &counts[static_cast<size_t>(y) * static_cast<size_t>(cw) * 4];
            const size_t inRow = le32(ends + static_cast<size_t>(cw - 1) * 4);
            const auto value = [&](int channel, size_t sample) {
                const auto k = static_cast<size_t>(channel);
                return exrSample(&raw[from + before[k] * inRow + sample * p.channels[k].bytes()], p.channels[k].type);
            };
            size_t first = 0;
            for (int x = 0; x < cw; ++x) {
                const size_t end = le32(ends + static_cast<size_t>(x) * 4);
                order.resize(end - first);
                std::iota(order.begin(), order.end(), static_cast<uint32_t>(first));
                if (z >= 0 && order.size() > 1) // du plus proche au plus lointain, une profondeur invalide en dernier
                    std::ranges::stable_sort(order, [&](uint32_t a, uint32_t b) {
                        const float za = value(z, a), zb = value(z, b);
                        return std::isnan(zb) ? !std::isnan(za) : za < zb;
                    });
                std::array<float, 3> sum{}, covered{};
                for (const uint32_t s : order) {
                    bool hidden = true;
                    for (size_t k = 0; k < 3; ++k) {
                        const float left = std::max(1.f - covered[k], 0.f);
                        sum[k] += value(color[k], s) * left;
                        covered[k] += left * (cover[k] >= 0 ? value(cover[k], s) : 1.f);
                        hidden = hidden && covered[k] >= 1.f;
                    }
                    if (hidden) break; // rien derrière ne se voit
                }
                const float a = !alpha ? 1.f : std::clamp((covered[0] + covered[1] + covered[2]) / 3.f, 0.f, 1.f);
                for (int k = 0; k < 3; ++k) writeSample(to0, SampleType::F32, x * channels + k, a > 1e-6f ? sum[static_cast<size_t>(k)] / a : 0.f);
                if (alpha) writeSample(to0, SampleType::F32, x * channels + 3, a);
                first = end;
            }
            from += inRow * sampleBytes;
            rows.wrote(stage.y + static_cast<int>(y0) + y, cw);
        }
    }
    return rows.finish() || fail(translate("core", "Image trop grande."));
}

// Une partie : les couches picked (index dans ses couches), dans l'ordre R V B (A) ou Y (A) ; rgba : toujours en RVBA
// (un gris remplit R, V et B), sans la pose dans la fenêtre d'affichage
bool decodeExrPart(const std::vector<uint8_t>& f, const std::vector<ExrPart>& parts, size_t at, bool multi, size_t chosen, const std::vector<int>& picked,
                   bool rgba, const FlatSink& to, std::vector<std::string> notes, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    const ExrPart& p = parts[chosen];
    const int w = p.width(), h = p.height();
    if (p.compression > 4) return fail(translate("core", "Compression OpenEXR non prise en charge (PXR24, B44 ou DWA)."));
    for (const ExrChannel& c : p.channels)
        if (c.xs != 1 || c.ys != 1) return fail(translate("core", "OpenEXR à couches sous-échantillonnées : non pris en charge."));
    if (w <= 0 || h <= 0 || static_cast<int64_t>(p.data[2]) - p.data[0] > 300000 || static_cast<int64_t>(p.data[3]) - p.data[1] > 300000) return fail(translate("core", "Dimensions OpenEXR invalides."));
    if (p.tiled && (!p.tileW || !p.tileH || p.tileW > 65536 || p.tileH > 65536)) return fail(translate("core", "Tuiles OpenEXR invalides."));

    // Tuiles du niveau 0 en premier dans la table ; les niveaux suivants ne sont pas lus
    const uint64_t across = p.tiled ? (static_cast<uint64_t>(w) + p.tileW - 1) / p.tileW : 1;
    const uint64_t needed = p.tiled ? across * ((static_cast<uint64_t>(h) + p.tileH - 1) / p.tileH) : exrBlocks(p);
    uint64_t table = at;
    for (size_t i = 0; i < chosen; ++i) table += 8 * exrBlocks(parts[i]);
    if (table > f.size() || needed > (f.size() - table) / 8) return fail(translate("core", "Le fichier OpenEXR est incomplet."));

    size_t pixelBytes = 0;
    std::vector<size_t> before; // octets des couches qui précèdent, par pixel
    for (const ExrChannel& c : p.channels) {
        before.push_back(pixelBytes);
        pixelBytes += c.bytes();
    }
    if (static_cast<double>(w) * h * static_cast<double>(pixelBytes) > static_cast<double>(f.size()) * 65536.0) return fail(translate("core", "Le fichier OpenEXR est incomplet."));
    const auto [stageW, stageH, ox, oy] = rgba ? ExrStage{w, h} : exrStage(p);
    const bool alpha = rgba || picked.size() == 2 || picked.size() == 4;
    FlatImage out;
    out.width = stageW;
    out.height = stageH;
    out.format = {ColorMode::Rgb, SampleType::F32}; // une couche grise aussi, comme dans Photoshop (PhotoCraft #16149)
    out.alpha = alpha;
    out.icc = (p.space ? p.space : IccProfile::builtin("linear-srgb"))->bytes();
    out.ownPrimaries = p.space != nullptr;
    out.warnings = std::move(notes);
    if (!to.begin(out)) return fail(translate("core", "Image trop grande."));
    FlatRows rows(out, to);
    // RVB d'une couche grise, ou RVBA sans alpha : où va chaque couche lue, et l'alpha opaque s'il manque
    const bool grayIn = picked.size() <= 2, alphaIn = picked.size() == 2 || picked.size() == 4;
    const auto targets = [&](size_t k) -> std::vector<int> {
        if (grayIn) return k == 0 ? std::vector<int>{0, 1, 2} : std::vector<int>{3};
        return {static_cast<int>(k)};
    };
    const int channels = out.format.channels();
    const bool opaque = rgba && !alphaIn;

    for (uint64_t i = 0; i < needed; ++i) {
        uint64_t c = le64(&f[table + 8 * i]);
        const size_t head = (multi ? 4u : 0u) + (p.tiled ? 20u : 8u);
        if (c > f.size() || f.size() - c < head) return fail(translate("core", "Le fichier OpenEXR est incomplet."));
        if (multi) c += 4;
        int x0 = 0, y0, cw = w, chunkH;
        if (p.tiled) {
            const auto tx = le32(&f[c]), ty = le32(&f[c + 4]);
            if (le32(&f[c + 8]) || le32(&f[c + 12])) continue; // niveau réduit
            if (tx >= across || ty >= needed / across) return fail(translate("core", "Tuiles OpenEXR invalides."));
            x0 = static_cast<int>(tx * p.tileW);
            y0 = static_cast<int>(ty * p.tileH);
            cw = std::min(static_cast<int>(p.tileW), w - x0);
            chunkH = std::min(static_cast<int>(p.tileH), h - y0);
            c += 16;
        } else {
            const int64_t y = static_cast<int64_t>(static_cast<int>(le32(&f[c]))) - p.data[1];
            if (y < 0 || y >= h) return fail(translate("core", "Lignes OpenEXR invalides."));
            y0 = static_cast<int>(y);
            chunkH = std::min(linesPerChunk(p.compression), h - y0);
            c += 4;
        }
        const size_t size = le32(&f[c]);
        c += 4;
        if (size > f.size() - c) return fail(translate("core", "Le fichier OpenEXR est incomplet."));
        std::vector<uint8_t> raw(static_cast<size_t>(cw) * static_cast<size_t>(chunkH) * pixelBytes);
        if (!expand(f.data() + c, size, p.compression, p.channels, cw, chunkH, raw)) return fail(translate("core", "Données OpenEXR invalides."));
        const size_t row = static_cast<size_t>(cw) * pixelBytes;
        for (int y = 0; y < chunkH; ++y) {
            uint8_t* const line = rows.row(oy + y0 + y);
            if (!line) return fail(translate("core", "Données OpenEXR invalides."));
            uint8_t* const to0 = line + static_cast<size_t>(ox + x0) * static_cast<size_t>(out.format.pixelBytes());
            for (int x = 0; opaque && x < cw; ++x) writeSample(to0, SampleType::F32, x * channels + channels - 1, 1.f);
            for (size_t k = 0; k < picked.size(); ++k) {
                const auto ch = static_cast<size_t>(picked[k]);
                const uint8_t* s = raw.data() + static_cast<size_t>(y) * row + static_cast<size_t>(cw) * before[ch];
                const int type = p.channels[ch].type;
                const size_t step = p.channels[ch].bytes();
                for (int x = 0; x < cw; ++x) {
                    const float v = exrSample(s + step * static_cast<size_t>(x), type);
                    for (int t : targets(k))
                        writeSample(to0, SampleType::F32, x * channels + t, v);
                }
            }
            rows.wrote(oy + y0 + y, cw);
        }
    }
    return rows.finish() || fail(translate("core", "Image trop grande."));
}

} // namespace



bool decodeExr(const std::vector<uint8_t>& f, FlatImage& out, std::string& error) { return decodeExr(f, wholeSink(out), error); }

bool decodeExr(const std::vector<uint8_t>& f, const FlatSink& to, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    std::vector<ExrPart> parts;
    size_t at = 0;
    bool multi = false;
    if (!readExrHeaders(f, parts, at, multi, error)) return false;
    // La partie qui ressemble le plus à une image en couleurs : RVB, puis Y
    size_t chosen = parts.size();
    int rank = 0;
    for (size_t i = 0; i < parts.size(); ++i) {
        const size_t n = parts[i].deep ? 0 : colorsOf(parts[i].channels).size();
        const int k = n >= 3 ? 2 : n ? 1 : 0;
        if (k > rank) {
            rank = k;
            chosen = i;
        }
    }
    std::vector<std::string> notes;
    if (parts.size() > 1) notes.emplace_back(translate("core", "Ce fichier OpenEXR a plusieurs parties : une seule est ouverte."));
    // Sinon une partie profonde, fondue, puis une partie d'une seule couche de données, comme la profondeur Z
    if (const auto deep = std::ranges::find_if(parts, deepColors); chosen == parts.size() && deep != parts.end())
        return decodeExrDeep(f, parts, at, multi, static_cast<size_t>(deep - parts.begin()), to, std::move(notes), error);
    std::vector<int> picked{0};
    if (chosen < parts.size()) picked = colorsOf(parts[chosen].channels);
    else chosen = static_cast<size_t>(std::find_if(parts.begin(), parts.end(), [](const ExrPart& p) { return !p.deep && p.channels.size() == 1; }) - parts.begin());
    if (chosen == parts.size()) return fail(translate("core", "Ce fichier OpenEXR n'a pas de couches R, G, B ou Y à plat."));
    return decodeExrPart(f, parts, at, multi, chosen, picked, false, to, std::move(notes), error);
}

// ---------------------------------------------------------------- parties EXR (PhotoCraft io/exr_parts.rs)

namespace {

struct ExrGroup {
    std::string prefix;
    size_t part = 0;
    std::vector<int> picked; // R, V, B, puis A s'il existe
};

std::string partName(const ExrPart& p, size_t index) { return p.name.empty() ? "part " + std::to_string(index) : p.name; }

std::string lowerAscii(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

// Les groupes R V B (A) préfixés de chaque partie à plat ; un préfixe qui finit par un chiffre est un flux Cryptomatte
std::vector<ExrGroup> exrGroups(const std::vector<ExrPart>& parts)
{
    std::vector<ExrGroup> out;
    for (size_t pi = 0; pi < parts.size(); ++pi) {
        if (parts[pi].deep) continue;
        struct Found {
            std::string prefix;
            int r = -1, g = -1, b = -1, a = -1;
        };
        std::vector<Found> found;
        for (size_t ci = 0; ci < parts[pi].channels.size(); ++ci) {
            const std::string& n = parts[pi].channels[ci].name;
            const size_t dot = n.rfind('.');
            if (dot == std::string::npos || dot == 0) continue;
            const std::string prefix = n.substr(0, dot), base = n.substr(dot + 1);
            if (prefix.back() >= '0' && prefix.back() <= '9') continue;
            auto it = std::find_if(found.begin(), found.end(), [&](const Found& f) { return f.prefix == prefix; });
            if (it == found.end()) it = found.insert(found.end(), Found{prefix});
            const int c = static_cast<int>(ci);
            if (base == "R") it->r = c;
            else if (base == "G") it->g = c;
            else if (base == "B") it->b = c;
            else if (base == "A") it->a = c;
        }
        for (const Found& f : found)
            if (f.r >= 0 && f.g >= 0 && f.b >= 0) {
                ExrGroup g{f.prefix, pi, {f.r, f.g, f.b}};
                if (f.a >= 0) g.picked.push_back(f.a);
                out.push_back(std::move(g));
            }
    }
    return out;
}

// Le nom d'un AOV pour le precomp : lettres et chiffres en minuscules (Direct_Diffuse et directDiffuse sont le même)
std::string normalizeAov(const std::string& name)
{
    std::string out;
    for (char c : name)
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) out += c;
    return lowerAscii(out);
}

bool hasHalf(const ExrPart& p, const std::vector<int>& picked)
{
    return std::any_of(picked.begin(), picked.end(), [&](int c) { return p.channels[static_cast<size_t>(c)].type == 1; });
}

} // namespace

bool exrEntries(const std::vector<uint8_t>& f, std::vector<ExrEntry>& out, std::string& error)
{
    out.clear();
    std::vector<ExrPart> parts;
    size_t at = 0;
    bool multi = false;
    if (!readExrHeaders(f, parts, at, multi, error)) return false;
    if (std::all_of(parts.begin(), parts.end(), [](const ExrPart& p) { return p.deep; })) {
        error = translate("core", "Ce fichier OpenEXR n'a que des parties profondes.");
        return false;
    }
    for (size_t i = 0; i < parts.size(); ++i) {
        const ExrPart& p = parts[i];
        if (p.deep) continue;
        ExrEntry e{ExrEntry::Kind::Part, partName(p, i), p.view, p.width(), p.height(), 0};
        for (const ExrChannel& c : p.channels) {
            const size_t dot = c.name.rfind('.');
            const std::string base = dot == std::string::npos ? c.name : c.name.substr(dot + 1);
            if (base == "R" || base == "G" || base == "B" || base == "A" || base == "Y") ++e.channels;
        }
        out.push_back(std::move(e));
    }
    for (const ExrGroup& g : exrGroups(parts)) out.push_back({ExrEntry::Kind::Group, g.prefix, {}, 0, 0, static_cast<int>(g.picked.size())});
    return true;
}

bool importExrParts(const std::vector<uint8_t>& f, const ExrSelection& sel, std::vector<NamedFlat>& out, std::vector<std::string>& warnings, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    out.clear();
    std::vector<ExrPart> parts;
    size_t at = 0;
    bool multi = false;
    if (!readExrHeaders(f, parts, at, multi, error)) return false;
    if (parts.empty()) return fail(translate("core", "Ce fichier OpenEXR n'a pas de partie."));
    const std::vector<ExrGroup> groups = exrGroups(parts);
    const std::string filter = lowerAscii(sel.view);
    const auto viewPasses = [&](const std::string& view) { return view.empty() || filter == "both" || lowerAscii(view) == filter; };
    // Une partie nommée l'emporte sur une partie sans nom affichée sous le même nom (« part 0 »)
    std::vector<size_t> chosenParts;
    for (const std::string& want : sel.parts) {
        size_t found = parts.size();
        for (size_t i = 0; i < parts.size() && found == parts.size(); ++i)
            if (!parts[i].deep && parts[i].name == want) found = i;
        for (size_t i = 0; i < parts.size() && found == parts.size(); ++i)
            if (!parts[i].deep && parts[i].name.empty() && partName(parts[i], i) == want) found = i;
        if (found == parts.size()) return fail(arg(translate("core", "Pas de partie à plat nommée %1."), want));
        if (!viewPasses(parts[found].view)) return fail(arg(arg(arg(translate("core", "La partie %1 est de la vue « %2 », le filtre est « %3 »."), want), parts[found].view), sel.view));
        if (std::find(chosenParts.begin(), chosenParts.end(), found) == chosenParts.end()) chosenParts.push_back(found);
    }
    std::vector<const ExrGroup*> chosenGroups;
    for (const std::string& want : sel.groups) {
        const auto g = std::find_if(groups.begin(), groups.end(), [&](const ExrGroup& x) { return x.prefix == want; });
        if (g == groups.end()) return fail(arg(translate("core", "Pas de groupe de couches nommé %1."), want));
        if (!viewPasses(parts[g->part].view)) return fail(arg(arg(arg(translate("core", "Le groupe %1 est de la vue « %2 », le filtre est « %3 »."), want), parts[g->part].view), sel.view));
        if (std::find(chosenGroups.begin(), chosenGroups.end(), &*g) == chosenGroups.end()) chosenGroups.push_back(&*g);
    }
    if (chosenParts.empty() && chosenGroups.empty() && !sel.precomp) return fail(translate("core", "Aucune partie ni aucun groupe choisi."));

    bool half = false;
    for (size_t i : chosenParts) {
        const std::vector<int> picked = colorsOf(parts[i].channels);
        if (picked.empty()) return fail(arg(translate("core", "La partie %1 n'a pas de couches R, G, B ou Y."), partName(parts[i], i)));
        NamedFlat l{partName(parts[i], i), {}};
        if (!decodeExrPart(f, parts, at, multi, i, picked, true, wholeSink(l.image), {}, error)) return false;
        half |= hasHalf(parts[i], picked);
        out.push_back(std::move(l));
    }
    for (const ExrGroup* g : chosenGroups) {
        NamedFlat l{g->prefix, {}};
        if (!decodeExrPart(f, parts, at, multi, g->part, g->picked, true, wholeSink(l.image), {}, error)) return false;
        half |= hasHalf(parts[g->part], g->picked);
        out.push_back(std::move(l));
    }
    if (sel.precomp) {
        // Somme des RVB prémultipliés de la passe lumineuse d'Arnold ; l'alpha est la plus grande couverture
        static const char* const required[] = {"directdiffuse", "indirectdiffuse", "directspecular", "indirectspecular", "emission"};
        static const char* const optional[] = {"transmission", "sss", "volume"};
        std::string missing;
        for (const char* r : required)
            if (std::none_of(groups.begin(), groups.end(), [&](const ExrGroup& g) { return normalizeAov(g.prefix) == r; })) missing += (missing.empty() ? "" : ", ") + std::string(r);
        if (!missing.empty()) return fail(arg(translate("core", "Les AOV ne suffisent pas pour un precomp de la passe beauty ; il manque : %1."), missing));
        FlatImage sum;
        for (const ExrGroup& g : groups) {
            const std::string n = normalizeAov(g.prefix);
            const auto in = [&](const auto& list) { return std::any_of(std::begin(list), std::end(list), [&](const char* x) { return n == x; }); };
            if (!in(required) && !in(optional)) continue;
            FlatImage img;
            if (!decodeExrPart(f, parts, at, multi, g.part, g.picked, true, wholeSink(img), {}, error)) return false;
            if (!sum.width) {
                if (!sum.allocate(img.width, img.height, {ColorMode::Rgb, SampleType::F32})) return fail(translate("core", "Image trop grande."));
                sum.alpha = true;
                sum.ownPrimaries = img.ownPrimaries;
                sum.icc = img.icc;
                for (size_t i = 0; i < sum.pixels(); ++i)
                    for (int c = 0; c < 4; ++c) writeSample(sum.at(i), SampleType::F32, c, 0.f);
            } else if (img.width != sum.width || img.height != sum.height) {
                return fail(translate("core", "Les groupes des AOV n'ont pas la même taille : le precomp demande une étendue commune."));
            }
            for (size_t i = 0; i < sum.pixels(); ++i) {
                float* o = reinterpret_cast<float*>(sum.at(i));
                const float* p = reinterpret_cast<const float*>(img.at(i));
                for (int c = 0; c < 3; ++c) o[c] += p[c];
                o[3] = std::max(o[3], p[3]);
            }
        }
        if (!sum.width) return fail(translate("core", "Les groupes des AOV sont vides."));
        for (size_t i = 0; i < sum.pixels(); ++i) {
            float* o = reinterpret_cast<float*>(sum.at(i));
            for (int c = 0; c < 3; ++c) o[c] = o[3] > 0 ? o[c] / o[3] : 0.f;
        }
        out.push_back({"beauty (precomp)", std::move(sum)});
        warnings.emplace_back(translate("core", "beauty (precomp) est la somme additive des AOV du fichier ; l'alpha est la plus grande couverture."));
    }
    if (half) warnings.emplace_back(translate("core", "Les flottants de 16 bits sont gardés en 32 bits."));
    // Un document n'a qu'un profil : une partie aux autres primaires est ramenée à celles de la première qui en déclare
    if (const auto first = std::ranges::find_if(out, [](const NamedFlat& l) { return l.image.ownPrimaries; }); first != out.end()) {
        const std::vector<uint8_t> shared = first->image.icc;
        for (NamedFlat& l : out) {
            if (!l.image.ownPrimaries || l.image.icc == shared) continue;
            const auto turn = ColorTransform::make(IccProfile::parse(l.image.icc), IccProfile::parse(shared), RenderingIntent::RelativeColorimetric, false);
            if (!turn) continue;
            for (size_t i = 0; i < l.image.pixels(); ++i) {
                float px[3], to[3];
                std::memcpy(px, l.image.at(i), sizeof px);
                turn->exact(px, to);
                std::memcpy(l.image.at(i), to, sizeof to);
            }
            l.image.icc = shared;
        }
    }
    return true;
}

std::vector<uint8_t> encodeExr(const FlatImage& image)
{
    std::vector<uint8_t> out(std::begin(kExrMagic), std::end(kExrMagic));
    const auto u32 = [](std::vector<uint8_t>& v, uint32_t x) {
        for (int k = 0; k < 4; ++k) v.push_back(static_cast<uint8_t>(x >> (8 * k)));
    };
    const auto text = [](std::vector<uint8_t>& v, const char* s) { v.insert(v.end(), s, s + std::strlen(s) + 1); };
    const auto attribute = [&](const char* name, const char* type, const std::vector<uint8_t>& data) {
        text(out, name);
        text(out, type);
        u32(out, static_cast<uint32_t>(data.size()));
        out.insert(out.end(), data.begin(), data.end());
    };
    const auto real = [&](float f) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        return u;
    };
    u32(out, 2);
    // Couches par ordre alphabétique, avec leur place dans le pixel
    const bool gray = image.format.colors() == 1;
    std::vector<std::pair<const char*, int>> channels = gray ? std::vector<std::pair<const char*, int>>{{"Y", 0}} : std::vector<std::pair<const char*, int>>{{"B", 2}, {"G", 1}, {"R", 0}};
    if (image.alpha) channels.insert(channels.begin(), {"A", image.format.colors()});
    std::vector<uint8_t> list;
    for (const auto& [name, index] : channels) {
        text(list, name);
        u32(list, 2);
        u32(list, 0);
        u32(list, 1);
        u32(list, 1);
    }
    list.push_back(0);
    const int w = image.width, h = image.height;
    std::vector<uint8_t> window;
    for (int v : {0, 0, w - 1, h - 1}) u32(window, static_cast<uint32_t>(v));
    attribute("channels", "chlist", list);
    attribute("compression", "compression", {3});
    attribute("dataWindow", "box2i", window);
    attribute("displayWindow", "box2i", window);
    attribute("lineOrder", "lineOrder", {0});
    std::vector<uint8_t> one, zero(8, 0);
    u32(one, real(1.f));
    attribute("pixelAspectRatio", "float", one);
    attribute("screenWindowCenter", "v2f", zero);
    attribute("screenWindowWidth", "float", one);
    if (image.dpi > 0) {
        std::vector<uint8_t> density;
        u32(density, real(static_cast<float>(image.dpi)));
        attribute("xDensity", "float", density);
    }
    out.push_back(0);
    const int chunks = (h + 15) / 16;
    const size_t table = out.size();
    out.resize(table + static_cast<size_t>(chunks) * 8, 0);
    for (int c = 0; c < chunks; ++c) {
        const int y0 = c * 16, n = std::min(16, h - y0);
        std::vector<uint8_t> raw;
        raw.reserve(static_cast<size_t>(w) * static_cast<size_t>(n) * channels.size() * 4);
        for (int y = y0; y < y0 + n; ++y)
            for (const auto& [name, index] : channels)
                for (int x = 0; x < w; ++x) u32(raw, real(readSample(image.at(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)), image.format.sample, index)));
        std::vector<uint8_t> t(raw.size());
        const size_t mid = (raw.size() + 1) / 2;
        for (size_t i = 0; i < raw.size(); ++i) t[i % 2 ? mid + i / 2 : i / 2] = raw[i];
        for (size_t i = t.size(); i-- > 1;) t[i] = static_cast<uint8_t>(t[i] - t[i - 1] + 128);
        uLongf len = compressBound(static_cast<uLong>(t.size()));
        std::vector<uint8_t> z(len);
        compress2(z.data(), &len, t.data(), static_cast<uLong>(t.size()), 6);
        z.resize(len);
        const std::vector<uint8_t>& data = z.size() < raw.size() ? z : raw;
        const uint64_t offset = out.size();
        for (size_t k = 0; k < 8; ++k) out[table + static_cast<size_t>(c) * 8 + k] = static_cast<uint8_t>(offset >> (8 * k));
        u32(out, static_cast<uint32_t>(y0));
        u32(out, static_cast<uint32_t>(data.size()));
        out.insert(out.end(), data.begin(), data.end());
    }
    return out;
}

} // namespace img

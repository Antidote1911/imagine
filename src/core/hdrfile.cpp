// Radiance HDR (RGBE) et OpenEXR à plat, en lumière linéaire sur 32 bits (règles de craft image-codecs, codecs/exr et
// craft-hdr). OpenEXR : lignes ou tuiles, sans compression, RLE, ZIP ou PIZ ; écrit en ZIP par 16 lignes.
#include "imagefile.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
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

bool decodeExr(const std::vector<uint8_t>& f, FlatImage& out, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    if (!isExr(f)) return fail(translate("core", "Ce n'est pas un fichier OpenEXR."));
    const uint32_t version = le32(&f[4]);
    const bool multi = version & 0x1000;
    if ((version & 0xff) > 2) return fail(translate("core", "Version d'OpenEXR inconnue."));
    size_t at = 8;
    const auto text = [&](std::string& s) {
        s.clear();
        while (at < f.size() && f[at] && s.size() < 1024) s += static_cast<char>(f[at++]);
        return at < f.size() && !f[at++];
    };
    std::vector<ExrPart> parts;
    std::vector<uint8_t> icc;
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
    if (chosen == parts.size()) return fail(translate("core", "Ce fichier OpenEXR n'a pas de couches R, G, B ou Y à plat."));
    const ExrPart& p = parts[chosen];
    const int w = p.width(), h = p.height();
    if (p.compression > 4) return fail(translate("core", "Compression OpenEXR non prise en charge (PXR24, B44 ou DWA)."));
    for (const ExrChannel& c : p.channels)
        if (c.xs != 1 || c.ys != 1) return fail(translate("core", "OpenEXR à couches sous-échantillonnées : non pris en charge."));
    if (w <= 0 || h <= 0 || static_cast<int64_t>(p.data[2]) - p.data[0] > 300000 || static_cast<int64_t>(p.data[3]) - p.data[1] > 300000) return fail(translate("core", "Dimensions OpenEXR invalides."));
    if (p.tiled && (!p.tileW || !p.tileH || p.tileW > 65536 || p.tileH > 65536)) return fail(translate("core", "Tuiles OpenEXR invalides."));

    const auto blocks = [](const ExrPart& q) -> uint64_t {
        if (q.chunkCount) return q.chunkCount;
        if (!q.tiled) return (static_cast<uint64_t>(std::max(q.height(), 0)) + static_cast<uint64_t>(linesPerChunk(q.compression)) - 1) / static_cast<uint64_t>(linesPerChunk(q.compression));
        return 0;
    };
    // Tuiles du niveau 0 en premier dans la table ; les niveaux suivants ne sont pas lus
    const uint64_t across = p.tiled ? (static_cast<uint64_t>(w) + p.tileW - 1) / p.tileW : 1;
    const uint64_t needed = p.tiled ? across * ((static_cast<uint64_t>(h) + p.tileH - 1) / p.tileH) : blocks(p);
    uint64_t table = at;
    for (size_t i = 0; i < chosen; ++i) table += 8 * blocks(parts[i]);
    if (table > f.size() || needed > (f.size() - table) / 8) return fail(translate("core", "Le fichier OpenEXR est incomplet."));

    const std::vector<int> picked = colorsOf(p.channels);
    size_t pixelBytes = 0;
    std::vector<size_t> before; // octets des couches qui précèdent, par pixel
    for (const ExrChannel& c : p.channels) {
        before.push_back(pixelBytes);
        pixelBytes += c.bytes();
    }
    if (static_cast<double>(w) * h * static_cast<double>(pixelBytes) > static_cast<double>(f.size()) * 65536.0) return fail(translate("core", "Le fichier OpenEXR est incomplet."));
    // La fenêtre des données posée dans celle d'affichage quand elle y tient
    int stageW = w, stageH = h, ox = 0, oy = 0;
    if (p.display[2] >= p.display[0] && p.display[3] >= p.display[1] && p.data[0] >= p.display[0] && p.data[1] >= p.display[1] && p.data[2] <= p.display[2] && p.data[3] <= p.display[3] &&
        static_cast<int64_t>(p.display[2]) - p.display[0] < 300000 && static_cast<int64_t>(p.display[3]) - p.display[1] < 300000) {
        stageW = p.display[2] - p.display[0] + 1;
        stageH = p.display[3] - p.display[1] + 1;
        ox = p.data[0] - p.display[0];
        oy = p.data[1] - p.display[1];
    }
    const bool rgb = picked.size() >= 3, alpha = picked.size() == 2 || picked.size() == 4;
    if (!out.allocate(stageW, stageH, {rgb ? ColorMode::Rgb : ColorMode::Grayscale, SampleType::F32})) return fail(translate("core", "Image trop grande."));
    out.alpha = alpha;
    const int channels = out.format.channels();
    if (!alpha)
        for (size_t i = 0; i < out.pixels(); ++i) writeSample(out.at(i), SampleType::F32, channels - 1, 1.f);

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
        for (int y = 0; y < chunkH; ++y)
            for (size_t k = 0; k < picked.size(); ++k) {
                const auto ch = static_cast<size_t>(picked[k]);
                const uint8_t* s = raw.data() + static_cast<size_t>(y) * row + static_cast<size_t>(cw) * before[ch];
                const int type = p.channels[ch].type;
                for (int x = 0; x < cw; ++x) {
                    float v;
                    if (type == 1) v = half(le16(s + 2 * x));
                    else if (type == 0) v = static_cast<float>(le32(s + 4 * x));
                    else {
                        const uint32_t u = le32(s + 4 * x);
                        std::memcpy(&v, &u, 4);
                    }
                    writeSample(out.at(static_cast<size_t>(oy + y0 + y) * static_cast<size_t>(stageW) + static_cast<size_t>(ox + x0 + x)), SampleType::F32, static_cast<int>(k), v);
                }
            }
    }
    out.icc = IccProfile::builtin(rgb ? "linear-srgb" : "linear-gray")->bytes();
    if (parts.size() > 1) out.warnings.emplace_back(translate("core", "Ce fichier OpenEXR a plusieurs parties : une seule est ouverte."));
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

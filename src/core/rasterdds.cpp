// Textures DirectDraw Surface (DDS), portage de craft-dds (craft-libs crates/dds : lib.rs, bc.rs) et de sa couche de
// PhotoCraft (crates/image-codecs/src/codecs/dds.rs, fidelity::plan).
//
// Lecture : le premier niveau de mip de chaque texture 2D ou face de cube, non compressée (8 à 32 bits par pixel décrits par des masques,
// RVB ou luminance, ou 16 bits par couche : R16_UNORM, R16G16_UNORM, R16G16B16A16_UNORM) ou compressée par blocs
// BC1/BC2/BC3 (DXT1/DXT3/DXT5) et BC4/BC5 non signés (ATI1/ATI2), avec ou sans en-tête DX10. BC4 s'ouvre en gris,
// BC5 et R16G16 en RVB avec un bleu à 0. Les couches entières de plus de 8 bits s'ouvrent en 16 bits.
// Avec DX10, BC6H s'ouvre en RVB flottant et BC7 en RVBA sur 8 bits. Les tableaux de textures
// sont lus dans l'ordre des éléments. Les volumes et les BC4/BC5 signés (SNORM) restent refusés.
//
// Écriture : une texture 2D, non compressée (BGRA ou BGRX, luminance avec ou sans alpha), BC1/BC2/BC3 ou BC4/BC5
// (en-tête DX10), avec ou sans sa chaîne de mips. Les encodeurs de blocs sont ceux de craft, calcul pour calcul (même
// arithmétique en flottants 32 bits, sans contraction en FMA), pour écrire les mêmes octets.
#include "rastercodecs.h"
#include "translate.h"

#define BCDECDEF static inline
#define BCDEC_IMPLEMENTATION
#include "third_party/bcdec.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <string>
#include <vector>

// Rust ne fusionne jamais a * b + c en une seule opération : les encodeurs de blocs doivent arrondir pareil
#if defined(__clang__)
#pragma clang fp contract(off)
#elif defined(__GNUC__)
#pragma GCC optimize("fp-contract=off")
#endif

namespace img {

namespace {

// ---------------------------------------------------------------- erreurs

struct DdsFailure {
    std::string message;
};

[[noreturn]] void malformed(const std::string& why)
{
    throw DdsFailure{"Fichier DDS endommagé : " + why + "."};
}
[[noreturn]] void unsupported(const std::string& why)
{
    throw DdsFailure{"DDS non pris en charge : " + why + "."};
}
[[noreturn]] void encodeError(const std::string& why)
{
    throw DdsFailure{"Écriture DDS impossible : " + why + "."};
}

std::string hex(uint32_t v)
{
    static const char* digits = "0123456789abcdef";
    std::string s;
    do {
        s.insert(s.begin(), digits[v & 0xf]);
        v >>= 4;
    } while (v);
    return "0x" + s;
}

// ---------------------------------------------------------------- en-tête

constexpr size_t kHeader = 128;   // « DDS  » et les 124 octets de DDS_HEADER
constexpr size_t kDx10Header = 20; // DDS_HEADER_DXT10, présent quand le FourCC est « DX10 »

constexpr uint32_t DDSD_CAPS = 0x1;
constexpr uint32_t DDSD_HEIGHT = 0x2;
constexpr uint32_t DDSD_WIDTH = 0x4;
constexpr uint32_t DDSD_PITCH = 0x8;
constexpr uint32_t DDSD_PIXELFORMAT = 0x1000;
constexpr uint32_t DDSD_MIPMAPCOUNT = 0x2'0000;
constexpr uint32_t DDSD_LINEARSIZE = 0x8'0000;
constexpr uint32_t DDSD_DEPTH = 0x80'0000;
constexpr uint32_t DDPF_ALPHAPIXELS = 0x1;
constexpr uint32_t DDPF_FOURCC = 0x4;
constexpr uint32_t DDPF_RGB = 0x40;
constexpr uint32_t DDPF_LUMINANCE = 0x2'0000;
constexpr uint32_t DDSCAPS_COMPLEX = 0x8;
constexpr uint32_t DDSCAPS_TEXTURE = 0x1000;
constexpr uint32_t DDSCAPS_MIPMAP = 0x40'0000;
constexpr uint32_t DDSCAPS2_CUBEMAP = 0x200;
constexpr uint32_t DDSCAPS2_CUBEMAP_FACES = 0xfc00;
constexpr uint32_t DDSCAPS2_VOLUME = 0x20'0000;
constexpr uint32_t DIMENSION_TEXTURE2D = 3;
constexpr uint32_t MISC_TEXTURECUBE = 0x4;
constexpr uint32_t D3DFMT_A16B16G16R16 = 36; // FourCC numérique du RVBA 16 bits de l'ancien en-tête
constexpr uint32_t DXGI_BC4_UNORM = 80;
constexpr uint32_t DXGI_BC5_UNORM = 83;

constexpr uint32_t fourcc(const char (&s)[5])
{
    return uint32_t(uint8_t(s[0])) | uint32_t(uint8_t(s[1])) << 8 | uint32_t(uint8_t(s[2])) << 16 | uint32_t(uint8_t(s[3])) << 24;
}

uint32_t le32(const std::vector<uint8_t>& b, size_t at)
{
    if (b.size() < at + 4) malformed("en-tête tronqué");
    return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}

// Le FourCC en texte s'il est imprimable, sinon le nombre que les anciens programmes y mettent
std::string fourccName(uint32_t f)
{
    std::string s;
    for (int i = 0; i < 4; ++i) {
        const char c = static_cast<char>((f >> (8 * i)) & 0xff);
        if (!((c > ' ' && c <= '~') || c == ' ')) return std::to_string(f);
        s += c;
    }
    return s;
}

// ---------------------------------------------------------------- formats lus

// Une couche d'un pixel non compressé : sa place et sa plus grande valeur
struct Field {
    bool present = false;
    uint32_t shift = 0, max = 0;

    static Field make(uint32_t mask, uint32_t bits)
    {
        if (mask == 0) return {};
        const uint32_t shift = static_cast<uint32_t>(std::countr_zero(mask));
        const uint32_t max = mask >> shift;
        if ((max & (max + 1)) != 0 || (bits < 32 && (mask >> bits) != 0))
            malformed("le masque de couche " + hex(mask) + " n'est pas un champ continu d'un pixel de " + std::to_string(bits) + " bits");
        return {true, shift, max};
    }
    uint8_t get(uint32_t pixel) const
    {
        const uint64_t v = (pixel >> shift) & max, m = max;
        return static_cast<uint8_t>((v * 255 + m / 2) / m);
    }
    uint16_t get16(uint32_t pixel) const
    {
        const uint64_t v = (pixel >> shift) & max, m = max;
        return static_cast<uint16_t>((v * 65535 + m / 2) / m);
    }
};

enum class Kind : uint8_t { Masks, Bc1, Bc2, Bc3, Unorm16, Bc4, Bc5, Bc6Unsigned, Bc6Signed, Bc7 };
enum class Layout : uint8_t { Gray, GrayA, Rgb, Rgba };

int channelsOf(Layout l)
{
    return l == Layout::Gray ? 1 : l == Layout::GrayA ? 2 : l == Layout::Rgb ? 3 : 4;
}

RasterImage::Layout rasterLayout(Layout l)
{
    switch (l) {
    case Layout::Gray: return RasterImage::Layout::Gray;
    case Layout::GrayA: return RasterImage::Layout::GrayA;
    case Layout::Rgb: return RasterImage::Layout::Rgb;
    case Layout::Rgba: return RasterImage::Layout::Rgba;
    }
    return RasterImage::Layout::Rgba;
}

struct Encoding {
    Kind kind = Kind::Masks;
    size_t bytes = 0; // Masks : octets d'un pixel
    bool gray = false;
    std::array<Field, 4> fields{}; // rouge (ou luminance), vert, bleu, alpha
    size_t stored = 0;             // Unorm16 : couches stockées (1, 2 ou 4)

    static Encoding masks(uint32_t bits, std::array<uint32_t, 4> m, bool gray)
    {
        if (bits != 8 && bits != 16 && bits != 24 && bits != 32)
            malformed(std::to_string(bits) + " bits par pixel au lieu de 8, 16, 24 ou 32");
        Encoding e;
        e.bytes = bits / 8;
        e.gray = gray;
        for (int i = 0; i < 4; ++i) e.fields[size_t(i)] = Field::make(m[size_t(i)], bits);
        const bool colour = gray ? e.fields[0].present : (e.fields[0].present || e.fields[1].present || e.fields[2].present);
        if (!colour) malformed("le format de pixel n'a pas de masque de couleur");
        return e;
    }
    static Encoding of(Kind k, size_t stored = 0)
    {
        Encoding e;
        e.kind = k;
        e.stored = stored;
        return e;
    }

    Layout layout() const
    {
        switch (kind) {
        case Kind::Masks:
            if (gray) return fields[3].present ? Layout::GrayA : Layout::Gray;
            return fields[3].present ? Layout::Rgba : Layout::Rgb;
        case Kind::Unorm16: return stored == 1 ? Layout::Gray : stored == 2 ? Layout::Rgb : Layout::Rgba;
        case Kind::Bc4: return Layout::Gray;
        case Kind::Bc5:
        case Kind::Bc6Unsigned:
        case Kind::Bc6Signed: return Layout::Rgb;
        default: return Layout::Rgba;
        }
    }
    // Octets d'un bloc de 4 × 4 ; 0 sans compression
    size_t blockSize() const
    {
        switch (kind) {
        case Kind::Masks:
        case Kind::Unorm16: return 0;
        case Kind::Bc1:
        case Kind::Bc4: return 8;
        default: return 16;
        }
    }
    // Précision des composantes après décodage
    uint32_t bitsPerChannel() const
    {
        if (kind == Kind::Bc6Unsigned || kind == Kind::Bc6Signed) return 32;
        if (kind == Kind::Unorm16) return 16;
        if (kind != Kind::Masks) return 8;
        uint32_t bits = 0;
        for (const Field& f : fields)
            if (f.present) bits = std::max(bits, static_cast<uint32_t>(32 - std::countl_zero(f.max)));
        return bits;
    }
    // Pas d'une ligne stockée et taille du premier niveau (lignes de blocs pour BC)
    std::pair<size_t, size_t> levelLayout(uint32_t width, uint32_t height, std::optional<uint32_t> pitch) const
    {
        const uint64_t w = width, h = height;
        uint64_t rowBytes, rows;
        if (kind == Kind::Masks || kind == Kind::Unorm16) {
            const uint64_t packed = w * (kind == Kind::Masks ? bytes : 2 * stored);
            rowBytes = pitch ? *pitch : packed;
            if (rowBytes < packed)
                malformed("le pas de ligne " + std::to_string(rowBytes) + " est plus petit que la ligne de pixels de " + std::to_string(packed) + " octets");
            rows = h;
        } else {
            rowBytes = (w + 3) / 4 * blockSize();
            rows = (h + 3) / 4;
        }
        const uint64_t size = rowBytes * rows; // au plus 2^32 · 2^32 : pas de débordement sur 64 bits
        if (rowBytes > SIZE_MAX || size / (rows ? rows : 1) != rowBytes || size > SIZE_MAX) malformed("taille des pixels hors limites");
        return {static_cast<size_t>(rowBytes), static_cast<size_t>(size)};
    }
};

// L'ancien format de pixel : un FourCC ou des masques
Encoding legacyEncoding(const std::vector<uint8_t>& b)
{
    const uint32_t flags = le32(b, 80), cc = le32(b, 84), bits = le32(b, 88);
    const uint32_t alpha = (flags & DDPF_ALPHAPIXELS) ? le32(b, 104) : 0;
    if (flags & DDPF_FOURCC) {
        if (cc == D3DFMT_A16B16G16R16) return Encoding::of(Kind::Unorm16, 4);
        if (cc == fourcc("DXT1")) return Encoding::of(Kind::Bc1);
        if (cc == fourcc("DXT3")) return Encoding::of(Kind::Bc2);
        if (cc == fourcc("DXT5")) return Encoding::of(Kind::Bc3);
        // Correspondance de Microsoft (DirectXTex, Pillow) : rouge dans le premier bloc d'ATI2, vert dans le second
        if (cc == fourcc("ATI1") || cc == fourcc("BC4U")) return Encoding::of(Kind::Bc4);
        if (cc == fourcc("ATI2") || cc == fourcc("BC5U")) return Encoding::of(Kind::Bc5);
        if (cc == fourcc("BC4S") || cc == fourcc("BC5S")) unsupported("les textures signées (SNORM) « " + fourccName(cc) + " » ne sont pas lues");
        if (cc == fourcc("DXT2") || cc == fourcc("DXT4")) unsupported("les textures DXT2/DXT4 à alpha prémultiplié ne sont pas lues");
        unsupported("la compression « " + fourccName(cc) + " » n'est pas lue (DXT1, DXT3, DXT5, ATI1/BC4U et ATI2/BC5U le sont)");
    }
    if (flags & DDPF_RGB) return Encoding::masks(bits, {le32(b, 92), le32(b, 96), le32(b, 100), alpha}, false);
    if (flags & DDPF_LUMINANCE) return Encoding::masks(bits, {le32(b, 92), 0, 0, alpha}, true);
    unsupported("les indicateurs de format de pixel " + hex(flags) + " ne sont ni RVB, ni luminance, ni une compression lue");
}

// Le format DXGI de l'en-tête DX10, pour les textures 2D
Encoding dx10Encoding(const std::vector<uint8_t>& b)
{
    const uint32_t dxgi = le32(b, kHeader), dimension = le32(b, kHeader + 4);
    if (dimension != DIMENSION_TEXTURE2D) unsupported("seules les textures 2D sont lues (dimension " + std::to_string(dimension) + ")");
    // miscFlags2, bits 0 à 2 : le mode d'alpha ; 2 est prémultiplié (seulement pour les formats avec alpha)
    const bool withAlpha = dxgi == 9 || dxgi == 11 || (dxgi >= 27 && dxgi <= 29) || (dxgi >= 73 && dxgi <= 78) || dxgi == 87 || dxgi == 90 || dxgi == 91 || (dxgi >= 97 && dxgi <= 99);
    if ((le32(b, kHeader + 16) & 0x7) == 2 && withAlpha)
        unsupported("les textures DX10 à alpha prémultiplié ne sont pas lues (format DXGI " + std::to_string(dxgi) + ")");
    constexpr std::array<uint32_t, 4> RGBA{0xff, 0xff00, 0xff'0000, 0xff00'0000};
    constexpr std::array<uint32_t, 4> BGRA{0xff'0000, 0xff00, 0xff, 0xff00'0000};
    constexpr std::array<uint32_t, 4> BGRX{0xff'0000, 0xff00, 0xff, 0};
    if (dxgi >= 27 && dxgi <= 29) return Encoding::masks(32, RGBA, false);
    if (dxgi == 9 || dxgi == 11) return Encoding::of(Kind::Unorm16, 4); // sans type, puis UNORM
    if (dxgi == 33 || dxgi == 35) return Encoding::of(Kind::Unorm16, 2);
    if (dxgi == 53 || dxgi == 56) return Encoding::of(Kind::Unorm16, 1);
    if (dxgi == 87 || dxgi == 90 || dxgi == 91) return Encoding::masks(32, BGRA, false);
    if (dxgi == 88 || dxgi == 92 || dxgi == 93) return Encoding::masks(32, BGRX, false);
    if (dxgi >= 70 && dxgi <= 72) return Encoding::of(Kind::Bc1);
    if (dxgi >= 73 && dxgi <= 75) return Encoding::of(Kind::Bc2);
    if (dxgi >= 76 && dxgi <= 78) return Encoding::of(Kind::Bc3);
    if (dxgi == 79 || dxgi == 80) return Encoding::of(Kind::Bc4);
    if (dxgi == 82 || dxgi == 83) return Encoding::of(Kind::Bc5);
    if (dxgi == 94 || dxgi == 95) return Encoding::of(Kind::Bc6Unsigned);
    if (dxgi == 96) return Encoding::of(Kind::Bc6Signed);
    if (dxgi >= 97 && dxgi <= 99) return Encoding::of(Kind::Bc7);
    if (dxgi == 81 || dxgi == 84) unsupported("les textures BC4 et BC5 signées (SNORM) ne sont pas lues (format DXGI " + std::to_string(dxgi) + ")");
    unsupported("le format DXGI " + std::to_string(dxgi) + " n'est pas lu (BC1 à BC7, RVBA ou BGRA 8 bits et R, RG ou RVBA 16 bits le sont)");
}

// Niveaux d'une chaîne de mips complète : le plus grand côté divisé par deux jusqu'à 1
uint32_t mipLevels(uint32_t width, uint32_t height)
{
    return static_cast<uint32_t>(32 - std::countl_zero(std::max({width, height, 1u})));
}

// ---------------------------------------------------------------- blocs (bc.rs)

using Block = std::array<std::array<uint8_t, 4>, 16>; // les 16 texels d'un bloc, ligne par ligne, en RVBA
using Mask = uint16_t;                                 // bit t : le texel t est dans l'image

std::array<uint8_t, 3> rgb565(uint16_t c)
{
    const auto scale = [](uint32_t v, uint32_t max) { return static_cast<uint8_t>((v * 255 + max / 2) / max); };
    return {scale(c >> 11, 31), scale((c >> 5) & 63, 63), scale(c & 31, 31)};
}

// Les couleurs que choisissent les indices d'un bloc de couleur : quatre (BC1 avec c0 > c1, BC2, BC3) avec deux aux
// tiers, ou trois avec le milieu et le noir transparent
std::array<std::array<uint8_t, 4>, 4> colourPalette(uint16_t c0, uint16_t c1, bool four)
{
    const auto a = rgb565(c0), b = rgb565(c1);
    const auto mix = [&](uint32_t wa, uint32_t wb) {
        const uint32_t d = wa + wb;
        const auto at = [&](size_t i) { return static_cast<uint8_t>((wa * a[i] + wb * b[i] + d / 2) / d); };
        return std::array<uint8_t, 4>{at(0), at(1), at(2), 255};
    };
    if (four) return {{{a[0], a[1], a[2], 255}, {b[0], b[1], b[2], 255}, mix(2, 1), mix(1, 2)}};
    return {{{a[0], a[1], a[2], 255}, {b[0], b[1], b[2], 255}, mix(1, 1), {0, 0, 0, 0}}};
}

// Les huit valeurs d'un bloc de valeurs : six aux septièmes quand a0 > a1, sinon quatre aux cinquièmes puis 0 et 255
std::array<uint8_t, 8> alphaPalette(uint8_t a0b, uint8_t a1b)
{
    const uint32_t a0 = a0b, a1 = a1b;
    std::array<uint32_t, 8> p{a0, a1, 0, 0, 0, 0, 0, 255};
    if (a0 > a1) {
        for (uint32_t k = 2; k < 8; ++k) p[k] = ((8 - k) * a0 + (k - 1) * a1 + 3) / 7;
    } else {
        for (uint32_t k = 2; k < 6; ++k) p[k] = ((6 - k) * a0 + (k - 1) * a1 + 2) / 5;
    }
    std::array<uint8_t, 8> out{};
    for (size_t i = 0; i < 8; ++i) out[i] = static_cast<uint8_t>(p[i]);
    return out;
}
uint64_t le64(const uint8_t* b, size_t n)
{
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) v |= uint64_t(b[i]) << (8 * i);
    return v;
}

// Un bloc de couleur en 16 texels RVBA ; seul l'ordre c0 <= c1 de BC1 donne trois couleurs et le noir transparent
Block decodeColour(const uint8_t* block, bool oneBitAlpha)
{
    const uint16_t c0 = static_cast<uint16_t>(le64(block, 2)), c1 = static_cast<uint16_t>(le64(block + 2, 2));
    const auto palette = colourPalette(c0, c1, c0 > c1 || !oneBitAlpha);
    const uint32_t indices = static_cast<uint32_t>(le64(block + 4, 4));
    Block out{};
    for (size_t t = 0; t < 16; ++t) out[t] = palette[(indices >> (2 * t)) & 3];
    return out;
}

// L'alpha de BC2 : quatre bits par texel
std::array<uint8_t, 16> decodeBc2Alpha(const uint8_t* block)
{
    const uint64_t bits = le64(block, 8);
    std::array<uint8_t, 16> out{};
    for (size_t t = 0; t < 16; ++t) out[t] = static_cast<uint8_t>(((bits >> (4 * t)) & 0xf) * 17);
    return out;
}

// Un bloc de valeurs (alpha de BC3, BC4, chaque moitié de BC5)
std::array<uint8_t, 16> decodeValues(const uint8_t* block)
{
    const auto palette = alphaPalette(block[0], block[1]);
    const uint64_t bits = le64(block + 2, 6);
    std::array<uint8_t, 16> out{};
    for (size_t t = 0; t < 16; ++t) out[t] = palette[(bits >> (3 * t)) & 7];
    return out;
}

using Rgbf = std::array<float, 3>;

Rgbf rgbOf(const std::array<uint8_t, 4>& texel)
{
    return {float(texel[0]), float(texel[1]), float(texel[2])};
}

// RVB565 d'une couleur, chaque couche arrondie au niveau le plus proche (conversion saturante de Rust)
uint16_t to565(const Rgbf& c)
{
    const auto q = [](float v, float max) -> uint16_t {
        const float r = std::round(std::clamp(v, 0.0f, 255.0f) * max / 255.0f);
        if (!(r > 0)) return 0; // NaN et négatifs : 0, comme « as u16 »
        return static_cast<uint16_t>(r);
    };
    return static_cast<uint16_t>(q(c[0], 31.0f) << 11 | q(c[1], 63.0f) << 5 | q(c[2], 31.0f));
}

uint32_t distance(const std::array<uint8_t, 4>& a, const std::array<uint8_t, 4>& b)
{
    uint32_t s = 0;
    for (size_t i = 0; i < 3; ++i) {
        const uint32_t d = a[i] > b[i] ? uint32_t(a[i] - b[i]) : uint32_t(b[i] - a[i]);
        s += d * d;
    }
    return s;
}

// L'indice de la première entrée la plus proche et sa distance (ce que choisit min_by_key de Rust)
template<typename T, typename F>
std::pair<size_t, uint32_t> nearest(const T* palette, size_t n, F dist)
{
    std::pair<size_t, uint32_t> best{0, UINT32_MAX};
    for (size_t i = 0; i < n; ++i) {
        const uint32_t d = dist(palette[i]);
        if (d < best.second) {
            best = {i, d};
            if (d == 0) break;
        }
    }
    return n == 0 ? std::pair<size_t, uint32_t>{0, 0} : best;
}

std::array<uint8_t, 8> pack(uint16_t c0, uint16_t c1, uint32_t indices)
{
    return {uint8_t(c0), uint8_t(c0 >> 8), uint8_t(c1), uint8_t(c1 >> 8), uint8_t(indices), uint8_t(indices >> 8), uint8_t(indices >> 16), uint8_t(indices >> 24)};
}

// Somme des flottants de Rust (Iterator::sum part de -0,0)
float sum3(float a, float b, float c)
{
    float s = -0.0f;
    s += a;
    s += b;
    s += c;
    return s;
}

// Ordre total des flottants (f32::total_cmp)
int totalCmp(float a, float b)
{
    auto key = [](float v) {
        int32_t bits = std::bit_cast<int32_t>(v);
        bits ^= static_cast<int32_t>(static_cast<uint32_t>(bits >> 31) >> 1);
        return bits;
    };
    const int32_t x = key(a), y = key(b);
    return x < y ? -1 : x > y ? 1 : 0;
}

// Les bouts de l'étendue des couleurs le long de leur axe principal (vecteur propre dominant de la covariance, par la
// méthode des puissances), ramenés dans le cube RVB
std::pair<Rgbf, Rgbf> principalEndpoints(const Rgbf* colours, size_t count)
{
    const float n = static_cast<float>(std::max<size_t>(count, 1));
    Rgbf mean{};
    for (size_t i = 0; i < 3; ++i) {
        float s = -0.0f;
        for (size_t k = 0; k < count; ++k) s += colours[k][i];
        mean[i] = s / n;
    }
    float cov[3][3] = {};
    for (size_t k = 0; k < count; ++k) {
        const Rgbf& c = colours[k];
        const float d[3] = {c[0] - mean[0], c[1] - mean[1], c[2] - mean[2]};
        for (size_t i = 0; i < 3; ++i)
            for (size_t j = 0; j < 3; ++j) cov[i][j] += d[i] * d[j];
    }
    const auto times = [&](const Rgbf& a) {
        Rgbf r{};
        for (size_t i = 0; i < 3; ++i) r[i] = cov[i][0] * a[0] + cov[i][1] * a[1] + cov[i][2] * a[2];
        return r;
    };
    const auto iterate = [&](size_t start) {
        Rgbf axis{};
        axis[start] = 1.0f;
        for (int step = 0; step < 8; ++step) {
            const Rgbf next = times(axis);
            const float len = std::sqrt(sum3(next[0] * next[0], next[1] * next[1], next[2] * next[2]));
            if (!std::isnormal(len)) break;
            const Rgbf normalised{next[0] / len, next[1] / len, next[2] / len};
            // Un pas qui rend le même axe, au bit près, le rend à chaque pas suivant
            if (std::bit_cast<uint32_t>(normalised[0]) == std::bit_cast<uint32_t>(axis[0]) && std::bit_cast<uint32_t>(normalised[1]) == std::bit_cast<uint32_t>(axis[1])
                && std::bit_cast<uint32_t>(normalised[2]) == std::bit_cast<uint32_t>(axis[2]))
                break;
            axis = normalised;
        }
        return axis;
    };
    const auto spread = [&](const Rgbf& a) {
        const Rgbf t = times(a);
        return sum3(t[0] * a[0], t[1] * a[1], t[2] * a[2]);
    };
    // Depuis l'axe de chaque couche, en gardant celui le long duquel les couleurs s'étendent le plus (max_by de Rust :
    // le dernier à égalité)
    Rgbf axis = iterate(0);
    for (size_t s = 1; s < 3; ++s) {
        const Rgbf other = iterate(s);
        if (totalCmp(spread(axis), spread(other)) <= 0) axis = other;
    }
    const auto along = [&](const Rgbf& c) { return (c[0] - mean[0]) * axis[0] + (c[1] - mean[1]) * axis[1] + (c[2] - mean[2]) * axis[2]; };
    float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
    for (size_t k = 0; k < count; ++k) {
        const float t = along(colours[k]);
        lo = std::fmin(lo, t);
        hi = std::fmax(hi, t);
    }
    const auto at = [&](float t) {
        Rgbf r{};
        for (size_t i = 0; i < 3; ++i) r[i] = std::clamp(mean[i] + t * axis[i], 0.0f, 255.0f);
        return r;
    };
    if (lo > hi) return {mean, mean};
    return {at(lo), at(hi)};
}

// Range les extrémités pour le mode (c0 > c1 pour quatre couleurs, c0 <= c1 pour trois) et prend pour chaque texel la
// couleur la plus proche de la palette. Rend le bloc et son erreur quadratique
std::pair<std::array<uint8_t, 8>, uint32_t> fit(const Block& block, Mask opaque, Mask transparent, uint16_t e0, uint16_t e1, bool four)
{
    const auto [c0, c1] = (four == (e0 >= e1)) ? std::pair{e0, e1} : std::pair{e1, e0};
    // Des extrémités égales ne peuvent être dans l'ordre à quatre couleurs : la palette n'a alors qu'une couleur
    const bool fourColours = four && c0 > c1;
    const auto palette = colourPalette(c0, c1, fourColours);
    const size_t choices = fourColours ? 4 : 3;
    uint32_t indices = 0, error = 0;
    for (size_t t = 0; t < 16; ++t) {
        uint32_t index = 0;
        if ((transparent >> t) & 1) {
            index = 3;
        } else if ((opaque >> t) & 1) {
            const auto [i, d] = nearest(palette.data(), choices, [&](const std::array<uint8_t, 4>& p) { return distance(block[t], p); });
            error += d;
            index = static_cast<uint32_t>(i);
        }
        indices |= index << (2 * t);
    }
    return {pack(c0, c1, indices), error};
}

// Les extrémités qui minimisent l'erreur pour les indices déjà choisis (équations normales 2 × 2 par couche) ; rien
// quand les indices ne contraignent pas les deux extrémités
std::optional<std::pair<uint16_t, uint16_t>> leastSquares(const Block& block, Mask opaque, const std::array<uint8_t, 8>& bytes)
{
    const uint16_t c0 = static_cast<uint16_t>(bytes[0] | bytes[1] << 8), c1 = static_cast<uint16_t>(bytes[2] | bytes[3] << 8);
    const uint32_t indices = static_cast<uint32_t>(le64(bytes.data() + 4, 4));
    const bool four = c0 > c1;
    float aa = 0, ab = 0, bb = 0;
    float ax[3] = {}, bx[3] = {};
    for (size_t t = 0; t < 16; ++t) {
        if (((opaque >> t) & 1) == 0) continue;
        const uint32_t i = (indices >> (2 * t)) & 3;
        float a; // part de c0 que tient l'indice
        if (i == 0) a = 1.0f;
        else if (i == 1) a = 0.0f;
        else if (four) a = i == 2 ? 2.0f / 3.0f : 1.0f / 3.0f;
        else if (i == 2) a = 0.5f;
        else continue;
        const float b = 1.0f - a;
        const Rgbf c = rgbOf(block[t]);
        aa += a * a;
        ab += a * b;
        bb += b * b;
        for (size_t k = 0; k < 3; ++k) {
            ax[k] += a * c[k];
            bx[k] += b * c[k];
        }
    }
    const float det = aa * bb - ab * ab;
    if (std::fabs(det) < 1e-3f) return std::nullopt;
    Rgbf e0{}, e1{};
    for (size_t k = 0; k < 3; ++k) {
        e0[k] = (ax[k] * bb - bx[k] * ab) / det;
        e1[k] = (bx[k] * aa - ax[k] * ab) / det;
    }
    return std::pair{to565(e0), to565(e1)};
}

// Un bloc de couleur (extrémités puis indices de 2 bits) pour les couleurs des texels opaques, les transparents sur
// l'indice transparent de BC1. bc1 permet le mode à trois couleurs ; BC2 et BC3 décodent toujours quatre couleurs
std::array<uint8_t, 8> colourBlock(const Block& block, Mask opaque, Mask transparent, bool bc1)
{
    std::array<Rgbf, 16> buffer{};
    size_t n = 0;
    for (size_t t = 0; t < 16; ++t)
        if ((opaque >> t) & 1) buffer[n++] = rgbOf(block[t]);
    if (n == 0) return pack(0, 0, transparent != 0 ? UINT32_MAX : 0); // rien de visible
    bool single = true;
    for (size_t k = 1; k < n; ++k) single = single && buffer[k] == buffer[0];
    const auto [lo, hi] = single ? std::pair{buffer[0], buffer[0]} : principalEndpoints(buffer.data(), n);
    std::pair<uint16_t, uint16_t> candidate{to565(lo), to565(hi)};
    std::array<std::pair<uint16_t, uint16_t>, 3> fitted{candidate, candidate, candidate};
    size_t count = 1;
    static constexpr bool kThree[] = {false}, kBoth[] = {true, false}, kFour[] = {true};
    const bool* modes = transparent != 0 ? kThree : bc1 ? kBoth : kFour;
    const size_t modeCount = transparent != 0 ? 1 : bc1 ? 2 : 1;
    std::optional<std::pair<uint32_t, std::array<uint8_t, 8>>> best;
    // Chaque affinage part du meilleur bloc : ses indices donnent les extrémités des moindres carrés, un candidat de plus
    for (int round = 0; round < 3; ++round) {
        const auto [e0, e1] = candidate;
        for (size_t m = 0; m < modeCount; ++m) {
            const auto [bytes, error] = fit(block, opaque, transparent, e0, e1, modes[m]);
            if (!best || error < best->first) best = std::pair{error, bytes};
        }
        if (!best) break;
        if (best->first == 0 || round == 2) break;
        const auto next = leastSquares(block, opaque, best->second);
        if (!next) break;
        // Une paire déjà essayée (dans un ordre ou l'autre) redonnerait le même bloc
        bool seen = false;
        for (size_t k = 0; k < count; ++k)
            seen = seen || fitted[k] == *next || (fitted[k].second == next->first && fitted[k].first == next->second);
        if (seen) break;
        if (count < fitted.size()) fitted[count++] = *next;
        candidate = *next;
    }
    return best ? best->second : std::array<uint8_t, 8>{};
}

Mask selectTransparent(const Block& block, Mask inside)
{
    Mask m = 0;
    for (size_t t = 0; t < 16; ++t)
        if (((inside >> t) & 1) && block[t][3] < 128) m = static_cast<Mask>(m | 1u << t);
    return m;
}

// Bloc BC1 : les texels à moins de la moitié d'opacité deviennent le noir transparent
std::array<uint8_t, 8> encodeBc1(const Block& block, Mask inside)
{
    const Mask transparent = selectTransparent(block, inside);
    return colourBlock(block, static_cast<Mask>(inside & ~transparent), transparent, true);
}

std::array<uint8_t, 8> valueFit(const std::array<uint8_t, 16>& values, Mask inside, uint8_t a0, uint8_t a1, uint32_t& error)
{
    const auto palette = alphaPalette(a0, a1);
    uint64_t bits = 0;
    error = 0;
    for (size_t t = 0; t < 16; ++t) {
        if (((inside >> t) & 1) == 0) continue;
        const uint8_t v = values[t];
        const auto [i, d] = nearest(palette.data(), 8, [v](uint8_t p) {
            const uint32_t x = p > v ? uint32_t(p - v) : uint32_t(v - p);
            return x * x;
        });
        error += d;
        bits |= uint64_t(i) << (3 * t);
    }
    return {a0, a1, uint8_t(bits), uint8_t(bits >> 8), uint8_t(bits >> 16), uint8_t(bits >> 24), uint8_t(bits >> 32), uint8_t(bits >> 40)};
}

// Bloc de 16 valeurs (alpha de BC3, BC4, moitié de BC5) : le mode à huit valeurs entre les extrêmes, ou celui à six
// valeurs entre les extrêmes hors 0 et 255 plus 0 et 255 exacts, celui qui colle le mieux
std::array<uint8_t, 8> valueBlock(const std::array<uint8_t, 16>& values, Mask inside)
{
    std::optional<std::pair<uint8_t, uint8_t>> all, mid;
    const auto widen = [](std::optional<std::pair<uint8_t, uint8_t>>& r, uint8_t v) {
        r = r ? std::pair{std::min(r->first, v), std::max(r->second, v)} : std::pair{v, v};
    };
    for (size_t t = 0; t < 16; ++t) {
        if (((inside >> t) & 1) == 0) continue;
        widen(all, values[t]);
        if (values[t] != 0 && values[t] != 255) widen(mid, values[t]);
    }
    const auto [lo, hi] = all.value_or(std::pair<uint8_t, uint8_t>{0, 0});
    uint32_t eightError = 0, sixError = 0;
    const auto eight = valueFit(values, inside, hi, lo, eightError);
    const auto [midLo, midHi] = mid.value_or(std::pair<uint8_t, uint8_t>{0, 0});
    const auto six = valueFit(values, inside, midLo, midHi, sixError);
    return sixError < eightError ? six : eight;
}

// Bloc BC2 : quatre bits d'alpha par texel, puis un bloc à quatre couleurs
std::array<uint8_t, 16> encodeBc2(const Block& block, Mask inside)
{
    uint64_t bits = 0;
    for (size_t t = 0; t < 16; ++t) bits |= ((uint64_t(block[t][3]) * 15 + 127) / 255) << (4 * t);
    const auto colour = colourBlock(block, inside, 0, false);
    std::array<uint8_t, 16> out{};
    for (size_t i = 0; i < 8; ++i) out[i] = uint8_t(bits >> (8 * i)), out[8 + i] = colour[i];
    return out;
}

// Bloc BC3 : un bloc d'alpha interpolé, puis un bloc à quatre couleurs
std::array<uint8_t, 16> encodeBc3(const Block& block, Mask inside)
{
    std::array<uint8_t, 16> alphas{};
    for (size_t t = 0; t < 16; ++t) alphas[t] = block[t][3];
    const auto alpha = valueBlock(alphas, inside);
    const auto colour = colourBlock(block, inside, 0, false);
    std::array<uint8_t, 16> out{};
    for (size_t i = 0; i < 8; ++i) out[i] = alpha[i], out[8 + i] = colour[i];
    return out;
}

// ---------------------------------------------------------------- lecture

struct Texture {
    uint32_t flags = 0, width = 0, height = 0;
    uint32_t faces = 0, arraySize = 1, levels = 1;
    Encoding encoding;
    size_t start = 0;

    // Lit l'en-tête en refusant ce qui ne se lit pas (Texture::parse)
    explicit Texture(const std::vector<uint8_t>& b)
    {
        if (b.size() < 4 || std::memcmp(b.data(), "DDS ", 4) != 0) malformed("la signature « DDS » manque");
        if (le32(b, 4) != 124) malformed("la taille de l'en-tête n'est pas 124");
        flags = le32(b, 8);
        height = le32(b, 12);
        width = le32(b, 16);
        const uint32_t depth = le32(b, 24), caps2 = le32(b, 112);
        if ((caps2 & DDSCAPS2_VOLUME) || ((flags & DDSD_DEPTH) && depth > 1)) unsupported("les textures de volume ne sont pas lues");
        const bool dx10 = (le32(b, 80) & DDPF_FOURCC) != 0 && le32(b, 84) == fourcc("DX10");
        encoding = dx10 ? dx10Encoding(b) : legacyEncoding(b);
        start = dx10 ? kHeader + kDx10Header : kHeader;
        if (b.size() < start) malformed("en-tête tronqué");
        if (width == 0 || height == 0) malformed("la texture n'a pas de pixels");
        levels = std::max(1u, le32(b, 28));
        if (dx10) {
            arraySize = le32(b, kHeader + 12);
            if (!arraySize) malformed("tableau de textures vide");
        }
        // DX10 annonce des cubes entiers. Un ancien en-tête peut omettre des faces.
        if (dx10 && (le32(b, kHeader + 8) & MISC_TEXTURECUBE)) faces = 0x3f;
        else if (caps2 & DDSCAPS2_CUBEMAP) {
            faces = (caps2 & DDSCAPS2_CUBEMAP_FACES) >> 10;
            if (!faces) malformed("cubemap sans face");
        }
        if (faces && width != height) malformed("les faces de la texture cubique ne sont pas carrées");
    }
};

// Une ligne d'échantillons 16 bits petit-boutistes ; deux couches stockées sont rouge et vert, en RVB avec un bleu à 0
template<typename Convert>
void unorm16Row(const uint8_t* src, size_t width, size_t stored, size_t first, Convert convert)
{
    for (size_t x = 0; x < width; ++x) {
        const uint8_t* s = src + x * stored * 2;
        if (stored == 2) {
            convert(first + x * 3, uint16_t(s[0] | s[1] << 8));
            convert(first + x * 3 + 1, uint16_t(s[2] | s[3] << 8));
            convert(first + x * 3 + 2, uint16_t(0));
        } else {
            for (size_t c = 0; c < stored; ++c) convert(first + x * stored + c, uint16_t(s[2 * c] | s[2 * c + 1] << 8));
        }
    }
}

void decodeSurface(const Texture& tex, const uint8_t* data, size_t rowPitch, RasterImage& out)
{
    const Encoding& enc = tex.encoding;
    const Layout layout = enc.layout();
    const size_t channels = static_cast<size_t>(channelsOf(layout));
    // Un masque de 10 à 32 bits reste entier. Seuls les blocs BC6H décrivent des demi-flottants.
    const bool hdr = enc.kind == Kind::Bc6Unsigned || enc.kind == Kind::Bc6Signed;
    const bool wide = enc.bitsPerChannel() > 8;
    const RasterImage::Sample sample = hdr ? RasterImage::Sample::F32 : wide ? RasterImage::Sample::U16 : RasterImage::Sample::U8;
    RasterImage img;
    if (!img.allocate(int(tex.width), int(tex.height), rasterLayout(layout), sample)) throw DdsFailure{"Mémoire insuffisante pour ouvrir la texture DDS."};
    const size_t w = tex.width, h = tex.height;

    if (enc.kind == Kind::Masks) {
        // Pixels non compressés : chaque couche lue d'après son masque
        const size_t picks[4] = {0, enc.gray ? size_t(3) : size_t(1), 2, 3};
        for (size_t y = 0; y < h; ++y) {
            const uint8_t* row = data + y * rowPitch;
            for (size_t x = 0; x < w; ++x) {
                uint32_t pixel = 0;
                for (size_t k = enc.bytes; k-- > 0;) pixel = pixel << 8 | row[x * enc.bytes + k];
                for (size_t c = 0; c < channels; ++c) {
                    const Field& f = enc.fields[picks[c]];
                    const size_t i = (y * w + x) * channels + c;
                    if (wide) img.setU16(i, f.present ? f.get16(pixel) : 0);
                    else img.data[i] = f.present ? f.get(pixel) : 0;
                }
            }
        }
    } else if (enc.kind == Kind::Unorm16) {
        // Toujours plus de 8 bits : les échantillons tels quels
        for (size_t y = 0; y < h; ++y)
            unorm16Row(data + y * rowPitch, w, enc.stored, y * w * channels, [&](size_t i, uint16_t v) { img.setU16(i, v); });
    } else {
        const size_t blockSize = enc.blockSize(), blocksX = (w + 3) / 4, blocksY = (h + 3) / 4;
        for (size_t by = 0; by < blocksY; ++by) {
            for (size_t bx = 0; bx < blocksX; ++bx) {
                const uint8_t* block = data + (by * blocksX + bx) * blockSize;
                if (hdr) {
                    // Le pas de bcdec est exprimé en flottants. Conserver les valeurs HDR et négatives.
                    float rgb[4 * 4 * 3];
                    bcdec_bc6h_float(block, rgb, 4 * 3, enc.kind == Kind::Bc6Signed);
                    const size_t cols = std::min<size_t>(4, w - bx * 4), rows = std::min<size_t>(4, h - by * 4);
                    for (size_t y = 0; y < rows; ++y) {
                        const size_t pixel = (by * 4 + y) * w + bx * 4;
                        std::memcpy(img.data.data() + pixel * 3 * sizeof(float), rgb + y * 12, cols * 3 * sizeof(float));
                    }
                    continue;
                }
                Block texels{};
                const auto values = [&](std::initializer_list<std::array<uint8_t, 16>> chans) {
                    Block v{};
                    size_t c = 0;
                    for (const auto& ch : chans) {
                        for (size_t t = 0; t < 16; ++t) v[t][c] = ch[t];
                        ++c;
                    }
                    return v;
                };
                const auto withAlpha = [](Block colour, const std::array<uint8_t, 16>& alpha) {
                    for (size_t t = 0; t < 16; ++t) colour[t][3] = alpha[t];
                    return colour;
                };
                switch (enc.kind) {
                case Kind::Bc7: bcdec_bc7(block, texels.data(), 4 * 4); break;
                case Kind::Bc1: texels = decodeColour(block, true); break;
                case Kind::Bc2: texels = withAlpha(decodeColour(block + 8, false), decodeBc2Alpha(block)); break;
                case Kind::Bc4: texels = values({decodeValues(block)}); break;
                case Kind::Bc5: texels = values({decodeValues(block), decodeValues(block + 8)}); break;
                default: texels = withAlpha(decodeColour(block + 8, false), decodeValues(block)); break;
                }
                for (size_t t = 0; t < 16; ++t) {
                    const size_t x = bx * 4 + t % 4, y = by * 4 + t / 4;
                    if (x >= w || y >= h) continue;
                    for (size_t c = 0; c < channels; ++c) img.data[(y * w + x) * channels + c] = texels[t][c];
                }
            }
        }
    }
    out = std::move(img);
}

bool decodeTexture(const std::vector<uint8_t>& b, RasterImage& out, std::string& error,
                   const std::function<bool(const DdsSurface&)>& surface)
{
    const Texture tex(b);
    const auto& enc = tex.encoding;
    if (!rasterSizeOk(tex.width, tex.height, 1, error)) return false;
    std::optional<uint32_t> pitch;
    if (tex.flags & DDSD_PITCH) pitch = le32(b, 20);
    const auto [rowPitch, size] = enc.levelLayout(tex.width, tex.height, pitch);
    const uint64_t count = uint64_t(tex.arraySize) * (tex.faces ? std::popcount(tex.faces) : 1);
    // Chaque face est stockée avec ses propres niveaux de mip, jusqu'à la suivante.
    size_t stride = size;
    if (count > 1) {
        if (tex.levels > mipLevels(tex.width, tex.height)) malformed("trop de niveaux de mip");
        for (uint32_t mip = 1; mip < tex.levels; ++mip) {
            const size_t bytes = enc.levelLayout(std::max(1u, tex.width >> mip), std::max(1u, tex.height >> mip), {}).second;
            if (stride > SIZE_MAX - bytes) malformed("chaîne de mip trop grande");
            stride += bytes;
        }
    }
    if (count > (b.size() - tex.start) / stride) malformed("données de pixels tronquées");
    size_t index = 0;
    for (uint32_t item = 0; item < tex.arraySize; ++item) {
        for (int face = tex.faces ? 0 : -1; face < (tex.faces ? 6 : 0); ++face) {
            if (tex.faces && !(tex.faces & (1u << face))) continue;
            decodeSurface(tex, b.data() + tex.start + index * stride, rowPitch, out);
            if (!surface) {
                if (count > 1 || tex.levels > 1)
                    out.warnings.push_back(translate("core", "Le fichier contient plusieurs images ou niveaux de mip. Seule la première image est ouverte."));
                return true;
            }
            if (tex.levels > 1 && !index)
                out.warnings.push_back(translate("core", "Seul le niveau de mip de pleine résolution est ouvert pour chaque texture."));
            if (!surface({index++, size_t(count), item, tex.arraySize, face})) return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------- écriture

enum class Store : uint8_t { Luminance, LuminanceAlpha, Bgrx, Bgra, Bc1, Bc2, Bc3, Bc4, Bc5 };

bool isBlock(Store s)
{
    return s >= Store::Bc1;
}

// Octets d'un pixel, ou d'un bloc de 4 × 4
size_t unit(Store s)
{
    switch (s) {
    case Store::Luminance: return 1;
    case Store::LuminanceAlpha: return 2;
    case Store::Bgrx:
    case Store::Bgra: return 4;
    case Store::Bc1:
    case Store::Bc4: return 8;
    default: return 16;
    }
}

uint64_t rowBytes(Store s, uint64_t width)
{
    return isBlock(s) ? (width + 3) / 4 * unit(s) : width * unit(s);
}

uint64_t levelBytes(Store s, uint64_t width, uint64_t height)
{
    return rowBytes(s, width) * (isBlock(s) ? (height + 3) / 4 : height);
}

std::pair<size_t, size_t> half(std::pair<size_t, size_t> s)
{
    return {std::max<size_t>(s.first / 2, 1), std::max<size_t>(s.second / 2, 1)};
}

// L'en-tête « DDS  », DDS_HEADER et, pour BC4 et BC5, DDS_HEADER_DXT10 ; top : taille du premier niveau
std::vector<uint8_t> header(uint32_t width, uint32_t height, Store store, uint32_t levels, uint64_t top)
{
    const bool dx10 = store == Store::Bc4 || store == Store::Bc5;
    std::vector<uint8_t> b(dx10 ? kHeader + kDx10Header : kHeader, 0);
    const auto put = [&](size_t at, uint32_t v) {
        for (size_t i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * i));
    };
    // Sans compression : le pas d'une ligne ; compressé : tout le premier niveau (sa « taille linéaire »)
    const uint32_t sizeFlag = isBlock(store) ? DDSD_LINEARSIZE : DDSD_PITCH;
    const uint64_t pitchOrSize = isBlock(store) ? top : rowBytes(store, width);
    if (pitchOrSize > UINT32_MAX)
        encodeError("un niveau de " + std::to_string(width) + " × " + std::to_string(height) + " pixels est trop grand pour un en-tête DDS");
    const bool mipmapped = levels > 1;
    std::memcpy(b.data(), "DDS ", 4);
    put(4, 124);
    put(8, DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PIXELFORMAT | sizeFlag | (mipmapped ? DDSD_MIPMAPCOUNT : 0));
    put(12, height);
    put(16, width);
    put(20, static_cast<uint32_t>(pitchOrSize));
    put(28, levels);
    uint32_t pfFlags = 0, cc = 0, bits = 0;
    std::array<uint32_t, 4> masks{};
    switch (store) {
    case Store::Luminance: pfFlags = DDPF_LUMINANCE, bits = 8, masks = {0xff, 0, 0, 0}; break;
    case Store::LuminanceAlpha: pfFlags = DDPF_LUMINANCE | DDPF_ALPHAPIXELS, bits = 16, masks = {0xff, 0, 0, 0xff00}; break;
    case Store::Bgrx: pfFlags = DDPF_RGB, bits = 32, masks = {0xff'0000, 0xff00, 0xff, 0}; break;
    case Store::Bgra: pfFlags = DDPF_RGB | DDPF_ALPHAPIXELS, bits = 32, masks = {0xff'0000, 0xff00, 0xff, 0xff00'0000}; break;
    case Store::Bc1: pfFlags = DDPF_FOURCC, cc = fourcc("DXT1"); break;
    case Store::Bc2: pfFlags = DDPF_FOURCC, cc = fourcc("DXT3"); break;
    case Store::Bc3: pfFlags = DDPF_FOURCC, cc = fourcc("DXT5"); break;
    case Store::Bc4:
    case Store::Bc5: pfFlags = DDPF_FOURCC, cc = fourcc("DX10"); break;
    }
    put(76, 32);
    put(80, pfFlags);
    put(84, cc);
    put(88, bits);
    for (size_t i = 0; i < 4; ++i) put(92 + 4 * i, masks[i]);
    put(108, DDSCAPS_TEXTURE | (mipmapped ? DDSCAPS_COMPLEX | DDSCAPS_MIPMAP : 0));
    if (dx10) {
        // Une texture 2D, sans indicateurs, mode d'alpha inconnu
        put(kHeader, store == Store::Bc4 ? DXGI_BC4_UNORM : DXGI_BC5_UNORM);
        put(kHeader + 4, DIMENSION_TEXTURE2D);
        put(kHeader + 12, 1);
    }
    return b;
}

// Le bloc (bx, by) des texels RVBA, et ceux qui sont dans l'image
Block gather(const std::vector<uint8_t>& pixels, size_t width, size_t height, size_t bx, size_t by, Mask& inside)
{
    Block block{};
    inside = 0;
    for (size_t t = 0; t < 16; ++t) {
        const size_t x = bx * 4 + t % 4, y = by * 4 + t / 4;
        if (x < width && y < height) {
            std::memcpy(block[t].data(), pixels.data() + (y * width + x) * 4, 4);
            inside = static_cast<Mask>(inside | 1u << t);
        }
    }
    return block;
}

// La couche c du bloc (bx, by) de pixels à channels couches, et les texels dans l'image
std::array<uint8_t, 16> gatherChannel(const std::vector<uint8_t>& pixels, size_t width, size_t height, size_t channels, size_t c, size_t bx, size_t by, Mask& inside)
{
    std::array<uint8_t, 16> values{};
    inside = 0;
    for (size_t t = 0; t < 16; ++t) {
        const size_t x = bx * 4 + t % 4, y = by * 4 + t / 4;
        if (x < width && y < height) {
            values[t] = pixels[(y * width + x) * channels + c];
            inside = static_cast<Mask>(inside | 1u << t);
        }
    }
    return values;
}

// Écrit un niveau de width × height pixels (dans la disposition de l'image) dans dst
void writeLevel(Store store, const std::vector<uint8_t>& pixels, size_t width, size_t height, uint8_t* dst, size_t dstLen)
{
    const size_t row = static_cast<size_t>(rowBytes(store, width));
    switch (store) {
    case Store::Luminance:
    case Store::LuminanceAlpha: std::memcpy(dst, pixels.data(), dstLen); break; // gris (et alpha) dans le même ordre
    case Store::Bgrx:
    case Store::Bgra: {
        const size_t channels = store == Store::Bgra ? 4 : 3;
        for (size_t i = 0; i < width * height; ++i) {
            const uint8_t* s = pixels.data() + i * channels;
            uint8_t* d = dst + i * 4;
            d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = channels == 4 ? s[3] : 255; // octet inutilisé à 255 : opaque
        }
        break;
    }
    case Store::Bc1:
    case Store::Bc2:
    case Store::Bc3: {
        const size_t blocksX = (width + 3) / 4, blocksY = (height + 3) / 4;
        for (size_t by = 0; by < blocksY; ++by)
            for (size_t bx = 0; bx < blocksX; ++bx) {
                Mask inside = 0;
                const Block block = gather(pixels, width, height, bx, by, inside);
                uint8_t* d = dst + by * row + bx * unit(store);
                if (store == Store::Bc1) {
                    const auto e = encodeBc1(block, inside);
                    std::memcpy(d, e.data(), e.size());
                } else {
                    const auto e = store == Store::Bc2 ? encodeBc2(block, inside) : encodeBc3(block, inside);
                    std::memcpy(d, e.data(), e.size());
                }
            }
        break;
    }
    case Store::Bc4:
    case Store::Bc5: {
        // BC4 : la couche de gris ; BC5 : le rouge puis le vert de pixels RVB
        const size_t channels = store == Store::Bc4 ? 1 : 3, halves = store == Store::Bc4 ? 1 : 2;
        const size_t blocksX = (width + 3) / 4, blocksY = (height + 3) / 4;
        for (size_t by = 0; by < blocksY; ++by)
            for (size_t bx = 0; bx < blocksX; ++bx)
                for (size_t c = 0; c < halves; ++c) {
                    Mask inside = 0;
                    const auto values = gatherChannel(pixels, width, height, channels, c, bx, by, inside);
                    const auto e = valueBlock(values, inside);
                    std::memcpy(dst + by * row + bx * unit(store) + c * 8, e.data(), 8);
                }
        break;
    }
    }
}

// Le niveau suivant : chaque pixel la moyenne des 2 × 2 pixels qu'il couvre, ou des 2 × 3, 3 × 2 ou 3 × 3 de la
// dernière colonne et de la dernière ligne d'un niveau de taille impaire, pour ne perdre aucun pixel.
// En gris + alpha ou RVBA, pondérer les couleurs par l'opacité pour éviter un liseré aux bords.
std::vector<uint8_t> downsample(const std::vector<uint8_t>& src, std::pair<size_t, size_t> size, std::pair<size_t, size_t> next, size_t channels)
{
    const auto [w, h] = size;
    const auto [nw, nh] = next;
    std::vector<uint8_t> dst(nw * nh * channels);
    const bool alpha = channels == 2 || channels == 4;
    const size_t colors = channels - alpha;
    const auto span = [](size_t i, size_t n, size_t s) {
        return std::pair<size_t, size_t>{2 * i, i + 1 == n ? (s > 0 ? s - 1 : 0) : 2 * i + 1};
    };
    for (size_t y = 0; y < nh; ++y) {
        const auto [y0, y1] = span(y, nh, h);
        for (size_t x = 0; x < nw; ++x) {
            const auto [x0, x1] = span(x, nw, w);
            std::array<uint32_t, 3> sums{};
            uint32_t weight = 0, count = 0;
            for (size_t sy = y0; sy <= y1; ++sy) {
                for (size_t sx = x0; sx <= x1; ++sx) {
                    const auto* p = src.data() + (sy * w + sx) * channels;
                    const uint32_t a = alpha ? p[colors] : 1;
                    for (size_t c = 0; c < colors; ++c) sums[c] += p[c] * a;
                    weight += a;
                    ++count;
                }
            }
            auto* p = dst.data() + (y * nw + x) * channels;
            if (weight)
                for (size_t c = 0; c < colors; ++c) p[c] = static_cast<uint8_t>((sums[c] + weight / 2) / weight);
            if (alpha) p[colors] = static_cast<uint8_t>((weight + count / 2) / count);
        }
    }
    return dst;
}

// craft_dds::encode : l'en-tête et chaque niveau
std::vector<uint8_t> encodeTexture(uint32_t width, uint32_t height, Layout layout, const std::vector<uint8_t>& pixels, const DdsOptions& options)
{
    Store store = Store::Bgra;
    switch (options.compression) {
    case DdsCompression::None:
        store = layout == Layout::Gray ? Store::Luminance : layout == Layout::GrayA ? Store::LuminanceAlpha : layout == Layout::Rgb ? Store::Bgrx : Store::Bgra;
        break;
    case DdsCompression::Bc1: store = Store::Bc1; break;
    case DdsCompression::Bc2: store = Store::Bc2; break;
    case DdsCompression::Bc3: store = Store::Bc3; break;
    case DdsCompression::Bc4: store = Store::Bc4; break;
    case DdsCompression::Bc5: store = Store::Bc5; break;
    }
    const size_t channels = static_cast<size_t>(channelsOf(layout));
    if (pixels.size() != size_t(width) * height * channels) encodeError("le nombre d'octets des pixels ne correspond pas à la taille de l'image");
    const uint32_t levels = options.mipmaps ? mipLevels(width, height) : 1;
    std::vector<uint64_t> sizes;
    std::pair<size_t, size_t> size{width, height};
    for (uint32_t i = 0; i < levels; ++i) {
        sizes.push_back(levelBytes(store, size.first, size.second));
        size = half(size);
    }
    std::vector<uint8_t> out = header(width, height, store, levels, sizes.front());
    uint64_t total = out.size();
    for (uint64_t s : sizes) total += s;
    if (total > SIZE_MAX / 2) encodeError("texture trop grande");
    size_t at = out.size();
    out.resize(static_cast<size_t>(total), 0);

    std::vector<uint8_t> level = pixels;
    size = {width, height};
    for (size_t i = 0; i < sizes.size(); ++i) {
        writeLevel(store, level, size.first, size.second, out.data() + at, static_cast<size_t>(sizes[i]));
        at += static_cast<size_t>(sizes[i]);
        if (i + 1 < sizes.size()) {
            const auto next = half(size);
            level = downsample(level, size, next, channels);
            size = next;
        }
    }
    return out;
}

// Image::converted de craft (8 bits vers 8 bits) : le gris d'après la luma Rec. 709 des valeurs encodées, l'alpha
// ajouté opaque ou retiré, le gris recopié dans R, V et B
std::vector<uint8_t> convertLayout(const RasterImage& image, Layout from, Layout to)
{
    const size_t n = size_t(image.width) * size_t(image.height);
    const size_t fc = static_cast<size_t>(channelsOf(from)), tc = static_cast<size_t>(channelsOf(to));
    if (from == to) return image.data;
    const bool fromGray = from == Layout::Gray || from == Layout::GrayA, toGray = to == Layout::Gray || to == Layout::GrayA;
    const bool fromAlpha = from == Layout::GrayA || from == Layout::Rgba, toAlpha = to == Layout::GrayA || to == Layout::Rgba;
    std::vector<uint8_t> out(n * tc);
    for (size_t p = 0; p < n; ++p) {
        const uint8_t* s = image.data.data() + p * fc;
        uint8_t* d = out.data() + p * tc;
        if (fromGray && toGray) {
            d[0] = s[0];
        } else if (fromGray) {
            d[0] = d[1] = d[2] = s[0];
        } else if (!toGray) {
            d[0] = s[0], d[1] = s[1], d[2] = s[2];
        } else {
            // Route en flottants de craft : valeurs normalisées, luma, puis arrondi
            const float r = float(s[0]) / 255.0f, g = float(s[1]) / 255.0f, b = float(s[2]) / 255.0f;
            const float l = r * 0.2126f + g * 0.7152f + b * 0.0722f;
            const float v = std::isnan(l) ? 0.0f : std::clamp(l, 0.0f, 1.0f);
            d[0] = static_cast<uint8_t>(std::round(v * 255.0f));
        }
        if (toAlpha) d[tc - 1] = fromAlpha ? s[fc - 1] : 255;
    }
    return out;
}

} // namespace

bool decodeDds(const std::vector<uint8_t>& file, RasterImage& out, std::string& error,
               const std::function<bool(const DdsSurface&)>& surface)
{
    try {
        return decodeTexture(file, out, error, surface);
    } catch (const DdsFailure& f) {
        error = f.message;
    } catch (const std::bad_alloc&) {
        error = "Mémoire insuffisante pour ouvrir la texture DDS.";
    }
    return false;
}

std::vector<uint8_t> encodeDds(const RasterImage& image, const DdsOptions& options, std::string& error)
{
    try {
        if (image.sample != RasterImage::Sample::U8) encodeError("seules les images en 8 bits par couche s'écrivent en DDS");
        Layout from;
        switch (image.layout) {
        case RasterImage::Layout::Gray: from = Layout::Gray; break;
        case RasterImage::Layout::GrayA: from = Layout::GrayA; break;
        case RasterImage::Layout::Rgb: from = Layout::Rgb; break;
        case RasterImage::Layout::Rgba: from = Layout::Rgba; break;
        default: encodeError("seules les images en niveaux de gris ou RVB, avec ou sans alpha, s'écrivent en DDS");
        }
        if (!rasterSizeOk(image.width, image.height, image.channels(), error)) return {};
        if (image.data.size() != image.samples()) encodeError("le nombre d'octets des pixels ne correspond pas à la taille de l'image");
        // fidelity::plan : une compression par blocs garde ce qu'elle stocke (gris pour BC4, RVB pour BC5 dont le bleu
        // est laissé de côté, RVBA pour BC1 à BC3) ; sans compression, la disposition de l'image
        Layout to = from;
        switch (options.compression) {
        case DdsCompression::None: break;
        case DdsCompression::Bc4: to = Layout::Gray; break;
        case DdsCompression::Bc5: to = Layout::Rgb; break;
        default: to = Layout::Rgba; break;
        }
        const std::vector<uint8_t> pixels = convertLayout(image, from, to);
        return encodeTexture(static_cast<uint32_t>(image.width), static_cast<uint32_t>(image.height), to, pixels, options);
    } catch (const DdsFailure& f) {
        error = f.message;
    } catch (const std::bad_alloc&) {
        error = "Mémoire insuffisante pour écrire la texture DDS.";
    }
    return {};
}

} // namespace img

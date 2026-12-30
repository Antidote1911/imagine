#include "psdplanes.h"
#include "../parallel.h"

#include <algorithm>
#include <zlib.h>

namespace img::psd {
namespace {

// 0x80 à 0xff de Mac Roman.
constexpr uint16_t kMacRoman[128] = {
    0xC4, 0xC5, 0xC7, 0xC9, 0xD1, 0xD6, 0xDC, 0xE1, 0xE0, 0xE2, 0xE4, 0xE3, 0xE5, 0xE7, 0xE9, 0xE8, 0xEA, 0xEB, 0xED, 0xEC, 0xEE, 0xEF,
    0xF1, 0xF3, 0xF2, 0xF4, 0xF6, 0xF5, 0xFA, 0xF9, 0xFB, 0xFC, 0x2020, 0xB0, 0xA2, 0xA3, 0xA7, 0x2022, 0xB6, 0xDF, 0xAE, 0xA9, 0x2122, 0xB4,
    0xA8, 0x2260, 0xC6, 0xD8, 0x221E, 0xB1, 0x2264, 0x2265, 0xA5, 0xB5, 0x2202, 0x2211, 0x220F, 0x3C0, 0x222B, 0xAA, 0xBA, 0x3A9, 0xE6, 0xF8,
    0xBF, 0xA1, 0xAC, 0x221A, 0x192, 0x2248, 0x2206, 0xAB, 0xBB, 0x2026, 0xA0, 0xC0, 0xC3, 0xD5, 0x152, 0x153, 0x2013, 0x2014, 0x201C, 0x201D,
    0x2018, 0x2019, 0xF7, 0x25CA, 0xFF, 0x178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02, 0x2021, 0xB7, 0x201A, 0x201E, 0x2030, 0xC2,
    0xCA, 0xC1, 0xCB, 0xC8, 0xCD, 0xCE, 0xCF, 0xCC, 0xD3, 0xD4, 0xF8FF, 0xD2, 0xDA, 0xDB, 0xD9, 0x131, 0x2C6, 0x2DC, 0xAF, 0x2D8, 0x2D9, 0x2DA,
    0xB8, 0x2DD, 0x2DB, 0x2C7};

void putUtf8(std::string& out, uint32_t c)
{
    if (c < 0x80) out += static_cast<char>(c);
    else if (c < 0x800) {
        out += static_cast<char>(0xC0 | c >> 6);
        out += static_cast<char>(0x80 | (c & 63));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | c >> 12);
        out += static_cast<char>(0x80 | (c >> 6 & 63));
        out += static_cast<char>(0x80 | (c & 63));
    } else {
        out += static_cast<char>(0xF0 | c >> 18);
        out += static_cast<char>(0x80 | (c >> 12 & 63));
        out += static_cast<char>(0x80 | (c >> 6 & 63));
        out += static_cast<char>(0x80 | (c & 63));
    }
}

// Un point de code, en avançant dans « i » ; U+FFFD pour une suite invalide.
uint32_t nextCodePoint(std::string_view s, size_t& i)
{
    const auto b = static_cast<uint8_t>(s[i++]);
    if (b < 0x80) return b;
    const int more = b >= 0xF0 && b < 0xF8 ? 3 : b >= 0xE0 && b < 0xF0 ? 2 : b >= 0xC0 && b < 0xE0 ? 1 : 0;
    if (!more) return 0xFFFD;
    uint32_t c = b & (0x3F >> more);
    for (int k = 0; k < more; ++k) {
        if (i >= s.size() || (static_cast<uint8_t>(s[i]) & 0xC0) != 0x80) return 0xFFFD;
        c = c << 6 | (static_cast<uint8_t>(s[i++]) & 0x3F);
    }
    return c;
}

Rect readRect(Reader& r)
{
    const int64_t top = r.i32(), left = r.i32(), bottom = r.i32(), right = r.i32();
    const int64_t w = right - left, h = bottom - top;
    if (w <= 0 || h <= 0) return {};
    if (w > kMaxSide || h > kMaxSide) return {}; // comme PhotoCraft : un calque vide, pas un fichier refusé
    return {static_cast<int>(left), static_cast<int>(top), static_cast<int>(w), static_cast<int>(h)};
}

void writeRect(Writer& w, Rect r)
{
    if (r.empty()) r = {};
    w.i32(r.y);
    w.i32(r.x);
    w.i32(r.bottom());
    w.i32(r.right());
}

size_t parameterBytes(uint8_t f)
{
    return (f & 1 ? 1u : 0u) + (f & 2 ? 8u : 0u) + (f & 4 ? 1u : 0u) + (f & 8 ? 8u : 0u);
}

} // namespace

// Photoshop met le vrai masque avant les réglages, la spécification dit l'inverse : seule la longueur tranche.
bool realBeforeParameters(View d)
{
    const auto fits = [&](size_t at) {
        if (at >= d.size()) return false;
        const size_t end = at + 1 + parameterBytes(d[at]);
        return d.size() >= end && d.size() <= end + 3;
    };
    if (fits(18) || !fits(36)) return false;
    const auto background = [&](size_t at) { return at + 1 < d.size() && (d[at + 1] == 0 || d[at + 1] == 255); };
    if (background(18) && (d[36] & 0xF0) == 0) return true;
    const size_t realAt = 19 + parameterBytes(d[18]);
    return !((d[18] & 0xF0) == 0 && d.size() >= realAt + 18 && d.size() <= realAt + 21 && background(realAt));
}

namespace {

MaskRecord parseMask(View d)
{
    Reader r(d);
    MaskRecord m;
    m.rect = readRect(r);
    m.background = r.u8();
    m.flags = r.u8();
    const auto real = [&] {
        if (r.remaining() < 18) return;
        MaskRecord::Real x;
        x.flags = r.u8();
        x.background = r.u8();
        x.rect = readRect(r);
        m.real = x;
    };
    const bool parameters = m.flags & maskflag::Parameters;
    const bool first = parameters && realBeforeParameters(d);
    if (first) real();
    if (parameters) {
        const uint8_t f = r.u8();
        if (f & 1) m.userDensity = r.u8();
        if (f & 2) m.userFeather = r.f64();
        if (f & 4) m.vectorDensity = r.u8();
        if (f & 8) m.vectorFeather = r.f64();
    }
    if (!first) real();
    return m;
}

void writeMask(Writer& w, const MaskRecord& m)
{
    const size_t start = w.begin();
    const uint8_t p = static_cast<uint8_t>((m.userDensity ? 1 : 0) | (m.userFeather ? 2 : 0) | (m.vectorDensity ? 4 : 0) | (m.vectorFeather ? 8 : 0));
    writeRect(w, m.rect);
    w.u8(m.background);
    w.u8(static_cast<uint8_t>((m.flags & ~maskflag::Parameters) | (p ? maskflag::Parameters : 0)));
    if (m.real) {
        w.u8(m.real->flags);
        w.u8(m.real->background);
        writeRect(w, m.real->rect);
    }
    if (p) {
        w.u8(p);
        if (m.userDensity) w.u8(*m.userDensity);
        if (m.userFeather) w.f64(*m.userFeather);
        if (m.vectorDensity) w.u8(*m.vectorDensity);
        if (m.vectorFeather) w.f64(*m.vectorFeather);
    } else if (!m.real) w.u16(0);
    w.end(start);
}

bool signature(View d, size_t at)
{
    if (at + 4 > d.size()) return false;
    const std::string_view s(reinterpret_cast<const char*>(d.data() + at), 4);
    return s == "8BIM" || s == "8B64" || s == "MIB8" || s == "46B8";
}

bool layersKey(std::string_view k)
{
    return k == "Layr" || k == "Lr16" || k == "Lr32";
}

using LayerPart = std::pair<std::string, Extent>;

// Retire de « shmd » les éléments restés en ordre Intel (tifflayers.cpp) ; PhotoCraft les écarte un par un
void dropForeignMeta(Bytes& d, std::vector<std::string>& aside)
{
    Writer kept;
    uint32_t count = 0;
    std::vector<std::string> dropped;
    try {
        Reader r(d);
        for (uint32_t n = r.u32(); n > 0; --n) {
            const size_t at = r.pos();
            const std::string sig = r.tag(), key = r.tag();
            r.skip(4);
            r.skip(r.u32());
            if (sig == "MIB8") dropped.push_back("shmd " + key);
            else kept.bytes(View(d).subspan(at, r.pos() - at)), ++count;
        }
        if (dropped.empty()) return;
        // Le bourrage valait pour l'ancienne longueur ; laissé, il s'ajouterait à celui de l'écriture
        if (const View rest = r.rest(); rest.size() > 3 || std::ranges::any_of(rest, [](uint8_t b) { return b != 0; })) kept.bytes(rest);
    } catch (const PsdError&) {
        return; // illisible : gardé tel quel
    }
    Writer out;
    out.u32(count);
    out.bytes(kept.out);
    d = std::move(out.out);
    aside.insert(aside.end(), dropped.begin(), dropped.end());
}

// Blocs étiquetés jusqu'à la fin ; ce qui ne se lit plus est abandonné. Ceux des calques, souvent
// énormes, sont rendus à part sans être copiés.
std::vector<Block> parseBlocks(Cursor& r, bool big, std::vector<std::string>& aside, std::vector<LayerPart>* layers = nullptr, ReadMode mode = ReadMode::Document)
{
    std::vector<Block> out;
    while (r.remaining() >= 12 && signature(r.peek(4), 0)) {
        Block b;
        b.sig = r.tag();
        b.key = r.tag();
        const bool wide = big && longLength(b.key);
        if (wide && r.remaining() < 8) break;
        const uint64_t n = r.length(wide);
        if (n > r.remaining()) break;
        const bool other = b.sig == "MIB8" || b.sig == "46B8"; // autre ordre d'octets : contenu illisible
        const bool pixels = layers && layersKey(b.key), kept = !other && !pixels && mode == ReadMode::Document;
        const Extent d = r.part(n);
        if (kept) {
            Bytes data = d.copy();
            if (b.key == "shmd") dropForeignMeta(data, aside);
            b.data = share(std::move(data));
        }
        // Le bourrage varie selon les programmes : on cherche la signature suivante.
        const View after = r.peek(8);
        size_t skip = 0;
        while (skip < 4 && skip < after.size() && !signature(after, skip)) ++skip;
        r.skip(std::min<uint64_t>(skip < 4 ? skip : n & 1, r.remaining()));
        if (other) {
            aside.push_back(b.key);
            continue;
        }
        if (pixels) {
            if (mode == ReadMode::MergedOnly && std::ranges::any_of(*layers, [&](const LayerPart& v) { return v.first == b.key; })) continue;
            layers->emplace_back(b.key, d);
            continue;
        }
        // Seule la présence du marqueur de transparence compte pour l'image fusionnée.
        if (kept || (out.empty() && (b.key == "Mtrn" || b.key == "MTrn" || b.key == "Mt16" || b.key == "Mt32"))) out.push_back(std::move(b));
    }
    return out;
}

std::string blockSignature(const Block& b, bool big)
{
    if (!big) return b.sig == "8B64" ? "8BIM" : b.sig;
    return b.sig == "8BIM" && longLength(b.key) ? "8B64" : b.sig;
}

// Octets de remplissage d'un bloc de calque. Photoshop l'aligne à 4 et compte le remplissage dans la longueur ; il
// refuse le fichier sinon (PhotoCraft, #8070). La spécification n'impose qu'une longueur paire.
size_t layerPadding(size_t size) { return (4 - size % 4) % 4; }

// Les éléments déclarés par « shmd » remplissent le bloc : le remplissage appartient au dernier (PhotoCraft, align_layer_block)
Bytes paddedMeta(const Bytes& d)
{
    Bytes out = d;
    try {
        Reader r(d);
        size_t last = 0;
        for (uint32_t n = r.u32(); n > 0; --n) {
            r.skip(12);
            last = r.pos();
            r.skip(r.u32());
        }
        const size_t extra = layerPadding(d.size());
        if (last && r.atEnd() && extra) {
            Reader old(View(d).subspan(last));
            Writer length;
            length.length(uint64_t{old.u32()} + extra, false);
            std::copy(length.out.begin(), length.out.end(), out.begin() + static_cast<std::ptrdiff_t>(last));
            out.resize(d.size() + extra);
        }
    } catch (const PsdError&) {
        return d; // illisible : gardé tel quel
    }
    return out;
}

void writeBlock(Writer& w, const Block& b, bool big, bool counted)
{
    static const Bytes none;
    Bytes meta;
    if (counted && b.key == "shmd" && b.data) meta = paddedMeta(*b.data);
    const Bytes& d = !meta.empty() ? meta : b.data ? *b.data : none;
    w.tag(blockSignature(b, big));
    w.tag(b.key);
    // La longueur d'un bloc de calque compte son bourrage ; celle d'un bloc global, non.
    const size_t extra = layerPadding(d.size());
    w.length(d.size() + (counted ? extra : 0), big && longLength(b.key));
    w.bytes(d);
    w.out.resize(w.out.size() + extra);
}

void parseLayers(const Extent& d, bool big, File& f)
{
    Cursor r(d);
    const int signedCount = r.i16();
    const auto n = static_cast<size_t>(std::abs(signedCount));
    if (n > r.remaining() / 34) throw PsdError(translate("core", "nombre d'éléments impossible"));
    std::vector<LayerRecord> layers(n);
    std::vector<std::vector<uint64_t>> lengths(n);
    for (size_t i = 0; i < n; ++i) {
        LayerRecord& l = layers[i];
        Reader place(r.bytes(16));
        l.rect = readRect(place);
        const int channels = r.u16();
        if (channels > 64) throw PsdError(translate("core", "trop de couches dans un calque"));
        for (int c = 0; c < channels; ++c) {
            Channel ch;
            ch.id = r.i16();
            lengths[i].push_back(r.length(big));
            l.channels.push_back(std::move(ch));
        }
        if (const std::string sig = r.tag(); sig != "8BIM" && sig != "8B64") throw PsdError(translate("core", "signature de calque absente"));
        l.blend = r.tag();
        l.opacity = r.u8();
        l.clipping = r.u8();
        l.flags = r.u8();
        r.skip(1);
        Reader extra(r.bytes(r.u32()));
        const View mask = extra.bytes(extra.u32());
        if (mask.size() >= 18) l.mask = parseMask(mask);
        const View ranges = extra.bytes(extra.u32());
        l.ranges.assign(ranges.begin(), ranges.end());
        const size_t nameStart = extra.pos();
        const View name = extra.bytes(extra.u8());
        l.name.assign(name.begin(), name.end());
        extra.skip(std::min((4 - (extra.pos() - nameStart) % 4) % 4, extra.remaining()));
        Cursor blocks(Extent(extra.rest()));
        l.blocks = parseBlocks(blocks, big, l.aside);
    }
    for (size_t i = 0; i < n; ++i)
        for (size_t c = 0; c < layers[i].channels.size(); ++c) {
            Channel& ch = layers[i].channels[c];
            const Extent v = r.part(lengths[i][c]);
            if (v.size() < 2) continue;
            Bytes hold;
            ch.compression = Reader(v.bytes(0, 2, hold)).u16();
            const Extent data = v.part(2, v.size() - 2);
            if (data.inMemory()) ch.data = data.bytes(0, data.size(), hold);
            else ch.stored = data;
        }
    f.layers = std::move(layers);
    f.hasLayers = n > 0;
    f.mergedAlpha = signedCount < 0;
}

void putExtent(Output& out, const Extent& e, uint64_t from = 0)
{
    constexpr uint64_t kPart = 1 << 22;
    Bytes hold;
    for (uint64_t at = from; at < e.size(); at += kPart) out.put(e.bytes(at, std::min(kPart, e.size() - at), hold));
}

// La liste des calques, puis leurs pixels, compressés au fur et à mesure : les longueurs se remplissent après.
void writeLayers(Output& out, const File& f, const IntelOrder* intel = nullptr)
{
    const bool big = f.header.big;
    const uint64_t start = out.pos();
    std::vector<uint64_t> lengths; // place de la longueur de chaque couche
    Writer w;
    w.i16(f.mergedAlpha ? -static_cast<int>(f.layers.size()) : static_cast<int>(f.layers.size()));
    for (const LayerRecord& l : f.layers) {
        writeRect(w, l.rect);
        w.u16(static_cast<uint16_t>(l.channels.size()));
        for (const Channel& c : l.channels) {
            w.i16(c.id);
            lengths.push_back(start + w.out.size());
            w.length(0, big);
        }
        w.tag("8BIM");
        w.tag(l.blend);
        w.u8(l.opacity);
        w.u8(l.clipping);
        w.u8(l.flags);
        w.u8(0);
        const size_t extra = w.begin();
        if (l.mask) writeMask(w, *l.mask);
        else w.u32(0);
        w.u32(static_cast<uint32_t>(l.ranges.size()));
        w.bytes(l.ranges);
        const size_t name = w.out.size();
        const size_t len = std::min<size_t>(l.name.size(), 255);
        w.u8(static_cast<uint8_t>(len));
        w.bytes(View(l.name).first(len));
        w.pad(4, name);
        for (const Block& b : l.blocks) writeBlock(w, b, big, true);
        w.end(extra);
    }
    const std::vector<int> rows = intel ? intel->list(w.out) : std::vector<int>();
    out.put(w.out);
    double all = 0, done = 0;
    const auto area = [](const LayerRecord& l) { return 1.0 + static_cast<double>(l.rect.w) * l.rect.h; };
    for (const LayerRecord& l : f.layers) all += area(l) * static_cast<double>(l.channels.size());
    size_t k = 0;
    for (const LayerRecord& l : f.layers)
        for (const Channel& c : l.channels) {
            const uint64_t at = out.pos();
            if (c.plane) writePlane(out, static_cast<Compression>(c.compression), *c.plane, big, intel);
            else {
                Writer head;
                head.u16(c.compression);
                const Extent packed = c.packed();
                uint64_t table = 0; // les longueurs des rangées RLE suivent l'ordre du fichier
                if (intel) {
                    std::ranges::reverse(head.out);
                    const uint64_t width = big ? 4 : 2;
                    if (c.compression == static_cast<uint16_t>(Compression::Rle)) table = static_cast<uint64_t>(rows[k]) * width;
                    Bytes hold;
                    const View counts = packed.bytes(0, table, hold);
                    head.out.insert(head.out.end(), counts.begin(), counts.end());
                    reverseEach(std::span(head.out).subspan(2), width);
                }
                out.put(head.out);
                putExtent(out, packed, table);
            }
            Writer length;
            length.length(out.pos() - at, big);
            if (intel) std::ranges::reverse(length.out);
            out.patch(lengths[k++], length.out);
            progress((done += area(l)) / all);
        }
    // la spécification veut une longueur paire ; Photoshop l'aligne à 4, y compris dans Lr16 et Lr32
    out.put(Bytes(static_cast<size_t>((4 - (out.pos() - start) % 4) % 4)));
}

// Le bloc global qui porte les calques : la même chose que writeBlock, sans les garder en mémoire
void writeLayerBlock(Output& out, std::string_view key, const File& f, const IntelOrder* intel = nullptr)
{
    const bool big = f.header.big, wide = big && longLength(key);
    Writer w;
    w.tag(blockSignature({"8BIM", std::string(key), nullptr}, big));
    w.tag(key);
    if (intel) reverseEach(w.out, 4);
    out.put(w.out);
    const uint64_t start = out.begin(wide);
    writeLayers(out, f, intel);
    out.end(start, wide, intel);
}

} // namespace

std::string fromUtf16(const std::vector<uint16_t>& units)
{
    size_t n = units.size();
    while (n && units[n - 1] == 0) --n;
    std::string out;
    for (size_t i = 0; i < n; ++i) {
        uint32_t c = units[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && units[i + 1] >= 0xDC00 && units[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (units[++i] - 0xDC00u);
        else if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
        putUtf8(out, c);
    }
    return out;
}

std::vector<uint16_t> toUtf16(std::string_view s)
{
    std::vector<uint16_t> out;
    for (size_t i = 0; i < s.size();) {
        uint32_t c = nextCodePoint(s, i);
        if (c >= 0x110000) c = 0xFFFD;
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(static_cast<uint16_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<uint16_t>(0xDC00 + (c & 0x3FF)));
        } else out.push_back(static_cast<uint16_t>(c));
    }
    return out;
}

std::string fromMacRoman(View bytes)
{
    std::string out;
    for (const uint8_t b : bytes) putUtf8(out, b < 0x80 ? b : kMacRoman[b - 0x80]);
    return out;
}

Bytes toMacRoman(std::string_view s)
{
    Bytes out;
    for (size_t i = 0; i < s.size() && out.size() < 255;) {
        const uint32_t c = nextCodePoint(s, i);
        if (c < 0x80) {
            out.push_back(static_cast<uint8_t>(c));
            continue;
        }
        const auto* at = std::find(std::begin(kMacRoman), std::end(kMacRoman), c);
        out.push_back(at == std::end(kMacRoman) ? '?' : static_cast<uint8_t>(0x80 + (at - kMacRoman)));
    }
    return out;
}

std::string readUnicode(Reader& r)
{
    std::vector<uint16_t> units(r.count(r.u32(), 2));
    for (uint16_t& u : units) u = r.u16();
    return fromUtf16(units);
}

void writeUnicode(Writer& w, std::string_view utf8, bool nul)
{
    std::vector<uint16_t> units = toUtf16(utf8);
    if (nul) units.push_back(0);
    w.u32(static_cast<uint32_t>(units.size()));
    for (const uint16_t u : units) w.u16(u);
}

int Header::colorChannels() const
{
    switch (mode) {
    case Mode::Rgb:
    case Mode::Lab: return 3;
    case Mode::Cmyk: return 4;
    case Mode::Multichannel: return 0;
    default: return 1;
    }
}

SharedBytes share(Bytes b)
{
    return std::make_shared<const Bytes>(std::move(b));
}

const Block* findBlock(const std::vector<Block>& blocks, std::string_view key)
{
    for (const Block& b : blocks)
        if (b.key == key && b.data) return &b;
    return nullptr;
}

const Channel* LayerRecord::channel(int id) const
{
    for (const Channel& c : channels)
        if (c.id == id) return &c;
    return nullptr;
}

std::string LayerRecord::unicodeName() const
{
    if (const Block* b = block("luni")) {
        try {
            Reader r(*b->data);
            return readUnicode(r);
        } catch (const PsdError&) {
        }
    }
    return fromMacRoman(name);
}

int groupDepth(const std::vector<LayerRecord>& layers)
{
    int open = 0, deepest = 0;
    for (const LayerRecord& r : layers) {
        const int s = r.section();
        if (s == 3) deepest = std::max(deepest, ++open);
        else if ((s == 1 || s == 2) && open > 0) --open;
    }
    return deepest;
}

int LayerRecord::section() const
{
    const Block* b = block("lsct");
    if (!b) b = block("lsdk");
    if (!b || b->data->size() < 4) return 0;
    const uint32_t v = Reader(*b->data).u32();
    return v <= 3 ? static_cast<int>(v) : 0;
}

const Resource* File::resource(uint16_t id) const
{
    for (const Resource& r : resources)
        if (r.id == id) return &r;
    return nullptr;
}

bool longLength(std::string_view key)
{
    static constexpr std::string_view kLong[] = {"LMsk", "Lr16", "Lr32", "Layr", "Mt16", "Mt32", "Mtrn", "Alph", "FMsk", "lnk2", "FEid", "FXid",
                                                 "PxSD", "lnk3", "lnkE", "pths", "extd", "extn", "FELS", "cinf", "artd"};
    return std::find(std::begin(kLong), std::end(kLong), key) != std::end(kLong);
}

bool isPsd(View d)
{
    return d.size() >= 6 && d[0] == '8' && d[1] == 'B' && d[2] == 'P' && d[3] == 'S' && d[4] == 0 && (d[5] == 1 || d[5] == 2);
}

Header parseHeader(Reader& r)
{
    if (!isPsd(r.rest())) throw PsdError(translate("core", "ce n'est pas un fichier PSD"));
    r.skip(4);
    Header h;
    h.big = r.u16() == 2;
    r.skip(6);
    h.channels = r.u16();
    const uint32_t height = r.u32(), width = r.u32();
    h.depth = r.u16();
    const uint16_t mode = r.u16();
    if (!width || !height || width > kMaxSide || height > kMaxSide) throw PsdError(translate("core", "dimensions refusées"));
    if (h.channels < 1 || h.channels > kMaxChannels + 1) throw PsdError(translate("core", "nombre de couches refusé"));
    if (h.depth != 1 && h.depth != 8 && h.depth != 16 && h.depth != 32) throw PsdError(translate("core", "profondeur refusée"));
    if (mode > 9 || mode == 5 || mode == 6) throw PsdError(translate("core", "mode de couleur inconnu"));
    h.width = static_cast<int>(width);
    h.height = static_cast<int>(height);
    h.mode = static_cast<Mode>(mode);
    return h;
}

namespace {
File parse(const Extent& data, ReadMode mode)
{
    Cursor r(data);
    File f;
    Reader head(r.bytes(std::min<uint64_t>(26, r.remaining())));
    f.header = parseHeader(head);
    const Header& h = f.header;
    const bool preview = mode == ReadMode::MergedOnly;

    const View table = r.bytes(r.u32());
    if (!preview || h.mode == Mode::Indexed || h.mode == Mode::Duotone) f.colorModeData.assign(table.begin(), table.end());

    Reader res(r.bytes(r.u32()));
    while (res.remaining() >= 12) {
        const std::string sig = res.tag();
        if (sig != "8BIM" && sig != "MeSa" && sig != "AgHg" && sig != "PHUT" && sig != "DCSR") break;
        Resource x;
        x.id = res.u16();
        const size_t n = res.u8();
        if (n + 1 > res.remaining()) break;
        const View name = res.bytes(n);
        if (!preview) x.name.assign(name.begin(), name.end());
        if (n % 2 == 0) res.skip(1);
        if (res.remaining() < 4) break;
        const uint32_t len = res.u32();
        if (len > res.remaining()) break;
        const View d = res.bytes(len);
        if (len % 2) res.skip(std::min<size_t>(1, res.remaining()));
        if (preview) {
            // Profil, noms des couches, palette, encres et indicateur de compatibilité.
            switch (x.id) {
            case 1006: case 1007: case 1022: case 1039: case 1045: case 1046: case 1047:
            case 1053: case 1057: case 1066: case 1067: case 1077: break;
            default: continue;
            }
            if (f.resource(x.id) || (x.id != 1039 && len > 65536)) continue;
        }
        x.data = std::make_shared<const Bytes>(d.begin(), d.end());
        f.resources.push_back(std::move(x));
    }

    Cursor section(r.part(r.length(h.big)));
    if (section.remaining() >= (h.big ? 8u : 4u)) {
        const Extent info = section.part(section.length(h.big));
        if (section.remaining() >= 4) {
            const uint32_t n = section.u32();
            const Extent mask = section.part(std::min<uint64_t>(n, section.remaining()));
            if (!preview) f.globalMask = mask.copy();
        }
        std::vector<LayerPart> blocks;
        f.blocks = parseBlocks(section, h.big, f.aside, &blocks, mode);
        // Un TIFF à calques range l'incrustation des masques dans un bloc
        if (const auto at = std::ranges::find(f.blocks, "LMsk", &Block::key); at != f.blocks.end()) {
            if (f.globalMask.empty() && at->data) f.globalMask = *at->data;
            f.blocks.erase(at);
        }
        // En 16 et 32 bits, Photoshop met les calques dans un bloc global et laisse la section vide.
        const std::string_view own = h.depth == 16 ? "Lr16" : h.depth == 32 ? "Lr32" : "Layr";
        Extent layers = info;
        for (const LayerPart& b : blocks)
            if (b.first == own && (h.depth > 8 || !info.size())) {
                layers = b.second;
                break;
            }
        if (!layers.size() && !blocks.empty()) layers = blocks.front().second;
        if (preview && layers.size() >= 2) {
            // Le signe du nombre de calques indique l'alpha, même pour les blocs Lr16 et Lr32.
            const int count = Cursor(layers).i16();
            f.hasLayers = count != 0;
            f.mergedAlpha = count < 0;
        } else if (layers.size() >= 2) {
            try {
                parseLayers(layers, h.big, f);
            } catch (const PsdError& e) {
                f.layers.clear();
                f.hasLayers = false;
                f.layerError = e.what();
            }
        }
    }
    if (r.remaining() >= 2) {
        f.mergedCompression = r.u16();
        const Extent merged = r.part(r.remaining());
        Bytes hold;
        if (merged.inMemory()) f.merged = merged.bytes(0, merged.size(), hold);
        else f.mergedStored = merged;
    }
    return f;
}
} // namespace

File parseFile(View data, ReadMode mode) { return parse(Extent(data), mode); }
File parseFile(const PsdSource& source, ReadMode mode) { return parse(Extent(source, 0, source.size), mode); }

File::File() = default;
File::~File() = default;
File::File(File&&) noexcept = default;
File& File::operator=(File&&) noexcept = default;

void writeResources(Writer& w, const File& f)
{
    for (const Resource& x : f.resources) {
        w.tag("8BIM");
        w.u16(x.id);
        const size_t n = std::min<size_t>(x.name.size(), 255);
        w.u8(static_cast<uint8_t>(n));
        w.bytes(View(x.name).first(n));
        if (n % 2 == 0) w.u8(0);
        w.length(x.data->size(), false);
        w.bytes(*x.data);
        if (x.data->size() % 2) w.u8(0);
    }
}

// ImageSourceData du TIFF, dans l’ordre des octets du PSD.
Bytes imageSourceData(const File& f)
{
    if (!f.hasLayers) return {};
    Bytes bytes;
    const PsdSink sink = memorySink(bytes);
    Output out(sink, UINT64_MAX);
    imageSourceData(out, f);
    return bytes;
}

void imageSourceData(Output& out, const File& f, const IntelOrder* intel)
{
    Writer w;
    const auto& h = f.header;
    w.tag(h.big ? "Adobe Photoshop Document Data V0002" : "Adobe Photoshop Document Data Block");
    w.u8(0);
    const char* key = h.depth == 32 ? "Lr32" : h.depth == 16 ? "Lr16" : "Layr";
    out.put(w.out);
    writeLayerBlock(out, key, f, intel);
    w.out.clear();
    // Sans l'incrustation des masques, Photoshop ne lit que l'image fusionnée ; à défaut, la sienne (PhotoCraft #9095)
    static const Bytes usual{0, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0, 0, 50, 128, 0};
    writeBlock(w, {"8BIM", "LMsk", share(f.globalMask.empty() ? usual : f.globalMask)}, h.big, false);
    for (const auto& b : f.blocks) writeBlock(w, b, h.big, false);
    if (intel) intel->blocks(w.out);
    out.put(w.out);
}

Bytes writeFile(const File& f)
{
    Bytes bytes;
    const PsdSink sink = memorySink(bytes);
    Output out(sink, UINT64_MAX);
    writeFile(out, f);
    return bytes;
}

void writeFile(Output& out, const File& f)
{
    const Header& h = f.header;
    Writer w;
    const auto flush = [&] {
        out.put(w.out);
        w.out.clear();
    };
    w.tag("8BPS");
    w.u16(h.big ? 2 : 1);
    for (int i = 0; i < 6; ++i) w.u8(0);
    w.u16(static_cast<uint16_t>(h.channels));
    w.u32(static_cast<uint32_t>(h.height));
    w.u32(static_cast<uint32_t>(h.width));
    w.u16(static_cast<uint16_t>(h.depth));
    w.u16(static_cast<uint16_t>(h.mode));
    w.length(f.colorModeData.size(), false);
    w.bytes(f.colorModeData);

    const size_t res = w.begin();
    writeResources(w, f);
    w.end(res);
    flush();

    const double split = f.hasLayers ? 0.7 : 0; // les calques, puis l'image fusionnée
    std::optional<ProgressPart> part(std::in_place, 0, split);
    const uint64_t section = out.begin(h.big);
    if (f.hasLayers || !f.blocks.empty() || !f.globalMask.empty()) {
        const uint64_t info = out.begin(h.big);
        // En 16 et 32 bits, les calques vont dans un bloc global et la section reste vide.
        const bool apart = f.hasLayers && h.depth > 8;
        if (f.hasLayers && !apart) writeLayers(out, f);
        out.end(info, h.big);
        w.u32(static_cast<uint32_t>(f.globalMask.size()));
        w.bytes(f.globalMask);
        // Le repère de transparence de l'image fusionnée reste devant les calques.
        size_t at = 0;
        for (size_t i = 0; i < f.blocks.size(); ++i)
            if (const std::string& k = f.blocks[i].key; k == "Mtrn" || k == "MTrn" || k == "Mt16" || k == "Mt32") at = i + 1;
        for (size_t i = 0; i <= f.blocks.size(); ++i) {
            if (i == at && apart) {
                flush();
                writeLayerBlock(out, h.depth == 16 ? "Lr16" : "Lr32", f);
            }
            if (i < f.blocks.size()) writeBlock(w, f.blocks[i], h.big, false);
        }
        flush();
    }
    out.end(section, h.big);
    part.reset();
    part.emplace(split, 1);
    w.u16(f.mergedCompression);
    flush();
    if (f.mergedPlanes.empty()) putExtent(out, f.mergedPacked());
    else writeMerged(out, static_cast<Compression>(f.mergedCompression), f.mergedPlanes, h.big);
}

Bytes deflateBytes(View raw)
{
    z_stream z{};
    if (deflateInit(&z, Z_DEFAULT_COMPRESSION) != Z_OK) throw PsdError(translate("core", "compression impossible"));
    Bytes out;
    Bytes chunk(1 << 18);
    size_t at = 0;
    int status = Z_OK;
    do {
        if (!z.avail_in && at < raw.size()) {
            const size_t n = std::min<size_t>(raw.size() - at, 1u << 30);
            z.next_in = const_cast<Bytef*>(raw.data() + at);
            z.avail_in = static_cast<uInt>(n);
            at += n;
        }
        z.next_out = chunk.data();
        z.avail_out = static_cast<uInt>(chunk.size());
        status = deflate(&z, at < raw.size() ? Z_NO_FLUSH : Z_FINISH);
        out.insert(out.end(), chunk.begin(), chunk.end() - static_cast<std::ptrdiff_t>(z.avail_out));
    } while (status == Z_OK || status == Z_BUF_ERROR);
    deflateEnd(&z);
    if (status != Z_STREAM_END) throw PsdError(translate("core", "compression impossible"));
    return out;
}

Bytes inflateBytes(View data, size_t expected)
{
    // Deflate ne gagne jamais plus de 1032 pour 1 : rien à réserver pour une taille impossible.
    if (expected / 1032 > data.size()) throw PsdError(translate("core", "données compressées trop courtes"));
    Bytes out(expected);
    z_stream z{};
    if (inflateInit(&z) != Z_OK) throw PsdError(translate("core", "décompression impossible"));
    size_t in = 0, done = 0;
    int status = Z_OK;
    while (status == Z_OK && done < expected) {
        if (!z.avail_in && in < data.size()) {
            const size_t n = std::min<size_t>(data.size() - in, 1u << 30);
            z.next_in = const_cast<Bytef*>(data.data() + in);
            z.avail_in = static_cast<uInt>(n);
            in += n;
        }
        const size_t room = std::min<size_t>(expected - done, 1u << 30);
        z.next_out = out.data() + done;
        z.avail_out = static_cast<uInt>(room);
        status = inflate(&z, Z_NO_FLUSH);
        done += room - z.avail_out;
    }
    inflateEnd(&z);
    if (done < expected) throw PsdError(translate("core", "données compressées invalides"));
    return out;
}

} // namespace img::psd

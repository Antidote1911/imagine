#include "fileformat.h"

#include <zlib.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace img {

namespace {

constexpr char kMagic[8] = {'I', 'M', 'A', 'G', 'I', 'N', 'E', '\0'};
constexpr uint32_t kVersion = 1;
constexpr int64_t kMaxCoord = 1 << 28; // position d'un calque ou d'une tuile, en pixels

// Clés des modes de fusion : celles du format PSD.
struct BlendKey {
    BlendMode mode;
    char key[5];
};
constexpr BlendKey kBlendKeys[] = {
    {BlendMode::Normal, "norm"},     {BlendMode::Multiply, "mul "},  {BlendMode::Screen, "scrn"},     {BlendMode::Overlay, "over"},
    {BlendMode::Darken, "dark"},     {BlendMode::Lighten, "lite"},   {BlendMode::ColorDodge, "div "}, {BlendMode::ColorBurn, "idiv"},
    {BlendMode::HardLight, "hLit"},  {BlendMode::SoftLight, "sLit"}, {BlendMode::Difference, "diff"}, {BlendMode::Exclusion, "smud"},
    {BlendMode::Add, "lddg"},       {BlendMode::PassThrough, "pass"},
};

class Writer {
public:
    std::vector<uint8_t> out;

    void bytes(const void* p, size_t n)
    {
        const auto* b = static_cast<const uint8_t*>(p);
        out.insert(out.end(), b, b + n);
    }
    void u8(uint8_t v) { out.push_back(v); }
    void u32(uint32_t v)
    {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
    }
    void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
    void u64(uint64_t v)
    {
        for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
    }
    // Ouvre un bloc ; endChunk() écrit sa taille une fois le contenu connu.
    size_t beginChunk(const char* tag)
    {
        bytes(tag, 4);
        u64(0);
        return out.size();
    }
    void endChunk(size_t start)
    {
        const uint64_t len = out.size() - start;
        for (int i = 0; i < 8; ++i) out[start - 8 + static_cast<size_t>(i)] = static_cast<uint8_t>(len >> (8 * i));
    }
    void compressed(const uint8_t* data, size_t n)
    {
        uLongf len = compressBound(static_cast<uLong>(n));
        std::vector<uint8_t> buf(len);
        compress2(buf.data(), &len, data, static_cast<uLong>(n), 6); // ne peut pas échouer : le tampon est assez grand
        u32(static_cast<uint32_t>(len));
        bytes(buf.data(), len);
    }
};

class Reader {
public:
    Reader(const uint8_t* p, size_t n) : p_(p), end_(p + n) {}

    bool ok() const { return ok_; }
    size_t left() const { return static_cast<size_t>(end_ - p_); }
    const uint8_t* take(size_t n)
    {
        if (!ok_ || left() < n) {
            ok_ = false;
            return nullptr;
        }
        const uint8_t* at = p_;
        p_ += n;
        return at;
    }
    uint8_t u8()
    {
        const uint8_t* b = take(1);
        return b ? *b : 0;
    }
    uint32_t u32()
    {
        const uint8_t* b = take(4);
        if (!b) return 0;
        return static_cast<uint32_t>(b[0]) | static_cast<uint32_t>(b[1]) << 8 | static_cast<uint32_t>(b[2]) << 16 | static_cast<uint32_t>(b[3]) << 24;
    }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    uint64_t u64()
    {
        const uint64_t lo = u32();
        return lo | static_cast<uint64_t>(u32()) << 32;
    }
    // Décompresse un bloc qui doit donner exactement n octets.
    bool inflateInto(uint8_t* dst, size_t n)
    {
        const uint32_t len = u32();
        const uint8_t* src = take(len);
        if (!src) return false;
        uLongf got = static_cast<uLongf>(n);
        if (uncompress(dst, &got, src, len) != Z_OK || got != n) ok_ = false;
        return ok_;
    }

private:
    const uint8_t *p_, *end_;
    bool ok_ = true;
};

} // namespace

std::vector<uint8_t> encodeDocument(const Document& doc)
{
    Writer w;
    w.bytes(kMagic, 8);
    w.u32(kVersion);

    size_t c = w.beginChunk("HEAD");
    w.u32(static_cast<uint32_t>(doc.width()));
    w.u32(static_cast<uint32_t>(doc.height()));
    w.u32(static_cast<uint32_t>(doc.layerCount()));
    w.i32(doc.active());
    w.u32(kTile);
    w.u32(8);
    w.endChunk(c);

    for (const Layer& l : doc.layers()) {
        c = w.beginChunk("LAYR");
        w.u32(static_cast<uint32_t>(l.name.size()));
        w.bytes(l.name.data(), l.name.size());
        w.u8(l.visible ? 1 : 0);
        w.u8(l.opacity);
        const char* key = "norm";
        for (const BlendKey& k : kBlendKeys)
            if (k.mode == l.blend) key = k.key;
        w.bytes(key, 4);
        w.i32(l.x);
        w.i32(l.y);
        // Tuiles dans un ordre fixe : deux enregistrements du même document donnent le même fichier
        std::vector<uint64_t> keys;
        keys.reserve(l.pixels.tiles().size());
        for (const auto& [k, t] : l.pixels.tiles()) keys.push_back(k);
        std::sort(keys.begin(), keys.end());
        w.u32(static_cast<uint32_t>(keys.size()));
        for (uint64_t k : keys) {
            w.i32(tileKeyX(k));
            w.i32(tileKeyY(k));
            const Tile* t = l.pixels.tile(tileKeyX(k), tileKeyY(k));
            w.compressed(t->px.data(), t->px.size());
        }
        w.u8(l.locks); // ajoutés en fin de bloc : une version plus ancienne les ignore
        w.u8(static_cast<uint8_t>((l.group ? 1 : 0) | (l.expanded ? 2 : 0) | (l.background ? 4 : 0)));
        w.u32(static_cast<uint32_t>(l.depth));
        w.endChunk(c);

        // Masque de fusion du calque qui précède : une seule couche (le gris), tuiles compressées
        if (l.mask) {
            const LayerMask& m = *l.mask;
            c = w.beginChunk("LMSK");
            w.u8(m.outside());
            w.u8(m.enabled ? 1 : 0);
            w.u8(m.linked ? 1 : 0);
            w.i32(m.x);
            w.i32(m.y);
            std::vector<uint64_t> mkeys;
            for (const auto& [k, t] : m.pixels.tiles()) mkeys.push_back(k);
            std::sort(mkeys.begin(), mkeys.end());
            w.u32(static_cast<uint32_t>(mkeys.size()));
            std::vector<uint8_t> gray(static_cast<size_t>(kTile) * kTile);
            for (uint64_t k : mkeys) {
                w.i32(tileKeyX(k));
                w.i32(tileKeyY(k));
                const Tile* t = m.pixels.tile(tileKeyX(k), tileKeyY(k));
                for (size_t i = 0; i < gray.size(); ++i) gray[i] = t->px[i * 4];
                w.compressed(gray.data(), gray.size());
            }
            w.endChunk(c);
        }
    }

    if (doc.hasSelection()) {
        const Mask& m = doc.selection();
        c = w.beginChunk("SELE");
        uint32_t n = 0;
        for (int ty = 0; ty < m.tilesY(); ++ty)
            for (int tx = 0; tx < m.tilesX(); ++tx) n += m.tile(tx, ty) ? 1 : 0;
        w.u32(n);
        for (int ty = 0; ty < m.tilesY(); ++ty) {
            for (int tx = 0; tx < m.tilesX(); ++tx) {
                const MaskTile* t = m.tile(tx, ty);
                if (!t) continue;
                w.i32(tx);
                w.i32(ty);
                w.compressed(t->v.data(), t->v.size());
            }
        }
        w.endChunk(c);
    }

    w.endChunk(w.beginChunk("END "));
    return std::move(w.out);
}

bool decodeDocument(const uint8_t* data, size_t size, Document& doc, std::string& error)
{
    const auto fail = [&error](const char* why) {
        error = why;
        return false;
    };
    Reader r(data, size);
    const uint8_t* magic = r.take(8);
    if (!magic || std::memcmp(magic, kMagic, 8) != 0) return fail("Ce n'est pas un fichier Imagine.");
    if (r.u32() > kVersion) return fail("Ce fichier vient d'une version plus récente d'Imagine.");

    int width = 0, height = 0, active = 0;
    uint32_t expectedLayers = 0;
    bool haveHead = false, ended = false;
    std::vector<Layer> layers;
    Mask selection;

    while (r.ok() && !ended && r.left() > 0) {
        const uint8_t* tag = r.take(4);
        const uint64_t len = r.u64();
        if (!r.ok() || len > r.left()) return fail("Le fichier est tronqué.");
        Reader c(r.take(static_cast<size_t>(len)), static_cast<size_t>(len));
        const auto is = [tag](const char* name) { return std::memcmp(tag, name, 4) == 0; };

        if (is("HEAD")) {
            const uint32_t w = c.u32(), h = c.u32();
            expectedLayers = c.u32();
            active = c.i32();
            const uint32_t tile = c.u32(), depth = c.u32();
            if (!c.ok() || w == 0 || h == 0 || w > static_cast<uint32_t>(kMaxDocumentSide) || h > static_cast<uint32_t>(kMaxDocumentSide))
                return fail("Les dimensions du document sont invalides.");
            if (tile != kTile || depth != 8) return fail("Ce fichier utilise un codage que cette version d'Imagine ne lit pas.");
            width = static_cast<int>(w);
            height = static_cast<int>(h);
            haveHead = true;
        } else if (is("LAYR")) {
            if (!haveHead) return fail("Le fichier est endommagé (en-tête manquant).");
            Layer l;
            const uint32_t nameLen = c.u32();
            const uint8_t* name = c.take(nameLen);
            if (!name) return fail("Le fichier est endommagé (calque illisible).");
            l.name.assign(reinterpret_cast<const char*>(name), nameLen);
            l.visible = c.u8() != 0;
            l.opacity = c.u8();
            const uint8_t* key = c.take(4);
            if (key)
                for (const BlendKey& k : kBlendKeys)
                    if (std::memcmp(key, k.key, 4) == 0) l.blend = k.mode;
            l.x = c.i32();
            l.y = c.i32();
            // Positions bornées : les calculs en pixels restent loin du dépassement d'entier
            if (std::abs(static_cast<int64_t>(l.x)) > kMaxCoord || std::abs(static_cast<int64_t>(l.y)) > kMaxCoord)
                return fail("Le fichier est endommagé (position d'un calque invalide).");
            const uint32_t tiles = c.u32();
            for (uint32_t i = 0; i < tiles && c.ok(); ++i) {
                const int tx = c.i32(), ty = c.i32();
                if (std::abs(static_cast<int64_t>(tx)) > kMaxCoord / kTile || std::abs(static_cast<int64_t>(ty)) > kMaxCoord / kTile)
                    return fail("Le fichier est endommagé (position d'une tuile invalide).");
                auto t = std::make_shared<Tile>();
                if (!c.inflateInto(t->px.data(), t->px.size())) break;
                l.pixels.setTile(tx, ty, std::move(t));
            }
            if (!c.ok()) return fail("Le fichier est endommagé (pixels d'un calque illisibles).");
            if (c.left() > 0) l.locks = c.u8() & (LockTransparency | LockPixels | LockPosition | LockAll);
            if (c.left() >= 5) {
                const uint8_t flags = c.u8();
                l.group = flags & 1;
                l.expanded = flags & 2;
                l.background = flags & 4;
                const uint32_t depth = c.u32();
                if (depth > 1000) return fail("Le fichier est endommagé (imbrication des groupes invalide).");
                l.depth = static_cast<int>(depth);
            }
            layers.push_back(std::move(l));
        } else if (is("LMSK")) {
            if (layers.empty()) return fail("Le fichier est endommagé (masque sans calque).");
            LayerMask m(c.u8());
            m.enabled = c.u8() != 0;
            m.linked = c.u8() != 0;
            m.x = c.i32();
            m.y = c.i32();
            if (std::abs(static_cast<int64_t>(m.x)) > kMaxCoord || std::abs(static_cast<int64_t>(m.y)) > kMaxCoord)
                return fail("Le fichier est endommagé (position d'un masque invalide).");
            const uint32_t tiles = c.u32();
            std::vector<uint8_t> gray(static_cast<size_t>(kTile) * kTile);
            for (uint32_t i = 0; i < tiles && c.ok(); ++i) {
                const int tx = c.i32(), ty = c.i32();
                if (std::abs(static_cast<int64_t>(tx)) > kMaxCoord / kTile || std::abs(static_cast<int64_t>(ty)) > kMaxCoord / kTile)
                    return fail("Le fichier est endommagé (position d'une tuile invalide).");
                if (!c.inflateInto(gray.data(), gray.size())) break;
                auto t = std::make_shared<Tile>();
                for (size_t k = 0; k < gray.size(); ++k) {
                    t->px[k * 4] = t->px[k * 4 + 1] = t->px[k * 4 + 2] = gray[k];
                    t->px[k * 4 + 3] = 255;
                }
                m.pixels.setTile(tx, ty, std::move(t));
            }
            if (!c.ok()) return fail("Le fichier est endommagé (masque illisible).");
            layers.back().mask = std::move(m);
        } else if (is("SELE")) {
            if (!haveHead) return fail("Le fichier est endommagé (en-tête manquant).");
            selection = Mask(width, height);
            const uint32_t tiles = c.u32();
            for (uint32_t i = 0; i < tiles && c.ok(); ++i) {
                const int tx = c.i32(), ty = c.i32();
                auto t = std::make_shared<MaskTile>();
                if (!c.inflateInto(t->v.data(), t->v.size())) break;
                selection.setTile(tx, ty, std::move(t)); // hors du document : ignorée
            }
            if (!c.ok()) return fail("Le fichier est endommagé (sélection illisible).");
            selection.normalize();
        } else if (is("END ")) {
            ended = true;
        }
        // Tout autre bloc : ignoré
    }
    if (!r.ok() || !ended) return fail("Le fichier est tronqué.");
    if (!haveHead || layers.empty() || layers.size() != expectedLayers) return fail("Le fichier est endommagé (calques manquants).");

    doc = Document(width, height);
    doc.restore(std::move(layers), active, std::move(selection), false);
    if (!doc.validTree()) return fail("Le fichier est endommagé (imbrication des groupes invalide).");
    return true;
}

} // namespace img

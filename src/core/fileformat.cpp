#include "fileformat.h"
#include "psd/psddata.h"

#include "displacelink.h"
#include "dynamicmask.h"
#include "propertylink.h"
#include "parallel.h"
#include "smartobject.h"
#include "rawfile.h"
#include "camerasettings.h"

#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <map>
#include <type_traits>
#include <unordered_map>
#include <bit>
#include <cstdlib>
#include <cmath>
#include <cstring>

namespace img {

namespace {

constexpr char kMagic[8] = {'I', 'M', 'A', 'G', 'I', 'N', 'E', '\0'};
// La version 1 ne connaît pas les calques de filtre, la 2 les cartes de Dispersion prises dans le document, la 3 les masques
// composés, la 4 les masques dynamiques, la 5 les plages de fusion par courbes, la 6 les liens par propriété, la 7 les filtres
// ajoutés après la Dispersion. Un fichier porte la plus petite version qui suffit à le lire.
constexpr uint32_t kVersion = 8;

// Un masque dont un lecteur qui ne connaît pas les masques composés perdrait quelque chose
bool extendedMask(const LayerMask& m) { return !m.more.empty() || m.inverted || m.op != MaskOp::Intersect || !m.name.empty(); }
constexpr int64_t kMaxCoord = 1 << 28; // position d'un calque ou d'une tuile, en pixels

// Clés des modes de fusion du PSD, complétées par celles des six modes propres à Paint.NET.
struct BlendKey {
    BlendMode mode;
    char key[5];
};
constexpr BlendKey kBlendKeys[] = {
    {BlendMode::Normal, "norm"},     {BlendMode::Multiply, "mul "},  {BlendMode::Screen, "scrn"},     {BlendMode::Overlay, "over"},
    {BlendMode::Darken, "dark"},     {BlendMode::Lighten, "lite"},   {BlendMode::ColorDodge, "div "}, {BlendMode::ColorBurn, "idiv"},
    {BlendMode::HardLight, "hLit"},  {BlendMode::SoftLight, "sLit"}, {BlendMode::Difference, "diff"}, {BlendMode::Exclusion, "smud"},
    {BlendMode::Add, "lddg"},       {BlendMode::PassThrough, "pass"},
    {BlendMode::Dissolve, "diss"},   {BlendMode::LinearBurn, "lbrn"}, {BlendMode::DarkerColor, "dkCl"}, {BlendMode::LighterColor, "lgCl"},
    {BlendMode::VividLight, "vLit"}, {BlendMode::LinearLight, "lLit"}, {BlendMode::PinLight, "pLit"},  {BlendMode::HardMix, "hMix"},
    {BlendMode::Subtract, "fsub"},   {BlendMode::Divide, "fdiv"},     {BlendMode::Hue, "hue "},        {BlendMode::Saturation, "sat "},
    {BlendMode::Color, "colr"},      {BlendMode::Luminosity, "lum "},   {BlendMode::Behind, "bhnd"},     {BlendMode::Clear, "clar"},
    {BlendMode::Reflect, "pRef"},    {BlendMode::Glow, "pGlw"},      {BlendMode::Negation, "pNeg"},   {BlendMode::Xor, "pXor"},
    {BlendMode::PaintNetColorBurn, "pBrn"}, {BlendMode::PaintNetColorDodge, "pDdg"},
};

std::vector<uint8_t> deflated(std::span<const uint8_t> raw)
{
    uLongf len = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> buf(len);
    compress2(buf.data(), &len, raw.data(), static_cast<uLong>(raw.size()), 6); // ne peut pas échouer : le tampon est assez grand
    buf.resize(len);
    return buf;
}

// Écrit dans out ou, si un puits est donné, dans ce puits au fur et à mesure : out n'en garde alors que la fin. Si un magasin
// est donné, les gros morceaux y vont, et out garde tout le reste
class Writer {
public:
    Writer() = default;
    explicit Writer(const FileSink& sink) : sink_(&sink) {}
    explicit Writer(const StorePiece& store) : store_(&store) {}
    std::vector<uint8_t> out;
    std::vector<PieceCut> cuts;

    bool ok() const { return ok_; }
    void bytes(const void* p, size_t n)
    {
        const auto* b = static_cast<const uint8_t*>(p);
        if (store_ && n >= kPiece) {
            piece({b, n}, false, false);
            return;
        }
        if (sink_ && out.size() + n > kHeld) {
            flush();
            if (n > kHeld) {
                send(base_, {b, n});
                base_ += n;
                return;
            }
        }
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
    void f64(double v) { u64(std::bit_cast<uint64_t>(v)); }
    // Une taille, remplie par endSize() une fois le contenu connu
    uint64_t beginSize()
    {
        u64(0);
        return base_ + out.size();
    }
    void endSize(uint64_t start)
    {
        const uint64_t len = base_ + out.size() - start + storedAfter(start);
        uint8_t b[8];
        for (int i = 0; i < 8; ++i) b[i] = static_cast<uint8_t>(len >> (8 * i));
        const uint64_t at = start - 8;
        if (at < base_ && start > base_) flush(); // à cheval sur ce qui est parti
        if (at < base_) send(at, b);
        else std::memcpy(out.data() + (at - base_), b, 8);
    }
    // Ouvre un bloc ; endChunk() écrit sa taille une fois le contenu connu.
    uint64_t beginChunk(const char* tag)
    {
        bytes(tag, 4);
        return beginSize();
    }
    void endChunk(uint64_t start) { endSize(start); }
    void packed(const std::vector<uint8_t>& z)
    {
        u32(static_cast<uint32_t>(z.size()));
        bytes(z.data(), z.size());
    }
    void compressed(std::span<const uint8_t> raw)
    {
        if (store_) piece(raw, true, true);
        else packed(deflated(raw));
    }
    void compressed(const uint8_t* data, size_t n) { compressed(std::span(data, n)); }
    bool storing() const { return store_ != nullptr; }
    void flush()
    {
        if (!sink_ || out.empty()) return;
        send(base_, out);
        base_ += out.size();
        out.clear();
    }

private:
    static constexpr size_t kHeld = 1 << 20;
    static constexpr size_t kPiece = 1 << 16; // plus petit, un morceau coûterait plus à ranger qu'à réécrire
    void send(uint64_t at, std::span<const uint8_t> b) { ok_ = ok_ && sink_->write(at, b); }
    void piece(std::span<const uint8_t> raw, bool deflate, bool sized)
    {
        cancellationPoint();
        const std::optional<uint64_t> size = ok_ ? (*store_)(raw, deflate) : std::nullopt;
        ok_ = size.has_value();
        if (sized) u32(static_cast<uint32_t>(size.value_or(0)));
        cuts.push_back({out.size(), (cuts.empty() ? 0 : cuts.back().stored) + size.value_or(0)});
    }
    // Les octets rangés depuis la position start de out
    uint64_t storedAfter(uint64_t start) const
    {
        const auto first = std::ranges::lower_bound(cuts, start, {}, &PieceCut::at);
        return first == cuts.end() ? 0 : cuts.back().stored - (first == cuts.begin() ? 0 : std::prev(first)->stored);
    }
    const FileSink* sink_ = nullptr;
    const StorePiece* store_ = nullptr;
    uint64_t base_ = 0; // octets déjà partis
    bool ok_ = true;
};

// n tuiles compressées sur plusieurs cœurs et écrites dans l'ordre : head(k) pose ce qui précède la tuile k,
// raw(k, part, hold) rend les octets de sa part part, que hold garde au besoin
struct RawTile {
    std::shared_ptr<const Tile> tile;
    std::vector<uint8_t> bytes;
};
template <class Head, class Raw> void writeTiles(Writer& w, size_t n, int parts, Head head, Raw raw)
{
    if (w.storing()) { // la plupart sont déjà rangées : rien à répartir
        for (size_t k = 0; k < n && w.ok(); ++k) {
            head(k);
            for (int p = 0; p < parts; ++p) {
                RawTile hold;
                w.compressed(raw(k, p, hold));
            }
        }
        return;
    }
    const size_t batch = 2 * threadCount();
    std::vector<std::vector<uint8_t>> packed(std::min(batch, n) * static_cast<size_t>(parts));
    for (size_t from = 0; from < n && w.ok(); from += batch) {
        const size_t count = std::min(batch, n - from);
        parallelFor(count * static_cast<size_t>(parts), [&](size_t i) {
            RawTile hold;
            packed[i] = deflated(raw(from + i / static_cast<size_t>(parts), static_cast<int>(i % static_cast<size_t>(parts)), hold));
        });
        for (size_t k = 0; k < count; ++k) {
            head(from + k);
            for (size_t p = 0; p < static_cast<size_t>(parts); ++p) w.packed(packed[k * static_cast<size_t>(parts) + p]);
        }
    }
}

// Lit un tampon, ou une partie d'un fichier resté sur le disque
class Reader {
public:
    Reader(const uint8_t* p, size_t n) : memory_(p), end_(n) {}
    explicit Reader(const FileSource& s) : source_(&s), end_(s.size), ahead_(1 << 12) {}

    bool ok() const { return ok_; }
    uint64_t left() const { return end_ - pos_; }
    // Les octets rendus ne valent que jusqu'à la lecture suivante
    const uint8_t* take(uint64_t n)
    {
        if (!ok_ || left() < n) {
            ok_ = false;
            return nullptr;
        }
        const uint64_t at = pos_;
        pos_ += n;
        if (!source_) return memory_ + at;
        if (at < heldAt_ || at + n > heldAt_ + held_.size() || held_.empty()) {
            held_.resize(static_cast<size_t>(std::max<uint64_t>(std::min(std::max(n, ahead_), end_ - at), 1)));
            heldAt_ = at;
            if (at < end_ && !source_->read(at, held_)) {
                held_.clear();
                ok_ = false;
                return nullptr;
            }
        }
        return held_.data() + (at - heldAt_);
    }
    // Les n octets suivants, lus à part : une copie de ce lecteur bornée à eux
    Reader part(uint64_t n, uint64_t ahead = 1 << 20)
    {
        Reader c = *this;
        if (!ok_ || left() < n) {
            ok_ = c.ok_ = false;
            return c;
        }
        c.held_.clear();
        c.end_ = pos_ + n;
        c.ahead_ = ahead;
        pos_ += n;
        return c;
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
    double f64() { return std::bit_cast<double>(u64()); }
    // Un bloc compressé, tel quel
    bool packed(std::vector<uint8_t>& out)
    {
        const uint32_t len = u32();
        const uint8_t* src = take(len);
        if (src) out.assign(src, src + len);
        return src != nullptr;
    }
    static bool inflated(std::span<const uint8_t> src, uint8_t* dst, size_t n)
    {
        uLongf got = static_cast<uLongf>(n);
        return uncompress(dst, &got, src.data(), static_cast<uLong>(src.size())) == Z_OK && got == n;
    }
    // Décompresse un bloc qui doit donner exactement n octets.
    bool inflateInto(uint8_t* dst, size_t n)
    {
        const uint32_t len = u32();
        const uint8_t* src = take(len);
        if (!src) return false;
        ok_ = inflated({src, len}, dst, n);
        return ok_;
    }
    void fail() { ok_ = false; }

private:
    const uint8_t* memory_ = nullptr;
    const FileSource* source_ = nullptr;
    uint64_t pos_ = 0, end_ = 0;
    bool ok_ = true;
    uint64_t ahead_ = 1 << 20; // lus d'avance sur le disque
    std::vector<uint8_t> held_;
    uint64_t heldAt_ = 0;
};

// n tuiles écrites par writeTiles, décompressées sur plusieurs cœurs : make(raw), dans un de ces fils, fait la tuile de ses
// parts (sizes octets chacune, 0 : pas de deuxième) ; put(tx, ty, tuile) la pose, dans l'ordre. Faux si une position est
// hors limites (placed) ; des pixels illisibles : c.ok() devient faux.
struct TileParts {
    std::vector<uint8_t> raw[2];
};
template <class Make, class Put> bool readTiles(Reader& c, uint32_t n, std::array<size_t, 2> sizes, bool placed, Make make, Put put)
{
    struct Item {
        int tx = 0, ty = 0;
        std::vector<uint8_t> packed[2];
        std::shared_ptr<Tile> tile;
        bool good = false;
    };
    const size_t batch = std::min<size_t>(2 * threadCount(), n);
    std::vector<Item> items(batch);
    bool inside = true;
    for (uint32_t done = 0; done < n && c.ok() && inside;) {
        size_t count = 0;
        while (count < batch && done < n) {
            Item& it = items[count];
            it.tx = c.i32();
            it.ty = c.i32();
            if (placed && (std::abs(static_cast<int64_t>(it.tx)) > kMaxCoord / kTile || std::abs(static_cast<int64_t>(it.ty)) > kMaxCoord / kTile)) {
                inside = false;
                break;
            }
            if (!c.packed(it.packed[0]) || (sizes[1] && !c.packed(it.packed[1]))) break;
            ++count;
            ++done;
        }
        parallelFor(count, [&](size_t k) {
            Item& it = items[k];
            TileParts parts;
            it.good = true;
            for (size_t p = 0; p < 2 && it.good; ++p) {
                parts.raw[p].resize(sizes[p]);
                it.good = !sizes[p] || Reader::inflated(it.packed[p], parts.raw[p].data(), sizes[p]);
            }
            it.tile = it.good ? make(parts) : nullptr;
        });
        for (size_t k = 0; k < count; ++k) {
            if (!items[k].good) {
                c.fail();
                return true;
            }
            put(items[k].tx, items[k].ty, std::move(items[k].tile));
        }
    }
    return inside || !c.ok();
}

// Couleur aux valeurs d'un document 32 bits (ToolColor::light)
void writeLight(Writer& w, const std::array<float, 3>& light)
{
    for (const float v : light) {
        uint32_t b;
        std::memcpy(&b, &v, 4);
        w.u32(b);
    }
}
std::optional<std::array<float, 3>> readLight(Reader& r)
{
    std::array<float, 3> light{};
    for (float& v : light) {
        const uint32_t b = r.u32();
        std::memcpy(&v, &b, 4);
        if (!std::isfinite(v)) return std::nullopt;
    }
    return light;
}

// Les données qui n'ont pas d'équivalent natif restent attachées à leur propriétaire.
// La version interne et les longueurs 64 bits sont indépendantes de la variante PSD ou PSB.
// Ne jamais sérialiser les pointeurs, le cache du composite ou les révisions du processus.
template<class T> void psdBytes(Writer& w, const T& data)
{
    w.u64(data.size());
    if (!data.empty()) w.bytes(data.data(), data.size());
}

template<class T> bool psdBytes(Reader& r, T& data)
{
    const uint64_t size = r.u64();
    if (!r.ok() || size > r.left()) return false;
    const auto* bytes = r.take(size);
    if (!bytes) return false;
    data.assign(bytes, bytes + size);
    return true;
}

void psdBlocks(Writer& w, const std::vector<psd::Block>& blocks)
{
    w.u32(static_cast<uint32_t>(blocks.size()));
    for (const auto& b : blocks) {
        psdBytes(w, b.sig);
        psdBytes(w, b.key);
        if (b.data) psdBytes(w, *b.data);
        else w.u64(0);
    }
}

bool psdBlocks(Reader& r, std::vector<psd::Block>& blocks)
{
    const uint32_t count = r.u32();
    if (count > r.left() / 32) return false;
    for (uint32_t i = 0; i < count; ++i) {
        psd::Block block;
        psd::Bytes data;
        if (!psdBytes(r, block.sig) || (block.sig != "8BIM" && block.sig != "8B64") ||
            !psdBytes(r, block.key) || block.key.size() != 4 || !psdBytes(r, data)) return false;
        block.data = psd::share(std::move(data));
        blocks.push_back(std::move(block));
    }
    return r.ok();
}

void writePsdData(Writer& w, const psd::DocumentData& d)
{
    const auto chunk = w.beginChunk("DPSD");
    w.u8(1);
    psdBytes(w, d.xmp);
    psdBlocks(w, d.blocks);
    w.u32(static_cast<uint32_t>(d.resources.size()));
    for (const auto& resource : d.resources) {
        w.u32(resource.id);
        psdBytes(w, resource.name);
        if (resource.data) psdBytes(w, *resource.data);
        else w.u64(0);
    }
    w.endChunk(chunk);
}

bool readPsdData(Reader& r, psd::DocumentData& d)
{
    if (r.u8() != 1 || !psdBytes(r, d.xmp) || !psdBlocks(r, d.blocks)) return false;
    const uint32_t count = r.u32();
    if (count > r.left() / 20) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t id = r.u32();
        psd::Bytes name, data;
        if (id > 65535 || !psdBytes(r, name) || name.size() > 255 || !psdBytes(r, data)) return false;
        d.resources.push_back({static_cast<uint16_t>(id), std::move(name), psd::share(std::move(data))});
    }
    return r.ok() && !r.left();
}

void writePsdLayer(Writer& w, const Layer& layer)
{
    const auto& d = *layer.psd;
    const auto chunk = w.beginChunk("LPSD");
    w.u8(1);
    w.u32(d.id);
    // Garder le lien au descripteur uniquement si l'objet n'a pas été remplacé ou modifié.
    w.u8(psd::originalPixels(layer));
    w.u8(static_cast<uint8_t>(d.source));
    w.u8(psd::originalSmart(layer));
    psdBytes(w, d.ranges);
    psdBlocks(w, d.blocks);
    w.endChunk(chunk);
}

bool readPsdLayer(Reader& r, Layer& layer)
{
    if (r.u8() != 1 || layer.psd) return false;
    auto d = std::make_shared<psd::LayerData>();
    d->id = r.u32();
    const auto frozen = r.u8(), source = r.u8(), sameSmart = r.u8();
    if (frozen > 1 || source > static_cast<uint8_t>(psd::SmartSource::Library) || sameSmart > 1 ||
        (sameSmart && !layer.smart) || !psdBytes(r, d->ranges) || !psdBlocks(r, d->blocks) || r.left()) return false;
    d->frozen = frozen != 0;
    d->source = static_cast<psd::SmartSource>(source);
    if (sameSmart) d->smart = layer.smart;
    d->revision = layer.pixels.revision();
    d->x = layer.x;
    d->y = layer.y;
    layer.psd = std::move(d);
    return true;
}

// Un tracé : règle, sous-tracés, points (ancrage et tangentes en doubles, lisse). L'opération 4 (sous-tracé joint à son
// composant) est lue « Exclure » par les anciennes versions : le trou d'une forme y reste un trou.
void writePath(Writer& w, const Path& p)
{
    const auto real = [&](double v) {
        uint64_t b;
        std::memcpy(&b, &v, 8);
        w.u64(b);
    };
    w.u8(static_cast<uint8_t>(p.rule));
    w.u32(static_cast<uint32_t>(p.subpaths.size()));
    for (const Subpath& s : p.subpaths) {
        w.u8(s.closed ? 1 : 0);
        w.u8(static_cast<uint8_t>(s.op));
        w.u32(static_cast<uint32_t>(s.knots.size()));
        for (const Knot& k : s.knots) {
            for (const PathPoint& pt : {k.anchor, k.in, k.out}) {
                real(pt.x);
                real(pt.y);
            }
            w.u8(k.smooth ? 1 : 0);
        }
    }
}

bool readPath(Reader& c, Path& p)
{
    const auto real = [&] {
        const uint64_t b = c.u64();
        double v;
        std::memcpy(&v, &b, 8);
        return std::isfinite(v) ? v : 0.0;
    };
    p.rule = c.u8() == 1 ? FillRule::EvenOdd : FillRule::NonZero;
    const uint32_t subs = c.u32();
    if (subs > c.left() / 6) return false;
    for (uint32_t j = 0; j < subs && c.ok(); ++j) {
        Subpath s;
        s.closed = c.u8() != 0;
        s.op = static_cast<PathOp>(std::min<uint8_t>(c.u8(), static_cast<uint8_t>(PathOp::Join)));
        const uint32_t knots = c.u32();
        if (knots > c.left() / 49) return false;
        for (uint32_t k = 0; k < knots && c.ok(); ++k) {
            Knot kn;
            for (PathPoint* pt : {&kn.anchor, &kn.in, &kn.out}) {
                pt->x = real();
                pt->y = real();
            }
            kn.smooth = c.u8() != 0;
            s.knots.push_back(kn);
        }
        p.subpaths.push_back(std::move(s));
    }
    return c.ok();
}

} // namespace

std::vector<uint8_t> encodePath(const Path& path)
{
    Writer w;
    writePath(w, path);
    return std::move(w.out);
}

std::optional<Path> decodePath(std::span<const uint8_t> bytes)
{
    if (bytes.empty()) return {};
    Reader c(bytes.data(), bytes.size());
    Path path;
    if (!readPath(c, path) || c.left() != 0) return {};
    return path;
}

namespace {

// Les valeurs 8 bits d'une tuile de masque, et une tuile de masque d'après elles
void grayTile(const TileBuffer& b, uint64_t key, std::vector<uint8_t>& out)
{
    for (int y = 0; y < kTile; ++y) readCoverage(b, tileKeyX(key) * kTile, tileKeyY(key) * kTile + y, kTile, &out[static_cast<size_t>(y) * kTile]);
}
std::shared_ptr<Tile> grayTile(TileParts& parts)
{
    auto g = std::make_shared<GrayTile>();
    g->v = std::move(parts.raw[0]);
    return std::make_shared<Tile>(std::move(g));
}
void writeGrayTiles(Writer& w, const TileBuffer& b, const std::vector<uint64_t>& keys)
{
    writeTiles(w, keys.size(), 1, [&](size_t k) {
        w.i32(tileKeyX(keys[k]));
        w.i32(tileKeyY(keys[k]));
    }, [&](size_t k, int, RawTile& hold) -> std::span<const uint8_t> {
        hold.bytes.resize(static_cast<size_t>(kTile) * kTile);
        grayTile(b, keys[k], hold.bytes);
        return hold.bytes;
    });
}

// Corps d'un masque (masque de fusion, masque filtrant) : valeur hors des tuiles, activé, lié, position, tuiles
// grises compressées, puis densité et contour progressif
void writeLayerMask(Writer& w, const LayerMask& m)
{
    w.u8(m.outside());
    w.u8(m.enabled ? 1 : 0);
    w.u8(m.linked ? 1 : 0);
    w.i32(m.x);
    w.i32(m.y);
    std::vector<uint64_t> mkeys;
    for (const auto& [k, t] : m.pixels.tiles()) mkeys.push_back(k);
    std::sort(mkeys.begin(), mkeys.end());
    w.u32(static_cast<uint32_t>(mkeys.size()));
    writeGrayTiles(w, m.pixels, mkeys);
    // Densité et contour progressif (panneau Propriétés), à la fin : une ancienne version les ignore
    w.f64(m.density);
    w.f64(m.feather);
}

// Lecture d'un masque écrit par writeLayerMask ; why : la raison d'un échec
bool readLayerMask(Reader& c, LayerMask& out, std::string& why)
{
    LayerMask m(c.u8());
    m.enabled = c.u8() != 0;
    m.linked = c.u8() != 0;
    m.x = c.i32();
    m.y = c.i32();
    if (std::abs(static_cast<int64_t>(m.x)) > kMaxCoord || std::abs(static_cast<int64_t>(m.y)) > kMaxCoord) {
        why = img::translate("core", "Le fichier est endommagé (position d'un masque invalide).");
        return false;
    }
    const uint32_t tiles = c.u32();
    if (!readTiles(c, tiles, {static_cast<size_t>(kTile) * kTile, 0}, true, [](TileParts& p) { return grayTile(p); },
                   [&](int tx, int ty, std::shared_ptr<Tile> t) { m.pixels.setTile(tx, ty, std::move(t)); })) {
        why = img::translate("core", "Le fichier est endommagé (position d'une tuile invalide).");
        return false;
    }
    if (c.ok() && c.left() >= 16) {
        const double density = c.f64(), feather = c.f64();
        if (!(density >= 0 && density <= 1) || !(feather >= 0 && feather <= 1000)) {
            why = img::translate("core", "Le fichier est endommagé (réglages d'un masque invalides).");
            return false;
        }
        m.density = static_cast<float>(density);
        m.feather = static_cast<float>(feather);
    }
    if (!c.ok()) {
        why = img::translate("core", "Le fichier est endommagé (masque illisible).");
        return false;
    }
    out = std::move(m);
    return true;
}

void writeString(Writer& w, const std::string& s)
{
    w.u32(static_cast<uint32_t>(s.size()));
    w.bytes(s.data(), s.size());
}

std::optional<std::string> readString(Reader& c, size_t max = 65536)
{
    const uint32_t n = c.u32();
    if (!c.ok() || n > max) return std::nullopt;
    const uint8_t* b = c.take(n);
    if (!b) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(b), n);
}

// Ce qu'un masque ajoute à writeLayerMask dans une liste de masques composés : opération, inversion et nom
void writeMaskRole(Writer& w, const LayerMask& m)
{
    w.u8(static_cast<uint8_t>(m.op));
    w.u8(m.inverted ? 1 : 0);
    writeString(w, m.name);
}

bool readMaskRole(Reader& c, LayerMask& m)
{
    const uint8_t op = c.u8(), inverted = c.u8();
    std::optional<std::string> name = readString(c);
    if (!c.ok() || !name || op > static_cast<uint8_t>(MaskOp::Exclude) || inverted > 1) return false;
    m.op = static_cast<MaskOp>(op);
    m.inverted = inverted;
    m.name = std::move(*name);
    return true;
}

// Masque dynamique : le rang du masque dans la liste du calque, puis ses réglages. Ses valeurs sont celles du masque ;
// pending : elles attendaient encore leur calcul
void writeDynamicMask(Writer& w, int k, const DynamicMask& d, bool pending)
{
    w.u8(static_cast<uint8_t>(k));
    w.u8(static_cast<uint8_t>(d.kind));
    w.u8(static_cast<uint8_t>(d.source));
    w.u8(pending ? 1 : 0);
    for (const float v : {d.hue, d.width, d.softness, d.saturation, d.fine, d.coarse, d.gain}) w.u32(std::bit_cast<uint32_t>(v));
    w.u32(static_cast<uint32_t>(d.curve.size()));
    for (const auto& [in, out] : d.curve)
        for (const float v : {in, out}) w.u32(std::bit_cast<uint32_t>(v));
}

bool readDynamicMask(Reader& c, LayerMask& list)
{
    const uint8_t k = c.u8(), kind = c.u8(), source = c.u8(), pending = c.u8();
    if (!c.ok() || k >= list.count() || list.at(k).dynamic || pending > 1 || kind > static_cast<uint8_t>(DynamicMask::Kind::Band) ||
        source > static_cast<uint8_t>(DynamicMask::Source::Below))
        return false;
    DynamicMask d;
    d.kind = static_cast<DynamicMask::Kind>(kind);
    d.source = static_cast<DynamicMask::Source>(source);
    d.pending = pending != 0;
    const auto real = [&c] { return std::bit_cast<float>(c.u32()); };
    for (float* v : {&d.hue, &d.width, &d.softness, &d.saturation, &d.fine, &d.coarse, &d.gain}) *v = real();
    const uint32_t n = c.u32();
    if (!c.ok() || n > DynamicMask::kMaxPoints || c.left() != static_cast<size_t>(n) * 8) return false;
    for (uint32_t i = 0; i < n; ++i) {
        const float in = real();
        d.curve.emplace_back(in, real());
    }
    if (!c.ok() || !d.valid()) return false;
    list.at(k).dynamic = std::make_shared<const DynamicMask>(std::move(d));
    return true;
}

// Profondeur d'objets dynamiques imbriqués en cours de lecture : un fichier hostile ne fait pas déborder la pile
thread_local int smartNesting = 0;

// Valeurs exactes d'une tuile rangées pour bien se compresser : par couche et par octet (poids fort d'abord), chaque
// valeur étant l'écart avec celle d'avant sur la ligne
std::vector<uint8_t> shuffleNative(const NativePixels& n)
{
    const int s = sampleBytes(n.format.sample), ch = n.format.channels(), px = s * ch;
    std::vector<uint8_t> out(n.px.size());
    uint8_t* o = out.data();
    for (int c = 0; c < ch; ++c)
        for (int b = s - 1; b >= 0; --b)
            for (int y = 0; y < kTile; ++y) {
                const uint8_t* in = n.at(0, y) + c * s + b;
                uint8_t last = 0;
                for (int x = 0; x < kTile; ++x, in += px) {
                    *o++ = static_cast<uint8_t>(*in - last);
                    last = *in;
                }
            }
    return out;
}
void unshuffleNative(const std::vector<uint8_t>& in, NativePixels& n)
{
    const int s = sampleBytes(n.format.sample), ch = n.format.channels(), px = s * ch;
    const uint8_t* i = in.data();
    for (int c = 0; c < ch; ++c)
        for (int b = s - 1; b >= 0; --b)
            for (int y = 0; y < kTile; ++y) {
                uint8_t* o = n.at(0, y) + c * s + b;
                uint8_t last = 0;
                for (int x = 0; x < kTile; ++x, o += px) *o = last = static_cast<uint8_t>(last + *i++);
            }
}

// Les tuiles d'un tampon : l'image 8 bits (shown), puis ses valeurs exactes (exact)
void writePixelTiles(Writer& w, const TileBuffer& b, const std::vector<uint64_t>& keys, bool shown, const DocumentColor* exact)
{
    writeTiles(w, keys.size(), (shown ? 1 : 0) + (exact ? 1 : 0), [&](size_t k) {
        w.i32(tileKeyX(keys[k]));
        w.i32(tileKeyY(keys[k]));
    }, [&](size_t k, int part, RawTile& hold) -> std::span<const uint8_t> {
        const std::shared_ptr<Tile>& t = b.tiles().at(keys[k]);
        if (shown && part == 0) {
            hold.tile = openTile(t); // jamais vide, même posée depuis un masque
            return hold.tile->px;
        }
        hold.bytes = shuffleNative(*nativeOf(t.get(), *exact));
        return hold.bytes;
    });
}

// Valeurs exactes du masque ou de la couche alpha qui précède (document 16 ou 32 bits) ; une ancienne version ignore le
// bloc et garde l'image 8 bits
void writeCoverageTiles(Writer& w, const char* name, const TileBuffer& b, SampleType depth)
{
    const std::shared_ptr<const DocumentColor>& color = coverageColor(depth);
    if (!color || b.tiles().empty()) return;
    std::vector<uint64_t> keys;
    for (const auto& [k, t] : b.tiles()) keys.push_back(k);
    std::sort(keys.begin(), keys.end());
    const uint64_t c = w.beginChunk(name);
    w.u32(static_cast<uint32_t>(keys.size()));
    writePixelTiles(w, b, keys, false, color.get());
    w.endChunk(c);
}

// Les tuiles présentes d'un masque de la taille du document
void writeMask(Writer& w, const Mask& m)
{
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
}
bool readMask(Reader& r, Mask& m)
{
    const uint32_t tiles = r.u32();
    for (uint32_t i = 0; i < tiles && r.ok(); ++i) {
        const int tx = r.i32(), ty = r.i32();
        auto t = std::make_shared<MaskTile>();
        if (!r.inflateInto(t->v.data(), t->v.size())) return false;
        m.setTile(tx, ty, std::move(t)); // hors du document : ignorée
    }
    m.normalize();
    return r.ok();
}

// Mode, profondeur, profil ICC, palette et encres du document
void writeColor(Writer& w, const DocumentColor& c)
{
    w.u8(static_cast<uint8_t>(c.format.mode));
    w.u8(static_cast<uint8_t>(c.format.sample));
    const size_t icc = c.profile ? c.profile->bytes().size() : 0;
    w.u32(static_cast<uint32_t>(icc));
    if (icc) w.bytes(c.profile->bytes().data(), icc);
    w.u32(c.table ? static_cast<uint32_t>(c.table->colors.size()) + 1 : 0); // 0 : pas de palette
    if (c.table) {
        for (const auto& e : c.table->colors) w.bytes(e.data(), 3);
        w.i32(c.table->transparent);
    }
    w.u32(c.duotone ? static_cast<uint32_t>(c.duotone->inks.size()) + 1 : 0);
    if (c.duotone) {
        for (const DuotoneInk& ink : c.duotone->inks) {
            writeString(w, ink.name);
            for (const float v : ink.color) w.f64(v);
            w.u32(static_cast<uint32_t>(ink.curve.size()));
            for (const auto& p : ink.curve) {
                w.f64(p[0]);
                w.f64(p[1]);
            }
        }
        w.u32(static_cast<uint32_t>(c.duotone->psdRaw.size()));
        w.bytes(c.duotone->psdRaw.data(), c.duotone->psdRaw.size());
    }
}
bool readColor(Reader& r, DocumentColor& out)
{
    const uint8_t mode = r.u8(), sample = r.u8();
    if (!r.ok() || mode > static_cast<uint8_t>(ColorMode::Duotone) || sample > static_cast<uint8_t>(SampleType::F32)) return false;
    out.format = {static_cast<ColorMode>(mode), static_cast<SampleType>(sample)};
    if (const uint32_t icc = r.u32()) {
        const uint8_t* b = r.take(icc);
        if (!b) return false;
        out.setProfile(IccProfile::parse({b, b + icc})); // un profil illisible : document sans profil
    }
    if (const uint32_t n = r.u32()) {
        if (n > 257) return false;
        ColorTable t;
        for (uint32_t i = 1; i < n; ++i) {
            const uint8_t* e = r.take(3);
            if (!e) return false;
            t.colors.push_back({e[0], e[1], e[2]});
        }
        t.transparent = std::clamp(r.i32(), -1, static_cast<int>(n) - 2);
        out.table = std::make_shared<const ColorTable>(std::move(t));
    }
    if (const uint32_t n = r.u32()) {
        if (n > 5) return false;
        Duotone d;
        for (uint32_t i = 1; i < n; ++i) {
            DuotoneInk ink;
            const auto name = readString(r);
            if (!name) return false;
            ink.name = *name;
            for (float& v : ink.color) v = static_cast<float>(r.f64());
            const uint32_t pts = r.u32();
            if (pts > 1000) return false;
            ink.curve.clear();
            for (uint32_t k = 0; k < pts; ++k) {
                const double x = r.f64(), y = r.f64();
                ink.curve.push_back({static_cast<float>(x), static_cast<float>(y)});
            }
            d.inks.push_back(std::move(ink));
        }
        const uint32_t raw = r.u32();
        if (const uint8_t* b = r.take(raw)) d.psdRaw.assign(b, b + raw);
        out.duotone = std::make_shared<const Duotone>(std::move(d));
    }
    return r.ok();
}

// Images d'un calque vidéo : une tuile ou une image partagée n'est écrite qu'une fois
void writeVideo(Writer& w, const VideoData& v, const DocumentColor& color)
{
    std::unordered_map<const Tile*, uint32_t> tileRank;
    std::unordered_map<const Plane*, uint32_t> frameRank;
    std::vector<std::shared_ptr<const Tile>> tiles;
    std::vector<const Plane*> frames;
    const auto keysOf = [](const Plane& p) {
        std::vector<uint64_t> keys;
        for (const auto& [k, t] : p.pixels.tiles()) keys.push_back(k);
        std::sort(keys.begin(), keys.end());
        return keys;
    };
    const auto collect = [&](const std::vector<VideoFrame>& list) {
        for (const VideoFrame& f : list) {
            if (!frameRank.emplace(f.get(), static_cast<uint32_t>(frames.size())).second) continue;
            frames.push_back(f.get());
            for (const uint64_t k : keysOf(*f)) {
                const auto& t = f->pixels.tiles().at(k);
                if (tileRank.emplace(t.get(), static_cast<uint32_t>(tiles.size())).second) tiles.push_back(t);
            }
        }
    };
    collect(v.frames);
    if (v.originals) collect(*v.originals);
    const uint64_t c = w.beginChunk("LVID");
    w.f64(v.fps);
    w.u8(static_cast<uint8_t>((v.showAltered ? 1 : 0) | (v.originals ? 2 : 0)));
    writeString(w, v.path);
    w.u32(static_cast<uint32_t>(tiles.size()));
    for (const auto& t : tiles) {
        const auto open = openTile(t);
        w.compressed(open->px.data(), open->px.size());
        if (color.format.plainRgb8()) continue;
        const std::vector<uint8_t> raw = shuffleNative(*nativeOf(t.get(), color));
        w.compressed(raw.data(), raw.size());
    }
    w.u32(static_cast<uint32_t>(frames.size()));
    for (const Plane* p : frames) {
        w.i32(p->x);
        w.i32(p->y);
        const std::vector<uint64_t> keys = keysOf(*p);
        w.u32(static_cast<uint32_t>(keys.size()));
        for (const uint64_t k : keys) {
            w.i32(tileKeyX(k));
            w.i32(tileKeyY(k));
            w.u32(tileRank.at(p->pixels.tiles().at(k).get()));
        }
    }
    const auto ranks = [&](const std::vector<VideoFrame>& list) {
        w.u32(static_cast<uint32_t>(list.size()));
        for (const VideoFrame& f : list) w.u32(frameRank.at(f.get()));
    };
    ranks(v.frames);
    if (v.originals) ranks(*v.originals);
    w.endChunk(c);
}

std::shared_ptr<const VideoData> readVideo(Reader& c, const DocumentColor& color)
{
    VideoData v;
    const double fps = c.f64();
    v.fps = validFps(fps) ? static_cast<float>(fps) : 30.f;
    const uint8_t flags = c.u8();
    v.showAltered = flags & 1;
    const auto path = readString(c);
    if (!path) return nullptr;
    v.path = *path;
    const uint32_t tileCount = c.u32();
    if (tileCount > c.left() / 4) return nullptr;
    std::vector<std::shared_ptr<Tile>> tiles;
    std::vector<uint8_t> raw(static_cast<size_t>(kTile) * kTile * static_cast<size_t>(color.format.pixelBytes()));
    for (uint32_t i = 0; i < tileCount; ++i) {
        auto t = std::make_shared<Tile>();
        if (!c.inflateInto(t->px.data(), t->px.size())) return nullptr;
        if (!color.format.plainRgb8()) {
            if (!c.inflateInto(raw.data(), raw.size())) return nullptr;
            auto n = std::make_shared<NativePixels>(color.format);
            unshuffleNative(raw, *n);
            t->native = std::move(n);
        }
        tiles.push_back(std::move(t));
    }
    const auto host = color.format.plainRgb8() ? nullptr : std::make_shared<const DocumentColor>(color);
    const uint32_t frameCount = c.u32();
    if (frameCount > c.left() / 12) return nullptr;
    std::vector<VideoFrame> frames;
    for (uint32_t i = 0; i < frameCount; ++i) {
        auto p = std::make_shared<Plane>();
        p->x = c.i32();
        p->y = c.i32();
        const uint32_t n = c.u32();
        if (!c.ok() || n > c.left() / 12 || std::abs(static_cast<int64_t>(p->x)) > kMaxCoord || std::abs(static_cast<int64_t>(p->y)) > kMaxCoord) return nullptr;
        for (uint32_t k = 0; k < n; ++k) {
            const int tx = c.i32(), ty = c.i32();
            const uint32_t at = c.u32();
            if (at >= tiles.size() || std::abs(static_cast<int64_t>(tx)) > kMaxCoord / kTile || std::abs(static_cast<int64_t>(ty)) > kMaxCoord / kTile) return nullptr;
            p->pixels.setTile(tx, ty, tiles[at]);
        }
        p->pixels.setColor(host);
        frames.push_back(std::move(p));
    }
    const auto ranks = [&](std::vector<VideoFrame>& list) {
        const uint32_t n = c.u32();
        if (!c.ok() || n > c.left() / 4 || n > static_cast<uint32_t>(kMaxTimelineFrames)) return false;
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t at = c.u32();
            if (at >= frames.size()) return false;
            list.push_back(frames[at]);
        }
        return true;
    };
    if (!ranks(v.frames) || v.frames.empty()) return nullptr;
    if ((flags & 2) && !ranks(v.originals.emplace())) return nullptr;
    return c.ok() ? std::make_shared<const VideoData>(std::move(v)) : nullptr;
}

// Les courbes de fusion d'un calque : un morceau trop long, trop court ou hors bornes n'en est pas
std::optional<BlendCurves> readBlendCurves(Reader& c)
{
    BlendCurveSet set;
    set.mode = static_cast<ColorMode>(c.u8());
    const int count = c.u8();
    if (!c.ok() || count < 1 || count > 2 * static_cast<int>(BlendCurveSet::kChannels)) return std::nullopt;
    for (int i = 0; i < count; ++i) {
        const size_t channel = c.u8(), side = c.u8();
        const uint8_t linear = c.u8();
        const uint32_t n = c.u32();
        if (!c.ok() || channel >= BlendCurveSet::kChannels || side > 1 || linear > 1 || n < 2 || n > BlendCurve::kMaxPoints || c.left() < uint64_t{n} * 8) return std::nullopt;
        BlendCurve& curve = set.curves[channel][side];
        if (!curve.points.empty()) return std::nullopt;
        curve.linear = linear != 0;
        curve.points.resize(n);
        for (auto& [in, out] : curve.points) in = std::bit_cast<float>(c.u32()), out = std::bit_cast<float>(c.u32());
    }
    if (!c.ok() || c.left() > 0 || !set.valid()) return std::nullopt;
    return BlendCurves(std::move(set));
}

// La version d'un document est la plus ancienne qui le montre juste
uint32_t versionOf(const Document& doc)
{
    uint32_t version = sharesProperties(doc.layers()) ? 7 : hasBlendCurves(doc) ? 6 : 1;
    for (const Layer& l : doc.layers()) {
        if (l.filterLayer && l.filterLayer->kind > FilterLayer::Kind::Displace) return 8;
        if (hasDynamicMask(l)) version = std::max(version, 5u);
        else if (l.mask && extendedMask(*l.mask)) version = std::max(version, 4u);
        else if (hasDisplaceLink(l) || (l.filterLayer && l.filterLayer->kind == FilterLayer::Kind::Displace)) version = std::max(version, 3u);
        else if (l.filterLayer) version = std::max(version, 2u);
    }
    return version;
}

// Une couche de la carte, octet de poids fort d'abord, les octets de même rang ensemble
template <class T> std::vector<uint8_t> splitBytes(const std::vector<T>& v)
{
    using Bits = std::conditional_t<sizeof(T) == 4, uint32_t, std::conditional_t<sizeof(T) == 2, uint16_t, uint8_t>>;
    std::vector<uint8_t> out(v.size() * sizeof(T));
    for (size_t i = 0; i < v.size(); ++i) {
        const auto bits = static_cast<uint32_t>(std::bit_cast<Bits>(v[i]));
        for (size_t b = 0; b < sizeof(T); ++b) out[b * v.size() + i] = static_cast<uint8_t>(bits >> (8 * (sizeof(T) - 1 - b)));
    }
    return out;
}

template <class T> bool readSplit(Reader& c, std::vector<T>& v, size_t n)
{
    using Bits = std::conditional_t<sizeof(T) == 4, uint32_t, std::conditional_t<sizeof(T) == 2, uint16_t, uint8_t>>;
    std::vector<uint8_t> bytes(n * sizeof(T));
    if (!c.inflateInto(bytes.data(), bytes.size())) return false;
    v.resize(n);
    for (size_t i = 0; i < n; ++i) {
        uint32_t bits = 0;
        for (size_t b = 0; b < sizeof(T); ++b) bits = bits << 8 | bytes[b * n + i];
        v[i] = std::bit_cast<T>(static_cast<Bits>(bits));
    }
    return true;
}

// Le lien d'une Dispersion et sa carte telle qu'elle est ; le calque suivi par son rang dans le fichier plus un
void writeDisplaceLink(Writer& w, const Document& doc, const Displacement& d, bool pending)
{
    const DisplaceLink& link = *d.link;
    const int rank = link.source == DisplaceLink::Source::Layer ? layerIndex(doc, link.layer) + 1 : 0;
    const bool live = link.source == DisplaceLink::Source::Below || rank > 0;
    w.u8(static_cast<uint8_t>(live ? link.source : DisplaceLink::Source::Frozen));
    w.u32(static_cast<uint32_t>(rank));
    for (const int v : {link.frame.x, link.frame.y, link.frame.w, link.frame.h}) w.i32(v);
    w.u8(live && (pending || link.pending) ? 1 : 0);
    const auto map = displacementMap(d);
    const bool valid = map && map->valid();
    w.u8(static_cast<uint8_t>(valid ? map->bits() : 0));
    w.i32(valid ? map->w : 0);
    w.i32(valid ? map->h : 0);
    if (!valid) return;
    const auto planes = [&w](const auto& both) {
        for (const auto& plane : both) {
            const std::vector<uint8_t> bytes = splitBytes(plane);
            w.compressed(bytes.data(), bytes.size());
        }
    };
    if (map->bits() == 8) planes(map->planes);
    else if (map->bits() == 16) planes(map->words);
    else planes(map->floats);
}

// link->layer garde le rang jusqu'à la fin de la lecture
bool readDisplaceLink(Reader& c, Displacement& d)
{
    DisplaceLink link;
    const uint8_t source = c.u8();
    const uint32_t rank = c.u32();
    link.frame.x = c.i32();
    link.frame.y = c.i32();
    link.frame.w = c.i32();
    link.frame.h = c.i32();
    const uint8_t pending = c.u8(), bits = c.u8();
    auto map = std::make_shared<DisplaceMap>();
    map->w = c.i32();
    map->h = c.i32();
    const auto place = [](int v) { return v >= -kMaxCoord && v <= kMaxCoord; };
    if (!c.ok() || source > static_cast<uint8_t>(DisplaceLink::Source::Below) || pending > 1 || link.frame.empty() || !place(link.frame.x) || !place(link.frame.y) ||
        !place(link.frame.w) || !place(link.frame.h)) return false;
    link.source = static_cast<DisplaceLink::Source>(source);
    link.layer = rank;
    link.pending = pending != 0;
    if ((link.source == DisplaceLink::Source::Layer) != (rank != 0) || (link.source == DisplaceLink::Source::Frozen && pending)) return false;
    d.link = std::move(link);
    if (bits == 0) return map->w == 0 && map->h == 0 && c.left() == 0;
    if ((bits != 8 && bits != 16 && bits != 32) || !DisplaceMap::fits(map->w, map->h, DisplaceMap::maxReadPixels)) return false;
    const size_t n = static_cast<size_t>(map->w) * static_cast<size_t>(map->h);
    if (n * (bits / 8) * 2 / 1100 > c.left()) return false; // plus que la compression ne peut réduire : ne rien réserver
    const auto planes = [&](auto& both) { return readSplit(c, both[0], n) && readSplit(c, both[1], n); };
    if (!(bits == 8 ? planes(map->planes) : bits == 16 ? planes(map->words) : planes(map->floats)) || c.left() != 0) return false;
    for (const auto& plane : map->floats)
        if (!std::ranges::all_of(plane, [](float v) { return v >= 0 && v <= 1; })) return false;
    d.map = std::move(map);
    return true;
}

void writeDocument(Writer& w, const Document& source, std::span<const uint8_t> thumbnailPng)
{
    // Les retouches de l'image affichée vont d'abord dans la pile de leur calque vidéo
    Document stored;
    const bool video = std::any_of(source.layers().begin(), source.layers().end(), [](const Layer& l) { return l.video != nullptr; });
    if (video) storeVideo(stored = source);
    const Document& doc = video ? stored : source;
    w.bytes(kMagic, 8);
    w.u32(versionOf(doc));
    const std::vector<int> stale = staleDisplaceLinks(doc); // une copie de secours prise avant leur calcul
    const StaleMasks staleMasks = staleDynamicMasks(doc);

    uint64_t c = w.beginChunk("HEAD");
    w.u32(static_cast<uint32_t>(doc.width()));
    w.u32(static_cast<uint32_t>(doc.height()));
    w.u32(static_cast<uint32_t>(doc.layerCount()));
    w.i32(doc.active());
    w.u32(kTile);
    w.u32(8);
    w.u32(static_cast<uint32_t>(std::lround(doc.resolution * 1000))); // ajoutée en fin : ignorée par les anciennes versions
    if (!doc.hasActive() && doc.layerCount()) w.u8(1); // aucune cible, garder l’indice comme repère
    w.endChunk(c);
    if (!thumbnailPng.empty()) {
        c = w.beginChunk("THMB");
        w.bytes(thumbnailPng.data(), thumbnailPng.size());
        w.endChunk(c);
    }
    if (doc.pixelAspect != Document::PixelAspect{} && Document::PixelAspect::valid(doc.pixelAspect.ratio)) {
        c = w.beginChunk("PASP");
        w.f64(doc.pixelAspect.ratio);
        writeString(w, doc.pixelAspect.name);
        w.endChunk(c);
    }
    if (doc.sourceJpegQuality >= 1 && doc.sourceJpegQuality <= 100) {
        c = w.beginChunk("JPGQ");
        w.u8(static_cast<uint8_t>(doc.sourceJpegQuality));
        w.endChunk(c);
    }
    if (!(doc.color == DocumentColor{})) { // une ancienne version ignore le bloc : elle lit l'image 8 bits
        c = w.beginChunk("COLR");
        writeColor(w, doc.color);
        w.endChunk(c);
    }

    const bool shares = sharesProperties(doc.layers());
    for (const Layer& l : doc.layers()) {
        const bool isStale = std::ranges::find(stale, static_cast<int>(&l - doc.layers().data())) != stale.end();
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
        writePixelTiles(w, l.pixels, keys, true, nullptr);
        w.u8(l.locks); // ajoutés en fin de bloc : une version plus ancienne les ignore
        w.u8(static_cast<uint8_t>((l.group ? 1 : 0) | (l.expanded ? 2 : 0) | (l.background ? 4 : 0) | (l.clipped ? 8 : 0) | (l.frame ? 16 : 0) | (l.selected ? 32 : 0)));
        w.u32(static_cast<uint32_t>(l.depth));
        w.u8(l.fillOpacity);
        w.u8(l.color);
        w.u32(l.link);
        w.endChunk(c);
        if (shares && l.shared) {
            c = w.beginChunk("LPRP");
            w.u32(l.shared.group);
            w.u32(l.shared.parts);
            w.endChunk(c);
        }
        // Valeurs exactes des tuiles du calque qui précède (document 16 ou 32 bits, CMJN, Lab, gris)
        if (!doc.color.format.plainRgb8() && !keys.empty()) {
            c = w.beginChunk("LNAT");
            w.u32(static_cast<uint32_t>(keys.size()));
            writePixelTiles(w, l.pixels, keys, false, &doc.color);
            w.endChunk(c);
        }

        if (isVideo(l)) writeVideo(w, *l.video, doc.color);

        // Masque de fusion du calque qui précède : une seule couche (le gris), tuiles compressées
        if (l.mask) {
            const LayerMask& m = *l.mask;
            c = w.beginChunk("LMSK");
            writeLayerMask(w, m);
            w.endChunk(c);
            writeCoverageTiles(w, "LMNT", m.pixels, doc.color.format.sample);
            // Masques composés : le rôle du premier masque et le nombre des suivants, puis chacun avec ses valeurs exactes
            if (extendedMask(m)) {
                c = w.beginChunk("LMCB");
                writeMaskRole(w, m);
                w.u32(static_cast<uint32_t>(m.more.size()));
                w.endChunk(c);
                for (const LayerMask& next : m.more) {
                    c = w.beginChunk("LMSX");
                    writeMaskRole(w, next);
                    writeLayerMask(w, next);
                    w.endChunk(c);
                    writeCoverageTiles(w, "LMNX", next.pixels, doc.color.format.sample);
                }
            }
            for (int k = 0; k < m.count(); ++k) {
                const auto& d = m.at(k).dynamic;
                if (!d) continue;
                // Relu sans être adopté (adoptDynamicMasks), un masque garde ce que disait son fichier
                const bool late = d->seen && std::ranges::find(staleMasks.which, std::pair(static_cast<int>(&l - doc.layers().data()), k)) != staleMasks.which.end();
                c = w.beginChunk("LMDY");
                writeDynamicMask(w, k, *d, d->pending || late);
                w.endChunk(c);
            }
        }
        // Masque vectoriel du calque qui précède (forme d'un calque de forme)
        if (l.vmask) {
            c = w.beginChunk("LVMK");
            w.u8(static_cast<uint8_t>((l.vmask->inverted ? 1 : 0) | (l.vmask->enabled ? 2 : 0) | (l.vmask->linked ? 4 : 0) | (l.shape ? 8 : 0) | (l.shape && l.alignEdges ? 16 : 0)));
            writePath(w, l.vmask->path);
            // Densité et contour progressif, à la fin : une ancienne version les ignore
            w.f64(l.vmask->density);
            w.f64(l.vmask->feather);
            // Forme dynamique, à la fin aussi : genre (1 rectangle, 2 ellipse, 3 triangle, 4 polygone, 5 trait), cadre,
            // rayons, rayon des sommets, côtés, rapport de l'étoile, cadre rempli, extrémités, épaisseur, pointes
            if (const LiveShape* live = liveShape(*l.vmask)) {
                w.u8(static_cast<uint8_t>(static_cast<int>(live->kind) + 1));
                for (double v : live->rect) w.f64(v);
                for (double v : live->radii) w.f64(v);
                w.f64(live->cornerRadius);
                w.u32(static_cast<uint32_t>(live->sides));
                w.f64(live->starRatio);
                w.u8(live->fillsBox ? 1 : 0);
                for (double v : live->from) w.f64(v);
                for (double v : live->to) w.f64(v);
                w.f64(live->weight);
                w.u8(static_cast<uint8_t>((live->arrowStart ? 1 : 0) | (live->arrowEnd ? 2 : 0)));
                w.f64(live->arrowWidth);
                w.f64(live->arrowLength);
                w.f64(live->arrowConcavity);
            }
            w.endChunk(c);
        }
        // Texte du calque qui précède (calque de texte : ses pixels sont son rendu)
        if (l.text) {
            c = w.beginChunk("LTXT");
            const std::vector<uint8_t> bytes = encodeText(*l.text);
            w.bytes(bytes.data(), bytes.size());
            w.endChunk(c);
        }
        // Contenu du calque qui précède (calque de remplissage)
        if (l.fill) {
            c = w.beginChunk("LFIL");
            const std::vector<uint8_t> bytes = encodeFill(*l.fill);
            w.bytes(bytes.data(), bytes.size());
            w.endChunk(c);
        }
        // Pixels rendus de ce remplissage (Layer::FillRendering) : une version antérieure ignore le bloc et le calcule
        if (l.showsFillRendering()) {
            const Plane& p = l.fillRendering->pixels;
            std::vector<uint64_t> tiles;
            for (const auto& [k, t] : p.pixels.tiles()) tiles.push_back(k);
            std::sort(tiles.begin(), tiles.end());
            c = w.beginChunk("LFRN");
            w.i32(p.x);
            w.i32(p.y);
            w.u32(static_cast<uint32_t>(tiles.size()));
            writePixelTiles(w, p.pixels, tiles, true, doc.color.format.plainRgb8() ? nullptr : &doc.color);
            w.endChunk(c);
        }
        // Contour du calque de forme qui précède
        if (l.stroke) {
            c = w.beginChunk("LSTK");
            const std::vector<uint8_t> bytes = encodeStroke(*l.stroke);
            w.bytes(bytes.data(), bytes.size());
            w.endChunk(c);
        }
        // Plan de travail du groupe qui précède : rectangle, fond, couleur « Autre »
        if (l.artboard) {
            c = w.beginChunk("LART");
            w.i32(l.artboard->rect.x);
            w.i32(l.artboard->rect.y);
            w.i32(l.artboard->rect.w);
            w.i32(l.artboard->rect.h);
            w.u8(static_cast<uint8_t>(l.artboard->background));
            w.u8(l.artboard->color.r);
            w.u8(l.artboard->color.g);
            w.u8(l.artboard->color.b);
            w.u8(l.artboard->color.a);
            if (l.artboard->color.light) writeLight(w, *l.artboard->color.light); // à la fin : ignoré par une ancienne version
            w.endChunk(c);
        }
        // Style du calque qui précède (une ancienne version ignore le bloc)
        if (l.style) {
            c = w.beginChunk("LSTY");
            const std::vector<uint8_t> bytes = encodeStyle(*l.style);
            w.bytes(bytes.data(), bytes.size());
            w.endChunk(c);
        }
        // Options de fusion avancées (couches, Fusion si, masquage, options de groupe)
        AdvancedBlending plain = l.advanced;
        plain.curves = {}; // dans leur propre morceau
        if (!plain.isDefault()) {
            c = w.beginChunk("LADV");
            const AdvancedBlending& a = l.advanced;
            w.u8(a.excluded);
            const auto range = [&](const std::array<BlendRange, 2>& pair) {
                for (const BlendRange& r : pair)
                    for (uint8_t v : {r.black[0], r.black[1], r.white[0], r.white[1]}) w.u8(v);
            };
            for (size_t i = 0; i < 4; ++i) range(a.blendIf[i]);
            w.u8(a.knockout);
            w.u8(static_cast<uint8_t>((a.blendInterior ? 1 : 0) | (a.blendClipped ? 2 : 0) | (a.transparencyShapes ? 4 : 0) | (a.maskHidesEffects ? 8 : 0) |
                                      (a.vmaskHidesEffects ? 16 : 0)));
            range(a.blendIf[4]); // Noir, à la fin : une ancienne version l'ignore
            w.endChunk(c);
        }
        // Plages de fusion par courbes (version 6) : la famille de modes, le nombre de courbes, puis chacune
        if (l.advanced.curves) {
            c = w.beginChunk("LBCV");
            const BlendCurveSet& set = l.advanced.curves.set();
            uint8_t count = 0;
            for (const auto& pair : set.curves)
                for (const BlendCurve& curve : pair) count += !curve.points.empty();
            w.u8(static_cast<uint8_t>(set.mode));
            w.u8(count);
            for (size_t k = 0; k < set.curves.size(); ++k)
                for (size_t side = 0; side < 2; ++side) {
                    const BlendCurve& curve = set.curves[k][side];
                    if (curve.points.empty()) continue;
                    w.u8(static_cast<uint8_t>(k));
                    w.u8(static_cast<uint8_t>(side));
                    w.u8(curve.linear ? 1 : 0);
                    w.u32(static_cast<uint32_t>(curve.points.size()));
                    for (const auto& [in, out] : curve.points) w.u32(std::bit_cast<uint32_t>(in)), w.u32(std::bit_cast<uint32_t>(out));
                }
            w.endChunk(c);
        }
        // Objet dynamique du calque qui précède : placement, puis le contenu (un document Imagine complet), écrit une
        // seule fois pour les occurrences qui le partagent
        if (l.smart) {
            const SmartObject& sm = *l.smart;
            c = w.beginChunk("LSMO");
            w.u64(sm.contentsId);
            w.u32(static_cast<uint32_t>(sm.fileName.size()));
            w.bytes(sm.fileName.data(), sm.fileName.size());
            w.u32(static_cast<uint32_t>(sm.linkedPath.size()));
            w.bytes(sm.linkedPath.data(), sm.linkedPath.size());
            // Les anciens lecteurs ramènent 255 à Bicubique, le rendu par défaut.
            w.u8(sm.method ? static_cast<uint8_t>(*sm.method) : 255);
            w.u8(sm.stackMode ? static_cast<uint8_t>(static_cast<int>(*sm.stackMode) + 1) : 0);
            w.i32(sm.originX);
            w.i32(sm.originY);
            w.u32(static_cast<uint32_t>(sm.steps.size()));
            for (const auto& step : sm.steps) {
                if (const auto* h = std::get_if<Homography>(&step)) {
                    w.u8(0);
                    for (double v : h->m) w.f64(v);
                } else {
                    const Warp& wp = std::get<Warp>(step);
                    w.u8(1);
                    w.u8(static_cast<uint8_t>(wp.style));
                    w.f64(wp.bend);
                    w.f64(wp.hDistort);
                    w.f64(wp.vDistort);
                    w.u8(wp.vertical ? 1 : 0);
                    for (double v : wp.bounds) w.f64(v);
                    w.u8(wp.mesh ? 1 : 0);
                    if (wp.mesh) {
                        for (const std::vector<double>* list : {&wp.mesh->us, &wp.mesh->vs}) {
                            w.u32(static_cast<uint32_t>(list->size()));
                            for (double v : *list) w.f64(v);
                        }
                        w.u32(static_cast<uint32_t>(wp.mesh->points.size()));
                        for (const P2& pt : wp.mesh->points) {
                            w.f64(pt[0]);
                            w.f64(pt[1]);
                        }
                    }
                }
            }
            bool written = false;
            for (const Layer& o : doc.layers()) {
                if (&o == &l) break;
                written = written || (o.smart && o.smart->contentsId == sm.contentsId && o.smart->contents == sm.contents);
            }
            w.u8(written || !sm.contents ? 1 : 0);
            if (!written && sm.contents) {
                const uint64_t size = w.beginSize();
                writeDocument(w, *sm.contents, {});
                w.endSize(size);
            }
            w.u64(static_cast<uint64_t>(sm.linkedStamp.milliseconds));
            if (!sm.linkedPath.empty() && sm.linkedStamp.size >= 0) {
                w.u64(static_cast<uint64_t>(sm.linkedStamp.size));
                w.u32(sm.linkedStamp.nanosecondsWithinMs);
            }
            if (sm.pendingLink) w.u8(1);
            w.endChunk(c);
            // Points d'angle de ses déformations (une ancienne version ignore le bloc : ils y sont lisses)
            for (uint32_t k = 0; k < sm.steps.size(); ++k) {
                const auto* wp = std::get_if<Warp>(&sm.steps[k]);
                if (!wp || wp->corners.empty()) continue;
                c = w.beginChunk("LSWC");
                w.u32(k);
                w.u32(static_cast<uint32_t>(wp->corners.size()));
                for (const P2& at : wp->corners) w.f64(at[0]), w.f64(at[1]);
                w.endChunk(c);
            }
            // La première occurrence porte les octets d’origine. Un ancien lecteur garde le rendu LSMO.
            if (!written && sm.raw && sm.raw->bytes) {
                c = w.beginChunk("LSRW");
                w.u8(static_cast<uint8_t>(sm.raw->method));
                writeString(w, sm.raw->name);
                writeString(w, crEncode(sm.raw->settings));
                const auto& r = sm.raw->crop;
                for (double v : {r.left, r.top, r.right, r.bottom, r.angle}) w.f64(v);
                w.bytes(sm.raw->bytes->data(), sm.raw->bytes->size());
                w.endChunk(c);
            }
            // Filtres dynamiques de l'objet qui précède, puis son masque filtrant
            if (!sm.filters.empty()) {
                c = w.beginChunk("LSFI");
                w.u8(sm.filtersEnabled ? 1 : 0);
                w.i32(sm.filterCanvas.x);
                w.i32(sm.filterCanvas.y);
                w.i32(sm.filterCanvas.w);
                w.i32(sm.filterCanvas.h);
                w.u32(static_cast<uint32_t>(sm.filters.size()));
                for (const SmartFilter& f : sm.filters) {
                    writeString(w, f.command);
                    writeString(w, f.name);
                    w.u32(static_cast<uint32_t>(f.values.size()));
                    for (const std::string& v : f.values) writeString(w, v);
                    w.u8(static_cast<uint8_t>(f.blend));
                    w.u8(f.opacity);
                    w.u8(f.visible ? 1 : 0);
                }
                w.endChunk(c);
                // Les cartes de Dispersion restent binaires et comprimées, hors des champs de la boîte.
                // Une ancienne version ignore ce bloc et affiche les pixels déjà calculés de l’objet.
                for (uint32_t k = 0; k < sm.filters.size(); ++k) {
                    const auto& d = sm.filters[k].displacement;
                    if (d && d->link) {
                        c = w.beginChunk("LSFL");
                        w.u32(k);
                        w.i32(d->horizontal);
                        w.i32(d->vertical);
                        w.u8(d->stretch ? 1 : 0);
                        w.u8(d->wrap ? 1 : 0);
                        writeDisplaceLink(w, doc, *d, isStale);
                        w.endChunk(c);
                        continue;
                    }
                    if (!d || !d->map || !d->map->valid()) continue;
                    c = w.beginChunk("LSFD");
                    w.u32(k);
                    w.i32(d->horizontal);
                    w.i32(d->vertical);
                    w.u8(d->stretch ? 1 : 0);
                    w.u8(d->wrap ? 1 : 0);
                    w.i32(d->map->w);
                    w.i32(d->map->h);
                    for (const auto& plane : d->map->planes) w.compressed(plane.data(), plane.size());
                    w.endChunk(c);
                }
                // Maquettes de ces filtres (une ancienne version ignore le bloc) : le fond et la carte de profondeur
                // par leur rang dans le fichier plus un (0 : aucun)
                const auto rankOf = [&doc](uint64_t uid) -> uint32_t {
                    for (int k = 0; k < doc.layerCount(); ++k)
                        if (uid && doc.layer(k).uid == uid) return static_cast<uint32_t>(k + 1);
                    return 0;
                };
                uint32_t mockups = 0;
                for (const SmartFilter& f : sm.filters) mockups += f.mockup ? 1 : 0;
                if (mockups) {
                    c = w.beginChunk("LSMK");
                    w.u32(mockups);
                    for (size_t k = 0; k < sm.filters.size(); ++k) {
                        const Mockup* m = sm.filters[k].mockup.get();
                        if (!m) continue;
                        w.u32(static_cast<uint32_t>(k));
                        const MockupSettings& st = m->settings;
                        for (float v : {st.depth, st.lighting, st.texture, st.accent, st.normals, st.segmentation, st.colorMask, st.tolerance}) w.f64(v);
                        for (uint8_t v : st.maskColor) w.u8(v);
                        w.f64(m->scaleX);
                        w.f64(m->scaleY);
                        w.u32(rankOf(m->base));
                        w.u32(rankOf(m->depthLayer));
                        for (int v : {m->frame.x, m->frame.y, m->frame.w, m->frame.h}) w.i32(v);
                        w.u32(static_cast<uint32_t>(m->mapW));
                        w.u32(static_cast<uint32_t>(m->mapH));
                        w.bytes(m->mapX.data(), m->mapX.size());
                        w.bytes(m->mapY.data(), m->mapY.size());
                        w.u32(static_cast<uint32_t>(m->segment.size()));
                        w.bytes(m->segment.data(), m->segment.size());
                        w.u8(m->pending ? 1 : 0);
                    }
                    w.endChunk(c);
                }
            }
            if (sm.filterMask) {
                c = w.beginChunk("LSFM");
                writeLayerMask(w, *sm.filterMask);
                w.endChunk(c);
                writeCoverageTiles(w, "LSFN", sm.filterMask->pixels, doc.color.format.sample);
            }
        }
        if (l.filterLayer) {
            c = w.beginChunk("LFTR");
            w.u8(static_cast<uint8_t>(l.filterLayer->kind));
            for (float v : l.filterLayer->params) w.f64(v);
            w.u32(l.filterLayer->seed);
            w.endChunk(c);
            if (l.filterLayer->displacement) {
                c = w.beginChunk("LFDM");
                writeDisplaceLink(w, doc, *l.filterLayer->displacement, isStale);
                w.endChunk(c);
            }
            if (l.filterLayer->remove != SharpenBlur::Gaussian) {
                c = w.beginChunk("LSRM");
                w.u8(static_cast<uint8_t>(l.filterLayer->remove));
                w.i32(l.filterLayer->angle);
                w.endChunk(c);
            }
            if (l.filterLayer->tones != SharpenTones{}) {
                // LFTR garde sa taille pour les lecteurs qui ignorent l’estompage.
                c = w.beginChunk("LSTN");
                for (const auto& t : l.filterLayer->tones) {
                    w.u8(static_cast<uint8_t>(t.fade));
                    w.u8(static_cast<uint8_t>(t.width));
                    w.u8(static_cast<uint8_t>(t.radius));
                }
                w.endChunk(c);
            }
        }
        // Réglage du calque qui précède (calque de réglage)
        if (l.adjustment) {
            c = w.beginChunk("LADJ");
            const std::vector<uint8_t> bytes = encodeAdjustment(*l.adjustment);
            w.bytes(bytes.data(), bytes.size());
            w.endChunk(c);
        }
        if (l.psd) writePsdLayer(w, l);
    }
    if (doc.psd) writePsdData(w, *doc.psd);
    if (doc.timeline) {
        const Timeline& t = *doc.timeline;
        c = w.beginChunk("TIML");
        w.f64(t.fps);
        for (const int n : {t.duration, t.current, t.workStart, t.workEnd}) w.u32(static_cast<uint32_t>(n));
        w.endChunk(c);
    }

    if (doc.hasSelection()) {
        const Mask& m = doc.selection();
        c = w.beginChunk("SELE");
        writeMask(w, m);
        w.endChunk(c);
    }
    // Couleurs indexées : l'entrée de chaque pixel (une ancienne version ignore le bloc et prend la plus proche)
    if (doc.color.table && doc.color.indices && doc.color.indices->extent() == doc.bounds()) {
        c = w.beginChunk("CIDX");
        writeMask(w, *doc.color.indices);
        w.endChunk(c);
    }

    // Groupes de l'outil Comptage (une ancienne version ignore le bloc)
    if (!doc.countGroups.empty()) {
        c = w.beginChunk("CNTG");
        w.u32(static_cast<uint32_t>(doc.countGroups.size()));
        w.u32(static_cast<uint32_t>(doc.activeCountGroup));
        for (const CountGroup& g : doc.countGroups) {
            w.u32(static_cast<uint32_t>(g.name.size()));
            w.bytes(g.name.data(), g.name.size());
            w.u8(g.color.r);
            w.u8(g.color.g);
            w.u8(g.color.b);
            w.u8(static_cast<uint8_t>(g.markerSize));
            w.u8(static_cast<uint8_t>(g.labelSize));
            w.u8(g.visible ? 1 : 0);
            w.u32(static_cast<uint32_t>(g.points.size()));
            for (const PointF& p : g.points) {
                uint32_t bx, by;
                std::memcpy(&bx, &p.x, 4);
                std::memcpy(&by, &p.y, 4);
                w.u32(bx);
                w.u32(by);
            }
        }
        // Couleurs aux valeurs d'un document 32 bits, à la fin : une ancienne version les ignore
        if (std::any_of(doc.countGroups.begin(), doc.countGroups.end(), [](const CountGroup& g) { return g.color.light.has_value(); }))
            for (const CountGroup& g : doc.countGroups) {
                w.u8(g.color.light ? 1 : 0);
                if (g.color.light) writeLight(w, *g.color.light);
            }
        w.endChunk(c);
    }

    // Tracés (une ancienne version ignore le bloc) : nom, tracé de travail, règle, puis les sous-tracés et leurs points
    if (!doc.paths.empty()) {
        c = w.beginChunk("PATH");
        w.u32(static_cast<uint32_t>(doc.paths.size()));
        w.i32(doc.activePath);
        for (const NamedPath& np : doc.paths) {
            w.u32(static_cast<uint32_t>(np.name.size()));
            w.bytes(np.name.data(), np.name.size());
            w.u8(np.work ? 1 : 0);
            writePath(w, np.path);
        }
        w.endChunk(c);
        // Tracé de détourage (une ancienne version ignore le bloc) : son rang, puis sa flèche en 16.16
        for (size_t i = 0; i < doc.paths.size(); ++i)
            if (doc.paths[i].clipping && !doc.paths[i].work) {
                c = w.beginChunk("CLIP");
                w.u32(static_cast<uint32_t>(i));
                w.u32(static_cast<uint32_t>(std::clamp(doc.paths[i].flatness, 0.0, 100.0) * 65536));
                w.endChunk(c);
                break;
            }
        // Tracés de symétrie (une ancienne version ignore le bloc) : leur rang, leur symétrie droite (255 : le tracé
        // lui-même), leur nombre de segments (-1 : celui des sous-tracés) et la symétrie en vigueur
        const auto symmetric = std::ranges::count_if(doc.paths, [](const NamedPath& p) { return p.symmetry.has_value(); });
        if (symmetric) {
            c = w.beginChunk("PSYM");
            w.u32(static_cast<uint32_t>(symmetric));
            for (size_t i = 0; i < doc.paths.size(); ++i) {
                const auto& s = doc.paths[i].symmetry;
                if (!s) continue;
                w.u32(static_cast<uint32_t>(i));
                w.u8(s->preset ? static_cast<uint8_t>(*s->preset) : 255);
                w.i32(s->count.value_or(-1));
                w.u8(s->active ? 1 : 0);
            }
            w.endChunk(c);
        }
    }

    // Éclairage global des styles de calque
    if (doc.light.angle != GlobalLight{}.angle || doc.light.altitude != GlobalLight{}.altitude) {
        c = w.beginChunk("LGHT");
        const std::vector<uint8_t> bytes = encodeLight(doc.light);
        w.bytes(bytes.data(), bytes.size());
        w.endChunk(c);
    }
    // Couches alpha : nom, couleur et opacité de la surimpression, drapeaux, puis le gris par tuiles compressées
    for (const AlphaChannel& ch : doc.channels) {
        c = w.beginChunk("ACHN");
        w.u32(static_cast<uint32_t>(ch.name.size()));
        w.bytes(reinterpret_cast<const uint8_t*>(ch.name.data()), ch.name.size());
        for (float v : ch.color) w.u8(static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255)));
        w.u8(static_cast<uint8_t>(std::lround(std::clamp(ch.opacity, 0.f, 1.f) * 100)));
        w.u8(static_cast<uint8_t>((ch.selectedAreas ? 1 : 0) | (ch.visible ? 2 : 0) | (ch.quickMask ? 4 : 0) | (ch.fromNothing ? 8 : 0) | (ch.spot ? 16 : 0)));
        w.u8(ch.plane.outside());
        std::vector<uint64_t> keys;
        for (const auto& [k, t] : ch.plane.pixels.tiles()) keys.push_back(k);
        std::sort(keys.begin(), keys.end());
        w.u32(static_cast<uint32_t>(keys.size()));
        writeGrayTiles(w, ch.plane.pixels, keys);
        w.endChunk(c);
        writeCoverageTiles(w, "ACNT", ch.plane.pixels, doc.color.format.sample);
    }
    // Compositions de calques (une ancienne version ignore le bloc) : les calques par leur rang dans le fichier ;
    // un calque supprimé depuis n'est pas écrit
    if (!doc.comps.list.empty() || doc.comps.lastState) {
        c = w.beginChunk("LCMP");
        const auto str = [&](const std::string& t) {
            w.u32(static_cast<uint32_t>(t.size()));
            w.bytes(t.data(), t.size());
        };
        const auto comp = [&](const LayerComp& k) {
            w.u32(k.id);
            str(k.name);
            str(k.comment);
            w.u8(static_cast<uint8_t>((k.visibility ? 1 : 0) | (k.position ? 2 : 0) | (k.appearance ? 4 : 0)));
            std::vector<std::pair<int, const CompLayerState*>> kept;
            for (const CompLayerState& st : k.states)
                for (int i = 0; i < doc.layerCount(); ++i)
                    if (doc.layer(i).uid == st.layer) kept.push_back({i, &st});
            w.u32(static_cast<uint32_t>(kept.size()));
            for (const auto& [i, st] : kept) {
                w.u32(static_cast<uint32_t>(i));
                w.u8(static_cast<uint8_t>((st->visible ? 1 : 0) | (st->visible.value_or(false) ? 2 : 0) | (st->position ? 4 : 0) |
                                          (st->appearance ? 8 : 0) | (st->appearance && st->appearance->style ? 16 : 0)));
                w.i32(st->position ? st->position->first : 0);
                w.i32(st->position ? st->position->second : 0);
                if (st->appearance) {
                    const char* key = "norm";
                    for (const BlendKey& b : kBlendKeys)
                        if (b.mode == st->appearance->blend) key = b.key;
                    w.bytes(key, 4);
                    w.u8(st->appearance->opacity);
                    w.u8(st->appearance->fillOpacity);
                    if (st->appearance->style) {
                        const std::vector<uint8_t> bytes = encodeStyle(*st->appearance->style);
                        w.u32(static_cast<uint32_t>(bytes.size()));
                        w.bytes(bytes.data(), bytes.size());
                    }
                }
            }
        };
        w.u32(static_cast<uint32_t>(doc.comps.list.size()));
        for (const LayerComp& k : doc.comps.list) comp(k);
        w.u32(doc.comps.lastApplied);
        w.u8(doc.comps.lastState ? 1 : 0);
        if (doc.comps.lastState) comp(*doc.comps.lastState);
        w.endChunk(c);
    }
    // Variables et ensembles de données (une ancienne version ignore le bloc) : les calques par leur rang dans le
    // fichier ; la variable d'un calque supprimé depuis n'est pas écrite
    if (!doc.variables.empty()) {
        c = w.beginChunk("VARS");
        const auto str = [&](const std::string& t) {
            w.u32(static_cast<uint32_t>(t.size()));
            w.bytes(t.data(), t.size());
        };
        std::vector<std::pair<const VariableDef*, int>> defs;
        for (const VariableDef& d : doc.variables.defs)
            for (int i = 0; i < doc.layerCount(); ++i)
                if (doc.layer(i).uid == d.layer) defs.emplace_back(&d, i);
        w.u32(static_cast<uint32_t>(defs.size()));
        for (const auto& [d, rank] : defs) {
            str(d->name);
            w.u32(static_cast<uint32_t>(rank));
            w.u8(static_cast<uint8_t>(d->kind));
            w.u8(static_cast<uint8_t>(d->method));
            w.u8(d->align);
            w.u8(d->clip ? 1 : 0);
        }
        w.u32(static_cast<uint32_t>(doc.variables.dataSets.size()));
        for (const DataSet& set : doc.variables.dataSets) {
            str(set.name);
            w.u32(static_cast<uint32_t>(set.values.size()));
            for (const DataValue& v : set.values) {
                str(v.variable);
                w.u8(static_cast<uint8_t>(v.kind));
                w.u8(v.visible ? 1 : 0);
                str(v.text);
            }
        }
        w.u32(static_cast<uint32_t>(doc.variables.active + 1));
        w.endChunk(c);
    }
    // Styles de caractères et de paragraphes (une ancienne version ignore le bloc)
    if (!doc.textStyles.empty()) {
        c = w.beginChunk("TSTY");
        const std::vector<uint8_t> bytes = encodeTextStyles(doc.textStyles);
        w.bytes(bytes.data(), bytes.size());
        w.endChunk(c);
    }
    // Repères (une ancienne version ignore le bloc) : orientation, position (double), couleur propre
    if (!doc.guides.empty()) {
        c = w.beginChunk("GUID");
        w.u32(static_cast<uint32_t>(doc.guides.size()));
        for (const Guide& g : doc.guides) {
            w.u8(g.vertical ? 1 : 0);
            uint64_t bits;
            std::memcpy(&bits, &g.position, 8);
            w.u32(static_cast<uint32_t>(bits & 0xffffffffu));
            w.u32(static_cast<uint32_t>(bits >> 32));
            w.u8(g.color ? 1 : 0);
            const Rgba8 col = g.color.value_or(Rgba8{0, 0, 0, 255});
            w.u8(col.r);
            w.u8(col.g);
            w.u8(col.b);
        }
        w.endChunk(c);
    }

    // Tranches (une ancienne version ignore le bloc) : identifiant, origine, calque suivi, type, rectangle, textes
    if (!doc.slices.empty()) {
        c = w.beginChunk("SLIC");
        w.u32(static_cast<uint32_t>(doc.slices.size()));
        for (const Slice& sl : doc.slices) {
            w.u32(sl.id);
            w.u8(static_cast<uint8_t>(sl.origin));
            w.u8(static_cast<uint8_t>(sl.kind));
            w.u32(static_cast<uint32_t>(sl.layerUid & 0xffffffffu));
            w.u32(static_cast<uint32_t>(sl.layerUid >> 32));
            w.i32(sl.rect.x);
            w.i32(sl.rect.y);
            w.i32(sl.rect.w);
            w.i32(sl.rect.h);
            for (const std::string* t : {&sl.name, &sl.url, &sl.target, &sl.message, &sl.alt, &sl.cellText}) {
                w.u32(static_cast<uint32_t>(t->size()));
                w.bytes(t->data(), t->size());
            }
            w.u8(sl.cellHtml ? 1 : 0);
            w.u8(sl.hAlign);
            w.u8(sl.vAlign);
            w.u8(sl.backgroundKind);
            for (const uint8_t v : {sl.background.r, sl.background.g, sl.background.b, sl.background.a}) w.u8(v);
        }
        w.endChunk(c);
    }

    // Informations sur le fichier (une ancienne version ignore le bloc)
    if (!doc.scale.isDefault()) { // échelle de mesure
        c = w.beginChunk("MSCL");
        w.f64(doc.scale.pixelLength);
        w.f64(doc.scale.logicalLength);
        w.u32(static_cast<uint32_t>(doc.scale.units.size()));
        w.bytes(doc.scale.units.data(), doc.scale.units.size());
        w.endChunk(c);
    }
    // Ligne de l'outil Règle
    if (doc.ruler) {
        c = w.beginChunk("RULR");
        const Document::RulerLine& r = *doc.ruler;
        for (double v : {r.x1, r.y1, r.x2, r.y2, r.px, r.py}) w.f64(v);
        w.u8(r.protractor ? 1 : 0);
        w.endChunk(c);
    }
    // Points d'échantillonnage de couleur (comme les PSD de Photoshop)
    if (!doc.samplers.empty()) {
        c = w.beginChunk("SMPL");
        w.u32(static_cast<uint32_t>(doc.samplers.size()));
        for (const auto& p : doc.samplers) {
            w.i32(p[0]);
            w.i32(p[1]);
            w.u8(static_cast<uint8_t>(p[2]));
        }
        w.endChunk(c);
    }
    // Options d'affichage du masque de fusion, si elles ne sont pas celles par défaut (rouge à 50 %)
    if (doc.maskOverlayColor != std::array<uint8_t, 3>{255, 0, 0} || doc.maskOverlayOpacity != 50) {
        c = w.beginChunk("MOVL");
        for (uint8_t v : doc.maskOverlayColor) w.u8(v);
        w.u8(doc.maskOverlayOpacity);
        w.endChunk(c);
    }
    if (!doc.info.empty()) {
        c = w.beginChunk("INFO");
        const Document::FileInfo& f = doc.info;
        for (const std::string* t : {&f.title, &f.author, &f.authorTitle, &f.description, &f.keywords, &f.copyright, &f.copyrightUrl}) {
            w.u32(static_cast<uint32_t>(t->size()));
            w.bytes(t->data(), t->size());
        }
        w.u8(static_cast<uint8_t>(f.copyrightStatus));
        w.endChunk(c);
    }
    if (doc.gps != GpsRows{}) { // une ancienne version ignore le bloc
        c = w.beginChunk("GPSD");
        w.u32(static_cast<uint32_t>(doc.gps.size()));
        for (const std::string& t : doc.gps) {
            w.u32(static_cast<uint32_t>(t.size()));
            w.bytes(t.data(), t.size());
        }
        w.endChunk(c);
    }
    if (doc.camera != CameraRows{}) {
        c = w.beginChunk("CAMR");
        w.u32(static_cast<uint32_t>(doc.camera.size()));
        for (const std::string& t : doc.camera) {
            w.u32(static_cast<uint32_t>(t.size()));
            w.bytes(t.data(), t.size());
        }
        w.endChunk(c);
    }
    if (!doc.xmp.empty() && (!doc.psd || doc.psd->xmp != doc.xmp)) { // celui d'un PSD est déjà dans son bloc
        c = w.beginChunk("XMPP");
        w.bytes(doc.xmp.data(), doc.xmp.size());
        w.endChunk(c);
    }
    if (!doc.textMetadata.empty()) {
        c = w.beginChunk("META");
        w.u32(static_cast<uint32_t>(doc.textMetadata.size()));
        for (const auto& [key, value] : doc.textMetadata)
            for (const std::string* t : {&key, &value}) {
                w.u32(static_cast<uint32_t>(t->size()));
                w.bytes(t->data(), t->size());
            }
        w.endChunk(c);
    }
    // Annotations (une ancienne version ignore le bloc)
    if (!doc.notes.empty()) {
        c = w.beginChunk("NOTE");
        w.u32(static_cast<uint32_t>(doc.notes.size()));
        for (const Note& n : doc.notes) {
            for (const std::string* t : {&n.author, &n.text}) {
                w.u32(static_cast<uint32_t>(t->size()));
                w.bytes(t->data(), t->size());
            }
            w.u8(n.color.r);
            w.u8(n.color.g);
            w.u8(n.color.b);
            uint32_t bx, by;
            std::memcpy(&bx, &n.position.x, 4);
            std::memcpy(&by, &n.position.y, 4);
            w.u32(bx);
            w.u32(by);
        }
        w.endChunk(c);
    }

    w.endChunk(w.beginChunk("END "));
}

bool readDocument(Reader r, Document& doc, std::string& error)
{
    const auto fail = [&error](std::string why) {
        error = std::move(why);
        return false;
    };
    const uint8_t* magic = r.take(8);
    if (!magic || std::memcmp(magic, kMagic, 8) != 0) return fail(img::translate("core", "Ce n'est pas un fichier Imagine."));
    const uint32_t version = r.u32();
    if (version > kVersion) return fail(img::translate("core", "Ce fichier vient d'une version plus récente d'Imagine."));

    int width = 0, height = 0, active = 0;
    bool noActiveLayer = false;
    uint32_t expectedLayers = 0;
    bool haveHead = false, ended = false;
    std::vector<Layer> layers;
    std::map<size_t, uint32_t> moreMasks; // masques composés annoncés, par rang de calque
    std::map<uint64_t, std::shared_ptr<const RawSource>> rawSources;
    std::map<uint64_t, std::pair<std::shared_ptr<const Document>, uint64_t>> smartContents; // contenu partagé (LSMO)
    Mask selection;
    std::vector<CountGroup> counts;
    int activeCount = 0;
    std::vector<Note> notes;
    std::vector<Slice> slices;
    std::vector<Guide> guides;
    LayerComps comps;
    TextStyles textStyles;
    Variables variables;
    std::optional<Timeline> timeline;
    std::vector<AlphaChannel> channels;
    GlobalLight light;
    double resolution = 72.0;
    Document::PixelAspect pixelAspect;
    DocumentColor color;
    std::shared_ptr<const Mask> entries;
    MeasurementScale scale;
    std::optional<Document::RulerLine> ruler;
    std::array<uint8_t, 3> overlayColor{255, 0, 0}; // options d'affichage du masque de fusion
    std::vector<std::array<int, 3>> samplers;       // échantillonnages de couleur
    uint8_t overlayOpacity = 50;
    std::shared_ptr<psd::DocumentData> psdData;
    Document::FileInfo info;
    TextMetadata textMetadata;
    GpsRows gps;
    CameraRows camera;
    std::string xmp;
    int sourceJpegQuality = 0;
    std::vector<NamedPath> paths;
    int activePathRead = -1;
    int64_t clipRead = -1; // tracé de détourage
    std::vector<std::pair<uint32_t, PathSymmetry>> symmetries; // tracés de symétrie, par rang
    double clipFlatness = 0;
    PlainTiles plainTiles;
    const auto pixelTile = [](TileParts& p) {
        auto t = std::make_shared<Tile>(nullptr);
        t->px = std::move(p.raw[0]);
        return t;
    };

    while (r.ok() && !ended && r.left() > 0) {
        const uint32_t tag = r.u32();
        const uint64_t len = r.u64();
        if (!r.ok() || len > r.left()) return fail(img::translate("core", "Le fichier est tronqué."));
        Reader c = r.part(len);
        const auto is = [tag](const char* name) {
            for (int i = 0; i < 4; ++i)
                if (static_cast<uint8_t>(name[i]) != static_cast<uint8_t>(tag >> (8 * i))) return false;
            return true;
        };

        if (is("HEAD")) {
            const uint32_t w = c.u32(), h = c.u32();
            expectedLayers = c.u32();
            active = c.i32();
            const uint32_t tile = c.u32(), depth = c.u32();
            if (!c.ok() || w == 0 || h == 0 || w > static_cast<uint32_t>(kMaxDocumentSide) || h > static_cast<uint32_t>(kMaxDocumentSide))
                return fail(img::translate("core", "Les dimensions du document sont invalides."));
            if (tile != kTile || depth != 8) return fail(img::translate("core", "Ce fichier utilise un codage que cette version d'Imagine ne lit pas."));
            width = static_cast<int>(w);
            height = static_cast<int>(h);
            if (c.left() >= 4) {
                const uint32_t r = c.u32();
                if (r >= 1000 && r <= 10000000) resolution = r / 1000.0; // de 1 à 10 000 pixels par pouce
            }
            noActiveLayer = c.left() && (c.u8() & 1);
            haveHead = true;
        } else if (is("PASP") && c.left() >= 12) {
            const double ratio = c.f64();
            const auto name = readString(c);
            if (name && Document::PixelAspect::valid(ratio)) pixelAspect = {ratio, *name};
        } else if (is("JPGQ") && c.left()) {
            const int quality = c.u8();
            if (quality >= 1 && quality <= 100) sourceJpegQuality = quality;
        } else if (is("COLR")) {
            if (!readColor(c, color)) return fail(img::translate("core", "Le fichier est endommagé (mode de couleur illisible)."));
        } else if (is("LNAT")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (pixels sans calque)."));
            TileBuffer& px = layers.back().pixels;
            const uint32_t tiles = c.u32();
            readTiles(c, tiles, {static_cast<size_t>(kTile) * kTile * static_cast<size_t>(color.format.pixelBytes()), 0}, false, [&](TileParts& p) {
                auto n = std::make_shared<NativePixels>(color.format);
                unshuffleNative(p.raw[0], *n);
                auto t = std::make_shared<Tile>(nullptr); // seules ses valeurs exactes comptent
                t->native = std::move(n);
                return t;
            }, [&](int tx, int ty, std::shared_ptr<Tile> t) {
                if (!px.tile(tx, ty)) return;
                px.writable(tx, ty).native = std::move(t->native);
                std::shared_ptr<Tile>& at = px.slot(tx, ty);
                at = plainTiles.shared(std::move(at));
            });
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (pixels d'un calque illisibles)."));
        } else if (is("LMNT") || is("LMNX") || is("ACNT") || is("LSFN")) {
            const bool more = is("LMNX"), mask = more || is("LMNT"), filter = is("LSFN");
            if (more && (layers.empty() || !layers.back().mask || layers.back().mask->more.empty())) return fail(img::translate("core", "Le fichier est endommagé (masque sans calque)."));
            if (filter ? layers.empty() || !layers.back().smart || !layers.back().smart->filterMask : mask ? layers.empty() || !layers.back().mask : channels.empty()) return fail(img::translate("core", "Le fichier est endommagé (masque sans calque)."));
            SmartObject sm;
            if (filter) sm = *layers.back().smart;
            TileBuffer& px = filter ? sm.filterMask->pixels : more ? layers.back().mask->more.back().pixels : mask ? layers.back().mask->pixels : channels.back().plane.pixels;
            px.setColor(coverageColor(color.format.sample));
            const std::shared_ptr<const DocumentColor>& exact = coverageColor(color.format.sample);
            const uint32_t tiles = exact ? c.u32() : 0;
            readTiles(c, tiles, {exact ? static_cast<size_t>(kTile) * kTile * static_cast<size_t>(exact->format.pixelBytes()) : 0, 0}, false, [&](TileParts& p) {
                auto n = std::make_shared<NativePixels>(exact->format);
                unshuffleNative(p.raw[0], *n);
                std::shared_ptr<Tile> t = grayTile(*n);
                return t ? t : tileFromNative(std::move(n), *exact);
            }, [&](int tx, int ty, std::shared_ptr<Tile> t) {
                if (px.tile(tx, ty)) px.setTile(tx, ty, std::move(t));
            });
            px.packGray();
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (masque illisible)."));
            if (filter) layers.back().smart = std::make_shared<const SmartObject>(std::move(sm));
        } else if (is("LAYR")) {
            if (!haveHead) return fail(img::translate("core", "Le fichier est endommagé (en-tête manquant)."));
            Layer l;
            const uint32_t nameLen = c.u32();
            const uint8_t* name = c.take(nameLen);
            if (!name) return fail(img::translate("core", "Le fichier est endommagé (calque illisible)."));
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
                return fail(img::translate("core", "Le fichier est endommagé (position d'un calque invalide)."));
            const uint32_t tiles = c.u32();
            if (!readTiles(c, tiles, {static_cast<size_t>(kTile) * kTile * 4, 0}, true, pixelTile,
                           [&](int tx, int ty, std::shared_ptr<Tile> t) { l.pixels.setTile(tx, ty, color.format.plainRgb8() ? plainTiles.shared(std::move(t)) : std::move(t)); }))
                return fail(img::translate("core", "Le fichier est endommagé (position d'une tuile invalide)."));
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (pixels d'un calque illisibles)."));
            if (c.left() > 0) l.locks = c.u8() & (LockTransparency | LockPixels | LockPosition | LockAutoNest | LockAll);
            if (c.left() >= 5) {
                const uint8_t flags = c.u8();
                l.group = flags & 1;
                l.expanded = flags & 2;
                l.background = flags & 4;
                l.clipped = flags & 8;
                l.frame = l.group && (flags & 16);
                l.selected = flags & 32;
                const uint32_t depth = c.u32();
                if (depth > 1000) return fail(img::translate("core", "Le fichier est endommagé (imbrication des groupes invalide)."));
                l.depth = static_cast<int>(depth);
                if (c.left() >= 1) l.fillOpacity = c.u8();
                if (c.left() >= 1) l.color = std::min<uint8_t>(c.u8(), 11);
                if (c.left() >= 4) l.link = c.u32();
            }
            layers.push_back(std::move(l));
        } else if (is("LVID")) {
            if (layers.empty() || !(layers.back().video = readVideo(c, color)))
                return fail(img::translate("core", "Le fichier est endommagé (images d'un calque vidéo illisibles)."));
        } else if (is("TIML") && c.left() >= 24) {
            Timeline t;
            const double fps = c.f64();
            t.fps = validFps(fps) ? static_cast<float>(fps) : 30.f;
            for (int* n : {&t.duration, &t.current, &t.workStart, &t.workEnd}) *n = static_cast<int>(std::min<uint32_t>(c.u32(), kMaxTimelineFrames));
            t.clamp();
            timeline = t;
        } else if (is("LMSK")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (masque sans calque)."));
            LayerMask m;
            std::string why;
            if (!readLayerMask(c, m, why)) return fail(why);
            layers.back().mask = std::move(m);
        } else if (is("LMCB")) {
            const bool alone = version >= 4 && !layers.empty() && layers.back().mask && !moreMasks.contains(layers.size());
            const bool read = alone && readMaskRole(c, *layers.back().mask);
            const uint32_t n = read ? c.u32() : 0;
            if (!read || !c.ok() || c.left() || n >= static_cast<uint32_t>(LayerMask::kMaxCount))
                return fail(img::translate("core", "Le fichier est endommagé (masques composés illisibles)."));
            moreMasks[layers.size()] = n;
        } else if (is("LMSX")) {
            const auto told = moreMasks.find(layers.size());
            if (layers.empty() || !layers.back().mask || told == moreMasks.end() || layers.back().mask->more.size() >= told->second)
                return fail(img::translate("core", "Le fichier est endommagé (masques composés illisibles)."));
            LayerMask role, m;
            std::string why;
            if (!readMaskRole(c, role)) return fail(img::translate("core", "Le fichier est endommagé (masques composés illisibles)."));
            if (!readLayerMask(c, m, why)) return fail(why);
            m.op = role.op;
            m.inverted = role.inverted;
            m.name = std::move(role.name);
            layers.back().mask->more.push_back(std::move(m));
        } else if (is("LMDY")) {
            if (version < 5 || layers.empty() || !layers.back().mask || !readDynamicMask(c, *layers.back().mask))
                return fail(img::translate("core", "Le fichier est endommagé (masque dynamique illisible)."));
        } else if (is("LPRP")) {
            if (version < 7 || layers.empty() || layers.back().shared || c.left() < 8) return fail(img::translate("core", "Le fichier est endommagé (lien par propriété illisible)."));
            layers.back().shared.group = c.u32();
            layers.back().shared.parts = static_cast<uint16_t>(c.u32() & ShareAll);
        } else if (is("LVMK")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (masque vectoriel sans calque)."));
            const uint8_t flags = c.u8();
            VectorMask m;
            m.inverted = flags & 1;
            m.enabled = flags & 2;
            m.linked = flags & 4;
            if (!readPath(c, m.path) || !c.ok()) return fail(img::translate("core", "Le fichier est endommagé (masque vectoriel illisible)."));
            if (c.left() >= 16) {
                const double density = c.f64(), feather = c.f64();
                if (!(density >= 0 && density <= 1) || !(feather >= 0 && feather <= 1000))
                    return fail(img::translate("core", "Le fichier est endommagé (réglages d'un masque vectoriel invalides)."));
                m.density = static_cast<float>(density);
                m.feather = static_cast<float>(feather);
            }
            if (c.left() >= 151) {
                const uint8_t kind = c.u8();
                LiveShape live;
                live.kind = static_cast<LiveShape::Kind>(std::clamp<int>(kind, 1, 5) - 1);
                for (double& v : live.rect) v = c.f64();
                for (double& v : live.radii) v = c.f64();
                live.cornerRadius = c.f64();
                const uint32_t sides = c.u32();
                live.starRatio = c.f64();
                live.fillsBox = c.u8() & 1;
                for (double& v : live.from) v = c.f64();
                for (double& v : live.to) v = c.f64();
                live.weight = c.f64();
                const uint8_t arrows = c.u8();
                live.arrowStart = arrows & 1;
                live.arrowEnd = arrows & 2;
                live.arrowWidth = c.f64();
                live.arrowLength = c.f64();
                live.arrowConcavity = c.f64();
                live.sides = static_cast<int>(std::min<uint32_t>(sides, 1000));
                const auto ok = [](double v) { return std::isfinite(v) && v >= -1e7 && v <= 1e7; };
                const auto all = [&](const auto& a) { return std::all_of(a.begin(), a.end(), ok); };
                const bool valid = kind >= 1 && kind <= 5 && all(live.rect) && all(live.radii) && all(live.from) && all(live.to) && live.rect[2] >= 0 &&
                                   live.rect[3] >= 0 && ok(live.cornerRadius) && live.cornerRadius >= 0 && sides >= 3 && sides <= 100 &&
                                   live.starRatio > 0 && live.starRatio <= 1 && ok(live.weight) && live.weight >= 0 && ok(live.arrowWidth) &&
                                   ok(live.arrowLength) && ok(live.arrowConcavity) && std::abs(live.arrowConcavity) <= 50;
                if (valid) {
                    m.live = live;
                    m.liveStamp = m.path;
                }
            }
            layers.back().vmask = std::move(m);
            layers.back().shape = flags & 8;
            layers.back().alignEdges = layers.back().shape && (flags & 16);
        } else if (is("LTXT")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (texte sans calque)."));
            const auto text = decodeText(c.take(c.left()), static_cast<size_t>(len));
            if (!text) return fail(img::translate("core", "Le fichier est endommagé (calque de texte illisible)."));
            layers.back().text = std::make_shared<const TextContent>(*text);
        } else if (is("LFIL")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (remplissage sans calque)."));
            const auto fill = decodeFill(c.take(c.left()), static_cast<size_t>(len));
            if (!fill) return fail(img::translate("core", "Le fichier est endommagé (calque de remplissage illisible)."));
            layers.back().fill = std::make_shared<const FillContent>(*fill);
        } else if (is("LFRN")) {
            if (layers.empty() || !layers.back().fill) return fail(img::translate("core", "Le fichier est endommagé (remplissage sans calque)."));
            Layer::FillRendering shown{layers.back().fill, {}};
            shown.pixels.x = c.i32();
            shown.pixels.y = c.i32();
            const auto far = [](int v, int limit) { return std::abs(static_cast<int64_t>(v)) > limit; };
            bool good = !far(shown.pixels.x, kMaxCoord) && !far(shown.pixels.y, kMaxCoord);
            const uint32_t tiles = c.u32();
            const size_t exact = color.format.plainRgb8() ? 0 : static_cast<size_t>(kTile) * kTile * static_cast<size_t>(color.format.pixelBytes());
            good = good && readTiles(c, tiles, {static_cast<size_t>(kTile) * kTile * 4, exact}, true, [&](TileParts& p) {
                std::shared_ptr<Tile> t = pixelTile(p);
                if (exact) {
                    auto n = std::make_shared<NativePixels>(color.format);
                    unshuffleNative(p.raw[1], *n);
                    t->native = std::move(n);
                }
                return t;
            }, [&](int tx, int ty, std::shared_ptr<Tile> t) { shown.pixels.pixels.setTile(tx, ty, plainTiles.shared(std::move(t))); });
            if (!good || !c.ok()) return fail(img::translate("core", "Le fichier est endommagé (pixels d'un calque illisibles)."));
            if (!color.format.plainRgb8()) shown.pixels.pixels.setColor(std::make_shared<const DocumentColor>(color));
            layers.back().fillRendering = std::make_shared<const Layer::FillRendering>(std::move(shown));
        } else if (is("LSTK")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (contour sans calque)."));
            const auto stroke = decodeStroke(c.take(c.left()), static_cast<size_t>(len));
            if (!stroke) return fail(img::translate("core", "Le fichier est endommagé (contour de forme illisible)."));
            layers.back().stroke = *stroke;
        } else if (is("LART")) {
            if (layers.empty() || !layers.back().group) return fail(img::translate("core", "Le fichier est endommagé (plan de travail sans groupe)."));
            Artboard a;
            a.rect.x = c.i32();
            a.rect.y = c.i32();
            a.rect.w = c.i32();
            a.rect.h = c.i32();
            a.background = static_cast<Artboard::Background>(std::min<uint8_t>(c.u8(), 3));
            a.color = {c.u8(), c.u8(), c.u8(), c.u8()};
            if (!c.ok() || a.rect.w <= 0 || a.rect.h <= 0 || a.rect.w > kMaxDocumentSide || a.rect.h > kMaxDocumentSide)
                return fail(img::translate("core", "Le fichier est endommagé (plan de travail illisible)."));
            if (c.left() >= 12) a.color.light = readLight(c);
            layers.back().artboard = a;
        } else if (is("LADV")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (options de fusion sans calque)."));
            AdvancedBlending a;
            a.excluded = c.u8() & 15;
            const auto range = [&](std::array<BlendRange, 2>& pair) {
                for (BlendRange& r : pair) {
                    r.black[0] = c.u8();
                    r.black[1] = c.u8();
                    r.white[0] = c.u8();
                    r.white[1] = c.u8();
                }
            };
            for (size_t i = 0; i < 4; ++i) range(a.blendIf[i]);
            a.knockout = std::min<uint8_t>(c.u8(), 2);
            const uint8_t flags = c.u8();
            a.blendInterior = flags & 1;
            a.blendClipped = flags & 2;
            a.transparencyShapes = flags & 4;
            a.maskHidesEffects = flags & 8;
            a.vmaskHidesEffects = flags & 16;
            if (c.left() >= 8) range(a.blendIf[4]);
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (options de fusion illisibles)."));
            a.curves = layers.back().advanced.curves;
            layers.back().advanced = a;
        } else if (is("LBCV") && version >= 6) {
            if (layers.empty() || layers.back().advanced.curves) return fail(img::translate("core", "Le fichier est endommagé (courbes de fusion sans calque)."));
            const std::optional<BlendCurves> curves = readBlendCurves(c);
            if (!curves) return fail(img::translate("core", "Le fichier est endommagé (courbes de fusion illisibles)."));
            layers.back().advanced.curves = *curves;
        } else if (is("LSTY")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (style sans calque)."));
            const auto style = decodeStyle(c.take(c.left()), static_cast<size_t>(len));
            if (!style) return fail(img::translate("core", "Le fichier est endommagé (style de calque illisible)."));
            layers.back().style = std::make_shared<const LayerStyle>(*style);
        } else if (is("LGHT")) {
            const auto l = decodeLight(c.take(c.left()), static_cast<size_t>(len));
            if (!l) return fail(img::translate("core", "Le fichier est endommagé (éclairage global illisible)."));
            light = *l;
        } else if (is("LSMO")) {
            if (layers.empty() || layers.back().group) return fail(img::translate("core", "Le fichier est endommagé (objet dynamique sans calque)."));
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (objet dynamique illisible).")); };
            SmartObject sm;
            const uint64_t fileId = c.u64();
            const auto text = [&](std::string& out) {
                const uint32_t n = c.u32();
                const uint8_t* b = n <= 65536 ? c.take(n) : nullptr;
                if (!b) return false;
                out.assign(reinterpret_cast<const char*>(b), n);
                return true;
            };
            if (!text(sm.fileName) || !text(sm.linkedPath)) return bad();
            if (const uint8_t method = c.u8(); method != 255) sm.method = static_cast<Resample>(std::min<uint8_t>(method, 2));
            if (const uint8_t st = c.u8(); st > 0 && st <= 11) sm.stackMode = static_cast<StackStat>(st - 1);
            sm.originX = c.i32();
            sm.originY = c.i32();
            const uint32_t steps = c.u32();
            if (steps > 4096) return bad();
            for (uint32_t k = 0; k < steps && c.ok(); ++k) {
                const uint8_t kind = c.u8();
                if (kind == 0) {
                    Homography h;
                    for (double& v : h.m) v = c.f64();
                    sm.steps.emplace_back(h);
                } else if (kind == 1) {
                    Warp wp;
                    wp.style = static_cast<WarpStyle>(c.u8());
                    wp.bend = c.f64();
                    wp.hDistort = c.f64();
                    wp.vDistort = c.f64();
                    wp.vertical = c.u8() != 0;
                    for (double& v : wp.bounds) v = c.f64();
                    if (c.u8()) {
                        BezierMesh mesh;
                        for (std::vector<double>* list : {&mesh.us, &mesh.vs}) {
                            const uint32_t n = c.u32();
                            if (n < 2 || n > 4096) return bad();
                            for (uint32_t q = 0; q < n; ++q) list->push_back(c.f64());
                        }
                        const uint32_t n = c.u32();
                        if (n != mesh.nx() * mesh.ny()) return bad();
                        for (uint32_t q = 0; q < n; ++q) mesh.points.push_back({c.f64(), c.f64()});
                        wp.mesh = std::move(mesh);
                    }
                    if (wp.style == WarpStyle::Cylinder) { // le fichier ne garde que sa grille : ses valeurs s'y relisent
                        const auto v = wp.mesh ? cylinderValuesOf(*wp.mesh) : std::nullopt;
                        if (v) wp.values = *v;
                        else wp.style = WarpStyle::Custom;
                    }
                    sm.steps.emplace_back(std::move(wp));
                } else {
                    return bad();
                }
            }
            if (!c.ok()) return bad();
            if (c.u8() == 1) { // même contenu qu'une occurrence déjà lue
                const auto it = smartContents.find(fileId);
                if (it == smartContents.end()) return bad();
                sm.contents = it->second.first;
                sm.contentsId = it->second.second;
                if (auto raw = rawSources.find(sm.contentsId); raw != rawSources.end()) sm.raw = raw->second;
            } else {
                const uint64_t n = c.u64();
                Reader inner = c.part(n, 1 << 12);
                if (!c.ok() || smartNesting >= 16) return bad();
                ++smartNesting;
                auto contents = std::make_shared<Document>();
                std::string why;
                const bool ok = readDocument(std::move(inner), *contents, why);
                --smartNesting;
                if (!ok) return fail(why);
                sm.contents = std::move(contents);
                smartContents[fileId] = {sm.contents, sm.contentsId};
            }
            if (c.left() >= 8) sm.linkedStamp.milliseconds = static_cast<int64_t>(c.u64());
            if (c.left() >= 12) {
                sm.linkedStamp.size = static_cast<int64_t>(c.u64());
                sm.linkedStamp.nanosecondsWithinMs = c.u32();
                if (sm.linkedStamp.size < 0 || sm.linkedStamp.nanosecondsWithinMs >= 1000000) return bad();
            }
            if (c.left() == 1 && sm.linkedPath.empty()) sm.pendingLink = c.u8() == 1;
            layers.back().smart = std::make_shared<const SmartObject>(std::move(sm));
        } else if (is("LSWC")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (déformation illisible).")); };
            if (layers.empty() || !layers.back().smart) return bad();
            const uint32_t k = c.u32(), n = c.u32();
            if (!c.ok() || n > 63 * 63 || c.left() != size_t(n) * 16 || k >= layers.back().smart->steps.size()) return bad();
            std::vector<P2> corners;
            for (uint32_t i = 0; i < n; ++i) corners.push_back({c.f64(), c.f64()});
            auto sm = std::make_shared<SmartObject>(*layers.back().smart);
            auto* wp = std::get_if<Warp>(&sm->steps[k]);
            if (!wp) return bad();
            wp->keepCorners(corners); // un point qui n'est pas de la grille est laissé
            layers.back().smart = std::move(sm);
        } else if (is("LSRW")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (source RAW illisible).")); };
            if (layers.empty() || !layers.back().smart || layers.back().smart->raw || !layers.back().smart->linkedPath.empty()) return bad();
            auto raw = std::make_shared<RawSource>();
            const auto method = c.u8();
            const auto name = readString(c), settings = readString(c, 32767);
            if (!name || !settings || method > 2) return bad();
            const auto decoded = crDecode(*settings);
            raw->crop = {c.f64(), c.f64(), c.f64(), c.f64(), c.f64()};
            if (!decoded || !raw->crop.valid() || !c.ok() || c.left() < 16 || c.left() > (2ull << 30)) return bad();
            raw->method = RawDemosaic(method);
            raw->name = *name;
            raw->settings = *decoded;
            const size_t size = c.left();
            const auto* data = c.take(size);
            raw->bytes = std::make_shared<const std::vector<uint8_t>>(data, data + size);
            auto sm = std::make_shared<SmartObject>(*layers.back().smart);
            rawSources[sm->contentsId] = sm->raw = std::move(raw);
            layers.back().smart = std::move(sm);
        } else if (is("LSFD")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (filtres dynamiques illisibles).")); };
            if (layers.empty() || !layers.back().smart) return bad();
            const uint32_t k = c.u32();
            const auto& filters = layers.back().smart->filters;
            if (!c.ok() || k >= filters.size() || filters[k].command != "filter.distort.displace" || filters[k].displacement || filters[k].mockup)
                return bad();
            Displacement d;
            d.horizontal = c.i32();
            d.vertical = c.i32();
            const uint8_t stretch = c.u8(), wrap = c.u8();
            auto map = std::make_shared<DisplaceMap>();
            map->w = c.i32();
            map->h = c.i32();
            if (!c.ok() || !DisplaceMap::fits(map->w, map->h, DisplaceMap::maxReadPixels) || d.horizontal < -999 || d.horizontal > 999 ||
                d.vertical < -999 || d.vertical > 999 || stretch > 1 || wrap > 1) return bad();
            for (auto& plane : map->planes) {
                plane.resize(size_t(map->w) * map->h);
                if (!c.inflateInto(plane.data(), plane.size())) return bad();
            }
            if (c.left() != 0) return bad();
            d.stretch = stretch != 0;
            d.wrap = wrap != 0;
            d.map = std::move(map);
            auto sm = std::make_shared<SmartObject>(*layers.back().smart);
            sm->filters[k].displacement = std::move(d);
            layers.back().smart = std::move(sm);
        } else if (is("LSFL")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (filtres dynamiques illisibles).")); };
            if (version < 3 || layers.empty() || !layers.back().smart) return bad();
            const uint32_t k = c.u32();
            const auto& filters = layers.back().smart->filters;
            if (!c.ok() || k >= filters.size() || filters[k].command != "filter.distort.displace" || filters[k].displacement || filters[k].mockup)
                return bad();
            Displacement d;
            d.horizontal = c.i32();
            d.vertical = c.i32();
            const uint8_t stretch = c.u8(), wrap = c.u8();
            if (!c.ok() || d.horizontal < -999 || d.horizontal > 999 || d.vertical < -999 || d.vertical > 999 || stretch > 1 || wrap > 1) return bad();
            d.stretch = stretch != 0;
            d.wrap = wrap != 0;
            if (!readDisplaceLink(c, d)) return bad();
            auto sm = std::make_shared<SmartObject>(*layers.back().smart);
            sm->filters[k].displacement = std::move(d);
            layers.back().smart = std::move(sm);
        } else if (is("LSMK")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (maquette illisible).")); };
            if (layers.empty() || !layers.back().smart) return bad();
            SmartObject sm = *layers.back().smart;
            const uint32_t n = c.u32();
            if (!c.ok() || n > sm.filters.size()) return bad();
            for (uint32_t q = 0; q < n; ++q) {
                const uint32_t k = c.u32();
                if (!c.ok() || k >= sm.filters.size() || sm.filters[k].displacement) return bad();
                Mockup m;
                MockupSettings& st = m.settings;
                for (float* v : {&st.depth, &st.lighting, &st.texture, &st.accent, &st.normals, &st.segmentation, &st.colorMask, &st.tolerance})
                    *v = static_cast<float>(c.f64());
                for (uint8_t& v : st.maskColor) v = c.u8();
                m.scaleX = static_cast<float>(c.f64());
                m.scaleY = static_cast<float>(c.f64());
                m.base = c.u32(); // rangs plus un, changés en uid à la fin
                m.depthLayer = c.u32();
                const int fx = c.i32(), fy = c.i32(), fw = c.i32(), fh = c.i32();
                m.frame = {fx, fy, fw, fh};
                m.mapW = static_cast<int>(c.u32());
                m.mapH = static_cast<int>(c.u32());
                if (!c.ok() || m.mapW < 0 || m.mapH < 0 || m.mapW > 4096 || m.mapH > 4096 || fw < 0 || fh < 0 || fw > kMaxDocumentSide || fh > kMaxDocumentSide)
                    return bad();
                const size_t cells = static_cast<size_t>(m.mapW) * static_cast<size_t>(m.mapH);
                for (std::vector<uint8_t>* plane : {&m.mapX, &m.mapY}) {
                    const uint8_t* b = c.take(cells);
                    if (!b) return bad();
                    plane->assign(b, b + cells);
                }
                const uint32_t seg = c.u32();
                const uint8_t* b = seg <= 64 * 64 ? c.take(seg) : nullptr;
                if (!b && seg) return bad();
                if (b) m.segment.assign(b, b + seg);
                m.pending = c.u8() != 0;
                if (!c.ok()) return bad();
                sm.filters[k].mockup = std::make_shared<const Mockup>(std::move(m));
            }
            layers.back().smart = std::make_shared<const SmartObject>(std::move(sm));
        } else if (is("LSFI") || is("LSFM")) {
            if (layers.empty() || !layers.back().smart) return fail(img::translate("core", "Le fichier est endommagé (filtre dynamique sans objet)."));
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (filtres dynamiques illisibles).")); };
            SmartObject sm = *layers.back().smart;
            if (is("LSFM")) {
                LayerMask m;
                std::string why;
                if (!readLayerMask(c, m, why)) return fail(why);
                sm.filterMask = std::move(m);
            } else {
                sm.filtersEnabled = c.u8() != 0;
                const int fx = c.i32(), fy = c.i32(), fw = c.i32(), fh = c.i32();
                if (fw < 0 || fh < 0 || fw > kMaxDocumentSide || fh > kMaxDocumentSide || std::abs(static_cast<int64_t>(fx)) > kMaxCoord ||
                    std::abs(static_cast<int64_t>(fy)) > kMaxCoord)
                    return bad();
                sm.filterCanvas = {fx, fy, fw, fh};
                const uint32_t n = c.u32();
                if (!c.ok() || n > 1024) return bad();
                for (uint32_t k = 0; k < n; ++k) {
                    SmartFilter f;
                    const auto command = readString(c), name = readString(c);
                    if (!command || !name) return bad();
                    f.command = *command;
                    f.name = *name;
                    const uint32_t count = c.u32();
                    if (!c.ok() || count > 4096) return bad();
                    for (uint32_t q = 0; q < count; ++q) {
                        // Un réglage peut contenir un descripteur PSD entier ou une table de couleurs.
                        // La taille du bloc le borne. take() vérifie les octets avant la copie.
                        auto v = readString(c, c.left());
                        if (!v) return bad();
                        f.values.push_back(std::move(*v));
                    }
                    const uint8_t blend = c.u8();
                    if (blend >= static_cast<uint8_t>(BlendMode::Count)) return bad();
                    f.blend = static_cast<BlendMode>(blend);
                    f.opacity = c.u8();
                    f.visible = c.u8() != 0;
                    if (!c.ok()) return bad();
                    sm.filters.push_back(std::move(f));
                }
            }
            layers.back().smart = std::make_shared<const SmartObject>(std::move(sm));
        } else if (is("LFTR")) {
            FilterLayer filter;
            filter.kind = static_cast<FilterLayer::Kind>(c.u8());
            for (float& v : filter.params) v = static_cast<float>(c.f64());
            filter.seed = c.u32();
            if (!c.ok() || c.left() || version < 2 || layers.empty() || layers.back().filterLayer || !filter.valid() ||
                (filter.kind == FilterLayer::Kind::Displace && version < 3) || (filter.kind > FilterLayer::Kind::Displace && version < 8))
                return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible)."));
            layers.back().filterLayer = std::make_shared<const FilterLayer>(filter);
        } else if (is("LFDM")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible).")); };
            if (version < 3 || layers.empty() || !layers.back().filterLayer || layers.back().filterLayer->kind != FilterLayer::Kind::Displace ||
                layers.back().filterLayer->displacement) return bad();
            FilterLayer filter = *layers.back().filterLayer;
            Displacement d;
            d.horizontal = static_cast<int>(filter.params[0]);
            d.vertical = static_cast<int>(filter.params[1]);
            if (!readDisplaceLink(c, d) || d.link->source == DisplaceLink::Source::Below) return bad();
            filter.displacement = std::make_shared<const Displacement>(std::move(d));
            layers.back().filterLayer = std::make_shared<const FilterLayer>(std::move(filter));
        } else if (is("LSTN") || is("LSRM")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible).")); };
            if (layers.empty() || !layers.back().filterLayer || layers.back().filterLayer->kind != FilterLayer::Kind::SmartSharpen) return bad();
            auto filter = *layers.back().filterLayer;
            if (is("LSTN")) {
                if (filter.tones != SharpenTones{}) return bad();
                for (auto& t : filter.tones) t = {c.u8(), c.u8(), c.u8()};
                if (filter.tones == SharpenTones{}) return bad();
            } else {
                if (filter.remove != SharpenBlur::Gaussian) return bad();
                filter.remove = static_cast<SharpenBlur>(c.u8());
                filter.angle = c.i32();
                if (filter.remove == SharpenBlur::Gaussian) return bad();
            }
            if (!c.ok() || c.left() || !filter.valid()) return bad();
            layers.back().filterLayer = std::make_shared<const FilterLayer>(filter);
        } else if (is("LADJ")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (réglage sans calque)."));
            const auto adj = decodeAdjustment(c.take(c.left()), static_cast<size_t>(len));
            if (!adj) return fail(img::translate("core", "Le fichier est endommagé (calque de réglage illisible)."));
            layers.back().adjustment = std::make_shared<const Adjustment>(*adj);
        } else if (is("SELE")) {
            if (!haveHead) return fail(img::translate("core", "Le fichier est endommagé (en-tête manquant)."));
            selection = Mask(width, height);
            if (!readMask(c, selection)) return fail(img::translate("core", "Le fichier est endommagé (sélection illisible)."));
        } else if (is("CIDX")) {
            // Illisible : les pixels gardent leurs couleurs, seules les entrées de même couleur se confondent
            if (Mask m(width, height); haveHead && readMask(c, m)) entries = std::make_shared<const Mask>(std::move(m));
        } else if (is("CNTG")) {
            const uint32_t n = c.u32();
            if (n > 10000) return fail(img::translate("core", "Le fichier est endommagé (comptage illisible)."));
            activeCount = static_cast<int>(c.u32());
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                CountGroup g;
                const uint32_t len = c.u32();
                if (len > 4096 || len > c.left()) return fail(img::translate("core", "Le fichier est endommagé (comptage illisible)."));
                const uint8_t* name = c.take(len);
                if (name) g.name.assign(reinterpret_cast<const char*>(name), len);
                g.color.r = c.u8();
                g.color.g = c.u8();
                g.color.b = c.u8();
                g.markerSize = std::clamp<int>(c.u8(), 1, 10);
                g.labelSize = std::clamp<int>(c.u8(), 8, 72);
                g.visible = c.u8() != 0;
                const uint32_t points = c.u32();
                if (points > c.left() / 8) return fail(img::translate("core", "Le fichier est endommagé (comptage illisible)."));
                for (uint32_t k = 0; k < points; ++k) {
                    const uint32_t bx = c.u32(), by = c.u32();
                    PointF p;
                    std::memcpy(&p.x, &bx, 4);
                    std::memcpy(&p.y, &by, 4);
                    if (std::isfinite(p.x) && std::isfinite(p.y)) g.points.push_back(p);
                }
                counts.push_back(std::move(g));
            }
            for (size_t i = 0; i < counts.size() && c.left() > 0; ++i)
                if (c.u8() && c.left() >= 12) counts[i].color.light = readLight(c);
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (comptage illisible)."));
        } else if (is("PATH")) {
            const uint32_t n = c.u32();
            activePathRead = c.i32();
            if (n > c.left() / 10) return fail(img::translate("core", "Le fichier est endommagé (tracés illisibles)."));
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                NamedPath np;
                const uint32_t len = c.u32();
                if (len > c.left()) return fail(img::translate("core", "Le fichier est endommagé (tracés illisibles)."));
                if (const uint8_t* bytes = c.take(len)) np.name.assign(reinterpret_cast<const char*>(bytes), len);
                np.work = c.u8() != 0;
                if (!readPath(c, np.path)) return fail(img::translate("core", "Le fichier est endommagé (tracés illisibles)."));
                paths.push_back(std::move(np));
            }
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (tracés illisibles)."));
        } else if (is("CLIP")) {
            clipRead = static_cast<int64_t>(c.u32());
            clipFlatness = c.u32() / 65536.0;
            if (!c.ok()) clipRead = -1;
        } else if (is("PSYM")) {
            const uint32_t n = c.u32();
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                const uint32_t at = c.u32();
                const uint8_t preset = c.u8();
                const int32_t count = c.i32();
                PathSymmetry s;
                if (preset < static_cast<uint8_t>(SymmetryMode::Path)) s.preset = static_cast<SymmetryMode>(preset);
                if (count >= 0) s.count = count;
                s.active = c.u8() != 0;
                if (c.ok()) symmetries.emplace_back(at, s);
            }
        } else if (is("ACHN")) {
            AlphaChannel ch;
            const uint32_t n = c.u32();
            if (n > c.left()) return fail(img::translate("core", "Le fichier est endommagé (couche illisible)."));
            ch.name.resize(n);
            for (uint32_t i = 0; i < n; ++i) ch.name[i] = static_cast<char>(c.u8());
            for (float& v : ch.color) v = c.u8() / 255.f;
            ch.opacity = std::min(100, int(c.u8())) / 100.f;
            const uint8_t flags = c.u8();
            ch.selectedAreas = flags & 1;
            ch.visible = flags & 2;
            ch.quickMask = flags & 4;
            ch.fromNothing = flags & 8;
            ch.spot = flags & 16;
            ch.plane = LayerMask(c.u8());
            const uint32_t tiles = c.u32();
            if (!readTiles(c, tiles, {static_cast<size_t>(kTile) * kTile, 0}, true, [](TileParts& p) { return grayTile(p); },
                           [&](int tx, int ty, std::shared_ptr<Tile> t) { ch.plane.pixels.setTile(tx, ty, std::move(t)); }))
                return fail(img::translate("core", "Le fichier est endommagé (position d'une tuile invalide)."));
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (couche illisible)."));
            channels.push_back(std::move(ch));
        } else if (is("VARS")) {
            // Les calques sont désignés par leur rang : relus quand tous les calques le sont (à la fin)
            const auto str = [&](std::string& t) {
                const uint32_t n = c.u32();
                const uint8_t* b = c.ok() && n <= c.left() ? c.take(n) : nullptr;
                if (b) t.assign(reinterpret_cast<const char*>(b), n);
            };
            Variables v;
            const uint32_t nd = c.u32();
            for (uint32_t k = 0; k < nd && c.ok() && k < 100000; ++k) {
                VariableDef d;
                str(d.name);
                d.layer = c.u32();
                d.kind = static_cast<VarKind>(std::min<uint8_t>(c.u8(), 2));
                d.method = static_cast<PixelMethod>(std::min<uint8_t>(c.u8(), 3));
                d.align = std::min<uint8_t>(c.u8(), 8);
                d.clip = c.u8() != 0;
                v.defs.push_back(std::move(d));
            }
            const uint32_t ns = c.u32();
            for (uint32_t k = 0; k < ns && c.ok() && k < 100000; ++k) {
                DataSet set;
                str(set.name);
                const uint32_t nv = c.u32();
                for (uint32_t j = 0; j < nv && c.ok() && j < 100000; ++j) {
                    DataValue dv;
                    str(dv.variable);
                    dv.kind = static_cast<VarKind>(std::min<uint8_t>(c.u8(), 2));
                    dv.visible = c.u8() != 0;
                    str(dv.text);
                    set.values.push_back(std::move(dv));
                }
                v.dataSets.push_back(std::move(set));
            }
            v.active = static_cast<int>(c.u32()) - 1;
            if (c.ok()) variables = std::move(v); // un bloc illisible est ignoré
        } else if (is("TSTY")) {
            const auto styles = decodeTextStyles(c.take(c.left()), static_cast<size_t>(len));
            if (!styles) return fail(img::translate("core", "Le fichier est endommagé (styles de texte illisibles)."));
            textStyles = *styles;
        } else if (is("LCMP")) {
            // Les calques sont désignés par leur rang : relus quand tous les calques le sont (à la fin)
            const auto str = [&](std::string& t) {
                const uint32_t n = c.u32();
                const uint8_t* b = c.take(n);
                if (b) t.assign(reinterpret_cast<const char*>(b), n);
            };
            const auto comp = [&](LayerComp& k) {
                k.id = c.u32();
                str(k.name);
                str(k.comment);
                const uint8_t f = c.u8();
                k.visibility = f & 1;
                k.position = f & 2;
                k.appearance = f & 4;
                const uint32_t n = c.u32();
                if (n > c.left() / 13) return false;
                for (uint32_t j = 0; j < n && c.ok(); ++j) {
                    CompLayerState st;
                    st.layer = c.u32(); // rang, changé en uid à la fin
                    const uint8_t g = c.u8();
                    const int x = c.i32(), y = c.i32();
                    if (g & 1) st.visible = (g & 2) != 0;
                    if (g & 4) st.position = std::pair{x, y};
                    if (g & 8) {
                        CompAppearance a;
                        const uint8_t* key = c.take(4);
                        if (key)
                            for (const BlendKey& b : kBlendKeys)
                                if (std::memcmp(key, b.key, 4) == 0) a.blend = b.mode;
                        a.opacity = c.u8();
                        a.fillOpacity = c.u8();
                        if (g & 16) {
                            const uint32_t len = c.u32();
                            const uint8_t* bytes = c.take(len);
                            const auto style = bytes ? decodeStyle(bytes, len) : std::nullopt;
                            if (!style) return false;
                            a.style = std::make_shared<const LayerStyle>(*style);
                        }
                        st.appearance = std::move(a);
                    }
                    k.states.push_back(std::move(st));
                }
                return c.ok();
            };
            const uint32_t n = c.u32();
            if (n > c.left() / 17) return fail(img::translate("core", "Le fichier est endommagé (compositions de calques illisibles)."));
            for (uint32_t j = 0; j < n; ++j) {
                LayerComp k;
                if (!comp(k)) return fail(img::translate("core", "Le fichier est endommagé (compositions de calques illisibles)."));
                comps.list.push_back(std::move(k));
            }
            comps.lastApplied = c.u32();
            if (c.u8()) {
                LayerComp k;
                if (!comp(k)) return fail(img::translate("core", "Le fichier est endommagé (compositions de calques illisibles)."));
                comps.lastState = std::move(k);
            }
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (compositions de calques illisibles)."));
        } else if (is("GUID")) {
            const uint32_t n = c.u32();
            if (n > c.left() / 13) return fail(img::translate("core", "Le fichier est endommagé (repères illisibles)."));
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                Guide g;
                g.vertical = c.u8() != 0;
                const uint64_t lo = c.u32(), hi = c.u32();
                const uint64_t bits = lo | (hi << 32);
                std::memcpy(&g.position, &bits, 8);
                const bool own = c.u8() != 0;
                const Rgba8 col{c.u8(), c.u8(), c.u8(), 255};
                if (own) g.color = col;
                if (std::isfinite(g.position)) guides.push_back(g);
            }
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (repères illisibles)."));
        } else if (is("SLIC")) {
            const uint32_t n = c.u32();
            if (n > c.left() / 54) return fail(img::translate("core", "Le fichier est endommagé (tranches illisibles)."));
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                Slice sl;
                sl.id = c.u32();
                sl.origin = static_cast<Slice::Origin>(std::min<uint8_t>(c.u8(), 2));
                sl.kind = static_cast<Slice::Kind>(std::min<uint8_t>(c.u8(), 2));
                const uint64_t lo = c.u32(), hi = c.u32();
                sl.layerUid = lo | (hi << 32);
                sl.rect.x = c.i32();
                sl.rect.y = c.i32();
                sl.rect.w = c.i32();
                sl.rect.h = c.i32();
                for (std::string* t : {&sl.name, &sl.url, &sl.target, &sl.message, &sl.alt, &sl.cellText}) {
                    const uint32_t len = c.u32();
                    if (len > c.left()) return fail(img::translate("core", "Le fichier est endommagé (tranches illisibles)."));
                    if (const uint8_t* bytes = c.take(len)) t->assign(reinterpret_cast<const char*>(bytes), len);
                }
                sl.cellHtml = c.u8() != 0;
                sl.hAlign = std::min<uint8_t>(c.u8(), 3);
                sl.vAlign = std::min<uint8_t>(c.u8(), 4);
                sl.backgroundKind = std::min<uint8_t>(c.u8(), 2);
                sl.background = {c.u8(), c.u8(), c.u8(), c.u8()};
                if (sl.rect.w > 0 && sl.rect.h > 0) slices.push_back(std::move(sl));
            }
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (tranches illisibles)."));
        } else if (is("SMPL")) {
            const uint32_t n = c.u32();
            if (!c.ok() || n > 10) return fail(img::translate("core", "Le fichier est endommagé (échantillonnages de couleur illisibles)."));
            for (uint32_t i = 0; i < n; ++i) {
                const int x = c.i32(), y = c.i32(), mode = c.u8();
                if (!c.ok() || std::abs(static_cast<int64_t>(x)) > kMaxCoord || std::abs(static_cast<int64_t>(y)) > kMaxCoord)
                    return fail(img::translate("core", "Le fichier est endommagé (échantillonnages de couleur illisibles)."));
                samplers.push_back({x, y, mode < 10 ? mode : 0});
            }
        } else if (is("MOVL")) {
            for (uint8_t& v : overlayColor) v = c.u8();
            overlayOpacity = std::min<uint8_t>(c.u8(), 100);
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (options d'affichage du masque illisibles)."));
        } else if (is("RULR")) {
            Document::RulerLine r;
            for (double* v : {&r.x1, &r.y1, &r.x2, &r.y2, &r.px, &r.py}) *v = c.f64();
            r.protractor = c.u8() != 0;
            bool fine = c.ok();
            for (double v : {r.x1, r.y1, r.x2, r.y2, r.px, r.py}) fine = fine && std::isfinite(v) && std::abs(v) <= kMaxCoord;
            if (fine) ruler = r; // une ligne illisible est ignorée : ce n'est qu'une mesure
        } else if (is("MSCL")) {
            MeasurementScale m;
            m.pixelLength = c.f64();
            m.logicalLength = c.f64();
            const uint32_t n = c.u32();
            if (c.ok() && n <= 256)
                if (const uint8_t* b = c.take(n)) m.units.assign(reinterpret_cast<const char*>(b), n);
            if (c.ok() && m.pixelLength > 0 && m.logicalLength > 0 && std::isfinite(m.pixelLength) && std::isfinite(m.logicalLength) && !m.units.empty())
                scale = m;
        } else if (is("INFO")) {
            Document::FileInfo& f = info;
            for (std::string* t : {&f.title, &f.author, &f.authorTitle, &f.description, &f.keywords, &f.copyright, &f.copyrightUrl}) {
                const uint32_t len = c.u32();
                if (len > c.left()) return fail(img::translate("core", "Le fichier est endommagé (informations illisibles)."));
                const uint8_t* bytes = c.take(len);
                if (bytes) t->assign(reinterpret_cast<const char*>(bytes), len);
            }
            f.copyrightStatus = std::min<int>(c.u8(), 2);
        } else if (is("GPSD") || is("CAMR")) {
            const std::span<std::string> rows = is("GPSD") ? std::span<std::string>(gps) : std::span<std::string>(camera);
            const uint32_t n = c.u32();
            for (uint32_t i = 0; i < n && i < rows.size() && c.ok(); ++i) {
                const uint32_t length = c.u32();
                const uint8_t* bytes = length <= 4096 ? c.take(length) : nullptr;
                if (!bytes) break;
                rows[i].assign(reinterpret_cast<const char*>(bytes), length);
            }
        } else if (is("XMPP")) {
            const size_t length = c.left();
            if (const uint8_t* bytes = c.take(length)) xmp.assign(reinterpret_cast<const char*>(bytes), length);
        } else if (is("META")) {
            const uint32_t n = c.u32();
            if (!c.ok() || n > c.left() / 8) return fail(img::translate("core", "Le fichier est endommagé (informations illisibles)."));
            for (uint32_t i = 0; i < n; ++i) {
                auto& [key, value] = textMetadata.emplace_back();
                for (std::string* t : {&key, &value}) {
                    const uint32_t length = c.u32();
                    const uint8_t* bytes = c.take(length);
                    if (!bytes) return fail(img::translate("core", "Le fichier est endommagé (informations illisibles)."));
                    t->assign(reinterpret_cast<const char*>(bytes), length);
                }
            }
        } else if (is("NOTE")) {
            const uint32_t n = c.u32();
            if (n > c.left() / 19) return fail(img::translate("core", "Le fichier est endommagé (annotations illisibles)."));
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                Note note;
                for (std::string* t : {&note.author, &note.text}) {
                    const uint32_t len = c.u32();
                    if (len > c.left()) return fail(img::translate("core", "Le fichier est endommagé (annotations illisibles)."));
                    const uint8_t* bytes = c.take(len);
                    if (bytes) t->assign(reinterpret_cast<const char*>(bytes), len);
                }
                note.color.r = c.u8();
                note.color.g = c.u8();
                note.color.b = c.u8();
                const uint32_t bx = c.u32(), by = c.u32();
                std::memcpy(&note.position.x, &bx, 4);
                std::memcpy(&note.position.y, &by, 4);
                if (std::isfinite(note.position.x) && std::isfinite(note.position.y)) notes.push_back(std::move(note));
            }
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (annotations illisibles)."));
        } else if (is("DPSD")) {
            auto data = std::make_shared<psd::DocumentData>();
            if (psdData || !readPsdData(c, *data))
                return fail(img::translate("core", "Le fichier est endommagé (données PSD illisibles)."));
            psdData = std::move(data);
        } else if (is("LPSD")) {
            if (layers.empty() || !readPsdLayer(c, layers.back()))
                return fail(img::translate("core", "Le fichier est endommagé (données PSD illisibles)."));
        } else if (is("END ")) {
            ended = true;
        }
        // Tout autre bloc : ignoré
    }
    if (!r.ok() || !ended) return fail(img::translate("core", "Le fichier est tronqué."));
    for (const Layer& l : layers)
        if (l.filterLayer && (l.group || l.background || l.clipped || l.adjustment || l.fill || l.smart || l.text || l.shape || !l.pixels.bounds().empty()))
            return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible)."));
    for (const auto& [layer, n] : moreMasks)
        if (!layers[layer - 1].mask || layers[layer - 1].mask->more.size() != n) return fail(img::translate("core", "Le fichier est endommagé (masques composés illisibles)."));
    if (!haveHead || layers.empty() || layers.size() != expectedLayers) return fail(img::translate("core", "Le fichier est endommagé (calques manquants)."));

    // Liens par propriété : un seul jeu de propriétés par groupe, des numéros qui se suivent
    {
        std::map<uint32_t, uint16_t> parts;
        for (Layer& l : layers)
            if (l.shared.group) l.shared.parts = parts.try_emplace(l.shared.group, l.shared.parts).first->second;
        isolatePropertyLinks(layers, {});
    }
    // Cartes de Dispersion : le rang du calque suivi devient son uid
    if (!resolveDisplaceRanks(layers)) return fail(img::translate("core", "Le fichier est endommagé (carte de Dispersion d'un calque absent)."));
    // Maquettes : les rangs du fond et de la carte de profondeur deviennent leurs uid (0 : aucun ou hors des calques)
    for (Layer& l : layers) {
        if (!l.smart || std::ranges::none_of(l.smart->filters, [](const SmartFilter& f) { return f.mockup != nullptr; })) continue;
        SmartObject sm = *l.smart;
        for (SmartFilter& f : sm.filters) {
            if (!f.mockup) continue;
            Mockup m = *f.mockup;
            const auto uidOf = [&layers](uint64_t rank) { return rank && rank <= layers.size() ? layers[rank - 1].uid : 0; };
            m.base = uidOf(m.base);
            m.depthLayer = uidOf(m.depthLayer);
            f.mockup = std::make_shared<const Mockup>(std::move(m));
        }
        l.smart = std::make_shared<const SmartObject>(std::move(sm));
    }
    if (grayOnly(color)) paintHueMasks(layers);
    doc = Document(width, height);
    doc.restore(std::move(layers), active, std::move(selection), false);
    if (noActiveLayer) doc.deselectLayers();
    doc.psd = std::move(psdData);
    doc.info = std::move(info);
    doc.textMetadata = std::move(textMetadata);
    doc.gps = std::move(gps);
    doc.camera = std::move(camera);
    doc.xmp = xmp.empty() && doc.psd ? doc.psd->xmp : std::move(xmp);
    doc.sourceJpegQuality = sourceJpegQuality;
    doc.countGroups = std::move(counts);
    doc.notes = std::move(notes);
    doc.slices = std::move(slices);
    doc.guides = std::move(guides);
    // Compositions : les rangs des calques deviennent leurs uid ; un rang hors des calques est oublié
    for (LayerComp* k : [&] {
             std::vector<LayerComp*> all;
             for (LayerComp& x : comps.list) all.push_back(&x);
             if (comps.lastState) all.push_back(&*comps.lastState);
             return all;
         }()) {
        std::erase_if(k->states, [&](const CompLayerState& st) { return st.layer >= static_cast<uint64_t>(doc.layerCount()); });
        for (CompLayerState& st : k->states) st.layer = doc.layer(static_cast<int>(st.layer)).uid;
    }
    doc.comps = std::move(comps);
    // Variables : les rangs des calques deviennent leurs uid ; un rang hors des calques est oublié
    std::erase_if(variables.defs, [&](const VariableDef& d) { return d.layer >= static_cast<uint64_t>(doc.layerCount()); });
    for (VariableDef& d : variables.defs) d.layer = doc.layer(static_cast<int>(d.layer)).uid;
    if (variables.active < -1 || variables.active >= static_cast<int>(variables.dataSets.size())) variables.active = -1;
    doc.variables = std::move(variables);
    doc.timeline = timeline;
    doc.textStyles = std::move(textStyles);
    doc.channels = std::move(channels);
    doc.light = light;
    doc.resolution = resolution;
    doc.pixelAspect = std::move(pixelAspect);
    doc.color = color;
    if (color.table) doc.color.indices = std::move(entries);
    doc.scale = scale;
    doc.ruler = ruler;
    doc.samplers = std::move(samplers);
    doc.maskOverlayColor = overlayColor;
    doc.maskOverlayOpacity = overlayOpacity;
    doc.paths = std::move(paths);
    for (bool one = false; const auto& [i, symmetry] : symmetries) {
        if (i >= doc.paths.size()) continue;
        doc.paths[i].symmetry = symmetry;
        if (one) doc.paths[i].symmetry->active = false; // une seule symétrie en vigueur
        one = one || symmetry.active;
    }
    if (clipRead >= 0 && clipRead < static_cast<int64_t>(doc.paths.size()) && !doc.paths[static_cast<size_t>(clipRead)].work) {
        doc.paths[static_cast<size_t>(clipRead)].clipping = true;
        doc.paths[static_cast<size_t>(clipRead)].flatness = std::min(clipFlatness, 100.0);
    }
    // −2 : le tracé du calque actif (masque vectoriel)
    doc.activePath = (activePathRead >= 0 && activePathRead < static_cast<int>(doc.paths.size())) || activePathRead == -2 ? activePathRead : -1;
    doc.activeCountGroup = doc.countGroups.empty() ? 0 : std::clamp(activeCount, 0, static_cast<int>(doc.countGroups.size()) - 1);
    if (!doc.validTree()) return fail(img::translate("core", "Le fichier est endommagé (imbrication des groupes invalide)."));
    return true;
}

} // namespace

std::vector<uint8_t> encodeDocument(const Document& doc, std::span<const uint8_t> thumbnailPng)
{
    Writer w;
    writeDocument(w, doc, thumbnailPng);
    return std::move(w.out);
}

bool encodeDocument(const Document& doc, const FileSink& sink, std::span<const uint8_t> thumbnailPng)
{
    Writer w(sink);
    writeDocument(w, doc, thumbnailPng);
    w.flush();
    return w.ok();
}

bool encodeDocument(const Document& doc, const StorePiece& store, std::vector<uint8_t>& rest, std::vector<PieceCut>& cuts)
{
    Writer w(store);
    writeDocument(w, doc, {});
    rest = std::move(w.out);
    cuts = std::move(w.cuts);
    return w.ok();
}

std::vector<uint8_t> deflatePiece(std::span<const uint8_t> raw) { return deflated(raw); }

bool decodeDocument(const uint8_t* data, size_t size, Document& doc, std::string& error) { return readDocument(Reader(data, size), doc, error); }
bool decodeDocument(const FileSource& source, Document& doc, std::string& error) { return readDocument(Reader(source), doc, error); }

} // namespace img

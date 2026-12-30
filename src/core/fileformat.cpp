#include "fileformat.h"
#include "psd/psddata.h"
#include "psd/psdmap.h"

#include "depthlink.h"
#include "displacelink.h"
#include "dynamicmask.h"
#include "pathsymmetry.h"
#include "propertylink.h"
#include "parallel.h"
#include "smartobject.h"
#include "rawfile.h"
#include "camerasettings.h"
#include "tilescratch.h"
#include "video.h"

#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <map>
#include <set>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <bit>
#include <cstdlib>
#include <cmath>
#include <cstring>

namespace img {

namespace {

constexpr char kMagic[8] = {'I', 'M', 'A', 'G', 'I', 'N', 'E', '\0'};
// La version 1 ne connaît pas les calques de filtre, la 2 les cartes de Dispersion prises dans le document, la 3 les masques
// composés, la 4 les masques dynamiques, la 5 les plages de fusion par courbes, la 6 les liens par propriété, la 7 les filtres
// ajoutés après la Dispersion, la 8 l'historique, la 9 les filtres de plus de trois réglages, la 10 le lien
// d'un masque filtrant, la 11 la carte de profondeur d'un Flou de l'objectif en calque de filtre, la 12 le calque Développement RAW. Un fichier porte la plus petite version qui suffit à le lire.
constexpr uint32_t kVersion = 13;
constexpr uint64_t kSliceRank = uint64_t{1} << 63;
constexpr uint32_t kVersionWithHistory = 9; // au moins, pour un document qui garde son historique

// Un masque dont un lecteur qui ne connaît pas les masques composés perdrait quelque chose
bool extendedMask(const LayerMask& m) { return !m.more.empty() || m.inverted || m.op != MaskOp::Intersect || !m.name.empty(); }
constexpr uint8_t kSymmetryCurve = 200; // premier type courbe dans « PSYM »
constexpr int64_t kMaxCoord = 1 << 28; // position d'un calque ou d'une tuile, en pixels
constexpr int kMaxGroups = 1000; // groupes l'un dans l'autre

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

std::vector<uint8_t> deflated(std::span<const uint8_t> raw, int level = 6)
{
    uLongf len = compressBound(static_cast<uLong>(raw.size()));
    std::vector<uint8_t> buf(len);
    compress2(buf.data(), &len, raw.data(), static_cast<uLong>(raw.size()), level); // ne peut pas échouer : le tampon est assez grand
    buf.resize(len);
    return buf;
}

class HistoryWriter; // plus bas : un document écrit dans la table de l'historique y désigne ses tuiles par leur rang
class HistoryReader;

// Écrit dans out ou, si un puits est donné, dans ce puits au fur et à mesure : out n'en garde alors que la fin. Si un magasin
// est donné, les gros morceaux y vont, et out garde tout le reste
class Writer {
public:
    Writer() = default;
    explicit Writer(const FileSink& sink) : sink_(&sink) {}
    explicit Writer(const StorePiece& store) : store_(&store) {}
    std::vector<uint8_t> out;
    std::vector<PieceCut> cuts;
    HistoryWriter* history = nullptr;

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
    // Sans magasin seulement : les octets écrits jusqu'ici, et un retour à une position passée
    uint64_t pos() const { return base_ + out.size(); }
    void rewind(uint64_t to)
    {
        if (to >= base_) out.resize(static_cast<size_t>(to - base_));
        else out.clear(), base_ = to;
    }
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
        progress(static_cast<double>(from + count) / static_cast<double>(n));
    }
}

// Lit un tampon, ou une partie d'un fichier resté sur le disque
class Reader {
public:
    Reader(const uint8_t* p, size_t n) : memory_(p), end_(n) {}
    explicit Reader(const FileSource& s) : source_(&s), end_(s.size), ahead_(1 << 12) {}

    HistoryReader* history = nullptr; // d'un état de l'historique ; ses parties l'ont aussi
    uint32_t groups = kMaxGroups;     // groupes l'un dans l'autre, de même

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
template <class Put> bool readHistoryTiles(Reader& c, uint32_t n, Put put); // les mêmes, par leur rang
template <class Make, class Put> bool readTiles(Reader& c, uint32_t n, std::array<size_t, 2> sizes, bool placed, Make make, Put put)
{
    if (c.history) return readHistoryTiles(c, n, put);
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

// ---------------------------------------------------------------- la table de l'historique

// Un flux gardé à part : ses octets, et le rang des gros morceaux qui s'y insèrent, avec leur place
struct HistoryBlob {
    std::vector<uint8_t> bytes;
    std::vector<std::pair<uint64_t, uint32_t>> cuts;
    bool operator==(const HistoryBlob&) const = default;
};

// Ce que le fichier d'un document contient, dans un ordre que sa lecture retrouve : l'historique y prend ce qu'il partage
struct DocumentParts {
    struct Contents {
        std::shared_ptr<const Document> doc;
        std::shared_ptr<const RawSource> raw;
    };
    std::vector<const TileBuffer*> buffers;
    std::vector<const Mask*> masks;
    std::vector<Contents> contents;
    std::vector<std::shared_ptr<const Document>> written; // contenus vidéo, tels que writeDocument les écrit
    void add(const Document& doc)
    {
        std::map<std::pair<uint64_t, const Document*>, bool> met; // écrits une fois, comme par writeDocument
        for (const Layer& l : doc.layers()) {
            buffers.push_back(&l.pixels);
            if (isVideo(l)) {
                std::unordered_set<const Plane*> frames;
                const auto each = [&](const std::vector<VideoFrame>& list) {
                    for (const VideoFrame& f : list)
                        if (frames.insert(f.get()).second) buffers.push_back(&f->pixels);
                };
                each(l.video->frames);
                if (l.video->originals) each(*l.video->originals);
            }
            if (l.mask) l.mask->each([&](const LayerMask& m) { buffers.push_back(&m.pixels); });
            if (l.showsFillRendering()) buffers.push_back(&l.fillRendering->pixels.pixels);
            if (!l.smart) continue;
            if (l.smart->filterMask) buffers.push_back(&l.smart->filterMask->pixels);
            if (!l.smart->contents || !met.emplace(std::pair(l.smart->contentsId, l.smart->contents.get()), true).second) continue;
            contents.push_back({l.smart->contents, l.smart->raw});
            if (std::ranges::any_of(l.smart->contents->layers(), [](const Layer& o) { return o.video != nullptr; })) {
                auto stored = std::make_shared<Document>(*l.smart->contents);
                storeVideo(*stored);
                written.push_back(stored);
                add(*stored);
            } else add(*l.smart->contents);
        }
        for (const AlphaChannel& a : doc.channels) buffers.push_back(&a.plane.pixels);
        if (doc.hasSelection()) masks.push_back(&doc.selection());
        if (doc.color.table && doc.color.indices) masks.push_back(doc.color.indices.get());
    }
};

constexpr size_t kTilePixels = static_cast<size_t>(kTile) * kTile;
constexpr int kHistoryLevel = 3; // les tuiles de l'historique : à 0,5 % près la taille du niveau du document (6), un quart plus vite

// Écrit les états d'un historique à la suite du document. Tout ce qui est partagé n'y va qu'une fois : une tuile, un calque
// inchangé, le contenu d'un objet dynamique, une source RAW, un gros morceau d'octets
class HistoryWriter {
public:
    // Pour chaque genre, ce que désigne un rang de la table : une part du document (le reste est nul), ou des octets écrits ici
    struct TileAt {
        bool mask = false;
        uint32_t buffer = UINT32_MAX; // du document ; key : la clé de la tuile, ou son rang dans un masque
        uint64_t key = 0;
        uint64_t at = 0;
        uint32_t crc = 0;
        PixelFormat format;
        uint8_t grayBytes = 1;
        std::array<uint32_t, SpilledTile::Parts> raw{}, stored{};
    };
    struct PieceAt {
        uint64_t at = 0, size = 0;
        uint32_t crc = 0;
    };
    struct Shared { // un contenu ou une source RAW
        uint32_t contents = UINT32_MAX; // du document
        HistoryBlob blob;
    };

    HistoryWriter(Writer& to, const DocumentParts& doc, uint64_t limit);
    uint32_t tile(const std::shared_ptr<const Tile>& t);
    uint32_t mask(const std::shared_ptr<MaskTile>& t);
    void writeTiles(Writer& w, const TileBuffer& b, const std::vector<uint64_t>& keys);
    uint32_t contents(const std::shared_ptr<const Document>& doc);
    uint32_t raw(const std::shared_ptr<const RawSource>& r);
    uint32_t layer(const std::function<void(Writer&)>& write);
    HistoryBlob blob(const std::function<void(Writer&)>& write);
    // Écrit un état et ce qui lui manque encore. Rien s'il dépasse la limite (sauf always) ou si une de ses tuiles est
    // illisible : tout est alors comme avant lui
    std::optional<HistoryBlob> state(const Document& doc, bool always, bool& unreadable);
    void finish(const Document& doc, const DocumentParts& parts, const std::function<void(Writer&)>& states);
    uint64_t used() const { return to_.pos() - start_ + inTable_; }

private:
    struct Waiting {
        uint32_t rank;
        std::shared_ptr<const Tile> tile;
        std::shared_ptr<const MaskTile> mask;
    };
    enum class Flush { Done, Full, Unreadable };
    Flush flush(bool always);
    uint32_t piece(std::span<const uint8_t> raw, bool deflate, uint64_t& size);
    static void put(Writer& w, const HistoryBlob& b);

    Writer& to_;
    const uint64_t start_, limit_;
    uint64_t inTable_ = 0; // octets que prendra la table
    std::vector<TileAt> tiles_;
    std::vector<PieceAt> pieces_;
    std::vector<HistoryBlob> layers_;
    std::vector<Shared> contents_, raws_;
    std::unordered_map<const void*, uint32_t> knownTiles_, knownContents_, knownRaws_;
    std::unordered_map<const void*, std::pair<uint32_t, uint64_t>> ofDocument_; // tuiles du document : tampon et clé
    std::unordered_map<const void*, uint32_t> contentsOfDocument_;
    std::map<std::array<uint64_t, 4>, uint32_t> pieceRanks_; // empreinte, taille et compression
    std::unordered_multimap<size_t, uint32_t> layerRanks_;
    std::vector<Waiting> waiting_;
};

// Relit la table et rend ce que ses rangs désignent, chaque chose une seule fois
class HistoryReader {
public:
    HistoryReader(const FileSource& file, const HistoryPlace& place, const Document& opened, uint64_t room, SharedScratch* scratch);
    // Lit la table et toutes les tuiles ; faux : abîmé, ou trop grand (tooBig)
    bool open(std::string& error);
    bool states(StoredHistory& out, std::string& error);
    // La part de la mémoire que prennent les tuiles : 2, toutes ; 1, la moitié ; 0, rien. Les autres vont sur le disque de travail
    int share = 2;
    bool spilled = false; // des tuiles y sont parties
    bool full() const { return full_; }

    std::shared_ptr<Tile> tile(uint32_t rank) const { return rank < tiles_.size() ? tiles_[rank] : nullptr; }
    // Un masque sans cette tuile l'a perdue parce qu'elle était vide : give n'est alors pas appelé
    template <class Give> bool mask(uint32_t rank, Give give) const
    {
        if (rank >= tiles_.size() || !isMask_[rank]) return false;
        if (masks_[rank]) give(masks_[rank]);
        return true;
    }
    Reader layer(uint32_t rank);
    const Layer* knownLayer(uint32_t rank, PixelFormat format) const
    {
        const auto it = layers_.find({rank, static_cast<int>(format.mode), static_cast<int>(format.sample)});
        return it == layers_.end() ? nullptr : &it->second;
    }
    void keep(uint32_t rank, PixelFormat format, Layer l) { layers_.emplace(std::tuple(rank, static_cast<int>(format.mode), static_cast<int>(format.sample)), std::move(l)); }
    std::shared_ptr<const Document> contents(uint32_t rank, std::string& why);
    std::shared_ptr<const RawSource> raw(uint32_t rank);
    // Les identifiants du programme qui a écrit deviennent les nôtres, les mêmes dans tous les états et dans le document
    uint64_t uid(uint64_t written)
    {
        const auto [it, fresh] = uids_.try_emplace(written);
        if (fresh) it->second = newLayerUid();
        return it->second;
    }
    uint64_t knownUid(uint64_t written) const
    {
        const auto it = uids_.find(written);
        return it == uids_.end() ? written : it->second;
    }
    uint64_t contentsId(uint64_t written)
    {
        const auto [it, fresh] = contentsIds_.try_emplace(written);
        if (fresh) it->second = SmartObject().contentsId;
        return it->second;
    }
    bool spend(uint64_t bytes)
    {
        if (bytes > room_) return !(full_ = true);
        room_ -= bytes;
        return true;
    }
    bool spend(const Layer& l) { return spend(1024 + 64 * static_cast<uint64_t>(l.pixels.tiles().size())); } // une copie du calque
    // Une tuile que la lecture même doit voir, ou que History ne relirait pas : elle quitte le disque de travail
    bool wake(Tile& t)
    {
        if (!t.away) return true;
        const auto& raw = t.away->raw;
        return spend(uint64_t{raw[0]} + raw[1] + raw[2] + raw[3]) && fetchPixels(t);
    }
    bool wake(const TileBuffer& b)
    {
        return std::ranges::all_of(b.tiles(), [this](const auto& one) { return wake(*one.second); });
    }
    static std::string tooBig() { return img::translate("core", "L'historique de ce fichier demande plus de mémoire que cet ordinateur ne peut lui en donner."); }

private:
    struct SharedAt {
        uint32_t contents = UINT32_MAX;
        HistoryBlob blob;
    };
    Reader reader(const HistoryBlob& b);
    bool blob(Reader& c, HistoryBlob& out);
    bool state(Reader& c, StoredState& out, std::string& error);

    const FileSource& file_;
    const HistoryPlace place_;
    const Document& opened_;
    DocumentParts parts_;
    SharedScratch* const scratch_;
    uint64_t room_;
    bool full_ = false;
    std::vector<uint8_t> table_;
    uint64_t statesAt_ = 0;
    std::vector<std::shared_ptr<Tile>> tiles_;
    std::vector<std::shared_ptr<MaskTile>> masks_; // au même rang
    std::vector<uint8_t> isMask_;
    std::vector<HistoryWriter::PieceAt> pieces_;
    std::vector<HistoryBlob> layerBlobs_;
    std::vector<SharedAt> contentsAt_, rawsAt_;
    std::map<std::tuple<uint32_t, int, int>, Layer> layers_;
    std::map<uint32_t, std::shared_ptr<const Document>> contents_;
    std::map<uint32_t, std::shared_ptr<const RawSource>> raws_;
    uint32_t below_ = UINT32_MAX; // un contenu ne tient que ceux qui le précèdent dans la table
    std::unordered_map<uint64_t, uint64_t> uids_, contentsIds_;
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> held_; // les flux en cours de lecture
};

template <class Put> bool readHistoryTiles(Reader& c, uint32_t n, Put put)
{
    if (n > c.left() / 12) c.fail();
    for (uint32_t i = 0; i < n && c.ok(); ++i) {
        const int tx = c.i32(), ty = c.i32();
        std::shared_ptr<Tile> t = c.history->tile(c.u32());
        if (std::abs(static_cast<int64_t>(tx)) > kMaxCoord / kTile || std::abs(static_cast<int64_t>(ty)) > kMaxCoord / kTile) return false;
        if (!t) c.fail();
        else put(tx, ty, std::move(t));
    }
    return true;
}

// Une tuile dont les valeurs exactes sont dans un autre format que celui du document (nullptr : l'image 8 bits suffit) les perd
std::shared_ptr<Tile> exactAs(std::shared_ptr<Tile> t, const DocumentColor* c)
{
    if (!t->native || (c && t->native->format == c->format)) return t;
    auto plain = std::make_shared<Tile>(nullptr);
    plain->px = t->px;
    return plain;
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
    d->live = layer.smart || layer.text;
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
    if (w.history) return w.history->writeTiles(w, b, keys);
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

std::optional<std::string> readString(Reader& c)
{
    const uint32_t n = c.u32();
    if (!c.ok() || n > c.left()) return std::nullopt;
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
    if (w.history) return w.history->writeTiles(w, b, keys);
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
    if (!color || b.tiles().empty() || w.history) return; // une tuile de l'historique a déjà ses valeurs exactes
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
            if (w.history) w.u32(w.history->mask(m.tiles()[static_cast<size_t>(ty) * m.tilesX() + tx]));
            else w.compressed(t->v.data(), t->v.size());
        }
    }
}
bool readMask(Reader& r, Mask& m)
{
    const uint32_t tiles = r.u32();
    for (uint32_t i = 0; i < tiles && r.ok(); ++i) {
        const int tx = r.i32(), ty = r.i32();
        if (r.history) {
            if (!r.history->mask(r.u32(), [&](std::shared_ptr<MaskTile> t) { m.setTile(tx, ty, std::move(t)); })) return false;
            continue;
        }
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
        if (w.history) {
            w.u32(w.history->tile(t));
            continue;
        }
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
        if (c.history) {
            auto known = c.history->tile(c.u32());
            if (!known || !c.history->wake(*known)) return nullptr;
            tiles.push_back(exactAs(std::move(known), color.format.plainRgb8() ? nullptr : &color));
            continue;
        }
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

// Un calque Développement RAW, du document ou du contenu d'un objet dynamique : une version antérieure dirait le fichier endommagé
bool hasDevelopLayer(const Document& doc)
{
    return std::ranges::any_of(doc.layers(), [](const Layer& l) {
        return (l.adjustment && l.adjustment->kind == Adjustment::Kind::CameraRaw) || (l.smart && l.smart->contents && hasDevelopLayer(*l.smart->contents));
    });
}

// La version d'un document est la plus ancienne qui le montre juste
uint32_t versionOf(const Document& doc)
{
    if (hasDevelopLayer(doc)) return 13;
    if (std::ranges::any_of(doc.layers(), hasDepthLink)) return 12;
    uint32_t version = sharesProperties(doc.layers()) ? 7 : hasBlendCurves(doc) ? 6 : 1;
    if (version == 7 && std::ranges::any_of(doc.layers(), [](const Layer& l) { return l.shared && (l.shared.parts & ShareFilterMask); })) return 11;
    for (const Layer& l : doc.layers()) {
        if (l.filterLayer && l.filterLayer->kind > FilterLayer::Kind::NtscColors) return 10;
        if (l.filterLayer && l.filterLayer->kind > FilterLayer::Kind::Displace) version = 8;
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

void writeRaw(Writer& w, const RawSource& raw)
{
    w.u8(static_cast<uint8_t>(static_cast<uint8_t>(raw.method) | (raw.cameraLook ? 4 : 0))); // 4 : le rendu de l'appareil photo
    writeString(w, raw.name);
    writeString(w, crEncode(raw.settings));
    const auto& r = raw.crop;
    for (double v : {r.left, r.top, r.right, r.bottom, r.angle}) w.f64(v);
    w.bytes(raw.bytes->data(), raw.bytes->size());
}
std::shared_ptr<const RawSource> readRaw(Reader& c)
{
    auto raw = std::make_shared<RawSource>();
    const auto method = c.u8();
    const auto name = readString(c), settings = readString(c);
    if (!name || !settings || (method & ~4) > 2) return nullptr;
    const auto decoded = crDecode(*settings);
    raw->crop = {c.f64(), c.f64(), c.f64(), c.f64(), c.f64()};
    if (!decoded || !raw->crop.valid() || !c.ok() || c.left() < 16 || c.left() > (2ull << 30)) return nullptr;
    raw->method = RawDemosaic(method & 3);
    raw->cameraLook = method & 4;
    raw->name = *name;
    raw->settings = *decoded;
    const size_t size = c.left();
    const auto* data = c.take(size);
    if (!data) return nullptr;
    raw->bytes = std::make_shared<const std::vector<uint8_t>>(data, data + size);
    return raw;
}

// version : du fichier entier, si l'historique le suit
void writeDocument(Writer& w, const Document& source, std::span<const uint8_t> thumbnailPng, uint32_t version = 0)
{
    // Les retouches de l'image affichée vont d'abord dans la pile de leur calque vidéo
    Document stored;
    const bool video = !w.history && std::any_of(source.layers().begin(), source.layers().end(), [](const Layer& l) { return l.video != nullptr; });
    if (video) storeVideo(stored = source);
    const Document& doc = video ? stored : source;
    w.bytes(kMagic, 8);
    w.u32(version ? version : versionOf(doc));
    // Une copie de secours prise avant leur calcul. Les tuiles d'un état de l'historique peuvent être sur le disque : il n'y a
    // que ce qu'il dit lui-même
    const std::vector<int> stale = w.history ? std::vector<int>() : staleDisplaceLinks(doc);
    const StaleMasks staleMasks = w.history ? StaleMasks() : staleDynamicMasks(doc);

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
    if (doc.sourceWebpQuality >= 0 && doc.sourceWebpQuality <= 100) {
        c = w.beginChunk("WEBQ");
        w.u8(static_cast<uint8_t>(doc.sourceWebpQuality));
        w.endChunk(c);
    }
    if (doc.psdMerged) {
        c = w.beginChunk("PSDM");
        w.u8(*doc.psdMerged);
        w.endChunk(c);
    }
    if (!(doc.color == DocumentColor{})) { // une ancienne version ignore le bloc : elle lit l'image 8 bits
        c = w.beginChunk("COLR");
        writeColor(w, doc.color);
        w.endChunk(c);
    }

    const bool shares = sharesProperties(doc.layers());
    const auto writeLayer = [&](Writer& w, const Layer& l) {
        uint64_t c = 0;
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
        if (!doc.color.format.plainRgb8() && !keys.empty() && !w.history) {
            c = w.beginChunk("LNAT");
            w.u32(static_cast<uint32_t>(keys.size()));
            writePixelTiles(w, l.pixels, keys, false, &doc.color);
            w.endChunk(c);
        }

        if (isVideo(l)) {
            writeVideo(w, *l.video, doc.color);
            if (l.video->start > 0) { // le début du plan (une ancienne version ignore le bloc)
                c = w.beginChunk("LVST");
                w.u32(static_cast<uint32_t>(l.video->start));
                w.endChunk(c);
            }
        }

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
            w.u8(static_cast<uint8_t>((l.vmask->inverted ? 1 : 0) | (l.vmask->enabled ? 2 : 0) | (l.vmask->linked ? 4 : 0) | (l.shape ? 8 : 0) | (l.shape && l.alignEdges ? 16 : 0) | (l.unfilled() ? 32 : 0)));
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
            if (l.psd) { // césure et espacements de départ voulus : la relecture ne reprend pas ceux du PSD (psd::restoreHyphenation)
                c = w.beginChunk("LTXK");
                w.u8(1); // le Tsume et le Cylindre aussi ; vide dans un fichier d'avant eux
                w.endChunk(c);
            }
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
            // Sa taille prédéfinie, même vide quand un bloc PSD d'origine en dit une autre
            if (!l.artboard->preset.empty() || l.psd) {
                c = w.beginChunk("LABP");
                w.bytes(reinterpret_cast<const uint8_t*>(l.artboard->preset.data()), l.artboard->preset.size());
                w.endChunk(c);
            }
        }
        if (l.fromArtboard) w.endChunk(w.beginChunk("LFAB")); // pris dans un plan de travail ; sans contenu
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
            w.u8(sm.method ? static_cast<uint8_t>(*sm.method) : sm.drawn ? static_cast<uint8_t>(16 + static_cast<int>(*sm.drawn)) : 255); // 16 et plus : la préférence du dernier dessin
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
            if (w.history) {
                w.u8(2);
                w.u32(sm.contents ? w.history->contents(sm.contents) + 1 : 0);
                written = true;
            } else for (const Layer& o : doc.layers()) {
                if (&o == &l) break;
                written = written || (o.smart && o.smart->contentsId == sm.contentsId && o.smart->contents == sm.contents);
            }
            if (!w.history) w.u8(written || !sm.contents ? 1 : 0);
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
                writeRaw(w, *sm.raw);
                w.endChunk(c);
            }
            if (w.history && sm.raw && sm.raw->bytes) {
                c = w.beginChunk("LSRR");
                w.u32(w.history->raw(sm.raw));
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
            for (float v : l.filterLayer->more) w.f64(v);
            w.endChunk(c);
            if (l.filterLayer->displacement) {
                c = w.beginChunk("LFDM");
                writeDisplaceLink(w, doc, *l.filterLayer->displacement, isStale);
                w.endChunk(c);
            }
            if (l.filterLayer->depth) {
                const DepthLink& link = *l.filterLayer->depth;
                const int channel = depthChannel(doc, link), layer = link.source == DepthLink::Source::Mask ? layerIndex(doc, link.layer) : -1;
                const int rank = channel >= 0 ? channel + 1 : layer >= 0 && doc.layer(layer).mask ? layer + 1 : 0;
                c = w.beginChunk("LFDP");
                w.u8(static_cast<uint8_t>(rank ? link.source : DepthLink::Source::Frozen));
                w.u32(static_cast<uint32_t>(rank));
                if (!rank) {
                    w.i32(link.x);
                    w.i32(link.y);
                    w.f64(link.scaleX);
                    w.f64(link.scaleY);
                    writeLayerMask(w, link.values);
                }
                w.endChunk(c);
                if (!rank) writeCoverageTiles(w, "LFDN", link.values.pixels, doc.color.format.sample);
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
    };
    const auto weight = [](const Layer& l) { return 1.0 + static_cast<double>(l.pixels.tiles().size()); };
    double all = 0, before = 0;
    for (const Layer& l : doc.layers()) all += weight(l);
    for (const Layer& l : doc.layers()) {
        if (!w.history) {
            const ProgressPart part(before / all, (before + weight(l)) / all);
            writeLayer(w, l);
            before += weight(l);
            progress(1);
            continue;
        }
        const uint32_t rank = w.history->layer([&](Writer& apart) { writeLayer(apart, l); });
        c = w.beginChunk("LREF");
        w.u32(rank);
        w.u64(l.uid);
        w.endChunk(c);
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
                // Un type courbe après 200 : une ancienne version y lit le tracé lui-même
                w.u8(s->preset ? static_cast<uint8_t>(*s->preset) : s->curve ? static_cast<uint8_t>(kSymmetryCurve + static_cast<uint8_t>(*s->curve)) : 255);
                w.i32(s->count.value_or(-1));
                w.u8(s->active ? 1 : 0);
            }
            w.endChunk(c);
        }
    }
    // La symétrie d'après le tracé d'un calque : le rang de ce calque (une ancienne version ignore le bloc)
    for (int i = 0; i < doc.layerCount() && doc.symmetryLayer; ++i)
        if (doc.layer(i).uid == doc.symmetryLayer) {
            c = w.beginChunk("LSYM");
            w.u32(static_cast<uint32_t>(i));
            w.endChunk(c);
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

    // Tranches (une ancienne version ignore le bloc) : identifiant, origine, calque suivi, type, rectangle, textes. Le calque
    // est donné par son rang plus un sous kSliceRank : ses identifiants changent à chaque ouverture. Une ancienne version n'y
    // reconnaît aucun calque. Un état de l'historique garde l'identifiant, écrit avec ses calques
    if (!doc.slices.empty()) {
        c = w.beginChunk("SLIC");
        w.u32(static_cast<uint32_t>(doc.slices.size()));
        for (const Slice& sl : doc.slices) {
            w.u32(sl.id);
            w.u8(static_cast<uint8_t>(sl.origin));
            w.u8(static_cast<uint8_t>(sl.kind));
            const int rank = w.history || sl.origin != Slice::Origin::Layer ? -1 : layerIndex(doc, sl.layerUid);
            const uint64_t followed = rank < 0 ? sl.layerUid : kSliceRank | static_cast<uint64_t>(rank + 1);
            w.u32(static_cast<uint32_t>(followed & 0xffffffffu));
            w.u32(static_cast<uint32_t>(followed >> 32));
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
    // Point zéro des règles (une ancienne version ignore le bloc)
    if (doc.rulerZero != std::array<double, 2>{0, 0}) {
        c = w.beginChunk("RZRO");
        for (const double v : doc.rulerZero) w.f64(v);
        w.endChunk(c);
    }
    // Un état de l'historique : d'où vient sa géométrie, pour Comparer avec l'original (une ancienne version ignore le bloc)
    if (w.history && doc.fromOpened) {
        c = w.beginChunk("FROM");
        for (const double v : *doc.fromOpened) w.f64(v);
        w.f64(doc.openedSize.x);
        w.f64(doc.openedSize.y);
        w.u8(doc.openedSize.method);
        w.u8(doc.openedSize.scaleStyles ? 1 : 0);
        w.i32(doc.openedSize.noise);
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
    if (doc.exif && !doc.exif->empty()) {
        c = w.beginChunk("EXIF");
        w.bytes(doc.exif->data(), doc.exif->size());
        w.endChunk(c);
    }
    if (doc.pngStereo == 0 || doc.pngStereo == 1) {
        c = w.beginChunk("STER");
        w.u8(static_cast<uint8_t>(doc.pngStereo));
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
    std::vector<size_t> boardPresets;       // plans de travail sans bloc LABP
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
    std::optional<std::array<double, 9>> fromOpened; // d'un état de l'historique
    Document::OpenedSize openedSize;
    std::array<double, 2> rulerZero{0, 0};
    std::array<uint8_t, 3> overlayColor{255, 0, 0}; // options d'affichage du masque de fusion
    std::vector<std::array<int, 3>> samplers;       // échantillonnages de couleur
    uint8_t overlayOpacity = 50;
    std::shared_ptr<psd::DocumentData> psdData;
    Document::FileInfo info;
    TextMetadata textMetadata;
    GpsRows gps;
    CameraRows camera;
    std::shared_ptr<const std::vector<uint8_t>> exif;
    std::string xmp;
    int sourceJpegQuality = 0, sourceWebpQuality = -1, pngStereo = -1;
    std::optional<bool> psdMerged;
    std::vector<NamedPath> paths;
    int activePathRead = -1;
    int64_t clipRead = -1; // tracé de détourage
    std::vector<std::pair<uint32_t, PathSymmetry>> symmetries; // tracés de symétrie, par rang
    std::optional<uint32_t> symmetryLayer;                     // calque de symétrie, par rang
    double clipFlatness = 0;
    PlainTiles plainTiles;
    std::vector<Reader> outer;                               // un état de l'historique : d'où l'on est entré dans un de ses calques
    std::vector<std::pair<uint32_t, size_t>> freshLayers;    // ses calques lus ici pour la première fois : rang dans la table, et ici
    std::unordered_set<uint64_t> uids;
    std::map<size_t, int> settledTexts; // les textes enregistrés avec leur césure et leurs espacements ; 1 : avec leur Tsume et leur Cylindre
    std::vector<uint64_t> layerUids; // de ses calques, dans l'ordre
    std::vector<std::pair<uint32_t, Layer>> keptLayers;
    // Une tuile de l'historique garde ses valeurs exactes si elles sont du format attendu, et le tampon prend sa couleur
    const auto exactTiles = [&](TileBuffer& b, const std::shared_ptr<const DocumentColor>& as) {
        if (!r.history) return;
        std::vector<std::pair<uint64_t, std::shared_ptr<Tile>>> other;
        for (const auto& [k, t] : b.tiles()) {
            // Partie sur le disque avec les valeurs exactes d'un autre format : il faut son image
            const bool apart = t->away && t->away->raw[SpilledTile::Native] && !(as && t->away->format == as->format);
            if (apart && !r.history->wake(*t)) return r.fail();
            if (auto fit = exactAs(t, as.get()); fit != t) other.emplace_back(k, std::move(fit));
        }
        for (auto& [k, t] : other) b.setTile(tileKeyX(k), tileKeyY(k), std::move(t));
        b.setColor(as);
    };
    const auto pixelColor = [&]() -> std::shared_ptr<const DocumentColor> { return color.format.plainRgb8() ? nullptr : std::make_shared<const DocumentColor>(color); };
    const auto pixelTile = [](TileParts& p) {
        auto t = std::make_shared<Tile>(nullptr);
        t->px = std::move(p.raw[0]);
        return t;
    };

    while (r.ok() && !ended) {
        if (r.left() == 0) {
            if (outer.empty()) break;
            r = std::move(outer.back()); // le calque est lu
            outer.pop_back();
            if (layers.size() != freshLayers.back().second + 1) return fail(img::translate("core", "Le fichier est endommagé (calque illisible)."));
            keptLayers.emplace_back(freshLayers.back().first, layers.back());
            continue;
        }
        const uint32_t tag = r.u32();
        const uint64_t len = r.u64();
        if (!r.ok() || len > r.left()) return fail(img::translate("core", "Le fichier est tronqué."));
        Reader c = r.part(len);
        const auto is = [tag](const char* name) {
            for (int i = 0; i < 4; ++i)
                if (static_cast<uint8_t>(name[i]) != static_cast<uint8_t>(tag >> (8 * i))) return false;
            return true;
        };

        if (r.history && is("LREF")) {
            const uint32_t rank = c.u32();
            const uint64_t uid = r.history->uid(c.u64());
            if (!haveHead || !outer.empty() || !c.ok() || !uids.insert(uid).second) return fail(img::translate("core", "Le fichier est endommagé (calque illisible)."));
            layerUids.push_back(uid);
            if (const Layer* known = r.history->knownLayer(rank, color.format)) {
                if (!r.history->spend(*known)) return fail(HistoryReader::tooBig());
                layers.push_back(*known);
            } else {
                Reader inside = r.history->layer(rank);
                if (!inside.ok() || inside.left() == 0) return fail(img::translate("core", "Le fichier est endommagé (calque illisible)."));
                freshLayers.emplace_back(rank, layers.size());
                outer.push_back(std::exchange(r, std::move(inside)));
            }
        } else if (is("HEAD")) {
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
        } else if (is("WEBQ") && c.left()) {
            const int quality = c.u8();
            if (quality <= 100) sourceWebpQuality = quality;
        } else if (is("PSDM") && c.left()) {
            psdMerged = c.u8() != 0;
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
        } else if (is("LMNT") || is("LMNX") || is("ACNT") || is("LSFN") || is("LFDN")) {
            const bool more = is("LMNX"), mask = more || is("LMNT"), filter = is("LSFN"), depth = is("LFDN");
            if (more && (layers.empty() || !layers.back().mask || layers.back().mask->more.empty())) return fail(img::translate("core", "Le fichier est endommagé (masque sans calque)."));
            if (depth ? layers.empty() || !hasDepthLink(layers.back()) : filter ? layers.empty() || !layers.back().smart || !layers.back().smart->filterMask : mask ? layers.empty() || !layers.back().mask : channels.empty()) return fail(img::translate("core", "Le fichier est endommagé (masque sans calque)."));
            SmartObject sm;
            if (filter) sm = *layers.back().smart;
            FilterLayer lens;
            DepthLink map;
            if (depth) lens = *layers.back().filterLayer, map = *lens.depth;
            TileBuffer& px = depth ? map.values.pixels : filter ? sm.filterMask->pixels : more ? layers.back().mask->more.back().pixels : mask ? layers.back().mask->pixels : channels.back().plane.pixels;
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
            if (depth) {
                lens.depth = std::make_shared<const DepthLink>(std::move(map));
                layers.back().filterLayer = std::make_shared<const FilterLayer>(std::move(lens));
            }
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
                           [&](int tx, int ty, std::shared_ptr<Tile> t) { l.pixels.setTile(tx, ty, color.format.plainRgb8() && !r.history ? plainTiles.shared(std::move(t)) : std::move(t)); }))
                return fail(img::translate("core", "Le fichier est endommagé (position d'une tuile invalide)."));
            if (!c.ok()) return fail(img::translate("core", "Le fichier est endommagé (pixels d'un calque illisibles)."));
            exactTiles(l.pixels, pixelColor());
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
                if (depth > r.groups) return fail(img::translate("core", "Le fichier est endommagé (imbrication des groupes invalide)."));
                l.depth = static_cast<int>(depth);
                if (c.left() >= 1) l.fillOpacity = c.u8();
                if (c.left() >= 1) l.color = std::min<uint8_t>(c.u8(), 11);
                if (c.left() >= 4) l.link = c.u32();
            }
            layers.push_back(std::move(l));
        } else if (is("LVID")) {
            if (layers.empty() || !(layers.back().video = readVideo(c, color)))
                return fail(img::translate("core", "Le fichier est endommagé (images d'un calque vidéo illisibles)."));
        } else if (is("LVST")) {
            const uint32_t start = c.u32();
            if (c.ok() && !layers.empty() && layers.back().video && start <= static_cast<uint32_t>(kMaxTimelineFrames)) {
                VideoData v = *layers.back().video;
                v.start = static_cast<int>(start);
                layers.back().video = std::make_shared<const VideoData>(std::move(v));
            }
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
            exactTiles(m.pixels, coverageColor(color.format.sample));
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
            exactTiles(m.pixels, coverageColor(color.format.sample));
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
            layers.back().noFill = layers.back().shape && (flags & 32);
        } else if (is("LTXT")) {
            if (layers.empty()) return fail(img::translate("core", "Le fichier est endommagé (texte sans calque)."));
            const auto text = decodeText(c.take(c.left()), static_cast<size_t>(len));
            if (!text) return fail(img::translate("core", "Le fichier est endommagé (calque de texte illisible)."));
            layers.back().text = std::make_shared<const TextContent>(*text);
        } else if (is("LTXK")) {
            if (!layers.empty()) settledTexts[layers.size() - 1] = c.left() > 0 ? c.u8() : 0;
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
            }, [&](int tx, int ty, std::shared_ptr<Tile> t) { shown.pixels.pixels.setTile(tx, ty, r.history ? std::move(t) : plainTiles.shared(std::move(t))); });
            if (!good || !c.ok()) return fail(img::translate("core", "Le fichier est endommagé (pixels d'un calque illisibles)."));
            if (r.history && !r.history->wake(shown.pixels.pixels)) return fail(HistoryReader::tooBig());
            exactTiles(shown.pixels.pixels, pixelColor());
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
            boardPresets.push_back(layers.size() - 1);
        } else if (is("LFAB")) {
            if (!layers.empty()) layers.back().fromArtboard = layers.back().group;
        } else if (is("LABP")) {
            if (layers.empty() || !layers.back().artboard) return fail(img::translate("core", "Le fichier est endommagé (plan de travail sans groupe)."));
            const size_t size = c.left();
            if (const uint8_t* b = c.take(size)) layers.back().artboard->preset.assign(reinterpret_cast<const char*>(b), size);
            std::erase(boardPresets, layers.size() - 1);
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
                const uint8_t* b = c.take(n);
                if (!b) return false;
                out.assign(reinterpret_cast<const char*>(b), n);
                return true;
            };
            if (!text(sm.fileName) || !text(sm.linkedPath)) return bad();
            if (const uint8_t method = c.u8(); method != 255) (method >= 16 ? sm.drawn : sm.method) = static_cast<Resample>(std::min<uint8_t>(method % 16, method >= 16 ? 5 : 2));
            if (const uint8_t st = c.u8(); st > 0 && st <= 11) sm.stackMode = static_cast<StackStat>(st - 1);
            sm.originX = c.i32();
            sm.originY = c.i32();
            const uint32_t steps = c.u32();
            if (steps > c.left()) return bad();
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
            const uint8_t known = c.u8();
            if (r.history) {
                const uint32_t rank = c.u32();
                if (known != 2 || !c.ok()) return bad();
                std::string why;
                if (rank && !(sm.contents = r.history->contents(rank - 1, why))) return fail(why.empty() ? img::translate("core", "Le fichier est endommagé (objet dynamique illisible).") : why);
                sm.contentsId = r.history->contentsId(fileId);
            } else if (known == 1) { // même contenu qu'une occurrence déjà lue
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
            std::shared_ptr<const RawSource> raw = readRaw(c);
            if (!raw) return bad();
            auto sm = std::make_shared<SmartObject>(*layers.back().smart);
            rawSources[sm->contentsId] = sm->raw = std::move(raw);
            layers.back().smart = std::move(sm);
        } else if (r.history && is("LSRR")) {
            std::shared_ptr<const RawSource> raw = !layers.empty() && layers.back().smart ? r.history->raw(c.u32()) : nullptr;
            if (!raw) return fail(img::translate("core", "Le fichier est endommagé (source RAW illisible)."));
            auto sm = std::make_shared<SmartObject>(*layers.back().smart);
            sm->raw = std::move(raw);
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
                exactTiles(m.pixels, coverageColor(color.format.sample));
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
                        auto v = readString(c);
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
            filter.more.resize(FilterLayer::moreCount(filter.kind));
            for (float& v : filter.more) v = static_cast<float>(c.f64());
            // La carte d'un Flou de l'objectif est dans le bloc suivant (LFDP)
            const bool mapped = version >= 12 && filter.kind == FilterLayer::Kind::LensBlur && filter.more[1] == 2;
            FilterLayer without = filter;
            if (mapped) without.more[1] = 0;
            if (!c.ok() || c.left() || version < 2 || layers.empty() || layers.back().filterLayer || !(mapped ? without : filter).valid() ||
                (filter.kind == FilterLayer::Kind::Displace && version < 3) || (filter.kind > FilterLayer::Kind::Displace && version < 8) ||
                (filter.kind > FilterLayer::Kind::NtscColors && version < 10))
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
        } else if (is("LFDP")) {
            const auto bad = [&] { return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible).")); };
            if (layers.empty() || !layers.back().filterLayer || layers.back().filterLayer->depth) return bad();
            FilterLayer filter = *layers.back().filterLayer;
            DepthLink link;
            const uint8_t source = c.u8();
            link.layer = c.u32();
            if (!c.ok() || source > static_cast<uint8_t>(DepthLink::Source::Mask)) return bad();
            link.source = static_cast<DepthLink::Source>(source);
            if (link.source == DepthLink::Source::Frozen) {
                link.layer = 0;
                link.x = c.i32();
                link.y = c.i32();
                link.scaleX = c.f64();
                link.scaleY = c.f64();
                const auto fits = [](double v) { return v >= 1e-6 && v <= 1e6; };
                std::string why;
                if (!c.ok() || std::abs(static_cast<int64_t>(link.x)) > kMaxCoord || std::abs(static_cast<int64_t>(link.y)) > kMaxCoord || !fits(link.scaleX) || !fits(link.scaleY)) return bad();
                if (!readLayerMask(c, link.values, why)) return fail(why);
                exactTiles(link.values.pixels, coverageColor(color.format.sample));
            }
            filter.depth = std::make_shared<const DepthLink>(std::move(link));
            if (!filter.valid()) return bad();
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
            if (n > c.left() / 17) return fail(img::translate("core", "Le fichier est endommagé (comptage illisible)."));
            activeCount = static_cast<int>(c.u32());
            for (uint32_t i = 0; i < n && c.ok(); ++i) {
                CountGroup g;
                const uint32_t len = c.u32();
                if (len > c.left()) return fail(img::translate("core", "Le fichier est endommagé (comptage illisible)."));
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
                else if (preset >= kSymmetryCurve && preset <= kSymmetryCurve + static_cast<uint8_t>(SymmetryCurve::Parallel)) s.curve = static_cast<SymmetryCurve>(preset - kSymmetryCurve);
                if (count >= 0) s.count = count;
                s.active = c.u8() != 0;
                if (c.ok()) symmetries.emplace_back(at, s);
            }
        } else if (is("LSYM")) {
            if (const uint32_t at = c.u32(); c.ok()) symmetryLayer = at;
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
                if (r.history) sl.layerUid = r.history->knownUid(sl.layerUid);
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
                const bool known = mode % Document::kSamplerRange < Document::kSamplerModes && mode / Document::kSamplerRange < Document::kSamplerRanges;
                samplers.push_back({x, y, known ? mode : 0});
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
        } else if (is("FROM") && r.history) {
            std::array<double, 9> m;
            for (double& v : m) v = c.f64();
            Document::OpenedSize size;
            size.x = c.f64(), size.y = c.f64();
            size.method = std::min(c.u8(), static_cast<uint8_t>(Resample::Automatic));
            size.scaleStyles = c.u8() != 0;
            size.noise = std::clamp(c.i32(), 0, 100);
            if (c.ok() && std::ranges::all_of(m, [](double v) { return std::isfinite(v); }) && size.x > 0 && size.y > 0 && std::isfinite(size.x) && std::isfinite(size.y)) {
                fromOpened = m;
                openedSize = size;
            }
        } else if (is("RZRO")) {
            const double x = c.f64(), y = c.f64();
            if (c.ok() && std::isfinite(x) && std::isfinite(y) && std::max(std::abs(x), std::abs(y)) <= Document::kMaxRulerZero) rulerZero = {x, y};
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
        } else if (is("EXIF")) {
            const size_t length = c.left();
            if (const uint8_t* bytes = c.take(length)) exif = std::make_shared<const std::vector<uint8_t>>(bytes, bytes + length);
        } else if (is("STER")) {
            if (const int mode = c.u8(); c.ok() && mode <= 1) pngStereo = mode;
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
        if (l.filterLayer && (!l.filterLayer->valid() || l.group || l.background || l.clipped || l.adjustment || l.fill || l.smart || l.text || l.shape || !l.pixels.bounds().empty()))
            return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible)."));
    for (const auto& [layer, n] : moreMasks)
        if (!layers[layer - 1].mask || layers[layer - 1].mask->more.size() != n) return fail(img::translate("core", "Le fichier est endommagé (masques composés illisibles)."));
    if (!haveHead || layers.empty() || layers.size() != expectedLayers) return fail(img::translate("core", "Le fichier est endommagé (calques manquants)."));
    if (r.history) {
        if (layerUids.size() != layers.size() || !outer.empty()) return fail(img::translate("core", "Le fichier est endommagé (calques manquants)."));
        for (size_t i = 0; i < layers.size(); ++i) layers[i].uid = layerUids[i];
        for (auto& [rank, l] : keptLayers) r.history->keep(rank, color.format, std::move(l));
    }

    // Un fichier d'avant ce champ n'avait le nom de la taille prédéfinie que dans le bloc du PSD d'origine
    for (const size_t i : boardPresets)
        if (layers[i].psd && layers[i].artboard) layers[i].artboard->preset = psd::artboardPreset(*layers[i].psd);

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
    if (r.history)
        for (AlphaChannel& a : channels) exactTiles(a.plane.pixels, coverageColor(color.format.sample));
    // Cartes de profondeur : le rang de la couche ou du calque dont le masque sert. Des masques composés se réunissent ici
    if (r.history)
        for (const Layer& l : layers) {
            const DepthLink* link = hasDepthLink(l) ? l.filterLayer->depth.get() : nullptr;
            if (!link || link->source != DepthLink::Source::Mask || link->layer < 1 || link->layer > layers.size() || !layers[link->layer - 1].mask) continue;
            const LayerMask& mask = *layers[link->layer - 1].mask;
            bool read = true;
            if (mask.composed() || mask.inverted) mask.each([&](const LayerMask& m) { read = read && r.history->wake(m.pixels); });
            if (!read) return fail(HistoryReader::tooBig());
        }
    if (!resolveDepthRanks(layers, channels, {0, 0, width, height})) return fail(img::translate("core", "Le fichier est endommagé (calque de filtre illisible)."));
    doc = Document(width, height);
    doc.restore(std::move(layers), active, std::move(selection), false);
    if (noActiveLayer) doc.deselectLayers();
    doc.psd = std::move(psdData);
    psd::restoreHyphenation(doc, settledTexts);
    doc.info = std::move(info);
    doc.textMetadata = std::move(textMetadata);
    doc.exif = std::move(exif);
    doc.gps = std::move(gps);
    doc.camera = std::move(camera);
    doc.xmp = xmp.empty() && doc.psd ? doc.psd->xmp : std::move(xmp);
    doc.sourceJpegQuality = sourceJpegQuality;
    doc.sourceWebpQuality = sourceWebpQuality;
    doc.psdMerged = psdMerged;
    doc.pngStereo = pngStereo;
    doc.countGroups = std::move(counts);
    doc.notes = std::move(notes);
    // Tranches d'après un calque : le rang devient son uid. Un ancien fichier n'a que l'identifiant d'une autre session : le calque
    // suivi est le seul dont le contenu remplit la tranche ; s'il n'y en a pas un seul, elle reste en place
    for (Slice& s : slices) {
        if (r.history || s.origin != Slice::Origin::Layer) continue;
        const uint64_t rank = s.layerUid & kSliceRank ? s.layerUid & ~kSliceRank : 0;
        const bool old = !(s.layerUid & kSliceRank);
        s.layerUid = rank && rank <= static_cast<uint64_t>(doc.layerCount()) ? doc.layer(static_cast<int>(rank - 1)).uid : 0;
        if (!old) continue;
        int found = 0;
        for (const Layer& l : doc.layers())
            if (contentBounds(l) == s.rect && ++found == 1) s.layerUid = l.uid;
        if (found != 1) s.layerUid = 0;
    }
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
    doc.rulerZero = rulerZero;
    if (r.history) doc.fromOpened = fromOpened, doc.openedSize = openedSize;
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
    if (symmetryLayer && *symmetryLayer < static_cast<uint32_t>(doc.layerCount())) {
        doc.symmetryLayer = doc.layer(static_cast<int>(*symmetryLayer)).uid;
        if (activeSymmetryPath(doc) >= 0 || !activeSymmetry(doc)) doc.symmetryLayer = 0; // une seule symétrie en vigueur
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

// ---------------------------------------------------------------- l'historique

constexpr char kHistoryMark[8] = {'I', 'M', 'A', 'G', 'H', 'I', 'S', 'T'};
constexpr uint32_t kHistoryVersion = 1;
constexpr uint64_t kHistoryEnd = 32; // les octets qui situent la table

uint32_t crcOf(std::span<const uint8_t> b)
{
    uLong c = crc32(0, nullptr, 0);
    while (!b.empty()) { // uInt
        const auto part = b.first(std::min<size_t>(b.size(), size_t{1} << 30));
        c = crc32(c, part.data(), static_cast<uInt>(part.size()));
        b = b.subspan(part.size());
    }
    return static_cast<uint32_t>(c);
}

// Deux morceaux d'octets du même document : une empreinte de 128 bits suffit à dire qu'ils sont pareils
std::array<uint64_t, 2> fingerprint(std::span<const uint8_t> b)
{
    uint64_t p = 0x9E3779B97F4A7C15u ^ b.size(), q = 0xC2B2AE3D27D4EB4Fu + b.size();
    for (size_t i = 0; i < b.size(); i += 8) {
        uint64_t v = 0;
        std::memcpy(&v, b.data() + i, std::min<size_t>(8, b.size() - i));
        p = std::rotl(p ^ v, 29) * 0xBF58476D1CE4E5B9u;
        q = std::rotl(q + v, 37) * 0x94D049BB133111EBu;
        p ^= p >> 31;
        q ^= q >> 27;
    }
    return {p, q};
}

HistoryWriter::HistoryWriter(Writer& to, const DocumentParts& doc, uint64_t limit) : to_(to), start_(to.pos()), limit_(limit)
{
    for (uint32_t i = 0; i < doc.buffers.size(); ++i)
        for (const auto& [k, t] : doc.buffers[i]->tiles()) ofDocument_.try_emplace(t.get(), i, k);
    for (uint32_t i = 0; i < doc.masks.size(); ++i)
        for (size_t k = 0; k < doc.masks[i]->tiles().size(); ++k)
            if (const auto& t = doc.masks[i]->tiles()[k]) ofDocument_.try_emplace(t.get(), i, k);
    for (uint32_t i = 0; i < doc.contents.size(); ++i) {
        contentsOfDocument_.try_emplace(doc.contents[i].doc.get(), i);
        if (doc.contents[i].raw) contentsOfDocument_.try_emplace(doc.contents[i].raw.get(), i);
    }
}

uint32_t HistoryWriter::tile(const std::shared_ptr<const Tile>& t)
{
    const auto [it, fresh] = knownTiles_.try_emplace(t.get(), static_cast<uint32_t>(tiles_.size()));
    if (!fresh) return it->second;
    TileAt& e = tiles_.emplace_back();
    inTable_ += 56;
    if (const auto own = ofDocument_.find(t.get()); own != ofDocument_.end()) std::tie(e.buffer, e.key) = own->second;
    else waiting_.push_back({it->second, t, {}});
    return it->second;
}

uint32_t HistoryWriter::mask(const std::shared_ptr<MaskTile>& t)
{
    const auto [it, fresh] = knownTiles_.try_emplace(t.get(), static_cast<uint32_t>(tiles_.size()));
    if (!fresh) return it->second;
    TileAt& e = tiles_.emplace_back();
    e.mask = true;
    inTable_ += 56;
    if (const auto own = ofDocument_.find(t.get()); own != ofDocument_.end()) std::tie(e.buffer, e.key) = own->second;
    else waiting_.push_back({it->second, {}, t});
    return it->second;
}

void HistoryWriter::writeTiles(Writer& w, const TileBuffer& b, const std::vector<uint64_t>& keys)
{
    for (const uint64_t k : keys) {
        w.i32(tileKeyX(k));
        w.i32(tileKeyY(k));
        w.u32(tile(b.tiles().at(k)));
    }
}

uint32_t HistoryWriter::piece(std::span<const uint8_t> raw, bool deflate, uint64_t& size)
{
    const auto print = fingerprint(raw);
    const auto [it, fresh] = pieceRanks_.try_emplace({print[0], print[1], raw.size(), deflate ? 1u : 0u}, static_cast<uint32_t>(pieces_.size()));
    if (fresh) {
        std::vector<uint8_t> packed;
        if (deflate) raw = packed = deflated(raw);
        pieces_.push_back({to_.pos() - start_, raw.size(), crcOf(raw)});
        inTable_ += 20;
        to_.bytes(raw.data(), raw.size());
    }
    size = pieces_[it->second].size;
    return it->second;
}

HistoryBlob HistoryWriter::blob(const std::function<void(Writer&)>& write)
{
    std::vector<uint32_t> ranks;
    const StorePiece store = [&](std::span<const uint8_t> raw, bool deflate) -> std::optional<uint64_t> {
        uint64_t size = 0;
        ranks.push_back(piece(raw, deflate, size));
        return size;
    };
    Writer w(store);
    w.history = this;
    write(w);
    HistoryBlob b{std::move(w.out), {}};
    for (size_t i = 0; i < ranks.size(); ++i) b.cuts.emplace_back(w.cuts[i].at, ranks[i]);
    inTable_ += 12 + b.bytes.size() + 12 * b.cuts.size();
    return b;
}

uint32_t HistoryWriter::contents(const std::shared_ptr<const Document>& doc)
{
    if (const auto it = knownContents_.find(doc.get()); it != knownContents_.end()) return it->second;
    Shared s;
    if (const auto own = contentsOfDocument_.find(doc.get()); own != contentsOfDocument_.end()) s.contents = own->second;
    else s.blob = blob([&](Writer& w) { writeDocument(w, *doc, {}); });
    contents_.push_back(std::move(s)); // ceux qu'il contient le précèdent
    inTable_ += 5;
    return knownContents_[doc.get()] = static_cast<uint32_t>(contents_.size() - 1);
}

uint32_t HistoryWriter::raw(const std::shared_ptr<const RawSource>& r)
{
    if (const auto it = knownRaws_.find(r.get()); it != knownRaws_.end()) return it->second;
    Shared s;
    if (const auto own = contentsOfDocument_.find(r.get()); own != contentsOfDocument_.end()) s.contents = own->second;
    else s.blob = blob([&](Writer& w) { writeRaw(w, *r); });
    raws_.push_back(std::move(s));
    inTable_ += 5;
    return knownRaws_[r.get()] = static_cast<uint32_t>(raws_.size() - 1);
}

uint32_t HistoryWriter::layer(const std::function<void(Writer&)>& write)
{
    HistoryBlob b = blob(write);
    const uint64_t own = 12 + b.bytes.size() + 12 * b.cuts.size();
    const size_t key = std::hash<std::string_view>{}({reinterpret_cast<const char*>(b.bytes.data()), b.bytes.size()});
    const auto [from, to] = layerRanks_.equal_range(key);
    for (auto it = from; it != to; ++it)
        if (layers_[it->second] == b) {
            inTable_ -= own;
            return it->second;
        }
    layers_.push_back(std::move(b));
    layerRanks_.emplace(key, static_cast<uint32_t>(layers_.size() - 1));
    return static_cast<uint32_t>(layers_.size() - 1);
}

HistoryWriter::Flush HistoryWriter::flush(bool always)
{
    struct Packed {
        std::array<std::vector<uint8_t>, SpilledTile::Parts> part;
        TileAt e;
        bool read = true;
    };
    const size_t batch = 2 * threadCount();
    for (size_t from = 0; from < waiting_.size(); from += batch) {
        const size_t count = std::min(batch, waiting_.size() - from);
        std::vector<Packed> packed(count);
        parallelFor(count, [&](size_t i) {
            Packed& p = packed[i];
            const Waiting& one = waiting_[from + i];
            const auto pack = [&p](SpilledTile::Part k, std::span<const uint8_t> raw) {
                p.part[k] = deflated(raw, kHistoryLevel);
                p.e.raw[k] = static_cast<uint32_t>(raw.size());
                p.e.stored[k] = static_cast<uint32_t>(p.part[k].size());
            };
            if (one.mask) {
                MaskTile read; // partie sur le disque de travail : relue à part, l'historique n'en change pas
                read.away = placeOf(*one.mask);
                const bool apart = read.away != nullptr;
                if (apart) read.v.clear();
                p.read = fetchPixels(read);
                if (p.read) pack(SpilledTile::Gray, apart ? read.v : one.mask->v);
            } else {
                Tile read(nullptr);
                read.away = placeOf(*one.tile);
                const bool apart = read.away != nullptr;
                p.read = fetchPixels(read);
                if (p.read) {
                    const Tile& t = apart ? read : *one.tile;
                    if (!t.px.empty()) pack(SpilledTile::Px, t.px);
                    if (t.native) pack(SpilledTile::Native, shuffleNative(*t.native)), p.e.format = t.native->format;
                    if (t.native && t.nativeProxy) pack(SpilledTile::Proxy, *t.nativeProxy);
                    if (t.gray) pack(SpilledTile::Gray, t.gray->v), p.e.grayBytes = static_cast<uint8_t>(t.gray->bytes);
                }
            }
        });
        for (size_t i = 0; i < count; ++i) {
            Packed& p = packed[i];
            if (!p.read) return Flush::Unreadable;
            uint64_t size = 0;
            for (const auto& v : p.part) size += v.size();
            if (!always && used() + size > limit_) return Flush::Full;
            TileAt& e = tiles_[waiting_[from + i].rank];
            p.e.mask = e.mask;
            p.e.at = to_.pos() - start_;
            uLong crc = crc32(0, nullptr, 0);
            for (const auto& v : p.part) {
                if (v.empty()) continue;
                crc = crc32(crc, v.data(), static_cast<uInt>(v.size()));
                to_.bytes(v.data(), v.size());
            }
            p.e.crc = static_cast<uint32_t>(crc);
            e = p.e;
        }
        if (!to_.ok()) return Flush::Done; // le disque refuse : l'enregistrement échoue de toute façon
    }
    return Flush::Done;
}

std::optional<HistoryBlob> HistoryWriter::state(const Document& doc, bool always, bool& unreadable)
{
    const uint64_t at = to_.pos(), inTable = inTable_;
    const size_t tiles = tiles_.size(), pieces = pieces_.size(), layers = layers_.size(), contents = contents_.size(), raws = raws_.size();
    HistoryBlob b = blob([&](Writer& w) { writeDocument(w, doc, {}); });
    Flush done = !always && used() > limit_ ? Flush::Full : flush(always);
    if (done == Flush::Done && !always && used() > limit_) done = Flush::Full;
    if (done == Flush::Done) {
        waiting_.clear();
        return b;
    }
    unreadable = done == Flush::Unreadable;
    // Ce qu'il est seul à tenir s'en va avec lui
    waiting_.clear();
    std::erase_if(knownTiles_, [&](const auto& k) { return k.second >= tiles; });
    std::erase_if(knownContents_, [&](const auto& k) { return k.second >= contents; });
    std::erase_if(knownRaws_, [&](const auto& k) { return k.second >= raws; });
    std::erase_if(pieceRanks_, [&](const auto& k) { return k.second >= pieces; });
    std::erase_if(layerRanks_, [&](const auto& k) { return k.second >= layers; });
    tiles_.resize(tiles);
    pieces_.resize(pieces);
    layers_.resize(layers);
    contents_.resize(contents);
    raws_.resize(raws);
    to_.rewind(at);
    inTable_ = inTable;
    return std::nullopt;
}

void HistoryWriter::put(Writer& w, const HistoryBlob& b)
{
    w.u64(b.bytes.size());
    w.bytes(b.bytes.data(), b.bytes.size());
    w.u32(static_cast<uint32_t>(b.cuts.size()));
    for (const auto& [at, rank] : b.cuts) {
        w.u64(at);
        w.u32(rank);
    }
}

void HistoryWriter::finish(const Document& doc, const DocumentParts& parts, const std::function<void(Writer&)>& states)
{
    Writer t;
    // Le document relu doit avoir les mêmes parts
    t.u32(static_cast<uint32_t>(parts.buffers.size()));
    t.u32(static_cast<uint32_t>(parts.masks.size()));
    t.u32(static_cast<uint32_t>(parts.contents.size()));
    t.u32(static_cast<uint32_t>(doc.layerCount()));
    for (const Layer& l : doc.layers()) {
        t.u64(l.uid);
        t.u64(l.smart ? l.smart->contentsId : 0);
    }
    t.u32(static_cast<uint32_t>(tiles_.size()));
    for (const TileAt& e : tiles_) {
        const bool own = e.buffer != UINT32_MAX;
        t.u8(static_cast<uint8_t>((own ? 1 : 0) | (e.mask ? 2 : 0)));
        if (own) {
            t.u32(e.buffer);
            t.u64(e.key);
            continue;
        }
        t.u64(e.at);
        t.u32(e.crc);
        t.u8(static_cast<uint8_t>(e.format.mode));
        t.u8(static_cast<uint8_t>(e.format.sample));
        t.u8(e.grayBytes);
        for (size_t k = 0; k < SpilledTile::Parts; ++k) {
            t.u32(e.raw[k]);
            t.u32(e.stored[k]);
        }
    }
    t.u32(static_cast<uint32_t>(pieces_.size()));
    for (const PieceAt& e : pieces_) {
        t.u64(e.at);
        t.u64(e.size);
        t.u32(e.crc);
    }
    t.u32(static_cast<uint32_t>(layers_.size()));
    for (const HistoryBlob& b : layers_) put(t, b);
    for (const auto* list : {&contents_, &raws_}) {
        t.u32(static_cast<uint32_t>(list->size()));
        for (const Shared& s : *list) {
            t.u8(s.contents != UINT32_MAX ? 1 : 0);
            if (s.contents != UINT32_MAX) t.u32(s.contents);
            else put(t, s.blob);
        }
    }
    states(t);
    const uint64_t at = to_.pos() - start_;
    to_.bytes(t.out.data(), t.out.size());
    to_.u64(at);
    to_.u64(t.out.size());
    to_.u32(crcOf(t.out));
    to_.u32(kHistoryVersion);
    to_.bytes(kHistoryMark, 8);
}

// Le nombre de pas entre chaque état et le courant, dans l'ordre où ils s'écrivent. Un état d'une branche est plus loin que celui
// d'où elle part : ce qui est laissé ne coupe jamais une suite
struct HistoryRow {
    const StoredState* state = nullptr;
    int branch = -1; // rang de la branche, −1 : la liste
    size_t at = 0;
    uint64_t steps = 0;
};
std::vector<HistoryRow> rowsByDistance(const StoredHistory& h)
{
    std::unordered_map<uint64_t, uint64_t> steps;
    std::vector<HistoryRow> rows;
    const auto add = [&](const StoredState& s, int branch, size_t at, uint64_t n) {
        steps[s.id] = n;
        rows.push_back({&s, branch, at, n});
    };
    for (size_t i = 0; i < h.states.size(); ++i) add(h.states[i], -1, i, static_cast<uint64_t>(std::abs(static_cast<int64_t>(i) - h.index)));
    std::vector<bool> done(h.branches.size());
    for (bool more = true; more;) {
        more = false;
        for (size_t b = 0; b < h.branches.size(); ++b) {
            const StoredBranch& from = h.branches[b];
            if (done[b] || (from.fork && !steps.contains(*from.fork))) continue;
            const uint64_t start = from.fork ? steps[*from.fork] : static_cast<uint64_t>(h.index) + 1;
            for (size_t i = 0; i < from.states.size(); ++i) add(from.states[i], static_cast<int>(b), i, start + i + 1);
            done[b] = more = true;
        }
    }
    std::ranges::stable_sort(rows, {}, &HistoryRow::steps);
    return rows;
}

void writeState(Writer& t, const StoredState& s, const std::vector<uint64_t>& visibility, const HistoryBlob& b)
{
    writeString(t, s.label);
    t.u64(s.id);
    t.u8(s.change);
    t.u8(s.origin ? 1 : 0);
    t.u64(s.origin.value_or(0));
    t.u32(static_cast<uint32_t>(visibility.size()));
    for (const uint64_t uid : visibility) t.u64(uid);
    t.u64(s.symmetryLayer);
    t.u64(b.bytes.size());
    t.bytes(b.bytes.data(), b.bytes.size());
    t.u32(static_cast<uint32_t>(b.cuts.size()));
    for (const auto& [at, rank] : b.cuts) {
        t.u64(at);
        t.u32(rank);
    }
}

void writeHistory(Writer& w, const Document& doc, const StoredHistory& h, uint64_t limit, HistorySaved& saved)
{
    const uint64_t chunk = w.beginChunk("HIST");
    DocumentParts parts;
    parts.add(doc);
    HistoryWriter to(w, parts, limit);
    std::unordered_map<const StoredState*, HistoryBlob> kept;
    const auto take = [&](const StoredState& s, bool always) {
        if (kept.contains(&s)) return true;
        bool unreadable = false;
        std::optional<HistoryBlob> b = to.state(s.doc, always, unreadable);
        if (unreadable) ++saved.unreadable;
        if (b) kept.emplace(&s, std::move(*b));
        return b.has_value();
    };
    const std::vector<HistoryRow> rows = rowsByDistance(h);
    take(h.states[static_cast<size_t>(h.index)], true);
    const auto source = [&](const std::optional<uint64_t>& id) {
        for (const HistoryRow& r : rows)
            if (id && r.state->id == *id) take(*r.state, false);
    };
    const std::optional<uint64_t> shown = h.sourceSnapshot ? h.sourceSnapshot : h.sourceState ? std::nullopt : h.openSnapshot;
    if (!h.sourceSnapshot) source(h.sourceState);
    for (const StoredSnapshot& s : h.snapshots)
        if (shown == s.id) take(s.state, false);
    for (const StoredSnapshot& s : h.snapshots) take(s.state, false);
    for (size_t i = 0; i < rows.size(); ++i) {
        if (!take(*rows[i].state, false)) break; // tous les suivants sont plus loin
        progress(static_cast<double>(i + 1) / static_cast<double>(rows.size()));
    }

    std::unordered_map<uint64_t, std::optional<uint64_t>> parent; // d'un état laissé : celui d'avant lui
    const auto standing = [&](std::optional<uint64_t> id) {
        for (size_t n = 0; id && parent.contains(*id) && n <= parent.size(); ++n) id = parent[*id];
        return id && parent.contains(*id) ? std::nullopt : id;
    };
    const auto list = [&](Writer& t, const std::vector<StoredState>& states, std::optional<uint64_t> before) {
        uint32_t n = 0;
        for (const StoredState& s : states) n += kept.contains(&s) ? 1 : 0;
        t.u32(n);
        std::vector<uint64_t> eyes; // changés par des étapes laissées : la suivante les franchit
        for (const StoredState& s : states) {
            eyes.insert(eyes.end(), s.visibility.begin(), s.visibility.end());
            const auto b = kept.find(&s);
            if (b == kept.end()) {
                parent[s.id] = before;
                ++saved.left;
            } else {
                std::ranges::sort(eyes);
                eyes.erase(std::unique(eyes.begin(), eyes.end()), eyes.end());
                writeState(t, s, eyes, b->second);
                eyes.clear();
                ++saved.states;
            }
            before = s.id;
        }
    };
    const auto optional = [](Writer& t, const std::optional<uint64_t>& id) {
        t.u8(id ? 1 : 0);
        t.u64(id.value_or(0));
    };
    to.finish(doc, parts, [&](Writer& t) {
        int index = 0;
        for (int i = 0; i < h.index; ++i) index += kept.contains(&h.states[static_cast<size_t>(i)]) ? 1 : 0;
        list(t, h.states, std::nullopt);
        t.u32(static_cast<uint32_t>(index));
        t.u64(h.branch);
        writeString(t, h.branchName);
        const auto lasting = [&](const StoredBranch& b) { return std::ranges::any_of(b.states, [&](const StoredState& s) { return kept.contains(&s); }); };
        t.u32(static_cast<uint32_t>(std::ranges::count_if(h.branches, lasting)));
        std::vector<std::vector<uint8_t>> states; // les points de départ se décident une fois connus tous les états laissés
        for (const StoredBranch& b : h.branches) {
            Writer own;
            list(own, b.states, b.fork);
            states.push_back(std::move(own.out));
        }
        for (size_t i = 0; i < h.branches.size(); ++i) {
            const StoredBranch& b = h.branches[i];
            if (!lasting(b)) continue;
            t.u64(b.id);
            writeString(t, b.name);
            optional(t, standing(b.fork));
            optional(t, b.at && !parent.contains(*b.at) ? b.at : std::nullopt);
            t.bytes(states[i].data(), states[i].size());
        }
        std::vector<const StoredSnapshot*> snapshots;
        for (const StoredSnapshot& s : h.snapshots)
            if (kept.contains(&s.state)) snapshots.push_back(&s);
        saved.snapshots = static_cast<int>(snapshots.size());
        saved.snapshotsLeft = static_cast<int>(h.snapshots.size() - snapshots.size());
        const auto there = [&](const std::optional<uint64_t>& id) { return id && std::ranges::any_of(snapshots, [&](const StoredSnapshot* s) { return s->id == *id; }); };
        t.u32(static_cast<uint32_t>(snapshots.size()));
        for (const StoredSnapshot* s : snapshots) {
            t.u64(s->id);
            writeString(t, s->name);
            writeState(t, s->state, s->state.visibility, kept.at(&s->state));
        }
        optional(t, there(h.openSnapshot) ? h.openSnapshot : std::nullopt);
        optional(t, h.sourceState);
        optional(t, h.sourceSnapshot);
        optional(t, h.keptSource && !parent.contains(*h.keptSource) ? h.keptSource : std::nullopt);
    });
    w.endChunk(chunk);
    saved.bytes = w.pos() - chunk;
}

HistoryReader::HistoryReader(const FileSource& file, const HistoryPlace& place, const Document& opened, uint64_t room, SharedScratch* scratch)
    : file_(file), place_(place), opened_(opened), scratch_(scratch), room_(room)
{
    parts_.add(opened);
}

bool HistoryReader::blob(Reader& c, HistoryBlob& out)
{
    const uint64_t n = c.u64();
    const uint8_t* b = n <= c.left() ? c.take(n) : nullptr;
    if (!b) return false;
    out.bytes.assign(b, b + n);
    const uint32_t cuts = c.u32();
    if (!c.ok() || cuts > c.left() / 12) return false;
    uint64_t last = 0;
    for (uint32_t i = 0; i < cuts; ++i) {
        const uint64_t at = c.u64();
        const uint32_t rank = c.u32();
        if (at < last || at > n || rank >= pieces_.size()) return false;
        out.cuts.emplace_back(last = at, rank);
    }
    return c.ok();
}

bool HistoryReader::open(std::string& error)
{
    const auto bad = [&error] {
        error = img::translate("core", "L'historique de ce fichier est endommagé.");
        return false;
    };
    const uint64_t size = place_.size;
    std::array<uint8_t, kHistoryEnd> end;
    if (size < kHistoryEnd || size > file_.size || place_.at > file_.size - size || !file_.read(place_.at + size - kHistoryEnd, end)) return bad();
    Reader e(end.data(), end.size());
    const uint64_t at = e.u64(), length = e.u64();
    const uint32_t crc = e.u32();
    if (std::memcmp(end.data() + 24, kHistoryMark, 8) != 0) return bad();
    if (e.u32() != kHistoryVersion) {
        error = img::translate("core", "Ce fichier vient d'une version plus récente d'Imagine.");
        return false;
    }
    const uint64_t body = size - kHistoryEnd;
    if (at > body || length != body - at) return bad();
    if (!spend(length) || length > SIZE_MAX / 2) {
        error = tooBig();
        return false;
    }
    table_.resize(static_cast<size_t>(length));
    if (!file_.read(place_.at + at, table_) || crcOf(table_) != crc) return bad();

    Reader t(table_.data(), table_.size());
    if (t.u32() != parts_.buffers.size() || t.u32() != parts_.masks.size() || t.u32() != parts_.contents.size() ||
        t.u32() != static_cast<uint32_t>(opened_.layerCount())) return bad();
    for (const Layer& l : opened_.layers()) {
        const uint64_t uid = t.u64(), contents = t.u64();
        if (!uids_.emplace(uid, l.uid).second) return bad();
        if (l.smart && contents) contentsIds_.emplace(contents, l.smart->contentsId);
    }
    const uint32_t tiles = t.u32();
    if (!t.ok() || tiles > t.left() / 13) return bad();
    std::vector<HistoryWriter::TileAt> table(tiles);
    tiles_.resize(tiles);
    masks_.resize(tiles);
    isMask_.resize(tiles);
    std::vector<uint32_t> here; // à lire dans ce bloc
    uint64_t pixels = 0;        // ce que prendront leurs tuiles, sans les sélections
    for (uint32_t i = 0; i < tiles; ++i) {
        HistoryWriter::TileAt& a = table[i];
        const uint8_t flags = t.u8();
        a.mask = (flags & 2) != 0;
        isMask_[i] = a.mask;
        if (flags > 3) return bad();
        if (flags & 1) {
            a.buffer = t.u32();
            a.key = t.u64();
            if (a.mask) {
                if (!t.ok() || a.buffer >= parts_.masks.size() || a.key >= parts_.masks[a.buffer]->tiles().size()) return bad();
                masks_[i] = parts_.masks[a.buffer]->tiles()[static_cast<size_t>(a.key)];
                continue;
            }
            if (!t.ok() || a.buffer >= parts_.buffers.size()) return bad();
            const auto& own = parts_.buffers[a.buffer]->tiles();
            const auto it = own.find(a.key);
            if (it == own.end()) return bad();
            tiles_[i] = it->second;
            continue;
        }
        a.at = t.u64();
        a.crc = t.u32();
        const uint8_t mode = t.u8(), sample = t.u8();
        a.grayBytes = t.u8();
        uint64_t raw = 0, stored = 0;
        for (size_t k = 0; k < SpilledTile::Parts; ++k) {
            raw += a.raw[k] = t.u32();
            stored += a.stored[k] = t.u32();
            if ((a.raw[k] == 0) != (a.stored[k] == 0)) return bad();
        }
        if (!t.ok() || mode > static_cast<uint8_t>(ColorMode::Duotone) || sample > static_cast<uint8_t>(SampleType::F32) || a.at > at || stored > at - a.at) return bad();
        a.format = {static_cast<ColorMode>(mode), static_cast<SampleType>(sample)};
        const uint32_t px = a.raw[SpilledTile::Px], native = a.raw[SpilledTile::Native], proxy = a.raw[SpilledTile::Proxy], gray = a.raw[SpilledTile::Gray];
        if (a.grayBytes != 1 && a.grayBytes != 2 && a.grayBytes != 4) return bad();
        const bool grayOnly = gray == kTilePixels * a.grayBytes && !px && !native && !proxy;
        const bool image = px == kTilePixels * 4 && !gray && (!native || native == kTilePixels * static_cast<size_t>(a.format.pixelBytes())) && (!proxy || (native && proxy == kTilePixels * 4));
        if (a.mask ? !grayOnly || a.grayBytes != 1 : !grayOnly && !image) return bad();
        if (!spend(256 + (a.mask ? raw : 0))) {
            error = tooBig();
            return false;
        }
        if (!a.mask) pixels += raw;
        here.push_back(i);
    }
    // Trop pour la mémoire : la moitié de la place aux premières, celles des états proches du courant (writeHistory), et les autres
    // sur le disque de travail. Les sélections, légères, restent
    std::vector<uint8_t> away;
    if (pixels > room_) share = std::min(share, 1);
    if (share == 2) spend(pixels);
    else if (!scratch_) {
        full_ = true;
        error = tooBig();
        return false;
    } else {
        away.resize(tiles);
        uint64_t most = share == 1 ? room_ / 2 : 0;
        for (const uint32_t i : here) {
            const HistoryWriter::TileAt& a = table[i];
            const uint64_t raw = uint64_t{a.raw[0]} + a.raw[1] + a.raw[2] + a.raw[3];
            if (a.mask) continue;
            if (raw > most) most = 0, away[i] = 1;
            else most -= raw, spend(raw);
        }
    }
    const uint32_t pieces = t.u32();
    if (!t.ok() || pieces > t.left() / 20) return bad();
    for (uint32_t i = 0; i < pieces; ++i) {
        HistoryWriter::PieceAt p;
        p.at = t.u64();
        p.size = t.u64();
        p.crc = t.u32();
        if (p.at > at || p.size > at - p.at) return bad();
        pieces_.push_back(p);
    }
    const uint32_t layers = t.u32();
    if (!t.ok() || layers > t.left() / 12) return bad();
    layerBlobs_.resize(layers);
    for (HistoryBlob& b : layerBlobs_)
        if (!blob(t, b)) return bad();
    for (auto* list : {&contentsAt_, &rawsAt_}) {
        const uint32_t n = t.u32();
        if (!t.ok() || n > t.left() / 5) return bad();
        list->resize(n);
        for (SharedAt& s : *list) {
            if (t.u8()) s.contents = t.u32();
            else if (!blob(t, s.blob)) return bad();
            if (!t.ok() || (s.contents != UINT32_MAX && s.contents >= parts_.contents.size())) return bad();
        }
    }
    statesAt_ = table_.size() - t.left();

    // Les tuiles, dans l'ordre du fichier, par lots : lues d'un trait, décompressées sur plusieurs cœurs
    std::ranges::sort(here, {}, [&](uint32_t i) { return table[i].at; });
    const size_t batch = 4 * threadCount();
    std::vector<uint8_t> bytes;
    for (size_t from = 0; from < here.size(); from += batch) {
        cancellationPoint();
        const size_t count = std::min(batch, here.size() - from);
        std::vector<std::vector<uint8_t>> packed(count);
        for (size_t i = 0; i < count; ++i) {
            const HistoryWriter::TileAt& a = table[here[from + i]];
            packed[i].resize(static_cast<size_t>(uint64_t{a.stored[0]} + a.stored[1] + a.stored[2] + a.stored[3]));
            if (!file_.read(place_.at + a.at, packed[i])) return bad();
        }
        std::atomic<bool> good = true, memory = true;
        parallelFor(count, [&](size_t i) {
            const uint32_t rank = here[from + i];
            const HistoryWriter::TileAt& a = table[rank];
            if (crcOf(packed[i]) != a.crc) {
                good = false;
                return;
            }
            try { // hors d'un fil, une exception arrêterait le programme
                size_t in = 0;
                const auto take = [&](SpilledTile::Part k, std::vector<uint8_t>& out) {
                    out.resize(a.raw[k]);
                    const bool ok = Reader::inflated(std::span(packed[i]).subspan(in, a.stored[k]), out.data(), out.size());
                    in += a.stored[k];
                    return ok;
                };
                bool ok = true;
                if (a.mask) {
                    auto m = std::make_shared<MaskTile>();
                    ok = take(SpilledTile::Gray, m->v);
                    masks_[rank] = std::move(m);
                } else {
                    auto tile = std::make_shared<Tile>(nullptr);
                    if (a.raw[SpilledTile::Px]) ok = take(SpilledTile::Px, tile->px);
                    if (ok && a.raw[SpilledTile::Native]) {
                        std::vector<uint8_t> split;
                        ok = take(SpilledTile::Native, split);
                        auto n = std::make_shared<NativePixels>(a.format);
                        if (ok) unshuffleNative(split, *n);
                        tile->native = std::move(n);
                    }
                    if (ok && a.raw[SpilledTile::Proxy]) {
                        auto v = std::make_shared<std::vector<uint8_t>>();
                        ok = take(SpilledTile::Proxy, *v);
                        tile->nativeProxy = std::move(v);
                    }
                    if (ok && a.raw[SpilledTile::Gray]) {
                        auto g = std::make_shared<GrayTile>();
                        g->bytes = a.grayBytes;
                        ok = take(SpilledTile::Gray, g->v);
                        tile->gray = std::move(g);
                    }
                    tiles_[rank] = std::move(tile);
                }
                if (!ok) good = false;
            } catch (const std::bad_alloc&) {
                memory = false;
            }
        });
        if (!memory) throw std::bad_alloc();
        if (!good) return bad();
        if (away.empty()) continue;
        LoosePixels loose;
        for (size_t i = 0; i < count; ++i) {
            const uint32_t rank = here[from + i];
            if (!away[rank]) continue;
            cancellationPoint();
            std::shared_ptr<const SpilledTile> put = scratch_->put(*tiles_[rank]);
            if (!put) { // ni la mémoire ni le disque
                full_ = false; // un autre partage n'y ferait rien
                error = tooBig();
                return false;
            }
            takePixels(*tiles_[rank], std::move(put), loose);
            spilled = true;
        }
        loose.release();
    }
    return true;
}

// Le flux entier en mémoire, ses morceaux à leur place
Reader HistoryReader::reader(const HistoryBlob& b)
{
    uint64_t size = b.bytes.size();
    bool ok = true;
    for (const auto& [at, rank] : b.cuts) {
        size += pieces_[rank].size;
        ok = ok && size <= room_;
    }
    auto all = std::make_shared<std::vector<uint8_t>>();
    if (ok && (ok = spend(size))) {
        all->reserve(static_cast<size_t>(size));
        size_t from = 0;
        for (const auto& [at, rank] : b.cuts) {
            all->insert(all->end(), b.bytes.begin() + static_cast<std::ptrdiff_t>(from), b.bytes.begin() + static_cast<std::ptrdiff_t>(at));
            from = static_cast<size_t>(at);
            const HistoryWriter::PieceAt& p = pieces_[rank];
            const size_t start = all->size();
            all->resize(start + static_cast<size_t>(p.size));
            const auto part = std::span(*all).subspan(start);
            ok = ok && file_.read(place_.at + p.at, part) && crcOf(part) == p.crc;
        }
        all->insert(all->end(), b.bytes.begin() + static_cast<std::ptrdiff_t>(from), b.bytes.end());
    } else full_ = true;
    Reader r(all->data(), all->size());
    r.history = this;
    if (!ok) r.fail();
    held_.push_back(std::move(all));
    return r;
}

Reader HistoryReader::layer(uint32_t rank)
{
    if (rank < layerBlobs_.size()) return reader(layerBlobs_[rank]);
    Reader none(nullptr, 0);
    none.fail();
    return none;
}

std::shared_ptr<const Document> HistoryReader::contents(uint32_t rank, std::string& why)
{
    if (rank >= contentsAt_.size() || rank >= below_) return nullptr;
    if (const auto it = contents_.find(rank); it != contents_.end()) return it->second;
    const SharedAt& s = contentsAt_[rank];
    std::shared_ptr<const Document> found;
    if (s.contents != UINT32_MAX) found = parts_.contents[s.contents].doc;
    else {
        if (smartNesting >= 16) return nullptr;
        ++smartNesting;
        const uint32_t was = std::exchange(below_, rank);
        auto doc = std::make_shared<Document>();
        const bool ok = readDocument(reader(s.blob), *doc, why);
        below_ = was;
        --smartNesting;
        if (!ok) return nullptr;
        found = std::move(doc);
    }
    contents_.emplace(rank, found);
    return found;
}

std::shared_ptr<const RawSource> HistoryReader::raw(uint32_t rank)
{
    if (rank >= rawsAt_.size()) return nullptr;
    std::shared_ptr<const RawSource>& known = raws_[rank];
    if (known) return known;
    const SharedAt& s = rawsAt_[rank];
    if (s.contents != UINT32_MAX) return known = parts_.contents[s.contents].raw;
    Reader c = reader(s.blob);
    return known = c.ok() ? readRaw(c) : nullptr;
}

bool HistoryReader::state(Reader& c, StoredState& out, std::string& error)
{
    const auto bad = [&error] {
        error = img::translate("core", "L'historique de ce fichier est endommagé.");
        return false;
    };
    const auto label = readString(c);
    if (!label) return bad();
    out.label = *label;
    out.id = c.u64();
    out.change = c.u8();
    const bool origin = c.u8() != 0;
    if (const uint64_t id = c.u64(); origin) out.origin = id;
    const uint32_t eyes = c.u32();
    if (!c.ok() || eyes > c.left() / 8) return bad();
    for (uint32_t i = 0; i < eyes; ++i) out.visibility.push_back(uid(c.u64()));
    const uint64_t symmetry = c.u64();
    HistoryBlob b;
    if (!blob(c, b)) return bad();
    std::string why;
    cancellationPoint();
    if (!readDocument(reader(b), out.doc, why)) {
        if (!full_) return bad();
        error = tooBig();
        return false;
    }
    held_.clear();
    if (symmetry) out.symmetryLayer = knownUid(symmetry);
    return true;
}

bool HistoryReader::states(StoredHistory& h, std::string& error)
{
    const auto bad = [&error] {
        error = img::translate("core", "L'historique de ce fichier est endommagé.");
        return false;
    };
    Reader c(table_.data() + statesAt_, table_.size() - static_cast<size_t>(statesAt_));
    const auto list = [&](std::vector<StoredState>& to) {
        const uint32_t n = c.u32();
        if (!c.ok() || n > c.left() / 42) return bad();
        for (uint32_t i = 0; i < n; ++i)
            if (!state(c, to.emplace_back(), error)) return false;
        return true;
    };
    const auto optional = [&c]() -> std::optional<uint64_t> {
        const bool some = c.u8() != 0;
        const uint64_t v = c.u64();
        return some ? std::optional(v) : std::nullopt;
    };
    if (!list(h.states)) return false;
    h.index = static_cast<int>(std::min<uint32_t>(c.u32(), INT32_MAX));
    h.branch = c.u64();
    const auto name = readString(c);
    const uint32_t branches = c.u32();
    if (!name || !c.ok() || branches > c.left() / 34) return bad();
    h.branchName = *name;
    for (uint32_t i = 0; i < branches; ++i) {
        StoredBranch& b = h.branches.emplace_back();
        b.id = c.u64();
        const auto own = readString(c);
        if (!own) return bad();
        b.name = *own;
        b.fork = optional();
        b.at = optional();
        if (!list(b.states)) return false;
    }
    const uint32_t snapshots = c.u32();
    if (!c.ok() || snapshots > c.left() / 50) return bad();
    for (uint32_t i = 0; i < snapshots; ++i) {
        StoredSnapshot& s = h.snapshots.emplace_back();
        s.id = c.u64();
        const auto own = readString(c);
        if (!own) return bad();
        s.name = *own;
        if (!state(c, s.state, error)) return false;
    }
    h.openSnapshot = optional();
    h.sourceState = optional();
    h.sourceSnapshot = optional();
    h.keptSource = optional();
    return (c.ok() && h.valid()) || bad();
}

} // namespace

std::string unreadableLayer(const Document& doc)
{
    const auto far = [](int64_t v) { return std::abs(v) > kMaxCoord; };
    const auto lost = [&](const TileBuffer& px, int x, int y) {
        if (far(x) || far(y)) return true;
        return std::any_of(px.tiles().begin(), px.tiles().end(), [](const auto& t) { return std::abs(int64_t{tileKeyX(t.first)}) > kMaxCoord / kTile || std::abs(int64_t{tileKeyY(t.first)}) > kMaxCoord / kTile; });
    };
    for (const Layer& l : doc.layers()) {
        if (l.depth > kMaxGroups) return arg(translate("core", "Un calque est dans plus de %1 groupes l'un dans l'autre : Imagine ne pourrait pas rouvrir ce fichier."), std::to_string(kMaxGroups));
        if (lost(l.pixels, l.x, l.y)) return arg(translate("core", "Le calque « %1 » est trop loin de l'image : Imagine ne pourrait pas rouvrir ce fichier."), l.name);
    }
    return {};
}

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
bool decodeDocument(const FileSource& source, Document& doc, std::string& error, bool copy)
{
    Reader r(source);
    if (copy) r.groups = 1 << 24;
    return readDocument(std::move(r), doc, error);
}

bool encodeDocument(const Document& doc, const StoredHistory& history, uint64_t limit, const FileSink& sink, std::span<const uint8_t> thumbnailPng, HistorySaved* saved)
{
    if (!history.valid()) return encodeDocument(doc, sink, thumbnailPng);
    uint64_t end = 0; // un état trop gros a pu aller plus loin que la fin
    const FileSink watched{[&](uint64_t at, std::span<const uint8_t> b) {
                               end = std::max<uint64_t>(end, at + b.size());
                               return sink.write(at, b);
                           },
                           sink.resize};
    Writer w(watched);
    // Le document écrit : celui dont l'historique désigne les tuiles
    Document stored = doc;
    if (std::any_of(doc.layers().begin(), doc.layers().end(), [](const Layer& l) { return l.video != nullptr; })) storeVideo(stored);
    {
        const ProgressPart part(0, 0.5);
        uint32_t version = std::max(kVersionWithHistory, versionOf(stored));
        // Un état qui a un calque Développement RAW compte aussi, même si l'image ne l'a plus
        const auto develops = [](const StoredState& s) { return hasDevelopLayer(s.doc); };
        if (std::ranges::any_of(history.states, develops) || std::ranges::any_of(history.snapshots, develops, &StoredSnapshot::state) ||
            std::ranges::any_of(history.branches, [&](const StoredBranch& b) { return std::ranges::any_of(b.states, develops); }))
            version = std::max(version, 13u);
        writeDocument(w, stored, thumbnailPng, version);
    }
    const ProgressPart part(0.5, 1);
    HistorySaved told;
    writeHistory(w, stored, history, limit, told);
    w.flush();
    if (saved) *saved = told;
    return w.ok() && (end <= w.pos() || (sink.resize && sink.resize(w.pos())));
}

std::optional<HistoryPlace> findHistory(const FileSource& source)
{
    Reader r(source);
    const uint8_t* magic = r.take(8);
    if (!magic || std::memcmp(magic, kMagic, 8) != 0 || r.u32() < 9) return std::nullopt;
    for (bool ended = false; r.ok() && r.left() >= 12;) {
        const uint8_t* b = r.take(4);
        const std::string tag = b ? std::string(reinterpret_cast<const char*>(b), 4) : std::string();
        const uint64_t size = r.u64();
        const uint64_t at = source.size - r.left();
        if (ended && tag == "HIST") return HistoryPlace{at, r.ok() && size <= r.left() ? size : 0};
        r.part(size);
        ended = ended || tag == "END ";
    }
    return HistoryPlace{}; // coupé avant lui
}

bool decodeHistory(const FileSource& source, const HistoryPlace& place, const Document& opened, StoredHistory& history, uint64_t room, std::string& error, SharedScratch* scratch)
{
    try {
        // Ce qui n'est pas des pixels ne se compte qu'à la lecture : s'il ne tient pas, recommencer avec plus de tuiles sur le disque
        for (int share = 2;;) {
            HistoryReader h(source, place, opened, room, scratch);
            h.share = share;
            StoredHistory read;
            const bool ok = h.open(error) && h.states(read, error);
            if (ok) {
                history = std::move(read);
                history.spilled = h.spilled;
                return true;
            }
            share = h.share - 1;
            if (!scratch || !h.full() || share < 0) return false;
            error.clear();
        }
    } catch (const std::bad_alloc&) {
        error = HistoryReader::tooBig();
    } catch (const std::length_error&) {
        error = img::translate("core", "L'historique de ce fichier est endommagé.");
    }
    return false;
}

} // namespace img

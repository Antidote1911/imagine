#include "psdplanes.h"

#include "../parallel.h"
#include "../tilebuffer.h"

#include <algorithm>
#include <atomic>
#include <zlib.h>

namespace img::psd {
namespace {

[[noreturn]] void ends() { throw PsdError(translate("core", "fin de fichier inattendue")); }

void unpackRow(View src, uint8_t* out, size_t expected, size_t* clipped)
{
    size_t i = 0, o = 0;
    bool overflow = false;
    // Un paquet entier peut déborder de la rangée (#24170). Dans ce cas, vérifier aussi les paquets
    // qui le suivent : une suite ou un littéral tronqué ne se récupère pas, même après le dernier pixel.
    while (o < expected || (overflow && i < src.size())) {
        if (i >= src.size()) throw PsdError(translate("core", "rangée RLE trop courte"));
        const auto h = static_cast<int8_t>(src[i++]);
        if (h == -128) continue;
        const size_t n = static_cast<size_t>(h >= 0 ? h + 1 : 1 - h);
        const size_t bytes = h >= 0 ? n : 1;
        if (bytes > src.size() - i || (!clipped && n > expected - o)) throw PsdError(translate("core", "rangée RLE invalide"));
        const size_t take = std::min(n, expected - o);
        if (h >= 0) std::memcpy(out + o, src.data() + i, take);
        else std::memset(out + o, src[i], take);
        overflow |= take < n;
        i += bytes;
        o += take;
    }
    if (overflow) ++*clipped;
}

void packRow(View src, Bytes& out)
{
    const size_t n = src.size();
    size_t i = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && run < 128 && src[i + run] == src[i]) ++run;
        if (run >= 2) {
            out.push_back(static_cast<uint8_t>(1 - static_cast<int>(run)));
            out.push_back(src[i]);
            i += run;
            continue;
        }
        const size_t start = i;
        // Une répétition de deux au milieu d'un littéral coûterait plus qu'elle ne rapporte.
        while (i < n && i - start < 128 && !(i + 2 < n && src[i] == src[i + 1] && src[i] == src[i + 2])) ++i;
        out.push_back(static_cast<uint8_t>(i - start - 1));
        out.insert(out.end(), src.begin() + static_cast<std::ptrdiff_t>(start), src.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// Différences entre voisins, rangée par rangée ; en 32 bits, sur les octets rangés par poids.
void unpredict(uint8_t* v, size_t rows, size_t row, int width, int depth)
{
    if (!row) return;
    const auto w = static_cast<size_t>(width);
    Bytes tmp(depth == 32 ? row : 0);
    for (size_t y = 0; y < rows; ++y) {
        uint8_t* p = v + y * row;
        if (depth == 8) {
            for (size_t i = 1; i < row; ++i) p[i] = static_cast<uint8_t>(p[i] + p[i - 1]);
        } else if (depth == 16) {
            unsigned prev = 0;
            for (size_t i = 0; i < w; ++i) {
                prev = (prev + (static_cast<unsigned>(p[2 * i]) << 8 | p[2 * i + 1])) & 0xffff;
                p[2 * i] = static_cast<uint8_t>(prev >> 8);
                p[2 * i + 1] = static_cast<uint8_t>(prev);
            }
        } else if (depth == 32) {
            for (size_t i = 1; i < row; ++i) p[i] = static_cast<uint8_t>(p[i] + p[i - 1]);
            std::memcpy(tmp.data(), p, row);
            for (size_t i = 0; i < w; ++i)
                for (size_t b = 0; b < 4; ++b) p[4 * i + b] = tmp[b * w + i];
        }
    }
}

void predict(uint8_t* v, size_t rows, size_t row, int width, int depth)
{
    if (!row) return;
    const auto w = static_cast<size_t>(width);
    Bytes tmp(depth == 32 ? row : 0);
    for (size_t y = 0; y < rows; ++y) {
        uint8_t* p = v + y * row;
        if (depth == 32) {
            for (size_t i = 0; i < w; ++i)
                for (size_t b = 0; b < 4; ++b) tmp[b * w + i] = p[4 * i + b];
            std::memcpy(p, tmp.data(), row);
        }
        if (depth == 16) {
            for (size_t i = w; i-- > 1;) {
                const unsigned a = static_cast<unsigned>(p[2 * i]) << 8 | p[2 * i + 1], b = static_cast<unsigned>(p[2 * i - 2]) << 8 | p[2 * i - 1];
                const unsigned d = a - b;
                p[2 * i] = static_cast<uint8_t>(d >> 8);
                p[2 * i + 1] = static_cast<uint8_t>(d);
            }
        } else if (depth == 8 || depth == 32) {
            for (size_t i = row; i-- > 1;) p[i] = static_cast<uint8_t>(p[i] - p[i - 1]);
        }
    }
}

// Rangées compressées, à la suite ; faux si l'une ne tient pas dans un compte de 16 bits
bool packRows(View raw, size_t row, bool big, std::vector<uint32_t>& counts, Bytes& out)
{
    constexpr size_t kGroup = 16;
    const size_t rows = row ? raw.size() / row : 0, groups = (rows + kGroup - 1) / kGroup, first = counts.size();
    counts.resize(first + rows);
    std::vector<Bytes> made(groups);
    std::atomic<bool> failed{false};
    const auto group = [&](size_t g) {
        try {
            for (size_t y = g * kGroup; y < std::min(rows, (g + 1) * kGroup); ++y) {
                const size_t before = made[g].size();
                packRow(raw.subspan(y * row, row), made[g]);
                counts[first + y] = static_cast<uint32_t>(made[g].size() - before);
            }
        } catch (const std::bad_alloc&) {
            failed = true;
        }
    };
    if (raw.size() < 40000)
        for (size_t g = 0; g < groups; ++g) group(g);
    else parallelFor(groups, group);
    if (failed) throw std::bad_alloc();
    size_t total = out.size();
    for (const Bytes& b : made) total += b.size();
    out.reserve(total);
    for (Bytes& b : made) {
        out.insert(out.end(), b.begin(), b.end());
        b = {};
    }
    return big || std::all_of(counts.begin() + static_cast<std::ptrdiff_t>(first), counts.end(), [](uint32_t n) { return n <= 0xffff; });
}

[[noreturn]] void rowTooLong() { throw PsdError(translate("core", "rangée RLE trop longue pour un PSD")); }

Bytes countTable(const std::vector<uint32_t>& counts, bool big)
{
    Writer w;
    w.out.reserve(counts.size() * (big ? 4 : 2));
    for (const uint32_t n : counts) big ? w.u32(n) : w.u16(static_cast<uint16_t>(n));
    return std::move(w.out);
}

// Appelle fn(rangées) pour chaque bande d'un plan
template <class F> void eachBand(const PlaneSource& p, F fn)
{
    Header h;
    h.depth = p.depth;
    const size_t row = h.rowBytes(p.width);
    Bytes band;
    for (int y = 0; y < p.height; y += kTile) {
        const int n = std::min(kTile, p.height - y);
        band.resize(row * static_cast<size_t>(n));
        p.rows(y, n, band.data());
        fn(band, row);
    }
}

} // namespace

// ---------------------------------------------------------------- lecture

Extent::Extent(const PsdSource& s, uint64_t at, uint64_t size) : source_(&s), at_(at), size_(size) {}

Extent Extent::part(uint64_t from, uint64_t n) const
{
    if (from > size_ || n > size_ - from) ends();
    if (!source_) return Extent(memory_.subspan(static_cast<size_t>(from), static_cast<size_t>(n)));
    return Extent(*source_, at_ + from, n);
}

View Extent::bytes(uint64_t from, uint64_t n, Bytes& hold) const
{
    if (from > size_ || n > size_ - from) ends();
    if (!source_) return memory_.subspan(static_cast<size_t>(from), static_cast<size_t>(n));
    hold.resize(static_cast<size_t>(n));
    if (n && !source_->read(at_ + from, hold)) ends();
    return hold;
}

Bytes Extent::copy() const
{
    Bytes out;
    const View v = bytes(0, size_, out);
    if (!source_) out.assign(v.begin(), v.end());
    return out;
}

View Cursor::peek(uint64_t n)
{
    constexpr uint64_t kAhead = 1 << 16;
    n = std::min(n, remaining());
    if (e_.inMemory()) return e_.bytes(pos_, n, buf_);
    if (pos_ < bufAt_ || pos_ + n > bufAt_ + buf_.size()) {
        e_.bytes(pos_, std::min(std::max(n, kAhead), remaining()), buf_);
        bufAt_ = pos_;
    }
    return View(buf_).subspan(static_cast<size_t>(pos_ - bufAt_), static_cast<size_t>(n));
}

View Cursor::bytes(uint64_t n)
{
    if (n > remaining()) ends();
    const View v = peek(n);
    pos_ += n;
    return v;
}

Extent Cursor::part(uint64_t n)
{
    Extent e = e_.part(pos_, n);
    pos_ += n;
    return e;
}

struct PlaneReader::Inflate {
    z_stream z{};
    uint64_t in = 0; // octets donnés à zlib
    size_t row = 0;  // prochaine rangée
    Bytes input;
    Inflate()
    {
        if (inflateInit(&z) != Z_OK) throw PsdError(translate("core", "décompression impossible"));
    }
    ~Inflate() { inflateEnd(&z); }
    void read(const Extent& data, uint8_t* out, size_t n)
    {
        size_t done = 0;
        int status = Z_OK;
        while (status == Z_OK && done < n) {
            if (!z.avail_in && in < data.size()) {
                const View v = data.bytes(in, std::min<uint64_t>(data.size() - in, data.inMemory() ? 1u << 30 : 1u << 20), input);
                z.next_in = const_cast<Bytef*>(v.data());
                z.avail_in = static_cast<uInt>(v.size());
                in += v.size();
            }
            const size_t room = std::min<size_t>(n - done, 1u << 30);
            z.next_out = out + done;
            z.avail_out = static_cast<uInt>(room);
            status = inflate(&z, Z_NO_FLUSH);
            done += room - z.avail_out;
        }
        if (done < n) throw PsdError(translate("core", "données compressées invalides"));
    }
};

PlaneReader::PlaneReader(uint16_t compression, Extent data, int width, int height, int planes, int depth, bool big, bool clip)
    : c_(static_cast<Compression>(compression)), data_(std::move(data)), width_(width), depth_(depth), clip_(clip)
{
    Header h;
    h.depth = depth;
    row_ = h.rowBytes(width);
    rows_ = static_cast<size_t>(height) * static_cast<size_t>(planes);
    const uint64_t total = static_cast<uint64_t>(rows_) * row_;
    switch (c_) {
    case Compression::Raw:
        if (data_.size() < total) throw PsdError(translate("core", "couche tronquée"));
        return;
    case Compression::Rle: {
        const uint64_t each = big ? 4 : 2;
        if (rows_ > data_.size() / each) throw PsdError(translate("core", "nombre d'éléments impossible"));
        const View table = data_.bytes(0, rows_ * each, hold_);
        if (total / 64 > data_.size() - rows_ * each) throw PsdError(translate("core", "données RLE trop courtes"));
        at_.resize(rows_ + 1);
        Reader r(table);
        at_[0] = rows_ * each;
        for (size_t y = 0; y < rows_; ++y) at_[y + 1] = at_[y] + (big ? r.u32() : r.u16());
        return;
    }
    case Compression::Zip:
    case Compression::ZipPrediction:
        // Deflate ne gagne jamais plus de 1032 pour 1 : rien à réserver pour une taille impossible.
        if (total / 1032 > data_.size()) throw PsdError(translate("core", "données compressées trop courtes"));
        zip_ = std::make_unique<Inflate>();
        return;
    }
    throw PsdError(translate("core", "compression inconnue"));
}
PlaneReader::~PlaneReader() = default;
PlaneReader::PlaneReader(PlaneReader&&) noexcept = default;

void PlaneReader::rows(size_t first, size_t n, uint8_t* out)
{
    if (first > rows_ || n > rows_ - first) ends();
    const size_t total = n * row_;
    if (!total) return;
    if (c_ == Compression::Raw) {
        const View v = data_.bytes(uint64_t{first} * row_, total, hold_);
        std::memcpy(out, v.data(), total);
        return;
    }
    if (c_ == Compression::Rle) {
        const View packed = data_.bytes(at_[first], at_[first + n] - at_[first], hold_);
        const auto row = [&](size_t y, size_t* clipped) {
            const uint64_t from = at_[first + y] - at_[first], size = at_[first + y + 1] - at_[first + y];
            unpackRow(packed.subspan(static_cast<size_t>(from), static_cast<size_t>(size)), out + y * row_, row_, clipped);
        };
        // Une rangée invalide est relue seule, hors des autres fils : la première, comme à la suite
        std::atomic<size_t> bad{n}, clipped{0};
        parallelRows(static_cast<int>(n), total, [&](int i) {
            const auto y = static_cast<size_t>(i);
            size_t cut = 0;
            try {
                row(y, clip_ ? &cut : nullptr);
            } catch (const PsdError&) {
                size_t was = bad;
                while (y < was && !bad.compare_exchange_weak(was, y)) {}
            }
            if (cut) clipped += cut;
        });
        if (bad < n) row(bad, nullptr);
        clipped_ += clipped;
        return;
    }
    if (first < zip_->row) throw std::logic_error("rangées ZIP déjà lues");
    Bytes skipped(first > zip_->row ? row_ : 0);
    for (; zip_->row < first; ++zip_->row) zip_->read(data_, skipped.data(), row_);
    zip_->read(data_, out, total);
    zip_->row += n;
    if (c_ == Compression::ZipPrediction) unpredict(out, n, row_, width_, depth_);
}

// ---------------------------------------------------------------- écriture

void Output::put(View v)
{
    if (v.size() > limit_ - std::min(pos_, limit_)) throw PsdError(translate("core", "section trop grande pour un PSD"));
    if (!v.empty() && !sink_.write(pos_, v)) throw SinkError{};
    pos_ += v.size();
}

void Output::patch(uint64_t at, View v)
{
    if (!v.empty() && !sink_.write(at, v)) throw SinkError{};
}

void Output::truncate(uint64_t size)
{
    if (!sink_.resize(size)) throw SinkError{};
    pos_ = size;
}

uint64_t Output::begin(bool big)
{
    put(Bytes(big ? 8 : 4));
    return pos_;
}

void Output::end(uint64_t start, bool big)
{
    Writer w;
    w.length(pos_ - start, big);
    patch(start - (big ? 8 : 4), w.out);
}

void packBand(PackedPlane& plane, Compression c, View raw, size_t row, bool big)
{
    Bytes band;
    if (c == Compression::Raw) band.assign(raw.begin(), raw.end());
    else if (!packRows(raw, row, big, plane.counts, band)) rowTooLong();
    band.shrink_to_fit();
    plane.bands.push_back(std::move(band));
}

void writePlane(Output& out, Compression c, const PlaneSource& plane, bool big)
{
    const auto head = [&](Compression k) {
        Writer w;
        w.u16(static_cast<uint16_t>(k));
        out.put(w.out);
    };
    const uint64_t start = out.pos();
    head(c);
    if (c == Compression::Rle) {
        const uint64_t table = out.pos();
        out.put(Bytes(static_cast<size_t>(plane.height) * (big ? 4 : 2)));
        std::vector<uint32_t> counts;
        bool fits = true;
        eachBand(plane, [&](View band, size_t row) {
            Bytes packed;
            if (fits && (fits = packRows(band, row, big, counts, packed))) out.put(packed);
        });
        if (fits) return out.patch(table, countTable(counts, big));
        out.truncate(start);
        head(Compression::Raw);
    }
    if (c == Compression::Raw || c == Compression::Rle) return eachBand(plane, [&](View band, size_t) { out.put(band); });
    // Entier : les octets que rend deflate dépendent de la façon dont l'image lui est donnée
    Header h;
    h.depth = plane.depth;
    Bytes raw(h.rowBytes(plane.width) * static_cast<size_t>(plane.height));
    plane.rows(0, plane.height, raw.data());
    if (c == Compression::ZipPrediction) predict(raw.data(), static_cast<size_t>(plane.height), h.rowBytes(plane.width), plane.width, plane.depth);
    out.put(deflateBytes(raw));
}

void writeMerged(Output& out, Compression c, const std::vector<MergedPlane>& planes, bool big)
{
    const bool rle = c == Compression::Rle;
    const uint64_t table = out.pos();
    std::vector<uint32_t> counts;
    if (rle) {
        size_t rows = 0;
        for (const MergedPlane& p : planes) rows += p.source.rows ? static_cast<size_t>(p.source.height) : p.packed.counts.size();
        out.put(Bytes(rows * (big ? 4 : 2)));
    }
    for (const MergedPlane& p : planes) {
        if (!p.source.rows) {
            counts.insert(counts.end(), p.packed.counts.begin(), p.packed.counts.end());
            for (const Bytes& b : p.packed.bands) out.put(b);
            continue;
        }
        eachBand(p.source, [&](View band, size_t row) {
            if (!rle) return out.put(band);
            Bytes packed;
            if (!packRows(band, row, big, counts, packed)) rowTooLong();
            out.put(packed);
        });
    }
    if (rle) out.patch(table, countTable(counts, big));
}

PsdSink memorySink(Bytes& to)
{
    return {[&to](uint64_t at, View v) {
                const auto n = static_cast<size_t>(at);
                if (to.size() < n + v.size()) {
                    if (n + v.size() > to.capacity()) to.reserve(std::max(n + v.size(), to.capacity() + to.capacity() / 2));
                    if (n < to.size()) to.resize(n);
                    to.insert(to.end(), v.begin(), v.end());
                } else std::copy(v.begin(), v.end(), to.begin() + static_cast<std::ptrdiff_t>(n));
                return true;
            },
            [&to](uint64_t size) {
                to.resize(static_cast<size_t>(size));
                return true;
            }};
}

// ---------------------------------------------------------------- plans entiers

namespace {
constexpr uint64_t kMaxDecoded = uint64_t(8) << 30; // MAX_DECODED_BYTES de PhotoCraft
}

Bytes decodePlanes(uint16_t compression, View data, int width, int height, int planes, int depth, bool big, size_t* clipped)
{
    if (clipped) *clipped = 0;
    Header h;
    h.depth = depth;
    const uint64_t rows = static_cast<uint64_t>(height) * static_cast<uint64_t>(planes), total = rows * h.rowBytes(width);
    if (total > kMaxDecoded) throw PsdError(translate("core", "image trop grande"));
    PlaneReader reader(compression, Extent(data), width, height, planes, depth, big, clipped != nullptr);
    Bytes out(static_cast<size_t>(total));
    reader.rows(0, static_cast<size_t>(rows), out.data());
    if (clipped) *clipped = reader.clipped();
    return out;
}

Bytes encodePlanes(Compression c, View raw, int width, int height, int planes, int depth, bool big)
{
    Header h;
    h.depth = depth;
    const size_t row = h.rowBytes(width);
    const size_t rows = static_cast<size_t>(height) * static_cast<size_t>(planes);
    if (raw.size() != row * rows) throw PsdError(translate("core", "plan de taille inattendue"));
    switch (c) {
    case Compression::Raw: return Bytes(raw.begin(), raw.end());
    case Compression::Rle: {
        std::vector<uint32_t> counts;
        Bytes packed;
        if (!packRows(raw, row, big, counts, packed)) rowTooLong();
        Bytes out = countTable(counts, big);
        out.insert(out.end(), packed.begin(), packed.end());
        return out;
    }
    case Compression::Zip: return deflateBytes(raw);
    case Compression::ZipPrediction: {
        Bytes v(raw.begin(), raw.end());
        predict(v.data(), rows, row, width, depth);
        return deflateBytes(v);
    }
    }
    throw PsdError(translate("core", "compression inconnue"));
}

Channel encodeChannel(int id, Compression c, View raw, int width, int height, int depth, bool big)
{
    Channel out;
    out.id = id;
    if (width <= 0 || height <= 0) return out;
    try {
        out.own = encodePlanes(c, raw, width, height, 1, depth, big);
        out.compression = static_cast<uint16_t>(c);
    } catch (const PsdError&) {
        if (c != Compression::Rle) throw;
        out.own = encodePlanes(Compression::Raw, raw, width, height, 1, depth, big);
    }
    out.data = out.own;
    return out;
}

} // namespace img::psd

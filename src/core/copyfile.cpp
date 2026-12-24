#include "copyfile.h"

#include "fileformat.h"
#include "parallel.h"

#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace img {

namespace {

constexpr char kMagic[8] = {'I', 'M', 'A', 'G', 'C', 'O', 'P', 'Y'};
constexpr uint32_t kVersion = 1;
constexpr uint64_t kSector = 4096, kData = 3 * kSector;
constexpr size_t kPlaceBytes = 32, kPieceBytes = 8 + 8 + 4 + 1 + 32, kCutBytes = 8 + 4;
constexpr uint64_t kRecheck = 16 << 20; // octets relus à chaque copie parmi les morceaux gardés (PhotoCraft)

struct Piece {
    uint64_t at = 0, size = 0;
    uint32_t crc = 0;
    bool deflated = false;
    PieceHash hash{};
};
struct Table {
    uint64_t number = 0;
    int place = 0;               // 0 ou 1
    uint64_t at = 0, size = 0;   // la table elle-même
    std::vector<Piece> pieces;
    std::vector<std::pair<uint64_t, uint32_t>> cuts; // position dans rest, rang du morceau
    std::vector<uint8_t> note, rest;
};

void put(std::vector<uint8_t>& out, uint64_t v, int bytes)
{
    for (int i = 0; i < bytes; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
struct Cursor {
    std::span<const uint8_t> left;
    bool ok = true;
    std::span<const uint8_t> take(uint64_t n)
    {
        ok = ok && n <= left.size();
        if (!ok) return {};
        const auto got = left.first(static_cast<size_t>(n));
        left = left.subspan(static_cast<size_t>(n));
        return got;
    }
    uint64_t get(int bytes)
    {
        uint64_t v = 0;
        int i = 0;
        for (const uint8_t b : take(static_cast<uint64_t>(bytes))) v |= static_cast<uint64_t>(b) << (8 * i++);
        return v;
    }
};

uint32_t crcOf(std::span<const uint8_t> b) { return static_cast<uint32_t>(crc32_z(crc32_z(0, nullptr, 0), b.data(), b.size())); }

std::vector<uint8_t> encodeTable(const Table& t)
{
    std::vector<uint8_t> out;
    out.reserve(24 + t.pieces.size() * kPieceBytes + t.cuts.size() * kCutBytes + t.note.size() + t.rest.size());
    put(out, t.pieces.size(), 4);
    for (const Piece& p : t.pieces) {
        put(out, p.at, 8);
        put(out, p.size, 8);
        put(out, p.crc, 4);
        put(out, p.deflated ? 1 : 0, 1);
        out.insert(out.end(), p.hash.begin(), p.hash.end());
    }
    put(out, t.cuts.size(), 4);
    for (const auto& [at, rank] : t.cuts) {
        put(out, at, 8);
        put(out, rank, 4);
    }
    for (const auto* bytes : {&t.note, &t.rest}) {
        put(out, bytes->size(), 8);
        out.insert(out.end(), bytes->begin(), bytes->end());
    }
    return out;
}

bool readPlace(const FileSource& file, int place, Table& t)
{
    std::array<uint8_t, kPlaceBytes> b;
    if (!file.read(static_cast<uint64_t>(1 + place) * kSector, b)) return false;
    Cursor c{b};
    t.number = c.get(8);
    t.at = c.get(8);
    t.size = c.get(8);
    const auto crc = static_cast<uint32_t>(c.get(4)), own = static_cast<uint32_t>(c.get(4));
    t.place = place;
    if (own != crcOf(std::span(b).first(kPlaceBytes - 4)) || !t.number || t.at < kData || t.at > file.size || t.size > file.size - t.at) return false;
    std::vector<uint8_t> bytes(static_cast<size_t>(t.size));
    if (!file.read(t.at, bytes) || crcOf(bytes) != crc) return false;
    c = {bytes};
    const uint64_t pieces = c.get(4);
    if (!c.ok || pieces > c.left.size() / kPieceBytes) return false;
    t.pieces.resize(static_cast<size_t>(pieces));
    for (Piece& p : t.pieces) {
        p.at = c.get(8);
        p.size = c.get(8);
        p.crc = static_cast<uint32_t>(c.get(4));
        p.deflated = c.get(1) != 0;
        std::ranges::copy(c.take(p.hash.size()), p.hash.begin());
        if (p.at < kData || p.at > file.size || p.size > file.size - p.at) return false;
    }
    const uint64_t cuts = c.get(4);
    if (!c.ok || cuts > c.left.size() / kCutBytes) return false;
    t.cuts.resize(static_cast<size_t>(cuts));
    for (auto& [at, rank] : t.cuts) {
        at = c.get(8);
        rank = static_cast<uint32_t>(c.get(4));
        if (rank >= t.pieces.size()) return false;
    }
    for (auto* out : {&t.note, &t.rest}) {
        const auto got = c.take(c.get(8));
        out->assign(got.begin(), got.end());
    }
    return c.ok && c.left.empty() && std::ranges::is_sorted(t.cuts, {}, &std::pair<uint64_t, uint32_t>::first) &&
           (t.cuts.empty() || t.cuts.back().first <= t.rest.size());
}

std::optional<Table> lastTable(const FileSource& file)
{
    if (!isCopyFile(file)) return std::nullopt;
    std::optional<Table> best;
    for (int place = 0; place < 2; ++place)
        if (Table t; readPlace(file, place, t) && (!best || t.number > best->number)) best = std::move(t);
    return best;
}

// Les places libres d'un fichier, d'après ce que tient sa dernière copie. Une place est un peu plus grande que son morceau (un
// huitième au plus) : sinon une tuile qui grandit de quelques octets ne tiendrait jamais dans celle d'une autre
class Room {
public:
    static uint64_t rounded(uint64_t size)
    {
        const uint64_t step = std::max<uint64_t>(std::bit_floor(size) / 8, 16);
        return (size + step - 1) / step * step;
    }
    explicit Room(const std::optional<Table>& last)
    {
        std::vector<std::pair<uint64_t, uint64_t>> held;
        if (last) {
            for (const Piece& p : last->pieces) held.emplace_back(p.at, p.at + rounded(p.size));
            held.emplace_back(last->at, last->at + rounded(last->size));
        }
        std::ranges::sort(held);
        for (const auto& [from, to] : held) {
            if (from > end_) free_.emplace(from - end_, end_);
            end_ = std::max(end_, to);
        }
    }
    uint64_t take(uint64_t size)
    {
        size = rounded(size);
        const auto it = free_.lower_bound(size);
        if (it == free_.end()) return std::exchange(end_, end_ + size);
        const auto [room, at] = *it;
        free_.erase(it);
        if (room > size) free_.emplace(room - size, at + size);
        return at;
    }

private:
    uint64_t end_ = kData;
    std::multimap<uint64_t, uint64_t> free_; // taille et position
};

} // namespace

bool isCopyFile(const FileSource& file)
{
    std::array<uint8_t, 12> b;
    if (file.size < kData || !file.read(0, b) || std::memcmp(b.data(), kMagic, 8) != 0) return false;
    Cursor c{std::span<const uint8_t>(b).subspan(8)};
    return c.get(4) == kVersion;
}

bool openCopy(const FileSource& file, FileSource& stream, std::vector<uint8_t>* note)
{
    std::optional<Table> found = lastTable(file);
    if (!found) return false;
    if (note) *note = std::move(found->note);
    struct Part {
        uint64_t start, size, at; // dans le flux ; dans rest ou dans le fichier
        bool piece;
    };
    struct Parts {
        std::vector<Part> list;
        std::vector<uint8_t> rest;
    };
    auto parts = std::make_shared<Parts>();
    uint64_t size = 0, at = 0;
    const auto add = [&](uint64_t n, uint64_t where, bool piece) {
        if (n) parts->list.push_back({size, n, where, piece});
        size += n;
    };
    for (const auto& [cut, rank] : found->cuts) {
        add(cut - at, at, false);
        at = cut;
        add(found->pieces[rank].size, found->pieces[rank].at, true);
    }
    add(found->rest.size() - at, at, false);
    parts->rest = std::move(found->rest);
    stream.size = size;
    stream.read = [parts, size, read = file.read](uint64_t from, std::span<uint8_t> out) {
        if (from > size || out.size() > size - from) return false;
        if (out.empty()) return true;
        auto it = std::prev(std::ranges::upper_bound(parts->list, from, {}, &Part::start));
        for (; !out.empty(); ++it) {
            const uint64_t skip = from - it->start;
            const auto part = out.first(static_cast<size_t>(std::min<uint64_t>(out.size(), it->size - skip)));
            if (it->piece) {
                if (!read(it->at + skip, part)) return false;
            } else std::memcpy(part.data(), parts->rest.data() + it->at + skip, part.size());
            from += part.size();
            out = out.subspan(part.size());
        }
        return true;
    };
    return true;
}

static bool update(const Document& doc, std::span<const uint8_t> note, const CopyFile& file, PieceHasher hash, CopyStats* stats, const std::optional<Table>& last)
{
    using Key = std::pair<PieceHash, bool>;
    std::map<Key, Piece> known;
    std::map<Key, uint32_t> ranks;
    CopyStats done;
    if (last) {
        for (const Piece& p : last->pieces) known.emplace(Key{p.hash, p.deflated}, p);
        // Une partie des morceaux gardés est relue à chaque fois : un disque qui en a abîmé un ne le garde pas toujours
        std::vector<uint8_t> bytes;
        uint64_t read = 0;
        const size_t n = last->pieces.size(), from = n ? static_cast<size_t>(last->number * 2654435761u % n) : 0;
        for (size_t i = 0; i < n && read < kRecheck; ++i) {
            cancellationPoint();
            const Piece& p = last->pieces[(from + i) % n];
            bytes.resize(static_cast<size_t>(p.size));
            if (!file.from.read(p.at, bytes) || crcOf(bytes) != p.crc) known.erase(Key{p.hash, p.deflated});
            read += p.size;
        }
    }
    Table next;
    next.number = last ? last->number + 1 : 1;
    next.place = last ? 1 - last->place : 0;
    next.note.assign(note.begin(), note.end());
    const uint64_t place = static_cast<uint64_t>(1 + next.place) * kSector;
    if (last) {
        // Ce que tenait l'avant-dernière copie va être recouvert : elle n'est plus à lire, même si la dernière s'abîme
        if (!file.to.write(place, std::array<uint8_t, kPlaceBytes>{})) return false;
    } else {
        std::vector<uint8_t> head(kData);
        std::memcpy(head.data(), kMagic, 8);
        head[8] = kVersion;
        if (!file.to.write(0, head)) return false;
    }
    uint64_t size = std::max(file.from.size, kData);
    Room room(last);
    const auto write = [&](std::span<const uint8_t> bytes) -> std::optional<uint64_t> {
        const uint64_t at = room.take(bytes.size());
        if (at > size && !file.to.resize(at)) return std::nullopt; // la fin de la place d'avant
        if (!file.to.write(at, bytes)) return std::nullopt;
        size = std::max(size, at + bytes.size());
        done.bytes += bytes.size();
        return at;
    };
    std::vector<PieceCut> cuts;
    std::vector<uint32_t> order; // le rang du morceau de chaque insertion
    const bool encoded = encodeDocument(doc, [&](std::span<const uint8_t> raw, bool deflate) -> std::optional<uint64_t> {
        const Key key{hash(raw), deflate};
        if (const auto it = ranks.find(key); it != ranks.end()) {
            order.push_back(it->second);
            return next.pieces[it->second].size;
        }
        if (const auto it = known.find(key); it != known.end()) next.pieces.push_back(it->second);
        else {
            const std::vector<uint8_t> packed = deflate ? deflatePiece(raw) : std::vector<uint8_t>();
            const std::span<const uint8_t> bytes = deflate ? std::span<const uint8_t>(packed) : raw;
            const auto at = write(bytes);
            if (!at) return std::nullopt;
            next.pieces.push_back({*at, bytes.size(), crcOf(bytes), deflate, key.first});
            ++done.written;
        }
        order.push_back(static_cast<uint32_t>(next.pieces.size() - 1));
        ranks.emplace(key, order.back());
        return next.pieces.back().size;
    }, next.rest, cuts);
    if (!encoded) return false;
    for (size_t i = 0; i < cuts.size(); ++i) next.cuts.emplace_back(cuts[i].at, order[i]);
    const std::vector<uint8_t> table = encodeTable(next);
    const auto at = write(table);
    if (!at || !file.sync()) return false;
    std::vector<uint8_t> head;
    put(head, next.number, 8);
    put(head, *at, 8);
    put(head, table.size(), 8);
    put(head, crcOf(table), 4);
    put(head, crcOf(head), 4);
    if (!file.to.write(place, head) || !file.sync()) return false;
    // Elle est complète. La fin du fichier que plus rien ne tient s'en va ; un refus ne lui enlève rien
    uint64_t end = *at + table.size();
    for (const Piece& p : next.pieces) end = std::max(end, p.at + p.size);
    if (end < size && file.to.resize(end)) size = end;
    done.pieces = next.pieces.size();
    done.size = size;
    if (stats) *stats = done;
    return true;
}

bool updateCopy(const Document& doc, std::span<const uint8_t> note, const CopyFile& file, PieceHasher hash, CopyStats* stats)
{
    const std::optional<Table> last = lastTable(file.from);
    if (!last && file.from.size) return false;
    if (update(doc, note, file, hash, stats, last)) return true;
    if (last) file.to.resize(file.from.size); // un disque plein retrouve la place prise pour rien
    return false;
}

} // namespace img

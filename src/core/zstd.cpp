#include "zstd.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace img {

namespace {

constexpr size_t kMaxBlock = size_t(128) << 10;

struct Broken {};

void need(bool ok)
{
    if (!ok) throw Broken{};
}

uint64_t little(const uint8_t* p, size_t n)
{
    uint64_t v = 0;
    for (size_t i = 0; i < n; ++i) v |= uint64_t(p[i]) << (8 * i);
    return v;
}

struct Input {
    const uint8_t* p;
    size_t n;
    size_t pos = 0;
    size_t left() const { return n - pos; }
    const uint8_t* take(size_t k)
    {
        need(k <= left());
        const uint8_t* at = p + pos;
        pos += k;
        return at;
    }
    uint8_t byte() { return *take(1); }
};

// Bits lus vers l'avant (en-têtes des tables)
struct ForwardBits {
    const uint8_t* p;
    size_t n;
    size_t pos = 0; // en bits
    uint32_t peek(int count) const // des zéros après la fin
    {
        uint32_t v = 0;
        for (int i = 0; i < count; ++i) {
            const size_t at = pos + static_cast<size_t>(i);
            if (at / 8 < n) v |= uint32_t(p[at / 8] >> (at % 8) & 1) << i;
        }
        return v;
    }
    void skip(int count)
    {
        pos += static_cast<size_t>(count);
        need((pos + 7) / 8 <= n);
    }
};

// Bits lus depuis la fin (Huffman, FSE) ; avant le début, des zéros, et pos devient négatif
struct BackwardBits {
    const uint8_t* p;
    size_t n;
    int64_t pos = 0;
    BackwardBits(const uint8_t* data, size_t size) : p(data), n(size)
    {
        need(size > 0 && data[size - 1] != 0);
        pos = static_cast<int64_t>(size - 1) * 8 + std::bit_width(data[size - 1]) - 1;
    }
    uint64_t peek(int count) const // au plus 56 bits
    {
        if (count == 0) return 0;
        int64_t from = pos - count;
        int shift = 0;
        if (from < 0) {
            shift = static_cast<int>(std::min<int64_t>(-from, count));
            from = 0;
        }
        if (shift >= count) return 0;
        const auto at = static_cast<size_t>(from / 8);
        uint64_t v;
        if constexpr (std::endian::native == std::endian::little) {
            if (at + 8 <= n) std::memcpy(&v, p + at, 8);
            else v = little(p + at, n - at);
        } else {
            v = little(p + at, std::min<size_t>(8, n - at));
        }
        v >>= from % 8;
        const int kept = count - shift;
        return (v & ((uint64_t(1) << kept) - 1)) << shift;
    }
    uint64_t read(int count)
    {
        const uint64_t v = peek(count);
        pos -= count;
        return v;
    }
};

struct FseTable {
    struct Cell {
        uint8_t symbol, bits;
        uint16_t base;
    };
    int log = -1; // -1 : pas de table
    std::vector<Cell> cells;

    void build(const std::vector<int>& counts, int accuracy)
    {
        log = accuracy;
        const uint32_t size = 1u << accuracy;
        cells.assign(size, {});
        std::array<uint32_t, 256> next{};
        uint32_t high = size;
        for (size_t s = 0; s < counts.size(); ++s)
            if (counts[s] == -1) {
                need(high > 0);
                cells[--high].symbol = static_cast<uint8_t>(s);
                next[s] = 1;
            }
        const uint32_t step = (size >> 1) + (size >> 3) + 3, mask = size - 1;
        uint32_t at = 0;
        for (size_t s = 0; s < counts.size(); ++s) {
            if (counts[s] <= 0) continue;
            next[s] = static_cast<uint32_t>(counts[s]);
            for (int i = 0; i < counts[s]; ++i) {
                need(high > 0);
                cells[at].symbol = static_cast<uint8_t>(s);
                do at = (at + step) & mask;
                while (at >= high);
            }
        }
        need(at == 0);
        for (Cell& c : cells) {
            const uint32_t v = next[c.symbol]++;
            c.bits = static_cast<uint8_t>(accuracy + 1 - std::bit_width(v));
            c.base = static_cast<uint16_t>((v << c.bits) - size);
        }
    }

    void single(uint8_t symbol)
    {
        log = 0;
        cells.assign(1, {symbol, 0, 0});
    }

    // L'en-tête d'une table ; rend le nombre d'octets lus
    size_t read(const uint8_t* p, size_t n, int maxLog, size_t maxSymbols)
    {
        ForwardBits b{p, n};
        const int accuracy = static_cast<int>(b.peek(4)) + 5;
        b.skip(4);
        need(accuracy <= maxLog);
        int remaining = (1 << accuracy) + 1;
        std::vector<int> counts;
        while (remaining > 1) {
            need(counts.size() < maxSymbols);
            const int bits = std::bit_width(static_cast<uint32_t>(remaining));
            const auto threshold = 1 << (bits - 1);
            const int cut = 2 * threshold - 1 - remaining;
            int v = static_cast<int>(b.peek(bits));
            if ((v & (threshold - 1)) < cut) {
                v &= threshold - 1;
                b.skip(bits - 1);
            } else {
                if (v >= threshold) v -= cut;
                b.skip(bits);
            }
            const int count = v - 1;
            remaining -= count < 0 ? 1 : count;
            need(remaining >= 1);
            counts.push_back(count);
            if (count == 0)
                for (;;) {
                    const uint32_t repeat = b.peek(2);
                    b.skip(2);
                    need(counts.size() + repeat <= maxSymbols);
                    counts.insert(counts.end(), repeat, 0);
                    if (repeat != 3) break;
                }
        }
        build(counts, accuracy);
        return (b.pos + 7) / 8;
    }
};

struct HuffmanTable {
    struct Cell {
        uint8_t symbol, bits;
    };
    int log = 0; // 0 : pas de table
    std::vector<Cell> cells;

    size_t read(const uint8_t* p, size_t n)
    {
        need(n > 0);
        const size_t head = p[0];
        std::vector<uint8_t> weights;
        size_t used = 1;
        if (head >= 128) {
            const size_t count = head - 127;
            used += (count + 1) / 2;
            need(used <= n);
            for (size_t i = 0; i < count; ++i) weights.push_back(i % 2 ? p[1 + i / 2] & 15 : p[1 + i / 2] >> 4);
        } else {
            used += head;
            need(used <= n);
            FseTable t;
            const size_t table = t.read(p + 1, head, 6, 256);
            need(table < head);
            BackwardBits b(p + 1 + table, head - table);
            size_t s1 = b.read(t.log), s2 = b.read(t.log);
            need(b.pos >= 0);
            const auto step = [&](size_t& s) {
                const auto c = t.cells[s];
                s = c.base + b.read(c.bits);
                return b.pos >= 0;
            };
            for (;;) {
                need(weights.size() < 254);
                weights.push_back(t.cells[s1].symbol);
                if (!step(s1)) {
                    weights.push_back(t.cells[s2].symbol);
                    break;
                }
                weights.push_back(t.cells[s2].symbol);
                if (!step(s2)) {
                    weights.push_back(t.cells[s1].symbol);
                    break;
                }
            }
        }
        need(weights.size() <= 255);
        uint32_t sum = 0;
        for (const uint8_t w : weights) {
            need(w <= 11);
            if (w) sum += 1u << (w - 1);
        }
        need(sum > 0);
        log = std::bit_width(sum);
        need(log <= 11);
        const uint32_t last = (1u << log) - sum; // le poids du dernier symbole complète la table
        need(std::has_single_bit(last));
        weights.push_back(static_cast<uint8_t>(std::bit_width(last)));
        cells.assign(size_t(1) << log, {});
        size_t at = 0;
        for (int w = 1; w <= log; ++w)
            for (size_t s = 0; s < weights.size(); ++s)
                if (weights[s] == w) {
                    const size_t run = size_t(1) << (w - 1);
                    need(at + run <= cells.size());
                    std::fill_n(cells.begin() + static_cast<std::ptrdiff_t>(at), run, Cell{static_cast<uint8_t>(s), static_cast<uint8_t>(log + 1 - w)});
                    at += run;
                }
        need(at == cells.size());
        return used;
    }

    void decode(const uint8_t* p, size_t n, uint8_t* out, size_t count) const
    {
        BackwardBits b(p, n);
        for (size_t i = 0; i < count; ++i) {
            const Cell c = cells[b.peek(log)];
            out[i] = c.symbol;
            b.pos -= c.bits;
            need(b.pos >= 0);
        }
        need(b.pos == 0);
    }
};

struct Code {
    uint32_t base;
    uint8_t bits;
};
constexpr std::array<Code, 36> kLiteral{{{0, 0},  {1, 0},  {2, 0},  {3, 0},  {4, 0},  {5, 0},  {6, 0},   {7, 0},   {8, 0},   {9, 0},     {10, 0},    {11, 0},
                                         {12, 0}, {13, 0}, {14, 0}, {15, 0}, {16, 1}, {18, 1}, {20, 1},  {22, 1},  {24, 2},  {28, 2},    {32, 3},    {40, 3},
                                         {48, 4}, {64, 6}, {128, 7}, {256, 8}, {512, 9}, {1024, 10}, {2048, 11}, {4096, 12}, {8192, 13}, {16384, 14}, {32768, 15}, {65536, 16}}};
constexpr std::array<Code, 21> kLongMatch{{{35, 1},  {37, 1},  {39, 1},  {41, 1},   {43, 2},   {47, 2},    {51, 3},    {59, 3},    {67, 4},     {83, 4},    {99, 5},
                                           {131, 7}, {259, 8}, {515, 9}, {1027, 10}, {2051, 11}, {4099, 12}, {8195, 13}, {16387, 14}, {32771, 15}, {65539, 16}}};
Code matchCode(uint8_t s) { return s < 32 ? Code{uint32_t(s) + 3, 0} : kLongMatch[s - 32u]; }

struct Frame {
    std::vector<uint8_t>& out;
    size_t expected;
    size_t start; // premier octet de la trame dans out
    uint64_t window = 0;
    size_t blockLimit() const { return static_cast<size_t>(std::min<uint64_t>(window, kMaxBlock)); }
    HuffmanTable huffman;
    FseTable literalLengths, offsets, matchLengths;
    std::array<size_t, 3> repeat{1, 4, 8};
    std::vector<uint8_t> literals;

    void put(const uint8_t* p, size_t n)
    {
        need(n <= expected - out.size());
        out.insert(out.end(), p, p + n);
    }

    void copy(size_t back, size_t n)
    {
        need(back > 0 && back <= out.size() - start && back <= window && n <= expected - out.size());
        const size_t from = out.size() - back, to = out.size();
        out.resize(to + n);
        uint8_t* d = out.data();
        if (back >= n) std::memcpy(d + to, d + from, n);
        else
            for (size_t i = 0; i < n; ++i) d[to + i] = d[from + i]; // les renvois peuvent chevaucher ce qu'ils produisent
    }

    void readLiterals(Input& in)
    {
        need(in.left() > 0);
        const uint8_t h = in.p[in.pos];
        const int type = h & 3, format = h >> 2 & 3;
        if (type < 2) {
            const size_t bytes = format == 1 ? 2 : format == 3 ? 3 : 1;
            const auto size = static_cast<size_t>(little(in.take(bytes), bytes) >> (bytes == 1 ? 3 : 4));
            need(size <= kMaxBlock);
            if (type == 0) {
                const uint8_t* p = in.take(size);
                literals.assign(p, p + size);
            } else {
                literals.assign(size, in.byte());
            }
            return;
        }
        const size_t bytes = format < 2 ? 3 : static_cast<size_t>(format) + 2;
        const int bits = format < 2 ? 10 : format == 2 ? 14 : 18;
        const uint64_t v = little(in.take(bytes), bytes) >> 4;
        const auto size = static_cast<size_t>(v & ((uint64_t(1) << bits) - 1)), packed = static_cast<size_t>(v >> bits);
        need(size <= kMaxBlock);
        const uint8_t* p = in.take(packed);
        size_t used = 0;
        if (type == 2) used = huffman.read(p, packed);
        need(huffman.log > 0);
        literals.resize(size);
        p += used;
        const size_t n = packed - used;
        if (format == 0) {
            huffman.decode(p, n, literals.data(), size);
            return;
        }
        need(n >= 6);
        const size_t a = little(p, 2), b = little(p + 2, 2), c = little(p + 4, 2), part = (size + 3) / 4;
        need(a + b + c <= n - 6 && part * 3 <= size);
        p += 6;
        huffman.decode(p, a, literals.data(), part);
        huffman.decode(p + a, b, literals.data() + part, part);
        huffman.decode(p + a + b, c, literals.data() + 2 * part, part);
        huffman.decode(p + a + b + c, n - 6 - a - b - c, literals.data() + 3 * part, size - 3 * part);
    }

    static void table(FseTable& t, int mode, Input& in, int maxLog, size_t symbols, int defaultLog, const std::vector<int>& defaults)
    {
        if (mode == 0) {
            t.build(defaults, defaultLog);
        } else if (mode == 1) {
            const uint8_t s = in.byte();
            need(s < symbols);
            t.single(s);
        } else if (mode == 2) {
            in.pos += t.read(in.p + in.pos, in.left(), maxLog, symbols);
        } else {
            need(t.log >= 0);
        }
    }

    void compressed(Input in)
    {
        readLiterals(in);
        size_t count = in.byte();
        if (count == 255) {
            const uint8_t* p = in.take(2);
            count = p[0] + (size_t(p[1]) << 8) + 0x7F00;
        } else if (count >= 128) {
            count = ((count - 128) << 8) + in.byte();
        }
        if (count == 0) {
            need(in.left() == 0);
            put(literals.data(), literals.size());
            return;
        }
        static const std::vector<int> ll{4, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 2, 3, 2, 1, 1, 1, 1, 1, -1, -1, -1, -1};
        static const std::vector<int> of{1, 1, 1, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1};
        static const std::vector<int> ml{1, 4, 3, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
                                         1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, -1, -1, -1, -1, -1, -1, -1};
        const uint8_t modes = in.byte();
        need((modes & 3) == 0);
        table(literalLengths, modes >> 6, in, 9, 36, 6, ll);
        table(offsets, modes >> 4 & 3, in, 8, 32, 5, of);
        table(matchLengths, modes >> 2 & 3, in, 9, 53, 6, ml);
        BackwardBits b(in.p + in.pos, in.left());
        size_t sl = b.read(literalLengths.log), so = b.read(offsets.log), sm = b.read(matchLengths.log);
        need(b.pos >= 0);
        size_t used = 0;
        const size_t before = out.size();
        for (size_t i = 0; i < count; ++i) {
            const auto cl = literalLengths.cells[sl], co = offsets.cells[so], cm = matchLengths.cells[sm];
            const size_t value = (size_t(1) << co.symbol) + static_cast<size_t>(b.read(co.symbol));
            const Code m = matchCode(cm.symbol), l = kLiteral[cl.symbol];
            const size_t match = m.base + static_cast<size_t>(b.read(m.bits)), literal = l.base + static_cast<size_t>(b.read(l.bits));
            size_t back;
            if (value > 3) {
                back = value - 3;
                repeat = {back, repeat[0], repeat[1]};
            } else {
                const size_t which = value - 1 + (literal == 0 ? 1 : 0);
                back = which < 3 ? repeat[which] : repeat[0] - 1;
                if (which >= 2) repeat = {back, repeat[0], repeat[1]};
                else if (which == 1) repeat = {back, repeat[0], repeat[2]};
            }
            need(literal <= literals.size() - used);
            put(literals.data() + used, literal);
            used += literal;
            copy(back, match);
            need(out.size() - before <= blockLimit());
            if (i + 1 < count) {
                sl = cl.base + static_cast<size_t>(b.read(cl.bits));
                sm = cm.base + static_cast<size_t>(b.read(cm.bits));
                so = co.base + static_cast<size_t>(b.read(co.bits));
            }
            need(b.pos >= 0);
        }
        need(b.pos == 0);
        put(literals.data() + used, literals.size() - used);
        need(out.size() - before <= blockLimit());
    }
};

void frame(Input& in, size_t expected, std::vector<uint8_t>& out, uint64_t maxWindow)
{
    need(little(in.take(4), 4) == 0xFD2FB528u);
    const uint8_t d = in.byte();
    need((d & 8) == 0);
    const bool single = (d & 0x20) != 0;
    Frame f{out, expected, out.size(), 0, {}, {}, {}, {}, {1, 4, 8}, {}};
    if (!single) {
        const uint8_t w = in.byte();
        const uint64_t base = uint64_t(1) << (10 + (w >> 3));
        f.window = base + base / 8 * (w & 7);
    }
    static constexpr std::array<size_t, 4> kDictionary{0, 1, 2, 4}, kSize{0, 2, 4, 8};
    const size_t dictionary = kDictionary[d & 3];
    need(little(in.take(dictionary), dictionary) == 0);
    const size_t sizeBytes = d >> 6 ? kSize[d >> 6] : single ? 1 : 0;
    const uint64_t size = little(in.take(sizeBytes), sizeBytes) + (sizeBytes == 2 ? 256 : 0);
    if (single) f.window = size;
    need(f.window <= maxWindow && (sizeBytes == 0 || size <= expected - out.size()));
    for (bool last = false; !last;) {
        const auto h = static_cast<uint32_t>(little(in.take(3), 3));
        last = h & 1;
        const size_t n = h >> 3;
        need(n <= f.blockLimit() || (h >> 1 & 3) > 1);
        switch (h >> 1 & 3) {
        case 0: f.put(in.take(n), n); break;
        case 1: {
            const uint8_t v = in.byte();
            need(n <= expected - out.size());
            out.insert(out.end(), n, v);
            break;
        }
        case 2:
            need(n <= kMaxBlock);
            f.compressed(Input{in.take(n), n});
            break;
        default: need(false);
        }
    }
    need(sizeBytes == 0 || out.size() - f.start == size);
    if (d & 4) in.take(4);
}

} // namespace

bool zstdDecompress(const uint8_t* data, size_t size, size_t expected, std::vector<uint8_t>& out, uint64_t maxWindow)
{
    out.clear();
    out.reserve(std::min(expected, size_t(64) << 20));
    try {
        Input in{data, size};
        while (in.left() > 0) {
            frame(in, expected, out, maxWindow);
        }
    } catch (const Broken&) {
        return false;
    }
    return out.size() == expected;
}

} // namespace img

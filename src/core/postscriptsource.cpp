// Les fichiers d'un programme PostScript : le programme, les chaînes exécutées, les filtres et les sections eexec
// (porté de craft-libs, crates/ps/src/read/source.rs).
//
// Un filtre décode au fur et à mesure qu'on le lit : posé sur currentfile avant l'opérateur qui le consomme, il lit les
// données qui suivent cet opérateur. Il ne prend au fichier du dessous que ce qu'il lui faut ; ce qu'un décompresseur a lu
// au-delà de sa fin est rendu, et le programme reprend après les données.
#include "postscriptvm.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace img::ps {

namespace {
constexpr size_t kMaxDecoded = 256u << 20; // octets qu'un filtre peut rendre, ou que les filtres gardent d'avance
constexpr int kMaxChain = 16;              // fichiers posés les uns sur les autres
constexpr size_t kMaxInflaters = 512;      // décompressions en cours en même temps

struct Predictor {
    int64_t kind = 1;
    size_t bpp = 1, row = 1;
    std::string prev, cur;

    std::string undo(std::string_view data, bool last)
    {
        std::string out;
        if (kind == 2) { // TIFF : différences horizontales sur 8 bits
            for (const char b : data) {
                cur.push_back(b);
                if (cur.size() < row) continue;
                for (size_t i = bpp; i < row; ++i) cur[i] = static_cast<char>(static_cast<uint8_t>(cur[i]) + static_cast<uint8_t>(cur[i - bpp]));
                out += cur;
                cur.clear();
            }
            if (last) out += cur, cur.clear();
            return out;
        }
        for (const char b : data) { // PNG : un octet de filtre avant chaque ligne
            cur.push_back(b);
            if (cur.size() < row + 1) continue;
            const int type = static_cast<uint8_t>(cur[0]);
            std::string line = cur.substr(1);
            for (size_t i = 0; i < line.size(); ++i) {
                const int a = i >= bpp ? static_cast<uint8_t>(line[i - bpp]) : 0;
                const int up = static_cast<uint8_t>(prev[i]);
                const int c = i >= bpp ? static_cast<uint8_t>(prev[i - bpp]) : 0;
                int add = 0;
                if (type == 1) add = a;
                else if (type == 2) add = up;
                else if (type == 3) add = (a + up) / 2;
                else if (type == 4) {
                    const int p = a + up - c, pa = std::abs(p - a), pb = std::abs(p - up), pc = std::abs(p - c);
                    add = pa <= pb && pa <= pc ? a : pb <= pc ? up : c;
                }
                line[i] = static_cast<char>(static_cast<uint8_t>(line[i]) + add);
            }
            out += line;
            prev = std::move(line);
            cur.clear();
        }
        return out;
    }
};

// LZW, bits de poids fort d'abord, codes de 9 à 12 bits
struct Lzw {
    bool early = true;
    std::vector<uint16_t> prefix = std::vector<uint16_t>(4096);
    std::vector<uint8_t> suffix = std::vector<uint8_t>(4096);
    uint32_t acc = 0;
    int bits = 0, width = 9, next = 258, last = -1;
    uint8_t first = 0; // premier octet de la dernière suite

    // Faux à la fin des données, ou sur un code impossible
    bool feed(uint8_t byte, std::string& out)
    {
        acc = (acc << 8 | byte) & 0xFFFFFF;
        bits += 8;
        while (bits >= width) {
            const int code = static_cast<int>(acc >> (bits - width) & ((1u << width) - 1));
            bits -= width;
            if (code == 256) {
                width = 9;
                next = 258;
                last = -1;
                continue;
            }
            if (code == 257) return false;
            if (last < 0) {
                if (code > 255) return false;
                out.push_back(static_cast<char>(code));
                first = static_cast<uint8_t>(code);
                last = code;
                continue;
            }
            if (code > next || (code == next && next > 4095)) return false;
            const size_t start = out.size();
            int c = code;
            if (code == next) {
                out.push_back(static_cast<char>(first));
                c = last;
            }
            while (c > 257) {
                out.push_back(static_cast<char>(suffix[c]));
                c = prefix[c];
            }
            out.push_back(static_cast<char>(c));
            first = static_cast<uint8_t>(c);
            std::reverse(out.begin() + static_cast<std::ptrdiff_t>(start), out.end());
            if (next < 4096) {
                prefix[next] = static_cast<uint16_t>(last);
                suffix[next] = first;
                ++next;
                if (next + (early ? 1 : 0) >= 1 << width && width < 12) ++width;
            }
            last = code;
        }
        return true;
    }
};

struct Inflater {
    z_stream z{};
    bool ok = false;
    size_t& live;
    explicit Inflater(size_t& count) : live(count) { ok = ++live <= kMaxInflaters && inflateInit(&z) == Z_OK; }
    ~Inflater()
    {
        --live;
        if (ok) inflateEnd(&z);
    }
    Inflater(const Inflater&) = delete;
    Inflater& operator=(const Inflater&) = delete;
};

// La longueur du JPEG au début de d, marque de fin comprise ; rien sinon
std::optional<size_t> jpegEnd(std::string_view d)
{
    const auto at = [&](size_t i) { return i < d.size() ? static_cast<uint8_t>(d[i]) : -1; };
    if (at(0) != 0xFF || at(1) != 0xD8) return std::nullopt;
    size_t i = 2;
    for (;;) {
        while (at(i) == 0xFF && at(i + 1) == 0xFF) ++i;
        if (at(i) != 0xFF || at(i + 1) < 0) return std::nullopt;
        const int m = at(i + 1);
        i += 2;
        if (m == 0xD9) return i;
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (at(i + 1) < 0) return std::nullopt;
        i += static_cast<size_t>(at(i) << 8 | at(i + 1));
        if (m != 0xDA) continue;
        // Données codées : jusqu'à la marque suivante qui n'est ni un octet bourré ni une reprise
        for (;;) {
            if (at(i) < 0) return std::nullopt;
            if (at(i) != 0xFF) {
                ++i;
                continue;
            }
            const int n = at(i + 1);
            if (n < 0) return std::nullopt;
            if (n != 0 && (n < 0xD0 || n > 0xD7)) break;
            i += 2;
        }
    }
}
} // namespace

struct Decoder {
    enum class K : uint8_t { Eexec, Hex, A85, RunLength, Lzw, Flate, SubFile, Dct, Fax };
    K k = K::Hex;
    // eexec
    uint16_t r = 55665;
    int hexMode = -1, skipped = 0;
    // Hex, ASCII85
    int hi = -1;
    std::array<uint8_t, 5> group{};
    size_t n = 0;
    bool first = true;
    // SubFile
    std::string eod, window;
    size_t count = 0, left = 0;
    bool counted = false, skipOnPop = false;
    // LZW, Flate
    std::unique_ptr<Lzw> lzw;
    std::unique_ptr<Inflater> flate;
    std::string pending;
    std::optional<Predictor> predictor;
    std::optional<Fax> fax;
    // Ce qui est décodé d'avance
    std::string out;
    size_t outPos = 0;
    bool done = false;
    size_t produced = 0;
};

namespace {
uint32_t base85(const std::array<uint8_t, 5>& g)
{
    uint64_t v = 0;
    for (const uint8_t d : g) v = v * 85 + d;
    return static_cast<uint32_t>(std::min<uint64_t>(v, UINT32_MAX));
}
} // namespace

Source Source::ofBytes(std::string data)
{
    Source s;
    s.data = std::make_shared<const std::string>(std::move(data));
    return s;
}

Source Source::ofString(const Obj& o)
{
    Source s;
    s.kind = Kind::Shared;
    s.str = o.s;
    s.off = o.off;
    s.len = o.len;
    return s;
}

Source Source::ofEexec(size_t up)
{
    Source s;
    s.kind = Kind::Eexec;
    s.up = up;
    s.dec = std::make_shared<Decoder>();
    s.dec->k = Decoder::K::Eexec;
    return s;
}

size_t Sources::add(Source s)
{
    list.push_back(std::move(s));
    return list.size() - 1;
}

bool Sources::isSubFile(size_t id) const { return isFilter(id) && list[id].dec->k == Decoder::K::SubFile && list[id].dec->skipOnPop; }

int Sources::read(size_t id, int depth)
{
    if (read_ >= maxRead) {
        exhausted = true;
        return -1;
    }
    const int c = readInner(id, depth);
    if (c >= 0 && (++read_ & 0xFFFFF) == 0 && tick) tick();
    return c;
}

int Sources::readInner(size_t id, int depth)
{
    if (depth > kMaxChain || id >= list.size()) return -1;
    Source& s = list[id];
    if (s.closed) return -1;
    if (!s.back.empty()) {
        s.last = s.back.back();
        s.back.pop_back();
        return s.last;
    }
    switch (s.kind) {
    case Source::Kind::Bytes: return s.pos < s.data->size() ? static_cast<uint8_t>((*s.data)[s.pos++]) : -1;
    case Source::Kind::Shared: return s.pos < s.len ? static_cast<uint8_t>(s.str->v[s.off + s.pos++]) : -1;
    case Source::Kind::Eexec: s.last = readEexec(id, depth); break;
    case Source::Kind::Filter: s.last = readFilter(id, depth); break;
    }
    if (s.last >= 0) ++s.pos;
    return s.last;
}

int Sources::readEexec(size_t id, int depth)
{
    Decoder& d = *list[id].dec;
    const size_t up = list[id].up;
    if (d.hexMode < 0) {
        // Les quatre premiers octets disent si la section est en hexadécimal ; les blancs qui précèdent sont alors passés
        std::string blanks, four;
        int c = read(up, depth + 1);
        for (; c >= 0 && isWs(c); c = read(up, depth + 1)) blanks.push_back(static_cast<char>(c));
        if (c < 0) return -1;
        for (; c >= 0; c = read(up, depth + 1)) {
            four.push_back(static_cast<char>(c));
            if (four.size() == 4) break;
        }
        d.hexMode = four.size() == 4 && std::ranges::all_of(four, [](char h) { return hexVal(static_cast<uint8_t>(h)) >= 0; });
        unreadMany(up, four);
        if (!d.hexMode) unreadMany(up, blanks);
    }
    for (;;) {
        int cipher = 0;
        if (d.hexMode) {
            for (int n = 0; n < 2;) {
                const int c = read(up, depth + 1);
                if (c < 0) return -1;
                if (isWs(c)) continue;
                const int v = hexVal(c);
                if (v < 0) return -1;
                cipher = cipher << 4 | v;
                ++n;
            }
        } else {
            cipher = read(up, depth + 1);
            if (cipher < 0) return -1;
        }
        const int plain = cipher ^ d.r >> 8;
        d.r = static_cast<uint16_t>((static_cast<uint32_t>(cipher) + d.r) * 52845u + 22719u);
        if (d.skipped < 4) { // les quatre premiers octets sont tirés au hasard
            ++d.skipped;
            continue;
        }
        return plain;
    }
}

void Sources::unreadMany(size_t id, std::string_view bytes)
{
    if (id >= list.size()) return;
    Source& s = list[id];
    if (s.kind <= Source::Kind::Shared && s.back.empty()) s.pos -= std::min(s.pos, bytes.size());
    else
        for (size_t i = bytes.size(); i-- > 0;) s.back.push_back(static_cast<uint8_t>(bytes[i]));
}

void Sources::unread(size_t id)
{
    if (id >= list.size()) return;
    Source& s = list[id];
    if (s.kind <= Source::Kind::Shared && s.back.empty()) s.pos -= s.pos > 0 ? 1 : 0;
    else if (s.last >= 0) s.back.push_back(static_cast<uint8_t>(s.last));
}

int Sources::peek(size_t id)
{
    const int c = read(id);
    if (c >= 0) unread(id);
    return c;
}

Source Sources::filter(size_t up, std::string_view name, const FilterParams& p, size_t maxOwned, size_t& owned)
{
    owned = 0;
    using K = Decoder::K;
    auto d = std::make_shared<Decoder>();
    const bool flate = name == "FlateDecode" || name == "Fl", lzw = name == "LZWDecode" || name == "LZW";
    if (name == "ASCIIHexDecode" || name == "AHx") d->k = K::Hex;
    else if (name == "ASCII85Decode" || name == "A85") d->k = K::A85;
    else if (name == "RunLengthDecode" || name == "RL") d->k = K::RunLength;
    else if (lzw) {
        d->k = K::Lzw;
        d->lzw = std::make_unique<Lzw>();
        d->lzw->early = p.earlyChange;
        owned = 3 * 4096;
    } else if (flate) d->k = K::Flate; // le décompresseur vient à la première lecture
    else if (name == "DCTDecode" || name == "DCT") d->k = K::Dct;
    else if (name == "CCITTFaxDecode" || name == "CCF") {
        d->k = K::Fax;
        d->fax.emplace(p.fax);
        owned = p.fax.columns * 16;
    }
    else if (name == "SubFileDecode") {
        d->k = K::SubFile;
        d->eod = p.eodString;
        d->count = d->left = p.eodCount;
        d->counted = p.eodString.empty() && p.eodCount > 0; // un nombre d'octets ; sans compte ni marque, tout passe
        d->skipOnPop = true;
    } else if (name == "NullEncode") d->k = K::SubFile;
    else if (name == "ReusableStreamDecode") {
        // Lu en entier dès sa création, il peut être relu (resetfile, positions)
        std::string data;
        for (int c = read(up); c >= 0; c = read(up)) {
            if (data.size() + 1 > std::min(kMaxDecoded, maxOwned)) fatal("out of memory");
            data.push_back(static_cast<char>(c));
        }
        data.shrink_to_fit();
        owned = data.capacity();
        return Source::ofBytes(std::move(data));
    } else {
        throw Error{Error::Kind::Ps, "ioerror", "unsupported filter " + lossy(name)};
    }
    if (p.predictor > 1 && (flate || lzw)) {
        const auto colors = static_cast<size_t>(std::clamp<int64_t>(p.colors, 1, 32)), bpc = static_cast<size_t>(std::clamp<int64_t>(p.bpc, 1, 16));
        const auto columns = static_cast<size_t>(std::clamp<int64_t>(p.columns, 1, 1 << 20));
        Predictor& pr = d->predictor.emplace();
        pr.kind = p.predictor;
        pr.bpp = std::max<size_t>(1, (colors * bpc + 7) / 8);
        pr.row = (colors * bpc * columns + 7) / 8;
        if (pr.row > maxOwned) fatal("out of memory");
        pr.prev.assign(pr.row, '\0');
        owned += pr.row;
    }
    Source s;
    s.kind = Source::Kind::Filter;
    s.up = up;
    s.dec = std::move(d);
    return s;
}

int Sources::readFilter(size_t id, int depth)
{
    Decoder& d = *list[id].dec;
    const size_t up = list[id].up;
    for (;;) {
        if (d.outPos < d.out.size()) {
            const int c = static_cast<uint8_t>(d.out[d.outPos++]);
            --buffered_;
            if (d.outPos == d.out.size()) d.out.clear(), d.outPos = 0;
            return c;
        }
        if (d.done) return -1;
        if (!fill(id, depth)) {
            d.done = true; // ce que la dernière étape a produit se lit encore
            d.lzw.reset();
            d.flate.reset();
            d.fax.reset();
            if (isFilter(up)) settle(up); // sa marque de fin ne doit pas rester au programme
        }
    }
}

// Décode encore un peu ; faux quand les données sont finies
bool Sources::fill(size_t id, int depth)
{
    using K = Decoder::K;
    Decoder& d = *list[id].dec;
    const size_t up = list[id].up;
    std::string produced;
    bool more = true;
    const auto next = [&] { return read(up, depth + 1); };
    const auto word = [&](uint32_t v, size_t n) {
        for (size_t i = 0; i < n; ++i) produced.push_back(static_cast<char>(v >> (24 - 8 * i)));
    };
    switch (d.k) {
    case K::Eexec:
    case K::Dct: more = false; break;
    case K::Fax:
        more = d.fax->row(next, produced);
        if (!more) unreadMany(up, d.fax->rest());
        break;
    case K::Hex:
        while (produced.empty()) {
            const int c = next();
            if (c < 0 || c == '>') {
                more = false;
                break;
            }
            const int v = hexVal(c);
            if (v < 0) continue;
            if (d.hi < 0) d.hi = v;
            else produced.push_back(static_cast<char>(d.hi << 4 | v)), d.hi = -1;
        }
        if (!more && d.hi >= 0) produced.push_back(static_cast<char>(d.hi << 4)), d.hi = -1;
        break;
    case K::A85:
        while (produced.empty()) {
            const int c = next();
            if (c < 0) {
                more = false;
                break;
            }
            if (isWs(c)) continue;
            if (c == '<' && d.first) { // « <~ » au début est facultatif ; « < » seul est un chiffre
                const int follow = next();
                if (follow == '~') {
                    d.first = false;
                    continue;
                }
                if (follow >= 0) unread(up);
            }
            d.first = false;
            if (c == '~') {
                next();
                more = false;
                break;
            }
            if (c == 'z' && d.n == 0) {
                word(0, 4);
                continue;
            }
            if (c < '!' || c > 'u') {
                more = false;
                break;
            }
            d.group[d.n++] = static_cast<uint8_t>(c - '!');
            if (d.n == 5) word(base85(d.group), 4), d.n = 0;
        }
        if (!more && d.n > 1) {
            for (size_t i = d.n; i < 5; ++i) d.group[i] = 84;
            word(base85(d.group), d.n - 1);
            d.n = 0;
        }
        break;
    case K::RunLength: {
        const int len = next();
        if (len < 0 || len == 128) more = false;
        else if (len < 128) {
            for (int i = 0; i <= len && more; ++i) {
                const int c = next();
                if (c < 0) more = false;
                else produced.push_back(static_cast<char>(c));
            }
        } else if (const int c = next(); c >= 0) produced.append(static_cast<size_t>(257 - len), static_cast<char>(c));
        else more = false;
        break;
    }
    case K::SubFile:
        if (d.counted || d.eod.empty()) {
            const int c = d.counted && d.left == 0 ? -1 : next();
            if (c < 0) more = false;
            else {
                if (d.counted) --d.left;
                produced.push_back(static_cast<char>(c));
            }
            break;
        }
        while (produced.empty() && more) {
            const int c = next();
            if (c < 0) {
                produced += d.window;
                d.window.clear();
                more = false;
                break;
            }
            d.window.push_back(static_cast<char>(c));
            if (d.window.ends_with(d.eod)) {
                if (d.count == 0) {
                    d.window.resize(d.window.size() - d.eod.size());
                    more = false;
                } else if (--d.count == 0) more = false; // un compte positif garde la marque de fin
                if (!more) {
                    produced += d.window;
                    d.window.clear();
                    break;
                }
            }
            if (d.window.size() > d.eod.size()) {
                const size_t extra = d.window.size() - d.eod.size();
                produced.append(d.window, 0, extra);
                d.window.erase(0, extra);
            }
        }
        break;
    case K::Flate:
    case K::Lzw: {
        std::string input = std::move(d.pending);
        d.pending.clear();
        bool eof = false;
        while (input.empty() || (input.size() < 4096 && d.k == K::Flate && !eof)) {
            const int c = next();
            if (c < 0) {
                eof = true;
                break;
            }
            input.push_back(static_cast<char>(c));
        }
        size_t used = 0;
        bool finished = false;
        if (d.k == K::Flate) {
            if (!d.flate) d.flate = std::make_unique<Inflater>(inflaters_);
            if (!d.flate->ok) finished = true;
            else {
                produced.resize(64 * 1024);
                z_stream& z = d.flate->z;
                z.next_in = reinterpret_cast<Bytef*>(input.data());
                z.avail_in = static_cast<uInt>(input.size());
                z.next_out = reinterpret_cast<Bytef*>(produced.data());
                z.avail_out = static_cast<uInt>(produced.size());
                const int r = inflate(&z, Z_NO_FLUSH);
                finished = r != Z_OK && r != Z_BUF_ERROR;
                used = input.size() - z.avail_in;
                produced.resize(produced.size() - z.avail_out);
            }
        } else {
            while (used < input.size() && !finished) finished = !d.lzw->feed(static_cast<uint8_t>(input[used++]), produced);
        }
        const std::string_view rest = std::string_view(input).substr(used);
        if (finished) {
            unreadMany(up, rest); // ce qui suit les données appartient au fichier
            more = false;
        } else if (used == 0 && produced.empty() && (eof || input.empty())) more = false;
        else d.pending = rest;
        break;
    }
    }
    if (d.predictor) produced = d.predictor->undo(produced, !more);
    d.produced += produced.size();
    if (d.produced > kMaxDecoded || buffered_ + produced.size() > kMaxDecoded) return false;
    buffered_ += produced.size();
    d.out = std::move(produced);
    d.outPos = 0;
    return more;
}

std::shared_ptr<const std::string> Sources::dct(size_t id)
{
    if (!isFilter(id)) return nullptr;
    if (list[id].data) return list[id].data;
    if (list[id].dec->k != Decoder::K::Dct) return nullptr;
    const size_t up = list[id].up;
    if (up >= list.size()) return nullptr;
    std::string raw;
    Source& u = list[up];
    if (u.kind == Source::Kind::Bytes && u.back.empty()) {
        // Sur le programme lui-même : jusqu'à la marque de fin du JPEG
        const std::string_view rest = std::string_view(*u.data).substr(std::min(u.pos, u.data->size()));
        const size_t end = std::min(jpegEnd(rest).value_or(rest.size()), rest.size());
        u.pos += end;
        raw = rest.substr(0, end);
    } else {
        for (int c = read(up); c >= 0 && raw.size() <= kMaxDecoded; c = read(up)) raw.push_back(static_cast<char>(c));
    }
    return list[id].data = std::make_shared<const std::string>(std::move(raw));
}

void Sources::settle(size_t id)
{
    unfinished_.reset();
    for (int n = 0; n < kMaxChain && isFilter(id); ++n, id = list[id].up)
        if (read(id) >= 0) {
            unread(id);
            unfinished_ = id;
            return;
        }
}

void Sources::resume(size_t src)
{
    if (!unfinished_) return;
    const size_t first = *unfinished_;
    size_t under = first;
    for (int n = 0; n < kMaxChain && under != src && isFilter(under); ++n) under = list[under].up;
    if (under != src) return;
    for (size_t id = first; id != src; id = list[id].up)
        while (read(id) >= 0) {}
    unfinished_.reset();
}

void Sources::close(size_t id)
{
    if (id >= list.size()) return;
    list[id].closed = true;
    if (list[id].kind != Source::Kind::Filter) return;
    Decoder& d = *list[id].dec; // rien ne le relira
    d.lzw.reset();
    d.flate.reset();
    buffered_ -= d.out.size() - d.outPos;
    d.out.clear();
    d.out.shrink_to_fit();
    d.outPos = 0;
    d.done = true;
}

void Sources::reset(size_t id)
{
    if (id >= list.size() || list[id].kind > Source::Kind::Shared) return;
    list[id].pos = 0;
    list[id].back.clear();
    list[id].closed = false;
}

std::optional<size_t> Sources::position(size_t id) const
{
    if (id >= list.size()) return std::nullopt;
    return list[id].pos - std::min(list[id].pos, list[id].back.size());
}

bool Sources::setPosition(size_t id, size_t pos)
{
    if (id >= list.size() || list[id].kind > Source::Kind::Shared) return false;
    Source& s = list[id];
    if (pos > (s.kind == Source::Kind::Bytes ? s.data->size() : s.len)) return false;
    s.pos = pos;
    s.back.clear();
    s.closed = false;
    return true;
}

int64_t Sources::available(size_t id) const
{
    if (id >= list.size() || list[id].closed) return -1;
    const Source& s = list[id];
    if (s.kind > Source::Kind::Shared) return 1;
    const size_t size = s.kind == Source::Kind::Bytes ? s.data->size() : s.len;
    return static_cast<int64_t>(size - std::min(size, s.pos) + s.back.size());
}

} // namespace img::ps

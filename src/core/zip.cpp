#include "zip.h"

#include <zlib.h>

#include <algorithm>
#include <cstring>

namespace img {

namespace {
uint16_t le16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | p[1] << 8); }
uint32_t le32(const uint8_t* p) { return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint64_t le64(const uint8_t* p) { return static_cast<uint64_t>(le32(p)) | static_cast<uint64_t>(le32(p + 4)) << 32; }
void put16(std::vector<uint8_t>& o, uint32_t v)
{
    o.push_back(static_cast<uint8_t>(v));
    o.push_back(static_cast<uint8_t>(v >> 8));
}
void put32(std::vector<uint8_t>& o, uint32_t v)
{
    put16(o, v & 0xffff);
    put16(o, v >> 16);
}
uint32_t crcOf(const std::vector<uint8_t>& d)
{
    uLong c = crc32(0, nullptr, 0);
    size_t at = 0;
    while (at < d.size()) {
        const uInt n = static_cast<uInt>(std::min<size_t>(d.size() - at, 1u << 30));
        c = crc32(c, d.data() + at, n);
        at += n;
    }
    return static_cast<uint32_t>(c);
}
} // namespace

std::optional<ZipReader> ZipReader::open(const std::vector<uint8_t>& b, std::string* error)
{
    const auto fail = [&](const char* why) -> std::optional<ZipReader> {
        if (error) *error = why;
        return std::nullopt;
    };
    if (b.size() < 22) return fail("archive ZIP trop courte");
    // La fin du répertoire central, dans les derniers 64 Kio
    size_t eocd = std::string::npos;
    const size_t lowest = b.size() > 22 + 65535 ? b.size() - 22 - 65535 : 0;
    for (size_t i = b.size() - 22 + 1; i-- > lowest;)
        if (le32(&b[i]) == 0x06054b50) {
            eocd = i;
            break;
        }
    if (eocd == std::string::npos) return fail("pas une archive ZIP (fin du répertoire central introuvable)");
    uint64_t count = le16(&b[eocd + 10]), dirSize = le32(&b[eocd + 12]), dirAt = le32(&b[eocd + 16]);
    // ZIP64 : le localisateur juste avant
    if ((count == 0xffff || dirAt == 0xffffffff) && eocd >= 20 && le32(&b[eocd - 20]) == 0x07064b50) {
        const uint64_t at = le64(&b[eocd - 12]);
        if (at + 56 > b.size() || le32(&b[at]) != 0x06064b50) return fail("archive ZIP64 abîmée");
        count = le64(&b[at + 32]);
        dirSize = le64(&b[at + 40]);
        dirAt = le64(&b[at + 48]);
    }
    if (count > kMaxEntries) return fail("trop d'entrées dans l'archive ZIP");
    if (dirAt > b.size() || dirSize > b.size() - dirAt) return fail("répertoire central de l'archive ZIP hors du fichier");
    ZipReader z;
    z.bytes_ = &b;
    size_t p = static_cast<size_t>(dirAt);
    for (uint64_t k = 0; k < count; ++k) {
        if (p + 46 > b.size() || le32(&b[p]) != 0x02014b50) return fail("répertoire central de l'archive ZIP abîmé");
        Entry e;
        e.method = le16(&b[p + 10]);
        e.crc = le32(&b[p + 16]);
        e.compressed = le32(&b[p + 20]);
        e.size = le32(&b[p + 24]);
        const size_t nameLen = le16(&b[p + 28]), extraLen = le16(&b[p + 30]), commentLen = le16(&b[p + 32]);
        e.local = le32(&b[p + 42]);
        if (p + 46 + nameLen + extraLen + commentLen > b.size()) return fail("répertoire central de l'archive ZIP abîmé");
        e.name.assign(reinterpret_cast<const char*>(&b[p + 46]), nameLen);
        // Champ ZIP64 des tailles et de la position
        size_t x = p + 46 + nameLen;
        const size_t xEnd = x + extraLen;
        while (x + 4 <= xEnd) {
            const uint16_t id = le16(&b[x]), len = le16(&b[x + 2]);
            if (x + 4 + len > xEnd) break;
            if (id == 1) {
                size_t q = x + 4;
                const auto take = [&](uint64_t& v) {
                    if (v == 0xffffffff && q + 8 <= x + 4 + len) {
                        v = le64(&b[q]);
                        q += 8;
                    }
                };
                take(e.size);
                take(e.compressed);
                take(e.local);
            }
            x += 4 + len;
        }
        z.entries_.push_back(std::move(e));
        p += 46 + nameLen + extraLen + commentLen;
    }
    return z;
}

bool ZipReader::has(const std::string& name) const
{
    return std::any_of(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.name == name; });
}

std::optional<std::vector<uint8_t>> ZipReader::read(const std::string& name, size_t maxSize, std::string* error) const
{
    const auto it = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) { return e.name == name; });
    if (it == entries_.end()) return std::nullopt;
    const auto fail = [&](const std::string& why) -> std::optional<std::vector<uint8_t>> {
        if (error) *error = name + " : " + why;
        return std::nullopt;
    };
    const std::vector<uint8_t>& b = *bytes_;
    if (it->size > maxSize) return fail("entrée trop grosse");
    if (it->local + 30 > b.size() || le32(&b[it->local]) != 0x04034b50) return fail("en-tête local abîmé");
    const size_t data = static_cast<size_t>(it->local) + 30 + le16(&b[it->local + 26]) + le16(&b[it->local + 28]);
    if (data > b.size() || it->compressed > b.size() - data) return fail("données hors de l'archive");
    std::vector<uint8_t> out;
    if (it->method == 0) {
        if (it->compressed != it->size) return fail("taille incohérente");
        out.assign(b.begin() + static_cast<std::ptrdiff_t>(data), b.begin() + static_cast<std::ptrdiff_t>(data + it->size));
    } else if (it->method == 8) {
        if (it->size / 1032 > it->compressed) return fail("taille incohérente"); // plus que Deflate ne peut gagner : ne rien réserver (PhotoCraft #1956)
        out.resize(static_cast<size_t>(it->size));
        z_stream s{};
        if (inflateInit2(&s, -MAX_WBITS) != Z_OK) return fail("décompression impossible");
        s.next_in = const_cast<Bytef*>(b.data() + data);
        s.avail_in = static_cast<uInt>(std::min<uint64_t>(it->compressed, 0xffffffffu));
        s.next_out = out.data();
        s.avail_out = static_cast<uInt>(out.size());
        const int r = inflate(&s, Z_FINISH);
        const uint64_t produced = s.total_out;
        inflateEnd(&s);
        if (r != Z_STREAM_END || produced != it->size) return fail("données compressées abîmées");
    } else {
        return fail("méthode de compression non prise en charge");
    }
    if (crcOf(out) != it->crc) return fail("somme de contrôle fausse");
    return out;
}

std::optional<std::string> zipMimetype(const std::vector<uint8_t>& b)
{
    if (b.size() < 38 || le32(&b[0]) != 0x04034b50 || le16(&b[8]) != 0) return std::nullopt;
    const size_t nameLen = le16(&b[26]), extraLen = le16(&b[28]);
    const uint32_t size = le32(&b[18]);
    if (nameLen != 8 || std::memcmp(&b[30], "mimetype", 8) != 0 || size > 256) return std::nullopt;
    const size_t at = 30 + nameLen + extraLen;
    if (at + size > b.size()) return std::nullopt;
    return std::string(reinterpret_cast<const char*>(&b[at]), size);
}

void ZipWriter::add(const std::string& name, const std::vector<uint8_t>& data, bool store)
{
    if (full_ = full_ || out_.size() + data.size() > most_; full_) return;
    std::vector<uint8_t> packed;
    uint16_t method = 0;
    if (!store && !data.empty()) {
        z_stream s{};
        deflateInit2(&s, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
        packed.resize(deflateBound(&s, static_cast<uLong>(data.size())));
        s.next_in = const_cast<Bytef*>(data.data());
        s.avail_in = static_cast<uInt>(data.size());
        s.next_out = packed.data();
        s.avail_out = static_cast<uInt>(packed.size());
        deflate(&s, Z_FINISH);
        packed.resize(s.total_out);
        deflateEnd(&s);
        method = 8;
        if (packed.size() >= data.size()) packed.clear(), method = 0; // rien à gagner
    }
    const std::vector<uint8_t>& body = method == 8 ? packed : data;
    const uint32_t crc = crcOf(data);
    const uint32_t local = static_cast<uint32_t>(out_.size());
    put32(out_, 0x04034b50);
    put16(out_, 20);
    put16(out_, 0x0800); // noms en UTF-8
    put16(out_, method);
    put16(out_, 0);
    put16(out_, 0x21);
    put32(out_, crc);
    put32(out_, static_cast<uint32_t>(body.size()));
    put32(out_, static_cast<uint32_t>(data.size()));
    put16(out_, static_cast<uint32_t>(name.size()));
    put16(out_, 0);
    out_.insert(out_.end(), name.begin(), name.end());
    out_.insert(out_.end(), body.begin(), body.end());
    central_.push_back({name, method, crc, static_cast<uint32_t>(body.size()), static_cast<uint32_t>(data.size()), local});
}

std::vector<uint8_t> ZipWriter::finish()
{
    const uint32_t dirAt = static_cast<uint32_t>(out_.size());
    for (const Central& c : central_) {
        put32(out_, 0x02014b50);
        put16(out_, 20);
        put16(out_, 20);
        put16(out_, 0x0800);
        put16(out_, c.method);
        put16(out_, 0);
        put16(out_, 0x21);
        put32(out_, c.crc);
        put32(out_, c.compressed);
        put32(out_, c.size);
        put16(out_, static_cast<uint32_t>(c.name.size()));
        put16(out_, 0);
        put16(out_, 0);
        put16(out_, 0);
        put16(out_, 0);
        put32(out_, 0);
        put32(out_, c.local);
        out_.insert(out_.end(), c.name.begin(), c.name.end());
    }
    const uint32_t dirSize = static_cast<uint32_t>(out_.size()) - dirAt;
    put32(out_, 0x06054b50);
    put16(out_, 0);
    put16(out_, 0);
    put16(out_, static_cast<uint32_t>(central_.size()));
    put16(out_, static_cast<uint32_t>(central_.size()));
    put32(out_, dirSize);
    put32(out_, dirAt);
    put16(out_, 0);
    if (full_ || out_.size() > most_) return {};
    std::vector<uint8_t> done;
    done.swap(out_);
    central_.clear();
    return done;
}

} // namespace img

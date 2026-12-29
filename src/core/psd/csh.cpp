#include "csh.h"

#include "psdstyle.h"

#include <algorithm>
#include <limits>

namespace img::psd {

namespace {
constexpr size_t kMaxFile = 64u << 20, kMaxShapes = 10'000, kMaxRecords = 1'000'000, kMaxName = 32'768, kRecord = 26;

[[noreturn]] void invalid() { throw PsdError(""); }

void zeros(View padding)
{
    if (std::ranges::any_of(padding, [](uint8_t b) { return b != 0; })) invalid();
}

// Chaque longueur est suivie d'exactement ses points, ouverts ou fermés comme elle : un fichier abîmé ne change pas une forme
void check(View records)
{
    size_t pending = 0;
    bool closed = false;
    for (size_t at = 0; at < records.size(); at += kRecord) {
        Reader r(records.subspan(at, kRecord));
        const int selector = r.u16();
        if ((selector == 0 || selector == 3) && !pending) {
            pending = r.u16();
            closed = selector == 0;
        } else if (((selector >= 1 && selector <= 2) || (selector >= 4 && selector <= 5)) && pending && closed == (selector <= 2)) {
            --pending;
        } else if (selector < 6 || selector > 8 || pending) {
            invalid();
        }
    }
    if (pending) invalid();
}

ShapePreset readShape(Reader& r, size_t& records)
{
    ShapePreset out;
    const size_t units = r.count(r.u32(), 2);
    if (units > kMaxName) invalid();
    std::vector<uint16_t> name(units);
    for (uint16_t& u : name) u = r.u16();
    if (!name.empty() && !name.back()) name.pop_back();
    out.name = fromUtf16(name);
    // Les bibliothèques d'Adobe donnent une clé de traduction suivie du nom
    if (const size_t at = out.name.find('='); out.name.starts_with("$$$/") && at != std::string::npos) out.name.erase(0, at + 1);
    zeros(r.bytes((4 - r.pos() % 4) % 4));
    if (r.u32() != 1) invalid();
    const uint32_t length = r.u32();
    if (length % 4) invalid();
    Reader shape(r.bytes(length));
    const View id = shape.bytes(shape.u8());
    out.id.assign(id.begin(), id.end());
    const int64_t top = shape.i32(), left = shape.i32(), bottom = shape.i32(), right = shape.i32();
    constexpr int64_t limit = std::numeric_limits<int>::max();
    if (bottom <= top || right <= left || bottom - top > limit || right - left > limit) invalid();
    const size_t n = shape.remaining() / kRecord;
    if (records + n > kMaxRecords) invalid();
    records += n;
    const View path = shape.bytes(n * kRecord);
    if (shape.remaining() > 3) invalid();
    zeros(shape.rest());
    check(path);
    out.path = fitPath(parsePath(path, static_cast<int>(right - left), static_cast<int>(bottom - top)), 0, 0, 100, 100, true);
    std::erase_if(out.path.subpaths, [](const Subpath& s) { return s.knots.empty(); });
    if (out.path.subpaths.empty()) invalid();
    return out;
}
} // namespace

CshRead readCsh(View data)
{
    CshRead out;
    try {
        if (data.size() > kMaxFile) invalid();
        Reader r(data);
        if (r.tag() != "cush" || r.u32() != 2) invalid();
        const size_t n = r.count(r.u32(), 32);
        if (!n || n > kMaxShapes) invalid();
        size_t records = 0;
        for (size_t i = 0; i < n; ++i) out.shapes.push_back(readShape(r, records));
        if (!r.atEnd()) invalid();
    } catch (const PsdError&) {
        out = {{}, translate("core", "ce n'est pas un fichier de formes personnalisées")};
    }
    return out;
}

} // namespace img::psd

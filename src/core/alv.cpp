#include "alv.h"

#include "psd/psdio.h"

#include <cmath>

namespace img {
namespace {

constexpr int legacy = 29, extended = 62;

bool valid(int black, int white, int low, int high, int gamma)
{
    return black >= 0 && black <= 253 && white >= 2 && white <= 255 && black < white &&
           low >= 0 && low <= 255 && high >= 0 && high <= 255 && gamma >= 10 && gamma <= 999;
}

} // namespace

std::optional<LevelRecords> readAlv(std::span<const uint8_t> bytes)
{
    if (bytes.size() < 2 + legacy * 10 || bytes.size() > kMaxAlvBytes) return {};
    try {
        psd::Reader r(bytes);
        if (r.u16() != 2) return {};
        LevelRecords levels{};
        int count = legacy;
        for (int i = 0; i < count; ++i) {
            const int black = r.u16(), white = r.u16(), low = r.u16(), high = r.u16(), gamma = r.u16();
            if (i < static_cast<int>(levels.size())) {
                if (!valid(black, white, low, high, gamma)) return {};
                levels[i] = {black / 255.f, white / 255.f, gamma / 100.f, low / 255.f, high / 255.f};
            } else {
                // Les cases inutilisées sont neutres ou réservées. Ne pas perdre un réglage de couche supplémentaire.
                const bool unused = black == 0 && low == 0 && ((white == 255 && high == 255 && gamma == 100) || (!white && !high && !gamma));
                if (!unused) return {};
            }
            if (i + 1 == legacy && !r.atEnd()) {
                if (r.tag() != "Lvls" || r.u16() != 3) return {};
                count = r.u16(); // nombre total, y compris les 29 premières entrées
                if (count < legacy || count > extended || r.remaining() != static_cast<size_t>(count - legacy) * 10) return {};
            }
        }
        return levels;
    } catch (const psd::PsdError&) {
        return {};
    }
}

std::vector<uint8_t> writeAlv(const LevelRecords& levels)
{
    psd::Writer w;
    w.u16(2);
    for (int i = 0; i < extended; ++i) {
        if (i == legacy) {
            w.tag("Lvls");
            w.u16(3);
            w.u16(extended);
        }
        const auto c = i < static_cast<int>(levels.size()) ? levels[i] : LevelsChannel{};
        const auto code = [](float v, float scale) { return v >= 0 && v <= 10.f ? int(std::lround(v * scale)) : -1; };
        const int black = code(c.inBlack, 255), white = code(c.inWhite, 255);
        const int low = code(c.outBlack, 255), high = code(c.outWhite, 255), gamma = code(c.gamma, 100);
        if (!valid(black, white, low, high, gamma)) return {};
        for (int v : {black, white, low, high, gamma}) w.u16(static_cast<uint16_t>(v));
    }
    return std::move(w.out);
}

} // namespace img

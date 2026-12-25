#include "core/vibrancetables.h"

#include "core/adjust.h"
#include "core/parallel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <mutex>
#include <span>
#include <zlib.h>

namespace img::vibrancetable {
namespace {

constexpr int kGrid = 33;
constexpr size_t kTableLen = size_t{kGrid} * kGrid * kGrid * 3;

// Valeurs des curseurs dont la réponse a été mesurée
constexpr uint8_t kPositive[] = {1, 2, 3, 5, 7, 10, 15, 20, 25, 30, 40, 50, 60, 70, 80, 90, 100};
constexpr uint8_t kNegative[] = {1, 3, 10, 25, 50, 75, 90, 100};
constexpr uint8_t kAnchors[] = {1, 5, 10, 25, 40, 50, 60, 75, 90, 100};

struct Measured {
    int value, grid;
    std::vector<float> table;
};
// Curseur puis signe : le premier +, le premier -, le second +, le second -
using Runs = std::array<std::vector<Measured>, 4>;

int level(int i) { return std::min(i * (256 / (kGrid - 1)), 255); }

std::vector<uint8_t> unpack(const Packed& p, size_t expected)
{
    std::vector<uint8_t> out(expected);
    uLongf size = static_cast<uLongf>(expected);
    if (uncompress(out.data(), &size, p.data, static_cast<uLong>(p.size)) != Z_OK || size != expected) out.clear();
    return out;
}

std::vector<float> fractions(const std::vector<uint8_t>& bytes)
{
    std::vector<float> out(bytes.size());
    std::ranges::transform(bytes, out.begin(), [](uint8_t v) { return static_cast<float>(v) / 255.f; });
    return out;
}

const Runs* modern()
{
    static const std::optional<Runs> runs = []() -> std::optional<Runs> {
        constexpr std::array<std::span<const uint8_t>, 4> kRuns{kPositive, kNegative, kPositive, kNegative};
        size_t count = 0;
        for (const auto& r : kRuns) count += r.size();
        const std::vector<uint8_t> raw = unpack(kModernPacked, count * kTableLen);
        if (raw.empty()) return std::nullopt;
        std::vector<uint8_t> identity;
        identity.reserve(kTableLen);
        for (int b = 0; b < kGrid; ++b)
            for (int g = 0; g < kGrid; ++g)
                for (int r = 0; r < kGrid; ++r)
                    for (const int i : {r, g, b}) identity.push_back(static_cast<uint8_t>(level(i)));
        Runs out;
        const uint8_t* diff = raw.data();
        for (size_t run = 0; run < 4; ++run) {
            // Chaque table est rangée comme son écart à la précédente (la première : à la grille d'entrée), et chaque
            // octet de cet écart moins celui du triplet précédent le long du rouge
            std::vector<uint8_t> bytes = identity;
            for (const uint8_t value : kRuns[run]) {
                for (size_t line = 0; line < kTableLen; line += size_t{kGrid} * 3) {
                    uint8_t prev[3] = {0, 0, 0};
                    for (size_t i = 0; i < size_t{kGrid} * 3; ++i) {
                        prev[i % 3] = static_cast<uint8_t>(prev[i % 3] + *diff++);
                        bytes[line + i] = static_cast<uint8_t>(bytes[line + i] + prev[i % 3]);
                    }
                }
                out[run].push_back({value, kGrid, fractions(bytes)});
            }
        }
        return out;
    }();
    return runs ? &*runs : nullptr;
}

const Runs* balance()
{
    static const std::optional<Runs> runs = []() -> std::optional<Runs> {
        const auto grid = [](int anchor) { return anchor == 25 || anchor == 50 || anchor == 100 ? 33 : 17; };
        size_t expected = 0;
        for (const int a : kAnchors) expected += static_cast<size_t>(grid(a) * grid(a) * grid(a) * 3) * 4;
        const std::vector<uint8_t> raw = unpack(kBalancePacked, expected);
        if (raw.empty()) return std::nullopt;
        Runs out;
        const uint8_t* diff = raw.data();
        for (auto& run : out)
            for (const int a : kAnchors) {
                const size_t n = static_cast<size_t>(grid(a)), row = n * 3;
                std::vector<uint8_t> bytes(n * n * n * 3);
                for (size_t line = 0; line < bytes.size(); line += row) {
                    uint8_t prev[3] = {0, 0, 0};
                    for (size_t i = 0; i < row; ++i) bytes[line + i] = prev[i % 3] = static_cast<uint8_t>(prev[i % 3] + *diff++);
                }
                run.push_back({a, grid(a), fractions(bytes)});
            }
        return out;
    }();
    return runs ? &*runs : nullptr;
}

// Place de v sur une grille mesurée : pas de 256 / (n - 1) niveaux, le dernier plus court puisqu'elle finit à 255
float onGrid(float v, int n)
{
    const float step = static_cast<float>(256 / (n - 1)), last = static_cast<float>(n - 2) * step;
    const float x = std::clamp(v, 0.f, 1.f) * 255.f;
    const float pos = x <= last ? x / step : static_cast<float>(n - 2) + (x - last) / (255.f - last);
    return pos / static_cast<float>(n - 1);
}

Rgb read(const std::vector<float>& table, int n, const Rgb& c)
{
    const float at[3] = {onGrid(c[0], n), onGrid(c[1], n), onGrid(c[2], n)};
    Rgb out;
    lut3dSample(table, n, at, true, out.data());
    return out;
}

// c à travers un curseur (axis 0 ou 1) à value (-100 à 100) ; entre deux valeurs mesurées, leurs réponses se mêlent
Rgb stage(const Runs& runs, int axis, float value, const Rgb& c)
{
    const float m = std::min(std::abs(value), 100.f);
    if (!(m > 0)) return c;
    const auto& run = runs[static_cast<size_t>(axis * 2 + (value < 0 ? 1 : 0))];
    auto hi = std::ranges::find_if(run, [m](const Measured& t) { return static_cast<float>(t.value) >= m; });
    if (hi == run.end()) hi = std::prev(run.end());
    const bool first = hi == run.begin();
    const Rgb lower = first ? c : read(std::prev(hi)->table, std::prev(hi)->grid, c), upper = read(hi->table, hi->grid, c);
    const float low = first ? 0.f : static_cast<float>(std::prev(hi)->value), w = (m - low) / (static_cast<float>(hi->value) - low);
    Rgb out;
    for (size_t k = 0; k < 3; ++k) out[k] = lower[k] + (upper[k] - lower[k]) * w;
    return out;
}

// La méthode actuelle : un seul des deux curseurs, « Utiliser l'ancienne version » décochée
bool current(const Adjustment& a, bool legacy) { return !legacy && !a.legacy && (a.vibrance != 0) != (a.vibranceSaturation != 0); }

} // namespace

Plan plan(const Adjustment& a, bool legacy)
{
    const Runs* method = current(a, legacy) ? modern() : nullptr;
    const Runs* white = a.temperature != 0 || a.tint != 0 ? balance() : nullptr;
    if (!method && !white) return {};
    const std::array<float, 4> key{a.temperature, a.tint, method ? a.vibrance : 0.f, method ? a.vibranceSaturation : 0.f};
    struct Kept {
        std::array<float, 4> key;
        Table table;
    };
    static std::mutex lock;
    static std::vector<Kept> kept; // la plus récente en dernier
    {
        const std::lock_guard guard(lock);
        if (const auto it = std::ranges::find(kept, key, &Kept::key); it != kept.end()) {
            std::rotate(it, it + 1, kept.end());
            return {kept.back().table, method != nullptr};
        }
    }
    auto table = std::make_shared<std::vector<float>>(kTableLen);
    parallelFor(static_cast<size_t>(kGrid), [&](size_t b) {
        float* out = table->data() + b * kGrid * kGrid * 3;
        for (int g = 0; g < kGrid; ++g)
            for (int r = 0; r < kGrid; ++r, out += 3) {
                Rgb c{static_cast<float>(level(r)) / 255.f, static_cast<float>(level(g)) / 255.f, static_cast<float>(level(static_cast<int>(b))) / 255.f};
                if (white) c = stage(*white, 1, a.tint, stage(*white, 0, a.temperature, c));
                if (method) c = stage(*method, 1, a.vibranceSaturation, stage(*method, 0, a.vibrance, c));
                std::ranges::copy(c, out);
            }
    });
    const std::lock_guard guard(lock);
    if (kept.size() >= 8) kept.erase(kept.begin());
    kept.push_back({key, table});
    return {table, method != nullptr};
}

Rgb sample(const std::vector<float>& table, const Rgb& c) { return read(table, kGrid, c); }

std::optional<std::pair<int, int>> whiteBalance(const Rgb& given, const Adjustment& a)
{
    const Runs* white = balance();
    const Runs* method = current(a, false) ? modern() : nullptr;
    if (!white) return std::nullopt;
    Rgb c;
    for (size_t k = 0; k < 3; ++k) c[k] = std::isfinite(given[k]) ? std::clamp(given[k], 0.f, 1.f) : 0.f;
    struct Best {
        float chroma = INFINITY;
        int distance = 0, temperature = 0, tint = 0;
    };
    std::array<Best, 201> rows;
    parallelFor(rows.size(), [&](size_t i) {
        const int temperature = static_cast<int>(i) - 100;
        const Rgb warmed = stage(*white, 0, static_cast<float>(temperature), c);
        Best& best = rows[i];
        for (int tint = -100; tint <= 100; ++tint) {
            Rgb o = stage(*white, 1, static_cast<float>(tint), warmed);
            if (method) o = stage(*method, 1, a.vibranceSaturation, stage(*method, 0, a.vibrance, o));
            else o = legacyVibrance(o, a.vibrance, a.vibranceSaturation);
            const auto [lo, hi] = std::ranges::minmax(o);
            // À moins d'un millième de niveau, deux couleurs sont aussi grises l'une que l'autre
            const float chroma = std::round((hi - lo) * 255000.f);
            const int distance = std::abs(temperature) + std::abs(tint);
            if (chroma < best.chroma || (chroma == best.chroma && distance < best.distance)) best = {chroma, distance, temperature, tint};
        }
    });
    Best best = rows[0];
    for (const Best& r : rows)
        if (r.chroma < best.chroma || (r.chroma == best.chroma && r.distance < best.distance)) best = r;
    return std::pair{best.temperature, best.tint};
}

} // namespace img::vibrancetable

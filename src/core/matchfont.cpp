#include "matchfont.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace img::matchfont {

const char32_t* const kLatin = U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
const char32_t* const kJapanese = U"あいうえおかきくけこさしすせそたちつてとなにぬねのアイウエオカキクケコサシスセソ日本語文字一人大中山川";

namespace {

constexpr size_t kMaxComponents = 8192; // au-delà, la boîte est surtout de la texture, pas du texte
constexpr int kMinGlyphPx = 6;          // un glyphe plus court ne distingue pas les polices
constexpr float kMinContrast = 0.2f;

struct Component {
    int x0, y0, x1, y1;
    int pixels;
};

// a et b se chevauchent horizontalement d'au moins la moitié du plus étroit (le point d'un i, un accent)
bool stacked(const Component& a, const Component& b)
{
    const int overlap = std::max(0, std::min(a.x1, b.x1) - std::max(a.x0, b.x0));
    return overlap * 2 >= std::min(a.x1 - a.x0, b.x1 - b.x0);
}

// Forme d'un point ou d'un accent : pas plus haut que deux fois sa largeur
bool isMark(const Component& c) { return c.y1 - c.y0 <= (c.x1 - c.x0) * 2; }

std::vector<float> blur(const std::vector<float>& cells)
{
    const auto pass = [](const std::vector<float>& src, int dx, int dy) {
        std::vector<float> out(static_cast<size_t>(kGrid * kGrid), 0.0f);
        const auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < kGrid && y < kGrid ? src[static_cast<size_t>(y * kGrid + x)] : 0.0f; };
        for (int y = 0; y < kGrid; ++y)
            for (int x = 0; x < kGrid; ++x) out[static_cast<size_t>(y * kGrid + x)] = (at(x - dx, y - dy) + 2 * at(x, y) + at(x + dx, y + dy)) / 4;
        return out;
    };
    return pass(pass(cells, 1, 0), 0, 1);
}

Glyph normalise(const Coverage& cov, const std::vector<uint32_t>& labels, const Component& u, const std::vector<uint32_t>& in)
{
    const float uw = static_cast<float>(u.x1 - u.x0), uh = static_cast<float>(u.y1 - u.y0);
    const float scale = kGrid / std::max(uw, uh);
    const float ox = (kGrid - uw * scale) / 2, oy = (kGrid - uh * scale) / 2;
    std::vector<float> cells(static_cast<size_t>(kGrid * kGrid), 0.0f);
    constexpr int kSub = 3;
    for (int gy = 0; gy < kGrid; ++gy)
        for (int gx = 0; gx < kGrid; ++gx) {
            float sum = 0;
            for (int sy = 0; sy < kSub; ++sy)
                for (int sx = 0; sx < kSub; ++sx) {
                    const float fx = (gx + (sx + 0.5f) / kSub - ox) / scale, fy = (gy + (sy + 0.5f) / kSub - oy) / scale;
                    if (fx < 0 || fy < 0 || fx >= uw || fy >= uh) continue;
                    const size_t i = static_cast<size_t>(u.y0 + static_cast<int>(fy)) * cov.width + u.x0 + static_cast<int>(fx);
                    if (labels[i] == 0 || std::find(in.begin(), in.end(), labels[i]) != in.end()) sum += cov.ink[i];
                }
            cells[static_cast<size_t>(gy * kGrid + gx)] = sum / (kSub * kSub);
        }
    return {blur(cells), std::log(uw / uh)};
}

} // namespace

float overWhite(float r, float g, float b, float a)
{
    a = std::isfinite(a) ? std::clamp(a, 0.0f, 1.0f) : 1.0f;
    float y = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    y = std::isfinite(y) ? std::clamp(y, 0.0f, 1.0f) : 1.0f;
    return a * y + (1 - a);
}

bool toCoverage(int width, int height, std::vector<float> lum, Coverage& out)
{
    std::array<uint64_t, 256> hist{};
    for (float v : lum) ++hist[static_cast<size_t>(std::clamp(std::round(v * 255), 0.0f, 255.0f))];
    uint64_t total = 0;
    double sumAll = 0;
    for (size_t i = 0; i < 256; ++i) {
        total += hist[i];
        sumAll += static_cast<double>(i) * static_cast<double>(hist[i]);
    }
    bool found = false;
    double bestVar = 0;
    uint64_t bn0 = 0, bn1 = 0;
    float dark = 0, light = 0;
    uint64_t n0 = 0;
    double sum0 = 0;
    for (size_t t = 0; t < 256; ++t) {
        n0 += hist[t];
        sum0 += static_cast<double>(t) * static_cast<double>(hist[t]);
        const uint64_t n1 = total - n0;
        if (n0 == 0 || n1 == 0) continue;
        const double m0 = sum0 / static_cast<double>(n0), m1 = (sumAll - sum0) / static_cast<double>(n1);
        const double var = static_cast<double>(n0) * static_cast<double>(n1) * (m1 - m0) * (m1 - m0);
        if (var > bestVar) {
            bestVar = var;
            found = true;
            bn0 = n0, bn1 = n1;
            dark = static_cast<float>(m0 / 255), light = static_cast<float>(m1 / 255);
        }
    }
    if (!found || light - dark < kMinContrast) return false;
    const bool darkInk = bn0 <= bn1;
    const float span = light - dark;
    for (float& v : lum) v = std::clamp(darkInk ? (light - v) / span : (v - dark) / span, 0.0f, 1.0f);
    out = {width, height, std::move(lum)};
    return true;
}

std::vector<Glyph> glyphsOf(const Coverage& cov, float minLine, float minPart)
{
    const int w = cov.width, h = cov.height;
    if (w <= 0 || h <= 0) return {};
    const size_t n = static_cast<size_t>(w) * h;
    std::vector<uint8_t> mask(n);
    for (size_t i = 0; i < n; ++i) mask[i] = cov.ink[i] >= 0.5f;
    // L'encre en composantes connexes (8 voisins) ; 0 : aucune, la composante k a l'étiquette k + 1
    std::vector<uint32_t> labels(n, 0);
    std::vector<Component> comps;
    std::vector<size_t> stack;
    for (size_t start = 0; start < n; ++start) {
        if (!mask[start] || labels[start] != 0) continue;
        if (comps.size() >= kMaxComponents) break;
        const auto label = static_cast<uint32_t>(comps.size() + 1);
        const int sx = static_cast<int>(start % w), sy = static_cast<int>(start / w);
        Component c{sx, sy, sx + 1, sy + 1, 0};
        labels[start] = label;
        stack.push_back(start);
        while (!stack.empty()) {
            const size_t i = stack.back();
            stack.pop_back();
            const int x = static_cast<int>(i % w), y = static_cast<int>(i / w);
            ++c.pixels;
            c.x0 = std::min(c.x0, x), c.x1 = std::max(c.x1, x + 1), c.y0 = std::min(c.y0, y), c.y1 = std::max(c.y1, y + 1);
            for (int ny = std::max(0, y - 1); ny < std::min(h, y + 2); ++ny)
                for (int nx = std::max(0, x - 1); nx < std::min(w, x + 2); ++nx) {
                    const size_t j = static_cast<size_t>(ny) * w + nx;
                    if (mask[j] && labels[j] == 0) {
                        labels[j] = label;
                        stack.push_back(j);
                    }
                }
        }
        comps.push_back(c);
    }
    // Les lignes : suites de rangées d'encre (les points de moins de 3 pixels laissés de côté)
    std::vector<uint8_t> rowInk(static_cast<size_t>(h), 0);
    for (const Component& c : comps)
        if (c.pixels >= 3) std::fill(rowInk.begin() + c.y0, rowInk.begin() + c.y1, 1);
    std::vector<std::pair<int, int>> lines;
    for (int y = 0; y < h;) {
        if (!rowInk[static_cast<size_t>(y)]) {
            ++y;
            continue;
        }
        const int top = y;
        while (y < h && rowInk[static_cast<size_t>(y)]) ++y;
        lines.emplace_back(top, y);
    }
    const auto partsOf = [&](std::pair<int, int> band) {
        std::vector<const Component*> out;
        for (const Component& c : comps)
            if (c.pixels >= 3 && c.y0 >= band.first && c.y1 <= band.second) out.push_back(&c);
        return out;
    };
    // Une bande de parties détachées seulement (les points d'une ligne de i et de j, les accents) rejoint la bande
    // juste dessous quand chaque partie est au-dessus d'un glyphe de celle-ci
    std::vector<std::pair<int, int>> bands;
    for (const auto& line : lines) {
        if (!bands.empty()) {
            auto& above = bands.back();
            const int aboveH = above.second - above.first;
            if (line.first - above.second <= aboveH && aboveH * 2 <= line.second - line.first) {
                const auto upper = partsOf(above), lower = partsOf(line);
                const bool marks = std::all_of(upper.begin(), upper.end(), [&](const Component* a) {
                    return isMark(*a) && std::any_of(lower.begin(), lower.end(), [&](const Component* b) { return stacked(*a, *b); });
                });
                if (marks) {
                    above.second = line.second;
                    continue;
                }
            }
        }
        bands.push_back(line);
    }
    int tallest = 0;
    for (const auto& [a, b] : bands) tallest = std::max(tallest, b - a);
    std::vector<Glyph> out;
    for (const auto& [top, bottom] : bands) {
        const int lineH = bottom - top;
        if (static_cast<float>(lineH) < static_cast<float>(tallest) * minLine) continue;
        // Les composantes de la ligne dans l'ordre de lecture ; celles qui se chevauchent forment un glyphe
        std::vector<size_t> members;
        for (size_t k = 0; k < comps.size(); ++k)
            if (comps[k].pixels >= 3 && comps[k].y0 >= top && comps[k].y1 <= bottom) members.push_back(k);
        std::stable_sort(members.begin(), members.end(), [&](size_t a, size_t b) { return comps[a].x0 < comps[b].x0; });
        std::vector<std::pair<Component, std::vector<uint32_t>>> units;
        for (size_t k : members) {
            const Component& c = comps[k];
            std::pair<Component, std::vector<uint32_t>>* joined = nullptr;
            for (size_t r = 0; r < std::min<size_t>(3, units.size()); ++r) {
                auto& u = units[units.size() - 1 - r];
                if (stacked(u.first, c)) {
                    joined = &u;
                    break;
                }
            }
            if (joined) {
                Component& u = joined->first;
                u.x0 = std::min(u.x0, c.x0), u.x1 = std::max(u.x1, c.x1), u.y0 = std::min(u.y0, c.y0), u.y1 = std::max(u.y1, c.y1);
                u.pixels += c.pixels;
                joined->second.push_back(static_cast<uint32_t>(k + 1));
            } else {
                units.push_back({c, {static_cast<uint32_t>(k + 1)}});
            }
        }
        for (const auto& [u, ls] : units) {
            const int uw = u.x1 - u.x0, uh = u.y1 - u.y0;
            if (uh < kMinGlyphPx || static_cast<float>(uh) < static_cast<float>(lineH) * minPart || uw > uh * 3) continue;
            out.push_back(normalise(cov, labels, u, ls));
        }
    }
    return out;
}

std::vector<Glyph> sampleGlyphs(const Coverage& cov)
{
    std::vector<Glyph> glyphs = glyphsOf(cov, 0.7f, 0.25f);
    if (glyphs.size() > kMaxGlyphs) {
        const float step = static_cast<float>(glyphs.size()) / kMaxGlyphs;
        std::vector<Glyph> kept;
        for (size_t i = 0; i < kMaxGlyphs; ++i) kept.push_back(std::move(glyphs[static_cast<size_t>(static_cast<float>(i) * step)]));
        glyphs = std::move(kept);
    }
    return glyphs;
}

float distance(const Glyph& a, const Glyph& b)
{
    float cells = 0;
    for (size_t i = 0; i < a.cells.size(); ++i) cells += std::abs(a.cells[i] - b.cells[i]);
    return cells / (kGrid * kGrid) + 0.1f * std::abs(a.aspect - b.aspect);
}

float score(const std::vector<Glyph>& sample, const std::vector<Glyph>& shapes)
{
    if (shapes.empty() || sample.empty()) return std::numeric_limits<float>::infinity();
    std::vector<float> best;
    for (const Glyph& g : sample) {
        float b = std::numeric_limits<float>::infinity();
        for (const Glyph& t : shapes) b = std::min(b, distance(g, t));
        best.push_back(b);
    }
    std::sort(best.begin(), best.end());
    // Le cinquième le moins bon est laissé de côté : des glyphes qui se touchent, ou qu'aucune police n'a
    const size_t keep = std::max<size_t>((best.size() * 4 + 4) / 5, 1);
    float sum = 0;
    for (size_t i = 0; i < keep; ++i) sum += best[i];
    return sum / static_cast<float>(keep);
}

} // namespace img::matchfont

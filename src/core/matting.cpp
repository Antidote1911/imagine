#include "matting.h"

#include "nativepixels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace img {

namespace {

// Pixels droits (non prémultipliés, 0 à 1) d'un rectangle du calque, et retour
std::vector<std::array<float, 4>> readStraight(const Plane& layer, const Rect& r)
{
    if (const DocumentColor* c = layer.pixels.color().get()) { // valeurs exactes, en RVB du document
        std::vector<std::array<float, 4>> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        readRgba(layer.pixels, c, r.translated(-layer.x, -layer.y), px.front().data());
        return px;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    layer.pixels.readRect({r.x - layer.x, r.y - layer.y, r.w, r.h}, raw.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    std::vector<std::array<float, 4>> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
    for (size_t i = 0; i < px.size(); ++i) {
        const uint8_t* p = raw.data() + i * 4;
        const float a = p[3] / 255.0f;
        px[i] = {a > 0 ? p[0] / 255.0f / a : 0, a > 0 ? p[1] / 255.0f / a : 0, a > 0 ? p[2] / 255.0f / a : 0, a};
    }
    return px;
}

// Écrit les pixels droits dans le calque, dosés par la sélection (vide : partout)
void writeStraight(Plane& layer, const Rect& r, const std::vector<std::array<float, 4>>& px, const Mask& selection)
{
    if (const std::shared_ptr<const DocumentColor> c = layer.pixels.color()) {
        const std::vector<std::array<float, 4>> before = readStraight(layer, r);
        std::vector<std::array<float, 4>> out = px;
        for (size_t i = 0; i < out.size(); ++i) {
            const int x = r.x + static_cast<int>(i) % r.w, y = r.y + static_cast<int>(i) / r.w;
            const float k = selection.empty() ? 1.f : static_cast<float>(selection.at(x, y)) / 255.f;
            for (size_t n = 0; n < 3; ++n) out[i][n] = k >= 1.f ? px[i][n] : before[i][n] + (px[i][n] - before[i][n]) * k;
        }
        writeRgba(layer.pixels, c.get(), r.translated(-layer.x, -layer.y), out.front().data(), before.front().data());
        return;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    layer.pixels.readRect({r.x - layer.x, r.y - layer.y, r.w, r.h}, raw.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
    const bool masked = !selection.empty();
    for (int y = 0; y < r.h; ++y)
        for (int x = 0; x < r.w; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x);
            const int k = masked ? selection.at(r.x + x, r.y + y) : 255;
            if (!k) continue;
            uint8_t* p = raw.data() + i * 4;
            const auto& q = px[i];
            for (int c = 0; c < 3; ++c) {
                const float v = std::clamp(q[static_cast<size_t>(c)], 0.0f, 1.0f) * q[3] * 255.0f;
                p[c] = static_cast<uint8_t>(std::lround((v * k + p[c] * (255 - k)) / 255.0f));
            }
            for (int c = 0; c < 3; ++c) p[c] = std::min(p[c], p[3]);
        }
    layer.pixels.writeRect({r.x - layer.x, r.y - layer.y, r.w, r.h}, raw.data(), static_cast<std::ptrdiff_t>(r.w) * 4);
}

Rect area(const Plane& layer, const Mask& selection)
{
    Rect r = layer.bounds();
    if (!selection.empty()) r = r.intersected(selection.bounds());
    return r;
}

} // namespace

Rect removeMatte(Plane& layer, Matte matte, const Mask& selection)
{
    const Rect r = area(layer, selection);
    if (r.empty()) return {};
    auto px = readStraight(layer, r);
    for (auto& q : px) {
        const float a = q[3];
        if (a <= 0 || a >= 1) continue;
        for (int c = 0; c < 3; ++c) {
            // La couleur droite porte déjà le fond (noir ou blanc) mêlé à la couleur vraie : on l'en retire
            const float v = q[static_cast<size_t>(c)];
            q[static_cast<size_t>(c)] = std::clamp(matte == Matte::White ? (v - (1 - a)) / a : v / a, 0.0f, 1.0f);
        }
    }
    writeStraight(layer, r, px, selection);
    return r;
}

Rect defringe(Plane& layer, int width, const Mask& selection)
{
    const Rect a = area(layer, selection);
    const Rect r = Rect{a.x - 1, a.y - 1, a.w + 2, a.h + 2}.intersected(layer.bounds());
    if (r.empty()) return {};
    auto px = readStraight(layer, r);
    const int w = r.w, h = r.h;
    const size_t n = px.size();
    // Distance (euclidienne exacte, par balayage brut des pixels transparents proches) à la transparence
    std::vector<uint8_t> outside(n);
    bool any = false;
    for (size_t i = 0; i < n; ++i) any |= (outside[i] = px[i][3] <= 0.01f);
    if (!any) return {};
    width = std::clamp(width, 1, 200);
    std::vector<uint8_t> known(n);
    const int reach = width + 1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
            if (outside[i]) continue;
            bool near = false;
            for (int dy = -reach; dy <= reach && !near; ++dy)
                for (int dx = -reach; dx <= reach && !near; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h || dx * dx + dy * dy > width * width) continue;
                    near = outside[static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx)];
                }
            known[i] = !near;
        }
    std::vector<size_t> todo;
    for (size_t i = 0; i < n; ++i)
        if (!outside[i] && !known[i]) todo.push_back(i);
    while (!todo.empty()) {
        std::vector<size_t> next;
        std::vector<std::pair<size_t, std::array<float, 3>>> updates;
        for (size_t i : todo) {
            const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
            std::array<float, 3> acc{};
            float count = 0;
            for (const auto [dx, dy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}}) {
                const int nx = x + dx, ny = y + dy;
                if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                const size_t j = static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx);
                if (!known[j]) continue;
                for (size_t c = 0; c < 3; ++c) acc[c] += px[j][c];
                ++count;
            }
            if (count > 0) updates.push_back({i, {acc[0] / count, acc[1] / count, acc[2] / count}});
            else next.push_back(i);
        }
        if (updates.empty()) break; // frange isolée, sans couleur intérieure proche
        for (const auto& [i, c] : updates) {
            px[i][0] = c[0];
            px[i][1] = c[1];
            px[i][2] = c[2];
            known[i] = 1;
        }
        todo = std::move(next);
    }
    writeStraight(layer, r, px, selection);
    return r;
}

} // namespace img

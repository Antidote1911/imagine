#include "mockup.h"

#include "filter.h"
#include "geometry.h"
#include "parallel.h"
#include "smartobject.h"
#include "translate.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

constexpr int kSegmentSide = 64;

float luminance(const float* p) { return std::clamp(0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2], 0.f, 1.f); }

// Flou gaussien de PhotoCraft (photocraft_algo::matting::gaussian_blur) : noyau de rayon ⌈3σ⌉, bords prolongés
std::vector<float> blur(const std::vector<float>& src, int w, int h, float sigma)
{
    if (sigma < 0.1f || w <= 0 || h <= 0) return src;
    const int r = static_cast<int>(std::ceil(sigma * 3.f));
    std::vector<float> k(static_cast<size_t>(2 * r + 1));
    float s = 0;
    for (int i = -r; i <= r; ++i) s += k[static_cast<size_t>(i + r)] = std::exp(-static_cast<float>(i * i) / (2.f * sigma * sigma));
    for (float& v : k) v /= s;
    std::vector<float> tmp(src.size()), out(src.size());
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        const float* row = &src[y * static_cast<size_t>(w)];
        float* dst = &tmp[y * static_cast<size_t>(w)];
        for (int x = 0; x < w; ++x) {
            float acc = 0;
            for (int t = -r; t <= r; ++t) acc += row[std::clamp(x + t, 0, w - 1)] * k[static_cast<size_t>(t + r)];
            dst[x] = acc;
        }
    });
    parallelFor(static_cast<size_t>(h), [&](size_t y) {
        float* dst = &out[y * static_cast<size_t>(w)];
        for (int t = -r; t <= r; ++t) {
            const float weight = k[static_cast<size_t>(t + r)];
            const float* row = &tmp[static_cast<size_t>(std::clamp(static_cast<int>(y) + t, 0, h - 1)) * static_cast<size_t>(w)];
            for (int x = 0; x < w; ++x) dst[x] += row[x] * weight;
        }
    });
    return out;
}

uint8_t toMapByte(float v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); }

// Plis à deux échelles ; les plages sans orientation constante sont atténuées, et la composante large de l'éclairage
// retirée pour qu'un dégradé de lumière ne torde pas l'illustration sur toute la photographie (fold_surface)
void foldSurface(int w, int h, const std::vector<float>& luma, std::vector<uint8_t>& mapX, std::vector<uint8_t>& mapY)
{
    const auto b = [&](const std::vector<float>& v, float sigma) { return blur(v, w, h, sigma); };
    const std::vector<float> medium = b(luma, 6.f), broad = b(medium, 15.f), ambient = b(broad, 25.f);
    const size_t n = luma.size();
    std::vector<float> folds(n);
    for (size_t i = 0; i < n; ++i)
        folds[i] = 0.55f * (luma[i] - medium[i]) + 0.8f * (medium[i] - broad[i]) + 0.45f * (broad[i] - ambient[i]);
    std::vector<float> xx(n), xy(n), yy(n);
    for (size_t i = 0; i < n; ++i) {
        const int x = static_cast<int>(i % static_cast<size_t>(w)), y = static_cast<int>(i / static_cast<size_t>(w));
        const float dx = folds[static_cast<size_t>(y * w + std::min(x + 1, w - 1))] - folds[static_cast<size_t>(y * w + std::max(x - 1, 0))];
        const float dy = folds[static_cast<size_t>(std::min(y + 1, h - 1) * w + x)] - folds[static_cast<size_t>(std::max(y - 1, 0) * w + x)];
        xx[i] = dx * dx;
        xy[i] = dx * dy;
        yy[i] = dy * dy;
    }
    xx = b(xx, 4.f);
    xy = b(xy, 4.f);
    yy = b(yy, 4.f);
    const std::vector<float> height = b(folds, 1.5f);
    const int radius = std::clamp(std::min(w, h) / 15, 3, 12);
    const auto encode = [](float offset) { return toMapByte((128.f + 240.f * std::clamp(offset, -0.49f, 0.49f)) / 255.f); };
    mapX.assign(n, 128);
    mapY.assign(n, 128);
    parallelFor(static_cast<size_t>(h), [&](size_t row) {
        for (int col = 0; col < w; ++col) {
            const size_t i = row * static_cast<size_t>(w) + static_cast<size_t>(col);
            const float x = static_cast<float>(col), y = static_cast<float>(row);
            const float coherence = std::hypot(xx[i] - yy[i], 2.f * xy[i]) / (xx[i] + yy[i] + 0.00003f);
            // Le grand axe est la normale du pli : la direction suit les plis en diagonale et en courbe
            const float angle = 0.5f * std::atan2(2.f * xy[i], xx[i] - yy[i]);
            const float ny = std::sin(angle), nx = std::cos(angle);
            const auto sample = [&](int t) {
                const float u = std::clamp(x + nx * static_cast<float>(t), 0.f, static_cast<float>(w - 1));
                const float v = std::clamp(y + ny * static_cast<float>(t), 0.f, static_cast<float>(h - 1));
                const int left = static_cast<int>(u), top = static_cast<int>(v);
                const int right = std::min(left + 1, w - 1), bottom = std::min(top + 1, h - 1);
                const float fu = u - std::floor(u), fv = v - std::floor(v);
                const auto line = [&](int j) {
                    return height[static_cast<size_t>(j * w + left)] * (1.f - fu) + height[static_cast<size_t>(j * w + right)] * fu;
                };
                return line(top) * (1.f - fv) + line(bottom) * fv;
            };
            const auto arc = [&](int direction) {
                float previous = height[i], sum = 0;
                for (int t = 1; t <= radius; ++t) {
                    const float current = sample(t * direction);
                    const float slope = (current - previous) * 20.f;
                    previous = current;
                    sum += std::sqrt(1.f + slope * slope) - 1.f;
                }
                return sum / static_cast<float>(radius);
            };
            // Le long de la surface, puis son inclinaison projetée dans l'image
            const float tilt = (sample(radius / 2) - sample(-(radius / 2))) * 3.2f;
            const float compression = (arc(-1) - arc(1)) * 1.4f;
            const float offset = 0.49f * std::tanh(coherence * (tilt + compression) / 0.49f);
            mapX[i] = encode(nx * offset);
            mapY[i] = encode(ny * offset);
        }
    });
}

// Projection orthographique de la surface : la longueur d'arc de la carte de hauteur le long des deux axes comprime
// l'illustration sur les pentes raides (project_surface)
void projectSurface(int w, int h, const std::vector<float>& height, std::vector<uint8_t>& mapX, std::vector<uint8_t>& mapY)
{
    const size_t n = height.size();
    const int radius = std::clamp(std::min(w, h) / 13, 3, 14);
    const float relief = static_cast<float>(std::min(w, h)) * 0.32f;
    const auto arc = [&](float a, float b) { return std::sqrt(1.f + ((b - a) * relief) * ((b - a) * relief)) - 1.f; };
    std::vector<float> alongX(n, 0.f), alongY(n, 0.f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y * w + x);
            if (x > 0) alongX[i] = alongX[i - 1] + arc(height[i - 1], height[i]);
            if (y > 0) alongY[i] = alongY[i - static_cast<size_t>(w)] + arc(height[i - static_cast<size_t>(w)], height[i]);
        }
    const auto at = [&](int x, int y) { return height[static_cast<size_t>(y * w + x)]; };
    const auto encode = [](float slope) { return toMapByte(std::clamp(128.f + 240.f * slope, 0.f, 255.f) / 255.f); };
    mapX.assign(n, 128);
    mapY.assign(n, 128);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y * w + x);
            const float dx = at(std::min(x + radius, w - 1), y) - at(std::max(x - radius, 0), y);
            const float dy = at(x, std::min(y + radius, h - 1)) - at(x, std::max(y - radius, 0));
            const float xCenter = alongX[static_cast<size_t>(y * w + w / 2)];
            const float yCenter = alongY[static_cast<size_t>((h / 2) * w + x)];
            const float xWrap = (alongX[i] - xCenter) / static_cast<float>(w);
            const float yWrap = (alongY[i] - yCenter) / static_cast<float>(h);
            mapX[i] = encode(dx * 0.45f + xWrap * 9.f);
            mapY[i] = encode(dy * 0.45f + yWrap * 9.f);
        }
}

float colorDistance(const float* a, const float* b)
{
    float d = 0;
    for (int c = 0; c < 3; ++c) d = std::max(d, std::abs(a[c] - b[c]));
    return d;
}

// Couverture de la surface trouvée au pixel (x, y) du document, la grille étirée sur canvas
float segmentCoverage(const std::vector<float>& mask, Rect canvas, int x, int y)
{
    const int n = kSegmentSide;
    const auto index = [n](int v, int start, float span) {
        return std::clamp(static_cast<float>(v - start) * static_cast<float>(n) / span - 0.5f, 0.f, static_cast<float>(n - 1));
    };
    const float u = index(x, canvas.x, static_cast<float>(canvas.w)), v = index(y, canvas.y, static_cast<float>(canvas.h));
    const int a = static_cast<int>(u), b = static_cast<int>(v);
    const int c = std::min(a + 1, n - 1), d = std::min(b + 1, n - 1);
    const float fu = u - std::floor(u), fv = v - std::floor(v);
    const auto lerp = [](float p, float q, float t) { return p + (q - p) * t; };
    const auto m = [&](int j, int i) { return mask[static_cast<size_t>(j * n + i)]; };
    return lerp(lerp(m(b, a), m(b, c), fu), lerp(m(d, a), m(d, c), fu), fv);
}

int indexOfUid(const Document& doc, uint64_t uid)
{
    if (!uid) return -1;
    for (int i = 0; i < doc.layerCount(); ++i)
        if (doc.layer(i).uid == uid) return i;
    return -1;
}

// Le calque i seul, rendu sur la zone de travail (render_layer_in) : RVBA non prémultiplié ; visible : montré même masqué
std::vector<float> renderAlone(const Document& doc, int i, bool visible)
{
    Document one = doc;
    Layer l = doc.layer(i);
    l.depth = 0;
    l.clipped = false;
    l.selected = false;
    if (visible) l.visible = true;
    std::vector<Layer> layers;
    layers.push_back(std::move(l));
    one.restore(std::move(layers), 0);
    const Rect r = doc.bounds();
    std::vector<float> out(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    one.compositeNative(r, out.data());
    return out;
}

bool anyCoverage(const std::vector<float>& rgba)
{
    for (size_t i = 3; i < rgba.size(); i += 4)
        if (rgba[i] > 0) return true;
    return false;
}

bool usesGlobalLight(const Layer& l, bool angleChanged)
{
    if (!l.style || !l.style->enabled) return false;
    return std::ranges::any_of(l.style->items, [&](const Effect& e) {
        if (!e.enabled || !e.globalLight) return false;
        if (e.kind == FxKind::BevelEmboss) return true;
        return angleChanged && (e.kind == FxKind::DropShadow || e.kind == FxKind::InnerShadow);
    });
}

// Ce que le compositeur lit du calque est-il resté le même ? (damage::layer_pixels_equal)
bool sameLook(const Layer& a, const Layer& b)
{
    const auto sameMask = [](const std::optional<LayerMask>& p, const std::optional<LayerMask>& q) {
        if (!p || !q) return !p && !q;
        if (p->count() != q->count()) return false;
        for (int k = 0; k < p->count(); ++k) {
            const LayerMask &m = p->at(k), &n = q->at(k);
            if (m.pixels.revision() != n.pixels.revision() || m.x != n.x || m.y != n.y || m.enabled != n.enabled || m.density != n.density ||
                m.feather != n.feather || m.inverted != n.inverted || m.op != n.op)
                return false;
        }
        return true;
    };
    return a.uid == b.uid && a.pixels.revision() == b.pixels.revision() && a.x == b.x && a.y == b.y && a.visible == b.visible && a.opacity == b.opacity &&
           a.fillOpacity == b.fillOpacity && a.blend == b.blend && a.clipped == b.clipped && sameMask(a.mask, b.mask) && a.vmask == b.vmask &&
           a.style == b.style && a.smart == b.smart && a.text == b.text && a.fill == b.fill && a.advanced == b.advanced;
}

struct Rendered {
    std::vector<float> base, depth; // vides : pas de calque
};

std::shared_ptr<const MockupInputs> inputsOf(const Document& doc, int base, int depth, const Rendered& r)
{
    auto in = std::make_shared<MockupInputs>();
    in->canvas = doc.bounds();
    in->light = doc.light;
    const size_t n = static_cast<size_t>(in->canvas.w) * static_cast<size_t>(in->canvas.h);
    if (base >= 0 && r.base.size() == n * 4) {
        in->base = doc.layer(base);
        in->luma.resize(n);
        in->color.resize(n);
        parallelFor(static_cast<size_t>(in->canvas.h), [&](size_t y) {
            for (size_t i = y * static_cast<size_t>(in->canvas.w), end = i + static_cast<size_t>(in->canvas.w); i < end; ++i) {
                const float* p = &r.base[i * 4];
                in->luma[i] = p[3] < 0.01f ? 0.5f : luminance(p);
                in->color[i] = {toMapByte(p[0]), toMapByte(p[1]), toMapByte(p[2]), toMapByte(p[3])};
            }
        });
    }
    if (depth >= 0) {
        in->depthLayer = doc.layer(depth);
        if (r.depth.size() == n * 4) {
            in->depth.resize(n);
            for (size_t i = 0; i < n; ++i) in->depth[i] = luminance(&r.depth[i * 4]);
        }
    }
    return in;
}

// Transfère l'éclairage et la trame du fond à la place actuelle de l'illustration (shade). px : RVBA non prémultiplié,
// w × h depuis (x0, y0) du document
void shade(std::vector<float>& px, int w, int h, int x0, int y0, const Mockup& m)
{
    const MockupInputs* in = m.inputs.get();
    if (!in || !in->base || in->luma.empty()) return;
    const auto amount = [](float v, float max) { return std::clamp(v, 0.f, max) / 100.f; };
    const MockupSettings& s = m.settings;
    const float light = amount(s.lighting, 100), texture = amount(s.texture, 100), accent = amount(s.accent, 100);
    const float normals = amount(s.normals, 100), segmentation = amount(s.segmentation, 100), colorMask = amount(s.colorMask, 100);
    const float tolerance = std::max(amount(s.tolerance, 100), 0.01f);
    const float key[3] = {s.maskColor[0] / 255.f, s.maskColor[1] / 255.f, s.maskColor[2] / 255.f};
    if (light == 0 && texture == 0 && accent == 0 && normals == 0 && segmentation == 0 && colorMask == 0) return;
    std::vector<float> segment;
    if (segmentation > 0 && m.segment.size() == static_cast<size_t>(kSegmentSide * kSegmentSide)) {
        std::vector<float> coverage(m.segment.size());
        for (size_t i = 0; i < coverage.size(); ++i) coverage[i] = m.segment[i] / 255.f;
        segment = blur(coverage, kSegmentSide, kSegmentSide, 0.8f);
    }
    // L'illustration dans la zone de travail
    const Rect canvas = in->canvas;
    Rect area;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (px[(static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4 + 3] > 0) area = area.united({x0 + x, y0 + y, 1, 1});
    area = area.intersected(canvas);
    if (area.empty()) return;
    // Le fond autour, avec la portée des flous : les mêmes valeurs que bande par bande dans PhotoCraft
    const int halo = normals > 0 ? 33 : 12;
    const Rect sample = Rect{area.x - halo, area.y - halo, area.w + 2 * halo, area.h + 2 * halo}.intersected(canvas);
    const int sw = sample.w, sh = sample.h;
    const size_t sn = static_cast<size_t>(sw) * static_cast<size_t>(sh);
    const auto canvasIndex = [&](int x, int y) { return static_cast<size_t>(y - canvas.y) * static_cast<size_t>(canvas.w) + static_cast<size_t>(x - canvas.x); };
    std::vector<float> luma(sn);
    for (int y = 0; y < sh; ++y)
        for (int x = 0; x < sw; ++x) luma[static_cast<size_t>(y * sw + x)] = in->luma[canvasIndex(sample.x + x, sample.y + y)];
    const bool soften = light != 0 || texture != 0 || accent != 0 || normals != 0;
    const std::vector<float> soft = soften ? blur(luma, sw, sh, 4.f) : luma;
    std::vector<float> relief;
    if (normals > 0) {
        if (in->depthLayer && !in->depth.empty()) {
            std::vector<float> heights(sn);
            for (int y = 0; y < sh; ++y)
                for (int x = 0; x < sw; ++x) heights[static_cast<size_t>(y * sw + x)] = in->depth[canvasIndex(sample.x + x, sample.y + y)];
            relief = blur(heights, sw, sh, 8.f);
        } else {
            relief = blur(luma, sw, sh, 8.f);
        }
    }
    const Rect frame = m.frame.empty() ? canvas : m.frame;
    parallelFor(static_cast<size_t>(area.h), [&](size_t row) {
        const int py = area.y + static_cast<int>(row);
        for (int pxX = area.x; pxX < area.right(); ++pxX) {
            float* p = &px[(static_cast<size_t>(py - y0) * static_cast<size_t>(w) + static_cast<size_t>(pxX - x0)) * 4];
            if (p[3] == 0) continue;
            const int x = pxX - sample.x, y = py - sample.y;
            const size_t j = static_cast<size_t>(y * sw + x);
            const Rgba8 bg = in->color[canvasIndex(pxX, py)];
            const float coverage = bg.a / 255.f;
            const float broad = std::clamp(soft[j] / 0.5f, 0.08f, 1.35f);
            const float fine = std::clamp((luma[j] + 0.08f) / (soft[j] + 0.08f), 0.2f, 1.8f);
            float gain = (1 + light * coverage * (broad - 1)) * (1 + texture * coverage * (fine - 1));
            gain *= 1 + accent * coverage * std::clamp((soft[j] - 0.5f) * 1.5f, -0.7f, 0.7f);
            // Une impression sombre renvoie encore un peu de la lumière des plis et des fibres
            float reflection = light * soft[j] * 0.035f + texture * std::max(luma[j] - soft[j], 0.f) * 0.18f + accent * std::max(soft[j] - 0.12f, 0.f) * 0.10f;
            if (!relief.empty()) {
                const auto r = [&](int xx, int yy) { return relief[static_cast<size_t>(yy * sw + xx)]; };
                const float dx = 5.f * (r(std::min(x + 8, sw - 1), y) - r(std::max(x - 8, 0), y));
                const float dy = 5.f * (r(x, std::min(y + 8, sh - 1)) - r(x, std::max(y - 8, 0)));
                const float facing = (1.f + 0.65f * dx + 0.40f * dy) / std::sqrt(1.f + dx * dx + dy * dy);
                gain *= 1 + normals * coverage * (std::clamp(facing, 0.15f, 1.75f) - 1);
                reflection += normals * std::clamp(facing - 1.f, 0.f, 0.75f) * soft[j] * 0.18f;
            }
            for (int c = 0; c < 3; ++c) p[c] = p[c] * gain + (1 - std::clamp(p[c], 0.f, 1.f)) * coverage * reflection;
            if (!segment.empty()) p[3] *= 1 - segmentation * (1 - segmentCoverage(segment, frame, pxX, py));
            if (colorMask > 0) {
                const float b[3] = {bg.r / 255.f, bg.g / 255.f, bg.b / 255.f};
                const float edge = std::clamp((colorDistance(b, key) - tolerance) / 0.12f, 0.f, 1.f);
                p[3] *= 1 - colorMask * (1 - coverage * (1 - edge * edge * (3 - 2 * edge)));
            }
        }
    });
}

// Refait la carte et la surface d'après le fond (calibrate_image) ; faux si le fond ou la carte de profondeur ne donne
// rien (la carte d'avant reste)
bool calibrate(const Document& doc, Mockup& m, const Rendered& r, Rect artBounds)
{
    if (r.base.empty() || !anyCoverage(r.base)) return false;
    const Rect canvas = doc.bounds();
    if (m.depthLayer) {
        if (r.depth.empty() || !anyCoverage(r.depth)) return false;
        mockupFoldMap(r.depth, canvas.w, canvas.h, true, m.mapW, m.mapH, m.mapX, m.mapY);
    } else {
        mockupFoldMap(r.base, canvas.w, canvas.h, false, m.mapW, m.mapH, m.mapX, m.mapY);
    }
    m.frame = canvas;
    m.pending = false;
    const Rect bounds = artBounds.intersected(canvas);
    const Rect seed = bounds.empty() ? canvas : bounds;
    std::array<uint8_t, 3> color{};
    m.segment = mockupSegment(r.base, canvas.w, canvas.h, seed.x + seed.w / 2, seed.y + seed.h / 2, color);
    return true;
}

bool hasLiveMockup(const SmartObject& sm)
{
    return sm.filtersEnabled && std::ranges::any_of(sm.filters, [](const SmartFilter& f) { return f.visible && f.mockup; });
}

} // namespace

void mockupFoldMap(const std::vector<float>& rgba, int width, int height, bool explicitDepth, int& mapW, int& mapH, std::vector<uint8_t>& mapX,
                   std::vector<uint8_t>& mapY)
{
    const int step = (std::max(width, height) + 191) / 192;
    const int w = (width + step - 1) / step, h = (height + step - 1) / step;
    std::vector<float> luma(static_cast<size_t>(w) * static_cast<size_t>(h), 0.f), weights(luma.size(), 0.f);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const float* p = &rgba[(static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4];
            const size_t cell = static_cast<size_t>((y / step) * w + x / step);
            luma[cell] += luminance(p) * p[3];
            weights[cell] += p[3];
        }
    const std::vector<float> weight = blur(weights, w, h, 3.f);
    std::vector<float> field = blur(luma, w, h, 3.f);
    for (size_t i = 0; i < field.size(); ++i) {
        const float v = weight[i] > 0.001f ? std::clamp(field[i] / weight[i], 0.f, 1.f) : 0.5f;
        field[i] = explicitDepth ? v : std::sqrt(v);
    }
    mapW = w;
    mapH = h;
    if (explicitDepth) projectSurface(w, h, field, mapX, mapY);
    else foldSurface(w, h, field, mapX, mapY);
}

std::vector<uint8_t> mockupSegment(const std::vector<float>& rgba, int width, int height, int seedX, int seedY, std::array<uint8_t, 3>& color)
{
    const int n = kSegmentSide;
    std::vector<std::array<float, 4>> sums(static_cast<size_t>(n * n), std::array<float, 4>{0, 0, 0, 0});
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const float* p = &rgba[(static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4];
            std::array<float, 4>& s = sums[static_cast<size_t>((y * n / height) * n + x * n / width)];
            for (int c = 0; c < 3; ++c) s[c] += p[c] * p[3];
            s[3] += p[3];
        }
    for (int i = 0; i < n * n; ++i) {
        std::array<float, 4>& p = sums[static_cast<size_t>(i)];
        // Une image plus petite que la grille : les cases vides prennent le pixel le plus proche
        if (width < n || height < n) {
            const int x = std::min((2 * (i % n) + 1) * width / (2 * n), width - 1);
            const int y = std::min((2 * (i / n) + 1) * height / (2 * n), height - 1);
            const float* q = &rgba[(static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4];
            p = {q[0], q[1], q[2], q[3]};
            continue;
        }
        if (p[3] > 0)
            for (int c = 0; c < 3; ++c) p[c] /= p[3];
    }
    const int sx = std::min(std::max(seedX, 0) * n / width, n - 1);
    const int sy = std::min(std::max(seedY, 0) * n / height, n - 1);
    const int start = sy * n + sx;
    const std::array<float, 4> seed = sums[static_cast<size_t>(start)];
    for (int c = 0; c < 3; ++c) color[static_cast<size_t>(c)] = toMapByte(seed[static_cast<size_t>(c)]);
    std::vector<uint8_t> mask(static_cast<size_t>(n * n), 0);
    if (seed[3] <= 0) {
        std::fill(mask.begin(), mask.end(), 255);
        return mask;
    }
    // La clarté retirée : les reflets et les ombres d'un même tissu ne trouent pas la surface
    const auto chroma = [](const std::array<float, 4>& p) {
        const float scale = luminance(p.data()) + 0.03f;
        return std::array<float, 3>{p[0] / scale, p[1] / scale, p[2] / scale};
    };
    const std::array<float, 3> seedChroma = chroma(seed);
    std::vector<int> pending{start};
    mask[static_cast<size_t>(start)] = 255;
    while (!pending.empty()) {
        const int i = pending.back();
        pending.pop_back();
        const int x = i % n, y = i / n;
        for (const int j : {x > 0 ? i - 1 : -1, x + 1 < n ? i + 1 : -1, y > 0 ? i - n : -1, y + 1 < n ? i + n : -1}) {
            if (j < 0 || mask[static_cast<size_t>(j)] || sums[static_cast<size_t>(j)][3] <= 0) continue;
            if (colorDistance(chroma(sums[static_cast<size_t>(j)]).data(), seedChroma.data()) < 0.38f) {
                mask[static_cast<size_t>(j)] = 255;
                pending.push_back(j);
            }
        }
    }
    return mask;
}

std::string mockupRefusal(const Document& doc, MockupLayers* out)
{
    const std::vector<int> blocks = doc.selectedBlocks();
    MockupLayers ls;
    if (blocks.size() == 2) {
        ls = {blocks[0], -1, blocks[1]};
    } else if (blocks.size() == 3) {
        const Layer& d = doc.layer(blocks[1]);
        if (d.visible || !d.hasPixels() || d.text || d.smart) return translate("core", "Sélectionnez une image de fond, une carte de profondeur masquée facultative et l'illustration.");
        ls = {blocks[0], blocks[1], blocks[2]};
    } else {
        return translate("core", "Sélectionnez une image de fond, une carte de profondeur masquée facultative et l'illustration.");
    }
    const Layer& base = doc.layer(ls.base);
    const Layer& art = doc.layer(ls.art);
    const bool raster = base.hasPixels() && !base.text;
    if (doc.color.format.mode != ColorMode::Rgb || !raster)
        return translate("core", "Choisissez comme fond un calque de pixels ou un objet dynamique, dans un document RVB.");
    // Voisins dans la même pile, du fond à l'illustration
    const int parent = doc.parentOf(ls.art);
    const std::vector<int> siblings = doc.childrenOf(parent);
    const auto rank = [&](int i) { return doc.parentOf(i) == parent ? static_cast<int>(std::ranges::find(siblings, i) - siblings.begin()) : -100; };
    const int b = rank(ls.base), a = rank(ls.art);
    const bool consecutive = ls.depth >= 0 ? (rank(ls.depth) == b + 1 && a == b + 2) : a == b + 1;
    if (!consecutive || !base.visible || !art.visible || art.clipped || (art.allLocks() & (LockAll | LockPixels)))
        return translate("core", "Sélectionnez un calque d'illustration visible et modifiable juste au-dessus de l'image de fond visible.");
    if (static_cast<int64_t>(doc.width()) * doc.height() > kMockupMaxPixels) return translate("core", "L'aperçu de la maquette accepte jusqu'à 8 mégapixels.");
    if (out) *out = ls;
    return {};
}

int convertToMockup(Document& doc, std::string* error)
{
    MockupLayers ls;
    const auto fail = [&](std::string why) {
        if (error) *error = std::move(why);
        return -1;
    };
    if (std::string why = mockupRefusal(doc, &ls); !why.empty()) return fail(std::move(why));
    Rendered r;
    r.base = renderAlone(doc, ls.base, false);
    if (!anyCoverage(r.base)) return fail(translate("core", "Le calque de fond n'a aucun pixel visible dans la zone de travail."));
    if (ls.depth >= 0) {
        r.depth = renderAlone(doc, ls.depth, true);
        if (!anyCoverage(r.depth)) return fail(translate("core", "La carte de profondeur n'a aucun pixel dans la zone de travail."));
    }
    const Rect canvas = doc.bounds();
    Mockup m;
    m.base = doc.layer(ls.base).uid;
    m.depthLayer = ls.depth >= 0 ? doc.layer(ls.depth).uid : 0;
    mockupFoldMap(ls.depth >= 0 ? r.depth : r.base, canvas.w, canvas.h, ls.depth >= 0, m.mapW, m.mapH, m.mapX, m.mapY);
    m.frame = canvas;
    // La Dispersion travaille dans les coordonnées du document : déplacer l'illustration laisse les plis en place
    m.scaleX = m.scaleY = std::clamp(static_cast<float>(std::min(canvas.w, canvas.h)) * 0.045f / 1.28f, 12.f, 120.f);
    // L'illustration devient un objet dynamique, à sa place (sur une copie : un échec laisse le document tel quel)
    const uint64_t artUid = doc.layer(ls.art).uid;
    Document work = doc;
    work.setActive(ls.art);
    if (!convertToSmartObject(work)) return fail(translate("core", "Le calque est vide."));
    const int at = work.active();
    Layer& l = work.layer(at);
    if (!l.smart || l.uid == artUid) return fail(translate("core", "Impossible de créer le calque de maquette."));
    const Rect seed = contentBounds(l).intersected(canvas).empty() ? canvas : contentBounds(l).intersected(canvas);
    m.segment = mockupSegment(r.base, canvas.w, canvas.h, seed.x + seed.w / 2, seed.y + seed.h / 2, m.settings.maskColor);
    m.inputs = inputsOf(work, indexOfUid(work, m.base), indexOfUid(work, m.depthLayer), r);
    SmartFilter f;
    f.command = "filter.distort.displace";
    f.name = translate("core", "Paramètres de la maquette");
    f.mockup = std::make_shared<const Mockup>(std::move(m));
    editSmartFilters(l, canvas, [&f](SmartObject& sm) { sm.filters.push_back(std::move(f)); });
    doc = std::move(work);
    return at;
}

void applyMockup(Plane& placed, const Rect& extent, const Mockup& m)
{
    const float depth = std::clamp(m.settings.depth, 0.f, 200.f) / 100.f;
    const float sx = std::clamp(m.scaleX * depth, -999.f, 999.f), sy = std::clamp(m.scaleY * depth, -999.f, 999.f);
    FloatImage map;
    const size_t n = static_cast<size_t>(m.mapW) * static_cast<size_t>(m.mapH);
    if (n && m.mapX.size() == n && m.mapY.size() == n) {
        map.resize(n * 4);
        for (size_t i = 0; i < n; ++i) {
            map[i * 4] = m.mapX[i] / 255.f;
            map[i * 4 + 1] = m.mapY[i] / 255.f;
            map[i * 4 + 2] = 0.5f;
            map[i * 4 + 3] = 1.f;
        }
    }
    const auto fn = [&](FloatImage& px, int w, int h, int x0, int y0) {
        if (!map.empty() && !m.frame.empty()) displace(px, w, h, m.frame.translated(-x0, -y0), sx, sy, true, false, map, m.mapW, m.mapH, true);
        shade(px, w, h, x0, y0, m);
    };
    FilterExact exact;
    exact.samples = FilterSamples::Rgb;
    exact.together = [&fn](FloatImage& px, FloatImage&, const DocumentColor&, int w, int h, int x0, int y0) { fn(px, w, h, x0, y0); };
    applyFilter(placed, extent, Mask{}, false, fn, false, FilterReach::Source, exact);
}

bool hasMockup(const Layer& l)
{
    return l.smart && std::ranges::any_of(l.smart->filters, [](const SmartFilter& f) { return f.mockup != nullptr; });
}

bool hasMockups(const Document& doc)
{
    return std::ranges::any_of(doc.layers(), [](const Layer& l) { return hasMockup(l); });
}

void retargetMockups(std::vector<Layer>& layers, uint64_t from, uint64_t to)
{
    for (Layer& l : layers) {
        if (!hasMockup(l)) continue;
        SmartObject sm = *l.smart;
        bool changed = false;
        for (SmartFilter& f : sm.filters) {
            if (!f.mockup || (f.mockup->base != from && f.mockup->depthLayer != from)) continue;
            Mockup m = *f.mockup;
            if (m.base == from) m.base = to;
            if (m.depthLayer == from) m.depthLayer = to;
            f.mockup = std::make_shared<const Mockup>(std::move(m));
            changed = true;
        }
        if (changed) l.smart = std::make_shared<const SmartObject>(std::move(sm));
    }
}

void scaleMockups(Document& doc, double sx, double sy)
{
    for (int i = 0; i < doc.layerCount(); ++i) {
        Layer& l = doc.layer(i);
        if (!hasMockup(l)) continue;
        SmartObject sm = *l.smart;
        for (SmartFilter& f : sm.filters) {
            if (!f.mockup) continue;
            Mockup m = *f.mockup;
            m.scaleX = static_cast<float>(m.scaleX * sx);
            m.scaleY = static_cast<float>(m.scaleY * sy);
            const auto edge = [](int v, double s) { return static_cast<int>(std::lround(v * s)); };
            m.frame = {edge(m.frame.x, sx), edge(m.frame.y, sy), edge(m.frame.right(), sx) - edge(m.frame.x, sx), edge(m.frame.bottom(), sy) - edge(m.frame.y, sy)};
            f.mockup = std::make_shared<const Mockup>(std::move(m));
        }
        l.smart = std::make_shared<const SmartObject>(std::move(sm));
    }
}

Rect refreshMockups(Document& doc)
{
    Rect dirty;
    const Rect canvas = doc.bounds();
    const bool small = static_cast<int64_t>(canvas.w) * canvas.h <= kMockupMaxPixels;
    // Du bas vers le haut : un fond qui est lui-même une maquette est refait avant celles qui le lisent
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (!hasMockup(doc.layer(i))) continue;
        SmartObject sm = *doc.layer(i).smart;
        bool changed = false, redraw = false;
        for (SmartFilter& f : sm.filters) {
            if (!f.mockup) continue;
            const Mockup& m = *f.mockup;
            const int base = indexOfUid(doc, m.base), depth = indexOfUid(doc, m.depthLayer);
            const MockupInputs* in = m.inputs.get();
            const auto moved = [](const std::optional<Layer>& seen, const Layer* now) {
                if (!seen || !now) return seen.has_value() != (now != nullptr);
                return !sameLook(*seen, *now);
            };
            const Layer* b = base >= 0 ? &doc.layer(base) : nullptr;
            const Layer* d = depth >= 0 ? &doc.layer(depth) : nullptr;
            const bool lightChanged = in && (in->light.angle != doc.light.angle || in->light.altitude != doc.light.altitude);
            const bool inputsChanged = in && (moved(in->base, b) || moved(in->depthLayer, d) ||
                                              (lightChanged && b && usesGlobalLight(*b, in->light.angle != doc.light.angle)));
            const bool canvasChanged = m.frame != canvas;
            // Ouverture d'un fichier : les rendus gardés manquent seulement, la carte enregistrée reste
            if (in && !inputsChanged && !canvasChanged && !m.pending && in->canvas == canvas) continue;
            if (!small) continue;
            Rendered r;
            if (b) r.base = renderAlone(doc, base, false);
            if (d) r.depth = renderAlone(doc, depth, true);
            Mockup next = m;
            next.inputs = inputsOf(doc, base, depth, r);
            if (in || canvasChanged || m.pending) {
                if ((!b || !b->visible || !calibrate(doc, next, r, contentBounds(doc.layer(i)))) && canvasChanged) next.frame = m.frame;
                redraw = redraw || (sm.filtersEnabled && f.visible);
            }
            f.mockup = std::make_shared<const Mockup>(std::move(next));
            changed = true;
        }
        Layer& l = doc.layer(i);
        // Déplacée : la Dispersion et l'ombrage sont ancrés sur la zone de travail
        redraw = redraw || (hasLiveMockup(sm) && (l.x != sm.originX || l.y != sm.originY));
        if (!changed && !redraw) continue;
        const Rect before = l.bounds();
        l.smart = std::make_shared<const SmartObject>(std::move(sm));
        if (redraw) {
            renderSmartObject(l);
            dirty = dirty.united(before).united(l.bounds());
        }
    }
    return dirty;
}

} // namespace img

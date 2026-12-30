#include "mask.h"
#include "selectioncoverage.h"

#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace img {

namespace {

const std::shared_ptr<MaskTile>& fullTile()
{
    static const std::shared_ptr<MaskTile> full = [] {
        auto t = std::make_shared<MaskTile>();
        std::ranges::fill(t->v, uint8_t(255));
        return t;
    }();
    return full;
}

// Ajoute à acc la couverture de l'intervalle [a, b[ (en pixels), pondérée.
void addCoverage(std::vector<float>& acc, float a, float b, float weight)
{
    const float n = static_cast<float>(acc.size());
    a = std::clamp(a, 0.0f, n);
    b = std::clamp(b, 0.0f, n);
    if (b <= a) return;
    const int ia = static_cast<int>(a), ib = static_cast<int>(b);
    if (ia == ib) {
        acc[static_cast<size_t>(ia)] += (b - a) * weight;
        return;
    }
    acc[static_cast<size_t>(ia)] += (static_cast<float>(ia + 1) - a) * weight;
    for (int i = ia + 1; i < ib; ++i) acc[static_cast<size_t>(i)] += weight;
    if (ib < static_cast<int>(acc.size())) acc[static_cast<size_t>(ib)] += (b - static_cast<float>(ib)) * weight;
}

} // namespace

Mask::Mask(int width, int height)
    : w_(std::max(width, 0)), h_(std::max(height, 0)), tx_((w_ + kTile - 1) / kTile), ty_((h_ + kTile - 1) / kTile),
      tiles_(static_cast<size_t>(tx_) * ty_)
{
}

MaskTile& Mask::writable(int tx, int ty)
{
    std::shared_ptr<MaskTile>& t = tiles_[index(tx, ty)];
    if (!t) {
        t = std::make_shared<MaskTile>();
        ++count_;
    } else if (t.use_count() > 1) {
        t = std::make_shared<MaskTile>(*t);
    } else takenBack(t); // un autre fil a pu la copier avant de la rendre
    return *t;
}

void Mask::setTile(int tx, int ty, std::shared_ptr<MaskTile> tile)
{
    if (tx < 0 || ty < 0 || tx >= tx_ || ty >= ty_) return;
    std::shared_ptr<MaskTile>& slot = tiles_[index(tx, ty)];
    count_ += (tile ? 1 : 0);
    count_ -= (slot ? 1 : 0);
    slot = std::move(tile);
}

uint8_t Mask::at(int x, int y) const
{
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
    const MaskTile* t = tile(x / kTile, y / kTile);
    return t ? t->v[static_cast<size_t>(y % kTile) * kTile + x % kTile] : 0;
}

void Mask::readRow(int y, int x, int n, uint8_t* out) const
{
    std::memset(out, 0, static_cast<size_t>(n));
    if (y < 0 || y >= h_) return;
    const int x0 = std::max(x, 0), x1 = std::min(x + n, w_);
    for (int tx = x0 / kTile; x0 < x1 && tx <= (x1 - 1) / kTile; ++tx) {
        const MaskTile* t = tile(tx, y / kTile);
        if (!t) continue;
        const int a = std::max(x0, tx * kTile), b = std::min(x1, (tx + 1) * kTile);
        std::memcpy(out + (a - x), t->v.data() + static_cast<size_t>(y % kTile) * kTile + (a - tx * kTile), static_cast<size_t>(b - a));
    }
}

// Retire les tuiles toutes à 0, partage les tuiles toutes à 255, remet à 0 ce qui dépasse du document.
void Mask::normalize()
{
    for (int ty = 0; ty < ty_; ++ty) {
        for (int tx = 0; tx < tx_; ++tx) {
            std::shared_ptr<MaskTile>& t = tiles_[index(tx, ty)];
            if (!t) continue;
            const int cw = std::min(kTile, w_ - tx * kTile), ch = std::min(kTile, h_ - ty * kTile);
            if ((cw < kTile || ch < kTile) && t != nullptr) {
                bool dirty = false;
                for (int y = 0; y < kTile && !dirty; ++y)
                    for (int x = (y < ch ? cw : 0); x < kTile; ++x)
                        if (t->v[static_cast<size_t>(y) * kTile + x]) {
                            dirty = true;
                            break;
                        }
                if (dirty) {
                    MaskTile& w = writable(tx, ty);
                    for (int y = 0; y < kTile; ++y)
                        for (int x = (y < ch ? cw : 0); x < kTile; ++x) w.v[static_cast<size_t>(y) * kTile + x] = 0;
                }
            }
            if (t == fullTile()) continue;
            const uint8_t first = t->v[0];
            if ((first != 0 && first != 255) || std::memcmp(t->v.data(), t->v.data() + 1, t->v.size() - 1) != 0) continue;
            if (first) {
                t = fullTile();
            } else {
                t.reset();
                --count_;
            }
        }
    }
}

bool Mask::sharpRect() const
{
    const Rect b = bounds();
    if (b.empty()) return false;
    for (int ty = b.y / kTile; ty <= (b.y + b.h - 1) / kTile; ++ty)
        for (int tx = b.x / kTile; tx <= (b.x + b.w - 1) / kTile; ++tx) {
            const MaskTile* t = tile(tx, ty);
            if (t == fullTile().get()) continue;
            if (!t) return false;
            const int x0 = std::max(b.x, tx * kTile) - tx * kTile, x1 = std::min(b.x + b.w, tx * kTile + kTile) - tx * kTile;
            const int y0 = std::max(b.y, ty * kTile) - ty * kTile, y1 = std::min(b.y + b.h, ty * kTile + kTile) - ty * kTile;
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                    if (t->v[static_cast<size_t>(y) * kTile + static_cast<size_t>(x)] != 255) return false;
        }
    return true;
}

Rect Mask::bounds() const
{
    int x0 = w_, y0 = h_, x1 = -1, y1 = -1;
    for (int ty = 0; ty < ty_; ++ty) {
        for (int tx = 0; tx < tx_; ++tx) {
            const MaskTile* t = tile(tx, ty);
            if (!t) continue;
            if (t == fullTile().get()) {
                x0 = std::min(x0, tx * kTile);
                y0 = std::min(y0, ty * kTile);
                x1 = std::max(x1, tx * kTile + kTile - 1);
                y1 = std::max(y1, ty * kTile + kTile - 1);
                continue;
            }
            for (int y = 0; y < kTile; ++y) {
                const uint8_t* row = t->v.data() + static_cast<size_t>(y) * kTile;
                int a = 0, b = kTile - 1;
                while (a < kTile && !row[a]) ++a;
                if (a == kTile) continue;
                while (!row[b]) --b;
                x0 = std::min(x0, tx * kTile + a);
                x1 = std::max(x1, tx * kTile + b);
                y0 = std::min(y0, ty * kTile + y);
                y1 = std::max(y1, ty * kTile + y);
            }
        }
    }
    if (x1 < x0 || y1 < y0) return {};
    return {x0, y0, x1 - x0 + 1, y1 - y0 + 1};
}

void Mask::invert()
{
    for (int ty = 0; ty < ty_; ++ty) {
        for (int tx = 0; tx < tx_; ++tx) {
            std::shared_ptr<MaskTile>& t = tiles_[index(tx, ty)];
            if (!t) {
                t = fullTile();
                ++count_;
            } else if (t == fullTile()) {
                t.reset();
                --count_;
            } else {
                MaskTile& w = writable(tx, ty);
                for (uint8_t& v : w.v) v = static_cast<uint8_t>(255 - v);
            }
        }
    }
    normalize(); // remet à 0 ce qui dépasse du document
}

Mask Mask::hardened() const
{
    Mask out = *this;
    for (int ty = 0; ty < ty_; ++ty)
        for (int tx = 0; tx < tx_; ++tx) {
            const std::shared_ptr<MaskTile>& t = out.tiles_[index(tx, ty)];
            if (!t || t == fullTile()) continue;
            for (uint8_t& v : out.writable(tx, ty).v) v = v ? 255 : 0;
        }
    out.normalize();
    return out;
}

void Mask::combineScaled(const Mask& shape, Op op)
{
    if (shape.w_ != w_ || shape.h_ != h_ || op == Op::Replace) return combine(shape, op);
    const auto times = [](int a, int b) { return (a * b + 127) / 255; };
    for (int ty = 0; ty < ty_; ++ty)
        for (int tx = 0; tx < tx_; ++tx) {
            const MaskTile* b = shape.tile(tx, ty);
            if (!b && op == Op::Intersect) setTile(tx, ty, nullptr);
            if (!b || (op != Op::Add && !tile(tx, ty))) continue;
            MaskTile& w = writable(tx, ty);
            for (size_t i = 0; i < w.v.size(); ++i) {
                const int a = w.v[i], v = b->v[i];
                w.v[i] = static_cast<uint8_t>(op == Op::Add ? a + v - times(a, v) : times(a, op == Op::Subtract ? 255 - v : v));
            }
        }
    normalize();
}

void Mask::combine(const Mask& shape, Op op)
{
    if (shape.w_ != w_ || shape.h_ != h_) return;
    if (op == Op::Replace) {
        *this = shape;
        return;
    }
    for (int ty = 0; ty < ty_; ++ty) {
        for (int tx = 0; tx < tx_; ++tx) {
            const MaskTile* b = shape.tile(tx, ty);
            const MaskTile* a = tile(tx, ty);
            if (op == Op::Intersect) {
                if (!a) continue;
                if (!b) {
                    setTile(tx, ty, nullptr);
                    continue;
                }
                MaskTile& w = writable(tx, ty);
                for (size_t i = 0; i < w.v.size(); ++i) w.v[i] = std::min(w.v[i], b->v[i]);
            } else if (b) {
                if (op == Op::Subtract && !a) continue;
                MaskTile& w = writable(tx, ty);
                if (op == Op::Add)
                    for (size_t i = 0; i < w.v.size(); ++i) w.v[i] = std::max(w.v[i], b->v[i]);
                else
                    for (size_t i = 0; i < w.v.size(); ++i) w.v[i] = std::min<uint8_t>(w.v[i], static_cast<uint8_t>(255 - b->v[i]));
            }
        }
    }
    normalize();
}

bool Mask::operator==(const Mask& o) const
{
    if (w_ != o.w_ || h_ != o.h_) return false;
    for (size_t i = 0; i < tiles_.size(); ++i) {
        const MaskTile *a = tiles_[i].get(), *b = o.tiles_[i].get();
        if (a == b) continue;
        if (!a || !b || a->v != b->v) return false;
    }
    return true;
}

// Rastérisation par lignes : spans(y, xs) donne, pour l'ordonnée y, les abscisses triées où la forme
// commence et finit (par paires). Lissé : quatre lignes par pixel et couverture horizontale exacte.
namespace {

template <class Spans, class Store> void rasterizeRows(Rect box, bool antialias, Spans spans, Store store)
{
    const int sub = antialias ? 4 : 1;
    std::vector<float> acc(static_cast<size_t>(box.w)), xs;
    for (int y = box.y; y < box.bottom(); ++y) {
        std::fill(acc.begin(), acc.end(), 0.0f);
        if constexpr (requires { spans.cover(y, box.x, acc); }) { // la forme donne elle-même la couverture de ses pixels
            spans.cover(y, box.x, acc);
        } else for (int k = 0; k < sub; ++k) {
            xs.clear();
            spans(static_cast<float>(y) + (static_cast<float>(k) + 0.5f) / static_cast<float>(sub), xs);
            for (size_t i = 0; i + 1 < xs.size(); i += 2) {
                float a = xs[i] - static_cast<float>(box.x), b = xs[i + 1] - static_cast<float>(box.x);
                if (!antialias) { // le pixel est pris si son centre est dans l'intervalle
                    a = std::ceil(a - 0.5f);
                    b = std::ceil(b - 0.5f);
                }
                addCoverage(acc, a, b, 1.0f / static_cast<float>(sub));
            }
        }
        store(y, acc);
    }
}

// Le bord lissé d'une ellipse, comme Photoshop : la couverture va de 1 à 0 sur la largeur du pixel en travers du bord, comptée de son
// centre. Le long d'un axe c'est l'aire exacte ; à 45 degrés elle s'étale sur racine de 2 pixels (PhotoCraft #11391)
struct EllipseRamp {
    double cx, cy, rx, ry;

    double at(int x, int y) const
    {
        if (x + 1 <= cx - rx || x >= cx + rx || y + 1 <= cy - ry || y >= cy + ry) return 0; // hors du cadre, le bord ne s'étale pas
        const double dx = x + 0.5 - cx, dy = y + 0.5 - cy, f = std::hypot(dx / rx, dy / ry);
        const double across = std::abs(dx) / (rx * rx) + std::abs(dy) / (ry * ry);
        return across <= 0 ? 1 : std::clamp(0.5 - (f - 1) * f / across, 0.0, 1.0);
    }

    void cover(int y, int left, std::vector<float>& acc) const
    {
        // Ce que la ligne a de plus large et de plus étroit dans l'ellipse ; le bord est entre les deux, à une marge près
        const double near = cy < y ? y - cy : std::max(cy - y - 1, 0.0), far = std::max(std::abs(y - cy), std::abs(y + 1 - cy));
        const auto half = [&](double d) { return d < ry ? rx * std::sqrt(1 - d / ry * (d / ry)) : -1; };
        const double outer = std::max(half(near), 0.0), inner = half(far), margin = 2 + rx * 1e-3;
        const auto column = [&](double x) { return static_cast<size_t>(std::clamp(x - left, 0.0, double(acc.size()))); };
        const size_t first = column(std::floor(cx - outer - margin)), last = column(std::ceil(cx + outer + margin));
        size_t from = last, to = last;
        if (inner > margin) from = column(std::ceil(cx - inner + margin)), to = std::max(from, column(std::floor(cx + inner - margin)));
        for (size_t i = first; i < from; ++i) acc[i] = static_cast<float>(at(left + static_cast<int>(i), y));
        std::fill(acc.begin() + static_cast<std::ptrdiff_t>(from), acc.begin() + static_cast<std::ptrdiff_t>(to), 1.0f);
        for (size_t i = to; i < last; ++i) acc[i] = static_cast<float>(at(left + static_cast<int>(i), y));
    }
};

auto polygonSpans(const std::vector<PointF>& pts, Mask::Rule rule)
{
    return [&pts, rule, cuts = std::vector<std::pair<float, int>>()](float y, std::vector<float>& xs) mutable {
        cuts.clear();
        for (size_t i = 0; i < pts.size(); ++i) {
            const PointF a = pts[i], b = pts[(i + 1) % pts.size()];
            if ((a.y <= y) == (b.y <= y)) continue; // l'arête ne coupe pas cette ligne
            cuts.emplace_back(a.x + (y - a.y) / (b.y - a.y) * (b.x - a.x), rule == Mask::Rule::EvenOdd || a.y < b.y ? 1 : -1);
        }
        std::sort(cuts.begin(), cuts.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        int turns = 0;
        const auto inside = [&] { return rule == Mask::Rule::EvenOdd ? turns % 2 != 0 : turns != 0; };
        for (const auto& [x, way] : cuts) {
            const bool was = inside();
            turns += way;
            if (was != inside()) xs.push_back(x);
        }
    };
}

} // namespace

std::vector<float> polygonCoverage(Rect window, const std::vector<PointF>& points, bool antialias)
{
    if (window.empty()) return {};
    std::vector<float> result(static_cast<size_t>(window.w) * window.h);
    if (points.size() >= 3)
        rasterizeRows(window, antialias, polygonSpans(points, Mask::Rule::Lasso), [&](int y, const std::vector<float>& acc) {
            float* dst = result.data() + static_cast<size_t>(y - window.y) * window.w;
            std::transform(acc.begin(), acc.end(), dst, [](float x) { return std::min(x, 1.f); });
        });
    return result;
}

template <class Spans> Mask Mask::rasterize(int width, int height, Rect box, bool antialias, Spans spans)
{
    Mask m(width, height);
    box = box.intersected(m.extent());
    if (box.empty()) return m;
    std::vector<uint8_t> row(static_cast<size_t>(box.w));
    rasterizeRows(box, antialias, spans, [&](int y, const std::vector<float>& acc) {
        bool any = false;
        for (size_t i = 0; i < acc.size(); ++i) {
            row[i] = static_cast<uint8_t>(std::clamp(acc[i] * 255.0f + 0.5f, 0.0f, 255.0f));
            any = any || row[i];
        }
        if (!any) return;
        for (int tx = box.x / kTile; tx <= (box.right() - 1) / kTile; ++tx) {
            const int a = std::max(box.x, tx * kTile), b = std::min(box.right(), (tx + 1) * kTile);
            const uint8_t* src = row.data() + (a - box.x);
            bool used = false;
            for (int i = 0; i < b - a && !used; ++i) used = src[i] != 0;
            if (!used) continue;
            MaskTile& t = m.writable(tx, y / kTile);
            std::memcpy(t.v.data() + static_cast<size_t>(y % kTile) * kTile + (a - tx * kTile), src, static_cast<size_t>(b - a));
        }
    });
    m.normalize();
    return m;
}

Mask Mask::fromBytes(int width, int height, const uint8_t* data, std::ptrdiff_t stride)
{
    Mask m(width, height);
    for (int ty = 0; ty < m.ty_; ++ty) {
        for (int tx = 0; tx < m.tx_; ++tx) {
            const int cw = std::min(kTile, m.w_ - tx * kTile), ch = std::min(kTile, m.h_ - ty * kTile);
            const auto row = [&](int y) { return data + (ty * kTile + y) * stride + tx * kTile; };
            const auto blank = [&](int y) { return row(y)[0] == 0 && std::memcmp(row(y), row(y) + 1, static_cast<size_t>(cw) - 1) == 0; };
            int used = 0; // une tuile vide n'est pas faite
            while (used < ch && blank(used)) ++used;
            if (used == ch) continue;
            auto t = std::make_shared<MaskTile>();
            for (int y = used; y < ch; ++y) std::memcpy(t->v.data() + static_cast<size_t>(y) * kTile, row(y), static_cast<size_t>(cw));
            m.setTile(tx, ty, std::move(t));
        }
    }
    m.normalize();
    return m;
}

Mask Mask::rect(int width, int height, Rect r)
{
    return rasterize(width, height, r, false, [r](float, std::vector<float>& xs) {
        xs.push_back(static_cast<float>(r.x));
        xs.push_back(static_cast<float>(r.right()));
    });
}

Mask Mask::all(int width, int height)
{
    return rect(width, height, {0, 0, width, height});
}

// Les ellipses de 2 à 4 pixels de côté : les niveaux relevés dans l'application de référence, ligne par ligne, qu'aucune règle de
// tracé ne donne. hard : le bord net a été relevé aussi, ce sont les pixels à 128 ou plus ; les autres gardent la règle du centre
// du pixel (PhotoCraft #18105).
struct TinyEllipse {
    int w, h;
    bool hard;
    std::array<uint8_t, 16> levels;
};
static constexpr TinyEllipse kTinyEllipses[] = {
    {2, 2, true, {128, 128, 128, 128}},
    {3, 3, true, {112, 224, 112, 224, 255, 224, 112, 224, 112}},
    {2, 3, true, {120, 120, 227, 227, 120, 120}},
    {3, 2, true, {120, 227, 120, 120, 227, 120}},
    {2, 4, false, {110, 110, 204, 204, 204, 204, 110, 110}},
    {4, 2, false, {110, 204, 204, 110, 110, 204, 204, 110}},
    {4, 4, true, {85, 192, 192, 85, 192, 255, 255, 192, 192, 255, 255, 192, 85, 192, 192, 85}},
};

Mask Mask::ellipse(int width, int height, float x0, float y0, float x1, float y1, bool antialias)
{
    if (x1 < x0) std::swap(x0, x1);
    if (y1 < y0) std::swap(y0, y1);
    if (x1 - x0 <= 4 && y1 - y0 <= 4 && x0 == std::floor(x0) && y0 == std::floor(y0) && x1 == std::floor(x1) && y1 == std::floor(y1)) {
        const Rect box{static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1 - x0), static_cast<int>(y1 - y0)};
        for (const TinyEllipse& t : kTinyEllipses) {
            if (t.w != box.w || t.h != box.h || (!antialias && !t.hard)) continue;
            Mask m(width, height);
            const Rect cut = box.intersected(m.extent());
            for (int y = cut.y; y < cut.bottom(); ++y)
                for (int x = cut.x; x < cut.right(); ++x) {
                    const uint8_t v = t.levels[static_cast<size_t>((y - box.y) * box.w + x - box.x)];
                    m.writable(x / kTile, y / kTile).v[static_cast<size_t>(y % kTile) * kTile + static_cast<size_t>(x % kTile)] = antialias ? v : v >= 128 ? 255 : 0;
                }
            m.normalize();
            return m;
        }
    }
    // Large ou haute d'un pixel, elle ne prend rien
    if ((x1 - x0 == 1 && x0 == std::floor(x0)) || (y1 - y0 == 1 && y0 == std::floor(y0))) return Mask(width, height);
    const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
    if (rx <= 0 || ry <= 0) return Mask(width, height);
    const Rect box{static_cast<int>(std::floor(x0)), static_cast<int>(std::floor(y0)), static_cast<int>(std::ceil(x1) - std::floor(x0)) + 1,
                   static_cast<int>(std::ceil(y1) - std::floor(y0)) + 1};
    if (antialias && std::min(x1 - x0, y1 - y0) > 3) return rasterize(width, height, box, true, EllipseRamp{(double(x0) + x1) / 2, (double(y0) + y1) / 2, (double(x1) - x0) / 2, (double(y1) - y0) / 2});
    return rasterize(width, height, box, antialias, [=](float y, std::vector<float>& xs) {
        const float t = (y - cy) / ry;
        if (t <= -1 || t >= 1) return;
        const float hw = rx * std::sqrt(1 - t * t);
        xs.push_back(cx - hw);
        xs.push_back(cx + hw);
    });
}

Mask Mask::polygon(int width, int height, const std::vector<PointF>& pts, bool antialias, Rule rule)
{
    if (pts.size() < 3) return Mask(width, height);
    float x0 = pts[0].x, x1 = x0, y0 = pts[0].y, y1 = y0;
    for (const PointF& p : pts) {
        x0 = std::min(x0, p.x);
        x1 = std::max(x1, p.x);
        y0 = std::min(y0, p.y);
        y1 = std::max(y1, p.y);
    }
    const auto clampInt = [](float v) { return static_cast<int>(std::clamp(v, -1e7f, 1e7f)); };
    const Rect box{clampInt(std::floor(x0)), clampInt(std::floor(y0)), clampInt(std::ceil(x1) - std::floor(x0)) + 1,
                   clampInt(std::ceil(y1) - std::floor(y0)) + 1};
    return rasterize(width, height, box, antialias, polygonSpans(pts, rule));
}

std::vector<Edge> outline(const Mask& mask)
{
    std::vector<Edge> edges;
    const Rect b = mask.bounds();
    if (b.empty()) return edges;
    const size_t w = static_cast<size_t>(b.w);
    // Lignes y - 1 et y, bordées d'un zéro de chaque côté
    std::vector<uint8_t> prev(w + 2, 0), cur(w + 2, 0);
    std::vector<int> open(w + 1, -1); // début de l'arête verticale en cours à chaque abscisse
    for (int y = b.y; y <= b.bottom(); ++y) {
        std::fill(cur.begin(), cur.end(), uint8_t{0});
        if (y < b.bottom()) {
            mask.readRow(y, b.x, b.w, cur.data() + 1);
            for (size_t i = 1; i <= w; ++i) cur[i] = cur[i] >= 128;
        }
        // Arêtes horizontales sur la ligne y : là où les lignes du dessus et du dessous diffèrent
        for (size_t i = 1; i <= w;) {
            if (prev[i] == cur[i]) {
                ++i;
                continue;
            }
            const size_t start = i;
            const uint8_t side = cur[i];
            while (i <= w && prev[i] != cur[i] && cur[i] == side) ++i;
            edges.push_back({b.x + static_cast<int>(start) - 1, y, b.x + static_cast<int>(i) - 1, y});
        }
        // Arêtes verticales entre les colonnes i - 1 et i de la ligne y
        for (size_t i = 1; i <= w + 1; ++i) {
            const bool differ = cur[i - 1] != cur[i];
            int& from = open[i - 1];
            if (differ && from < 0) from = y;
            else if (!differ && from >= 0) {
                edges.push_back({b.x + static_cast<int>(i) - 1, from, b.x + static_cast<int>(i) - 1, y});
                from = -1;
            }
        }
        std::swap(prev, cur);
    }
    return edges;
}

} // namespace img

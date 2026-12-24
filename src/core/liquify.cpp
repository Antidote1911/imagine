#include "liquify.h"

#include "base64.h"
#include "layer.h"
#include "mask.h"
#include "parallel.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>

#include <zlib.h>

namespace img {

namespace {

// Distance entre deux tampons pour un rayon r : un vingtième du rayon, pour un bord de trait lisse
double dabSpacing(double r) { return std::max(r * 0.05, 0.5); }

// Force d'un tampon des outils qui agissent sur place quand la forme bouge : rapportée au pas, pour garder l'effet
// par distance qu'il avait avec des tampons tous les cinquièmes de rayon
double movingWeight(double r) { return dabSpacing(r) / std::max(r * 0.2, 0.5); }

bool stationary(LiquifyTool t) { return t != LiquifyTool::ForwardWarp && t != LiquifyTool::PushLeft && t != LiquifyTool::PushRight; }

std::array<double, 2> bilinear(const std::vector<std::array<float, 2>>& d, int w, int h, double gx, double gy)
{
    if (!(gx > -1.0 && gy > -1.0 && gx < w && gy < h)) return {0, 0};
    gx = std::clamp(gx, 0.0, static_cast<double>(w - 1));
    gy = std::clamp(gy, 0.0, static_cast<double>(h - 1));
    const int i = std::min(static_cast<int>(gx), std::max(w - 2, 0)), j = std::min(static_cast<int>(gy), std::max(h - 2, 0));
    const double fx = gx - i, fy = gy - j;
    const int i1 = std::min(i + 1, w - 1), j1 = std::min(j + 1, h - 1);
    const auto at = [&](int x, int y) { return d[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)]; };
    const auto a = at(i, j), b = at(i1, j), c = at(i, j1), e = at(i1, j1);
    std::array<double, 2> out{};
    for (int k = 0; k < 2; ++k)
        out[static_cast<size_t>(k)] = (a[static_cast<size_t>(k)] * (1 - fx) + b[static_cast<size_t>(k)] * fx) * (1 - fy) +
                                      (c[static_cast<size_t>(k)] * (1 - fx) + e[static_cast<size_t>(k)] * fx) * fy;
    return out;
}

std::array<double, 4> catmullRom(double t)
{
    const double t2 = t * t, t3 = t2 * t;
    return {-0.5 * t3 + t2 - 0.5 * t, 1.5 * t3 - 2.5 * t2 + 1.0, -1.5 * t3 + 2.0 * t2 + 0.5 * t, 0.5 * t3 - 0.5 * t2};
}

} // namespace

double liquifyFalloff(double t2, double density)
{
    t2 = std::clamp(t2, 0.0, 1.0);
    density = std::isnan(density) ? 0.5 : std::clamp(density, 0.0, 1.0);
    // Adoucie : (1 − t²)³ ; dense : (1 − t⁴)², plate au milieu ; toutes deux nulles, sans pente, au bord
    const double feathered = std::pow(1.0 - t2, 3), dense = std::pow(1.0 - t2 * t2, 2);
    return feathered + (dense - feathered) * density;
}

double LiquifyField::autoCell(Rect bounds)
{
    return static_cast<double>(bounds.w) * bounds.h <= 4'200'000 ? 2.0 : 4.0;
}

LiquifyField::LiquifyField(Rect bounds, double cell) : bounds_(bounds), cell_(std::clamp(cell, 1.0, 64.0))
{
    constexpr size_t kMaxNodes = size_t(1) << 24;
    const auto nodes = [&](double c) {
        w_ = static_cast<int>(std::ceil(bounds.w / c)) + 2;
        h_ = static_cast<int>(std::ceil(bounds.h / c)) + 2;
    };
    nodes(cell_);
    // Au-delà du budget de nœuds, le champ devient plus grossier (il est interpolé de toute façon)
    while (static_cast<size_t>(w_) * static_cast<size_t>(h_) > kMaxNodes) {
        cell_ *= 2;
        nodes(cell_);
    }
    d_.assign(static_cast<size_t>(w_) * static_cast<size_t>(h_), {0.0f, 0.0f});
    freeze_.assign(d_.size(), 0.0f);
}

std::array<double, 2> LiquifyField::nodePos(int i, int j) const { return {bounds_.x + 0.5 + i * cell_, bounds_.y + 0.5 + j * cell_}; }

std::array<double, 2> LiquifyField::toGrid(double x, double y) const { return {(x - bounds_.x - 0.5) / cell_, (y - bounds_.y - 0.5) / cell_}; }

bool LiquifyField::nodeSpan(double cx, double cy, double r, int& i0, int& j0, int& i1, int& j1) const
{
    const auto g0 = toGrid(cx - r, cy - r), g1 = toGrid(cx + r, cy + r);
    const double wmax = w_ - 1.0, hmax = h_ - 1.0;
    if (!(std::ceil(g1[0]) >= 0 && std::ceil(g1[1]) >= 0 && std::floor(g0[0]) <= wmax && std::floor(g0[1]) <= hmax)) return false;
    const double x0 = std::max(std::floor(g0[0]), 0.0), y0 = std::max(std::floor(g0[1]), 0.0);
    const double x1 = std::min(std::ceil(g1[0]), wmax), y1 = std::min(std::ceil(g1[1]), hmax);
    if (!(x0 <= x1 && y0 <= y1)) return false;
    i0 = static_cast<int>(x0);
    j0 = static_cast<int>(y0);
    i1 = static_cast<int>(x1);
    j1 = static_cast<int>(y1);
    return true;
}

bool LiquifyField::identity() const
{
    return std::all_of(d_.begin(), d_.end(), [](const auto& v) { return v[0] == 0.0f && v[1] == 0.0f; });
}

float LiquifyField::maxDisplacement() const
{
    float m = 0;
    for (const auto& v : d_) m = std::max(m, std::hypot(v[0], v[1]));
    return m;
}

std::array<double, 2> LiquifyField::sample(double x, double y) const
{
    const auto g = toGrid(x, y);
    return bilinear(d_, w_, h_, g[0], g[1]);
}

float LiquifyField::freezeAt(double x, double y) const
{
    if (w_ < 2 || h_ < 2) return 0;
    auto g = toGrid(x, y);
    g[0] = std::clamp(g[0], 0.0, w_ - 1.0);
    g[1] = std::clamp(g[1], 0.0, h_ - 1.0);
    const int i = std::min(static_cast<int>(g[0]), w_ - 2), j = std::min(static_cast<int>(g[1]), h_ - 2);
    const float fx = static_cast<float>(g[0] - i), fy = static_cast<float>(g[1] - j);
    const auto at = [&](int x, int y) { return freeze_[static_cast<size_t>(y) * static_cast<size_t>(w_) + static_cast<size_t>(x)]; };
    return (at(i, j) * (1 - fx) + at(i + 1, j) * fx) * (1 - fy) + (at(i, j + 1) * (1 - fx) + at(i + 1, j + 1) * fx) * fy;
}

void LiquifyField::reconstructAll(double amount)
{
    const float k = static_cast<float>(std::clamp(amount / 100.0, 0.0, 1.0));
    for (size_t n = 0; n < d_.size(); ++n) {
        const float m = 1.0f - k * (1.0f - freeze_[n]);
        d_[n][0] *= m;
        d_[n][1] *= m;
    }
}

void LiquifyField::setNodes(std::vector<std::array<float, 2>> d, std::vector<float> freeze)
{
    if (d.size() != d_.size() || freeze.size() != freeze_.size()) return;
    d_ = std::move(d);
    freeze_ = std::move(freeze);
}

LiquifyField LiquifyField::movedBy(int dx, int dy) const
{
    LiquifyField f = *this;
    f.bounds_ = bounds_.translated(dx, dy);
    f.hasCursor_ = false;
    return f;
}

LiquifyField LiquifyField::covering(const Rect& r) const
{
    if (bounds_.empty() || r.empty() || bounds_.united(r) == bounds_) return *this;
    const Rect u = bounds_.united(r);
    // Le pas est entier (2, 4, 8…) : les nœuds gardent leur place
    const int step = std::max(1, static_cast<int>(std::ceil(cell_)));
    if (step != cell_) return *this;
    const int i0 = (bounds_.x - u.x + step - 1) / step, j0 = (bounds_.y - u.y + step - 1) / step;
    Rect b{bounds_.x - i0 * step, bounds_.y - j0 * step, 0, 0};
    b.w = u.right() - b.x;
    b.h = u.bottom() - b.y;
    LiquifyField f(b, cell_);
    if (f.cell_ != cell_ || f.w_ < i0 + w_ || f.h_ < j0 + h_) return *this;
    for (int j = 0; j < h_; ++j) {
        const auto from = static_cast<std::ptrdiff_t>(j) * w_, to = static_cast<std::ptrdiff_t>(j + j0) * f.w_ + i0;
        std::copy_n(d_.begin() + from, w_, f.d_.begin() + to);
        std::copy_n(freeze_.begin() + from, w_, f.freeze_.begin() + to);
    }
    return f;
}

namespace {
constexpr std::string_view kMeshText = "liquify1 ";
} // namespace

// « liquify1 x y l h pas bords i0 j0 ni nj données » : la zone de nœuds non nuls, ses trois valeurs par nœud (décalages,
// blocage) en écarts binaires avec le nœud de gauche, rangées octet par octet puis comprimées
std::string encodeLiquify(const LiquifyField& field, bool pinEdges)
{
    const int w = field.width(), h = field.height();
    int i0 = w, j0 = h, i1 = 0, j1 = 0;
    const auto value = [&](int c, int i, int j) {
        const size_t n = static_cast<size_t>(j) * static_cast<size_t>(w) + static_cast<size_t>(i);
        return c < 2 ? field.displacement()[n][static_cast<size_t>(c)] : field.freeze()[n];
    };
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i)
            if (value(0, i, j) != 0 || value(1, i, j) != 0 || value(2, i, j) != 0) {
                i0 = std::min(i0, i), i1 = std::max(i1, i + 1);
                j0 = std::min(j0, j), j1 = std::max(j1, j + 1);
            }
    if (i1 <= i0) i0 = j0 = i1 = j1 = 0;
    const size_t nodes = static_cast<size_t>(i1 - i0) * static_cast<size_t>(j1 - j0);
    std::vector<uint8_t> raw(nodes * 12);
    size_t at = 0;
    for (int c = 0; c < 3; ++c)
        for (int j = j0; j < j1; ++j) {
            uint32_t before = 0;
            for (int i = i0; i < i1; ++i, ++at) {
                const uint32_t bits = std::bit_cast<uint32_t>(value(c, i, j));
                const uint32_t change = bits ^ before;
                before = bits;
                for (size_t b = 0; b < 4; ++b) raw[b * nodes * 3 + at] = static_cast<uint8_t>(change >> (24 - 8 * b));
            }
        }
    std::vector<uint8_t> packed;
    if (nodes) {
        uLongf size = compressBound(static_cast<uLong>(raw.size()));
        packed.resize(size);
        compress2(packed.data(), &size, raw.data(), static_cast<uLong>(raw.size()), 6); // ne peut pas échouer : le tampon est assez grand
        packed.resize(size);
    }
    const Rect b = field.bounds();
    char cell[32];
    const auto end = std::to_chars(cell, cell + sizeof cell, field.cell()).ptr;
    std::string out(kMeshText);
    for (int v : {b.x, b.y, b.w, b.h}) out += std::to_string(v) + ' ';
    out += std::string(cell, end) + (pinEdges ? " 1 " : " 0 ");
    for (int v : {i0, j0, i1 - i0, j1 - j0}) out += std::to_string(v) + ' ';
    return out + base64Encode(packed);
}

std::optional<LiquifyMesh> decodeLiquify(std::string_view text)
{
    if (!text.starts_with(kMeshText)) return {};
    text.remove_prefix(kMeshText.size());
    std::array<double, 10> v{};
    for (double& n : v) {
        const auto r = std::from_chars(text.data(), text.data() + text.size(), n);
        if (r.ec != std::errc() || r.ptr == text.data() + text.size() || *r.ptr != ' ' || !std::isfinite(n) || std::abs(n) > (1 << 28)) return {};
        text.remove_prefix(static_cast<size_t>(r.ptr - text.data()) + 1);
    }
    for (size_t k = 0; k < v.size(); ++k)
        if (k != 4 && v[k] != std::floor(v[k])) return {};
    const auto whole = [&](size_t k) { return static_cast<int>(v[k]); };
    const Rect b{whole(0), whole(1), whole(2), whole(3)};
    if (b.w <= 0 || b.h <= 0 || v[4] < 1 || v[4] > (1 << 20) || (whole(5) != 0 && whole(5) != 1)) return {};
    // Le pas d'un champ très grand peut dépasser 64 : le constructeur le retrouve
    LiquifyMesh mesh{LiquifyField(b, std::min(v[4], 64.0)), whole(5) == 1};
    LiquifyField& f = mesh.field;
    const int i0 = whole(6), j0 = whole(7), ni = whole(8), nj = whole(9);
    if (f.cell() != v[4] || i0 < 0 || j0 < 0 || ni < 0 || nj < 0 || i0 + ni > f.width() || j0 + nj > f.height()) return {};
    const size_t nodes = static_cast<size_t>(ni) * static_cast<size_t>(nj);
    const auto packed = base64Decode(text);
    if (!packed || (nodes == 0) != packed->empty()) return {};
    if (nodes == 0) return mesh;
    if (nodes * 12 / 1100 > packed->size()) return {}; // zlib ne réduit jamais autant
    std::vector<uint8_t> raw(nodes * 12);
    uLongf size = static_cast<uLongf>(raw.size());
    if (uncompress(raw.data(), &size, packed->data(), static_cast<uLong>(packed->size())) != Z_OK || size != raw.size()) return {};
    std::vector<std::array<float, 2>> d(f.displacement().size());
    std::vector<float> freeze(d.size());
    size_t at = 0;
    for (int c = 0; c < 3; ++c)
        for (int j = j0; j < j0 + nj; ++j) {
            uint32_t bits = 0;
            for (int i = i0; i < i0 + ni; ++i, ++at) {
                uint32_t change = 0;
                for (size_t k = 0; k < 4; ++k) change = change << 8 | raw[k * nodes * 3 + at];
                bits ^= change;
                const float n = std::bit_cast<float>(bits);
                if (!std::isfinite(n) || std::abs(n) > 1e6f || (c == 2 && (n < 0 || n > 1))) return {};
                const size_t to = static_cast<size_t>(j) * static_cast<size_t>(f.width()) + static_cast<size_t>(i);
                if (c < 2) d[to][static_cast<size_t>(c)] = n;
                else freeze[to] = n;
            }
        }
    f.setNodes(std::move(d), std::move(freeze));
    return mesh;
}

void LiquifyField::restoreAll() { std::fill(d_.begin(), d_.end(), std::array<float, 2>{0.0f, 0.0f}); }
void LiquifyField::freezeAll() { std::fill(freeze_.begin(), freeze_.end(), 1.0f); }
void LiquifyField::thawAll() { std::fill(freeze_.begin(), freeze_.end(), 0.0f); }
void LiquifyField::invertFreeze()
{
    for (float& f : freeze_) f = 1.0f - f;
}

void LiquifyField::combineFreeze(const std::function<float(double x, double y)>& source, int mode)
{
    for (int j = 0; j < h_; ++j)
        for (int i = 0; i < w_; ++i) {
            const auto p = nodePos(i, j);
            const float v = std::clamp(source(p[0], p[1]), 0.0f, 1.0f);
            float& f = freeze_[static_cast<size_t>(j) * static_cast<size_t>(w_) + static_cast<size_t>(i)];
            switch (mode) {
            case 0: f = v; break;
            case 1: f = std::max(f, v); break;
            case 2: f = std::min(f, 1.0f - v); break;
            case 3: f = std::min(f, v); break;
            default: f = 1.0f - v; break;
            }
        }
}

Rect LiquifyField::lassoFreeze(const std::vector<std::array<double, 2>>& points, bool freeze)
{
    if (points.size() < 3 || w_ < 1 || h_ < 1) return {};
    double minX = points[0][0], maxX = minX, minY = points[0][1], maxY = minY;
    for (const auto& p : points) {
        if (!std::isfinite(p[0]) || !std::isfinite(p[1])) return {};
        minX = std::min(minX, p[0]);
        maxX = std::max(maxX, p[0]);
        minY = std::min(minY, p[1]);
        maxY = std::max(maxY, p[1]);
    }
    const int j0 = static_cast<int>(std::clamp(std::ceil(toGrid(0, minY)[1]), 0.0, static_cast<double>(h_)));
    const int j1 = static_cast<int>(std::clamp(std::floor(toGrid(0, maxY)[1]), -1.0, h_ - 1.0));
    std::vector<double> xs;
    for (int j = j0; j <= j1; ++j) {
        const double y = nodePos(0, j)[1];
        xs.clear();
        for (size_t n = 0, prev = points.size() - 1; n < points.size(); prev = n++) {
            const auto &a = points[n], &b = points[prev];
            if ((a[1] > y) != (b[1] > y)) xs.push_back(a[0] + (y - a[1]) * (b[0] - a[0]) / (b[1] - a[1]));
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            const int i0 = static_cast<int>(std::clamp(std::ceil(toGrid(xs[k], 0)[0]), 0.0, static_cast<double>(w_)));
            const int i1 = static_cast<int>(std::clamp(std::ceil(toGrid(xs[k + 1], 0)[0]) - 1, -1.0, w_ - 1.0));
            for (int i = i0; i <= i1; ++i) freeze_[static_cast<size_t>(j) * static_cast<size_t>(w_) + static_cast<size_t>(i)] = freeze ? 1.0f : 0.0f;
        }
    }
    const double lx = bounds_.x - 1.0, ly = bounds_.y - 1.0, hx = bounds_.right() + 1.0, hy = bounds_.bottom() + 1.0;
    const int x0 = static_cast<int>(std::floor(std::clamp(minX, lx, hx))), y0 = static_cast<int>(std::floor(std::clamp(minY, ly, hy)));
    const int x1 = static_cast<int>(std::ceil(std::clamp(maxX, lx, hx))), y1 = static_cast<int>(std::ceil(std::clamp(maxY, ly, hy)));
    return Rect{x0, y0, x1 - x0, y1 - y0}.intersected(bounds_);
}

Rect LiquifyField::strokeBegin(const LiquifyBrush& b, double x, double y, double pressure)
{
    hasCursor_ = true;
    endX_ = lastX_ = x;
    endY_ = lastY_ = y;
    carry_ = 0;
    return stationary(b.tool) ? dab(b, x, y, 0, 0, std::clamp(pressure, 0.0, 1.0), 1.0) : Rect{};
}

Rect LiquifyField::strokeSegment(const LiquifyBrush& b, double ax, double ay, double bx, double by, double pa, double pb)
{
    Rect dirty;
    pa = std::clamp(pa, 0.0, 1.0);
    pb = std::clamp(pb, 0.0, 1.0);
    const bool still = stationary(b.tool);
    if (!hasCursor_ || endX_ != ax || endY_ != ay) {
        hasCursor_ = true;
        endX_ = lastX_ = ax;
        endY_ = lastY_ = ay;
        carry_ = 0;
    }
    const double dx = bx - ax, dy = by - ay, len = std::hypot(dx, dy);
    if (len == 0) return still ? dab(b, bx, by, 0, 0, pb, 1.0) : dirty;
    if (!std::isfinite(len)) {
        hasCursor_ = false;
        return dirty;
    }
    const double r = std::max(b.size / 2, 0.5), spacing = dabSpacing(r), weight = still ? movingWeight(r) : 1.0;
    // Distance du premier tampon sur ce segment, puis un tous les `spacing`
    const double first = std::clamp(spacing - carry_, 0.0, spacing);
    const double slack = spacing * 1e-6;
    if (first > len + slack) {
        endX_ = bx;
        endY_ = by;
        carry_ += len;
        return dirty;
    }
    const int lastK = static_cast<int>(std::max(std::floor((len - first + slack) / spacing), 0.0));
    double px = lastX_, py = lastY_;
    for (int k = 0; k <= lastK; ++k) {
        const double dist = std::min(first + k * spacing, len);
        const double cx = ax + dx * dist / len, cy = ay + dy * dist / len;
        // La Déformation avant centre le tampon où était la forme (elle entraîne ce qui est dessous)
        const Rect r1 = dab(b, still ? cx : px, still ? cy : py, cx - px, cy - py, pa + (pb - pa) * dist / len, weight);
        dirty = dirty.united(r1);
        px = cx;
        py = cy;
    }
    const double last = std::min(first + lastK * spacing, len);
    endX_ = bx;
    endY_ = by;
    lastX_ = ax + dx * last / len;
    lastY_ = ay + dy * last / len;
    carry_ = std::clamp(len - last, 0.0, spacing);
    return dirty;
}

Rect LiquifyField::dab(const LiquifyBrush& b, double cx, double cy, double ddx, double ddy, double pointPressure, double weight)
{
    const double r = std::max(b.size / 2, 0.5);
    const double strength = std::clamp(b.pressure / 100.0, 0.0, 1.0) * pointPressure * weight;
    const double rate = std::clamp(b.rate / 100.0, 0.0, 1.0), density = std::clamp(b.density / 100.0, 0.0, 1.0);
    if (strength <= 0) return {};
    int i0, j0, i1, j1;
    if (!nodeSpan(cx, cy, r, i0, j0, i1, j1)) return {};
    // Copie des nœuds touchés et d'une marge : chaque nœud ne lit que l'état d'avant le tampon
    const int m = static_cast<int>(std::ceil((std::max(std::abs(ddx), std::abs(ddy)) + r * 0.2) / cell_)) + 2;
    const int si0 = std::max(i0 - m, 0), sj0 = std::max(j0 - m, 0), si1 = std::min(i1 + m, w_ - 1), sj1 = std::min(j1 + m, h_ - 1);
    const int sw = si1 - si0 + 1, sh = sj1 - sj0 + 1;
    std::vector<std::array<float, 2>> snap(static_cast<size_t>(sw) * static_cast<size_t>(sh));
    for (int j = sj0; j <= sj1; ++j)
        std::copy_n(d_.begin() + static_cast<std::ptrdiff_t>(j) * w_ + si0, sw, snap.begin() + static_cast<std::ptrdiff_t>(j - sj0) * sw);
    const auto old = [&](double gx, double gy) {
        const double lx = gx - si0, ly = gy - sj0;
        if (lx >= 0 && ly >= 0 && lx <= sw - 1 && ly <= sh - 1) return bilinear(snap, sw, sh, lx, ly);
        return bilinear(d_, w_, h_, gx, gy);
    };
    struct Write {
        size_t idx;
        std::array<float, 2> d;
        float freeze;
    };
    const int rows = j1 - j0 + 1;
    std::vector<std::vector<Write>> writes(static_cast<size_t>(rows));
    const auto row = [&](size_t rr) {
        const int j = j0 + static_cast<int>(rr);
        std::vector<Write>& out = writes[rr];
        for (int i = i0; i <= i1; ++i) {
            const auto p = nodePos(i, j);
            const double dx = p[0] - cx, dy = p[1] - cy, t2 = (dx * dx + dy * dy) / (r * r);
            if (std::isnan(t2) || t2 >= 1) continue;
            const double fall = liquifyFalloff(t2, density);
            const size_t idx = static_cast<size_t>(j) * static_cast<size_t>(w_) + static_cast<size_t>(i);
            const double kRaw = strength * fall;
            if (b.tool == LiquifyTool::Freeze || b.tool == LiquifyTool::Thaw) {
                const double f = freeze_[idx];
                out.push_back({idx, d_[idx], static_cast<float>(b.tool == LiquifyTool::Freeze ? std::min(f + kRaw, 1.0) : std::max(f - kRaw, 0.0))});
                continue;
            }
            const double k = kRaw * (1.0 - freeze_[idx]);
            if (k <= 0) continue;
            const auto cur = d_[idx];
            std::array<float, 2> now{};
            if (b.tool == LiquifyTool::Reconstruct) {
                const float a = static_cast<float>(1.0 - k * (0.1 + 0.4 * rate));
                now = {cur[0] * a, cur[1] * a};
            } else if (b.tool == LiquifyTool::Smooth) {
                const int gx = i - si0, gy = j - sj0;
                const auto at = [&](int x, int y) {
                    return snap[static_cast<size_t>(std::clamp(y, 0, sh - 1)) * static_cast<size_t>(sw) + static_cast<size_t>(std::clamp(x, 0, sw - 1))];
                };
                std::array<float, 2> mean{0, 0};
                for (const auto [ox, oy] : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}}) {
                    const auto v = at(gx + ox, gy + oy);
                    mean[0] += v[0] / 8.0f;
                    mean[1] += v[1] / 8.0f;
                }
                const float a = static_cast<float>(k * (0.1 + 0.4 * rate));
                now = {cur[0] + (mean[0] - cur[0]) * a, cur[1] + (mean[1] - cur[1]) * a};
            } else {
                std::array<double, 2> q{};
                switch (b.tool) {
                case LiquifyTool::ForwardWarp: q = {p[0] - k * ddx, p[1] - k * ddy}; break;
                // À gauche de la direction du trait (y vers le bas) : (dx, dy) → (dy, −dx)
                case LiquifyTool::PushLeft: q = {p[0] - k * ddy, p[1] + k * ddx}; break;
                case LiquifyTool::PushRight: q = {p[0] + k * ddy, p[1] - k * ddx}; break;
                case LiquifyTool::TwirlCw:
                case LiquifyTool::TwirlCcw: {
                    const double th = k * rate * 0.12 * (b.tool == LiquifyTool::TwirlCw ? 1.0 : -1.0);
                    // Le contenu tourne de +th : on lit au point tourné de −th
                    const double sn = std::sin(-th), cs = std::cos(-th);
                    q = {cx + dx * cs - dy * sn, cy + dx * sn + dy * cs};
                    break;
                }
                case LiquifyTool::Pucker: {
                    const double a = 1.0 + k * rate * 0.06;
                    q = {cx + dx * a, cy + dy * a};
                    break;
                }
                default: { // Dilatation
                    const double a = 1.0 - k * rate * 0.06;
                    q = {cx + dx * a, cy + dy * a};
                    break;
                }
                }
                const double qx = (q[0] - p[0]) / cell_ + i, qy = (q[1] - p[1]) / cell_ + j;
                const auto dq = old(qx, qy);
                now = {static_cast<float>(q[0] + dq[0] - p[0]), static_cast<float>(q[1] + dq[1] - p[1])};
            }
            out.push_back({idx, now, freeze_[idx]});
        }
    };
    if (static_cast<size_t>(rows) * static_cast<size_t>(i1 - i0 + 1) > 16'384)
        parallelFor(static_cast<size_t>(rows), row);
    else
        for (size_t rr = 0; rr < static_cast<size_t>(rows); ++rr) row(rr);
    for (const auto& rw : writes)
        for (const Write& wr : rw) {
            d_[wr.idx] = wr.d;
            freeze_[wr.idx] = wr.freeze;
        }
    const double pad = std::ceil(r) + 2;
    const int x0 = static_cast<int>(std::floor(cx) - pad), y0 = static_cast<int>(std::floor(cy) - pad);
    const int x1 = static_cast<int>(std::ceil(cx) + pad), y1 = static_cast<int>(std::ceil(cy) + pad);
    return Rect{x0, y0, x1 - x0, y1 - y0}.intersected(bounds_);
}

namespace {

// Les pixels prémultipliés des bornes du champ, déformés : store(sortie, somme) range le résultat d'un pixel
template <class T, class Store> std::vector<T> warp(const std::vector<T>& src, const LiquifyField& field, bool pinEdges, const Store& store)
{
    const Rect b = field.bounds();
    const int w = b.w, h = b.h;
    std::vector<T> out = src;
    const auto& d = field.displacement();
    const int fw = field.width(), fh = field.height();
    const double cell = field.cell();
    const bool hasFreeze = std::any_of(field.freeze().begin(), field.freeze().end(), [](float f) { return f > 0; });
    const auto taps = [](double g, int len) {
        const int i = static_cast<int>(std::floor(g));
        const auto wts = catmullRom(g - std::floor(g));
        std::array<std::pair<int, double>, 4> t{};
        for (int k = 0; k < 4; ++k) t[static_cast<size_t>(k)] = {std::clamp(i - 1 + k, 0, len - 1), wts[static_cast<size_t>(k)]};
        return t;
    };
    std::vector<std::array<std::pair<int, double>, 4>> columns(static_cast<size_t>(w));
    for (int x = 0; x < w; ++x) columns[static_cast<size_t>(x)] = taps((x + 0.5 - 0.5) / cell, fw);
    parallelFor(static_cast<size_t>(h), [&](size_t yy) {
        const int y = static_cast<int>(yy);
        const auto ys = taps((y + 0.5 - 0.5) / cell, fh);
        for (int x = 0; x < w; ++x) {
            // Champ bicubique (Catmull-Rom) ; là où il est bloqué, bilinéaire
            std::array<double, 2> disp{0, 0};
            for (const auto& [ry, wy] : ys)
                for (const auto& [rx, wx] : columns[static_cast<size_t>(x)]) {
                    const auto& v = d[static_cast<size_t>(ry) * static_cast<size_t>(fw) + static_cast<size_t>(rx)];
                    disp[0] += v[0] * wx * wy;
                    disp[1] += v[1] * wx * wy;
                }
            const double px = b.x + x + 0.5, py = b.y + y + 0.5;
            if (hasFreeze) {
                const double mask = std::clamp(static_cast<double>(field.freezeAt(px, py)), 0.0, 1.0);
                if (mask > 0) {
                    const auto lin = field.sample(px, py);
                    disp[0] = disp[0] * (1 - mask) + lin[0] * mask;
                    disp[1] = disp[1] * (1 - mask) + lin[1] * mask;
                }
            }
            if (disp[0] == 0 && disp[1] == 0) continue;
            // Source bicubique sur les pixels prémultipliés, bords répétés
            const auto snapT = [](double t) { return std::abs(t - std::round(t)) < 1e-7 ? std::round(t) : t; };
            const double u = snapT(x + disp[0]), v = snapT(y + disp[1]);
            const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(v));
            const auto wx = catmullRom(u - ix), wy = catmullRom(v - iy);
            double acc[4] = {0, 0, 0, 0};
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i) {
                    const double k = wx[static_cast<size_t>(i)] * wy[static_cast<size_t>(j)];
                    if (k == 0) continue;
                    const int rx = ix - 1 + i, ry = iy - 1 + j;
                    if (!pinEdges && (rx < 0 || ry < 0 || rx >= w || ry >= h)) continue; // au-delà : transparent
                    const int sx = std::clamp(rx, 0, w - 1), sy = std::clamp(ry, 0, h - 1);
                    const T* s = src.data() + (static_cast<size_t>(sy) * static_cast<size_t>(w) + static_cast<size_t>(sx)) * 4;
                    for (int c = 0; c < 4; ++c) acc[c] += s[c] * k;
                }
            store(out.data() + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4, acc);
        }
    });
    return out;
}

} // namespace

void applyLiquify(Plane& plane, const LiquifyField& field, bool pinEdges)
{
    const Rect b = field.bounds();
    if (b.empty() || field.identity()) return;
    const int w = b.w, h = b.h;
    std::vector<uint8_t> src(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    plane.pixels.readRect(b.translated(-plane.x, -plane.y), src.data(), static_cast<std::ptrdiff_t>(w) * 4);
    const std::vector<uint8_t> out = warp(src, field, pinEdges, [](uint8_t* o, const double* acc) {
        const double a = std::clamp(acc[3], 0.0, 255.0);
        o[3] = static_cast<uint8_t>(std::lround(a));
        for (int c = 0; c < 3; ++c) o[c] = static_cast<uint8_t>(std::lround(std::clamp(acc[c], 0.0, a)));
    });
    plane.pixels.writeRect(b.translated(-plane.x, -plane.y), out.data(), static_cast<std::ptrdiff_t>(w) * 4);
}

void liquifyStraight(FloatImage& px, int w, int h, int x0, int y0, const LiquifyField& field, bool pinEdges)
{
    const Rect b = field.bounds();
    const Rect part = b.intersected({x0, y0, w, h});
    if (part.empty() || field.identity()) return;
    FloatImage src(static_cast<size_t>(b.w) * static_cast<size_t>(b.h) * 4);
    const auto at = [](const Rect& r, int x, int y) { return (static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(x - r.x)) * 4; };
    for (int y = part.y; y < part.bottom(); ++y)
        for (int x = part.x; x < part.right(); ++x) {
            const float* p = &px[at({x0, y0, w, h}, x, y)];
            float* o = &src[at(b, x, y)];
            for (int c = 0; c < 3; ++c) o[c] = p[c] * p[3];
            o[3] = p[3];
        }
    const FloatImage out = warp(src, field, pinEdges, [](float* o, const double* acc) {
        for (int c = 0; c < 3; ++c) o[c] = static_cast<float>(acc[c]);
        o[3] = static_cast<float>(std::clamp(acc[3], 0.0, 1.0));
    });
    for (int y = part.y; y < part.bottom(); ++y)
        for (int x = part.x; x < part.right(); ++x) {
            const float* p = &out[at(b, x, y)];
            if (std::equal(p, p + 4, &src[at(b, x, y)])) continue; // pas déplacé : sa valeur reste au bit près
            float* o = &px[at({x0, y0, w, h}, x, y)];
            for (int c = 0; c < 3; ++c) o[c] = p[3] > 1e-6f ? p[c] / p[3] : 0.0f;
            o[3] = p[3];
        }
}

void liquifyPreview(const uint8_t* src, int w, int h, double scale, const LiquifyField& field, uint8_t* dst, Rect region, bool pinEdges)
{
    liquifyPreviewPart(src, w, h, scale, field, dst, {0, 0, w, h}, region, pinEdges);
}

void liquifyPreviewPart(const uint8_t* src, int w, int h, double scale, const LiquifyField& field, uint8_t* part, Rect partRect, Rect region, bool pinEdges)
{
    const Rect b = field.bounds();
    region = region.intersected({0, 0, w, h}).intersected(partRect);
    if (region.empty()) return;
    parallelFor(static_cast<size_t>(region.h), [&](size_t yy) {
        const int y = region.y + static_cast<int>(yy);
        for (int x = region.x; x < region.right(); ++x) {
            uint8_t* o = part + (static_cast<size_t>(y - partRect.y) * static_cast<size_t>(partRect.w) + static_cast<size_t>(x - partRect.x)) * 4;
            const double docX = b.x + (x + 0.5) / scale, docY = b.y + (y + 0.5) / scale;
            const auto d = field.sample(docX, docY);
            if (d[0] == 0 && d[1] == 0) {
                std::copy_n(src + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4, 4, o);
                continue;
            }
            // Bilinéaire sur la source réduite, bords répétés
            const double u = (docX + d[0] - b.x) * scale - 0.5, v = (docY + d[1] - b.y) * scale - 0.5;
            const int ix = static_cast<int>(std::floor(u)), iy = static_cast<int>(std::floor(v));
            const double fx = u - ix, fy = v - iy;
            static constexpr uint8_t kClear[4] = {0, 0, 0, 0};
            const auto at = [&](int xx, int yy2) {
                if (!pinEdges && (xx < 0 || yy2 < 0 || xx >= w || yy2 >= h)) return kClear;
                return src + (static_cast<size_t>(std::clamp(yy2, 0, h - 1)) * static_cast<size_t>(w) + static_cast<size_t>(std::clamp(xx, 0, w - 1))) * 4;
            };
            const uint8_t *p00 = at(ix, iy), *p10 = at(ix + 1, iy), *p01 = at(ix, iy + 1), *p11 = at(ix + 1, iy + 1);
            for (int c = 0; c < 4; ++c) {
                const double top = p00[c] + (p10[c] - p00[c]) * fx, bottom = p01[c] + (p11[c] - p01[c]) * fx;
                o[c] = static_cast<uint8_t>(std::lround(std::clamp(top + (bottom - top) * fy, 0.0, 255.0)));
            }
        }
    });
}

Rect liquifyLayer(Plane& plane, const Mask& selection, const LiquifyField& field, bool pinEdges)
{
    const Rect b = field.bounds();
    if (b.empty() || field.identity()) return {};
    if (plane.pixels.color()) {
        const auto fn = [&](FloatImage& px, int w, int h, int x0, int y0) { liquifyStraight(px, w, h, x0, y0, field, pinEdges); };
        return applyFilter(plane, b, selection, false, fn, false, FilterReach::Canvas, {FilterSamples::Channels, {}, {}});
    }
    const Rect area = b.translated(-plane.x, -plane.y);
    const size_t stride = static_cast<size_t>(b.w) * 4;
    std::vector<uint8_t> before;
    if (!selection.empty()) {
        before.resize(stride * static_cast<size_t>(b.h));
        plane.pixels.readRect(area, before.data(), static_cast<std::ptrdiff_t>(stride));
    }
    applyLiquify(plane, field, pinEdges);
    if (!selection.empty()) {
        // La sélection dose le résultat
        std::vector<uint8_t> after(before.size());
        plane.pixels.readRect(area, after.data(), static_cast<std::ptrdiff_t>(stride));
        std::vector<uint8_t> cover(static_cast<size_t>(b.w));
        for (int y = 0; y < b.h; ++y) {
            selection.readRow(b.y + y, b.x, b.w, cover.data());
            for (int x = 0; x < b.w; ++x) {
                const unsigned s = cover[static_cast<size_t>(x)];
                uint8_t* o = after.data() + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
                const uint8_t* i = before.data() + static_cast<size_t>(y) * stride + static_cast<size_t>(x) * 4;
                for (int c = 0; c < 4; ++c) o[c] = static_cast<uint8_t>((o[c] * s + i[c] * (255 - s) + 127) / 255);
            }
        }
        plane.pixels.writeRect(area, after.data(), static_cast<std::ptrdiff_t>(stride));
    }
    plane.pixels.pruneEmpty();
    return b;
}

} // namespace img

#include "magnetic.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <numbers>
#include <queue>

namespace img {

namespace {

constexpr int kBlock = 128;          // côté des blocs de pixels gardés en cache
constexpr size_t kMaxBlocks = 1024;  // au-delà, le cache repart de zéro
constexpr double kPiece = 256.0;     // plus long morceau du trajet cherché d'un coup
constexpr double kMaxGuide = 262144; // trajet plus long : rendu tel quel
// Poids des coûts : 0,43 centre / 0,43 force / 0,14 direction (Mortensen et Barrett), un coût par pixel de
// longueur et l'attraction du trajet du pointeur
constexpr float kCentre = 0.43f, kStrength = 0.43f, kDirection = 0.14f, kLength = 0.02f, kGuide = 0.4f;
constexpr float kNeutralDirection = 2.0f / 3.0f;
constexpr int kDirs[8][2] = {{1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
constexpr float kInf = std::numeric_limits<float>::infinity();

Rect inflate(Rect r, int d) { return {r.x - d, r.y - d, r.w + 2 * d, r.h + 2 * d}; }

double dist(Point2 a, Point2 b) { return std::hypot(a.first - b.first, a.second - b.second); }

double dist2Segment(Point2 p, Point2 a, Point2 b)
{
    const double vx = b.first - a.first, vy = b.second - a.second;
    const double l2 = vx * vx + vy * vy;
    const double t = l2 > 0 ? std::clamp(((p.first - a.first) * vx + (p.second - a.second) * vy) / l2, 0.0, 1.0) : 0.0;
    const double dx = p.first - (a.first + vx * t), dy = p.second - (a.second + vy * t);
    return dx * dx + dy * dy;
}

// Le trajet coupé en morceaux d'au plus piece de long ; chacun part de la fin du précédent
std::vector<std::vector<Point2>> split(const std::vector<Point2>& g, double piece)
{
    std::vector<std::vector<Point2>> out;
    if (g.empty()) return out;
    std::vector<Point2> cur{g.front()};
    double acc = 0;
    for (size_t k = 1; k < g.size(); ++k) {
        Point2 a = g[k - 1];
        const Point2 b = g[k];
        double seg = dist(a, b);
        while (acc + seg > piece && seg > 0) {
            const double t = std::clamp((piece - acc) / seg, 0.0, 1.0);
            const Point2 m{a.first + (b.first - a.first) * t, a.second + (b.second - a.second) * t};
            cur.push_back(m);
            out.push_back(std::move(cur));
            cur = {m};
            a = m;
            seg = dist(a, b);
            acc = 0;
        }
        cur.push_back(b);
        acc += seg;
    }
    out.push_back(std::move(cur));
    return out;
}

// Terme de direction d'un lien (f_D de Mortensen et Barrett) : 0 en suivant un bord, jusqu'à 1 en le coupant
float directionCost(const float tp[2], const float tq[2], int dx, int dy, float len)
{
    if ((tp[0] == 0 && tp[1] == 0) || (tq[0] == 0 && tq[1] == 0)) return kNeutralDirection;
    // La tangente d'un bord est un axe, pas un vecteur orienté
    const float lx = static_cast<float>(dx) / len, ly = static_cast<float>(dy) / len;
    const float dp = std::clamp(std::abs(tp[0] * lx + tp[1] * ly), 0.0f, 1.0f);
    const float dq = std::clamp(std::abs(lx * tq[0] + ly * tq[1]), 0.0f, 1.0f);
    return 2.0f / (3.0f * std::numbers::pi_v<float>) * (std::acos(dp) + std::acos(dq));
}

} // namespace

MagneticSettings MagneticSettings::clamped() const
{
    MagneticSettings d;
    MagneticSettings s;
    s.width = std::isfinite(width) ? std::clamp(width, 1.0, 256.0) : d.width;
    s.contrast = std::isfinite(contrast) ? std::clamp(contrast, 0.01f, 1.0f) : d.contrast;
    return s;
}

// Caractéristiques des bords d'une zone
struct EdgeTracer::Field {
    Rect area;
    int w = 0;
    std::vector<float> strength;            // force : gradient de Sobel de la couche la plus raide (marche de h → h)
    std::vector<std::array<float, 2>> grad; // gradient unitaire de cette couche
    std::vector<uint8_t> ridge;             // le plus fort à travers son bord
    std::vector<std::array<float, 2>> offset; // du centre du pixel au centre sous-pixel du bord

    int index(int x, int y) const { return area.contains(x, y) ? (y - area.y) * w + (x - area.x) : -1; }
    Point2 point(int i, int x, int y, float contrast) const
    {
        const bool onEdge = ridge[static_cast<size_t>(i)] && strength[static_cast<size_t>(i)] >= contrast;
        const auto o = onEdge ? offset[static_cast<size_t>(i)] : std::array<float, 2>{0, 0};
        return {x + 0.5 + o[0], y + 0.5 + o[1]};
    }
    Point2 pointAt(int i, float contrast) const { return point(i, i % w + area.x, i / w + area.y, contrast); }
};

size_t EdgeTracer::cachedPixels() const
{
    size_t n = 0;
    for (const auto& [k, v] : blocks_) n += v.size();
    return n;
}

Point2 EdgeTracer::clampPoint(Point2 p) const
{
    return {std::clamp(p.first, static_cast<double>(bounds_.x), static_cast<double>(bounds_.right())),
            std::clamp(p.second, static_cast<double>(bounds_.y), static_cast<double>(bounds_.bottom()))};
}

std::pair<int, int> EdgeTracer::pixel(Point2 p) const
{
    const auto c = [](double v, int lo, int hi) { return std::isfinite(v) ? std::clamp(static_cast<int>(std::floor(v)), lo, std::max(hi - 1, lo)) : lo; };
    return {c(p.first, bounds_.x, bounds_.right()), c(p.second, bounds_.y, bounds_.bottom())};
}

std::vector<Rgba8> EdgeTracer::pixels(Rect r)
{
    std::vector<Rgba8> out(static_cast<size_t>(std::max(r.w, 0)) * static_cast<size_t>(std::max(r.h, 0)));
    if (r.empty()) return out;
    if (blocks_.size() > kMaxBlocks) blocks_.clear();
    const auto floorDiv = [](int a) { return a >= 0 ? a / kBlock : -((-a + kBlock - 1) / kBlock); };
    for (int by = floorDiv(r.y); by <= floorDiv(r.bottom() - 1); ++by) {
        for (int bx = floorDiv(r.x); bx <= floorDiv(r.right() - 1); ++bx) {
            const Rect br = Rect{bx * kBlock, by * kBlock, kBlock, kBlock}.intersected(bounds_);
            if (br.empty()) continue;
            auto it = blocks_.find({bx, by});
            if (it == blocks_.end()) {
                std::vector<Rgba8> v;
                fetch_(br, v);
                if (v.size() != static_cast<size_t>(br.w) * static_cast<size_t>(br.h)) v.assign(static_cast<size_t>(br.w) * static_cast<size_t>(br.h), Rgba8{0, 0, 0, 0});
                it = blocks_.emplace(std::pair{bx, by}, std::move(v)).first;
            }
            const Rect ov = br.intersected(r);
            for (int y = ov.y; y < ov.bottom(); ++y) {
                const size_t src = static_cast<size_t>(y - br.y) * static_cast<size_t>(br.w) + static_cast<size_t>(ov.x - br.x);
                const size_t dst = static_cast<size_t>(y - r.y) * static_cast<size_t>(r.w) + static_cast<size_t>(ov.x - r.x);
                std::memcpy(&out[dst], &it->second[src], static_cast<size_t>(ov.w) * sizeof(Rgba8));
            }
        }
    }
    return out;
}

EdgeTracer::Field EdgeTracer::field(Rect area)
{
    // Sobel lit un anneau au-delà du gradient, la suppression des non-maxima un au-delà de la zone
    const Rect ext = inflate(area, 2).intersected(bounds_);
    const std::vector<Rgba8> px = pixels(ext);
    const int ew = ext.w, eh = ext.h;
    // Couches prémultipliées : une forme opaque sur la transparence a un bord, deux transparents n'en ont pas
    std::vector<std::array<float, 4>> ch(px.size());
    for (size_t i = 0; i < px.size(); ++i) ch[i] = {px[i].r / 255.0f, px[i].g / 255.0f, px[i].b / 255.0f, px[i].a / 255.0f};
    const auto at = [&](int x, int y) -> const std::array<float, 4>& {
        const int cx = std::clamp(x - ext.x, 0, std::max(ew - 1, 0)), cy = std::clamp(y - ext.y, 0, std::max(eh - 1, 0));
        return ch[static_cast<size_t>(cy) * static_cast<size_t>(ew) + static_cast<size_t>(cx)];
    };
    const Rect g1 = inflate(area, 1).intersected(ext);
    const int gw = g1.w;
    std::vector<float> st(static_cast<size_t>(gw) * static_cast<size_t>(std::max(g1.h, 0)), 0.0f);
    std::vector<std::array<float, 2>> gd(st.size(), {0, 0});
    for (int y = g1.y; y < g1.bottom(); ++y) {
        for (int x = g1.x; x < g1.right(); ++x) {
            const auto &nw = at(x - 1, y - 1), &n = at(x, y - 1), &ne = at(x + 1, y - 1);
            const auto &wv = at(x - 1, y), &e = at(x + 1, y);
            const auto &sw = at(x - 1, y + 1), &s = at(x, y + 1), &se = at(x + 1, y + 1);
            float best = 0, bx = 0, by = 0;
            for (int c = 0; c < 4; ++c) {
                const float gx = (ne[c] + 2 * e[c] + se[c]) - (nw[c] + 2 * wv[c] + sw[c]);
                const float gy = (sw[c] + 2 * s[c] + se[c]) - (nw[c] + 2 * n[c] + ne[c]);
                const float m2 = gx * gx + gy * gy;
                if (m2 > best) {
                    best = m2;
                    bx = gx;
                    by = gy;
                }
            }
            const float mag = std::sqrt(best);
            const size_t i = static_cast<size_t>(y - g1.y) * static_cast<size_t>(gw) + static_cast<size_t>(x - g1.x);
            st[i] = std::min(mag / 4.0f, 1.0f);
            gd[i] = mag > 1e-6f ? std::array<float, 2>{bx / mag, by / mag} : std::array<float, 2>{0, 0};
        }
    }
    const auto sAt = [&](int x, int y) { return g1.contains(x, y) ? st[static_cast<size_t>(y - g1.y) * static_cast<size_t>(gw) + static_cast<size_t>(x - g1.x)] : 0.0f; };
    Field f;
    f.area = area;
    f.w = area.w;
    const size_t n = static_cast<size_t>(std::max(area.w, 0)) * static_cast<size_t>(std::max(area.h, 0));
    f.strength.assign(n, 0.0f);
    f.grad.assign(n, {0, 0});
    f.ridge.assign(n, 0);
    f.offset.assign(n, {0, 0});
    for (int y = area.y; y < area.bottom(); ++y) {
        for (int x = area.x; x < area.right(); ++x) {
            const float s0 = sAt(x, y);
            const std::array<float, 2> g = g1.contains(x, y) ? gd[static_cast<size_t>(y - g1.y) * static_cast<size_t>(gw) + static_cast<size_t>(x - g1.x)] : std::array<float, 2>{0, 0};
            const size_t i = static_cast<size_t>(y - area.y) * static_cast<size_t>(f.w) + static_cast<size_t>(x - area.x);
            f.strength[i] = s0;
            f.grad[i] = g;
            if (g[0] == 0 && g[1] == 0) continue;
            // Voisins à travers le bord : le gradient arrondi à l'une des 8 directions
            const auto q = [](float v, float o) { return std::abs(v) >= 0.4142f * std::abs(o) ? (v > 0 ? 1 : v < 0 ? -1 : 0) : 0; };
            const int dx = q(g[0], g[1]), dy = q(g[1], g[0]);
            const float sm = sAt(x - dx, y - dy), sp = sAt(x + dx, y + dy);
            if (s0 > 0 && s0 >= sm && s0 >= sp) {
                f.ridge[i] = 1;
                // Sommet de la parabole par les trois forces
                const float denom = sm - 2 * s0 + sp;
                const float t = denom < -1e-6f ? std::clamp(0.5f * (sm - sp) / denom, -0.5f, 0.5f) : 0.0f;
                f.offset[i] = {t * static_cast<float>(dx), t * static_cast<float>(dy)};
            }
        }
    }
    return f;
}

Point2 EdgeTracer::snap(Point2 p, MagneticSettings s)
{
    s = s.clamped();
    if (bounds_.empty() || !std::isfinite(p.first) || !std::isfinite(p.second)) return p;
    p = clampPoint(p);
    const double r = s.width;
    const auto [px, py] = pixel(p);
    const int ri = static_cast<int>(std::ceil(r)) + 1;
    const Rect area = Rect{px - ri, py - ri, 2 * ri + 1, 2 * ri + 1}.intersected(bounds_);
    const Field f = field(area);
    bool found = false;
    float bestScore = 0;
    Point2 best = p;
    for (int y = area.y; y < area.bottom(); ++y) {
        for (int x = area.x; x < area.right(); ++x) {
            const int i = f.index(x, y);
            const float strength = f.strength[static_cast<size_t>(i)];
            if (strength < s.contrast || !f.ridge[static_cast<size_t>(i)]) continue;
            const double d = dist({x + 0.5, y + 0.5}, p);
            if (d > r) continue;
            // Le bord le plus fort, un peu en faveur du plus proche
            const float score = strength * (1.0f - 0.25f * static_cast<float>(d / r));
            if (!found || score > bestScore) {
                found = true;
                bestScore = score;
                best = f.point(i, x, y, s.contrast);
            }
        }
    }
    return best;
}

std::vector<Point2> EdgeTracer::trace(Point2 from, Point2 to, const std::vector<Point2>& guide, MagneticSettings s)
{
    s = s.clamped();
    if (bounds_.empty()) return {};
    from = clampPoint(from);
    to = clampPoint(to);
    std::vector<Point2> g{from};
    for (const Point2& q : guide)
        if (std::isfinite(q.first) && std::isfinite(q.second)) g.push_back(clampPoint(q));
    g.push_back(to);
    g = simplifyPolyline(g, 0.5); // un trajet grossier suffit au couloir
    if (polylineLength(g) > kMaxGuide) return g;
    const auto pieces = split(g, kPiece);
    std::vector<Point2> out{from};
    Point2 cur = from;
    for (size_t k = 0; k < pieces.size(); ++k) {
        const Point2 target = k + 1 == pieces.size() ? to : snap(pieces[k].back(), s);
        const std::vector<Point2> part = tracePiece(cur, target, pieces[k], s);
        out.insert(out.end(), part.begin() + std::min<ptrdiff_t>(1, static_cast<ptrdiff_t>(part.size())), part.end());
        cur = target;
    }
    // À un demi-pixel près : retire l'escalier des pas de pixel, garde la courbe d'un bord
    return simplifyPolyline(out, 0.5);
}

std::vector<Point2> EdgeTracer::tracePiece(Point2 a, Point2 b, const std::vector<Point2>& guide, MagneticSettings s)
{
    const double rad = s.width + 1.5;
    const auto [ax, ay] = pixel(a);
    const auto [bx, by] = pixel(b);
    Rect box{std::min(ax, bx), std::min(ay, by), std::abs(ax - bx) + 1, std::abs(ay - by) + 1};
    for (const Point2& q : guide) {
        const auto [x, y] = pixel(q);
        box = box.united({x, y, 1, 1});
    }
    const Rect area = inflate(box, static_cast<int>(std::ceil(rad)) + 1).intersected(bounds_);
    const Field f = field(area);
    const int w = f.w, h = area.h;
    const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
    // Couloir : distance au carré de chaque centre de pixel au trajet, infinie au-delà de rad
    std::vector<float> near(n, kInf);
    const double r2 = rad * rad;
    std::vector<Point2> segs = guide.size() == 1 ? std::vector<Point2>{guide[0], guide[0]} : guide;
    for (size_t k = 1; k < segs.size(); ++k) {
        const Point2 p0 = segs[k - 1], p1 = segs[k];
        const int x0 = static_cast<int>(std::floor(std::min(p0.first, p1.first) - rad)), y0 = static_cast<int>(std::floor(std::min(p0.second, p1.second) - rad));
        const int x1 = static_cast<int>(std::ceil(std::max(p0.first, p1.first) + rad)) + 1, y1 = static_cast<int>(std::ceil(std::max(p0.second, p1.second) + rad)) + 1;
        const Rect r = Rect{x0, y0, x1 - x0, y1 - y0}.intersected(area);
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x) {
                const double d2 = dist2Segment({x + 0.5, y + 0.5}, p0, p1);
                if (d2 <= r2) {
                    float& v = near[static_cast<size_t>(y - area.y) * static_cast<size_t>(w) + static_cast<size_t>(x - area.x)];
                    v = std::min(v, static_cast<float>(d2));
                }
            }
    }
    const int start = f.index(ax, ay), goal = f.index(bx, by);
    if (start < 0 || goal < 0) return {a, b};
    near[static_cast<size_t>(start)] = 0;
    near[static_cast<size_t>(goal)] = 0;

    // Coût d'entrée de chaque pixel, par pixel de longueur, et tangente de son bord
    const float rad2 = static_cast<float>(r2);
    std::vector<float> node(n, kInf);
    std::vector<std::array<float, 2>> tangent(n, {0, 0});
    for (size_t i = 0; i < n; ++i) {
        if (!std::isfinite(near[i])) continue;
        const float st = f.strength[i];
        const bool onEdge = st >= s.contrast && f.ridge[i];
        // Pas d'attrait sous le contraste, plein attrait à deux fois le contraste, un peu plus pour les bords plus forts
        const float good = std::clamp((st - s.contrast) / std::max(s.contrast, 0.02f), 0.0f, 1.0f) * (0.6f + 0.4f * std::min(st, 1.0f));
        const float pull = std::min(std::sqrt(near[i] / std::max(rad2, 1.0f)), 1.0f);
        node[i] = kCentre * (onEdge ? 0.0f : 1.0f) + kStrength * (1.0f - good) + kLength + kGuide * pull;
        if (st >= 0.5f * s.contrast) tangent[i] = {f.grad[i][1], -f.grad[i][0]};
    }
    std::vector<float> distance(n, kInf);
    std::vector<uint8_t> from(n, 255);
    distance[static_cast<size_t>(start)] = 0;
    using Item = std::pair<float, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<>> heap;
    heap.push({0.0f, start});
    while (!heap.empty()) {
        const auto [d, i] = heap.top();
        heap.pop();
        if (d > distance[static_cast<size_t>(i)]) continue;
        if (i == goal) break;
        const int x = i % w, y = i / w;
        const auto& tp = tangent[static_cast<size_t>(i)];
        for (int k = 0; k < 8; ++k) {
            const int nx = x + kDirs[k][0], ny = y + kDirs[k][1];
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
            const size_t j = static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx);
            const float cost = node[j];
            if (!std::isfinite(cost)) continue;
            const float len = kDirs[k][0] != 0 && kDirs[k][1] != 0 ? std::numbers::sqrt2_v<float> : 1.0f;
            const float nd = d + cost * len + kDirection * directionCost(tp.data(), tangent[j].data(), kDirs[k][0], kDirs[k][1], len);
            if (nd < distance[j]) {
                distance[j] = nd;
                from[j] = static_cast<uint8_t>(k);
                heap.push({nd, static_cast<int>(j)});
            }
        }
    }
    if (!std::isfinite(distance[static_cast<size_t>(goal)])) return {a, b};
    std::vector<int> cells{goal};
    int cur = goal;
    while (cur != start && cells.size() <= n) {
        const uint8_t k = from[static_cast<size_t>(cur)];
        if (k > 7) return {a, b};
        const int x = cur % w - kDirs[k][0], y = cur / w - kDirs[k][1];
        if (x < 0 || y < 0) return {a, b};
        cur = y * w + x;
        cells.push_back(cur);
    }
    std::reverse(cells.begin(), cells.end());
    std::vector<Point2> pts;
    pts.reserve(cells.size());
    for (int i : cells) pts.push_back(f.pointAt(i, s.contrast));
    if (pts.size() < 2) return {a, b};
    pts.front() = a;
    pts.back() = b;
    return pts;
}

std::vector<Point2> simplifyPolyline(const std::vector<Point2>& p, double tol)
{
    const size_t n = p.size();
    if (n < 3) return p;
    std::vector<uint8_t> keep(n, 0);
    keep[0] = keep[n - 1] = 1;
    const double tol2 = tol * tol;
    std::vector<std::pair<size_t, size_t>> stack{{0, n - 1}};
    while (!stack.empty()) {
        const auto [a, b] = stack.back();
        stack.pop_back();
        if (b <= a + 1) continue;
        double far = 0;
        size_t at = a;
        for (size_t k = a + 1; k < b; ++k) {
            const double d2 = dist2Segment(p[k], p[a], p[b]);
            if (d2 > far) {
                far = d2;
                at = k;
            }
        }
        if (far > tol2) {
            keep[at] = 1;
            stack.push_back({a, at});
            stack.push_back({at, b});
        }
    }
    std::vector<Point2> out;
    for (size_t k = 0; k < n; ++k)
        if (keep[k]) out.push_back(p[k]);
    return out;
}

double polylineLength(const std::vector<Point2>& p)
{
    double l = 0;
    for (size_t k = 1; k < p.size(); ++k) l += dist(p[k - 1], p[k]);
    return l;
}


// La pression n'agit que sur la largeur de recherche, jamais sur celle affichée dans la barre.
MagneticSettings MagneticSettings::withPressure(double pressure) const
{
    auto s = clamped();
    if (std::isfinite(pressure)) s.width = 1.0 + (s.width - 1.0) * (1.0 - std::clamp(pressure, 0.0, 1.0));
    return s;
}

MagneticOutline::MagneticOutline(EdgeTracer tracer, Point2 start, MagneticSettings search)
    : tracer_(std::move(tracer)), start_(start), pointer_(start), fixed_{tracer_.snap(start, search)}, trail_{start}
{
}

double MagneticOutline::spacing(int frequency, double zoom)
{
    return (8.0 + (100 - std::clamp(frequency, 0, 100)) * 0.9) / std::max(zoom, 0.01);
}

void MagneticOutline::addPoint(Point2 p)
{
    if (dist(fixed_.back(), p) > 1e-9) {
        fixed_.push_back(p);
        anchors_.push_back(fixed_.size() - 1);
    }
    trail_ = {p};
}

void MagneticOutline::fasten()
{
    const size_t before = fixed_.size();
    for (size_t i = 1; i < live_.size(); ++i)
        if (dist(fixed_.back(), live_[i]) > 1e-9) fixed_.push_back(live_[i]);
    if (fixed_.size() > before) anchors_.push_back(fixed_.size() - 1);
    live_.clear();
    trail_ = {fixed_.back()};
}

void MagneticOutline::endFreehand()
{
    if (freehand_ && anchors_.back() + 1 < fixed_.size()) anchors_.push_back(fixed_.size() - 1);
    freehand_ = false;
}

void MagneticOutline::press(Point2 p, bool alt, MagneticSettings search)
{
    down_ = true;
    pointer_ = p;
    altPress_ = alt;
    if (alt) {
        addPoint(p);
        live_.clear();
        freehand_ = true;
        straight_ = false;
    } else {
        if (straight_) live_ = {fixed_.back(), p};
        else follow(p, search, 0);
        straight_ = false;
        fasten();
    }
}

void MagneticOutline::altChanged(bool alt)
{
    if (!down_) return;
    if (alt) {
        fasten();
        addPoint(pointer_);
        freehand_ = true;
    } else {
        endFreehand();
        live_.clear();
        trail_ = {fixed_.back()};
    }
}

void MagneticOutline::release(bool alt, Point2 p)
{
    if (!down_) return;
    down_ = false;
    const bool straight = freehand_ && altPress_ && alt;
    endFreehand();
    if (straight) {
        straight_ = true;
        pointer_ = p;
        live_ = {fixed_.back(), p};
        trail_ = {p};
    }
}

// Fixer le segment exactement à la distance voulue, y compris au milieu d'un pas de pixel.
// Le dernier pixel reste mobile pour que le pointeur puisse repartir dans l'autre sens.
void MagneticOutline::follow(Point2 p, MagneticSettings search, double interval)
{
    const double gap = std::clamp(search.width / 4.0, 1.0, 8.0);
    if (trail_.size() >= 2 && dist(trail_[trail_.size() - 2], p) < gap) trail_.back() = p;
    else trail_.push_back(p);
    const auto target = tracer_.snap(p, search);
    for (int pass = 0; pass < 64; ++pass) {
        live_ = tracer_.trace(fixed_.back(), target, trail_, search);
        if (live_.empty()) live_ = {fixed_.back(), target};
        if (interval <= 0 || polylineLength(live_) < interval + 1) return;
        double left = interval;
        size_t k = 1;
        for (; k < live_.size(); ++k) {
            const double step = dist(live_[k - 1], live_[k]);
            if (step >= left && step > 0) {
                const auto [ax, ay] = live_[k - 1];
                const auto [bx, by] = live_[k];
                const Point2 cut{std::lerp(ax, bx, left / step), std::lerp(ay, by, left / step)};
                fixed_.insert(fixed_.end(), live_.begin() + 1, live_.begin() + static_cast<ptrdiff_t>(k));
                fixed_.push_back(cut);
                anchors_.push_back(fixed_.size() - 1);
                const auto nearest = std::ranges::min_element(trail_, {}, [cut](Point2 q) { return dist(q, cut); });
                trail_.erase(trail_.begin(), nearest);
                trail_.front() = cut;
                break;
            }
            left -= step;
        }
        if (k == live_.size()) return;
    }
    live_.clear();
}

void MagneticOutline::move(Point2 p, MagneticSettings search, double interval)
{
    const bool advance = pointer_ != p;
    pointer_ = p;
    if (freehand_ || straight_) {
        if (freehand_) {
            if (dist(fixed_.back(), p) >= 0.5) fixed_.push_back(p);
        } else live_ = {fixed_.back(), p};
        trail_ = {p};
        return;
    }
    // Une souris rapide peut franchir plusieurs ancres entre deux événements.
    const auto from = trail_.back();
    const double step = std::max(interval / 2, 1.0);
    const int steps = static_cast<int>(std::clamp(std::ceil(dist(from, p) / step), 1.0, 256.0));
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / steps;
        follow({std::lerp(from.first, p.first, t), std::lerp(from.second, p.second, t)}, search, advance ? interval : 0);
    }
}

bool MagneticOutline::retract(MagneticSettings search)
{
    endFreehand();
    if (anchors_.size() <= 1) return false;
    anchors_.pop_back();
    fixed_.resize(anchors_.back() + 1);
    live_.clear();
    const auto p = trail_.back();
    if (straight_) live_ = {fixed_.back(), p};
    else {
        trail_ = {fixed_.back()};
        follow(p, search, 0);
    }
    return true;
}

std::vector<Point2> MagneticOutline::close(bool straight, MagneticSettings search)
{
    endFreehand();
    fasten();
    if (!straight) {
        const auto back = tracer_.trace(fixed_.back(), fixed_.front(), {}, search);
        if (back.size() > 2) fixed_.insert(fixed_.end(), back.begin() + 1, back.end() - 1);
    }
    return std::move(fixed_);
}

} // namespace img

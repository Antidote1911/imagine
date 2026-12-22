#include "psdtextpath.h"

#include <algorithm>
#include <cmath>

namespace img::psd {

namespace {

using E = EngineValue;

constexpr size_t kMaxSegments = 4096;
constexpr double kSame = 1e-3; // pixels : Photoshop recopie la fin d'un segment au début du suivant

bool same(PathPoint a, PathPoint b) { return std::hypot(a.x - b.x, a.y - b.y) <= kSame; }

size_t segmentsOf(const Subpath& s) { return s.knots.size() < 2 ? 0 : s.knots.size() - (s.closed ? 0 : 1); }

// Longueurs le long des segments, mesurées comme PathFrame, pour passer des longueurs aux segments et inversement
struct Measure {
    std::vector<std::vector<double>> segments; // longueurs cumulées aux pas égaux du paramètre
    std::vector<double> at{0};                 // longueur au début de chaque segment, puis le total
    explicit Measure(const Subpath& s)
    {
        for (size_t i = 0; i < segmentsOf(s); ++i) {
            const Knot &a = s.knots[i], &b = s.knots[(i + 1) % s.knots.size()];
            const double poly = std::hypot(a.out.x - a.anchor.x, a.out.y - a.anchor.y) + std::hypot(b.in.x - a.out.x, b.in.y - a.out.y) + std::hypot(b.anchor.x - b.in.x, b.anchor.y - b.in.y);
            const int n = static_cast<int>(std::clamp(std::ceil(poly / 2), 4.0, 128.0));
            std::vector<double> sums{0};
            PathPoint last = a.anchor;
            for (int k = 1; k <= n; ++k) {
                const PathPoint p = segmentPoint(s, i, static_cast<double>(k) / n);
                sums.push_back(sums.back() + std::hypot(p.x - last.x, p.y - last.y));
                last = p;
            }
            at.push_back(at.back() + sums.back());
            segments.push_back(std::move(sums));
        }
    }
    double count() const { return static_cast<double>(segments.size()); }
    double length() const { return at.back(); }
    double arc(double position) const
    {
        const double p = std::clamp(position, 0.0, count());
        const size_t i = std::min(static_cast<size_t>(p), segments.size() - 1);
        const auto& sums = segments[i];
        const double steps = static_cast<double>(sums.size() - 1), u = std::clamp((p - static_cast<double>(i)) * steps, 0.0, steps);
        const size_t k = std::min(static_cast<size_t>(u), sums.size() - 2);
        return at[i] + sums[k] + (sums[k + 1] - sums[k]) * (u - static_cast<double>(k));
    }
    double position(double s) const
    {
        s = std::clamp(s, 0.0, length());
        size_t i = 0;
        while (i + 1 < segments.size() && s > at[i + 1]) ++i;
        const auto& sums = segments[i];
        const double left = s - at[i];
        size_t k = 0;
        while (k + 2 < sums.size() && left > sums[k + 1]) ++k;
        const double span = sums[k + 1] - sums[k], f = span > 0 ? std::clamp((left - sums[k]) / span, 0.0, 1.0) : 0;
        return static_cast<double>(i) + (static_cast<double>(k) + f) / static_cast<double>(sums.size() - 1);
    }
};

// Les segments du cadre, dans l'espace du texte et l'ordre du fichier
std::optional<Subpath> pathOf(const E& frame)
{
    const E* list = frame.path({"1", "0"});
    if (!list || !list->list()) return std::nullopt;
    const auto& raw = *list->list();
    if (raw.empty() || raw.size() % 8 || raw.size() / 8 > kMaxSegments) return std::nullopt;
    std::array<double, 6> m{1, 0, 0, 1, 0, 0};
    if (const E* v = frame.path({"2", "2"})) {
        if (!v->list() || v->list()->size() != 6) return std::nullopt;
        for (size_t i = 0; i < 6; ++i) {
            const auto n = (*v->list())[i].number();
            if (!n) return std::nullopt;
            m[i] = *n;
        }
        const double det = m[0] * m[3] - m[1] * m[2];
        if (!std::isfinite(det) || std::abs(det) <= 1e-12) return std::nullopt;
    }
    std::vector<PathPoint> p;
    for (size_t i = 0; i < raw.size(); i += 2) {
        const auto x = raw[i].number(), y = raw[i + 1].number();
        if (!x || !y) return std::nullopt;
        p.push_back({m[0] * *x + m[2] * *y + m[4], m[1] * *x + m[3] * *y + m[5]});
        if (!std::isfinite(p.back().x) || !std::isfinite(p.back().y)) return std::nullopt;
    }
    for (size_t i = 4; i < p.size(); i += 4)
        if (!same(p[i - 1], p[i])) return std::nullopt; // plusieurs morceaux
    if (std::all_of(p.begin(), p.end(), [&](PathPoint q) { return std::abs(q.x - p[0].x) <= kSame && std::abs(q.y - p[0].y) <= kSame; })) return std::nullopt;
    Subpath s;
    s.closed = same(p.back(), p.front());
    const auto add = [&s](PathPoint in, PathPoint anchor, PathPoint out) {
        const double ax = in.x - anchor.x, ay = in.y - anchor.y, bx = out.x - anchor.x, by = out.y - anchor.y, a = std::hypot(ax, ay), b = std::hypot(bx, by);
        s.knots.push_back({anchor, in, out, a > kSame && b > kSame && std::abs(ax * by - ay * bx) <= 1e-3 * a * b && ax * bx + ay * by < 0});
    };
    for (size_t i = 0; i < p.size(); i += 4) add(i ? p[i - 2] : s.closed ? p[p.size() - 2] : p[0], p[i], p[i + 1]);
    if (!s.closed) add(p[p.size() - 2], p.back(), p.back());
    return s;
}

Subpath reversed(Subpath s)
{
    std::reverse(s.knots.begin(), s.knots.end());
    for (Knot& k : s.knots) std::swap(k.in, k.out);
    if (s.closed) std::rotate(s.knots.begin(), s.knots.end() - 1, s.knots.end()); // le premier point le reste
    return s;
}

// Un tracé fermé qui commence à la longueur s
Subpath startingAt(Subpath path, double s)
{
    const Measure m(path);
    if (s = std::fmod(s, m.length()); s < 0) s += m.length();
    if (s <= kSame || s >= m.length() - kSame) return path;
    const double at = m.position(s);
    size_t k = std::min(static_cast<size_t>(at), segmentsOf(path) - 1);
    const double t = at - static_cast<double>(k);
    if (t > 1 - 1e-9) k = (k + 1) % path.knots.size();
    else if (t > 1e-9) k = insertKnot(path, k, t);
    std::rotate(path.knots.begin(), path.knots.begin() + static_cast<std::ptrdiff_t>(k), path.knots.end());
    return path;
}

bool sameShape(const TextShape& a, const TextShape& b)
{
    const Subpath &p = a.path.subpaths.front(), &q = b.path.subpaths.front();
    const auto close = [](double x, double y) { return std::abs(x - y) <= 1e-2; };
    if (a.flip != b.flip || p.closed != q.closed || p.knots.size() != q.knots.size() || !close(a.start, b.start) || a.end.has_value() != b.end.has_value() || (a.end && !close(*a.end, *b.end)))
        return false;
    for (size_t i = 0; i < p.knots.size(); ++i)
        if (!same(p.knots[i].anchor, q.knots[i].anchor) || !same(p.knots[i].in, q.knots[i].in) || !same(p.knots[i].out, q.knots[i].out)) return false;
    return true;
}

E numbers(std::initializer_list<double> v)
{
    std::vector<E> l;
    for (double x : v) l.push_back(E::of(x));
    return E::list(std::move(l));
}

} // namespace

std::optional<TextShape> readTextPath(const E& frame)
{
    const E* kind = frame.path({"2", "0"});
    if (!kind || kind->whole() != 2) return std::nullopt;
    auto path = pathOf(frame);
    if (!path) return std::nullopt;
    const Measure m(*path);
    const double count = m.count(), length = m.length();
    if (!(length > 1e-6)) return std::nullopt;
    std::array<std::optional<double>, 2> range;
    if (const E* v = frame.path({"2", "6"}); v && v->list())
        for (size_t i = 0; i < std::min<size_t>(2, v->list()->size()); ++i)
            if (const auto n = (*v->list())[i].number(); n && *n >= 0 && *n <= count) range[i] = n;
    TextShape s;
    const E* flip = frame.path({"2", "11", "0"});
    s.flip = flip && flip->flag().value_or(false);
    double start, end;
    if (path->closed && !range[0] && !range[1]) {
        std::rotate(path->knots.begin(), path->knots.end() - 1, path->knots.end()); // un tour, depuis le dernier ancrage
        start = 0;
        end = length;
    } else {
        start = m.arc(range[0].value_or(path->closed ? count - 1 : 0));
        end = path->closed ? start + length : length;
        if (range[1]) {
            end = m.arc(*range[1]);
            if (!path->closed) end = std::max(end, start);
            else if (std::abs(end - start) <= kSame) end = start; // vide, pas un tour
            else if (end < start) end += length;                 // par-dessus le départ
        }
    }
    if (s.flip) { // la même place, mesurée depuis l'autre bout
        double from = length - end;
        if (path->closed) from = std::fmod(std::fmod(from, length) + length, length);
        else from = std::max(from, 0.0);
        end = from + (end - start);
        start = from;
    }
    s.start = start;
    if (range[1]) s.end = end;
    s.path.subpaths.push_back(std::move(*path));
    return s;
}

void writeTextPath(E& entry, const TextShape& shape)
{
    if (shape.path.subpaths.empty() || segmentsOf(shape.path.subpaths.front()) == 0) return;
    Subpath path = shape.flip ? reversed(shape.path.subpaths.front()) : shape.path.subpaths.front();
    double from = -1, to = -1;
    bool rotate = false;
    if (path.closed) {
        path = startingAt(std::move(path), shape.start);
        const Measure m(path);
        rotate = !shape.end;
        if (shape.end) {
            const double span = std::max(0.0, *shape.end - shape.start);
            from = 0;
            to = span >= m.length() - kSame ? m.count() : m.position(span); // un tour : la fin sur le départ
        }
    } else {
        const Measure m(path);
        const double start = std::clamp(shape.start, 0.0, m.length());
        if (shape.end || start > kSame) from = m.position(start);
        if (shape.end) to = m.position(std::clamp(*shape.end, start, m.length()));
    }
    if (rotate) std::rotate(path.knots.begin(), path.knots.begin() + 1, path.knots.end()); // Photoshop part du dernier ancrage
    std::vector<E> list;
    for (size_t i = 0; i < segmentsOf(path); ++i) {
        const Knot &a = path.knots[i], &b = path.knots[(i + 1) % path.knots.size()];
        for (const PathPoint& p : {a.anchor, a.out, b.in, b.anchor}) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
            list.push_back(E::of(p.x));
            list.push_back(E::of(p.y));
        }
    }
    const E fresh = E::dict({{"1", E::dict({{"0", E::list(list)}})}, {"2", E::dict({{"0", E::of(2)}, {"6", numbers({from, to})}})}});
    const E* old = entry.get("0");
    const E* kind = old ? old->path({"2", "0"}) : nullptr;
    const bool wasPath = kind && kind->whole() == 2;
    if (wasPath)
        if (const auto a = readTextPath(*old), b = readTextPath(fresh); a && (sameShape(*a, shape) || (b && sameShape(*a, *b)))) return;
    E frame = wasPath ? *old : E::dict(); // les autres clés d'un cadre sur tracé restent
    const E* data = frame.get("2");
    E d = data && data->isDict() ? *data : E::dict();
    d.set("0", E::of(2));
    d.set("2", numbers({1, 0, 0, 1, 0, 0}));
    d.set("6", numbers({from, to}));
    if (E* more = d.get("11"); more && more->isDict()) more->set("0", E::of(false));
    frame.set("1", E::dict({{"0", E::list(std::move(list))}}));
    frame.set("2", std::move(d));
    entry = E::dict({{"0", std::move(frame)}});
}

} // namespace img::psd

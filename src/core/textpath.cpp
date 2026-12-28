#include "textpath.h"

#include "translate.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace img {

namespace {

constexpr size_t kMaxSegments = 4096;                       // un tracé démesuré n'est suivi que jusque-là
constexpr size_t kMaxAreaKnots = 4096, kMaxAreaParts = 4096;
constexpr int kCurvePieces = 16, kMaxRowSteps = 1024;
constexpr double kMaxCoord = 1e7;

bool finite(PathPoint p) { return std::isfinite(p.x) && std::isfinite(p.y); }

// Reste toujours positif
double wrap(double v, double length)
{
    const double r = std::fmod(v, length);
    return r < 0 ? r + length : r;
}

size_t segmentCount(const Subpath& s) { return s.knots.size() < 2 ? 0 : s.knots.size() - (s.closed ? 0 : 1); }

} // namespace

std::optional<PathFrame> PathFrame::make(const Subpath& path, double start, std::optional<double> end, bool flip)
{
    if (!std::isfinite(start)) return std::nullopt;
    PathFrame f;
    for (size_t i = 0; i < std::min(segmentCount(path), kMaxSegments); ++i) {
        const Knot &a = path.knots[i], &b = path.knots[(i + 1) % path.knots.size()];
        if (!finite(a.anchor) || !finite(a.out) || !finite(b.in) || !finite(b.anchor)) return std::nullopt;
        const double poly = std::hypot(a.out.x - a.anchor.x, a.out.y - a.anchor.y) + std::hypot(b.in.x - a.out.x, b.in.y - a.out.y) +
                            std::hypot(b.anchor.x - b.in.x, b.anchor.y - b.in.y);
        const int n = static_cast<int>(std::clamp(std::ceil(poly / 2), 4.0, 128.0));
        if (f.points_.empty()) f.points_.push_back(a.anchor);
        for (int k = 1; k <= n; ++k) {
            const PathPoint p = segmentPoint(path, i, static_cast<double>(k) / n), &q = f.points_.back();
            if (std::abs(p.x - q.x) >= 1e-9 || std::abs(p.y - q.y) >= 1e-9) f.points_.push_back(p); // chaque morceau a un sens
        }
    }
    if (f.points_.size() < 2) return std::nullopt;
    if (flip) std::reverse(f.points_.begin(), f.points_.end());
    double sum = 0;
    f.cum_.push_back(0);
    for (size_t i = 1; i < f.points_.size(); ++i) f.cum_.push_back(sum += std::hypot(f.points_[i].x - f.points_[i - 1].x, f.points_[i].y - f.points_[i - 1].y));
    if (!std::isfinite(sum) || sum <= 1e-6) return std::nullopt;
    f.closed_ = path.closed;
    f.start_ = path.closed ? wrap(start, sum) : start;
    if (end) f.span_ = std::isfinite(*end) && *end >= start ? *end - start : 0;
    return f;
}

std::optional<PathFrame> PathFrame::of(const TextShape& shape)
{
    if (shape.area || shape.path.subpaths.empty()) return std::nullopt;
    return make(shape.path.subpaths.front(), shape.start, shape.end, shape.flip);
}

std::optional<double> PathFrame::range() const
{
    if (!span_) return std::nullopt;
    return std::min(*span_, closed_ ? length() : std::max(0.0, length() - start_));
}

std::pair<PathPoint, PathPoint> PathFrame::at(double s) const
{
    if (closed_) s = wrap(s, length());
    const size_t i = std::clamp<size_t>(static_cast<size_t>(std::lower_bound(cum_.begin(), cum_.end(), s) - cum_.begin()), 1, points_.size() - 1);
    const PathPoint &a = points_[i - 1], &b = points_[i];
    const double n = std::max(std::hypot(b.x - a.x, b.y - a.y), 1e-12);
    const PathPoint t{(b.x - a.x) / n, (b.y - a.y) / n};
    const double along = s - cum_[i - 1];
    return {{a.x + t.x * along, a.y + t.y * along}, t};
}

namespace {

// Point le plus proche du morceau ab : sa distance et sa longueur depuis a
std::pair<double, double> nearest(PathPoint a, PathPoint b, PathPoint p)
{
    const double dx = b.x - a.x, dy = b.y - a.y, n = dx * dx + dy * dy;
    const double t = n > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / n, 0.0, 1.0) : 0;
    return {std::hypot(a.x + dx * t - p.x, a.y + dy * t - p.y), std::sqrt(n) * t};
}

} // namespace

double PathFrame::project(PathPoint p) const
{
    double best = std::numeric_limits<double>::infinity(), arc = 0;
    for (size_t i = 1; i < points_.size(); ++i)
        if (const auto [d, s] = nearest(points_[i - 1], points_[i], p); d < best) {
            best = d;
            arc = cum_[i - 1] + s;
        }
    return arc;
}

double PathFrame::distance(PathPoint p) const
{
    double best = std::numeric_limits<double>::infinity();
    for (size_t i = 1; i < points_.size(); ++i) best = std::min(best, nearest(points_[i - 1], points_[i], p).first);
    return best;
}

double PathFrame::project(PathPoint p, double near) const
{
    // Les morceaux voisins presque aussi proches forment une branche. Le pointeur reste sur la sienne à un croisement,
    // et ne passe sur une autre que loin d'elle.
    const PathPoint from = at(near).first;
    const double away = std::hypot(p.x - from.x, p.y - from.y), limit = distance(p) + std::clamp(away * 0.5 + 0.5, 0.5, 4.0);
    struct Branch {
        size_t first, last;
        double distance, arc;
    };
    std::vector<Branch> branches;
    for (size_t i = 0; i + 1 < points_.size(); ++i) {
        const auto [d, s] = nearest(points_[i], points_[i + 1], p);
        if (d > limit) continue;
        const double arc = cum_[i] + s;
        if (branches.empty() || branches.back().last + 1 != i) {
            branches.push_back({i, i, d, arc});
            continue;
        }
        Branch& b = branches.back();
        b.last = i;
        if (d < b.distance) b.distance = d, b.arc = arc;
    }
    if (closed_ && branches.size() > 1 && branches.front().first == 0 && branches.back().last + 2 == points_.size()) { // de part et d'autre du départ
        const Branch last = branches.back();
        if (last.distance < branches.front().distance) {
            branches.pop_back();
            branches.front().distance = last.distance;
            branches.front().arc = last.arc;
        }
    }
    const auto jump = [&](double arc) {
        const double d = std::abs(arc - near);
        if (!closed_) return d;
        const double r = wrap(d, length());
        return std::min(r, length() - r);
    };
    const double reach = std::clamp(away * 2 + 2, 4.0, 24.0);
    const Branch *close = nullptr, *any = nullptr;
    for (const Branch& b : branches) {
        if (!any || jump(b.arc) < jump(any->arc)) any = &b;
        if (jump(b.arc) <= reach && (!close || b.distance < close->distance || (b.distance == close->distance && jump(b.arc) < jump(close->arc)))) close = &b;
    }
    return close ? close->arc : any ? any->arc : project(p);
}

void PathFrame::setLayout(double textStart, bool vertical)
{
    textStart_ = textStart;
    vertical_ = vertical;
}

void PathFrame::setLowerHalf(double first, double second, double textStart)
{
    if (closed_ && !vertical_ && std::isfinite(first) && std::isfinite(second) && second > first) lower_ = LowerHalf{(first + second) / 2, first - second, textStart};
}

// La place de la première ligne, reportée d'un demi-tour et lue à l'envers
double PathFrame::lowerArc(double x) const { return start_ + length() / 2 + (span_ ? std::min(*span_, length()) : 0) - x; }

std::pair<double, double> PathFrame::shown(double base) const
{
    if (!span_ && onLowerHalf(base)) return {lower_->textStart, lower_->textStart + length()};
    if (span_) return closed_ ? std::pair(0.0, std::min(*span_, length())) : std::pair(std::max(0.0, -start_), std::min(*span_, length() - start_));
    return closed_ ? std::pair(textStart_, textStart_ + length()) : std::pair(-start_, length() - start_); // un tour au plus
}

std::optional<std::array<double, 6>> PathFrame::place(double c, double base) const
{
    const auto [from, to] = shown(base);
    if (!std::isfinite(c) || (span_ && *span_ <= 0) || c < from || c > to || (closed_ && c >= from + length())) return std::nullopt;
    if (onLowerHalf(base)) {
        const auto [p, t] = at(lowerArc(c));
        return std::array{-t.x, -t.y, t.y, -t.x, p.x + t.x * c + t.y * lower_->shift, p.y + t.y * c - t.x * lower_->shift};
    }
    const auto [p, t] = at(start_ + c);
    const double x = p.x - t.x * c, y = p.y - t.y * c;
    if (vertical_) return std::array{t.y, -t.x, t.x, t.y, x, y};
    return std::array{t.x, t.y, -t.y, t.x, x, y};
}

PathPoint PathFrame::map(double x, double y, double base) const
{
    if (onLowerHalf(base)) {
        const auto [p, t] = at(lowerArc(x));
        const double off = y + lower_->shift;
        return {p.x + t.y * off, p.y - t.x * off};
    }
    const auto [p, t] = at(start_ + (vertical_ ? y : x));
    if (vertical_) return {p.x + t.y * x, p.y - t.x * x};
    return {p.x - t.y * y, p.y + t.x * y};
}

PathPoint PathFrame::unmap(PathPoint q, double textEnd) const
{
    const double s = project(q);
    const auto [p, t] = at(s);
    const double side = (q.x - p.x) * -t.y + (q.y - p.y) * t.x;
    double x = s - start_;
    const auto [from, to] = shown();
    const double lo = std::max(from, textStart_), hi = std::max(lo, std::min(to, textEnd));
    if (closed_) {
        // Dans le vide d'un tracé fermé, l'extrémité la plus proche du texte
        x = wrap(x - lo, length()) + lo;
        if (x > hi && lo + length() - x < x - hi) x = lo;
    }
    x = std::clamp(x, lo, hi);
    return vertical_ ? PathPoint{-side, x} : PathPoint{x, side};
}

std::optional<std::pair<size_t, double>> PathFrame::hitLine(PathPoint q, const std::vector<Line>& lines) const
{
    if (!lower_ || !finite(q)) return std::nullopt;
    const double arc = project(q), n = length();
    const auto [p, t] = at(arc);
    const double side = (q.x - p.x) * -t.y + (q.y - p.y) * t.x;
    std::optional<std::pair<size_t, double>> hit;
    std::pair<double, double> best;
    for (size_t i = 0; i < lines.size(); ++i) {
        const Line& l = lines[i];
        const bool under = onLowerHalf(l.base);
        const double x = under ? lowerArc(arc) : arc - start_, y = under ? -side - lower_->shift : side;
        double left = l.left, right = l.right;
        if (span_) left = std::clamp(left, 0.0, std::min(*span_, n)), right = std::clamp(right, 0.0, std::min(*span_, n));
        right = std::max(left, right);
        // À côté de la ligne : son extrémité la plus proche, en faisant le tour
        double at = wrap(x - left, n) + left, along = 0;
        if (at > right) {
            const double after = at - right, before = left + n - at;
            along = std::min(after, before);
            at = after < before ? right : left;
        }
        const double top = l.base - l.ascent, bottom = l.base + l.descent, across = std::max({top - y, y - bottom, 0.0});
        // Deux lignes serrées se chevauchent : celle dont le milieu est le plus proche
        if (const std::pair score{std::hypot(along, across), std::abs(y - (top + bottom) / 2)}; !hit || score < best) {
            best = score;
            hit = {i, at};
        }
    }
    return hit;
}

namespace {

using Spans = AreaShape::Spans;

// Combinaison de deux listes d'intervalles triés et disjoints
template <typename F> Spans combine(const Spans& a, const Spans& b, F keep)
{
    std::vector<double> xs;
    for (const Spans* s : {&a, &b})
        for (const auto& [l, r] : *s) xs.push_back(l), xs.push_back(r);
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    Spans out;
    size_t ia = 0, ib = 0;
    const auto covers = [](const Spans& s, size_t& i, double x) {
        while (i < s.size() && s[i].second <= x) ++i;
        return i < s.size() && s[i].first <= x;
    };
    for (size_t i = 0; i + 1 < xs.size(); ++i) {
        const double mid = (xs[i] + xs[i + 1]) / 2;
        const bool inA = covers(a, ia, mid), inB = covers(b, ib, mid);
        if (!keep(inA, inB)) continue;
        if (!out.empty() && out.back().second == xs[i]) out.back().second = xs[i + 1];
        else out.emplace_back(xs[i], xs[i + 1]);
    }
    return out;
}

constexpr auto kOr = [](bool a, bool b) { return a || b; };
constexpr auto kAnd = [](bool a, bool b) { return a && b; };
constexpr auto kLess = [](bool a, bool b) { return a && !b; };
constexpr auto kXor = [](bool a, bool b) { return a != b; };

} // namespace

std::optional<AreaShape> AreaShape::make(const Path& path, bool vertical)
{
    AreaShape out;
    out.rule_ = path.rule;
    size_t knots = 0;
    const double inf = std::numeric_limits<double>::infinity();
    std::array<double, 4> b{inf, inf, -inf, -inf};
    size_t head = 0;      // premier contour du composant
    bool started = false; // ses autres contours (PathOp::Join) se remplissent avec lui
    for (size_t i = 0; i < path.subpaths.size(); ++i) {
        const Subpath& s = path.subpaths[i];
        if (i == 0 || s.op != PathOp::Join) head = i, started = false;
        if (!s.closed || s.knots.size() < 2) continue; // un tracé ouvert n'entoure rien
        knots += s.knots.size();
        if (knots > kMaxAreaKnots || out.parts_.size() >= kMaxAreaParts) return std::nullopt;
        std::vector<PathPoint> points{s.knots.front().anchor};
        for (size_t k = 0; k < s.knots.size(); ++k) {
            const Knot &p = s.knots[k], &q = s.knots[(k + 1) % s.knots.size()];
            const int n = p.out == p.anchor && q.in == q.anchor ? 1 : kCurvePieces;
            for (int j = 1; j <= n; ++j) points.push_back(segmentPoint(s, k, static_cast<double>(j) / n));
        }
        if (!started) out.parts_.push_back({head == 0 ? PathOp::Combine : path.subpaths[head].op, {}});
        started = true;
        Part& part = out.parts_.back();
        for (PathPoint& p : points) {
            if (!finite(p) || std::abs(p.x) > kMaxCoord || std::abs(p.y) > kMaxCoord) return std::nullopt;
            if (vertical) p = {p.y, -p.x};
            b = {std::min(b[0], p.x), std::min(b[1], p.y), std::max(b[2], p.x), std::max(b[3], p.y)};
        }
        for (size_t k = 1; k < points.size(); ++k) part.edges.push_back({points[k - 1].x, points[k - 1].y, points[k].x, points[k].y});
    }
    if (out.parts_.empty() || !(b[2] - b[0] >= 1 && b[3] - b[1] >= 1)) return std::nullopt;
    out.bounds_ = b;
    // Un tracé replié sur lui-même a un cadre, mais pas de surface
    for (int i = 0; i < 512; ++i)
        for (const auto& [l, r] : out.insideAll(b[1] + (i + 0.5) * (b[3] - b[1]) / 512))
            if (r - l > 1e-3) return out;
    return std::nullopt;
}

AreaShape::Spans AreaShape::inside(const Part& part, double y) const
{
    std::vector<std::pair<double, int>> xs;
    for (const Edge& e : part.edges)
        if (std::min(e.y0, e.y1) <= y && y < std::max(e.y0, e.y1)) xs.emplace_back(e.x0 + (y - e.y0) / (e.y1 - e.y0) * (e.x1 - e.x0), e.y0 < e.y1 ? 1 : -1);
    std::sort(xs.begin(), xs.end());
    Spans out;
    int winding = 0;
    double from = 0;
    const auto filled = [this](int w) { return rule_ == FillRule::EvenOdd ? (w & 1) != 0 : w != 0; };
    for (const auto& [x, d] : xs) {
        const bool was = filled(winding);
        winding += d;
        const bool now = filled(winding);
        if (!was && now) from = x;
        else if (was && !now && x > from) {
            if (!out.empty() && out.back().second >= from) out.back().second = x;
            else out.emplace_back(from, x);
        }
    }
    return out;
}

AreaShape::Spans AreaShape::insideAll(double y) const
{
    Spans all;
    for (const Part& p : parts_) {
        const Spans s = inside(p, y);
        all = p.op == PathOp::Subtract ? combine(all, s, kLess) : p.op == PathOp::Intersect ? combine(all, s, kAnd) : p.op == PathOp::Exclude ? combine(all, s, kXor) : combine(all, s, kOr);
    }
    return all;
}

bool AreaShape::contains(PathPoint p) const
{
    for (const auto& [l, r] : insideAll(p.y))
        if (l <= p.x && p.x < r) return true;
    return false;
}

AreaShape::Spans AreaShape::spans(double y0, double y1, double least) const
{
    if (!std::isfinite(y0) || !std::isfinite(y1) || y1 < y0) return {};
    // Libre sur toute la bande : dedans au milieu, et sans bord qui la traverse. whole : toujours dans la forme ;
    // ever : dedans quelque part, pour que le texte ne passe jamais sur une découpe
    Spans whole, ever;
    for (const Part& p : parts_) {
        const Spans in = inside(p, (y0 + y1) / 2);
        Spans swept;
        for (const Edge& e : p.edges) {
            const double lo = std::min(e.y0, e.y1), hi = std::max(e.y0, e.y1);
            if (hi < y0 || lo > y1) continue;
            if (lo == hi) {
                if (lo > y0 && lo < y1) swept.emplace_back(std::min(e.x0, e.x1), std::max(e.x0, e.x1));
                continue;
            }
            const auto at = [&e](double y) { return e.x0 + (y - e.y0) / (e.y1 - e.y0) * (e.x1 - e.x0); };
            const double a = at(std::max(lo, y0)), b = at(std::min(hi, y1));
            swept.emplace_back(std::min(a, b), std::max(a, b));
        }
        std::sort(swept.begin(), swept.end());
        Spans edges;
        for (const auto& s : swept)
            if (!edges.empty() && s.first <= edges.back().second) edges.back().second = std::max(edges.back().second, s.second);
            else edges.push_back(s);
        const Spans w = combine(in, edges, kLess), e = combine(in, edges, kOr);
        switch (p.op) {
        case PathOp::Combine:
        case PathOp::Join: // déjà réuni à son composant
            whole = combine(whole, w, kOr);
            ever = combine(ever, e, kOr);
            break;
        case PathOp::Subtract:
            whole = combine(whole, e, kLess);
            ever = combine(ever, w, kLess);
            break;
        case PathOp::Intersect:
            whole = combine(whole, w, kAnd);
            ever = combine(ever, e, kAnd);
            break;
        case PathOp::Exclude: {
            const Spans both = combine(whole, w, kAnd), one = combine(combine(whole, e, kLess), combine(w, ever, kLess), kOr);
            ever = combine(combine(ever, e, kOr), both, kLess);
            whole = one;
            break;
        }
        }
    }
    std::erase_if(whole, [least](const auto& s) { return s.second - s.first < least; });
    return whole;
}

std::optional<std::pair<double, AreaShape::Spans>> AreaShape::nextRow(double from, double ascent, double descent, double least) const
{
    if (!std::isfinite(from) || !std::isfinite(ascent) || !std::isfinite(descent)) return std::nullopt;
    const double step = std::max(0.5, (bounds_[3] - bounds_[1]) / 512);
    double base = std::max(from, bounds_[1] + ascent);
    for (int i = 0; i < kMaxRowSteps && base + descent <= bounds_[3]; ++i, base += step)
        if (Spans s = spans(base - ascent, base + descent, least); !s.empty()) return std::pair(base, std::move(s));
    return std::nullopt;
}

bool putTextOnPath(TextContent& t, const Subpath& path, double start)
{
    const auto frame = PathFrame::make(path, start);
    if (!frame) return false;
    // Origine au départ du texte : une version sans tracé le montre là
    const PathPoint o = frame->at(frame->start()).first;
    TextShape shape;
    shape.path.subpaths = {path};
    shape.path.subpaths.front().op = PathOp::Combine;
    shape.start = frame->start();
    translatePath(shape.path, -o.x, -o.y);
    t.shape = std::move(shape);
    t.box = false;
    t.boxW = t.boxH = 0;
    t.m = {1, 0, 0, 1, o.x, o.y};
    return true;
}

bool putTextInArea(TextContent& t, const Path& path)
{
    const auto b = path.controlBounds();
    if (!b || !AreaShape::make(path)) return false;
    TextShape shape;
    shape.area = true;
    shape.path = path;
    translatePath(shape.path, -(*b)[0], -(*b)[1]);
    t.shape = std::move(shape);
    t.box = true;
    t.boxW = (*b)[2] - (*b)[0];
    t.boxH = (*b)[3] - (*b)[1];
    t.m = {1, 0, 0, 1, (*b)[0], (*b)[1]};
    return true;
}

std::optional<Path> typePath(const TextContent& t)
{
    if (!t.shape) return std::nullopt;
    Path p = t.shape->path;
    if (!t.shape->area && p.subpaths.size() > 1) p.subpaths.resize(1);
    mapPath(p, [&t](double x, double y) { return t.map(x, y); });
    return p;
}

bool setTypePath(TextContent& t, Path edited, std::string& why)
{
    if (!t.shape) return false;
    const auto& m = t.m;
    const double det = m[0] * m[3] - m[1] * m[2];
    if (!std::isfinite(det) || std::abs(det) < 1e-12) return false;
    mapPath(edited, [&m, det](double x, double y) {
        const double dx = x - m[4], dy = y - m[5];
        return std::pair{(m[3] * dx - m[2] * dy) / det, (m[0] * dy - m[1] * dx) / det};
    });
    if (!t.shape->area) {
        if (edited.subpaths.size() != 1 || edited.subpaths.front().knots.size() < 2 || !PathFrame::make(edited.subpaths.front())) {
            why = translate("core", "Le texte a besoin d’un tracé d’au moins deux points.");
            return false;
        }
        t.shape->path = std::move(edited);
        return true;
    }
    const auto b = edited.controlBounds();
    if (!b || !AreaShape::make(edited, t.vertical)) {
        why = translate("core", "Le texte a besoin d’un tracé fermé qui entoure une surface.");
        return false;
    }
    // Le cadre du texte reste celui de sa forme
    const auto [x, y] = t.map((*b)[0], (*b)[1]);
    translatePath(edited, -(*b)[0], -(*b)[1]);
    t.shape->path = std::move(edited);
    t.boxW = (*b)[2] - (*b)[0];
    t.boxH = (*b)[3] - (*b)[1];
    t.m[4] = x;
    t.m[5] = y;
    return true;
}

void releaseText(TextContent& t)
{
    if (!t.shape) return;
    if (t.onPath())
        if (const auto frame = PathFrame::of(*t.shape)) {
            const PathPoint o = frame->map(0, 0);
            const auto [x, y] = t.map(o.x, o.y);
            t.m[4] = x;
            t.m[5] = y;
        }
    t.shape.reset();
}

bool placeTextOnPath(TextContent& t, const TextPathPlacement& place, std::string& why)
{
    const auto refuse = [&why](std::string text) {
        why = std::move(text);
        return false;
    };
    if (!t.onPath() || t.shape->path.subpaths.empty()) return refuse(translate("core", "Le texte n’est pas sur un tracé."));
    TextShape s = *t.shape;
    if (place.start || place.end || place.noEnd) {
        double start = place.start.value_or(s.start);
        std::optional<double> end = place.noEnd ? std::nullopt : place.end ? place.end : s.end;
        if (!std::isfinite(start) || (end && !std::isfinite(*end))) return refuse(translate("core", "La place du texte n’est pas un nombre fini."));
        if (end && *end < start) return refuse(translate("core", "La fin du texte est avant son début."));
        if (!s.path.subpaths.front().closed && (end || place.start)) {
            const auto frame = PathFrame::make(s.path.subpaths.front());
            // Une longueur relue puis redonnée en simple précision dépasse parfois d'un rien
            const double length = frame ? frame->length() : 0, slack = length * 1e-6;
            if (!frame || start < 0 || start > length + slack || (end && *end > length + slack)) return refuse(translate("core", "La place du texte sort du tracé."));
            start = std::min(start, length);
            if (end) end = std::min(*end, length);
        }
        s.start = start;
        s.end = end;
    }
    if (place.flip) s.flip = *place.flip;
    if (place.lowerHalf) s.lowerHalf = *place.lowerHalf;
    t.shape = std::move(s);
    return true;
}

std::string lowerHalfNote(const TextContent& t)
{
    if (!t.onPath() || !t.shape->lowerHalf || t.shape->path.subpaths.empty()) return {};
    if (t.vertical) return translate("core", "Moitié opposée du tracé : réglage gardé, sans effet sur un texte vertical.");
    if (!t.shape->path.subpaths.front().closed) return translate("core", "Moitié opposée du tracé : réglage gardé, sans effet sur un tracé ouvert.");
    return {};
}

double textPathAnchor(const TextContent& t) { return t.align == ParaStyle::Align::Center ? 0.5 : t.align == ParaStyle::Align::Right ? 1 : 0; }

std::optional<TextPathRange> textPathRange(const TextContent& t)
{
    if (!t.onPath() || t.shape->path.subpaths.empty()) return std::nullopt;
    const TextShape& s = *t.shape;
    const bool closed = s.path.subpaths.front().closed;
    const auto frame = PathFrame::make(s.path.subpaths.front(), 0, {}, s.flip);
    if (!frame || !std::isfinite(s.start) || (!closed && s.start < 0)) return std::nullopt;
    const double length = frame->length(), start = closed ? s.start : std::min(s.start, length);
    if (s.end) {
        if (!std::isfinite(*s.end) || *s.end < s.start) return std::nullopt;
        return TextPathRange{start, closed ? *s.end : std::min(*s.end, length), s.flip};
    }
    if (std::any_of(t.paras.begin(), t.paras.end(), [&t](const ParaStyle& p) { return p.align != t.align; })) return std::nullopt;
    const double f = textPathAnchor(t);
    if (closed) return TextPathRange{start - f * length, start + (1 - f) * length, s.flip};
    if (f == 0) return TextPathRange{start, length, s.flip};
    if (f == 1) return TextPathRange{0, start, s.flip};
    return start <= length / 2 ? TextPathRange{0, 2 * start, s.flip} : TextPathRange{2 * start - length, length, s.flip};
}

void setTextPathRange(TextContent& t, const TextPathRange& r)
{
    if (!t.onPath() || !std::isfinite(r.start) || !std::isfinite(r.end)) return;
    t.shape->start = r.start;
    t.shape->end = std::max(r.start, r.end);
    t.shape->flip = r.flip;
}

TextPathRange movedTextPathRange(TextPathRange r, TextPathGrab grab, double by, double anchor, double length, bool closed)
{
    if (by == 0) return r;
    const auto limit = [](double v, double lo, double hi) { return std::min(std::max(v, lo), hi); };
    if (grab == TextPathGrab::Start) {
        r.start = limit(r.start + by, closed ? r.end - length : 0, r.end);
    } else if (grab == TextPathGrab::End) {
        r.end = limit(r.end + by, r.start, closed ? r.start + length : length);
    } else if (closed) {
        r.start += by;
        r.end += by;
    } else {
        // Au bout du tracé, le point d'alignement continue et la place se réduit
        const double span = r.end - r.start, at = limit(r.start + span * anchor + by, 0, length);
        if (anchor == 0) r = {at, std::min(at + span, length), r.flip};
        else if (anchor == 1) r = {std::max(at - span, 0.0), at, r.flip};
        else {
            const double half = std::min({span / 2, at, length - at});
            r = {at - half, at + half, r.flip};
        }
    }
    return r;
}

TextPathRange mirroredTextPathRange(const TextPathRange& r, double length, bool closed)
{
    const double start = closed ? wrap(length - r.end, length) : length - r.end;
    return {start, start + r.end - r.start, !r.flip};
}

} // namespace img

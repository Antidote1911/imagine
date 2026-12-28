#include "scriptedpattern.h"

#include "layermask.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>
#include <tuple>

namespace img {

namespace {

constexpr double kPi = std::numbers::pi, kTau = 2 * kPi;
// Carreaux mélangés dans un pixel, et essayés sans qu'ils s'y voient : bornes du travail quand ils se recouvrent beaucoup
constexpr int kMaxLayers = 1024, kMaxVisits = 16 * kMaxLayers, kMaxTries = 1 << 16;
constexpr size_t kMaxTable = size_t{1} << 20;
constexpr double kMaxRandomTiles = 200'000;
constexpr double kRandomCover = 0.655; // part de la zone que valent ensemble les carreaux par unité de densité
constexpr size_t kMaxPathSteps = 10'000'000;
constexpr float kDriftReach = 0.25f; // dérive d'une couche pour une variation de 1

using Pixel = std::array<float, 4>;
using Point = std::pair<double, double>;

uint64_t mixed(uint64_t z)
{
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9u;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBu;
    return z ^ (z >> 31);
}

struct Random {
    uint64_t state;
    uint64_t next() { return mixed(state += 0x9E3779B97F4A7C15u); }
    double unit() { return static_cast<double>(next() >> 11) / static_cast<double>(uint64_t{1} << 53); }
};

// Dérive de couleur et de luminosité du carreau (row, col)
struct Jitter {
    float color = 0, brightness = 0;
    uint64_t seed = 1;
    std::array<float, 3> offsets(int64_t row, int64_t col) const
    {
        if (color <= 0 && brightness <= 0) return {};
        Random random{seed ^ static_cast<uint64_t>(row) * 0x9E3779B97F4A7C15u ^ static_cast<uint64_t>(col) * 0xC2B2AE3D27D4EB4Fu};
        const auto next = [&] { return static_cast<float>(random.next() >> 40) / static_cast<float>(1u << 24) * 2 - 1; };
        const float light = next() * brightness * kDriftReach;
        std::array<float, 3> out;
        for (float& o : out) o = next() * color * kDriftReach + light;
        return out;
    }
};

uint64_t tileBits(uint64_t seed, int64_t row, int64_t col)
{
    return mixed((seed ^ 0xD6E8FEB86659FD93u) + static_cast<uint64_t>(row) * 0xA0761D6478BD642Fu + static_cast<uint64_t>(col) * 0xE7037ED1A0B428DBu);
}

Pixel straight(Pixel q)
{
    for (size_t k = 0; k < 3; ++k) q[k] = q[3] > 0 ? q[k] / q[3] : 0;
    return q;
}

// Sans dérive, un carreau garde ses couleurs exactes, même au-delà de 1
void drift(Pixel& q, const std::array<float, 3>& d)
{
    for (size_t k = 0; k < 3; ++k)
        if (d[k] != 0) q[k] = std::clamp(q[k] + d[k], 0.f, 1.f);
}

// q (alpha droit) derrière ce que acc (prémultiplié) tient déjà
void blendBehind(Pixel& acc, Pixel q, const std::array<float, 3>& d)
{
    drift(q, d);
    const float k = q[3] * (1 - acc[3]);
    for (size_t c = 0; c < 3; ++c) acc[c] += q[c] * k;
    acc[3] += k;
}

Pixel finish(Pixel acc)
{
    acc = straight(acc);
    acc[3] = std::min(acc[3], 1.f);
    return acc;
}

int64_t floorInt(double v) { return static_cast<int64_t>(std::floor(v)); }
int64_t ceilInt(double v) { return static_cast<int64_t>(std::ceil(v)); }
double finite(double v, double otherwise = 0) { return std::isfinite(v) ? v : otherwise; }

// Un carreau tourné autour de son centre (y descend, angle dans le sens inverse des aiguilles d'une montre)
class Tile {
public:
    Tile(const std::shared_ptr<const std::vector<float>>& colors, int width, int height, double scale)
        : tile_(colors, 4, width, height, scale), w_(width), h_(height), tw_(width * scale), th_(height * scale)
    {
    }
    void place(double cx, double cy, double angle)
    {
        if (angle != angle_) {
            angle_ = angle;
            tile_.turn(angle);
            cos_ = std::cos(angle * kPi / 180);
            sin_ = std::sin(angle * kPi / 180);
        }
        const double hx = -tw_ / 2, hy = -th_ / 2;
        x_ = cx + hx * cos_ + hy * sin_;
        y_ = cy - hx * sin_ + hy * cos_;
    }
    bool holds(double px, double py) const
    {
        const auto [u, v] = tile_.map(px - x_, py - y_);
        return u >= 0 && u < w_ && v >= 0 && v < h_;
    }
    Pixel at(double px, double py) const { return straight(tile_.at(px - x_, py - y_)); }

private:
    PatternTile tile_;
    double w_, h_, tw_, th_, angle_ = 0, cos_ = 1, sin_ = 0, x_ = 0, y_ = 0;
};

// Un pixel vu de l'avant vers l'arrière
struct Stack {
    Pixel acc{};
    int layers = 0, visits = 0;
    bool full() const { return layers >= kMaxLayers || visits >= kMaxVisits || acc[3] >= 1; }
    void add(const Tile& tile, double px, double py, const std::function<std::array<float, 3>()>& offsets)
    {
        if (!tile.holds(px, py)) return;
        ++visits;
        const Pixel q = tile.at(px, py);
        if (q[3] <= 0) return; // transparent ici : il ne compte pas parmi ceux qui se voient
        ++layers;
        blendBehind(acc, q, offsets());
    }
};

// Où la droite à la hauteur y coupe le polygone convexe corners
std::optional<Point> span(const std::array<Point, 4>& corners, double y)
{
    std::optional<Point> range;
    for (size_t i = 0; i < 4; ++i) {
        const Point a = corners[i], b = corners[(i + 1) % 4];
        if ((a.second - y) * (b.second - y) > 0) continue;
        const double cut = a.first + (b.first - a.first) * (y - a.second) / (b.second - a.second);
        const Point ends = a.second == b.second ? Point{a.first, b.first} : Point{cut, cut};
        for (const double x : {ends.first, ends.second}) range = range ? Point{std::min(range->first, x), std::max(range->second, x)} : Point{x, x};
    }
    return range;
}

struct Segment {
    double ax, ay, bx, by, length;
    Point at(double t) const { return t <= 0 ? Point{ax, ay} : t >= 1 ? Point{bx, by} : Point{ax + (bx - ax) * t, ay + (by - ay) * t}; }
};

std::vector<Segment> segments(const ScriptLine& line)
{
    std::vector<Segment> out;
    const size_t n = line.points.size();
    for (size_t i = 0; i + (line.closed ? 0 : 1) < n; ++i) {
        const PathPoint a = line.points[i], b = line.points[(i + 1) % n];
        const double length = std::hypot(b.x - a.x, b.y - a.y);
        if (std::isfinite(length) && length > 0) out.push_back({a.x, a.y, b.x, b.y, length});
    }
    return out;
}

// La partie de s dans le cadre donné
std::optional<Segment> clipped(const Segment& s, double x0, double y0, double x1, double y1)
{
    const double dx = s.bx - s.ax, dy = s.by - s.ay;
    double t0 = 0, t1 = 1;
    for (const auto& [p, q] : {Point{-dx, s.ax - x0}, Point{dx, x1 - s.ax}, Point{-dy, s.ay - y0}, Point{dy, y1 - s.ay}}) {
        if (p == 0) {
            if (q < 0) return std::nullopt;
        } else if (p < 0) {
            t0 = std::max(t0, q / p);
        } else {
            t1 = std::min(t1, q / p);
        }
    }
    if (!(t0 < t1)) return std::nullopt;
    const auto inside = [&](Point p) { return Point{std::clamp(p.first, x0, x1), std::clamp(p.second, y0, y1)}; };
    const Point a = inside(s.at(t0)), b = inside(s.at(t1));
    const double length = std::hypot(b.first - a.first, b.second - a.second);
    if (!std::isfinite(length) || length <= 0) return std::nullopt;
    return Segment{a.first, a.second, b.first, b.second, length};
}

struct Placed {
    double cx, cy, scale, angle;
    bool mirror; // retourné de haut en bas
    std::array<float, 3> drift;
};

class Scripted {
public:
    Scripted(const ScriptedPattern& fill, const Pattern& pattern, const DocumentColor* c, Rect rect, Rect canvas, double cx, double cy)
        : fill_(fill), controls_(scriptControls(fill.script, pattern.width, pattern.height)), colors_(patternColors(pattern.rgba, pattern.exact, pattern.width, pattern.height, c)),
          width_(pattern.width), height_(pattern.height), rect_(rect), canvas_(canvas), cx_(cx), cy_(cy),
          jitter_{static_cast<float>(value("colorRandomness")), static_cast<float>(value("brightnessRandomness")), fill.seed},
          out_(static_cast<size_t>(rect.w) * static_cast<size_t>(rect.h))
    {
        if (fill.script != PatternScript::RandomFill) scale_ = static_cast<float>(value("patternScale")); // la précision de PhotoCraft
        tw_ = width_ * scale_;
        th_ = height_ * scale_;
    }

    bool render()
    {
        switch (fill_.script) {
        case PatternScript::BrickFill: brick(); break;
        case PatternScript::CrossWeave: weave(); break;
        case PatternScript::PlaceAlongPath: return alongPath();
        case PatternScript::RandomFill: scatter(); break;
        case PatternScript::Spiral: spiral(); break;
        case PatternScript::SymmetryFill: symmetry(); break;
        }
        return true;
    }
    std::vector<Pixel> take() { return std::move(out_); }

private:
    const ScriptedPattern& fill_;
    std::vector<ScriptControl> controls_;
    std::shared_ptr<const std::vector<float>> colors_;
    int width_, height_;
    Rect rect_, canvas_;
    double cx_, cy_, scale_ = 1, tw_ = 0, th_ = 0;
    Jitter jitter_;
    std::vector<Pixel> out_;

    double value(std::string_view key) const
    {
        const auto c = std::ranges::find(controls_, key, &ScriptControl::key);
        if (c == controls_.end()) return 0;
        const auto v = fill_.values.find(key);
        return v == fill_.values.end() ? c->value : c->clamp(v->second);
    }
    bool on(std::string_view key) const { return value(key) >= 0.5; }
    Tile tile(double scale) const { return {colors_, width_, height_, scale}; }

    // pixel(carreau, px, py) pour chaque pixel ; le carreau est propre à la ligne
    template <class F> void eachPixel(F pixel)
    {
        parallelFor(static_cast<size_t>(rect_.h), [&](size_t j) {
            Tile t = tile(scale_);
            Pixel* out = &out_[j * static_cast<size_t>(rect_.w)];
            for (int i = 0; i < rect_.w; ++i) out[i] = finish(pixel(t, rect_.x + i + 0.5, rect_.y + static_cast<int>(j) + 0.5));
        });
    }

    // Les carreaux dans l'ordre, chacun sur les précédents
    void paint(const std::vector<Placed>& tiles)
    {
        constexpr int kBand = 32;
        parallelFor(static_cast<size_t>((rect_.h + kBand - 1) / kBand), [&](size_t band) {
            const int top = rect_.y + static_cast<int>(band) * kBand, bottom = std::min(top + kBand, rect_.bottom());
            for (const Placed& p : tiles) {
                const double c = std::cos(p.angle * kPi / 180), s = std::sin(p.angle * kPi / 180), tw = width_ * p.scale, th = height_ * p.scale;
                const double ex = std::abs(c) * tw / 2 + std::abs(s) * th / 2, ey = std::abs(s) * tw / 2 + std::abs(c) * th / 2;
                const auto within = [](double v, int lo, int hi) { return static_cast<int>(std::clamp<double>(v, lo, hi)); };
                const int x0 = within(std::floor(p.cx - ex), rect_.x, rect_.right()), x1 = within(std::ceil(p.cx + ex), rect_.x, rect_.right());
                const int y0 = within(std::floor(p.cy - ey), top, bottom), y1 = within(std::ceil(p.cy + ey), top, bottom);
                if (x0 >= x1 || y0 >= y1) continue;
                Tile t = tile(p.scale);
                t.place(p.cx, p.cy, p.angle);
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) {
                        double px = x + 0.5, py = y + 0.5;
                        if (p.mirror) {
                            const double dx = px - p.cx, dy = py - p.cy, along = dx * c - dy * s;
                            px = p.cx + 2 * along * c - dx;
                            py = p.cy - 2 * along * s - dy;
                        }
                        if (!t.holds(px, py)) continue;
                        Pixel q = t.at(px, py);
                        drift(q, p.drift);
                        Pixel& o = out_[static_cast<size_t>(y - rect_.y) * static_cast<size_t>(rect_.w) + static_cast<size_t>(x - rect_.x)];
                        const float back = o[3] * (1 - q[3]), a = q[3] + back;
                        if (a <= 0) continue;
                        for (size_t k = 0; k < 3; ++k) o[k] = (q[k] * q[3] + o[k] * back) / a;
                        o[3] = std::min(a, 1.f);
                    }
            }
        });
    }

    // Des rangées depuis l'origine de la zone de travail, une sur deux décalée d'une part de la largeur du carreau
    void brick()
    {
        const double spacing = value("spacing"), px = std::max(tw_ + spacing, 1.0), py = std::max(th_ + spacing, 1.0);
        const double shift = value("offsetBetweenRows") / 100 * tw_, angle = static_cast<float>(value("patternRotateAngle"));
        const double c = std::cos(angle * kPi / 180), s = std::sin(angle * kPi / 180), a = tw_ / 2, b = th_ / 2;
        // Les centres dont le carreau couvre un pixel : le rectangle tourné autour de ce pixel
        std::array<Point, 4> corners{Point{a, b}, {a, -b}, {-a, -b}, {-a, b}};
        for (Point& p : corners) p = {p.first * c + p.second * s, -p.first * s + p.second * c};
        const double reach = std::abs(s) * a + std::abs(c) * b;
        eachPixel([&](Tile& t, double x, double y) {
            Stack stack;
            const int64_t low = ceilInt((y - reach - b) / py);
            for (int64_t row = floorInt((y + reach - b) / py); row >= low; --row) {
                const auto cut = span(corners, static_cast<double>(row) * py + b - y);
                if (!cut) continue;
                const double moved = row % 2 != 0 ? shift : 0;
                const int64_t left = ceilInt((x + cut->first + moved - a) / px);
                for (int64_t col = floorInt((x + cut->second + moved - a) / px); col >= left; --col) {
                    if (stack.full()) return stack.acc;
                    t.place(static_cast<double>(col) * px - moved + a, static_cast<double>(row) * py + b, angle);
                    stack.add(t, x, y, [&] { return jitter_.offsets(row, col); });
                }
            }
            return stack.acc;
        });
    }

    // Une vannerie : les cases alternent en damier le carreau à plat et le carreau d'un quart de tour, chacun parfois retourné
    void weave()
    {
        const double pitch = std::max((tw_ + th_) / 2 + value("spacing"), 1.0), reach = std::max(tw_, th_) / 2;
        eachPixel([&](Tile& t, double x, double y) {
            Stack stack;
            const int64_t low = ceilInt((y - 2 * reach) / pitch), left = ceilInt((x - 2 * reach) / pitch);
            for (int64_t row = floorInt(y / pitch); row >= low; --row)
                for (int64_t col = floorInt(x / pitch); col >= left; --col) {
                    if (stack.full()) return stack.acc;
                    const bool upright = (row + col) % 2 == 0;
                    const double cx = static_cast<double>(col) * pitch + reach, cy = static_cast<double>(row) * pitch + reach;
                    if (std::abs(x - cx) > (upright ? th_ : tw_) / 2 || std::abs(y - cy) > (upright ? tw_ : th_) / 2) continue;
                    t.place(cx, cy, (upright ? 90 : 0) + (tileBits(jitter_.seed, row, col) & 1 ? 180 : 0));
                    stack.add(t, x, y, [&] { return jitter_.offsets(row, col); });
                }
            return stack.acc;
        });
    }

    // Des carreaux au hasard, sur toute la zone ou près du tracé
    void scatter()
    {
        const auto scale = [](double v) { return static_cast<double>(static_cast<float>(std::max(v, 0.1))); };
        const double a = scale(value("minimumScaleFactor")), b = scale(value("maximumScaleFactor")), lo = std::min(a, b), hi = std::max(a, b);
        const double distance = value("maxDistanceFromPath");
        const double meanSquare = hi - lo > 1e-12 ? (hi * hi * hi - lo * lo * lo) / (3 * (hi - lo)) : lo * lo, meanArea = width_ * static_cast<double>(height_) * meanSquare;
        Random random{jitter_.seed ^ 0xA0761D6478BD642Fu};
        const double margin = 0.5 * std::hypot(width_, height_) * hi, pad = distance + margin;
        // Les morceaux du tracé dont les carreaux atteignent la zone
        std::vector<Segment> pieces;
        std::vector<double> ends;
        double length = 0;
        if (fill_.path)
            for (const ScriptLine& line : *fill_.path)
                for (const Segment& s : segments(line))
                    if (const auto near = clipped(s, rect_.x - pad, rect_.y - pad, rect_.right() + pad, rect_.bottom() + pad)) {
                        pieces.push_back(*near);
                        ends.push_back(length += near->length);
                    }
        const double rw = rect_.w + 2 * margin, rh = rect_.h + 2 * margin;
        const double region = !fill_.path ? rw * rh : pieces.empty() ? 0 : length * (2 * distance + std::sqrt(meanArea));
        const double wanted = std::clamp(finite(kRandomCover * value("density") * region / meanArea), 0.0, kMaxRandomTiles);
        // Le reste s'arrondit au hasard : une petite zone reçoit parfois un carreau
        const size_t count = static_cast<size_t>(wanted) + (random.unit() < wanted - std::floor(wanted) ? 1 : 0);
        const bool rotate = on("rotatePattern");
        std::vector<Placed> tiles;
        tiles.reserve(count);
        for (size_t n = 0; n < count; ++n) {
            Placed p{};
            if (fill_.path) {
                const double at = random.unit() * length;
                const size_t i = std::min(static_cast<size_t>(std::ranges::lower_bound(ends, at) - ends.begin()), pieces.size() - 1);
                const auto [x, y] = pieces[i].at((at - (ends[i] - pieces[i].length)) / pieces[i].length);
                const double r = distance * std::sqrt(random.unit()), phi = random.unit() * kTau; // égal sur tout le disque
                p.cx = x + r * std::cos(phi);
                p.cy = y + r * std::sin(phi);
            } else {
                p.cx = rect_.x - margin + random.unit() * rw;
                p.cy = rect_.y - margin + random.unit() * rh;
            }
            p.scale = static_cast<float>(lo + random.unit() * (hi - lo));
            p.angle = rotate ? static_cast<float>(random.unit() * 360 - 180) : 0;
            p.drift = jitter_.offsets(static_cast<int64_t>(n), 0);
            tiles.push_back(p);
        }
        paint(tiles);
    }

    // Les carreaux d'un sous-tracé, du premier sur son départ au dernier qui finit avant lui. Faux : trop de carreaux
    bool layAlong(const ScriptLine& line, int64_t number, size_t& tilesLeft, size_t& stepsLeft, std::vector<Placed>& out) const
    {
        struct Walk {
            double at = 0, scale = 1;
            int64_t index = 0;
        };
        if (line.points.empty()) return true;
        const std::vector<Segment> pieces = segments(line);
        double length = 0;
        for (const Segment& s : pieces) length += s.length;
        const double w = width_, h = height_, progression = value("scaleProgression") / 100;
        const bool fit = on("adjustSpacingToFit"), upright = on("skipSymbolRotation"), alternate = on("alternatePatterns");
        const double spacing = fit ? 0 : value("spacing"), turn = value("angleFromPath"), distance = value("distanceFromPath");
        const auto directionOf = [](const Segment& s) { return Point{(s.bx - s.ax) / s.length, (s.by - s.ay) / s.length}; };
        // Ce qu'un carreau occupe le long du tracé depuis son centre
        double ca = std::abs(std::cos(turn * kPi / 180)), sa = std::abs(std::sin(turn * kPi / 180));
        if (upright) {
            const Point end = pieces.empty() ? Point{1, 0} : directionOf(pieces.back());
            ca = std::abs(end.first);
            sa = std::abs(end.second);
        }
        const auto half = [&](double k) { return k * (ca * w + sa * h) / 2; };
        const auto step = [&](double k) { return std::max(std::min(w, h) * k + spacing, 1.0); };
        const auto lies = [&](const Walk& t) { return std::isfinite(t.scale) && t.scale >= 1e-6 && (t.index == 0 || t.at + half(t.scale) <= length + 1e-9); };
        const auto grown = [&](double k) { return static_cast<double>(static_cast<float>(k * progression)); };
        const auto next = [&](const Walk& t) { return Walk{t.at + step(t.scale), grown(t.scale), t.index + 1}; };
        const auto steady = [&](double k) { return grown(k) == k; };
        // Ajuster l'espacement : le plus grand étirement qui laisse chaque carreau finir avant le tracé
        double stretch = 1;
        if (fit) {
            double most = std::numeric_limits<double>::infinity();
            for (Walk t{0, scale_, 0}; lies(t); t = next(t)) {
                if (stepsLeft-- == 0) return false;
                if (t.at <= 0) continue;
                const bool rest = steady(t.scale); // tous les suivants sont pareils : le dernier s'étire le moins
                if (rest) t.at += std::max(std::floor((length + 1e-9 - half(t.scale) - t.at) / step(t.scale)), 0.0) * step(t.scale);
                most = std::min(most, std::max(length - half(t.scale), 0.0) / t.at);
                if (rest) break;
            }
            if (std::isfinite(most)) stretch = most;
        }
        size_t piece = 0;
        double start = 0;
        for (Walk t{0, scale_, 0}; lies(t);) {
            if (stepsLeft-- == 0) return false;
            const double s = t.at * stretch;
            while (piece + 1 < pieces.size() && s > start + pieces[piece].length) start += pieces[piece++].length;
            Point point{line.points.front().x, line.points.front().y}, dir{1, 0};
            if (!pieces.empty()) {
                point = pieces[piece].at((s - start) / pieces[piece].length);
                dir = directionOf(pieces[piece]);
            }
            const double dx = std::max({rect_.x - point.first, point.first - rect_.right(), 0.0}), dy = std::max({rect_.y - point.second, point.second - rect_.bottom(), 0.0});
            const double far = std::hypot(dx, dy) - (distance + t.scale * std::hypot(w, h) / 2 + 1);
            if (far <= 0) {
                if (tilesLeft-- == 0) return false;
                const double angle = upright ? 0 : -std::atan2(dir.second, dir.first) * 180 / kPi + turn;
                out.push_back({point.first + dir.second * distance, point.second - dir.first * distance, t.scale, static_cast<float>(angle), alternate && t.index % 2 == 0,
                               jitter_.offsets(number, t.index)});
            } else if (steady(t.scale)) {
                // Le centre avance au plus d'un pixel par pixel de tracé : les carreaux des far pixels suivants manquent tous la zone
                if (const double n = std::floor(far / (step(t.scale) * stretch)); n >= 1) {
                    t.at += n * step(t.scale);
                    t.index += static_cast<int64_t>(n);
                    continue;
                }
            }
            t = next(t);
        }
        return true;
    }

    bool alongPath()
    {
        if (!fill_.path) return true;
        size_t tiles = kMaxPathTiles, steps = kMaxPathSteps;
        std::vector<Placed> placed;
        for (size_t i = 0; i < fill_.path->size(); ++i)
            if (!layAlong((*fill_.path)[i], static_cast<int64_t>(i), tiles, steps, placed)) return false;
        paint(placed);
        return true;
    }

    // Des carreaux à la suite sur la spirale r = b θ, du centre de la zone de travail vers l'extérieur
    void spiral()
    {
        const double cx = canvas_.x + canvas_.w / 2.0, cy = canvas_.y + canvas_.h / 2.0;
        const double b = std::max(th_ + value("ringSpacing"), 1.0) / kTau, pitch = std::max(tw_ + value("patternSpacing"), 1.0);
        const bool upright = on("keepUpright");
        const auto arc = [b](double t) { return 0.5 * b * (t * std::sqrt(1 + t * t) + std::asinh(t)); };
        // L'angle à la longueur s : Newton, en partant d'au-dessus
        const auto angleAt = [&](double s) {
            if (!(s > 0)) return 0.0;
            double t = std::min(s / b, std::sqrt(2 * s / b));
            for (int i = 0; i < 64; ++i) {
                const double n = std::max(t - (arc(t) - s) / (b * std::sqrt(1 + t * t)), 0.0);
                const bool done = std::abs(t - n) <= 1e-12 * (1 + t);
                t = n;
                if (done) break;
            }
            return t;
        };
        const double reach = std::hypot(tw_, th_) / 2, inner = std::min(tw_, th_) / 2;
        double far = 0;
        for (const int x : {rect_.x, rect_.right()})
            for (const int y : {rect_.y, rect_.bottom()}) far = std::max(far, std::hypot(x - cx, y - cy));
        const double last = std::ceil(arc((far + reach) / b) / pitch);
        std::vector<double> table;
        if (last < static_cast<double>(kMaxTable))
            for (int n = 0; n <= static_cast<int>(last); ++n) table.push_back(angleAt(n * pitch));
        const auto angleOf = [&](int64_t n) { return n < static_cast<int64_t>(table.size()) ? table[static_cast<size_t>(n)] : angleAt(static_cast<double>(n) * pitch); };
        const auto place = [&](Tile& tile, int64_t n) {
            const double t = angleOf(n), r = b * t, s = std::sin(t), c = std::cos(t);
            tile.place(cx + r * c, cy - r * s, upright ? 0 : static_cast<float>(std::atan2(b * s + r * c, b * c - r * s) * 180 / kPi));
        };
        // Écart d'angle, de part et d'autre du pixel, où la courbe peut être à portée ; négatif : nulle part
        const auto window = [](double r, double within, double near, double beyond) {
            near = std::max(near, 1e-9);
            if (r <= 0 || beyond < near) return kPi;
            const auto bound = [&](double rho) { return (r * r + rho * rho - within * within) / (2 * r * rho); };
            const double least = std::min({bound(near), bound(beyond), bound(std::clamp(std::sqrt(std::max(r * r - within * within, 0.0)), near, beyond))});
            return least > 1 ? -1.0 : least > -1 ? std::acos(least) : kPi;
        };
        // Les carreaux dont le centre peut être à portée d'un pixel, du dessus vers le dessous ; visit rend vrai pour arrêter
        const auto around = [&](double r, double phi, double within, const std::function<bool(int64_t)>& visit) {
            const double lo = std::max((r - within) / b, 0.0), hi = (r + within) / b;
            const int64_t first = ceilInt((lo - kPi - phi) / kTau);
            int64_t below = std::numeric_limits<int64_t>::max();
            for (int64_t k = floorInt((hi + kPi - phi) / kTau); k >= first; --k) {
                const double t = phi + kTau * static_cast<double>(k), half = window(r, within, b * (t - kPi), b * (t + kPi));
                if (half < 0) continue;
                const double from = std::max(t - half, lo), to = std::min(t + half, hi);
                if (from > to) continue;
                const int64_t n0 = std::max<int64_t>(floorInt(arc(from) / pitch), 0);
                const int64_t n1 = std::min(ceilInt(arc(to) / pitch), below - 1);
                below = std::min(below, n0);
                for (int64_t n = n1; n >= n0; --n)
                    if (visit(n)) return;
            }
        };
        eachPixel([&](Tile& tile, double x, double y) {
            const double r = std::hypot(x - cx, cy - y);
            double phi = std::atan2(cy - y, x - cx);
            if (phi < 0) phi += kTau;
            Stack stack;
            int tried = 0;
            around(r, phi, reach, [&](int64_t n) {
                if (++tried > kMaxTries || stack.full()) return true;
                place(tile, n);
                stack.add(tile, x, y, [&] { return jitter_.offsets(n, 0); });
                return false;
            });
            if (tried <= kMaxTries || stack.acc[3] >= 1) return stack.acc;
            // Trop de carreaux essayés : celui du dessus dont le centre est tout près tient lieu des autres
            tried = 0;
            around(r, phi, inner, [&](int64_t n) {
                if (++tried > kMaxTries) return true;
                const double t = angleOf(n);
                if (std::hypot(cx + b * t * std::cos(t) - x, cy - b * t * std::sin(t) - y) > inner) return false;
                place(tile, n);
                if (const Pixel q = tile.at(x, y); q[3] > 0) blendBehind(stack.acc, q, jitter_.offsets(n, 0));
                return true;
            });
            return stack.acc;
        });
    }

    // Application affine autour du centre d'une symétrie
    struct Map {
        double a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
        static Map turn(double degrees)
        {
            const double r = degrees * kPi / 180, s = std::sin(r), k = std::cos(r);
            return {k, -s, s, k};
        }
        // Le miroir de la droite à degrees de l'horizontale
        static Map mirror(double degrees)
        {
            const double r = 2 * degrees * kPi / 180, s = std::sin(r), k = std::cos(r);
            return {k, s, s, -k};
        }
        Map shifted(double dx, double dy) const { return {a, b, c, d, x + dx, y + dy}; }
        Map scaled(double k) const { return {a * k, b * k, c * k, d * k, x * k, y * k}; }
        Point apply(Point p) const { return {a * p.first + b * p.second + x, c * p.first + d * p.second + y}; }
        double stretch() const { return std::sqrt(std::abs(a * d - b * c)); }
        std::optional<Map> inverse() const
        {
            const double det = a * d - b * c;
            if (!std::isfinite(det) || std::abs(det) < 1e-12) return std::nullopt;
            const Map m{d / det, -b / det, -c / det, a / det};
            return Map{m.a, m.b, m.c, m.d, -(m.a * x + m.b * y), -(m.c * x + m.d * y)};
        }
    };
    // Une liste de copies (la dernière au-dessus), ou les copies reps répétées sur le réseau e1, e2 (une frise sans e2)
    struct Layout {
        std::vector<std::pair<int64_t, Map>> copies;
        std::vector<Map> reps;
        Point e1{};
        std::optional<Point> e2;
    };

    static Layout symmetryLayout(int kind, double a, const std::function<std::pair<int64_t, int64_t>(double)>& steps)
    {
        const double half = a / 2;
        const Map id, mx = Map::mirror(90), my = Map::mirror(0), r180 = Map::turn(180);
        const auto turns = [](int n) {
            std::vector<Map> out;
            for (int i = 0; i < n; ++i) out.push_back(Map::turn(i * 360.0 / n));
            return out;
        };
        const auto with = [](std::vector<Map> maps, std::initializer_list<double> degrees, double shift = 0) {
            for (const double d : degrees) maps.push_back(Map::mirror(d).shifted(shift, shift));
            return maps;
        };
        const auto numbered = [](const std::vector<Map>& maps) {
            Layout l;
            for (const Map& m : maps) l.copies.emplace_back(static_cast<int64_t>(l.copies.size()), m);
            return l;
        };
        // Agrandies de k et tournées à chaque pas, la plus grande dessous
        const auto dilations = [](double k, double degrees, std::pair<int64_t, int64_t> range) {
            Layout l;
            for (int64_t n = range.second; n >= std::max(range.first, range.second - 255); --n) {
                const auto step = static_cast<double>(n);
                l.copies.emplace_back(n, Map::turn(step * degrees).scaled(std::pow(k, step)));
            }
            return l;
        };
        const auto band = [a](std::vector<Map> reps) { return Layout{{}, std::move(reps), {a, 0}, {}}; };
        const auto grid = [a](Point e2, std::vector<Map> reps) { return Layout{{}, std::move(reps), {a, 0}, e2}; };
        const Point oblique{0.25 * a, a}, square{0, a}, centred{half, 0.75 * a}, hex{half, a * std::sqrt(3.0) / 2};
        switch (kind) {
        case 1: return numbered({id, mx});
        case 2: return numbered({id, r180});
        case 3: return numbered(turns(4));
        case 4: return {{}, {id}, {0, a}, {}};
        case 5: return {{}, {id, mx.shifted(0, half)}, {0, a}, {}};
        case 6: return dilations(1.5, 0, steps(1.5));
        case 7: return dilations(1.2, 30, {0, 11});
        case 8: return dilations(1.4, -90, {0, 7});
        case 9: return dilations(1.1, 20, steps(1.1));
        case 10: return band({id});
        case 11: return band({id, my.shifted(half, 0)});
        case 12: return band({id, mx});
        case 13: return band({id, my});
        case 14: return band({id, r180});
        case 15: return band({id, mx, my, r180});
        case 16: return band({id, mx, my.shifted(half, 0), r180.shifted(half, 0)});
        case 17: return grid(oblique, {id});
        case 18: return grid(oblique, {id, r180});
        case 19: return grid(square, {id, mx});
        case 20: return grid(square, {id, mx.shifted(0, half)});
        case 21: return grid(square, {id, mx, my, r180});
        case 22: return grid(centred, {id, mx});
        case 23: return grid(square, {id, r180, mx.shifted(half, 0), my.shifted(half, 0)});
        case 24: return grid(square, {id, r180, mx.shifted(half, half), my.shifted(half, half)});
        case 25: return grid(centred, {id, mx, my, r180});
        case 26: return grid(square, turns(4));
        case 27: return grid(square, with(turns(4), {0, 45, 90, 135}));
        case 28: return grid(square, with(turns(4), {0, 45, 90, 135}, half));
        case 29: return grid(hex, turns(3));
        case 30: return grid(hex, with(turns(3), {90, 30, 150}));
        case 31: return grid(hex, with(turns(3), {0, 60, 120}));
        case 32: return grid(hex, turns(6));
        default: return grid(hex, with(turns(6), {0, 30, 60, 90, 120, 150}));
        }
    }

    // Les points row·e2 + col·e1 du réseau à radius au plus de d
    template <class F> static void latticePoints(Point e1, const std::optional<Point>& e2, Point d, double radius, F hit)
    {
        const auto test = [&](int64_t row, int64_t col, Point q) {
            if (std::pow(d.first - q.first, 2) + std::pow(d.second - q.second, 2) <= radius * radius) hit(row, col, q);
        };
        if (!e2) {
            const double square = e1.first * e1.first + e1.second * e1.second, along = (d.first * e1.first + d.second * e1.second) / square, reach = radius / std::sqrt(square);
            for (int64_t col = ceilInt(along - reach); col <= floorInt(along + reach); ++col) test(0, col, {static_cast<double>(col) * e1.first, static_cast<double>(col) * e1.second});
            return;
        }
        const double det = e1.first * e2->second - e1.second * e2->first;
        const double i0 = e2->second / det, i1 = -e2->first / det, i2 = -e1.second / det, i3 = e1.first / det;
        const double fc = i0 * d.first + i1 * d.second, fr = i2 * d.first + i3 * d.second, sc = radius * std::hypot(i0, i1), sr = radius * std::hypot(i2, i3);
        for (int64_t row = ceilInt(fr - sr); row <= floorInt(fr + sr); ++row)
            for (int64_t col = ceilInt(fc - sc); col <= floorInt(fc + sc); ++col) {
                const auto r = static_cast<double>(row), c = static_cast<double>(col);
                test(row, col, {c * e1.first + r * e2->first, c * e1.second + r * e2->second});
            }
    }

    void symmetry()
    {
        struct Candidate {
            std::tuple<int64_t, int64_t, size_t> order; // le plus grand au-dessus
            int64_t row, col;                          // pour la dérive
            Map back;
            double stretch;
        };
        const double w = width_, h = height_, scale = value("patternScale"), hw = w * scale / 2, hh = h * scale / 2;
        const Point shift{value("translationAlongWidth") / 50 * hw, value("translationAlongHeight") / 50 * hh};
        // Le coin du motif sur un pixel entier : ses copies retournées et d'un quart de tour y tombent aussi
        const Point corner{std::floor(cx_ + shift.first - hw + 1e-9) - cx_, std::floor(cy_ + shift.second - hh + 1e-9) - cy_};
        const Point motif{corner.first + hw, corner.second + hh};
        const double radius = std::hypot(hw, hh), a = std::max({1.5 * std::hypot(shift.first, shift.second), 2 * radius, 1.0});
        const Rect region = rect_.united(canvas_);
        double reach = 0;
        for (const int x : {region.x, region.right()})
            for (const int y : {region.y, region.bottom()}) reach = std::max(reach, std::hypot(x - cx_, y - cy_));
        const double small = std::min(w, h) * scale, large = std::max(w, h) * scale;
        const Layout layout = symmetryLayout(static_cast<int>(std::lround(value("symmetryType"))), a, [&](double k) {
            const int64_t lo = floorInt(std::log(0.5 / large) / std::log(k)), hi = ceilInt(std::max(std::log(4 * (reach + 1) / small) / std::log(k), 0.0));
            return std::pair{std::min(lo, hi), hi};
        });
        struct Fixed {
            int64_t number;
            Map back;
            Point centre;
            double radius;
        };
        std::vector<Fixed> fixed;
        for (const auto& [n, m] : layout.copies)
            if (const auto back = m.inverse()) fixed.push_back({n, *back, m.apply(motif), radius * m.stretch()});
        std::vector<std::pair<Map, Point>> reps;
        for (const Map& m : layout.reps) reps.emplace_back(m.inverse().value_or(Map{}), m.apply(motif));

        PatternTile tile(colors_, 4, width_, height_, 1);
        const auto toTile = [&](Point q) { return Point{(q.first - corner.first) / scale, (q.second - corner.second) / scale}; };
        eachPixel([&](Tile&, double x, double y) {
            const Point p{x - cx_, y - cy_};
            thread_local std::vector<Candidate> found;
            found.clear();
            for (size_t k = 0; k < fixed.size(); ++k) {
                const Fixed& f = fixed[k];
                if (std::pow(p.first - f.centre.first, 2) + std::pow(p.second - f.centre.second, 2) <= f.radius * f.radius)
                    found.push_back({{0, 0, k}, 0, f.number, f.back, 1 / f.back.stretch()});
            }
            for (size_t k = 0; k < reps.size(); ++k) {
                const auto& [back, centre] = reps[k];
                latticePoints(layout.e1, layout.e2, {p.first - centre.first, p.second - centre.second}, radius, [&, k](int64_t row, int64_t col, Point off) {
                    if (found.size() >= static_cast<size_t>(kMaxLayers)) return;
                    const Point t = back.apply({-off.first, -off.second});
                    found.push_back({{row, col, k}, row, col * 64 + static_cast<int64_t>(k), {back.a, back.b, back.c, back.d, t.first, t.second}, 1});
                });
            }
            std::ranges::sort(found, std::greater{}, &Candidate::order);
            Pixel acc{};
            for (const Candidate& c : found) {
                if (acc[3] >= 1) break;
                const auto [u, v] = toTile(c.back.apply(p));
                if (!(u >= 0 && u < w && v >= 0 && v < h)) continue;
                // Une copie plus petite que le motif fait la moyenne des pixels sous celui du document
                const int taps = c.stretch * scale < 1 ? static_cast<int>(std::min(std::ceil(1 / (c.stretch * scale)), 4.0)) : 1;
                Pixel q{};
                for (int j = 0; j < taps; ++j)
                    for (int i = 0; i < taps; ++i) {
                        const auto [su, sv] = toTile(c.back.apply({p.first + (i + 0.5) / taps - 0.5, p.second + (j + 0.5) / taps - 0.5}));
                        const Pixel s = tile.at(std::clamp(su, 0.5, w - 0.5), std::clamp(sv, 0.5, h - 0.5));
                        for (size_t e = 0; e < 4; ++e) q[e] += s[e];
                    }
                if (q[3] <= 0) continue;
                q = straight(q);
                q[3] /= static_cast<float>(taps * taps);
                blendBehind(acc, q, jitter_.offsets(c.row, c.col));
            }
            return acc;
        });
    }
};

} // namespace

double ScriptControl::clamp(double v) const { return std::isfinite(v) ? std::clamp(v, min, max) : value; }

std::vector<ScriptControl> scriptControls(PatternScript script, int width, int height)
{
    // Trois largeurs de motif d'écart au plus (deux et demie pour la spirale), et un recouvrement du petit côté moins 2 px
    const double lo = -std::max(std::min(width, height) - 2, 0), hi = 3.0 * width, ring = 2.5 * width;
    const ScriptControl scale{"patternScale", 1, 0.1, 1.25, 2}, color{"colorRandomness", 0.05, 0, 1, 2}, light{"brightnessRandomness", 0.1, 0, 1, 2};
    switch (script) {
    case PatternScript::BrickFill:
        return {scale, {"spacing", 0, lo, hi}, {"offsetBetweenRows", 50, -100, 100}, color, light, {"patternRotateAngle", 0, -180, 180}};
    case PatternScript::CrossWeave: return {scale, {"spacing", 0, lo, hi}, color, light};
    case PatternScript::PlaceAlongPath:
        return {scale,
                {"spacing", 0, -50, 150},
                {"adjustSpacingToFit", 0, 0, 1, 0, true},
                {"angleFromPath", 0, -90, 90},
                {"distanceFromPath", 0, 0, 200},
                {"alternatePatterns", 1, 0, 1, 0, true},
                {"scaleProgression", 100, 90, 110},
                {"skipSymbolRotation", 0, 0, 1, 0, true},
                color,
                light};
    case PatternScript::RandomFill:
        return {{"density", 2, 0.1, 10, 1}, {"minimumScaleFactor", 0.5, 0.1, 3, 2}, {"maximumScaleFactor", 1, 0.1, 3, 2}, {"maxDistanceFromPath", 20, 0, 250}, {"rotatePattern", 1, 0, 1, 0, true}, color, light};
    case PatternScript::Spiral:
        return {scale, {"ringSpacing", 0, lo, ring}, {"patternSpacing", 0, lo, ring}, {"keepUpright", 0, 0, 1, 0, true}, color, light};
    case PatternScript::SymmetryFill:
        return {{"symmetryType", kSymmetryTypes, 1, kSymmetryTypes}, {"patternScale", 1, 0.25, 1.25, 2}, {"translationAlongWidth", 75, -100, 100}, {"translationAlongHeight", 75, -100, 100}, color, light};
    }
    return {};
}

std::string_view scriptGreyedBy(PatternScript script, std::string_view key)
{
    if (script != PatternScript::PlaceAlongPath) return {};
    return key == "spacing" ? "adjustSpacingToFit" : key == "angleFromPath" ? "skipSymbolRotation" : "";
}

std::vector<ScriptLine> scriptLines(const Path& path)
{
    std::vector<ScriptLine> out;
    for (const Subpath& s : path.subpaths) out.push_back({flatten(s, 0.1), s.closed});
    return out;
}

std::optional<std::vector<std::array<float, 4>>> renderScripted(const ScriptedPattern& fill, const Pattern& pattern, const DocumentColor* c, Rect rect, Rect canvas,
                                                                double cx, double cy)
{
    if (rect.empty() || !pattern.valid()) return std::vector<std::array<float, 4>>{};
    Scripted scripted(fill, pattern, c, rect, canvas, cx, cy);
    if (!scripted.render()) return std::nullopt;
    return scripted.take();
}

Rect fillScripted(Plane& layer, Rect canvas, const Pattern& pattern, const ScriptedPattern& script, const Mask& selection, const FillOptions& options, bool gray, bool* tooMany,
                  std::optional<Rect> where)
{
    const Rect frame = selection.empty() ? canvas : selection.bounds(), area = selection.empty() ? where.value_or(canvas) : frame.intersected(canvas);
    const std::shared_ptr<const DocumentColor> c = layer.pixels.color();
    const auto tiles = renderScripted(script, pattern, c.get(), area, canvas, frame.x + frame.w / 2.0, frame.y + frame.h / 2.0);
    if (tooMany) *tooMany = !tiles;
    if (!tiles || tiles->empty()) return {};
    const auto row = [&](int x, int y) { return &(*tiles)[static_cast<size_t>(y - area.y) * static_cast<size_t>(area.w) + static_cast<size_t>(x - area.x)]; };
    // Un masque ou une couche prend le gris des carreaux ; le vide entre eux n'y change rien
    if (c)
        return paintRowsExact(layer, area, selection, options, PaintMix::Fill, [&](int y, int x, int n, PaintColor* out) {
            const Pixel* in = row(x, y);
            for (int i = 0; i < n; ++i) out[i] = PaintColor::of(*c, in[i]);
        });
    return paintRows(layer, area, selection, options, [&](int y, int x, int n, uint8_t* out) {
        const Pixel* in = row(x, y);
        for (int i = 0; i < n; ++i, out += 4) {
            const auto byte = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255 + 0.5f); };
            const float a = in[i][3];
            Rgba8 q{byte(in[i][0]), byte(in[i][1]), byte(in[i][2]), 255};
            if (gray) q = maskGray(q);
            out[0] = byte(static_cast<float>(q.r) / 255 * a);
            out[1] = byte(static_cast<float>(q.g) / 255 * a);
            out[2] = byte(static_cast<float>(q.b) / 255 * a);
            out[3] = byte(a);
        }
    });
}

} // namespace img

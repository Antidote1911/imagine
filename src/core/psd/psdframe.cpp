// Format pcFr de PhotoCraft (crates/doc/src/frame.rs et vector.rs). Le tracé se trouve
// dans le carré unité et la matrice le place dans le document.
#include "psdmap.h"

#include "../json.h"

#include <algorithm>
#include <cmath>

namespace img::psd {
namespace {
using J = json::Value;
constexpr size_t kMaxFrameBytes = 8 << 20;
constexpr const char* ops[] = {"Combine", "Subtract", "Intersect", "Exclude"};
constexpr const char* aligns[] = {"Inside", "Center", "Outside"};
constexpr const char* caps[] = {"Butt", "Round", "Square"};
constexpr const char* joins[] = {"Miter", "Round", "Bevel"};

J strokeJson(const ShapeStroke& s)
{
    J::Array dashes;
    for (float dash : s.dashes) dashes.emplace_back(dash);
    J rgb = J::object({{"mode", "Rgb"}, {"c", J::array({s.color[0], s.color[1], s.color[2], 0})}, {"alpha", 1}});
    return J::object({{"width", s.width}, {"paint", J::object({{"Solid", std::move(rgb)}})}, {"opacity", s.opacity},
                      {"align", aligns[int(s.align)]}, {"cap", caps[int(s.cap)]}, {"join", joins[int(s.join)]},
                      {"miter_limit", s.miterLimit}, {"dashes", J::array(std::move(dashes))}, {"dash_offset", s.dashOffset}});
}

bool finite(double v, double limit) { return std::isfinite(v) && std::abs(v) <= limit; }

const J& field(const J& object, const char* name)
{
    static const J empty;
    if (const J* value = object.find(name)) return *value;
    return empty;
}

template <class E, size_t N>
bool readChoice(const J& item, const char* key, const char* const (&names)[N], E& result)
{
    const J* v = item.find(key);
    if (!v) return true;
    if (!v->isString()) return false;
    for (size_t i = 0; i < N; ++i)
        if (v->toString() == names[i]) {
            result = static_cast<E>(i);
            return true;
        }
    return false;
}

bool readStroke(const J& item, ShapeStroke& s)
{
    if (!item.isObject()) return false;
    s.width = 3;
    s.align = StrokeAlign::Center;
    const auto number = [&](const char* key, float& to, double min, double max) {
        const auto* v = item.find(key);
        if (!v) return true;
        if (!v->isNumber() || !(v->toNumber() >= min && v->toNumber() <= max)) return false;
        to = static_cast<float>(v->toNumber());
        return true;
    };
    if (!number("width", s.width, 0, 1000) || !number("opacity", s.opacity, 0, 1) ||
        !number("miter_limit", s.miterLimit, 1, 1000000) || !number("dash_offset", s.dashOffset, -1000000, 1000000) ||
        !readChoice(item, "align", aligns, s.align) || !readChoice(item, "join", joins, s.join) || !readChoice(item, "cap", caps, s.cap)) return false;
    if (const auto* dashes = item.find("dashes")) {
        if (!dashes->isArray() || dashes->items().size() > 4096) return false;
        for (const J& d : dashes->items()) {
            if (!d.isNumber() || !finite(d.toNumber(), 1000000) || d.toNumber() < 0) return false;
            s.dashes.push_back(static_cast<float>(d.toNumber()));
        }
    }
    if (!item.find("paint")) return true;
    const auto& color = field(field(item, "paint"), "Solid");
    const auto& mode = field(color, "mode").toString();
    const auto& values = field(color, "c").items();
    const auto& alpha = field(color, "alpha");
    if ((mode != "Rgb" && mode != "Grayscale") || values.size() != 4 || !alpha.isNumber() || !finite(alpha.toNumber(), 1) || alpha.toNumber() < 0)
        return false;
    for (size_t k = 0; k < 3; ++k) {
        const J& v = values[mode == "Rgb" ? k : 0];
        if (!v.isNumber() || !finite(v.toNumber(), 1) || v.toNumber() < 0) return false;
        s.color[k] = static_cast<float>(v.toNumber());
    }
    s.opacity *= static_cast<float>(alpha.toNumber());
    return true;
}
} // namespace

Bytes writeFrame(const Layer& layer)
{
    if (!layer.group || !layer.frame || !layer.vmask) return {};
    const Path& path = layer.vmask->path;
    const auto bounds = path.controlBounds();
    if (!bounds || path.subpaths.size() > 4096) return {};
    const auto [x, y, right, bottom] = *bounds;
    const double w = right - x, h = bottom - y;
    if (!finite(x, 600000) || !finite(y, 600000) || !finite(right, 600000) || !finite(bottom, 600000) ||
        w < 0.01 || h < 0.01 || w > 300000 || h > 300000 || (layer.stroke && !finite(layer.stroke->width, 1000))) return {};
    const auto point = [=](PathPoint p) { return J::object({{"x", (p.x - x) / w}, {"y", (p.y - y) / h}}); };
    J::Array subpaths;
    size_t count = 0;
    for (const Subpath& sub : path.subpaths) {
        count += sub.knots.size();
        if (count > 100000) return {};
        J::Array knots;
        for (const Knot& k : sub.knots)
            knots.push_back(J::object({{"anchor", point(k.anchor)}, {"in_ctrl", point(k.in)}, {"out_ctrl", point(k.out)}, {"smooth", k.smooth}}));
        subpaths.push_back(J::object({{"closed", sub.closed}, {"knots", J::array(std::move(knots))}, {"op", ops[int(sub.op)]}}));
    }
    J outline = J::object({{"subpaths", J::array(std::move(subpaths))}, {"fill_rule", path.rule == FillRule::EvenOdd ? "EvenOdd" : "NonZero"},
                           {"inverted", layer.vmask->inverted}});
    const auto data = J::object({{"path", std::move(outline)}, {"transform", J::object({{"m", J::array({w, 0, 0, h, x, y})}})},
                                 {"stroke", layer.stroke ? strokeJson(*layer.stroke) : J()}}).dump();
    if (data.size() > kMaxFrameBytes) return {};
    return {data.begin(), data.end()};
}

std::optional<FrameInfo> readFrame(View data)
{
    if (data.empty() || data.size() > kMaxFrameBytes) return {};
    while (!data.empty() && data.back() == 0) data = data.first(data.size() - 1);
    if (data.empty()) return {};
    const auto root = json::parse({reinterpret_cast<const char*>(data.data()), data.size()});
    if (!root) return {};
    const auto& matrix = field(field(*root, "transform"), "m").items();
    if (matrix.size() != 6) return {};
    std::array<double, 6> m;
    for (size_t i = 0; i < m.size(); ++i) {
        if (!matrix[i].isNumber() || !finite(matrix[i].toNumber(), 600000)) return {};
        m[i] = matrix[i].toNumber();
    }
    const auto [a, b, c, d, x, y] = m;
    const auto lengthOk = [](double n) { return n >= 0.01 && n <= 300000; };
    if (std::abs(a * d - b * c) < 1.e-12 || !lengthOk(std::hypot(a, b)) || !lengthOk(std::hypot(c, d))) return {};
    const auto map = [&](double u, double v) { return PathPoint{u * a + v * c + x, u * b + v * d + y}; };
    for (int u : {0, 1})
        for (int v : {0, 1}) {
            const PathPoint p = map(u, v);
            if (!finite(p.x, 600000) || !finite(p.y, 600000)) return {};
        }
    const auto point = [&](const J& item, PathPoint& p) {
        const auto& u = field(item, "x");
        const auto& v = field(item, "y");
        if (!u.isNumber() || !v.isNumber() || !finite(u.toNumber(), 10) || !finite(v.toNumber(), 10)) return false;
        p = map(u.toNumber(), v.toNumber());
        return finite(p.x, 600000) && finite(p.y, 600000);
    };
    FrameInfo result;
    const auto& path = field(*root, "path");
    const auto& paths = field(path, "subpaths").items();
    if (paths.empty() || paths.size() > 4096) return {};
    constexpr const char* rules[] = {"NonZero", "EvenOdd"};
    if (!readChoice(path, "fill_rule", rules, result.path.rule)) return {};
    if (const auto* inverted = path.find("inverted")) {
        if (!inverted->isBool()) return {};
        result.inverted = inverted->toBool();
    }
    size_t count = 0;
    for (const auto& sub : paths) {
        const auto& closed = field(sub, "closed");
        const auto& knots = field(sub, "knots");
        if (!closed.isBool() || !knots.isArray()) return {};
        count += knots.items().size();
        if (count > 100000) return {};
        Subpath s;
        s.closed = closed.toBool();
        if (!readChoice(sub, "op", ops, s.op)) return {};
        for (const auto& k : knots.items()) {
            Knot knot;
            if (!point(field(k, "anchor"), knot.anchor) || !point(field(k, "in_ctrl"), knot.in) || !point(field(k, "out_ctrl"), knot.out)) return {};
            if (const auto* smooth = k.find("smooth")) {
                if (!smooth->isBool()) return {};
                knot.smooth = smooth->toBool();
            }
            s.knots.push_back(knot);
        }
        result.path.subpaths.push_back(std::move(s));
    }
    if (result.path.empty()) return {};
    const auto& stroke = field(*root, "stroke");
    if (!stroke.isNull() && !readStroke(stroke, result.stroke.emplace())) return {};
    return result;
}
} // namespace img::psd

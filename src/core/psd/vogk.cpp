#include "vogk.h"

#include "descriptor.h"
#include "psdstyle.h"

#include <cmath>

namespace img::psd {

namespace {

std::optional<std::array<double, 4>> rectOf(const Descriptor& o)
{
    const Descriptor* b = o.obj("keyOriginShapeBBox");
    if (!b) return std::nullopt;
    const auto t = b->number("Top "), l = b->number("Left"), bt = b->number("Btom"), r = b->number("Rght");
    if (!t || !l || !bt || !r) return std::nullopt;
    return std::array<double, 4>{*l, *t, *r - *l, *bt - *t};
}

std::optional<std::array<double, 2>> pointOf(const Descriptor& d, std::string_view key)
{
    const Descriptor* p = d.obj(key);
    if (!p) return std::nullopt;
    const auto h = p->number("Hrzn"), v = p->number("Vrtc");
    if (!h || !v) return std::nullopt;
    return std::array<double, 2>{*h, *v};
}

// La transformation Trnf subie depuis le tracé laisse le cadre sur ses axes (uniform : à la même échelle)
bool axisAligned(const Descriptor& o, bool uniform)
{
    const Descriptor* t = o.obj("Trnf");
    if (!t) return true;
    const double xx = t->number("xx", 1), xy = t->number("xy", 0), yx = t->number("yx", 0), yy = t->number("yy", 1);
    const bool even = !uniform || std::abs(xx - yy) <= 1e-9 * std::max(std::abs(xx), 1.0);
    return std::abs(xy) < 1e-9 && std::abs(yx) < 1e-9 && xx > 0 && yy > 0 && even;
}

bool untransformed(const Descriptor& o)
{
    const Descriptor* t = o.obj("Trnf");
    if (!t) return true;
    const std::pair<const char*, double> id[] = {{"xx", 1}, {"xy", 0}, {"yx", 0}, {"yy", 1}, {"tx", 0}, {"ty", 0}};
    for (const auto& [k, v] : id)
        if (std::abs(t->number(k, v) - v) >= 1e-9) return false;
    return true;
}

// Les coins écrits (keyOriginBoxCorners) sont ceux du cadre
bool cornersOnBox(const Descriptor& o, const std::array<double, 4>& rect)
{
    const Descriptor* c = o.obj("keyOriginBoxCorners");
    if (!c) return true;
    const auto [x, y, w, h] = rect;
    const std::pair<const char*, std::array<double, 2>> want[] = {
        {"rectangleCornerA", {x, y}}, {"rectangleCornerB", {x + w, y}}, {"rectangleCornerC", {x + w, y + h}}, {"rectangleCornerD", {x, y + h}}};
    for (const auto& [k, p] : want) {
        const auto q = pointOf(*c, k);
        if (!q || std::abs((*q)[0] - p[0]) >= 1e-3 || std::abs((*q)[1] - p[1]) >= 1e-3) return false;
    }
    return true;
}

std::optional<std::array<double, 4>> liveBox(const Descriptor& o, bool uniform)
{
    const auto rect = rectOf(o);
    if (!rect || !axisAligned(o, uniform) || !cornersOnBox(o, *rect)) return std::nullopt;
    return rect;
}

bool finite(const LiveShape& s)
{
    for (double v : s.rect) if (!std::isfinite(v)) return false;
    for (double v : s.radii) if (!std::isfinite(v)) return false;
    return std::isfinite(s.from[0]) && std::isfinite(s.from[1]) && std::isfinite(s.to[0]) && std::isfinite(s.to[1]) && std::isfinite(s.weight);
}

} // namespace

std::optional<LiveShape> liveFromVogk(View data)
{
    if (data.size() < 4) return std::nullopt;
    const auto d = versionedPrefix(data.subspan(4));
    if (!d) return std::nullopt;
    const std::vector<Value>* list = d->list("keyDescriptorList");
    if (!list || list->size() != 1 || !(*list)[0].desc()) return std::nullopt;
    const Descriptor& o = *(*list)[0].desc();
    if (o.flag("keyShapeInvalidated", false)) return std::nullopt;
    const Value* type = o.get("keyOriginType");
    if (!type || type->type != Value::Type::Integer) return std::nullopt;
    std::optional<LiveShape> out;
    switch (static_cast<int>(type->number)) {
    case 1:
        if (const auto r = liveBox(o, false)) out = liveRect((*r)[0], (*r)[1], (*r)[2], (*r)[3], {});
        break;
    case 2: {
        const Descriptor* r = o.obj("keyOriginRRectRadii");
        if (!r) break;
        const std::array<double, 4> radii{r->number("topLeft", 0), r->number("topRight", 0), r->number("bottomRight", 0), r->number("bottomLeft", 0)};
        // Un angle arrondi mis à l'échelle inégalement n'est plus circulaire : un rayon ne le dit plus
        const bool round = radii[0] != 0 || radii[1] != 0 || radii[2] != 0 || radii[3] != 0;
        if (const auto b = liveBox(o, round)) out = liveRect((*b)[0], (*b)[1], (*b)[2], (*b)[3], radii);
        break;
    }
    case 5:
        if (const auto r = liveBox(o, false)) out = liveEllipse((*r)[0], (*r)[1], (*r)[2], (*r)[3]);
        break;
    case 4: {
        if (!untransformed(o)) break;
        const auto from = pointOf(o, "keyOriginLineStart"), to = pointOf(o, "keyOriginLineEnd");
        if (!from || !to) break;
        const double weight = o.number("keyOriginLineWeight", 1);
        const bool start = o.flag("keyOriginLineArrowSt", false), end = o.flag("keyOriginLineArrowEnd", false);
        double width = o.number("keyOriginLineArrWdth", 0), length = o.number("keyOriginLineArrLngth", 0), concavity = o.number("keyOriginLineArrConc", 0);
        if (start || end || width > 0 || length > 0) {
            // Des tailles de pointes absentes ou invalides n'empêchent pas de modifier ensuite (PhotoCraft)
            if (!(std::isfinite(width) && width >= 1)) width = 52;
            if (!(std::isfinite(length) && length >= 1)) length = 50;
            concavity = std::isfinite(concavity) ? std::clamp(concavity, -50.0, 50.0) : 0;
            out = liveLine(*from, *to, weight, start, end, width, length, concavity);
        } else {
            out = liveLine(*from, *to, weight);
        }
        break;
    }
    default: break;
    }
    if (out && !finite(*out)) return std::nullopt;
    return out;
}

std::optional<Bytes> vogkBytes(const LiveShape& s, double dpi)
{
    const auto px = [](double v) { return Value::unit("#Pxl", v); };
    const auto bbox = [&](const std::array<double, 4>& r) {
        return Value::obj(Descriptor("unitRect")
                              .with("unitValueQuadVersion", Value::integer(1))
                              .with("Top ", px(r[1]))
                              .with("Left", px(r[0]))
                              .with("Btom", px(r[1] + r[3]))
                              .with("Rght", px(r[0] + r[2])));
    };
    const auto base = [&](int type) { return Descriptor("null").with("keyOriginType", Value::integer(type)).with("keyOriginResolution", Value::dbl(dpi)); };
    Descriptor o;
    switch (s.kind) {
    case LiveShape::Kind::Rect:
        if (s.radii == std::array<double, 4>{}) {
            o = base(1).with("keyOriginShapeBBox", bbox(s.rect));
        } else {
            o = base(2)
                    .with("keyOriginRRectRadii", Value::obj(Descriptor("radii")
                                                                .with("unitValueQuadVersion", Value::integer(1))
                                                                .with("topRight", px(s.radii[1]))
                                                                .with("topLeft", px(s.radii[0]))
                                                                .with("bottomLeft", px(s.radii[3]))
                                                                .with("bottomRight", px(s.radii[2]))))
                    .with("keyOriginShapeBBox", bbox(s.rect));
        }
        break;
    case LiveShape::Kind::Ellipse: o = base(5).with("keyOriginShapeBBox", bbox(s.rect)); break;
    case LiveShape::Kind::Line: {
        const auto pnt = [](const std::array<double, 2>& p) { return Value::obj(Descriptor("Pnt ").with("Hrzn", Value::dbl(p[0])).with("Vrtc", Value::dbl(p[1]))); };
        const std::array<double, 4> r{std::min(s.from[0], s.to[0]), std::min(s.from[1], s.to[1]), std::abs(s.from[0] - s.to[0]), std::abs(s.from[1] - s.to[1])};
        const bool arrows = s.arrows();
        o = base(4)
                .with("keyOriginShapeBBox", bbox(r))
                .with("keyOriginLineEnd", pnt(s.to))
                .with("keyOriginLineStart", pnt(s.from))
                .with("keyOriginLineWeight", Value::dbl(s.weight))
                .with("keyOriginLineArrowSt", Value::boolean(arrows && s.arrowStart))
                .with("keyOriginLineArrowEnd", Value::boolean(arrows && s.arrowEnd))
                .with("keyOriginLineArrWdth", Value::dbl(arrows ? s.arrowWidth : 0))
                .with("keyOriginLineArrLngth", Value::dbl(arrows ? s.arrowLength : 0))
                .with("keyOriginLineArrConc", Value::integer(arrows ? static_cast<int32_t>(std::lround(s.arrowConcavity)) : 0));
        break;
    }
    case LiveShape::Kind::Triangle:
    case LiveShape::Kind::Polygon: return std::nullopt;
    }
    o.with("keyOriginIndex", Value::integer(0));
    const Descriptor d = Descriptor("null").with("keyDescriptorList", Value::listOf({Value::obj(o)}));
    Bytes out{0, 0, 0, 1};
    const Bytes body = versionedBytes(d);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

} // namespace img::psd

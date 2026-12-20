#include "psdstyle.h"

#include <algorithm>
#include <cmath>

// Tracés, masques vectoriels et contours de forme.
namespace img::psd {
namespace {

constexpr size_t kRecord = 26;
enum Selector : uint16_t { ClosedLength = 0, ClosedLinked = 1, ClosedUnlinked = 2, OpenLength = 3, OpenLinked = 4, OpenUnlinked = 5, FillRuleRecord = 6, InitialFill = 8 };
enum VmskFlag : uint32_t { Invert = 1, NotLinked = 2, Disabled = 4 };

constexpr int kJoin = -1;

int opCode(PathOp op)
{
    switch (op) {
    case PathOp::Exclude: return 0;
    case PathOp::Combine: return 1;
    case PathOp::Subtract: return 2;
    case PathOp::Intersect: return 3;
    }
    return 1;
}

double area(const Subpath& s)
{
    double a = 0;
    for (size_t i = 0; i < s.knots.size(); ++i) {
        const PathPoint &p = s.knots[i].anchor, &q = s.knots[(i + 1) % s.knots.size()].anchor;
        a += p.x * q.y - q.x * p.y;
    }
    return a;
}

// Contour joint au précédent (trou d'une lettre, par exemple) : rempli avec lui dans Photoshop, seul chez nous. Tourné
// dans l'autre sens il le perce, dans le même sens il s'y ajoute.
PathOp joined(const Subpath& head, const Subpath& s)
{
    const bool same = (area(head) < 0) == (area(s) < 0);
    if (same) return head.op;
    switch (head.op) {
    case PathOp::Combine: return PathOp::Subtract;
    case PathOp::Subtract: return PathOp::Combine;
    default: return PathOp::Exclude;
    }
}

Value strokeEnum(const char* type, const char* v) { return Value::enumeration(type, v); }

} // namespace

Path parsePath(View records, int width, int height, bool* initialFill)
{
    Path p;
    std::vector<bool> join;
    if (initialFill) *initialFill = false;
    size_t remaining = 0;
    bool fillSeen = false;
    for (size_t at = 0; at + kRecord <= records.size(); at += kRecord) {
        Reader r(records.subspan(at, kRecord));
        const int selector = r.u16();
        if (selector == ClosedLength || selector == OpenLength) {
            remaining = r.u16();
            const int op = r.i16();
            Subpath s;
            s.closed = selector == ClosedLength;
            s.op = op == 0 ? PathOp::Exclude : op == 2 ? PathOp::Subtract : op == 3 ? PathOp::Intersect : PathOp::Combine;
            p.subpaths.push_back(std::move(s));
            join.push_back(op == kJoin);
        } else if (selector >= ClosedLinked && selector <= OpenUnlinked) {
            const bool closed = selector <= ClosedUnlinked;
            if (remaining == 0 && (p.subpaths.empty() || p.subpaths.back().closed != closed)) {
                p.subpaths.emplace_back();
                p.subpaths.back().closed = closed;
                join.push_back(true);
            }
            if (remaining) --remaining;
            const auto point = [&] {
                const double y = r.i32() / 16777216.0, x = r.i32() / 16777216.0;
                return PathPoint{x * width, y * height};
            };
            Knot k;
            k.in = point();
            k.anchor = point();
            k.out = point();
            k.smooth = selector == ClosedLinked || selector == OpenLinked;
            p.subpaths.back().knots.push_back(k);
        } else if (selector == InitialFill && !fillSeen) {
            fillSeen = true;
            if (initialFill) *initialFill = r.u16() != 0;
        }
    }
    size_t head = 0;
    for (size_t i = 0; i < p.subpaths.size(); ++i) {
        if (!join[i] || i == 0) head = i;
        else p.subpaths[i].op = joined(p.subpaths[head], p.subpaths[i]);
    }
    return p;
}

Bytes writePath(const Path& p, int width, int height, bool initialFill)
{
    Writer w;
    const auto record = [&](int selector, std::initializer_list<int> words) {
        const size_t start = w.out.size();
        w.u16(static_cast<uint16_t>(selector));
        for (const int v : words) w.i16(v);
        w.out.resize(start + kRecord, 0);
    };
    record(FillRuleRecord, {});
    record(InitialFill, {initialFill ? 1 : 0});
    const double sx = std::max(width, 1), sy = std::max(height, 1);
    const auto fixed = [&](double v) { w.i32(static_cast<int32_t>(std::lround(std::clamp(v, -127.9, 127.9) * 16777216))); };
    for (const Subpath& s : p.subpaths) {
        const size_t n = std::min<size_t>(s.knots.size(), 0xffff);
        record(s.closed ? ClosedLength : OpenLength, {static_cast<int>(n), opCode(s.op), 1});
        for (size_t i = 0; i < n; ++i) {
            const Knot& k = s.knots[i];
            w.u16(static_cast<uint16_t>((s.closed ? ClosedLinked : OpenLinked) + (k.smooth ? 0 : 1)));
            for (const PathPoint& q : {k.in, k.anchor, k.out}) {
                fixed(q.y / sy);
                fixed(q.x / sx);
            }
        }
    }
    return std::move(w.out);
}

std::optional<VectorMask> parseVectorMask(View data, int width, int height)
{
    if (data.size() < 8) return std::nullopt;
    Reader r(data);
    r.skip(4);
    const uint32_t flags = r.u32();
    VectorMask m;
    bool initial = false;
    m.path = parsePath(r.rest(), width, height, &initial);
    m.enabled = !(flags & Disabled);
    m.linked = !(flags & NotLinked);
    if (m.path.subpaths.empty()) {
        // Sans contour, le remplissage de départ dit si tout est montré, comme chez nous un tracé vide non inversé.
        m.inverted = initial == ((flags & Invert) != 0);
        return m;
    }
    // Un premier contour « Soustraire » part d'un fond plein : le même tracé, inversé, les autres opérations échangées.
    const bool lead = m.path.subpaths.front().op == PathOp::Subtract;
    if (lead) {
        for (Subpath& s : m.path.subpaths)
            s.op = s.op == PathOp::Combine ? PathOp::Subtract : s.op == PathOp::Subtract ? PathOp::Combine : s.op;
    }
    m.inverted = lead != ((flags & Invert) != 0);
    return m;
}

Bytes writeVectorMask(const VectorMask& m, int width, int height)
{
    Writer w;
    const bool none = m.path.subpaths.empty();
    w.u32(3);
    w.u32((!m.enabled ? Disabled : 0u) | (!m.linked ? NotLinked : 0u) | (m.inverted && !none ? Invert : 0u));
    Path p = m.path;
    // Notre premier contour agit toujours comme « Combiner », celui de Photoshop non.
    if (!none && p.subpaths.front().op == PathOp::Subtract) p.subpaths.front().op = PathOp::Combine;
    w.bytes(writePath(p, width, height, none && !m.inverted));
    return std::move(w.out);
}

std::optional<StrokeInfo> parseStroke(View data, const Context& c)
{
    const auto d = versionedPrefix(data);
    if (!d) return std::nullopt;
    StrokeInfo info;
    info.fillEnabled = d->flag("fillEnabled", true);
    if (!d->flag("strokeEnabled", false)) return info;
    ShapeStroke s;
    const std::string cap = d->enumValue("strokeStyleLineCapType"), join = d->enumValue("strokeStyleLineJoinType"),
                      align = d->enumValue("strokeStyleLineAlignment");
    s.cap = cap == "strokeStyleRoundCap" ? LineCap::Round : cap == "strokeStyleSquareCap" ? LineCap::Square : LineCap::Butt;
    s.join = join == "strokeStyleRoundJoin" ? LineJoin::Round : join == "strokeStyleBevelJoin" ? LineJoin::Bevel : LineJoin::Miter;
    s.align = align == "strokeStyleAlignInside" ? StrokeAlign::Inside : align == "strokeStyleAlignOutside" ? StrokeAlign::Outside : StrokeAlign::Center;
    if (const Value* w = d->get("strokeStyleLineWidth"); w && w->isNumber()) {
        const double per = w->type != Value::Type::Unit ? 1 : w->text == "#Pnt" ? c.dpi / 72 : w->text == "#Mlm" ? c.dpi / 25.4 : 1;
        s.width = static_cast<float>(w->number * per);
    }
    if (const auto* l = d->list("strokeStyleLineDashSet"))
        for (const Value& v : *l)
            if (v.isNumber() && s.dashes.size() < 64) s.dashes.push_back(static_cast<float>(v.number));
    s.miterLimit = static_cast<float>(d->number("strokeStyleMiterLimit", 100));
    s.dashOffset = static_cast<float>(d->number("strokeStyleLineDashOffset", 0));
    s.opacity = std::clamp(static_cast<float>(d->number("strokeStyleOpacity", 100)) / 100, 0.f, 1.f);
    if (const Descriptor* paint = d->obj("strokeStyleContent")) {
        const bool solid = paint->classId == "solidColorLayer" || paint->get("Clr ");
        const bool gradient = !solid && (paint->classId == "gradientLayer" || paint->get("Grad"));
        if (const auto f = fillFromDesc(solid ? "SoCo" : gradient ? "GdFl" : "PtFl", *paint, c)) {
            if (f->kind == FillContent::Kind::Solid) {
                s.color = f->color;
            } else {
                s.paint = std::make_shared<const FillContent>(*f);
                if (gradient && !f->stops.empty()) s.color = f->stops.front().second;
            }
        }
    }
    for (const float v : {s.width, s.miterLimit, s.dashOffset})
        if (!std::isfinite(v)) return std::nullopt;
    info.stroke = std::move(s);
    return info;
}

Bytes writeStroke(const ShapeStroke* stroke, bool fillEnabled, Context& ctx)
{
    const ShapeStroke s = stroke ? *stroke : ShapeStroke{};
    std::vector<Value> dashes;
    for (const float v : s.dashes) dashes.push_back(Value::unit("#Nne", v));
    const char* cap = s.cap == LineCap::Round ? "strokeStyleRoundCap" : s.cap == LineCap::Square ? "strokeStyleSquareCap" : "strokeStyleButtCap";
    const char* join = s.join == LineJoin::Round ? "strokeStyleRoundJoin" : s.join == LineJoin::Bevel ? "strokeStyleBevelJoin" : "strokeStyleMiterJoin";
    const char* align = s.align == StrokeAlign::Inside    ? "strokeStyleAlignInside"
                        : s.align == StrokeAlign::Outside ? "strokeStyleAlignOutside"
                                                          : "strokeStyleAlignCenter";
    Descriptor paint("solidColorLayer");
    if (s.paint) {
        auto [key, desc] = fillToDesc(*s.paint, ctx);
        paint = std::move(desc);
        paint.classId = key == "GdFl" ? "gradientLayer" : key == "PtFl" ? "patternLayer" : "solidColorLayer";
    } else paint.with("Clr ", Value::obj(colorToDesc(s.color)));
    return versionedBytes(Descriptor("strokeStyle")
                              .with("strokeStyleVersion", Value::integer(2))
                              .with("strokeEnabled", Value::boolean(stroke != nullptr))
                              .with("fillEnabled", Value::boolean(fillEnabled))
                              .with("strokeStyleLineWidth", Value::unit("#Pxl", s.width))
                              .with("strokeStyleLineDashOffset", Value::unit("#Pnt", s.dashOffset))
                              .with("strokeStyleMiterLimit", Value::dbl(s.miterLimit))
                              .with("strokeStyleLineCapType", strokeEnum("strokeStyleLineCapType", cap))
                              .with("strokeStyleLineJoinType", strokeEnum("strokeStyleLineJoinType", join))
                              .with("strokeStyleLineAlignment", strokeEnum("strokeStyleLineAlignment", align))
                              .with("strokeStyleScaleLock", Value::boolean(false))
                              .with("strokeStyleStrokeAdjust", Value::boolean(false))
                              .with("strokeStyleLineDashSet", Value::listOf(std::move(dashes)))
                              .with("strokeStyleBlendMode", strokeEnum("BlnM", "Nrml"))
                              .with("strokeStyleOpacity", Value::unit("#Prc", s.opacity * 100))
                              .with("strokeStyleContent", Value::obj(std::move(paint)))
                              .with("strokeStyleResolution", Value::dbl(ctx.dpi)));
}

} // namespace img::psd

#include "clipsvg.h"

#include "core/livegradient.h"
#include "core/stroke.h"
#include "imageio.h"

#include <QCoreApplication>
#include <QHash>
#include <QLinearGradient>
#include <QMimeData>
#include <QPaintDevice>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QSvgRenderer>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace clipsvg {
namespace {

constexpr qsizetype kMaxBytes = 16 * 1024 * 1024;
constexpr qint64 kMaxPixels = 300'000'000;
constexpr int kMaxSide = 30000;
constexpr size_t kMaxItems = 10'000, kMaxKnots = 500'000;

const QLatin1String kMime("image/svg+xml");

QString say(const char* text) { return QCoreApplication::translate("MainWindow", text); }

QByteArray svgText(const QMimeData* data)
{
    if (!data->hasText()) return {};
    QByteArray text = data->text().toUtf8();
    if (text.startsWith("\xEF\xBB\xBF")) text.remove(0, 3);
    text = text.trimmed();
    return text.size() <= kMaxBytes && text.startsWith('<') && text.contains("<svg") ? text : QByteArray();
}

// Quelques lignes suffisent à un dessin pour se répéter un milliard de fois, par des <use> ou des motifs qui se contiennent : les
// éléments une fois les renvois suivis, bornés, comme la profondeur
bool explodes(const QByteArray& svg)
{
    constexpr double kMost = 1'000'000;
    constexpr int kDeep = 512;
    struct Node {
        double own = 0, all = -1; // all : -1 pas compté, -2 en cours
        std::vector<int> inside;
        std::vector<QString> refs;
    };
    std::vector<Node> nodes(1);
    QHash<QString, int> ids;
    std::vector<int> open{0}; // un élément sans id compte avec celui qui le contient
    static const QRegularExpression url(QStringLiteral("url\\(\\s*['\"]?#([^)'\"]+)"));
    QXmlStreamReader xml(svg);
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::EndElement) open.pop_back();
        if (token != QXmlStreamReader::StartElement) continue;
        if (open.size() > size_t(kDeep)) return true;
        int at = open.back();
        const auto attributes = xml.attributes();
        for (const QXmlStreamAttribute& a : attributes)
            if (a.name() == QLatin1String("id")) {
                nodes[size_t(at)].inside.push_back(int(nodes.size()));
                at = int(nodes.size());
                nodes.emplace_back();
                ids.insert(a.value().toString(), at);
                break;
            }
        Node& n = nodes[size_t(at)];
        ++n.own;
        for (const QXmlStreamAttribute& a : attributes) {
            if (a.name() == QLatin1String("href") && a.value().startsWith(u'#')) n.refs.push_back(a.value().mid(1).toString());
            else if (a.value().contains(QLatin1String("url(")))
                for (const auto& m : url.globalMatchView(a.value())) n.refs.push_back(m.captured(1));
        }
        open.push_back(at);
    }
    const auto count = [&](const auto& self, int i, int depth) -> double {
        Node& n = nodes[size_t(i)];
        if (n.all >= 0) return n.all;
        if (n.all == -2) return 0; // un renvoi à soi-même, que Qt ne suit pas
        if (depth > kDeep) return kMost + 1;
        n.all = -2;
        double all = n.own;
        for (const int k : n.inside) all += self(self, k, depth + 1);
        for (const QString& r : n.refs)
            if (const auto k = ids.constFind(r); k != ids.cend()) all += self(self, *k, depth + 1);
        return n.all = std::min(all, 2 * kMost);
    };
    return count(count, 0, 0) > kMost;
}

QSize sizeOf(const QSvgRenderer& renderer)
{
    const QSize size = renderer.defaultSize();
    return size.width() < 1 || size.height() < 1 || size.width() > kMaxSide || size.height() > kMaxSide || qint64(size.width()) * size.height() > kMaxPixels ? QSize() : size;
}

// Ce que le dessin peint, relevé tel que Qt le demande : des chemins, leur fond et leur contour
struct Item {
    QPainterPath path;
    QTransform at;
    QBrush brush{Qt::NoBrush};
    QPen pen{Qt::NoPen};
    double fill = 1, stroke = 1; // opacités
};

class Listener final : public QPaintEngine {
public:
    Listener() : QPaintEngine(QPaintEngine::AllFeatures) {}
    bool begin(QPaintDevice*) override { return true; }
    bool end() override { return true; }
    Type type() const override { return User; }
    void updateState(const QPaintEngineState& s) override
    {
        const auto f = s.state();
        if (f & DirtyTransform) at_ = s.transform();
        if (f & DirtyBrush) brush_ = s.brush();
        if (f & DirtyPen) pen_ = s.pen();
        if (f & DirtyOpacity) opacity_ = s.opacity();
        if ((f & DirtyCompositionMode) && s.compositionMode() != QPainter::CompositionMode_SourceOver) flat = true;
        if (f & (DirtyClipPath | DirtyClipRegion)) clipped |= s.clipOperation() != Qt::NoClip;
    }
    void drawPath(const QPainterPath& p) override
    {
        const bool fills = brush_.style() != Qt::NoBrush, strokes = pen_.style() != Qt::NoPen;
        if (p.isEmpty() || (!fills && !strokes) || full) return;
        knots_ += size_t(p.elementCount());
        if (items.size() >= kMaxItems || knots_ > kMaxKnots) {
            full = true;
            return;
        }
        // Qt peint le fond puis le contour du même objet
        if (!fills && !items.empty())
            if (Item& last = items.back(); last.pen.style() == Qt::NoPen && last.at == at_ && last.path == p) {
                last.pen = pen_;
                last.stroke = opacity_;
                return;
            }
        items.push_back({p, at_, brush_, pen_, opacity_, opacity_});
    }
    void drawPolygon(const QPointF* points, int count, PolygonDrawMode mode) override
    {
        QPainterPath p;
        for (int i = 0; i < count; ++i) i ? p.lineTo(points[i]) : p.moveTo(points[i]);
        if (mode != PolylineMode) p.closeSubpath();
        p.setFillRule(mode == WindingMode ? Qt::WindingFill : Qt::OddEvenFill);
        const QBrush kept = brush_;
        if (mode == PolylineMode) brush_ = Qt::NoBrush;
        drawPath(p);
        brush_ = kept;
    }
    void drawPixmap(const QRectF&, const QPixmap&, const QRectF&) override { flat = true; }
    void drawImage(const QRectF&, const QImage&, const QRectF&, Qt::ImageConversionFlags) override { flat = true; }
    void drawTiledPixmap(const QRectF&, const QPixmap&, const QPointF&) override { flat = true; }

    std::vector<Item> items;
    bool flat = false, clipped = false, full = false; // des pixels ; une découpe ; trop d'objets

private:
    QTransform at_;
    QBrush brush_{Qt::NoBrush};
    QPen pen_{Qt::NoPen};
    double opacity_ = 1;
    size_t knots_ = 0;
};

class Sheet final : public QPaintDevice {
public:
    explicit Sheet(QSize size) : size_(size) {}
    QPaintEngine* paintEngine() const override { return &engine; }
    mutable Listener engine;

protected:
    int metric(PaintDeviceMetric m) const override
    {
        switch (m) {
        case PdmWidth: return size_.width();
        case PdmHeight: return size_.height();
        case PdmDepth: return 32;
        case PdmNumColors: return 0;
        case PdmDevicePixelRatio: return 1;
        case PdmDevicePixelRatioScaled: return int(devicePixelRatioFScale());
        case PdmDpiX:
        case PdmDpiY:
        case PdmPhysicalDpiX:
        case PdmPhysicalDpiY: return 96;
        default: return QPaintDevice::metric(m);
        }
    }

private:
    QSize size_;
};

struct Art {
    QSize size;
    std::vector<Item> items;
};
std::optional<Art> read(const QByteArray& svg, QString* why)
{
    const auto refuse = [&](const char* text) {
        if (why) *why = say(text);
        return std::nullopt;
    };
    QSvgRenderer renderer;
    if (svg.isEmpty() || !renderer.load(svg) || sizeOf(renderer).isEmpty()) return refuse(QT_TRANSLATE_NOOP("MainWindow", "Ce dessin ne peut pas être lu, ou il est trop grand."));
    Sheet sheet(sizeOf(renderer));
    {
        QPainter p(&sheet);
        renderer.render(&p);
    }
    const Listener& heard = sheet.engine;
    if (heard.full) return refuse(QT_TRANSLATE_NOOP("MainWindow", "Ce dessin a trop de tracés : collez-le en pixels ou en objet dynamique."));
    if (heard.flat || heard.clipped || masked(svg))
        return refuse(QT_TRANSLATE_NOOP("MainWindow", "Ce dessin contient des images, des masques ou des effets, qui n'ont pas de tracé modifiable."));
    if (heard.items.empty()) return refuse(QT_TRANSLATE_NOOP("MainWindow", "Ce dessin ne contient aucun tracé."));
    return Art{sizeOf(renderer), heard.items};
}

// Les contours d'un objet, remplis ensemble : le premier combine, les autres le suivent
void append(img::Path& out, const Item& item)
{
    img::Subpath cur;
    bool first = true;
    const auto flush = [&] {
        if (cur.knots.size() >= 2) {
            img::Knot& a = cur.knots.front();
            const img::Knot& z = cur.knots.back();
            if (cur.knots.size() > 2 && std::hypot(a.anchor.x - z.anchor.x, a.anchor.y - z.anchor.y) < 1e-6) { // refermé sur son départ
                a.in = z.in;
                cur.knots.pop_back();
                cur.closed = true;
            }
            cur.op = std::exchange(first, false) ? img::PathOp::Combine : img::PathOp::Join;
            out.subpaths.push_back(std::move(cur));
        }
        cur = {};
    };
    const auto pt = [&](const QPainterPath::Element& e) {
        const QPointF q = item.at.map(QPointF(e.x, e.y));
        return img::PathPoint{q.x(), q.y()};
    };
    for (int i = 0; i < item.path.elementCount(); ++i) {
        const auto e = item.path.elementAt(i);
        if (e.isCurveTo() && i + 2 < item.path.elementCount()) {
            if (!cur.knots.empty()) cur.knots.back().out = pt(e);
            const img::PathPoint to = pt(item.path.elementAt(i + 2));
            cur.knots.push_back({to, pt(item.path.elementAt(i + 1)), to});
            i += 2;
            continue;
        }
        if (e.isMoveTo()) flush();
        const img::PathPoint p = pt(e);
        cur.knots.push_back({p, p, p});
    }
    flush();
}

img::FillRule ruleOf(const Item& item) { return item.path.fillRule() == Qt::OddEvenFill ? img::FillRule::EvenOdd : img::FillRule::NonZero; }

std::array<float, 3> rgb(const QColor& c) { return {c.redF(), c.greenF(), c.blueF()}; }

// Un dégradé linéaire ou radial, posé sur la forme ; le foyer décalé et la répétition n'existent pas ici
bool gradient(const Item& item, const QBrush& brush, img::Rect frame, img::FillContent& f)
{
    const QGradient* g = brush.gradient();
    if (!g || (g->type() != QGradient::LinearGradient && g->type() != QGradient::RadialGradient) || g->stops().isEmpty()) return false;
    QTransform m = brush.transform();
    if (g->coordinateMode() == QGradient::ObjectBoundingMode || g->coordinateMode() == QGradient::ObjectMode) {
        const QRectF box = item.path.boundingRect();
        const QTransform unit(box.width(), 0, 0, box.height(), box.x(), box.y());
        m = g->coordinateMode() == QGradient::ObjectMode ? m * unit : unit * m;
    }
    m *= item.at;
    QPointF from, to;
    if (g->type() == QGradient::LinearGradient) {
        const auto* line = static_cast<const QLinearGradient*>(g);
        from = line->start(), to = line->finalStop();
    } else {
        const auto* round = static_cast<const QRadialGradient*>(g);
        from = round->center(), to = from + QPointF(round->radius(), 0);
        f.style = img::GradientType::Radial;
    }
    from = m.map(from), to = m.map(to);
    f.kind = img::FillContent::Kind::Gradient;
    bool clear = false;
    for (const auto& [t, c] : g->stops()) {
        f.stops.emplace_back(float(t), rgb(c));
        f.opacity.emplace_back(float(t), c.alphaF());
        clear |= c.alpha() < 255;
    }
    if (f.stops.size() == 1) f.stops.push_back(f.stops[0]), f.opacity.push_back(f.opacity[0]);
    if (!clear) f.opacity.clear();
    img::placeGradientExactly(f, frame, {from.x(), from.y()}, {to.x(), to.y()});
    return true;
}

} // namespace

bool masked(const QByteArray& svg)
{
    static const QRegularExpression rule(QStringLiteral("(clip-path|mask|filter)\\s*:\\s*(?!none)[^;\\s}]"));
    QXmlStreamReader xml(svg);
    bool style = false;
    while (!xml.atEnd()) {
        const auto token = xml.readNext();
        if (token == QXmlStreamReader::StartElement) {
            style = xml.name() == QLatin1String("style");
            for (const QXmlStreamAttribute& a : xml.attributes()) {
                const QStringView n = a.qualifiedName(), v = a.value().trimmed();
                if ((n == QLatin1String("clip-path") || n == QLatin1String("mask") || n == QLatin1String("filter")) && !v.isEmpty() && v != QLatin1String("none")) return true;
                if (n == QLatin1String("style") && rule.matchView(v).hasMatch()) return true;
            }
        } else if (token == QXmlStreamReader::EndElement) style = false;
        else if (style && token == QXmlStreamReader::Characters && rule.matchView(xml.text()).hasMatch()) return true;
    }
    return false;
}

bool offered(const QMimeData* data) { return data && (data->hasFormat(kMime) || !svgText(data).isEmpty()); }

Drawing copied(const QMimeData* data)
{
    if (!data) return {};
    for (const QByteArray& svg : {data->data(kMime), svgText(data)}) { // un SVG natif illisible laisse la place au texte
        if (svg.isEmpty() || svg.size() > kMaxBytes) continue;
        Drawing d;
        if (explodes(svg)) continue;
        if (imageio::svgRefused(svg)) continue; // piloté de l'extérieur : aucun dessin qui sort de lui-même
        d.svg = imageio::ownSvg(svg, &d.lost);
        if (QSvgRenderer renderer; !d.svg.isEmpty() && renderer.load(d.svg) && !sizeOf(renderer).isEmpty()) return d;
    }
    return {};
}

QImage pixels(const QByteArray& svg)
{
    QSvgRenderer renderer;
    if (svg.isEmpty() || !renderer.load(svg) || sizeOf(renderer).isEmpty()) return {};
    QImage image(sizeOf(renderer), QImage::Format_RGBA8888_Premultiplied);
    if (image.isNull()) return {};
    image.fill(Qt::transparent);
    QPainter p(&image);
    renderer.render(&p);
    return image;
}

std::optional<img::Path> path(const QByteArray& svg, QString* why, QSize* size)
{
    const auto art = read(svg, why);
    if (!art) return std::nullopt;
    if (size) *size = art->size;
    img::Path out;
    out.rule = ruleOf(art->items.front());
    for (const Item& item : art->items) {
        if (ruleOf(item) != out.rule) {
            if (why) *why = say(QT_TRANSLATE_NOOP("MainWindow", "Les tracés de ce dessin ne se remplissent pas tous selon la même règle."));
            return std::nullopt;
        }
        append(out, item);
    }
    if (out.subpaths.empty()) {
        if (why) *why = say(QT_TRANSLATE_NOOP("MainWindow", "Ce dessin ne contient aucun tracé."));
        return std::nullopt;
    }
    return out;
}

std::optional<img::Document> shape(const QByteArray& svg, QString* why)
{
    const auto art = read(svg, why);
    if (!art) return std::nullopt;
    const auto refuse = [&](const char* text) {
        if (why) *why = say(text);
        return std::nullopt;
    };
    if (art->items.size() != 1) return refuse(QT_TRANSLATE_NOOP("MainWindow", "Un calque de forme ne prend qu'une seule forme : ce dessin en a plusieurs."));
    const Item& item = art->items.front();
    img::Path outline;
    outline.rule = ruleOf(item);
    append(outline, item);
    if (outline.subpaths.empty()) return refuse(QT_TRANSLATE_NOOP("MainWindow", "Ce dessin ne contient aucun tracé."));

    img::Document doc(art->size.width(), art->size.height());
    doc.addLayer("");
    img::Layer& l = doc.layer(0);
    l.shape = true;
    l.vmask.emplace().path = outline;
    img::FillContent f;
    double opacity = item.fill;
    if (item.brush.style() == Qt::NoBrush) l.noFill = true, opacity = 0;
    else if (item.brush.style() == Qt::SolidPattern) f.color = rgb(item.brush.color()), opacity *= item.brush.color().alphaF();
    else if (!gradient(item, item.brush, img::fillFrame(l, doc.bounds()), f))
        return refuse(QT_TRANSLATE_NOOP("MainWindow", "Le motif de cette forme ne peut pas être gardé : collez-la en pixels ou en objet dynamique."));
    l.fill = std::make_shared<const img::FillContent>(std::move(f));
    l.fillOpacity = static_cast<uint8_t>(std::lround(std::clamp(opacity, 0., 1.) * 255));
    if (item.pen.style() != Qt::NoPen) {
        img::ShapeStroke s;
        s.width = static_cast<float>(item.pen.widthF() * std::sqrt(std::abs(item.at.determinant())));
        s.align = img::StrokeAlign::Center;
        s.opacity = static_cast<float>(item.stroke);
        if (const QBrush paint = item.pen.brush(); paint.style() == Qt::SolidPattern) s.color = rgb(paint.color()), s.opacity *= paint.color().alphaF();
        else {
            img::FillContent g;
            if (!gradient(item, paint, img::fillFrame(l, doc.bounds()), g))
                return refuse(QT_TRANSLATE_NOOP("MainWindow", "Le motif de cette forme ne peut pas être gardé : collez-la en pixels ou en objet dynamique."));
            s.paint = std::make_shared<const img::FillContent>(std::move(g));
        }
        s.cap = item.pen.capStyle() == Qt::RoundCap ? img::LineCap::Round : item.pen.capStyle() == Qt::SquareCap ? img::LineCap::Square : img::LineCap::Butt;
        s.join = item.pen.joinStyle() == Qt::RoundJoin ? img::LineJoin::Round : item.pen.joinStyle() == Qt::BevelJoin ? img::LineJoin::Bevel : img::LineJoin::Miter;
        s.miterLimit = static_cast<float>(item.pen.miterLimit());
        if (item.pen.style() != Qt::SolidLine)
            for (const double d : item.pen.dashPattern()) s.dashes.push_back(static_cast<float>(d));
        s.dashOffset = static_cast<float>(item.pen.dashOffset());
        if (s.width > 0) l.stroke = std::move(s);
    }
    return doc;
}

} // namespace clipsvg

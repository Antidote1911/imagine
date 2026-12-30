#include "affinity.h"

#include "adjust.h"
#include "affinitymodel.h"
#include "color.h"
#include "colormode.h"
#include "livegradient.h"
#include "parallel.h"
#include "psd/psd.h"
#include "smartobject.h"
#include "textpath.h"
#include "translate.h"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <numbers>

namespace img {

namespace {

namespace af = affinity;
using af::Matrix;
using af::tr;

constexpr uint64_t kMaxPixels = uint64_t(64) << 20;     // d'une image ou d'un masque posé dans le document
constexpr uint64_t kPixelBytes = uint64_t(1) << 30;     // de tous ceux d'un document, décodés et gardés
constexpr double kMaxSide = 300'000;
constexpr double kPageGap = 64;                         // entre deux pages, en pixels
constexpr double kFar = 1e7;                            // une coordonnée au-delà vient d'un fichier abîmé
constexpr double kMaxTextSize = 10'000;

class Builder {
public:
    Builder(const af::Document& d, const AffinityOptions& options) : options_(options)
    {
        if (!d.cmykProfile.empty()) inks = IccProfile::parse(d.cmykProfile);
        if (inks) inkSpace_ = cmykSpaceFor(inks);
        if (d.format == 4) mixing_ = ColorMode::Cmyk;
        else if (d.format == 5) mixing_ = ColorMode::Lab;
        // Les pages (Publisher) l'une à côté de l'autre
        double w = 0, h = 0;
        for (size_t i = 0; i < d.spreads.size(); ++i) {
            const af::Box& b = d.spreads[i].bounds;
            w += std::max(1.0, b.x1 - b.x0) + (i ? kPageGap : 0);
            h = std::max(h, std::max(1.0, b.y1 - b.y0));
        }
        if (!std::isfinite(w) || !std::isfinite(h) || w > kMaxSide || h > kMaxSide) af::unsupported("le document dépasse 300 000 pixels de côté");
        doc = Document(static_cast<int>(std::ceil(w)), static_cast<int>(std::ceil(h)));
        doc.resolution = d.dpi;
        canvas_ = doc.bounds();
    }

    void document(const af::Document& d)
    {
        const bool pages = d.spreads.size() > 1 || std::any_of(d.spreads.begin(), d.spreads.end(), [](const af::Spread& s) { return s.pages.size() > 1; });
        double x = 0;
        for (size_t i = 0; i < d.spreads.size(); ++i) {
            const af::Spread& sp = d.spreads[i];
            toDoc_ = {1, 0, 0, 1, x - sp.bounds.x0, -sp.bounds.y0};
            for (const af::Node& n : sp.nodes) layer(n, pages ? 1 : 0);
            if (pages) { // chaque page est un plan de travail qui tient ce qui y est dessiné
                Layer page;
                page.name = arg(tr("Page %1"), std::to_string(i + 1));
                page.group = true;
                page.artboard = Artboard{};
                page.artboard->rect = boxIn(toDoc_, sp.pages.empty() ? sp.bounds : sp.pages.front());
                layers_.push_back(std::move(page));
                if (sp.pages.size() > 1) warn("pages en regard (importées en un seul plan de travail par planche)");
            }
            x += std::max(1.0, sp.bounds.x1 - sp.bounds.x0) + kPageGap;
        }
        const bool boards = std::any_of(layers_.begin(), layers_.end(), [](const Layer& l) { return l.artboard.has_value(); });
        if ((!d.spreads.front().transparent && !boards) || layers_.empty()) {
            Layer back;
            back.name = tr("Arrière-plan");
            if (!d.spreads.front().transparent) {
                back.background = true;
                back.pixels.fillRect(canvas_, {255, 255, 255, 255});
            } else {
                back.name = tr("Calque");
            }
            layers_.insert(layers_.begin(), std::move(back));
        }
        const int top = static_cast<int>(layers_.size()) - 1;
        doc.restore(std::move(layers_), top);
    }

    Document doc;
    IccProfilePtr inks; // celui des couleurs CMJN du fichier
    std::vector<std::string> warnings;

private:
    const AffinityOptions& options_;
    std::shared_ptr<const CmykSpace> inkSpace_;
    ColorMode mixing_ = ColorMode::Rgb; // où se mélangent les dégradés
    Rect canvas_;
    Matrix toDoc_; // des pixels de la page à ceux du document
    uint64_t budget_ = kPixelBytes;
    std::vector<Layer> layers_;
    std::map<std::string, double> lineHeights_; // par famille et style

    void warn(const char* text)
    {
        std::string t = tr(text);
        if (std::find(warnings.begin(), warnings.end(), t) == warnings.end()) warnings.push_back(std::move(t));
    }
    bool charge(uint64_t bytes)
    {
        if (bytes > budget_) {
            warn("images au-delà de la mémoire permise pour un document (laissées de côté)");
            return false;
        }
        budget_ -= bytes;
        return true;
    }
    static uint64_t tileBytes(const Rect& r) // une tuile est gardée entière
    {
        if (r.empty()) return 0;
        const auto tiles = [](int from, int to) { return static_cast<uint64_t>((to + 2 * int(kFar)) / kTile - (from + 2 * int(kFar)) / kTile + 1); };
        return tiles(r.x, r.right() - 1) * tiles(r.y, r.bottom() - 1) * kTile * kTile * 4;
    }

    // Le rectangle entier qui contient b vu par m, sans limite ; rien s'il est démesuré
    static std::optional<Rect> wholeBox(const Matrix& m, const af::Box& b)
    {
        double x0 = kFar, y0 = kFar, x1 = -kFar, y1 = -kFar;
        for (const af::Point& c : b.corners()) {
            const af::Point p = m.apply(c);
            if (!(std::abs(p.x) < kFar && std::abs(p.y) < kFar)) return std::nullopt;
            x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
        }
        const int x = static_cast<int>(std::floor(x0)), y = static_cast<int>(std::floor(y0));
        return Rect{x, y, static_cast<int>(std::ceil(x1)) - x, static_cast<int>(std::ceil(y1)) - y};
    }
    // Le même, rogné à la zone de travail
    Rect boxIn(const Matrix& m, const af::Box& b) const
    {
        double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
        for (const af::Point& c : b.corners()) {
            const af::Point p = m.apply(c);
            x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
        }
        const auto in = [](double v, int most) { return static_cast<int>(std::isnan(v) ? 0 : std::clamp(v, 0.0, double(most))); };
        const int x = in(std::floor(x0), canvas_.w), y = in(std::floor(y0), canvas_.h);
        return {x, y, std::max(0, in(std::ceil(x1), canvas_.w) - x), std::max(0, in(std::ceil(y1), canvas_.h) - y)};
    }

    // Moyenne : la moitié du calque et la moitié de ce qui est dessous
    static double halved(af::Blend b) { return b == af::Blend::Average ? 0.5 : 1; }

    BlendMode blend(af::Blend b)
    {
        using A = af::Blend;
        using B = BlendMode;
        switch (b) {
        case A::Normal: return B::Normal;
        case A::PassThrough: return B::PassThrough;
        case A::Darken: return B::Darken;
        case A::DarkerColor: return B::DarkerColor;
        case A::Multiply: return B::Multiply;
        case A::ColorBurn: return B::ColorBurn;
        case A::Lighten: return B::Lighten;
        case A::LighterColor: return B::LighterColor;
        case A::Screen: return B::Screen;
        case A::ColorDodge: return B::ColorDodge;
        case A::Add: return B::Add;
        case A::Overlay: return B::Overlay;
        case A::SoftLight: return B::SoftLight;
        case A::HardLight: return B::HardLight;
        case A::VividLight: return B::VividLight;
        case A::PinLight: return B::PinLight;
        case A::LinearLight: return B::LinearLight;
        case A::HardMix: return B::HardMix;
        case A::Difference: return B::Difference;
        case A::Exclusion: return B::Exclusion;
        case A::Subtract: return B::Subtract;
        case A::Hue: return B::Hue;
        case A::Saturation: return B::Saturation;
        case A::Luminosity: return B::Luminosity;
        case A::Color: return B::Color;
        case A::Negation: return B::Negation;
        case A::Reflect: return B::Reflect;
        case A::Glow: return B::Glow;
        case A::Average: return B::Normal; // à moitié d'opacité : voir halved
        default: break;
        }
        warn("mode de fusion Effacer d'un groupe ou d'un effet (importé en mode Normal)");
        return B::Normal;
    }

    static std::string defaultName(const af::Node& n)
    {
        using K = af::Node::Kind;
        switch (n.kind) {
        case K::Layer: return tr("Calque");
        case K::Artboard: return tr("Plan de travail");
        case K::Shape: return !n.part ? tr("Forme") : n.fill.index() ? tr("Fond") : tr("Contour");
        case K::Text: return tr("Texte");
        case K::Image: return tr("Image");
        case K::Table: return tr("Tableau");
        case K::Adjustment: return tr("Réglage");
        case K::Filter: return n.filter.kind == af::Filter::Kind::Noise ? tr("Ajout de bruit") : tr("Flou gaussien");
        case K::Master: return tr("Page maîtresse");
        default: return tr("Groupe");
        }
    }

    // Ce que l'élément n donne à son calque : nom, visibilité, opacité, mode et verrou
    void dress(Layer& l, const af::Node& n, int depth)
    {
        l.name = n.name.empty() ? defaultName(n) : n.name;
        l.depth = depth;
        l.visible = n.visible;
        l.opacity = static_cast<uint8_t>(std::lround(n.opacity * halved(n.blend) * 255));
        if (n.blend == af::Blend::Erase && !l.group && !l.adjustment && !l.filterLayer) {
            // Effacer : un masquage faible, qui perce jusque sous son groupe
            l.blend = BlendMode::Normal;
            l.advanced.knockout = 1;
            l.fillOpacity = 0;
        } else {
            l.blend = blend(n.blend);
        }
        if (!l.group && l.blend == BlendMode::PassThrough) l.blend = BlendMode::Normal;
        if (n.locked) l.locks = LockAll;
        if (l.group) l.expanded = false;
    }

    // Un élément et son contenu, posés sur la pile : les enfants d'abord, leur groupe ensuite
    void layer(const af::Node& n, int depth)
    {
        cancellationPoint();
        using K = af::Node::Kind;
        Layer own; // ce que l'élément dessine lui-même
        bool draws = false;
        if (n.kind == K::Shape) draws = shape(n, own);
        else if (n.kind == K::Text) draws = text(n.text, own);
        else if (n.kind == K::Image) draws = picture(n.picture, own);
        else if (n.kind == K::Adjustment) {
            own.adjustment = n.adjustment;
            draws = true;
        } else if (n.kind == K::Filter) {
            if (!filter(n.filter, own)) return;
            draws = true;
        }

        // Une forme rogne ses enfants : un groupe masqué par son contour, la forme en bas. Le masque vectoriel d'une forme seule
        // demande aussi un groupe : celui de son calque est sa forme
        const size_t start = layers_.size();
        const bool wraps = draws && (!n.children.empty() || (n.kind == K::Shape && n.mask));
        // Un réglage ou un filtre posé sur la forme ne la rogne pas
        const bool clips = std::any_of(n.children.begin(), n.children.end(), [](const af::Node& c) { return !c.part && c.kind != K::Adjustment && c.kind != K::Filter; });
        if (wraps) {
            own.name = n.name.empty() ? defaultName(n) : n.name;
            own.depth = depth + 1;
            layers_.push_back(own);
        }
        for (const af::Node& c : n.children) layer(c, depth + 1);
        const bool filled = layers_.size() > start + (wraps ? 1 : 0);
        Layer l;
        if (draws && !filled && !(n.kind == K::Shape && n.mask)) {
            layers_.resize(start);
            l = std::move(own);
        } else {
            if (!filled && !draws && (n.kind == K::Unsupported || n.kind == K::Shape || n.kind == K::Text || n.kind == K::Image)) return;
            l.group = true;
            if (n.kind == K::Shape && draws && filled && clips) {
                l.vmask.emplace();
                l.vmask->path = path(n.outline);
                if (n.stroke) warn("contours des formes qui rognent d'autres calques (rognés eux aussi)");
            }
        }
        if (n.kind == K::Artboard) board(n, l, depth);
        dress(l, n, depth);
        if (const Path mask = n.mask ? path(*n.mask) : Path(); !mask.empty()) {
            if (l.vmask) { // le contour de la forme et le masque : deux groupes
                Layer inner = l;
                inner.opacity = 255;
                inner.locks = 0;
                inner.visible = true;
                if (inner.blend != BlendMode::PassThrough) inner.blend = BlendMode::Normal;
                for (size_t i = start; i < layers_.size(); ++i) ++layers_[i].depth;
                inner.depth = depth + 1;
                layers_.push_back(std::move(inner));
            }
            l.vmask.emplace();
            l.vmask->path = mask;
        }
        for (const af::Picture& p : n.pixelMasks) pixelMask(p, l);
        if (n.transparency) transparency(n, l);
        style(n, l);
        if (l.mask && !l.group && l.fill && l.fill->kind == FillContent::Kind::Gradient) {
            // Aligné sur le calque, son cadre deviendrait celui du masque : il se règle sur la zone de travail
            auto f = std::make_shared<FillContent>(*l.fill);
            const GradientLine line = gradientHandles(*f, shapeFrame(*l.vmask));
            f->align = false;
            placeGradientExactly(*f, canvas_, line.start, line.end);
            l.fill = std::move(f);
        }
        layers_.push_back(std::move(l));
    }

    // ------------------------------------------------------------ effets et filtres

    // Un dégradé de transparence devient un masque, sur la zone que l'élément peut couvrir
    void transparency(const af::Node& n, Layer& l)
    {
        const af::Gradient& g = *n.transparency;
        if (std::all_of(g.stops.begin(), g.stops.end(), [](const auto& s) { return s.color.alpha >= 1; })) return;
        const auto inverse = g.transform.then(toDoc_).inverted();
        if (!inverse || g.stops.empty()) return warn("dégradés de transparence sans étendue (importés sans eux)");
        const Rect r = canvas_;
        if (r.empty() || !charge(uint64_t(r.w) * uint64_t(r.h))) return;
        // L'alpha à chaque place du dégradé, en 1024 pas
        std::array<uint8_t, 1025> at{};
        for (size_t i = 0; i < at.size(); ++i) {
            const double t = static_cast<double>(i) / 1024;
            double a = g.stops.back().color.alpha;
            if (t <= g.stops.front().offset) a = g.stops.front().color.alpha;
            else
                for (size_t k = 0; k + 1 < g.stops.size(); ++k) {
                    const auto &p = g.stops[k], &q = g.stops[k + 1];
                    if (t > q.offset || t < p.offset) continue;
                    const double f = q.offset > p.offset ? (t - p.offset) / (q.offset - p.offset) : 1, m = std::clamp(p.middle(), 0.01, 0.99);
                    a = std::lerp(p.color.alpha, q.color.alpha, f < m ? f / m / 2 : 0.5 + (f - m) / (1 - m) / 2);
                    break;
                }
            at[i] = static_cast<uint8_t>(std::lround(std::clamp(a, 0.0, 1.0) * 255));
        }
        LayerMask m(0);
        m.pixels.setFillValue({0, 0, 0, 255});
        std::vector<uint8_t> band;
        for (int top = r.y; top < r.bottom();) {
            cancellationPoint();
            const int bottom = std::min(r.bottom(), (top / kTile + 1) * kTile);
            band.assign(size_t(r.w) * size_t(bottom - top) * 4, 255);
            parallelRows(bottom - top, size_t(r.w) * size_t(bottom - top), [&](int row) {
                uint8_t* o = band.data() + size_t(row) * size_t(r.w) * 4;
                for (int x = 0; x < r.w; ++x, o += 4) {
                    const af::Point p = inverse->apply({r.x + x + 0.5, top + row + 0.5});
                    double t = p.x;
                    if (g.kind == af::Gradient::Kind::Radial) t = std::hypot(p.x, p.y);
                    else if (g.kind == af::Gradient::Kind::Conical) t = std::atan2(p.y, p.x) / (2 * std::numbers::pi), t -= std::floor(t);
                    o[0] = o[1] = o[2] = at[std::isfinite(t) ? static_cast<size_t>(std::lround(std::clamp(t, 0.0, 1.0) * 1024)) : 0];
                }
            });
            m.pixels.writeRect({r.x, top, r.w, bottom - top}, band.data(), std::ptrdiff_t(r.w) * 4);
            top = bottom;
        }
        m.pixels.packGray();
        if (l.mask) l.mask->more.push_back(std::move(m));
        else l.mask = std::move(m);
    }

    static constexpr double kSigma = 1 / 3.2;   // l'écart type d'un flou d'Affinity pour un rayon de 1, relevé sur ses rendus
    static constexpr double kTent = 2.4494897;  // la taille d'un effet de Photoshop pour un écart type de 1

    bool filter(const af::Filter& f, Layer& l)
    {
        FilterLayer out;
        if (f.kind == af::Filter::Kind::GaussianBlur) {
            const double sigma = f.amount * toDoc_.scale() * kSigma;
            if (!(sigma >= 0.1)) return false;
            out.kind = FilterLayer::Kind::GaussianBlur;
            out.params = {static_cast<float>(std::min(sigma, 1000.0)), 0, 0};
        } else {
            if (!(f.amount > 0)) return false;
            out.kind = FilterLayer::Kind::AddNoise;
            // Relevé sur un rendu : l'écart type d'un bruit gaussien d'intensité 1 est de 17 % de l'étendue
            out.params = {static_cast<float>(std::clamp(f.amount * (f.gaussian ? 17 : 50), 0.1, 400.0)), f.gaussian ? 1.f : 0.f, f.monochrome ? 1.f : 0.f};
            out.seed = 1;
        }
        l.filterLayer = std::make_shared<const FilterLayer>(std::move(out));
        return true;
    }

    void style(const af::Node& n, Layer& l)
    {
        if (n.effects.empty()) return;
        if (l.artboard) return warn("effets d'un plan de travail (laissés de côté)");
        using A = af::Effect::Kind;
        const double k = toDoc_.scale();
        const auto size = [](double v, double most) { return static_cast<float>(std::clamp(v, 0.0, most)); };
        const auto degrees = [](double radians) { return static_cast<float>(std::remainder(radians * 180 / std::numbers::pi, 360.0)); };
        LayerStyle out;
        for (const af::Effect& e : n.effects) {
            Effect x;
            const auto ink = [&](const af::Color& c) {
                x.color = color(c);
                x.opacity = static_cast<float>(e.opacity * std::clamp(c.alpha, 0.0, 1.0));
            };
            const auto soft = [&] {
                x.size = size(e.radius * k * kSigma * kTent, 250);
                x.contour = {};
            };
            switch (e.kind) {
            case A::Shadow: x = defaultEffect(FxKind::DropShadow); break;
            case A::InnerShadow: x = defaultEffect(FxKind::InnerShadow); break;
            case A::OuterGlow: x = defaultEffect(FxKind::OuterGlow); break;
            case A::InnerGlow: x = defaultEffect(FxKind::InnerGlow); break;
            case A::Outline: x = defaultEffect(FxKind::Stroke); break;
            case A::ColorOverlay: x = defaultEffect(FxKind::ColorOverlay); break;
            case A::GradientOverlay: x = defaultEffect(FxKind::GradientOverlay); break;
            case A::Bevel:
            case A::Relief: x = defaultEffect(FxKind::BevelEmboss), x.shadowOpacity = .75f; break;
            }
            x.enabled = true;
            x.blend = blend(e.blend);
            if (x.blend == BlendMode::PassThrough) x.blend = BlendMode::Normal;
            x.opacity = static_cast<float>(e.opacity * halved(e.blend));
            x.globalLight = false;
            x.noise = 0;
            if (const auto* c = std::get_if<af::Color>(&e.paint)) ink(*c);
            const auto* g = std::get_if<af::Gradient>(&e.paint);
            if (g && (e.kind == A::Outline || e.kind == A::GradientOverlay)) {
                // Sans place à lui, un dégradé va d'un bord à l'autre du calque
                FillContent f;
                f.kind = FillContent::Kind::Gradient;
                f.style = g->kind == af::Gradient::Kind::Linear ? GradientType::Linear : g->kind == af::Gradient::Kind::Radial ? GradientType::Radial : GradientType::Angle;
                f.angle = degrees(-std::atan2(g->transform.b, g->transform.a));
                gradientStops(*g, f);
                x.fill = FxFill::Gradient;
                x.gradient = std::move(f);
            }
            switch (e.kind) {
            case A::Shadow:
            case A::InnerShadow: {
                soft();
                x.distance = size(std::abs(e.offset) * k, 30000);
                // Une ombre tombe à l'opposé de sa lumière, et l'axe vertical est retourné
                x.angle = degrees(std::numbers::pi - e.angle + (e.offset < 0 ? std::numbers::pi : 0));
                x.spread = static_cast<float>(1 - e.intensity);
                x.knocksOut = e.knockout;
                break;
            }
            case A::OuterGlow:
            case A::InnerGlow:
                soft();
                x.spread = 0;
                x.range = static_cast<float>(std::clamp(e.intensity, 0.01, 1.0));
                x.center = e.center;
                break;
            case A::Outline:
                x.size = size(e.radius * k, 250);
                x.position = e.style == 1 ? StrokePosition::Center : e.style == 2 ? StrokePosition::Inside : StrokePosition::Outside;
                break;
            case A::Bevel:
            case A::Relief: {
                static constexpr BevelStyle kStyles[] = {BevelStyle::OuterBevel, BevelStyle::InnerBevel, BevelStyle::Emboss, BevelStyle::PillowEmboss};
                x.style = kStyles[std::clamp(e.style, 0, 3)];
                // Des deux côtés du bord, Photoshop partage la taille, Affinity non
                x.size = size(e.radius * k * (e.style >= 2 ? 2 : 1), 250);
                x.soften = size(e.soften * k, 16);
                // Les facteurs sont relevés sur un rendu d'Affinity
                x.depth = static_cast<float>(std::clamp(std::abs(e.depth) / std::max(e.radius, 1e-6) * (e.kind == A::Relief ? 3 : 2), 0.01, 10.0));
                x.up = (e.depth >= 0) != e.invert;
                x.angle = degrees(e.angle);
                x.altitude = static_cast<float>(std::clamp(e.elevation * 180 / std::numbers::pi, 0.0, 90.0));
                if (!std::holds_alternative<af::Color>(e.paint)) x.color = {1, 1, 1};
                if (e.kind == A::Relief) {
                    x.blend = BlendMode::Screen;
                    x.shadowBlend = BlendMode::Multiply;
                    x.shadowOpacity = static_cast<float>(e.opacity * 0.75);
                } else {
                    x.shadowBlend = blend(e.shadowBlend);
                    if (x.shadowBlend == BlendMode::PassThrough) x.shadowBlend = BlendMode::Normal;
                    x.shadowOpacity = static_cast<float>(e.shadowOpacity * halved(e.shadowBlend) * (e.shadowColor ? std::clamp(e.shadowColor->alpha, 0.0, 1.0) : 1));
                }
                x.shadowColor = e.shadowColor ? color(*e.shadowColor) : std::array<float, 3>{};
                break;
            }
            default: break;
            }
            out.items.push_back(std::move(x));
        }
        // L'ordre du panneau : les effets d'une même sorte gardent le leur
        std::stable_sort(out.items.begin(), out.items.end(), [](const Effect& a, const Effect& b) { return a.kind < b.kind; });
        l.style = std::make_shared<const LayerStyle>(std::move(out));
    }

    void board(const af::Node& n, Layer& l, int depth)
    {
        if (n.type != af::tag("ShpN")) warn("un plan de travail au contour converti en courbe (importé avec son rectangle)");
        const Rect r = boxIn(toDoc_, n.board);
        if (depth) { // un plan de travail est au premier niveau : dans un groupe, un masque le rogne
            Subpath s;
            s.closed = true;
            for (const auto& [x, y] : {std::pair{r.x, r.y}, {r.right(), r.y}, {r.right(), r.bottom()}, {r.x, r.bottom()}}) s.knots.push_back(Knot::corner(x, y));
            l.vmask.emplace();
            l.vmask->path.subpaths.push_back(std::move(s));
            warn("plans de travail dans un groupe ou une page (importés en groupes masqués, sans leur fond)");
            return;
        }
        l.artboard.emplace();
        l.artboard->rect = r;
        l.artboard->background = Artboard::Background::Transparent;
        if (const auto* c = std::get_if<af::Color>(&n.fill)) {
            const auto rgb = color(*c);
            const auto byte = [](double v) { return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
            if (c->alpha > 0) {
                l.artboard->background = Artboard::Background::Custom;
                l.artboard->color = {byte(rgb[0]), byte(rgb[1]), byte(rgb[2]), byte(c->alpha)};
            }
        } else if (n.fill.index()) {
            warn("fonds de plan de travail autres qu'une couleur unie (importés transparents)");
        }
    }

    // ------------------------------------------------------------ formes

    std::array<float, 3> color(const af::Color& c)
    {
        const auto f = [&](size_t i) { return static_cast<float>(std::clamp(c.v[i], 0.0, 1.0)); };
        switch (c.model) {
        case af::Color::Model::Rgb: return {f(0), f(1), f(2)};
        case af::Color::Model::Gray: return {f(0), f(0), f(0)};
        case af::Color::Model::Cmyk: return cmykToRgb({f(0), f(1), f(2), f(3)}, inkSpace_.get());
        default: break;
        }
        const auto in = [](double v, double lo, double hi) { return static_cast<float>(std::clamp(v, lo, hi)); };
        std::array<float, 3> rgb = labToSrgb(std::array<float, 3>{in(c.v[0], 0, 100), in(c.v[1], -128, 127), in(c.v[2], -128, 127)});
        for (float& v : rgb) v = std::clamp(v, 0.f, 1.f);
        return rgb;
    }

    static PathPoint pathPoint(const Matrix& m, af::Point p)
    {
        const af::Point q = m.apply(p);
        return {q.x, q.y};
    }

    Path path(const af::Outline& o)
    {
        Path out;
        for (const af::Contour& c : o.contours) {
            Subpath s;
            s.closed = c.closed;
            const PathPoint start = pathPoint(toDoc_, c.start);
            s.knots.push_back({start, start, start, false});
            for (const auto& [out1, in2, end] : c.segments) {
                s.knots.back().out = pathPoint(toDoc_, out1);
                const PathPoint e = pathPoint(toDoc_, end);
                s.knots.push_back({e, pathPoint(toDoc_, in2), e, false});
            }
            // Un contour fermé qui finit où il commence : le dernier point est le premier
            if (const Knot& last = s.knots.back(); s.closed && s.knots.size() > 1 && std::abs(last.anchor.x - start.x) < 1e-9 && std::abs(last.anchor.y - start.y) < 1e-9) {
                s.knots.front().in = last.in;
                s.knots.pop_back();
            }
            const auto near = [](PathPoint p) { return std::abs(p.x) < kFar && std::abs(p.y) < kFar; };
            if (!std::all_of(s.knots.begin(), s.knots.end(), [&](const Knot& k) { return near(k.anchor) && near(k.in) && near(k.out); })) {
                warn("contours aux coordonnées démesurées (laissés de côté)");
                continue;
            }
            // Pair-impair : un seul composant, où les contours intérieurs percent des trous
            if (o.evenOdd && !out.subpaths.empty()) s.op = PathOp::Join;
            out.subpaths.push_back(std::move(s));
        }
        if (o.evenOdd) out.rule = FillRule::EvenOdd;
        return out;
    }

    Rect shapeFrame(const VectorMask& mask) const
    {
        static const auto any = std::make_shared<const FillContent>();
        Layer l;
        l.fill = any;
        l.vmask = mask;
        return fillFrame(l, canvas_);
    }

    std::shared_ptr<const FillContent> gradient(const af::Gradient& g, Rect frame)
    {
        using K = af::Gradient::Kind;
        FillContent f;
        f.kind = FillContent::Kind::Gradient;
        f.style = g.kind == K::Linear ? GradientType::Linear : g.kind == K::Radial ? GradientType::Radial : GradientType::Angle;
        const Matrix m = g.transform.then(toDoc_);
        const af::Point o = m.apply({0, 0}), e = m.apply({1, 0}), v = m.apply({0, 1});
        for (const af::Point& p : {o, e, v})
            if (!(std::abs(p.x) < kFar && std::abs(p.y) < kFar)) {
                warn("dégradés aux coordonnées démesurées (laissés de côté)");
                return nullptr;
            }
        const double u = std::hypot(e.x - o.x, e.y - o.y), w = std::hypot(v.x - o.x, v.y - o.y);
        if (g.kind == K::Radial && u > 0 && std::abs(w / u - 1) > 0.01) warn("dégradés elliptiques (importés circulaires)");
        f.angle = 0;
        placeGradientExactly(f, frame, {o.x, o.y}, {e.x, e.y});
        gradientStops(g, f);
        return std::make_shared<const FillContent>(std::move(f));
    }

    void gradientStops(const af::Gradient& g, FillContent& f)
    {
        f.stops.clear();
        f.opacity.clear();
        f.midpoints.clear();
        bool opaque = true;
        for (size_t i = 0; i < g.stops.size(); ++i) {
            const auto& s = g.stops[i];
            f.opacity.emplace_back(static_cast<float>(s.offset), static_cast<float>(s.color.alpha));
            opaque &= s.color.alpha >= 1;
            if (i + 1 < g.stops.size()) f.midpoints.push_back(static_cast<float>(s.middle()));
        }
        if (opaque) f.opacity.clear();
        else f.opacityMidpoints = f.midpoints;
        if (mixing_ != ColorMode::Cmyk && mixing_ != ColorMode::Lab) {
            for (const auto& s : g.stops) f.stops.emplace_back(static_cast<float>(s.offset), color(s.color));
            return;
        }
        // Affinity mélange les arrêts dans l'espace du document : des arrêts de plus y suivent la courbe
        for (size_t i = 0; i < g.stops.size(); ++i) {
            const auto& s = g.stops[i];
            const auto t = static_cast<float>(s.offset);
            if (i > 0) {
                const auto& p = g.stops[i - 1];
                const auto from = static_cast<float>(p.offset), middle = from + (t - from) * std::clamp(f.midpoints[i - 1], 0.05f, 0.95f);
                const Mix a = mix(p.color), b = mix(s.color), half = between(a, b, 0.5f);
                between(f, from, a, middle, half, 0);
                if (middle > from && t > middle) f.stops.emplace_back(middle, shown(half));
                between(f, middle, half, t, b, 0);
            }
            f.stops.emplace_back(t, color(s.color));
        }
        f.midpoints.clear();
    }

    using Mix = std::array<float, 4>; // une couleur dans l'espace du document : encres, ou Lab

    Mix mix(const af::Color& c)
    {
        const bool ink = mixing_ == ColorMode::Cmyk;
        if (c.model == (ink ? af::Color::Model::Cmyk : af::Color::Model::Lab)) {
            Mix out{};
            for (size_t k = 0; k < (ink ? 4 : 3); ++k) out[k] = static_cast<float>(ink ? std::clamp(c.v[k], 0.0, 1.0) : std::clamp(c.v[k], k ? -128.0 : 0.0, k ? 127.0 : 100.0));
            return out;
        }
        if (ink) return rgbToCmyk(color(c), inkSpace_.get());
        const std::array<float, 3> lab = srgbToLab(color(c));
        return {lab[0], lab[1], lab[2], 0};
    }

    std::array<float, 3> shown(const Mix& m) const
    {
        std::array<float, 3> rgb = mixing_ == ColorMode::Cmyk ? cmykToRgb(m, inkSpace_.get()) : labToSrgb({m[0], m[1], m[2]});
        for (float& v : rgb) v = std::clamp(v, 0.f, 1.f);
        return rgb;
    }

    static Mix between(const Mix& a, const Mix& b, float t)
    {
        Mix out;
        for (size_t k = 0; k < 4; ++k) out[k] = a[k] + (b[k] - a[k]) * t;
        return out;
    }

    // Les arrêts à ajouter entre deux autres, là où un mélange en RVB s'écarterait de plus d'un niveau
    void between(FillContent& f, float t0, const Mix& a, float t1, const Mix& b, int depth) const
    {
        constexpr size_t kMost = 512;
        if (!(t1 - t0 > 1e-4f) || depth >= 5 || f.stops.size() >= kMost) return;
        const std::array<float, 3> c0 = shown(a), c1 = shown(b);
        float off = 0;
        for (const float t : {0.25f, 0.5f, 0.75f}) {
            const std::array<float, 3> c = shown(between(a, b, t));
            for (size_t k = 0; k < 3; ++k) off = std::max(off, std::abs(c[k] - (c0[k] + (c1[k] - c0[k]) * t)));
        }
        if (off <= 1.f / 255) return;
        const float middle = (t0 + t1) / 2;
        const Mix half = between(a, b, 0.5f);
        between(f, t0, a, middle, half, depth + 1);
        f.stops.emplace_back(middle, shown(half));
        between(f, middle, half, t1, b, depth + 1);
    }

    // Une image répétée : un motif posé dans le document, à son échelle et à son angle
    std::shared_ptr<const FillContent> pattern(const af::Picture& p)
    {
        int w = static_cast<int>(p.width), h = static_cast<int>(p.height);
        std::vector<uint8_t> px = p.bytes;
        if (p.encoded) {
            std::optional<Document> image = options_.openImage ? options_.openImage(p.bytes) : std::nullopt;
            if (!image || image->width() <= 0 || image->height() <= 0) {
                warn("images incorporées qui ne se décodent pas (laissées de côté)");
                return nullptr;
            }
            w = image->width(), h = image->height();
            if (uint64_t(w) * uint64_t(h) > kMaxPixels) {
                warn("images de plus de 64 mégapixels (laissées de côté)");
                return nullptr;
            }
            if (!charge(uint64_t(w) * uint64_t(h) * 4)) return nullptr;
            px.assign(size_t(w) * size_t(h) * 4, 0);
            image->composite(image->bounds(), px.data(), std::ptrdiff_t(w) * 4);
        } else {
            if (w <= 0 || h <= 0 || px.size() != size_t(w) * size_t(h) * 4 || !charge(px.size())) return nullptr;
            for (size_t i = 0; i < px.size(); i += 4)
                for (size_t k = 0; k < 3; ++k) px[i + k] = static_cast<uint8_t>((px[i + k] * px[i + 3] + 127) / 255);
        }
        Matrix m = Matrix{double(p.width) / w, 0, 0, double(p.height) / h, 0, 0}.then(p.transform).then(toDoc_);
        const size_t row = size_t(w) * 4;
        if (m.a * m.d - m.b * m.c < 0) { // un motif ne se retourne pas : ses rangées, si
            for (int y = 0; y < h / 2; ++y) std::swap_ranges(px.begin() + std::ptrdiff_t(size_t(y) * row), px.begin() + std::ptrdiff_t(size_t(y + 1) * row), px.begin() + std::ptrdiff_t(size_t(h - 1 - y) * row));
            const af::Point o = m.apply({0, double(h)});
            m = {m.a, m.b, -m.c, -m.d, o.x, o.y};
        }
        const double across = std::hypot(m.a, m.b), down = std::hypot(m.c, m.d);
        if (!(across > 1e-3 && down > 1e-3 && across < 1e3 && down < 1e3 && std::abs(m.e) < kFar && std::abs(m.f) < kFar)) {
            warn("fonds d'image d'une taille démesurée (laissés vides)");
            return nullptr;
        }
        if (std::abs(m.a * m.c + m.b * m.d) > 0.01 * across * down) warn("fonds d'image inclinés (importés droits)");
        // Un motif n'a qu'une échelle : l'autre côté prend sa taille dans l'image
        if (const int tall = std::max(1, static_cast<int>(std::lround(std::min(h * down / across, 1e6)))); std::abs(down / across - 1) > 1e-3 && tall != h) {
            if (uint64_t(w) * uint64_t(tall) > kMaxPixels || !charge(uint64_t(w) * uint64_t(tall) * 4)) return nullptr;
            std::vector<uint8_t> out(row * size_t(tall));
            parallelRows(tall, row * size_t(tall), [&](int y) {
                // La moyenne des rangées couvertes, ou l'interpolation des deux plus proches
                const double from = double(y) * h / tall, to = double(y + 1) * h / tall, mid = (from + to) / 2 - 0.5;
                const int y0 = tall < h ? static_cast<int>(from) : static_cast<int>(std::floor(mid)), y1 = tall < h ? std::max(y0 + 1, static_cast<int>(std::ceil(to))) : y0 + 2;
                for (size_t x = 0; x < row; ++x) {
                    double sum = 0, total = 0;
                    for (int k = y0; k < y1; ++k) {
                        const double weight = tall < h ? std::min(to, k + 1.0) - std::max(from, double(k)) : 1 - std::abs(mid - k);
                        if (weight <= 0) continue;
                        sum += weight * px[size_t(((k % h) + h) % h) * row + x];
                        total += weight;
                    }
                    out[size_t(y) * row + x] = static_cast<uint8_t>(std::lround(total > 0 ? sum / total : 0));
                }
            });
            px = std::move(out);
            h = tall;
        }
        FillContent f;
        f.kind = FillContent::Kind::Pattern;
        f.align = false;
        f.scale = static_cast<float>(across);
        f.patternAngle = static_cast<float>(-std::atan2(m.b, m.a) * 180 / std::numbers::pi);
        f.patternX = static_cast<float>(m.e);
        f.patternY = static_cast<float>(m.f);
        f.patternName = tr("Image Affinity");
        f.patternWidth = w;
        f.patternHeight = h;
        f.patternPixels = std::move(px);
        return std::make_shared<const FillContent>(std::move(f));
    }

    bool shape(const af::Node& n, Layer& l)
    {
        l.shape = true;
        l.vmask.emplace();
        l.vmask->path = path(n.outline);
        if (l.vmask->path.subpaths.empty() && !n.outline.contours.empty()) return false;
        const Rect frame = shapeFrame(*l.vmask);
        l.fillOpacity = 0; // sans fond, comme à la lecture d'un PSD
        if (const auto* c = std::get_if<af::Color>(&n.fill)) {
            FillContent f;
            f.color = color(*c);
            l.fill = std::make_shared<const FillContent>(std::move(f));
            l.fillOpacity = static_cast<uint8_t>(std::lround(std::clamp(c->alpha, 0.0, 1.0) * 255));
        } else if (const auto* g = std::get_if<af::Gradient>(&n.fill)) {
            if (auto f = gradient(*g, frame)) {
                l.fill = std::move(f);
                l.fillOpacity = 255;
            }
        } else if (const auto* p = std::get_if<std::shared_ptr<const af::Picture>>(&n.fill)) {
            if (auto f = pattern(**p)) {
                l.fill = std::move(f);
                l.fillOpacity = 255;
            }
        }
        if (!l.fill) l.fill = std::make_shared<const FillContent>(), l.noFill = true;
        l.fillOpacity = static_cast<uint8_t>(std::lround(l.fillOpacity * n.fillOpacity));
        if (!n.stroke) return true;
        const af::Stroke& s = *n.stroke;
        ShapeStroke out;
        if (const auto* c = std::get_if<af::Color>(&s.paint)) {
            out.color = color(*c);
            out.opacity = static_cast<float>(std::clamp(c->alpha, 0.0, 1.0));
        } else if (const auto* g = std::get_if<af::Gradient>(&s.paint)) {
            out.paint = gradient(*g, frame);
            if (!out.paint) return true;
        } else if (const auto* p = std::get_if<std::shared_ptr<const af::Picture>>(&s.paint)) {
            out.paint = pattern(**p);
            if (!out.paint) return true;
        } else {
            return true;
        }
        if (!(s.width <= kMaxSide)) {
            warn("contours d'une épaisseur démesurée (laissés de côté)");
            return true;
        }
        out.width = static_cast<float>(s.width);
        out.align = s.align == af::Stroke::Align::Inside ? StrokeAlign::Inside : s.align == af::Stroke::Align::Outside ? StrokeAlign::Outside : StrokeAlign::Center;
        out.cap = s.cap == af::Stroke::Cap::Butt ? LineCap::Butt : s.cap == af::Stroke::Cap::Round ? LineCap::Round : LineCap::Square;
        out.join = s.join == af::Stroke::Join::Miter ? LineJoin::Miter : LineJoin::Round;
        out.miterLimit = static_cast<float>(std::clamp(s.miterLimit, 1.0, 1000.0));
        const auto dash = [](double v) { return static_cast<float>(std::clamp(v, -1e6, 1e6)); };
        for (const double d : s.dashes) out.dashes.push_back(dash(d));
        out.dashOffset = std::isfinite(s.dashOffset) ? dash(s.dashOffset) : 0;
        l.stroke = std::move(out);
        return true;
    }

    // ------------------------------------------------------------ texte

    static std::string fontStyle(int weight, bool italic)
    {
        static constexpr const char* kNames[] = {"Thin", "ExtraLight", "Light", "Regular", "Medium", "SemiBold", "Bold", "ExtraBold", "Black"};
        const std::string name = kNames[(std::clamp(weight, 100, 900) + 50) / 100 - 1];
        return !italic ? name : name == "Regular" ? "Italic" : name + " Italic";
    }

    // Une fonction OpenType, « - » devant pour l'éteindre
    void feature(CharStyle& s, const std::string& f)
    {
        const bool off = f.front() == '-';
        const std::string name = f.substr(off);
        static constexpr std::pair<const char*, uint32_t> kBits[] = {
            {"liga", CharStyle::Liga}, {"calt", CharStyle::Calt}, {"dlig", CharStyle::Dlig}, {"swsh", CharStyle::Swsh}, {"onum", CharStyle::Onum},
            {"salt", CharStyle::Salt}, {"titl", CharStyle::Titl}, {"ornm", CharStyle::Ornm}, {"ordn", CharStyle::Ordn}, {"frac", CharStyle::Frac},
            {"lnum", CharStyle::Lnum}, {"pnum", CharStyle::Pnum}, {"tnum", CharStyle::Tnum}};
        for (const auto& [tag, bit] : kBits)
            if (name == tag) {
                if (off) s.openType &= ~bit;
                else s.openType |= bit;
                return;
            }
        if (name.starts_with("ss") && name[2] >= '0' && name[2] <= '2' && name[3] >= '0' && name[3] <= '9') {
            const int n = (name[2] - '0') * 10 + name[3] - '0';
            if (n >= 1 && n <= 20) {
                if (!off) s.stylisticSets |= 1u << (n - 1);
                return;
            }
        }
        if (name == "smcp") {
            if (!off) s.styles |= CharStyle::SmallCaps;
        } else if (name == "kern") {
            if (off) s.kerning = CharStyle::Kerning::Zero;
        } else if (!off) {
            warn("fonctions OpenType sans équivalent dans le texte (laissées de côté)");
        }
    }

    // Les mises en forme des paragraphes ; les longueurs d'Affinity suivent l'échelle du texte
    void paragraphs(const af::Text& t, TextContent& c)
    {
        std::vector<ParaStyle> all;
        size_t start = 0;
        for (const af::Paragraph& p : t.paragraphs) {
            const size_t next = c.text.find('\n', start), end = next == std::string::npos ? c.text.size() : next + 1;
            const auto length = [&](double v) { return static_cast<float>(std::clamp(v * t.typeScale, -kMaxTextSize, kMaxTextSize)); };
            ParaStyle s;
            s.align = p.align == af::Text::Align::Center ? ParaStyle::Align::Center : p.align == af::Text::Align::Right ? ParaStyle::Align::Right : ParaStyle::Align::Left;
            if (p.align == af::Text::Align::Justify) s.justify = ParaStyle::Justify::LastLeft;
            s.indentLeft = length(p.left), s.indentRight = length(p.right), s.indentFirst = length(p.first - p.left);
            s.spaceBefore = length(p.before), s.spaceAfter = length(p.after);
            if (p.leading) {
                const float fixed = static_cast<float>(std::clamp(*p.leading * t.typeScale, 0.01, 10 * kMaxTextSize));
                c.restyle(start, end, [&](CharStyle& k) {
                    if (k.leading <= 0) k.leading = fixed;
                });
            } else {
                double height = 1;
                if (!p.ofSize) {
                    const CharStyle& k = c.styleAt(start);
                    auto [known, fresh] = lineHeights_.try_emplace(k.family + '\n' + k.style, 0);
                    if (fresh && options_.lineHeight) known->second = options_.lineHeight(k.family, k.style);
                    height = known->second > 0 ? known->second : ParaStyle::kAutoLeading / 100;
                }
                s.autoLeading = static_cast<float>(std::clamp(p.autoLeading * height * 100, 0.0, double(ParaStyle::kMaxAutoLeading)));
            }
            all.push_back(std::move(s));
            if (next == std::string::npos) break;
            start = end;
        }
        c.setParaStyles(std::move(all));
    }

    // Le texte suit son tracé ou remplit sa forme ; ils sont posés dans le document, puis ramenés à l'espace du texte
    void flow(const af::Text& t, TextContent& c)
    {
        const double det = c.m[0] * c.m[3] - c.m[1] * c.m[2];
        Path p = path(*t.shape);
        if (p.subpaths.empty() || !(std::abs(det) > 1e-9)) return;
        const std::array<double, 6> linear{c.m[0], c.m[1], c.m[2], c.m[3], 0, 0};
        const auto back = [&](PathPoint& q) { q = {(q.x * c.m[3] - q.y * c.m[2]) / det, (q.y * c.m[0] - q.x * c.m[1]) / det}; };
        for (Subpath& s : p.subpaths)
            for (Knot& k : s.knots) back(k.anchor), back(k.in), back(k.out);
        TextContent placed = c;
        if (t.onPath) {
            const auto frame = PathFrame::make(p.subpaths.front(), 0);
            const double length = frame ? frame->length() : 0;
            if (!putTextOnPath(placed, p.subpaths.front(), t.start * length)) return;
            placed.shape->end = std::max(t.start, t.end) * length;
            placed.shape->flip = t.flip;
        } else if (!putTextInArea(placed, p)) {
            return;
        }
        placed.transform(linear);
        c = std::move(placed);
    }

    bool text(const af::Text& t, Layer& l)
    {
        const af::Point origin = t.frame ? af::Point{t.frame->x0, t.frame->y0} : t.anchor;
        const Matrix m = Matrix{1, 0, 0, 1, origin.x, origin.y}.then(t.transform).then(toDoc_);
        const double k = std::max(m.scale(), 1e-9);
        TextContent c;
        // L'étirement d'un cadre change ses côtés, pas la forme de ses caractères
        const double across = t.frame ? std::max(std::hypot(m.a, m.b), 1e-9) : k, down = t.frame ? std::max(std::hypot(m.c, m.d), 1e-9) : k;
        c.m = {m.a / across, m.b / across, m.c / down, m.d / down, m.e, m.f};
        if (std::any_of(c.m.begin(), c.m.end(), [](double v) { return !(std::abs(v) < kFar); })) {
            warn("textes dont la place n'est pas valide (laissés de côté)");
            return false;
        }
        for (const af::Run& r : t.runs) {
            CharStyle s;
            s.family = r.family;
            s.style = fontStyle(r.weight, r.italic);
            if (s.family.empty() && !r.postscript.empty()) std::tie(s.family, s.style) = fontOfPostScript(r.postscript);
            const double size = r.size * t.typeScale;
            if (!(size <= kMaxTextSize)) warn("textes de plus de 10 000 pixels de corps (ramenés à cette taille)");
            s.size = static_cast<float>(std::clamp(std::isfinite(size) ? size : kMaxTextSize, 0.01, kMaxTextSize));
            s.color = color(r.color);
            if (r.color.alpha < 0.999) warn("texte à demi transparent (importé opaque)");
            s.hscale = static_cast<float>(std::clamp(r.across * 100, 1.0, 1000.0));
            if (r.underline) s.styles |= CharStyle::Underline;
            if (r.strikethrough) s.styles |= CharStyle::Strikethrough;
            if (r.capitals) s.styles |= CharStyle::AllCaps;
            for (const std::string& f : r.features) feature(s, f);
            s.tracking = static_cast<int>(std::lround(std::clamp(r.tracking * 1000, -1e5, 1e5)));
            if (r.leading) s.leading = static_cast<float>(std::clamp(*r.leading * t.typeScale, 0.0, 10 * kMaxTextSize));
            std::string plain;
            for (size_t i = 0; i < r.text.size(); ++i) {
                // Affinity sépare les paragraphes par U+2029 ; un retour forcé, U+2028, reste tel quel
                if (r.text.compare(i, 3, "\u2029") == 0) plain += '\n', i += 2;
                else plain += r.text[i] == '\r' ? '\n' : r.text[i];
            }
            if (c.text.empty()) c.firstStyle() = s;
            else if (!(c.styleAt(c.text.size()) == s)) c.runs.push_back({c.text.size(), s});
            c.text += plain;
        }
        paragraphs(t, c);
        if (t.frame) {
            c.box = true;
            const auto side = [](double v) { return std::isfinite(v) ? std::clamp(v, 0.0, kFar) : 0; };
            c.boxW = side((t.frame->x1 - t.frame->x0) * across);
            c.boxH = side((t.frame->y1 - t.frame->y0) * down);
        }
        // Le retour qui finit le dernier paragraphe n'en ouvre pas un autre
        if (c.text.size() > 1 && c.text.back() == '\n') {
            c.text.pop_back();
            std::erase_if(c.runs, [&](const CharRun& r) { return r.start >= c.text.size(); });
            c.setParaStyles(c.paraStyles());
        }
        if (t.shape) {
            if (t.fromTop > 0) warn("texte centré ou en bas dans une forme (importé en haut)");
            flow(t, c);
        } else if (t.fromTop > 0 && c.box && options_.textHeight) {
            // Le cadre commence là où commence le texte
            const double above = (c.boxH - options_.textHeight(c)) * t.fromTop;
            if (above > 0) {
                c.m[4] += c.m[2] * above, c.m[5] += c.m[3] * above;
                c.boxH -= above;
            }
        }
        l.text = std::make_shared<const TextContent>(std::move(c));
        return true;
    }

    // ------------------------------------------------------------ images

    bool picture(const af::Picture& p, Layer& l)
    {
        const Matrix place = p.transform.then(toDoc_);
        if (!p.encoded) return resample(p.width, p.height, p.bytes.data(), true, place, l, false);
        std::optional<Document> image = options_.openImage ? options_.openImage(p.bytes) : std::nullopt;
        if (!image || image->width() <= 0 || image->height() <= 0) {
            warn("images incorporées qui ne se décodent pas (laissées de côté)");
            return false;
        }
        const auto w = static_cast<uint32_t>(image->width()), h = static_cast<uint32_t>(image->height());
        const uint64_t area = uint64_t(w) * h;
        if (area > kMaxPixels) {
            warn("images de plus de 64 mégapixels (laissées de côté)");
            return false;
        }
        if (!charge(area * 4)) return false;
        // Sa grille couvre la taille qu'Affinity donne à l'image, quelle que soit celle du fichier
        const Matrix m = Matrix{double(p.width) / w, 0, 0, double(p.height) / h, 0, 0}.then(place);
        const auto box = wholeBox(m, {0, 0, double(w), double(h)});
        if (!m.inverted() || (box && box->empty())) return false;
        if (box && uint64_t(box->w) * uint64_t(box->h) <= kMaxPixels) {
            // Une image placée garde son fichier : un objet dynamique au même placement
            if (!charge(tileBytes(*box))) return false;
            const Affine at{m.a, m.b, m.c, m.d, m.e, m.f};
            l = smartLayerFromDocument(std::move(*image), {}, tr("Image Affinity"), homographyOf(at));
            return true;
        }
        warn("images agrandies à plus de 64 mégapixels (importées en pixels, rognées à la zone de travail)");
        std::vector<uint8_t> pixels(size_t(area) * 4);
        image->composite(image->bounds(), pixels.data(), std::ptrdiff_t(w) * 4);
        return resample(w, h, pixels.data(), false, m, l, false);
    }

    void pixelMask(const af::Picture& p, Layer& l)
    {
        Layer gray;
        gray.pixels.setFillValue({0, 0, 0, 255});
        if (!resample(p.width, p.height, p.bytes.data(), false, p.transform.then(toDoc_), gray, true)) return;
        LayerMask m(0);
        m.pixels = std::move(gray.pixels);
        m.pixels.packGray();
        // Les masques d'Affinity cachent chacun une part : ils se croisent
        if (l.mask) l.mask->more.push_back(std::move(m));
        else l.mask = std::move(m);
    }

    // Les pixels src (RVBA) vus par m, en bilinéaire sur des valeurs prémultipliées, rognés à la zone de travail ; copie exacte
    // pour une translation entière. Hors de l'image : transparent, ou noir pour un masque
    bool resample(uint32_t w, uint32_t h, const uint8_t* src, bool straight, const Matrix& m, Layer& out, bool mask)
    {
        const auto inverse = m.inverted();
        const Rect r = boxIn(m, {0, 0, double(w), double(h)});
        if (!inverse || r.empty()) return true;
        if (uint64_t(r.w) * uint64_t(r.h) > kMaxPixels) {
            warn("images de plus de 64 mégapixels dans la zone de travail (laissées de côté)");
            return false;
        }
        if (!charge(tileBytes(r))) return false;
        const auto whole = [](double v) { return v == std::floor(v); };
        const bool exact = m.a == 1 && m.d == 1 && m.b == 0 && m.c == 0 && whole(m.e) && whole(m.f);
        const auto premultiplied = [&](int64_t x, int64_t y, double* px) {
            px[0] = px[1] = px[2] = px[3] = 0;
            if (x < 0 || y < 0 || x >= int64_t(w) || y >= int64_t(h)) return;
            const uint8_t* p = src + (size_t(y) * w + size_t(x)) * 4;
            const double a = straight ? p[3] / 255.0 : 1;
            for (int k = 0; k < 3; ++k) px[k] = p[k] * a;
            px[3] = p[3];
        };
        // Par bandes d'une tuile de haut, chacune dans ses propres rangées de tuiles
        std::vector<uint8_t> band;
        for (int top = r.y; top < r.bottom();) {
            const int bottom = std::min(r.bottom(), (top / kTile + 1) * kTile);
            band.assign(size_t(r.w) * size_t(bottom - top) * 4, 0);
            parallelRows(bottom - top, size_t(r.w) * size_t(bottom - top), [&](int row) {
                uint8_t* o = band.data() + size_t(row) * size_t(r.w) * 4;
                for (int col = 0; col < r.w; ++col, o += 4) {
                    const af::Point p = inverse->apply({r.x + col + 0.5, top + row + 0.5});
                    double sum[4] = {};
                    if (exact) {
                        premultiplied(int64_t(std::floor(p.x)), int64_t(std::floor(p.y)), sum);
                    } else {
                        const double fx = std::floor(p.x - 0.5), fy = std::floor(p.y - 0.5), tx = p.x - 0.5 - fx, ty = p.y - 0.5 - fy;
                        if (!(std::abs(fx) < 1e15 && std::abs(fy) < 1e15)) continue;
                        double px[4];
                        for (int i = 0; i < 4; ++i) {
                            const double weight = (i & 1 ? tx : 1 - tx) * (i & 2 ? ty : 1 - ty);
                            premultiplied(int64_t(fx) + (i & 1), int64_t(fy) + (i >> 1), px);
                            for (int k = 0; k < 4; ++k) sum[k] += px[k] * weight;
                        }
                    }
                    for (int k = 0; k < 4; ++k) o[k] = static_cast<uint8_t>(std::clamp(std::lround(sum[k]), 0L, 255L));
                    if (mask) o[3] = 255;
                }
            });
            out.pixels.writeRect({r.x, top, r.w, bottom - top}, band.data(), std::ptrdiff_t(r.w) * 4);
            top = bottom;
        }
        out.pixels.pruneEmpty();
        return true;
    }
};

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

AffinityPreview previewOf(af::Bytes file)
{
    constexpr size_t kMaxBytes = size_t(16) << 20;
    const af::Header h = af::readHeader(file);
    if (!h.thumbnailOffset) af::unsupported("aucun aperçu incorporé");
    if (h.thumbnailOffset < 72 || h.thumbnailOffset >= file.size) af::malformed("place de l'aperçu incorporé");
    af::Cursor c{file, static_cast<size_t>(h.thumbnailOffset)};
    if (std::memcmp(c.take(8), "\xff\xff\xff\xffThmb", 8) != 0) af::malformed("fiche de l'aperçu incorporé");
    const uint32_t version = c.u32(), length = c.u32(), start = c.u32(), zero = c.u32(), size = c.u32();
    if (version != 1 || c.u8() != 1) af::unsupported("version de l'aperçu incorporé");
    if (size > kMaxBytes) af::limited("aperçu incorporé de plus de 16 Mio");
    if (start != 29 || zero != 0 || length != uint64_t(size) + 13) af::malformed("longueurs de l'aperçu incorporé");
    const uint8_t* png = c.take(size);
    if (size < 33 || std::memcmp(png, "\x89PNG\r\n\x1a\n\0\0\0\rIHDR", 16) != 0) af::malformed("l'aperçu incorporé n'est pas un PNG");
    AffinityPreview out;
    out.width = be32(png + 16);
    out.height = be32(png + 20);
    if (!out.width || !out.height || out.width > 4096 || out.height > 4096) af::limited("aperçu incorporé de plus de 4 096 pixels de côté");
    // Un PNG entier et un seul, de forme simple : chaque bloc vérifié avant de passer au décodeur
    af::Cursor chunks{{png, size}, 8};
    bool palette = false, pixels = false, ended = false;
    for (bool first = true;; first = false) {
        const size_t at = chunks.pos;
        const uint32_t bytes = be32(chunks.take(4));
        const uint8_t* body = chunks.take(size_t(bytes) + 4);
        if (crc32(crc32(0, nullptr, 0), body, bytes + 4) != be32(chunks.take(4))) af::malformed("somme d'un bloc PNG de l'aperçu");
        const std::string_view kind(reinterpret_cast<const char*>(body), 4);
        if (!std::all_of(kind.begin(), kind.end(), [](char k) { return (k >= 'A' && k <= 'Z') || (k >= 'a' && k <= 'z'); })) af::malformed("bloc PNG de l'aperçu");
        if (kind == "IHDR" ? !first || at != 8 : kind == "PLTE" ? palette || pixels : kind == "IDAT" ? ended : false) af::malformed("ordre des blocs PNG de l'aperçu");
        palette |= kind == "PLTE";
        if (kind == "IDAT") pixels = true;
        else if (pixels) ended = true;
        if (kind == "IEND") {
            if (!pixels || bytes || chunks.left()) af::malformed("fin du PNG de l'aperçu");
            break;
        }
        const bool known = kind == "IHDR" || kind == "PLTE" || kind == "IDAT";
        if ((!known && kind[0] <= 'Z') || kind == "zTXt" || kind == "iTXt" || kind == "iCCP" || kind == "acTL" || kind == "fcTL" || kind == "fdAT")
            af::unsupported("bloc PNG de l'aperçu");
    }
    out.png.assign(png, png + size);
    return out;
}

} // namespace

bool isAffinity(const uint8_t* data, size_t size) { return af::isContainer({data, size}); }

std::optional<AffinityPreview> affinityPreview(const uint8_t* data, size_t size, std::string& error)
{
    try {
        return previewOf({data, size});
    } catch (const af::Error& e) {
        error = e.what();
        return std::nullopt;
    }
}

namespace {

// Le document, construit en RVB 8 bits, passe dans le mode et la profondeur de l'original. Faux s'il y perdrait des calques de
// réglage (il reste alors en RVB 8 bits) ou si son format est inconnu.
bool toOwnFormat(Document& doc, unsigned format, const IccProfilePtr& inks)
{
    ColorMode mode = ColorMode::Rgb;
    SampleType depth = SampleType::U8;
    std::optional<LossyMode> lossy;
    switch (format) {
    case 0: return true;
    case 1: depth = SampleType::U16; break;
    case 2: mode = ColorMode::Grayscale, lossy = LossyMode::Grayscale; break;
    case 3: mode = ColorMode::Grayscale, depth = SampleType::U16, lossy = LossyMode::Grayscale; break;
    case 4: mode = ColorMode::Cmyk, lossy = LossyMode::Cmyk; break;
    case 5: mode = ColorMode::Lab, depth = SampleType::U16, lossy = LossyMode::Lab; break;
    case 9: depth = SampleType::F32, lossy = LossyMode::Bits32; break;
    default: return false;
    }
    if (lossy && losesAdjustments(doc, *lossy)) return false;
    // La profondeur d'abord : la conversion de mode ne s'arrondit pas à 8 bits
    if (depth != SampleType::U8) convertDepth(doc, depth, false, {}, {});
    if (mode == ColorMode::Cmyk && inks && inks->isOutputCapable() && convertToProfile(doc, inks, {})) return true;
    return mode == ColorMode::Rgb || convertMode(doc, mode, false, {});
}

} // namespace

AffinityResult readAffinity(const uint8_t* data, size_t size, const AffinityOptions& options)
{
    AffinityResult out;
    std::string native;
    std::optional<af::Document> model;
    try {
        model = af::readDocument({data, size}, {}, options.imagePixels);
    } catch (const af::Error& e) {
        native = e.what();
    }
    if (model) {
        try {
            Builder b(*model, options);
            b.document(*model);
            out.doc = std::move(b.doc);
            if (!toOwnFormat(out.doc, model->format, b.inks)) b.warnings.push_back(tr("mode ou profondeur du document (ouvert en RVB 8 bits)"));
            const std::string line = tr("Affinity : non importé ou approché : %1.");
            for (auto* list : {&model->warnings, &b.warnings})
                for (const std::string& w : *list) out.warnings.push_back(arg(line, w));
            out.ok = true;
        } catch (const af::Error& e) {
            out.error = e.what();
        }
        return out;
    }
    std::string why;
    const auto preview = affinityPreview(data, size, why);
    std::optional<Document> image = preview && options.openImage ? options.openImage(preview->png) : std::nullopt;
    if (!image || image->layerCount() == 0) {
        if (preview) why = tr("son image ne se décode pas");
        out.error = arg(arg(tr("%1 ; son aperçu incorporé est illisible aussi (%2)"), native), why);
        return out;
    }
    out.doc = std::move(*image);
    Layer& l = out.doc.layer(0);
    l.name = tr("Aperçu Affinity");
    l.background = false;
    l.locks = 0;
    out.ok = out.preview = true;
    out.warnings.push_back(arg(arg(arg(tr("Le document Affinity n'a pas pu être lu (%1). Seul son aperçu incorporé, un PNG de %2 × %3 pixels, est ouvert ; il peut être plus petit que le document et n'a ni calques, ni "
                                          "tracés, ni textes, ni pages. Enregistrez une copie : le fichier Affinity ne peut pas être réécrit. Pour l'image en pleine taille, exportez un PSD ou un PNG depuis Affinity."),
                                       native),
                                   std::to_string(preview->width)),
                               std::to_string(preview->height)));
    return out;
}

} // namespace img

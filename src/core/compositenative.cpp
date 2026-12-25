// Fusion des calques en virgule flottante : documents 16 et 32 bits, CMJN, Lab et gris (Document::compositeNative).
//
// Mêmes règles que Document::composite (document.cpp), au calcul près : couleurs droites en flottant, mélange de PhotoCraft
// pour la profondeur et le mode (crates/compose/src : composite.rs, advanced.rs, native.rs, native_lab.rs, cmyk.rs et
// cmyk_split.rs). Un document CMJN dont chaque calque se mélange encre par encre est fusionné dans ses encres : le même
// compositeur passe deux fois sur leur luminosité (1 - encre), cyan-magenta-jaune puis noir.
#include "document.h"

#include "adjustnative.h"
#include "cameraraw.h"
#include "blendnative.h"
#include "clarity.h"
#include "layermask.h"
#include "lutexport.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>

namespace img {

namespace {

using Rgb = std::array<float, 3>;
constexpr float kNeutral = 128.f / 255.f; // a et b d'un gris Lab

struct Buf {
    Rect rect;
    std::vector<PxF> px;
    explicit Buf(Rect r) : rect(r), px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h), PxF{}) {}
    PxF* row(int y) { return px.data() + static_cast<size_t>(y) * static_cast<size_t>(rect.w); }
    const PxF* row(int y) const { return px.data() + static_cast<size_t>(y) * static_cast<size_t>(rect.w); }
};

// Place d'une pile pour le masquage : au niveau supérieur, et dans un groupe isolé
struct Scope {
    bool root, isolated;
};

// Niveaux par unité : le résultat d'un calque de réglage est arrondi à la profondeur du document (0 : flottant)
float quantumOf(SampleType s) { return s == SampleType::U8 ? 255.f : s == SampleType::U16 ? 32768.f : 0.f; }

// Mélange prémultiplié borné (masquage, masque qui cache les effets) : PhotoCraft borne aussi en 32 bits
PxF mixBounded(const PxF& a, const PxF& b, float k)
{
    PxF o = mixExact(a, b, k);
    for (size_t c = 0; c < 4; ++c) o[c] = std::clamp(o[c], 0.f, 1.f);
    return o;
}

float clampedOver(float v, float a, bool hdr) { return hdr ? v / a : std::clamp(v / a, 0.f, 1.f); }

bool hasEffects(const Layer& l) { return l.style && l.style->active() && !l.adjustment && !l.filterLayer; }

bool separable(BlendMode m)
{
    switch (m) {
    case BlendMode::PassThrough:
    case BlendMode::Hue:
    case BlendMode::Saturation:
    case BlendMode::Color:
    case BlendMode::Luminosity:
    case BlendMode::DarkerColor:
    case BlendMode::LighterColor: return false;
    default: return true;
    }
}

bool strokedShape(const Layer& l) { return l.shape && l.fill && l.stroke && l.vmask && l.vmask->enabled && l.stroke->width > 0 && l.stroke->opacity > 0; }

// Contenu d'un calque de remplissage, en couleurs du document : RVB droit, ou encres d'un document CMJN
class FillPaint {
public:
    using Color = std::array<float, 4>;
    FillPaint(const FillContent& f, Rect frame, const DocumentColor& c) : f_(f), frame_(frame), c_(c), inks_(c.format.mode == ColorMode::Cmyk && f.kind != FillContent::Kind::Pattern)
    {
        if (f.kind == FillContent::Kind::Pattern) {
            if (f.patternWidth > 0 && f.patternHeight > 0 && f.patternPixels.size() == static_cast<size_t>(f.patternWidth) * static_cast<size_t>(f.patternHeight) * 4)
                tile_.emplace(PatternTile::in(&c, f.patternPixels, f.patternExact, f.patternWidth, f.patternHeight, f.scale, f.patternAngle));
            return;
        }
        if (f.kind == FillContent::Kind::Gradient && !f.stops.empty()) {
            if (inks_ && f.method == GradientMethod::Classic && f.smoothness <= 0) {
                // D'un arrêt à l'autre dans les encres (PhotoCraft, render_cmyk_fill)
                for (const auto& [t, rgb] : f.stops) stops_.emplace_back(t, color(rgb));
                splitMidpoints(stops_, f.midpoints);
            } else
                for (const auto& [t, rgb] : bakeGradientColors(f.stops, f.midpoints, f.smoothness, f.method)) stops_.emplace_back(t, color(rgb));
            if (!f.opacity.empty()) alphas_ = bakeGradientOpacity(f.opacity, f.opacityMidpoints, f.smoothness, f.method);
            return;
        }
        solid_ = stored(color(f.kind == FillContent::Kind::Solid ? f.color : Rgb{1, 1, 1}));
    }
    // out(i, couleur, alpha)
    template <class F> void row(int x, int y, int n, F out) const
    {
        if (f_.kind == FillContent::Kind::Pattern) {
            const double ox = (f_.align ? frame_.x : 0) + double(f_.patternX), oy = (f_.align ? frame_.y : 0) + double(f_.patternY);
            for (int i = 0; i < n; ++i) {
                const std::array<float, 4> p = tile_ ? tile_->at(x + i + 0.5 - ox, y + 0.5 - oy) : std::array<float, 4>{1, 1, 1, 1};
                if (p[3] <= 0.f) {
                    out(i, Color{}, 0.f);
                    continue;
                }
                const bool own = tile_ && tile_->converted();
                const Rgb rgb = own ? Rgb{p[0] / p[3], p[1] / p[3], p[2] / p[3]}
                                    : documentRgb(&c_, {std::min(p[0] / p[3], 1.f), std::min(p[1] / p[3], 1.f), std::min(p[2] / p[3], 1.f)});
                out(i, Color{rgb[0], rgb[1], rgb[2], 0.f}, p[3]);
            }
            return;
        }
        if (stops_.empty()) {
            for (int i = 0; i < n; ++i) out(i, solid_, 1.f);
            return;
        }
        const float q = quantumOf(c_.format.sample);
        for (int i = 0; i < n; ++i) {
            const float t = fillGradientPosition(f_, frame_, static_cast<float>(x + i) + 0.5f, static_cast<float>(y) + 0.5f);
            Color c = at(t);
            if (f_.dither) {
                const float d = fillDither(x + i, y) / 255.f;
                for (float& v : c) {
                    v = std::clamp(v + d, 0.f, 1.f);
                    if (q > 0 && !inks_) v = std::floor(v * q + 0.5f) / q;
                }
            }
            out(i, inks_ ? stored(c) : c, alphaAt(t));
        }
    }
    bool inks() const { return inks_; }

private:
    Color color(const Rgb& srgb) const
    {
        if (inks_) {
            const auto* held = f_.inks.find(srgb);
            return held ? *held : rgbToCmyk(srgb, c_.cmyk.get());
        }
        const Rgb v = documentRgb(&c_, srgb);
        return {v[0], v[1], v[2], 0.f};
    }
    // Les encres d'un remplissage sont celles que garderait un calque de pixels
    Color stored(Color c) const
    {
        if (!inks_ || c_.format.sample == SampleType::F32) return c;
        const float q = c_.format.sample == SampleType::U8 ? 255.f : 65535.f;
        for (float& v : c) v = std::floor(std::clamp(v, 0.f, 1.f) * q + 0.5f) / q;
        return c;
    }
    Color at(float t) const
    {
        if (t <= stops_.front().first) return stops_.front().second;
        for (size_t k = 1; k < stops_.size(); ++k)
            if (t <= stops_[k].first) {
                const auto& [p0, c0] = stops_[k - 1];
                const auto& [p1, c1] = stops_[k];
                const float u = p1 > p0 ? (t - p0) / (p1 - p0) : 0;
                Color c;
                for (size_t j = 0; j < 4; ++j) c[j] = c0[j] + (c1[j] - c0[j]) * u;
                return c;
            }
        return stops_.back().second;
    }
    float alphaAt(float t) const
    {
        if (alphas_.empty()) return 1.f;
        if (t <= alphas_.front().first) return alphas_.front().second;
        for (size_t k = 1; k < alphas_.size(); ++k)
            if (t <= alphas_[k].first) {
                const float span = alphas_[k].first - alphas_[k - 1].first;
                return alphas_[k - 1].second + (alphas_[k].second - alphas_[k - 1].second) * (span > 0 ? (t - alphas_[k - 1].first) / span : 0);
            }
        return alphas_.back().second;
    }

    const FillContent& f_;
    Rect frame_;
    const DocumentColor& c_;
    bool inks_;
    Color solid_{};
    std::vector<std::pair<float, Color>> stops_;
    std::vector<std::pair<float, float>> alphas_;
    std::optional<PatternTile> tile_;
};

// Recherche des couleurs du voile (Document::findHazeColors) : chaque calque Correction du voile y note la couleur la
// plus claire de ce qu'il reçoit, tuile après tuile
struct HazeRecorder {
    std::mutex lock;
    Document::HazeColors settled; // calques trouvés par les passes précédentes : ils s'appliquent avec leur couleur
    Document::HazeColors found;   // le plus clair vu jusqu'ici par les autres
    uint64_t target = 0;          // uid du calque cherché par cette passe
    std::set<uint64_t> below;     // uid des calques sous lui : les seuls dont le résultat est lu, donc calculé
};

} // namespace

// Le compositeur : une fusion d'un rectangle du document
class NativeCompositor {
public:
    // Cmy et K : les tampons RVB portent la luminosité de trois encres
    enum class Planes : uint8_t { None, Cmy, K };
    NativeCompositor(const Document& d, Planes p) : NativeCompositor(d, p, d.color) {}
    // recorder : ce rendu cherche les couleurs du voile. haze : il s'en sert (pas une grille de table de couleurs)
    NativeCompositor(const Document& d, Planes p, const DocumentColor& color, HazeRecorder* recorder = nullptr, bool haze = true)
        : doc_(d), c_(color), planes_(p), space_(p == Planes::None ? BlendSpace::of(color.format) : BlendSpace{}), quantum_(quantumOf(color.format.sample)), recorder_(recorder)
    {
        // Les couleurs du voile avant tout travail : une tuile qui les attendrait au milieu d'un calcul partagé (les
        // cartes d'un style) bloquerait la passe qui les cherche, laquelle attend ce même calcul
        if (haze && !recorder_ && p == Planes::None) haze_ = d.hazeColors();
    }

    // La grille remplace le fond, y compris pour un masquage fort. Les autres calques gardent
    // leurs pixels natifs et leur position dans le document. Aucune tuile du fond n'est allouée.
    void lutRow(int y, std::vector<PxF>& row)
    {
        Buf band({0, y, static_cast<int>(row.size()), 1});
        band.px = row;
        auto layers = doc_.childrenOf(-1);
        if (doc_.hasBackground() && !layers.empty() && layers.front() == 0) layers.erase(layers.begin());
        lutBackground_ = &row;
        lutY_ = y;
        stack(layers, band, {true, false});
        lutBackground_ = nullptr;
        row.swap(band.px);
    }

    // Une seule traversée de la pile, même pour plusieurs filtres successifs.
    // Les erreurs de bord de chaque passe restent dans la marge cumulée.
    Rect input(Rect r, int margin) const
    {
        if (margin <= 0) return r;
        const Rect wide{r.x - margin, r.y - margin, r.w + 2 * margin, r.h + 2 * margin};
        return r.united(wide.intersected(doc_.bounds()));
    }

    Buf run(Rect r, int margin = 0)
    {
        const Rect area = input(r, margin);
        if (planes_ == Planes::None && !recorder_ && margin > 0 && area == doc_.bounds() && margin >= std::max(area.w, area.h) &&
            std::ranges::any_of(doc_.layers(), [](const Layer& l) { return l.adjustment && l.adjustment->needsFullFrame(); })) {
            const auto pixels = doc_.spatialComposite([&] {
                Buf full(area);
                stack(doc_.childrenOf(-1), full, {true, false});
                return std::move(full.px);
            });
            Buf out(r);
            for (int y = 0; y < r.h; ++y)
                std::copy_n(pixels->data() + size_t(r.y + y) * area.w + r.x, r.w, out.row(y));
            return out;
        }
        Buf b(area);
        stack(doc_.childrenOf(-1), b, {true, false});
        if (r == area) return b;
        Buf out(r);
        for (int y = 0; y < r.h; ++y) std::copy_n(b.row(r.y - area.y + y) + (r.x - area.x), r.w, out.row(y));
        return out;
    }

    // Le même rendu pour la recherche des couleurs du voile
    void record(Rect r, int margin)
    {
        Buf b(input(r, margin));
        stack(doc_.childrenOf(-1), b, {true, false});
    }

    // Le contenu d'un calque, dosé par ses masques (use : 1 de fusion, 2 vectoriel), sans son mode ni son opacité ; rien
    // pour un calque de réglage
    std::optional<Buf> content(int i, Rect r, int use = 3, bool boardBackground = true)
    {
        const Layer& l = layer(i);
        if (l.adjustment || l.filterLayer) return std::nullopt;
        Buf b(r);
        if (l.group) {
            if (l.artboard) {
                // Plan de travail : son fond et ses calques, découpés à son rectangle
                const Rect in = r.intersected(l.artboard->rect);
                if (!in.empty()) {
                    Buf board(in);
                    if (boardBackground) background(*l.artboard, board);
                    stack(doc_.childrenOf(i), board, {false, true});
                    for (int y = 0; y < in.h; ++y) std::copy_n(board.row(y), in.w, b.row(in.y - r.y + y) + (in.x - r.x));
                }
            } else {
                stack(doc_.childrenOf(i), b, {false, true});
            }
        } else if (strokedShape(l)) {
            auto [fill, stroke] = shapeParts(l, r);
            return mergeStroke(l, std::move(fill), stroke, masks(l, r, use & 1), 1.f, masks(l, r, use & 2));
        } else if (l.showsFillRendering()) {
            pixelsInto(renderedFillLayer(l), b);
        } else if (l.fill) {
            fillInto(l, b);
        } else {
            pixelsInto(l, b);
        }
        applyMask(b, masks(l, r, use));
        if (l.frame) strokeInto(b, l, 1.f);
        return b;
    }

private:
    const Layer& layer(int i) const { return doc_.layers_[static_cast<size_t>(i)]; }
    static float opacity(const Layer& l) { return l.opacity / 255.f; }
    static float fill(const Layer& l) { return l.fillOpacity / 255.f; }
    static BlendMode mode(const Layer& l) { return l.blend == BlendMode::PassThrough ? BlendMode::Normal : l.blend; }
    bool shown(int i) const { return layer(i).visible && layer(i).opacity > 0; }
    bool anyShown(const std::vector<int>& v) const
    {
        return std::any_of(v.begin(), v.end(), [&](int i) { return shown(i); });
    }
    bool blendIf(const Layer& l) const { return (c_.format.mode == ColorMode::Rgb || c_.format.colors() == 1) && l.advanced.blendIfActive(); }
    // Couches décochées : R, V, B ; la couche unique d'un document en gris. Sans équivalent dans les autres modes
    unsigned excluded(const Layer& l) const
    {
        if (c_.format.mode == ColorMode::Rgb) return l.advanced.excluded & 7u;
        return c_.format.colors() == 1 && (l.advanced.excluded & 1) ? 7u : 0u;
    }
    // Une couleur sRVB du document (effet, contour, fond) dans les tampons ; held : ses encres exactes, si elle en a
    Rgb paint(const Rgb& srgb, const ExactInks* held = nullptr) const
    {
        if (c_.format.mode != ColorMode::Cmyk) return documentRgb(&c_, srgb);
        const auto* k = held ? held->find(srgb) : nullptr;
        const std::array<float, 4> ink = k ? *k : rgbToCmyk(srgb, c_.cmyk.get());
        return planes_ == Planes::None ? cmykToRgb(ink, c_.cmyk.get()) : plane(ink);
    }
    Rgb plane(const std::array<float, 4>& ink) const
    {
        if (planes_ == Planes::K) return {1 - ink[3], 1 - ink[3], 1 - ink[3]};
        return {1 - ink[0], 1 - ink[1], 1 - ink[2]};
    }
    void quantize(Buf& b) const
    {
        if (quantum_ <= 0) return;
        const float q = quantum_;
        for (PxF& p : b.px)
            for (float& v : p) v = std::floor(v * q + 0.5f) / q;
    }
    void background(const Artboard& a, Buf& b) const
    {
        const Rgba8 bg = a.fill();
        if (!bg.a) return;
        const auto s = [&](uint8_t v) { return std::min(1.f, static_cast<float>(v) / static_cast<float>(bg.a)); };
        const bool exact = a.background == Artboard::Background::Custom && a.color.light;
        const Rgb c = paint(exact ? codedRgb(a.color) : Rgb{s(bg.r), s(bg.g), s(bg.b)});
        const std::vector<PxF> line(static_cast<size_t>(b.rect.w), PxF{c[0], c[1], c[2], bg.a / 255.f});
        for (int y = 0; y < b.rect.h; ++y) compositeRow(b.row(y), line.data(), b.rect.w, BlendMode::Normal, 1, 1, space_, b.rect.x, b.rect.y + y);
    }
    // Valeurs des masques d'un calque (vide : aucun)
    std::vector<float> masks(const Layer& l, Rect r, int use = 3) const
    {
        std::vector<float> v;
        if ((use & 2) && l.vmask && l.vmask->enabled) {
            const auto aligned = alignedShapeMask(l);
            v = vectorMaskCoverageExact(aligned ? *aligned : *l.vmask, r, doc_.bounds());
        }
        if (!(use & 1) || !l.mask || !l.mask->enabled) return v;
        std::vector<float> row(static_cast<size_t>(r.w));
        const bool both = !v.empty();
        if (!both) v.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        for (int y = 0; y < r.h; ++y) {
            readEffectiveMaskRow(*l.mask, doc_.bounds(), r.x, r.y + y, r.w, row.data());
            float* o = v.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w);
            for (size_t x = 0; x < row.size(); ++x) o[x] = both ? o[x] * row[x] : row[x];
        }
        return v;
    }
    static float at(const std::vector<float>& m, size_t i) { return m.empty() ? 1.f : m[i]; }
    static void applyMask(Buf& b, const std::vector<float>& m)
    {
        if (m.empty()) return;
        for (size_t i = 0; i < b.px.size(); ++i) b.px[i][3] *= m[i];
    }

    void pixelsInto(const Layer& l, Buf& b) const
    {
        const Rect local = b.rect.translated(-l.x, -l.y);
        if (planes_ == Planes::None) {
            const auto* source = lutBackground_ && doc_.color.format.plainRgb8() ? nullptr : &doc_.color;
            readRgba(l.pixels, source, local, b.px.front().data());
            return;
        }
        if (local.intersected(l.pixels.bounds()).empty()) return;
        std::vector<float> in(b.px.size() * 5);
        readNative(l.pixels, c_, local, in.data());
        for (size_t i = 0; i < b.px.size(); ++i) {
            const float* p = in.data() + i * 5;
            if (!(p[4] > 0.f)) continue;
            const Rgb v = plane({p[0], p[1], p[2], p[3]});
            b.px[i] = {v[0], v[1], v[2], p[4]};
        }
    }
    void fillInto(const Layer& l, Buf& b, bool stroke = false) const
    {
        const Rect part = doc_.buildingEffectShape() && !stroke ? b.rect.intersected(doc_.bounds()) : b.rect;
        if (part.empty()) return;
        const FillPaint f(*l.fill, fillFrame(l, doc_.bounds()), c_);
        FillPaint::Color last{-1, -1, -1, -1};
        Rgb shown{};
        for (int y = part.y; y < part.bottom(); ++y) {
            PxF* o = b.row(y - b.rect.y) + (part.x - b.rect.x);
            f.row(part.x, y, part.w, [&](int i, const FillPaint::Color& c, float a) {
                if (!f.inks()) {
                    o[i] = {c[0], c[1], c[2], a};
                    return;
                }
                if (c != last) {
                    shown = planes_ == Planes::None ? cmykToRgb(c, c_.cmyk.get()) : plane(c);
                    last = c;
                }
                o[i] = {shown[0], shown[1], shown[2], a};
            });
        }
    }
    // Contour d'un calque de forme ou d'un cadre, dans sa couleur
    Buf strokeOf(const Layer& l, Rect r) const
    {
        const ShapeStroke& st = *l.stroke;
        const auto aligned = alignedShapeMask(l);
        const auto& mask = aligned ? *aligned : *l.vmask;
        const std::vector<float> cov = strokeCoverage(mask.path, st, r);
        if (st.paint) {
            Layer source;
            source.fill = st.paint;
            source.vmask = mask;
            Buf result(r);
            fillInto(source, result, true);
            for (size_t i = 0; i < result.px.size(); ++i) result.px[i][3] *= std::clamp(cov[i] * st.opacity, 0.f, 1.f);
            return result;
        }
        const Rgb c = paint(st.color, &st.inks);
        Buf b(r);
        for (size_t i = 0; i < b.px.size(); ++i) b.px[i] = {c[0], c[1], c[2], std::clamp(cov[i] * st.opacity, 0.f, 1.f)};
        return b;
    }
    void strokeInto(Buf& b, const Layer& l, float op) const
    {
        if (!l.stroke || !l.vmask || !l.vmask->enabled || !(l.stroke->width > 0) || l.stroke->opacity <= 0) return;
        blend(b, strokeOf(l, b.rect), BlendMode::Normal, op, 1.f);
    }
    // Le fond et le contour d'un calque de forme ; le tracé ne dose que le fond, le masque de fusion dose les deux
    std::pair<Buf, Buf> shapeParts(const Layer& l, Rect r) const
    {
        Buf f(r);
        fillInto(l, f);
        return {std::move(f), strokeOf(l, r)};
    }
    Buf mergeStroke(const Layer&, Buf fillPart, const Buf& stroke, const std::vector<float>& mask, float fillOpacity, const std::vector<float>& shape) const
    {
        for (size_t i = 0; i < fillPart.px.size(); ++i) {
            PxF& p = fillPart.px[i];
            p[3] *= fillOpacity * at(shape, i);
            p = compositeExact(BlendMode::Normal, p, stroke.px[i], 1.f, space_);
            p[3] *= at(mask, i);
        }
        return fillPart;
    }
    // Le Fond ne dose que l'intérieur d'une forme à contour, sauf dans les huit modes spéciaux où il entre dans le mélange
    static bool splitFill(const Layer& l) { return l.fillOpacity < 255 && (l.fillOpacity == 0 || !fillIsSpecial(l.blend)) && strokedShape(l); }

    // L'espace de mélange d'un calque : un texte s'y fond avec son gamma
    BlendSpace spaceOf(const Layer& l) const
    {
        BlendSpace s = space_;
        s.gamma = textGamma(l);
        return s;
    }
    void blend(Buf& dst, const Buf& src, BlendMode m, float op, float f) const { blend(dst, src, m, op, f, space_); }
    static void blend(Buf& dst, const Buf& src, BlendMode m, float op, float f, const BlendSpace& space)
    {
        for (int y = 0; y < dst.rect.h; ++y) compositeRow(dst.row(y), src.row(y), dst.rect.w, m, op, f, space, dst.rect.x, dst.rect.y + y);
    }
    // Le contenu d'un calque (masques compris) avec son mode, son opacité et son fond
    void blendLayer(Buf& dst, const Buf& src, const Layer& l) const
    {
        const BlendSpace space = spaceOf(l);
        if (l.advanced.transparencyShapes || !fillIsSpecial(l.blend)) {
            blend(dst, src, l.blend, opacity(l), fill(l), space);
            return;
        }
        // Huit modes spéciaux sans « Les calques transparents définissent la forme » : la transparence du calque entre dans
        // le mélange comme son fond, les masques seuls couvrent
        const std::vector<float> m = masks(l, dst.rect);
        for (size_t i = 0; i < dst.px.size(); ++i) {
            const PxF& s = src.px[i];
            if (s[3] <= 0.f) continue;
            const float cover = std::max(at(m, i), s[3]), own = std::clamp(s[3] / cover, 0.f, 1.f);
            dst.px[i] = compositeExactFill(l.blend, dst.px[i], {s[0], s[1], s[2], cover}, opacity(l), fill(l) * own, space);
        }
    }

    void stack(const std::vector<int>& children, Buf& b, Scope scope)
    {
        // Bas de la pile, pour un masquage faible
        std::optional<Buf> floor;
        if (!scope.root && std::any_of(children.begin(), children.end(), [&](int i) { return shown(i) && !layer(i).clipped && layer(i).advanced.knockout == 1; })) floor = b;
        for (size_t k = 0; k < children.size();) {
            const int i = children[k];
            const size_t at = k;
            size_t end = k + 1;
            std::vector<int> clipped;
            for (; end < children.size() && layer(children[end]).clipped; ++end)
                if (shown(children[end])) clipped.push_back(children[end]);
            k = end;
            if (!shown(i)) continue;
            if (layer(i).filterLayer) {
                filter(i, clipped, b);
                quantize(b);
                continue;
            }
            // Un calque ne coûte que ce qu'il couvre
            if (const Rect part = doc_.childReach(children, at, end, b.rect, true); part != b.rect) {
                if (part.empty()) continue;
                Buf in(part);
                const int dx = part.x - b.rect.x, dy = part.y - b.rect.y;
                for (int y = 0; y < part.h; ++y) std::copy_n(b.row(dy + y) + dx, part.w, in.row(y));
                composite(i, clipped, in, nullptr, scope);
                for (int y = 0; y < part.h; ++y) std::copy_n(in.row(y), part.w, b.row(dy + y) + dx);
                continue;
            }
            const std::optional<Buf> target = knockoutTarget(layer(i), floor ? &*floor : nullptr, b.rect, scope);
            composite(i, clipped, b, target ? &*target : nullptr, scope);
            if (layer(i).adjustment) quantize(b);
        }
    }

    std::optional<Buf> knockoutTarget(const Layer& l, const Buf* floor, Rect r, Scope scope)
    {
        if (!l.advanced.knockout) return std::nullopt;
        if (l.advanced.knockout == 1 && floor) return *floor;
        Buf t(r);
        if (!scope.isolated && lutBackground_) {
            const Rect in = r.intersected({0, lutY_, static_cast<int>(lutBackground_->size()), 1});
            if (!in.empty()) std::copy_n(lutBackground_->data() + in.x, in.w, t.row(in.y - r.y) + (in.x - r.x));
        } else if (!scope.isolated && doc_.hasBackground() && shown(0)) composite(0, {}, t, nullptr, {true, false});
        return t;
    }

    void composite(int i, const std::vector<int>& clipped, Buf& b, const Buf* target, Scope scope)
    {
        const Layer& l = layer(i);
        if (!l.advanced.blendClipped && !l.adjustment && !clipped.empty()) {
            clippedOneByOne(i, clipped, b, target, scope);
            return;
        }
        const bool limited = excluded(l) || blendIf(l);
        std::optional<Buf> before;
        if (limited) before = b;
        if (target) knockout(i, b, *target, false, [&](Buf& o) { plain(i, clipped, o, scope); });
        else plain(i, clipped, b, scope);
        if (limited) finish(i, *before, b);
    }

    // Couches décochées et Fusion si : ce qui était dessous revient
    void finish(int i, const Buf& before, Buf& out, const Buf* filtered = nullptr)
    {
        const Layer& l = layer(i);
        if (const unsigned x = excluded(l))
            for (size_t p = 0; p < out.px.size(); ++p)
                for (size_t c = 0; c < 3; ++c)
                    if (x & (1u << c)) out.px[p][c] = before.px[p][c];
        if (!blendIf(l)) return;
        std::optional<Buf> own;
        if (l.adjustment) {
            own = before;
            adjust(l, *own);
        } else if (!filtered && (!l.group || blendIfGroups_ < 2)) {
            blendIfGroups_ += l.group;
            own = content(i, out.rect);
            blendIfGroups_ -= l.group;
        }
        for (size_t p = 0; p < out.px.size(); ++p) {
            const PxF &b = before.px[p], r = out.px[p];
            const float k = blendIfWeight(l.advanced, filtered ? filtered->px[p] : own ? own->px[p] : r) * blendIfWeight(l.advanced, b, 1);
            if (k >= 1.f) continue;
            out.px[p] = mixExact(b, r, k);
            for (size_t c = 0; c < 3; ++c) out.px[p][c] = std::clamp(out.px[p][c], 0.f, 1.f);
        }
    }
    float blendIfWeight(const AdvancedBlending& a, const PxF& p, size_t side = 0) const
    {
        if (p[3] <= 0.f) return 1.f;
        // Comparé à la précision 16 bits de Photoshop : sur le pas d'un niveau entier, c'est ce niveau
        const auto level = [](float x) {
            x = std::clamp(x, 0.f, 1.f);
            const float v = x * 255.f, whole = std::round(v);
            return std::round(x * 32768.f) == std::round(whole * 32768.f / 255.f) ? whole : v;
        };
        const auto weight = [whole8 = c_.format.plainRgb8()](const BlendRange& r, float v) { return r.weight(v, whole8); };
        const float v0 = level(p[0]);
        if (c_.format.colors() == 1) return weight(a.blendIf[0][side], v0) * weight(a.blendIf[1][side], v0);
        const float v1 = level(p[1]), v2 = level(p[2]), sum = 30.f * v0 + 59.f * v1 + 11.f * v2;
        const bool whole = v0 == std::floor(v0) && v1 == std::floor(v1) && v2 == std::floor(v2);
        return weight(a.blendIf[0][side], whole ? std::floor((sum + 49.f) / 100.f) : sum / 100.f) * weight(a.blendIf[1][side], v0) * weight(a.blendIf[2][side], v1) *
               weight(a.blendIf[3][side], v2);
    }

    // Masquage : dans la forme du calque, la cible remplace ce qui est dessous, puis le calque se pose ; son opacité dose
    // le tout. clipAlpha : calque écrêté, l'alpha de la base ne grandit pas
    template <class F> void knockout(int i, Buf& b, const Buf& target, bool clipAlpha, F draw)
    {
        const Layer& l = layer(i);
        std::vector<float> shape;
        if (l.advanced.transparencyShapes && !l.adjustment) {
            const std::optional<Buf> own = content(i, b.rect);
            shape.resize(own->px.size());
            for (size_t p = 0; p < shape.size(); ++p) shape[p] = own->px[p][3];
        } else {
            shape = masks(l, b.rect);
            if (shape.empty()) shape.assign(b.px.size(), 1.f);
        }
        const Buf before = b;
        for (size_t p = 0; p < shape.size(); ++p) {
            if (shape[p] <= 0.f) continue;
            const float a = b.px[p][3];
            b.px[p] = mixBounded(b.px[p], target.px[p], std::min(shape[p], 1.f));
            if (clipAlpha) b.px[p][3] = std::min(b.px[p][3], a);
        }
        std::optional<Buf> knocked;
        if (l.opacity < 255) knocked = b;
        draw(b);
        if (!knocked) return;
        const float rest = 1.f - opacity(l);
        for (size_t p = 0; p < shape.size(); ++p) {
            if (shape[p] <= 0.f) continue;
            PxF& o = b.px[p];
            const PxF &x = before.px[p], &k = knocked->px[p];
            const float a = std::clamp(o[3] + rest * (x[3] - k[3]), 0.f, 1.f);
            if (a <= 0.f) {
                o = {};
                continue;
            }
            for (size_t c = 0; c < 3; ++c) o[c] = std::clamp((o[c] * o[3] + rest * (x[c] * x[3] - k[c] * k[3])) / a, 0.f, 1.f);
            o[3] = a;
        }
    }

    // « Fusionner les calques écrêtés en tant que groupe » décochée : la base, puis chacun dans son mode, dans sa forme
    void clippedOneByOne(int i, const std::vector<int>& clipped, Buf& b, const Buf* target, Scope scope)
    {
        const Layer& l = layer(i);
        std::optional<Buf> floor;
        if (std::any_of(clipped.begin(), clipped.end(), [&](int c) { return layer(c).advanced.knockout == 1; })) floor = b;
        composite(i, {}, b, target, scope);
        const std::optional<Buf> own = content(i, b.rect);
        for (int c : clipped) {
            const Buf before = b;
            const std::optional<Buf> t = knockoutTarget(layer(c), floor ? &*floor : nullptr, b.rect, {false, scope.isolated});
            composite(c, {}, b, t ? &*t : nullptr, scope);
            for (size_t p = 0; p < b.px.size(); ++p)
                if (const float k = own->px[p][3] * opacity(l); k < 1.f) b.px[p] = mixBounded(before.px[p], b.px[p], std::max(k, 0.f));
        }
    }

    // Couleur du voile des pixels du tampon qui sont dans la zone de travail (ceux du dehors ne comptent pas)
    std::array<float, 3> ownHaze(const Buf& b) const
    {
        const bool linear = linearLight(c_.format);
        const Rect in = b.rect.intersected(doc_.bounds());
        if (in == b.rect) return hazeColor(b.px.data(), b.px.size(), linear);
        std::array<float, 3> haze{};
        for (int y = in.y; y < in.bottom(); ++y) {
            const std::array<float, 3> row = hazeColor(b.row(y - b.rect.y) + (in.x - b.rect.x), static_cast<size_t>(in.w), linear);
            for (size_t c = 0; c < 3; ++c) haze[c] = std::max(haze[c], row[c]);
        }
        return haze;
    }
    // La couleur du voile d'un calque Correction du voile : celle de tout ce qu'il reçoit dans la zone de travail, la
    // même pour toutes les tuiles (PhotoCraft HazeColours::colour)
    std::array<float, 3> hazeFor(const Layer& l, const Buf& b)
    {
        const std::pair<uint64_t, uint64_t> key{l.uid, hazePass_};
        if (recorder_) {
            if (const auto known = recorder_->settled.find(key); known != recorder_->settled.end()) return known->second;
            const std::array<float, 3> own = ownHaze(b);
            // La première fois que cette tuile dessine le calque : c'est elle qui compte, comme dans un rendu entier
            if (hazeSeen_.insert(key).second) {
                const std::lock_guard guard(recorder_->lock);
                std::array<float, 3>& most = recorder_->found[key];
                for (size_t c = 0; c < 3; ++c) most[c] = std::max(most[c], own[c]);
            }
            return own;
        }
        if (haze_)
            if (const auto known = haze_->find(key); known != haze_->end()) return known->second;
        // Le tampon couvre la zone de travail : il contient tout ce que reçoit le calque
        if (!haze_ || b.rect.intersected(doc_.bounds()) == doc_.bounds()) return ownHaze(b);
        // Une couleur trouvée pour la première passe seulement reste commune à toutes les tuiles
        if (const auto first = haze_->find({l.uid, 0}); first != haze_->end()) return first->second;
        return ownHaze(b);
    }

    void adjust(const Layer& l, Buf& b)
    {
        if (l.adjustment->spatial()) {
            const auto& a = *l.adjustment;
            if (a.kind == Adjustment::Kind::ClarityDehaze) {
                if (lutBackground_) return; // une table de couleurs ne décrit pas un réglage qui lit les pixels voisins
                std::optional<std::array<float, 3>> haze;
                if (recorder_ && !recorder_->below.contains(l.uid)) {
                    if (recorder_->target == l.uid) hazeFor(l, b);
                    return;
                }
                if (dehazeReadsImage(a.dehaze)) haze = hazeFor(l, b);
                clarityDehaze(b.px.data(), b.rect.w, b.rect.h, a.clarity, a.dehaze, c_.format.sample == SampleType::F32, linearLight(c_.format), haze ? &*haze : nullptr, a.reduced);
                return;
            }
            if (a.kind == Adjustment::Kind::Grain) {
                if (lutBackground_) return; // une table de couleurs ne garde pas un bruit lié à la position
                const GrainNoise grain(a, doc_.bounds());
                for (int y = 0; y < b.rect.h; ++y)
                    grain.rgba(b.row(y)->data(), b.rect.w, b.rect.x, b.rect.y + y, c_.format.sample == SampleType::F32);
                return;
            }
            CameraRaw settings;
            if (a.kind == Adjustment::Kind::Light) {
                settings.exposure = a.exposure;
                settings.contrast = a.contrast;
                settings.highlights = a.highlights;
                settings.shadows = a.shadows;
                settings.whites = a.whites;
                settings.blacks = a.blacks;
            } else if (a.kind == Adjustment::Kind::Vibrance) {
                settings.temperature = a.temperature;
                settings.tint = a.tint;
            }
            if (settings.isIdentity()) return;
            static_assert(sizeof(PxF) == sizeof(float) * 4);
            std::vector<float> rgba(b.px.size() * 4);
            std::memcpy(rgba.data(), b.px.data(), b.px.size() * sizeof(PxF));
            CrInputs inputs;
            inputs.originX = b.rect.x;
            inputs.originY = b.rect.y;
            cameraRawDevelop(rgba, b.rect.w, b.rect.h, settings, inputs, c_.format.sample == SampleType::F32);
            std::memcpy(b.px.data(), rgba.data(), b.px.size() * sizeof(PxF));
            // Après la balance des blancs, appliquer la Vibrance historique du calque.
            if (a.kind != Adjustment::Kind::Vibrance || (a.vibrance == 0 && a.vibranceSaturation == 0)) return;
        }
        const auto a = preparedAdjustment(l.adjustment, c_, planes_ == Planes::None ? NativeAdjustment::Use::Layer : NativeAdjustment::Use::InkPlanes);
        for (int y = 0; y < b.rect.h; ++y) a->rgba(b.row(y)->data(), b.rect.w, b.rect.x, b.rect.y + y);
    }

    void plain(int i, const std::vector<int>& clipped, Buf& b, Scope scope)
    {
        const Layer& l = layer(i);
        const Rect r = b.rect;
        if (l.group && l.artboard) {
            // Plan de travail : son fond sur ce qui est dessous, puis son groupe, dans son seul rectangle
            const Rect in = r.intersected(l.artboard->rect);
            if (in.empty()) return;
            Buf board(in);
            for (int y = 0; y < in.h; ++y) std::copy_n(b.row(in.y - r.y + y) + (in.x - r.x), in.w, board.row(y));
            background(*l.artboard, board);
            open(i, clipped, board, scope);
            for (int y = 0; y < in.h; ++y) std::copy_n(board.row(y), in.w, b.row(in.y - r.y + y) + (in.x - r.x));
            return;
        }
        open(i, clipped, b, scope);
    }

    // Les enfants agissent-ils sur ce qui est dessous ? (passe-transmission, sans rien qui isole le groupe)
    bool passes(int i, const std::vector<int>& clipped) const
    {
        const Layer& l = layer(i);
        if (!l.group || l.frame || l.blend != BlendMode::PassThrough || l.fillOpacity < 255 || hasEffects(l) || blendIf(l)) return false;
        const std::vector<int> inside = doc_.childrenOf(i);
        return std::none_of(inside.begin(), inside.end(), [&](int c) {
            return (shown(c) && layer(c).filterLayer) || (!clipped.empty() && layer(c).visible && layer(c).adjustment);
        });
    }

    void filter(int i, const std::vector<int>& clipped, Buf& b)
    {
        const Layer& l = layer(i);
        const std::vector<float> m = masks(l, b.rect);
        if (!m.empty() && std::all_of(m.begin(), m.end(), [](float v) { return v <= 0.f; })) return;
        Buf result(b.rect);
        {
            static_assert(sizeof(PxF) == sizeof(float) * 4);
            std::vector<float> pixels(4 * b.px.size());
            std::memcpy(pixels.data(), b.px.data(), b.px.size() * sizeof(PxF));
            l.filterLayer->apply(pixels, b.rect, doc_.color.format.sample, l.x, l.y);
            if (quantum_ > 0)
                for (float& v : pixels) v = std::clamp(v, 0.f, 1.f);
            std::memcpy(result.px.data(), pixels.data(), pixels.size() * sizeof(float));
        }
        // Fusion si évalue le filtre seul, avant les calques qui lui sont écrêtés.
        std::optional<Buf> own, before;
        if (blendIf(l) && !clipped.empty()) own = result;
        if (excluded(l) || blendIf(l)) before = b;
        clip(clipped, result);
        blendBack(l, result, m, b);
        if (before) finish(i, *before, b, own ? &*own : &result);
    }

    void blendBack(const Layer& l, const Buf& adjusted, const std::vector<float>& m, Buf& b) const
    {
        const Rect r = b.rect;
        const float op = opacity(l) * fill(l);
        const bool special = l.fillOpacity < 255 && fillIsSpecial(l.blend);
        const float k0 = special ? opacity(l) : op, f = special ? fill(l) : 1.f;
        for (size_t p = 0; p < b.px.size(); ++p) {
            const float k = k0 * at(m, p);
            if (k <= 0.f) continue;
            PxF& o = b.px[p];
            const PxF& s = adjusted.px[p];
            if (l.blend == BlendMode::Dissolve) {
                const int w = r.w;
                if (dissolveNoise(r.x + static_cast<int>(p) % w, r.y + static_cast<int>(p) / w) < op * at(m, p)) o = {s[0], s[1], s[2], l.filterLayer ? s[3] : o[3]};
                continue;
            }
            const Rgb v = mode(l) == BlendMode::Normal ? Rgb{s[0], s[1], s[2]} : blendExactFill(l.blend, {o[0], o[1], o[2]}, {s[0], s[1], s[2]}, f, space_);
            if (l.filterLayer && (o[3] < 1.f || s[3] < 1.f)) {
                // Dans le halo transparent d'un flou, il n'y a pas de fond avec lequel fusionner.
                const float wa = o[3] * (1 - k), wb = s[3] * k, alpha = wa + wb;
                if (alpha > 0)
                    for (size_t c = 0; c < 3; ++c) {
                        const float color = mode(l) == BlendMode::Normal ? s[c] : s[c] * (1 - o[3]) + v[c] * o[3];
                        o[c] = (o[c] * wa + color * wb) / alpha;
                    }
                o[3] = alpha;
            } else {
                for (size_t c = 0; c < 3; ++c) o[c] = o[c] * (1 - k) + v[c] * k;
            }
        }
    }

    void open(int i, const std::vector<int>& clipped, Buf& b, Scope scope)
    {
        const Layer& l = layer(i);
        const Rect r = b.rect;
        if (!l.group && !l.adjustment && !l.fill && !hasEffects(l) && r.translated(-l.x, -l.y).intersected(l.pixels.bounds()).empty()) return;
        const float op = opacity(l) * fill(l);
        if (passes(i, clipped)) {
            const std::vector<float> m = masks(l, r);
            const bool mixes = op < 1.f || !m.empty();
            std::optional<Buf> before;
            if (mixes || !clipped.empty()) before = b;
            stack(doc_.childrenOf(i), b, {false, scope.isolated});
            if (mixes)
                for (size_t p = 0; p < b.px.size(); ++p) {
                    const float k = op * at(m, p);
                    const PxF &a = before->px[p], o = b.px[p];
                    const float wa = a[3] * (1 - k), wb = o[3] * k, alpha = wa + wb;
                    b.px[p] = alpha > 0 ? PxF{(a[0] * wa + o[0] * wb) / alpha, (a[1] * wa + o[1] * wb) / alpha, (a[2] * wa + o[2] * wb) / alpha, alpha} : PxF{};
                }
            if (clipped.empty()) return;
            // Calques écrêtés sur un groupe en passe-transmission : ce qu'ils changent au groupe isolé s'ajoute au résultat.
            // Un calque Correction du voile du groupe y reçoit autre chose, donc une autre couleur du voile (PhotoCraft
            // isolated_haze_pass)
            const uint64_t outer = hazePass_;
            hazePass_ = outer * 0x0100000001b3ull + l.uid + 1;
            const std::optional<Buf> alone = content(i, r);
            hazePass_ = outer;
            Buf with = *alone;
            clip(clipped, with);
            Buf a = *before, o = std::move(*before);
            blend(a, with, BlendMode::Normal, op, 1.f);
            blend(o, *alone, BlendMode::Normal, op, 1.f);
            for (size_t p = 0; p < b.px.size(); ++p) {
                PxF& v = b.px[p];
                const PxF &w = a.px[p], &wo = o.px[p];
                const float alpha = std::clamp(v[3] + w[3] - wo[3], 0.f, 1.f);
                if (alpha <= 0) {
                    v = {};
                    continue;
                }
                for (size_t c = 0; c < 3; ++c) v[c] = clampedOver(v[c] * v[3] + w[c] * w[3] - wo[c] * wo[3], alpha, space_.hdr);
                v[3] = alpha;
            }
            return;
        }
        if (l.adjustment) {
            const std::vector<float> m = masks(l, r);
            if (!m.empty() && std::all_of(m.begin(), m.end(), [](float v) { return v <= 0.f; })) return;
            Buf adjusted = b;
            adjust(l, adjusted);
            clip(clipped, adjusted);
            blendBack(l, adjusted, m, b);
            return;
        }
        if (hasEffects(l)) {
            styled(i, clipped, b);
            return;
        }
        if (const bool split = splitFill(l); split || (strokedShape(l) && !clipped.empty())) {
            auto [inside, stroke] = shapeParts(l, r);
            applyMask(inside, masks(l, r, 2));
            clip(clipped, inside);
            const Buf whole = mergeStroke(l, std::move(inside), stroke, masks(l, r, 1), split ? fill(l) : 1.f, {});
            if (split) blend(b, whole, l.blend, opacity(l), 1.f);
            else blendLayer(b, whole, l);
            return;
        }
        // plain() a déjà posé le fond du plan sous le groupe. Un groupe isolé
        // part du transparent, sans répéter ce fond sous ses calques.
        std::optional<Buf> own = content(i, r, 3, false);
        clip(clipped, *own);
        blendLayer(b, *own, l);
    }

    // Cadre où se posent les effets d'un calque : celui de ses pixels ; tout le document quand ses calques transparents ne
    // définissent pas la forme ; les calques visibles d'un groupe
    Rect frameOf(int i) const
    {
        const Layer& l = layer(i);
        if (!l.advanced.transparencyShapes && !l.frame && (hasEffects(l) || l.advanced.knockout)) return doc_.bounds();
        if (!l.group || l.frame) return doc_.styleFrame(i);
        if (l.mask && l.mask->enabled && l.mask->outside() == 255 && l.mask->pixels.tiles().empty()) return doc_.bounds();
        if (l.artboard) return l.artboard->rect;
        Rect f;
        for (int c : doc_.childrenOf(i))
            if (layer(c).visible) f = f.united(frameOf(c));
        return f;
    }

    // Calque à styles : ses effets viennent des cartes du calque entier (Document::styleMaps), peints en flottant
    void styled(int i, const std::vector<int>& clipped, Buf& b)
    {
        const Layer& l = layer(i);
        const Rect r = b.rect;
        const int hidden = doc_.hiddenMasks(l), use = 3 & ~hidden;
        const auto render = [&](Rect area) {
            std::optional<Buf> own = content(i, area, use, false);
            clip(clipped, *own);
            return std::move(*own);
        };
        const bool whole = !l.advanced.transparencyShapes;
        const EffectPaint exact{space_, quantum_, [this](const Rgb& c, const ExactInks* held) { return paint(c, held); }, &c_, textGamma(l)};
        const auto shapeOf = [&](Rect area, float* shape) {
            if (whole) {
                if (const std::vector<float> m = masks(l, area, use); !m.empty()) std::copy(m.begin(), m.end(), shape);
                else std::fill_n(shape, static_cast<size_t>(area.w) * static_cast<size_t>(area.h), 1.f);
                return;
            }
            const std::optional<Buf> own = content(i, area, use, false); // les calques écrêtés ne changent pas la forme
            for (size_t p = 0; p < own->px.size(); ++p) shape[p] = own->px[p][3];
        };
        const auto make = [&](std::vector<float> shape, Rect area, Rect frame) {
            return computeEffectMaps(*l.style, doc_.light, std::move(shape), area, frame, exact.color, !l.group && !l.fill && !l.text && !l.smart,
                                     l.fill && whole ? std::optional<Rect>(doc_.bounds()) : std::nullopt, c_.format.mode == ColorMode::Cmyk);
        };
        // Le format et le plan d'encres choisissent les couleurs des effets
        const uint64_t kind = 1 + static_cast<uint64_t>(planes_) + 4 * static_cast<uint64_t>(c_.format.mode) + 64 * static_cast<uint64_t>(c_.format.sample) +
                              1024 * (reinterpret_cast<uintptr_t>(c_.cmyk.get()) >> 4);
        std::optional<Buf> before;
        if (hidden) before = b;
        const Rect frame = frameOf(i);
        if (const auto maps = doc_.styleMaps(i, clipped, frame, r, kind, shapeOf, make)) {
            const Buf own = render(r);
            // Le contour d'un calque de forme, repeint par-dessus les effets intérieurs (PhotoCraft #21901)
            std::vector<float> vstroke;
            if (l.fill && l.shape && l.stroke && l.vmask && l.vmask->enabled && l.stroke->width > 0 && l.stroke->opacity > 0) {
                const Buf st = strokeOf(l, r);
                const std::vector<float> m = masks(l, r, 1 & use);
                vstroke.resize(st.px.size() * 4);
                for (size_t p = 0; p < st.px.size(); ++p) {
                    for (int k = 0; k < 3; ++k) vstroke[p * 4 + static_cast<size_t>(k)] = st.px[p][static_cast<size_t>(k)];
                    vstroke[p * 4 + 3] = st.px[p][3] * at(m, p);
                }
            }
            paintEffects(*cropEffectMaps(*maps, r), *l.style, l.blend, opacity(l), fill(l), own.px.data(), frame, doc_.bounds(), b.px.data(), r, whole, l.advanced.blendInterior,
                         doc_.styleGradientBox(i), exact, vstroke.empty() ? nullptr : vstroke.data(), doc_.strokeOnCanvas(i));
        }
        if (!hidden) return;
        const std::vector<float> m = masks(l, r, hidden);
        for (size_t p = 0; p < b.px.size(); ++p) {
            const float k = at(m, p);
            if (k <= 0.f) b.px[p] = before->px[p];
            else if (k < 1.f) b.px[p] = mixBounded(before->px[p], b.px[p], k);
        }
    }

    // Les calques écrêtés, posés sur leur base en gardant son alpha
    void clip(const std::vector<int>& clipped, Buf& base)
    {
        std::optional<Buf> floor;
        if (std::any_of(clipped.begin(), clipped.end(), [&](int c) { return layer(c).advanced.knockout != 0; })) floor = base;
        for (int c : clipped) {
            if (layer(c).advanced.knockout) knockout(c, base, *floor, true, [&](Buf& o) { atop(c, o); });
            else atop(c, base);
        }
    }
    void atop(int i, Buf& base)
    {
        const Layer& l = layer(i);
        std::optional<Buf> before;
        if (excluded(l) || blendIf(l)) before = base;
        atopPlain(i, base);
        if (before) finish(i, *before, base);
    }
    void atopPlain(int i, Buf& base)
    {
        const Layer& l = layer(i);
        const Rect r = base.rect;
        const auto noise = [&](size_t p) { return dissolveNoise(r.x + static_cast<int>(p) % r.w, r.y + static_cast<int>(p) / r.w); };
        const auto opaque = [&] {
            Buf o = base;
            for (PxF& p : o.px) p[3] = 1.f;
            return o;
        };
        if (doc_.clippedGroupPassesThrough(i)) {
            Buf o = opaque();
            stack(doc_.childrenOf(i), o, {false, true});
            const std::vector<float> m = masks(l, r);
            for (size_t p = 0; p < o.px.size(); ++p) {
                const float k = opacity(l) * at(m, p) * std::clamp(o.px[p][3], 0.f, 1.f);
                if (base.px[p][3] <= 0.f || k <= 0.f) continue;
                for (size_t c = 0; c < 3; ++c) base.px[p][c] = base.px[p][c] * (1 - k) + o.px[p][c] * k;
            }
            return;
        }
        if (l.adjustment) {
            Buf adjusted = base;
            adjust(l, adjusted);
            const std::vector<float> m = masks(l, r);
            for (size_t p = 0; p < base.px.size(); ++p) {
                const float k = opacity(l) * fill(l) * at(m, p);
                PxF& o = base.px[p];
                const PxF& s = adjusted.px[p];
                if (l.blend == BlendMode::Dissolve) {
                    if (noise(p) < k) o = {s[0], s[1], s[2], o[3]};
                    continue;
                }
                const Rgb v = blendExact(l.blend, {o[0], o[1], o[2]}, {s[0], s[1], s[2]}, space_);
                for (size_t c = 0; c < 3; ++c) o[c] += (v[c] - o[c]) * k;
            }
            return;
        }
        if (hasEffects(l)) {
            Buf o = opaque();
            styled(i, {}, o);
            for (size_t p = 0; p < base.px.size(); ++p)
                if (base.px[p][3] > 0.f) base.px[p] = {o.px[p][0], o.px[p][1], o.px[p][2], base.px[p][3]};
            return;
        }
        const float op = opacity(l);
        float f = fill(l);
        bool shapeless = false;
        std::optional<Buf> own;
        std::vector<float> m;
        if (splitFill(l)) {
            auto [inside, stroke] = shapeParts(l, r);
            own = mergeStroke(l, std::move(inside), stroke, masks(l, r, 1), fill(l), masks(l, r, 2));
            f = 1.f; // le fond de la forme a déjà été dosé séparément du contour
        } else {
            own = content(i, r);
            if (!l.advanced.transparencyShapes && fillIsSpecial(l.blend)) {
                shapeless = true;
                m = masks(l, r);
            }
        }
        const BlendSpace space = spaceOf(l);
        for (size_t p = 0; p < base.px.size(); ++p) {
            PxF& o = base.px[p];
            const PxF& s = own->px[p];
            const float alpha = o[3];
            if (alpha <= 0.f) continue;
            if (l.blend == BlendMode::Dissolve) {
                if (noise(p) < s[3] * op * f) o = {s[0], s[1], s[2], alpha};
                continue;
            }
            PxF v;
            if (shapeless) {
                if (s[3] <= 0.f) continue;
                const float cover = std::max(at(m, p), s[3]), part = std::clamp(s[3] / cover, 0.f, 1.f);
                v = compositeExactFill(l.blend, {o[0], o[1], o[2], 1.f}, {s[0], s[1], s[2], cover}, op, f * part, space);
            } else {
                v = compositeExactFill(l.blend, {o[0], o[1], o[2], 1.f}, s, op, f, space);
            }
            o = {v[0], v[1], v[2], alpha};
        }
    }

    const Document& doc_;
    const DocumentColor& c_;
    Planes planes_;
    BlendSpace space_;
    float quantum_;
    const std::vector<PxF>* lutBackground_ = nullptr;
    int lutY_ = 0;
    int blendIfGroups_ = 0; // groupes rendus pour leur propre couleur (Fusion si), imbriqués
    HazeRecorder* recorder_ = nullptr;
    std::shared_ptr<const Document::HazeColors> haze_; // celles du document
    uint64_t hazePass_ = 0;
    std::set<std::pair<uint64_t, uint64_t>> hazeSeen_;
};

void compositeLutRow(const Document& doc, int y, std::vector<PxF>& row)
{
    DocumentColor rgb;
    rgb.format.sample = SampleType::F32;
    NativeCompositor(doc, NativeCompositor::Planes::None, rgb, nullptr, false).lutRow(y, row);
}

// Piles qui se fusionnent sur les valeurs mêmes du document (encres, ou L, a et b)
class ChannelStack {
public:
    explicit ChannelStack(const Document& d) : doc_(d), n_(static_cast<size_t>(d.color.format.colors()))
    {
        const ColorMode m = d.color.format.mode;
        ok_ = (m == ColorMode::Cmyk || m == ColorMode::Lab) && collect(-1, true, 0);
    }
    // Calques de pixels en mode Normal et réglages définis sur les couches (PhotoCraft, InkStack et LabStack)
    bool plain() const { return ok_; }
    bool adjusts() const
    {
        return ok_ && std::any_of(items_.begin(), items_.end(), [&](int i) { return doc_.layers()[static_cast<size_t>(i)].adjustment != nullptr; });
    }
    // Couleurs droites puis alpha, n_ + 1 valeurs par pixel
    void render(Rect r, float* out) const
    {
        const DocumentColor& c = doc_.color;
        const size_t count = static_cast<size_t>(r.w) * static_cast<size_t>(r.h), step = n_ + 1;
        const bool lab = c.format.mode == ColorMode::Lab;
        for (size_t i = 0; i < count; ++i)
            for (size_t k = 0; k < step; ++k) out[i * step + k] = lab && (k == 1 || k == 2) ? kNeutral : 0.f;
        const float q = quantumOf(c.format.sample);
        std::vector<float> src(count * step), mask(static_cast<size_t>(r.w));
        for (int index : items_) {
            const Layer& l = doc_.layers()[static_cast<size_t>(index)];
            const float op = l.opacity / 255.f * (l.fillOpacity / 255.f);
            const bool masked = l.mask && l.mask->enabled;
            const std::shared_ptr<const NativeAdjustment> a = l.adjustment ? preparedAdjustment(l.adjustment, c, NativeAdjustment::Use::Layer) : nullptr;
            if (!a && op > 0.f) readNative(l.pixels, c, r.translated(-l.x, -l.y), src.data());
            for (int y = 0; y < r.h; ++y) {
                if (masked) readEffectiveMaskRow(*l.mask, doc_.bounds(), r.x, r.y + y, r.w, mask.data());
                for (int x = 0; x < r.w; ++x) {
                    const size_t i = (static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)) * step;
                    float* d = out + i;
                    const float k = op * (masked ? mask[static_cast<size_t>(x)] : 1.f);
                    if (a) {
                        if (d[n_] > 0.f && k > 0.f) {
                            std::array<float, 4> v{};
                            std::copy_n(d, n_, v.data());
                            a->channels(v.data());
                            for (size_t j = 0; j < n_; ++j) {
                                d[j] += (v[j] - d[j]) * k;
                                if (lab && q > 0) d[j] = std::floor(d[j] * q + 0.5f) / q;
                            }
                        }
                        // Les encres s'arrondissent comme leur luminosité
                        if (!lab && q > 0) {
                            for (size_t j = 0; j < n_; ++j) d[j] = (q - std::floor((1.f - d[j]) * q + 0.5f)) / q;
                            d[n_] = std::floor(d[n_] * q + 0.5f) / q;
                        }
                        continue;
                    }
                    const float* s = src.data() + i;
                    const float sa = s[n_] * k;
                    if (sa <= 0.f) continue;
                    const float keep = d[n_] * (1.f - sa), oa = sa + keep;
                    for (size_t j = 0; j < n_; ++j) d[j] = sa >= 1.f ? s[j] : (s[j] * sa + d[j] * keep) / oa;
                    d[n_] = oa;
                }
            }
        }
    }

private:
    static bool simple(const Layer& l)
    {
        return !l.clipped && !(l.vmask && l.vmask->enabled) && !hasEffects(l) && l.advanced.isDefault() && !l.frame && !l.artboard;
    }
    bool collect(int parent, bool adjustments, int level)
    {
        if (level > 64) return false;
        for (int i : doc_.childrenOf(parent)) {
            const Layer& l = doc_.layers()[static_cast<size_t>(i)];
            if (!l.visible) continue;
            if (!simple(l)) return false;
            if (l.group) {
                const bool pass = l.blend == BlendMode::PassThrough;
                if (l.opacity < 255 || l.fillOpacity < 255 || (l.mask && l.mask->enabled) || (!pass && l.blend != BlendMode::Normal)) return false;
                if (!collect(i, adjustments && pass, level + 1)) return false;
                continue;
            }
            if (l.blend != BlendMode::Normal || (l.mask && l.mask->enabled && l.mask->feather > 0)) return false;
            // Un texte, une forme ou un objet dynamique passe par le compositeur, comme dans PhotoCraft
            if (l.filterLayer || l.fill || l.text || l.smart || (l.adjustment && (l.adjustment->spatial() || !adjustments || !preparedAdjustment(l.adjustment, doc_.color, NativeAdjustment::Use::Layer)->onChannels())))
                return false;
            items_.push_back(i);
        }
        return true;
    }

    const Document& doc_;
    size_t n_;
    bool ok_ = false;
    std::vector<int> items_;
};

namespace {

bool inkEffect(const Effect& e)
{
    if (!e.enabled) return true;
    if (!separable(e.blend) || e.kind == FxKind::PatternOverlay) return false;
    if (e.kind == FxKind::BevelEmboss) return separable(e.shadowBlend) && !e.texture;
    const bool paints = e.kind == FxKind::OuterGlow || e.kind == FxKind::InnerGlow || e.kind == FxKind::Stroke;
    return !paints || e.fill != FxFill::Pattern;
}

// Chaque calque se mélange-t-il encre par encre ? (PhotoCraft, cmyk::supports, ou cmyk_split::supports quand un calque a
// des effets ou un masquage, ce que les documents 32 bits n'ont pas)
bool mixesInks(const Document& d)
{
    if (d.color.format.mode != ColorMode::Cmyk) return false;
    bool split = false, whole = false; // ce que demande l'un ou l'autre chemin
    const std::vector<Layer>& layers = d.layers();
    for (int i = 0; i < d.layerCount(); ++i) {
        const Layer& l = layers[static_cast<size_t>(i)];
        if (!d.shown(i)) continue;
        if (l.filterLayer || l.artboard || (l.advanced.excluded & 15) || l.advanced.blendIf != AdvancedBlending{}.blendIf) return false;
        if (!separable(l.blend) && !(l.group && l.blend == BlendMode::PassThrough)) return false;
        if (l.adjustment && l.adjustment->kind != Adjustment::Kind::Invert && l.adjustment->kind != Adjustment::Kind::Posterize) return false;
        if (l.fill && l.fill->kind == FillContent::Kind::Pattern) return false;
        if (hasEffects(l)) {
            split = true;
            if (!std::all_of(l.style->items.begin(), l.style->items.end(), inkEffect)) return false;
        }
        if (l.advanced.knockout) split = true;
        if (strokedShape(l) || (l.frame && l.stroke)) whole = true;
        if (l.clipped) {
            const std::vector<int> around = d.childrenOf(d.parentOf(i));
            auto at = std::find(around.begin(), around.end(), i);
            while (at != around.begin() && layers[static_cast<size_t>(*at)].clipped) --at;
            const Layer& base = layers[static_cast<size_t>(*at)];
            if (l.group || !base.advanced.blendClipped || (base.group && base.blend == BlendMode::PassThrough)) split = true;
            if (strokedShape(base)) return false;
        }
    }
    if (split && (whole || d.color.format.sample == SampleType::F32)) return false;
    return true;
}

// Les encres droites et l'alpha d'un document qui se mélange encre par encre
void renderInks(const Document& d, Rect r, float* out)
{
    const Buf cmy = NativeCompositor(d, NativeCompositor::Planes::Cmy).run(r), k = NativeCompositor(d, NativeCompositor::Planes::K).run(r);
    const auto ink = [](float v) { return std::isfinite(v) ? std::clamp(1.f - v, 0.f, 1.f) : 0.f; };
    for (size_t i = 0; i < cmy.px.size(); ++i, out += 5) {
        const PxF& p = cmy.px[i];
        const float a = std::isfinite(p[3]) ? std::clamp(p[3], 0.f, 1.f) : 0.f;
        if (a <= 0.f) std::fill_n(out, 5, 0.f);
        else {
            for (size_t c = 0; c < 3; ++c) out[c] = ink(p[c]);
            out[3] = ink(k.px[i][0]);
            out[4] = a;
        }
    }
}

// fn(tuile) sur les tuiles d'un rectangle, en parallèle
template <class F> void byTiles(Rect r, int margin, F fn)
{
    // Éviter de réserver en parallèle une grande zone de voisinage par cœur.
    if (margin > kTile) {
        constexpr int step = 1024;
        for (int y = r.y; y < r.bottom(); y += step)
            for (int x = r.x; x < r.right(); x += step) fn(r.intersected({x, y, step, step}));
        return;
    }
    // La marge se recalcule autour de chaque tuile : des tuiles de 512 px en refont près de deux fois moins
    const int step = margin > 0 ? 2 * kTile : kTile;
    std::vector<Rect> tiles;
    for (int y = floorDiv(r.y, step) * step; y < r.bottom(); y += step)
        for (int x = floorDiv(r.x, step) * step; x < r.right(); x += step) tiles.push_back(r.intersected({x, y, step, step}));
    parallelFor(tiles.size(), [&](size_t i) { fn(tiles[i]); });
}

} // namespace

// Un tampon dont un pixel sur k est gardé, celui des coordonnées multiples de k dans le document (PhotoCraft proxy::downsample) ;
// x, y : la place du tampon. Le résultat est en (0, 0).
static TileBuffer decimated(const TileBuffer& b, int x, int y, int k)
{
    TileBuffer out;
    out.setFillValue(b.fillValue());
    out.setColor(b.color());
    const Rect r = b.bounds().translated(x, y);
    if (r.empty()) return out;
    const auto down = [k](int v) { return v >= 0 ? v / k : -((-v + k - 1) / k); };
    const int x0 = down(r.x), y0 = down(r.y), x1 = -down(-r.right()), y1 = -down(-r.bottom());
    const DocumentColor* c = b.color().get();
    const size_t n = c ? static_cast<size_t>(c->format.channels()) : 4;
    const Rect row{x0 * k - x, 0, (x1 - x0) * k, 1};
    // Une rangée de tuiles à la fois : la mémoire reste petite et chaque tuile ne s'écrit qu'une fois
    for (int top = y0; top < y1;) {
        const int bottom = std::min(y1, (floorDiv(top, kTile) + 1) * kTile);
        const Rect to{x0, top, x1 - x0, bottom - top};
        const size_t count = static_cast<size_t>(to.w) * to.h * n;
        const auto pick = [&]<class T>(std::vector<T>& v, auto&& read) {
            v.resize(count);
            parallelFor(static_cast<size_t>(to.h), [&](size_t line) {
                std::vector<T> from(static_cast<size_t>(row.w) * n);
                read(row.translated(0, (to.y + static_cast<int>(line)) * k - y), from.data());
                for (size_t i = 0; i < static_cast<size_t>(to.w); ++i) std::copy_n(&from[i * static_cast<size_t>(k) * n], n, &v[(line * static_cast<size_t>(to.w) + i) * n]);
            });
        };
        if (c) {
            std::vector<float> v;
            pick(v, [&](Rect at, float* o) { readNative(b, *c, at, o); });
            writeNative(out, *c, to, v.data());
        } else {
            std::vector<uint8_t> v;
            pick(v, [&](Rect at, uint8_t* o) { b.readRect(at, o, static_cast<std::ptrdiff_t>(at.w) * 4); });
            out.writeRect(to, v.data(), static_cast<std::ptrdiff_t>(to.w) * 4);
        }
        top = bottom;
    }
    return out;
}

// PhotoCraft proxy_document et scale_vector_masks : les pixels, les masques, les tracés et les plans de travail. Les styles et
// les remplissages gardent leurs tailles, ce qui suffit à une couleur la plus claire.
Document Document::reduced(int k) const
{
    const auto up = [k](int v) { return v >= 0 ? (v + k - 1) / k : -(-v / k); };
    std::vector<Layer> layers = layers_;
    for (Layer& l : layers) {
        l.pixels = decimated(l.pixels, l.x, l.y, k);
        l.x = l.y = 0;
        if (l.mask) {
            l.mask->pixels = decimated(l.mask->pixels, l.mask->x, l.mask->y, k);
            l.mask->x = l.mask->y = 0;
        }
        if (l.vmask) {
            mapPath(l.vmask->path, [k](double x, double y) { return std::pair{x / k, y / k}; });
            l.vmask->feather /= static_cast<float>(k);
            l.vmask->live.reset();
        }
        if (l.stroke) l.stroke->width /= static_cast<float>(k);
        if (l.artboard) {
            const Rect a = l.artboard->rect;
            l.artboard->rect = {up(a.x), up(a.y), up(a.right()) - up(a.x), up(a.bottom()) - up(a.y)};
        }
    }
    Document d(up(w_), up(h_));
    d.color = color;
    d.light = light;
    d.layers_ = std::move(layers);
    d.active_ = 0;
    return d;
}

// PhotoCraft prepare_haze : au-delà de 16 mégapixels, la recherche se fait sur le document réduit d'un facteur entier. Un
// masque très fin peut y perdre tous ses pixels, et son calque avec lui : il est cherché encore, sans son masque ni ceux de
// ses groupes.
Document::HazeColors Document::findHazeColors() const
{
    constexpr uint64_t most = uint64_t{16} << 20;
    const uint64_t area = static_cast<uint64_t>(w_) * static_cast<uint64_t>(h_);
    if (area <= most) return findHazeColorsHere();
    const int k = static_cast<int>(std::sqrt(static_cast<double>((area + most - 1) / most))) + 1;
    Document small = reduced(k);
    HazeColors found = small.findHazeColorsHere();
    std::vector<int> missing;
    for (const int i : dehazeLayers())
        if (!found.contains({layers_[static_cast<size_t>(i)].uid, 0})) missing.push_back(i);
    if (missing.empty()) return found;
    for (const int from : missing)
        for (int i = from; i >= 0; i = small.parentOf(i)) {
            small.layers_[static_cast<size_t>(i)].mask.reset();
            small.layers_[static_cast<size_t>(i)].vmask.reset();
        }
    const HazeColors more = small.findHazeColorsHere();
    for (const int i : missing) {
        const uint64_t uid = layers_[static_cast<size_t>(i)].uid;
        // Toujours pas atteint : du blanc, pour que toutes les tuiles aient au moins la même couleur
        found[{uid, 0}] = {1.f, 1.f, 1.f};
        for (const auto& [key, color] : more)
            if (key.first == uid) found[key] = color;
    }
    return found;
}

std::vector<int> Document::dehazeLayers() const
{
    std::vector<int> out;
    for (int i = 0; i < layerCount(); ++i) {
        const Layer& l = layers_[static_cast<size_t>(i)];
        if (l.adjustment && l.adjustment->kind == Adjustment::Kind::ClarityDehaze && dehazeReadsImage(l.adjustment->dehaze) && l.opacity && shown(i)) out.push_back(i);
    }
    return out;
}

// PhotoCraft fait un seul rendu de toute la zone de travail. Ici une passe par calque cherché, du bas vers le haut et par
// tuiles : chaque calque note le plus clair de ce qu'il reçoit, les calques du dessous déjà trouvés s'appliquent avec leur
// couleur. La mémoire reste celle d'une tuile et la couleur est la même.
Document::HazeColors Document::findHazeColorsHere() const
{
    const std::vector<int> wanted = dehazeLayers();
    HazeRecorder recorder;
    if (bounds().empty()) return {};
    for (size_t k = 0; k < wanted.size(); ++k) {
        const uint64_t uid = layers_[static_cast<size_t>(wanted[k])].uid;
        recorder.found.clear();
        recorder.target = uid;
        recorder.below.clear();
        for (int i = 0; i < wanted[k]; ++i) recorder.below.insert(layers_[static_cast<size_t>(i)].uid);
        // Seuls les calques du dessous font ce que reçoit celui-ci : leur marge suffit
        const int margin = std::max(0, filterMargin(wanted[k]));
        byTiles(bounds(), margin, [&](Rect t) { NativeCompositor(*this, NativeCompositor::Planes::None, color, &recorder).record(t, margin); });
        for (const auto& [key, color] : recorder.found)
            if (key.first == uid) recorder.settled.emplace(key, color);
    }
    return std::move(recorder.settled);
}

// Multicouche : l'image est dans les couches, imprimées sur les calques (8 bits, d'ordinaire vides) et le papier
void Document::compositeInks(Rect r, float* out) const
{
    const Rect in = r.intersected(bounds());
    const auto print = [&](Rect t) {
        const auto w = static_cast<size_t>(t.w);
        std::vector<uint8_t> under(w * static_cast<size_t>(t.h) * 4);
        compositeInto(-1, t, under.data(), static_cast<std::ptrdiff_t>(w) * 4);
        std::vector<float> px(under.size());
        printInksExact(*this, t, under.data(), static_cast<std::ptrdiff_t>(w) * 4, px.data());
        for (int y = 0; y < t.h; ++y)
            std::copy_n(px.data() + static_cast<size_t>(y) * w * 4, w * 4,
                        out + (static_cast<size_t>(t.y - r.y + y) * static_cast<size_t>(r.w) + static_cast<size_t>(t.x - r.x)) * 4);
    };
    if (filterMargin() >= 0) print(in); // un filtre lit ses voisins
    else byTiles(in, 0, print);
}

void Document::compositeNative(Rect r, float* out) const
{
    if (r.w <= 0 || r.h <= 0) return;
    std::fill_n(out, static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4, 0.f);
    const Rect in = r.intersected(bounds());
    if (in.empty()) return;
    if (color.format.mode == ColorMode::Multichannel) return compositeInks(r, out);
    const int margin = filterMargin();
    const ChannelStack own(*this);
    const bool adjusts = own.adjusts();
    byTiles(in, margin, [&](Rect t) {
        const auto place = [&](int y) { return out + (static_cast<size_t>(t.y - r.y + y) * static_cast<size_t>(r.w) + static_cast<size_t>(t.x - r.x)) * 4; };
        if (adjusts) {
            const auto n = static_cast<size_t>(color.format.channels());
            std::vector<float> px(static_cast<size_t>(t.w) * static_cast<size_t>(t.h) * n);
            own.render(t, px.data());
            for (int y = 0; y < t.h; ++y)
                for (int x = 0; x < t.w; ++x) {
                    const float* p = px.data() + (static_cast<size_t>(y) * static_cast<size_t>(t.w) + static_cast<size_t>(x)) * n;
                    if (p[n - 1] <= 0.f) continue;
                    const std::array<float, 4> v = pixelToRgba(color.format, p, color.cmyk.get());
                    std::copy_n(v.data(), 4, place(y) + x * 4);
                }
            return;
        }
        const Buf b = NativeCompositor(*this, NativeCompositor::Planes::None).run(t, margin);
        for (int y = 0; y < t.h; ++y) std::memcpy(place(y), b.row(y), static_cast<size_t>(t.w) * sizeof(PxF));
    });
}

void Document::compositeChannels(Rect r, float* out, bool paper) const { channelsAt(r, r.intersected(bounds()), out, paper); }

void Document::channelsAt(Rect r, Rect in, float* out, bool paper) const
{
    if (r.w <= 0 || r.h <= 0) return;
    const PixelFormat f = color.format;
    const auto n = static_cast<size_t>(f.channels()), colors = n - 1;
    std::fill_n(out, static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n, 0.f);
    if (color.format.mode == ColorMode::Multichannel && !in.empty()) {
        std::vector<float> rgba(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
        compositeInks(r, rgba.data());
        for (size_t i = 0; i * 4 < rgba.size(); ++i)
            if (rgba[i * 4 + 3] > 0.f) pixelFromRgba(f, {rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2], rgba[i * 4 + 3]}, out + i * n, color.cmyk.get());
        return;
    }
    const int margin = filterMargin();
    const ChannelStack own(*this);
    const bool inks = !own.plain() && mixesInks(*this);
    if (!in.empty())
        byTiles(in, margin, [&](Rect t) {
            const size_t count = static_cast<size_t>(t.w) * static_cast<size_t>(t.h);
            std::vector<float> px(count * n, 0.f);
            if (own.plain()) own.render(t, px.data());
            else if (inks) renderInks(*this, t, px.data());
            else {
                const Buf b = NativeCompositor(*this, NativeCompositor::Planes::None).run(t, margin);
                for (size_t i = 0; i < count; ++i) {
                    PxF p = b.px[i];
                    if (paper) {
                        const float a = p[3];
                        p = {p[0] * a + 1 - a, p[1] * a + 1 - a, p[2] * a + 1 - a, 1.f};
                    }
                    if (!(p[3] > 0.f)) continue;
                    float* o = px.data() + i * n;
                    pixelFromRgba(f, p, o, color.cmyk.get());
                    if (colors == 1 && p[0] == p[1] && p[1] == p[2]) o[0] = p[0]; // un gris reste exactement ce gris
                }
            }
            // Sur le papier blanc : sans encre, ou L 100 et a, b neutres
            if (paper && (own.plain() || inks))
                for (size_t i = 0; i < count; ++i) {
                    float* p = px.data() + i * n;
                    const float a = p[colors];
                    if (a < 1.f)
                        for (size_t c = 0; c < colors; ++c) p[c] = p[c] * a + (f.mode == ColorMode::Lab ? (c == 0 ? 1.f : kNeutral) * (1 - a) : 0.f);
                    p[colors] = 1.f;
                }
            else if (!paper)
                for (size_t i = 0; i < count; ++i)
                    if (!(px[i * n + colors] > 0.f)) std::fill_n(px.data() + i * n, n, 0.f); // transparent : le pixel par défaut
            for (int y = 0; y < t.h; ++y)
                std::memcpy(out + (static_cast<size_t>(t.y - r.y + y) * static_cast<size_t>(r.w) + static_cast<size_t>(t.x - r.x)) * n, px.data() + static_cast<size_t>(y) * static_cast<size_t>(t.w) * n,
                            static_cast<size_t>(t.w) * n * sizeof(float));
        });
}

TileBuffer Document::nativePixels(Rect area, bool paper) const
{
    TileBuffer b;
    Layer tag;
    b.setColor(tagged(tag).pixels.color());
    std::vector<float> px;
    // Par bandes de tuiles, pour borner la mémoire
    for (int y = area.y; y < area.bottom();) {
        const Rect band{area.x, y, area.w, std::min((floorDiv(y, kTile) + 1) * kTile, area.bottom()) - y};
        px.resize(static_cast<size_t>(band.w) * static_cast<size_t>(band.h) * static_cast<size_t>(color.format.channels()));
        channelsAt(band, band, px.data(), paper);
        writeNative(b, color, band, px.data());
        y = band.bottom();
    }
    b.pruneEmpty();
    return b;
}

void fillNative(const Layer& l, Rect canvas, const DocumentColor& c, Rect r, float* out)
{
    const FillPaint f(*l.fill, fillFrame(l, canvas), c);
    const auto n = static_cast<size_t>(c.format.channels());
    parallelFor(static_cast<size_t>(r.h), [&](size_t y) {
        float* o = out + y * static_cast<size_t>(r.w) * n;
        f.row(r.x, r.y + static_cast<int>(y), r.w, [&](int i, const FillPaint::Color& v, float a) {
            float* p = o + static_cast<size_t>(i) * n;
            if (f.inks()) std::copy_n(v.data(), 4, p), p[4] = a;
            else if (n == 2) p[0] = v[0], p[1] = a;
            else pixelFromRgba(c.format, {v[0], v[1], v[2], a}, p, c.cmyk.get());
            if (a <= 0.f) std::fill_n(p, n, 0.f);
        });
    });
}

void Document::layerNative(int i, Rect r, float* out, int maskUse) const
{
    NativeCompositor compositor(*this, NativeCompositor::Planes::None);
    const Rect area = compositor.input(r, isGroup(i) ? filterMargin() : 0);
    const std::optional<Buf> b = compositor.content(i, area, maskUse);
    if (!b) {
        std::fill_n(out, static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4, 0.f);
        return;
    }
    for (int y = 0; y < r.h; ++y)
        std::memcpy(out + static_cast<size_t>(y) * static_cast<size_t>(r.w) * 4, b->row(r.y - area.y + y) + (r.x - area.x), static_cast<size_t>(r.w) * sizeof(PxF));
}

void Document::compositeProxy(Rect r, uint8_t* out, std::ptrdiff_t stride) const
{
    std::vector<float> px(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 4);
    compositeNative(r, px.data());
    const bool linear = linearLight(color.format);
    const auto byte = [](float v) { return static_cast<int>(std::floor(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f)); };
    for (int y = 0; y < r.h; ++y) {
        const float* p = px.data() + static_cast<size_t>(y) * static_cast<size_t>(r.w) * 4;
        uint8_t* o = out + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4, o += 4) {
            const int a = byte(p[3]);
            o[3] = static_cast<uint8_t>(a);
            for (int c = 0; c < 3; ++c) o[c] = a ? static_cast<uint8_t>((byte(linear ? linearToSrgb(std::clamp(p[c], 0.f, 1.f)) : p[c]) * a + 127) / 255) : uint8_t(0);
        }
    }
}

} // namespace img

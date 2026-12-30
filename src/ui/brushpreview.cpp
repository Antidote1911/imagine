#include "brushpreview.h"

#include "core/channels.h"
#include "core/heal.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "core/pixelsource.h"
#include "core/smartobject.h"

#include <algorithm>
#include <cmath>

void PaintPlan::dress(img::BrushStroke& stroke, const img::Rect* reach) const
{
    stroke.setPreserveTransparency(keepAlpha);
    stroke.setPicked(picked);
    stroke.setLab8Levels(lab8);
    stroke.setChannelMultiply(channelMultiply);
    stroke.setInk(ink, toneSource);
    if (target) stroke.setTargetColor(target);
    if (level) stroke.setComponentLevel(level);
    if (symmetry) {
        stroke.setMirrors(symmetry->mirrors());
        if (symmetry->mode == img::SymmetryMode::Path) stroke.setLocalMirror([axis = *symmetry](double x, double y) { return axis.localMirror(x, y); });
    }
    if (!copies.empty()) stroke.setMirrors(copies);
    if (source) stroke.setSource(source(reach), replace);
    if (dabs) dabs(stroke);
    stroke.aimFirst();
}

bool PaintPlan::same(const PaintPlan& o) const
{
    return kind == o.kind && brush == o.brush && color == o.color && erase == o.erase && keepAlpha == o.keepAlpha && picked == o.picked && lab8 == o.lab8 && channelMultiply == o.channelMultiply && ink == o.ink && toneSource == o.toneSource &&
           symmetry == o.symmetry && replace == o.replace && sourceKey == o.sourceKey && retouch == o.retouch && seesAll == o.seesAll && healMode == o.healMode &&
           healReplace == o.healReplace && unlocks == o.unlocks && spot == o.spot && mixer == o.mixer && mixerState == o.mixerState && art == o.art && from == o.from;
}

img::Rect repaintedArea(const img::Document& now, const std::vector<img::Document::EffectFrame>& frames, const std::vector<img::Document::EffectFrame>& was, const img::Rect& changed)
{
    const int reach = now.retouchReach();
    if (reach < 0) return now.bounds();
    // Les styles de calque peignent autour de ce qui change (ombres, lueurs, contours), la Clarté y lit ses voisins
    const int m = now.styleMargin() + reach;
    img::Rect area = changed;
    // Un dégradé ou un motif posé sur le cadre d'un calque change partout avec lui ; cadre d'avant inconnu : toute l'image
    for (const auto& f : frames) {
        const auto before = std::find_if(was.begin(), was.end(), [&](const auto& e) { return e.uid == f.uid; });
        if (before == was.end()) return now.bounds();
        if (!(*before == f)) area = area.united(before->visible).united(f.visible);
    }
    return img::Rect{area.x - m, area.y - m, area.w + 2 * m, area.h + 2 * m}.intersected(now.bounds());
}

namespace brushpreview {

// Un trou plus long que cela se remplit en plusieurs secondes : le Correcteur localisé n'en montre rien
constexpr int kSpotSide = 600;

// Ce que le clic peut lire autour de lui, large : la pointe, sa diffusion et le voisinage d'une retouche. Sans symétrie, que les
// outils qui lisent toute l'image n'ont pas
static img::Rect readAround(const Job& job)
{
    const img::BrushSettings& b = job.plan.brush;
    const double half = std::min(b.size * (1.0 + (b.scattering.enabled ? b.scattering.scatter.jitter : 0)) + 64, 1e6);
    const auto around = [half](double cx, double cy) {
        const int x = static_cast<int>(std::floor(cx - half)), y = static_cast<int>(std::floor(cy - half)), side = static_cast<int>(2 * half) + 2;
        return img::Rect{x, y, side, side};
    };
    const img::Rect here = around(job.x, job.y);
    return job.plan.from ? here.united(around(job.plan.from->x, job.plan.from->y)) : here;
}

// Le clic, ou la ligne qui part de la fin du trait précédent, comme CanvasWidget::pointerPress
template <class Stroke> static img::Rect lay(Stroke& stroke, const Job& job)
{
    if (!job.plan.from) return stroke.begin(job.x, job.y, 1, job.pose);
    const PaintPlan::From& f = *job.plan.from;
    const img::Rect first = stroke.begin(f.x, f.y, f.pressure, job.pose);
    img::cancellationPoint();
    return first.united(stroke.lineTo(job.x, job.y, 1, job.pose));
}

static img::Rect paint(img::Plane& target, const img::Document& doc, const Job& job)
{
    const PaintPlan& plan = job.plan;
    const img::Rect all = doc.bounds(), reach = readAround(job);
    if (plan.kind == PaintPlan::Kind::Retouch) {
        img::RetouchStroke stroke(target, plan.brush, plan.retouch, all, doc.selection(), plan.keepAlpha);
        if (plan.seesAll) stroke.setVisible(img::mergedPart(*job.document, reach));
        return lay(stroke, job);
    }
    if (plan.kind == PaintPlan::Kind::Heal) {
        // Le pinceau ne peint que la couverture, comme CanvasWidget::finishPaint
        const img::Plane before = target;
        img::Plane mask;
        img::BrushStroke stroke(mask, plan.brush, plan.color, false, all, doc.selection());
        if (!plan.copies.empty()) stroke.setMirrors(plan.copies);
        if (lay(stroke, job).united(stroke.finish()).empty()) return {};
        if (!plan.copies.empty()) // Aperçu du motif
            return img::healStrokeWrapped(target, before, mask, plan.source(&reach), plan.healMode, plan.healReplace, plan.keepAlpha, all, all);
        return img::healStroke(target, before, mask, plan.source(&reach), plan.healMode, plan.healReplace, plan.keepAlpha, all, 0);
    }
    if (plan.kind == PaintPlan::Kind::Spot) {
        const img::Plane before = target;
        img::Plane mask;
        img::BrushStroke stroke(mask, plan.brush, plan.color, false, all, doc.selection());
        const img::Rect hole = lay(stroke, job).intersected(all);
        if (hole.empty() || std::max(hole.w, hole.h) > kSpotSide) return {};
        img::cancellationPoint();
        // Ce que lit img::samplingWindow autour du trou, au plus
        const int side = static_cast<int>(4 * std::sqrt(std::max(hole.w, 50) * static_cast<double>(std::max(hole.h, 50)))) + 2;
        const img::Rect read = img::Rect{hole.x - side, hole.y - side, hole.w + 2 * side, hole.h + 2 * side}.intersected(all);
        const img::PixelSource seen = img::PixelSource::of(plan.seesAll ? img::mergedPart(*job.document, read) : before);
        return img::spotHeal(target, before, mask, seen, plan.spot, plan.brush.size, plan.healMode, plan.healReplace, plan.keepAlpha, all, !plan.from);
    }
    if (plan.kind == PaintPlan::Kind::Mixer) {
        img::MixerState load = plan.mixerState;
        std::optional<img::Plane> seen;
        if (plan.seesAll) seen = img::mergedPart(*job.document, reach);
        img::MixerStroke stroke(target, seen ? &*seen : nullptr, plan.brush, plan.mixer, load, all, doc.selection(), plan.keepAlpha);
        const img::Rect laid = lay(stroke, job);
        return laid.united(stroke.finish());
    }
    if (plan.kind == PaintPlan::Kind::Art) {
        img::ArtHistoryStroke stroke(target, *plan.artSource, plan.art, all, doc.selection(), plan.keepAlpha);
        return stroke.begin(job.x, job.y, 1);
    }
    img::BrushStroke stroke(target, plan.brush, plan.color, plan.erase, all, doc.selection());
    plan.dress(stroke, &reach);
    const img::Rect first = lay(stroke, job);
    return first.united(stroke.finish());
}

// Le document où l'appui peint
static const img::Document& pressed(const Job& job) { return job.target.prepared ? *job.target.prepared : *job.document; }

img::Rect click(img::Document& doc, const Job& job)
{
    if (job.target.prepared) doc = *job.target.prepared;
    img::Layer* const layer = doc.activeLayer();
    const Target& to = job.target;
    img::Rect changed;
    if (to.channel >= 0) {
        img::LayerMask& plane = doc.channels[static_cast<size_t>(to.channel)].plane;
        plane.pixels.setColor(img::coverageColor(doc.color.format.sample));
        changed = paint(plane, doc, job);
    } else if (!layer) {
        return {};
    } else if (to.filterMask) {
        // Seul le dosage des filtres change, comme Session::applyFilterMask
        to.ready.get();
        img::LayerMask mask = *to.filterMask;
        changed = paint(mask, doc, job);
        if (changed.empty() || !layer->smart || !layer->smart->filterMask) return {};
        img::fitCoverage(mask.pixels, doc.color.format.sample, &layer->smart->filterMask->pixels);
        return to.filters->show(*layer, mask, changed);
    } else {
        if (to.mask && !layer->mask) return {};
        if (job.plan.unlocks) layer->background = false;
        changed = paint(to.mask ? static_cast<img::Plane&>(*doc.chosenMask()) : *layer, doc, job);
    }
    if (changed.empty()) return {};
    img::cancellationPoint();
    const img::Document& was = pressed(job);
    // Ce que fait ensuite Session::commit : les couches non visées reviennent, les pixels prennent leurs valeurs exactes
    const auto keepOthers = [&] {
        if (!to.allColors && to.channel < 0 && layer && layer->hasPixels())
            changed = changed.united(img::keepChannels(*layer, *was.activeLayer(), to.colors, doc.color));
    };
    if (job.plan.indexed && layer) {
        // Les entrées de la table que la Forme d'historique reprend, comme CanvasWidget::finishPaint
        const auto& now = *layer;
        const img::Layer& before = *was.activeLayer();
        img::recordPaintedIndices(doc.color, doc.bounds(), now, before, *job.plan.indexed, [&](int x, int y) { return now.pixelAt(x, y) != before.pixelAt(x, y); }, changed);
    }
    const bool plain = doc.color.format.plainRgb8();
    if (plain) keepOthers();
    changed = changed.united(img::settle(doc, &was.layers(), &was.channels));
    if (!plain) keepOthers();
    return changed.united(to.preparedArea);
}

std::shared_ptr<const Result> run(const Job& job)
{
    static std::atomic<uint64_t> serial{0};
    auto result = std::make_shared<Result>();
    result->level = job.level;
    img::Document doc = *job.document;
    {
        // Une petite pointe se peint aussi vite d'un seul fil, et laisse les autres cœurs au dessin
        std::optional<img::SerialScope> alone;
        if (job.plan.brush.size <= 128 && !job.plan.symmetry && !job.plan.from && job.plan.kind != PaintPlan::Kind::Spot && job.plan.kind != PaintPlan::Kind::Art && !job.target.filterMask) alone.emplace();
        result->changed = click(doc, job);
    }
    if (result->changed.empty()) return result;
    img::cancellationPoint();
    result->repainted = repaintedArea(doc, doc.effectFrames(), pressed(job).effectFrames(), result->changed);
    const img::Rect r = result->repainted;
    // La même zone au niveau montré, chaque pixel réduit touché pris en entier
    const int side = 1 << job.level;
    img::Rect part{r.x >> job.level, r.y >> job.level, 0, 0};
    part.w = ((r.right() + side - 1) >> job.level) - part.x;
    part.h = ((r.bottom() + side - 1) >> job.level) - part.y;
    part = part.intersected(job.visible);
    if (part.empty()) return result;
    const auto hold = doc.spatialHold();
    std::optional<img::SerialScope> alone;
    if ((static_cast<int64_t>(part.w) * part.h << 2 * job.level) <= int64_t{4} * img::kTile * img::kTile) alone.emplace();
    for (int ty = part.y / img::kTile; ty * img::kTile < part.bottom(); ++ty)
        for (int tx = part.x / img::kTile; tx * img::kTile < part.right(); ++tx) {
            const uint64_t key = img::tileKey(tx, ty);
            const auto base = job.base.find(key);
            if (base == job.base.end()) continue;
            const img::Rect mine = part.intersected({tx * img::kTile, ty * img::kTile, img::kTile, img::kTile});
            auto tile = base->second.tile ? std::make_shared<img::Tile>(*base->second.tile) : std::make_shared<img::Tile>();
            const img::Rect inside = mine.translated(-tx * img::kTile, -ty * img::kTile);
            img::composeLevel(doc, job.look, job.level, mine, tile->px.data() + (static_cast<size_t>(inside.y) * img::kTile + static_cast<size_t>(inside.x)) * 4, img::kTile * 4);
            // Le bit de poids fort : aucune pyramide n'en arrive là
            result->tiles.emplace(key, Tile{std::move(tile), base->second.version, (uint64_t{1} << 63) | ++serial, inside});
        }
    return result;
}

} // namespace brushpreview

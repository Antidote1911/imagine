#include "brushpreview.h"

#include "core/channels.h"
#include "core/heal.h"
#include "core/nativepixels.h"
#include "core/parallel.h"
#include "core/pixelsource.h"

#include <algorithm>
#include <cmath>

void PaintPlan::dress(img::BrushStroke& stroke, const img::Rect* reach) const
{
    stroke.setPreserveTransparency(keepAlpha);
    stroke.setLab8Levels(lab8);
    if (target) stroke.setTargetColor(target);
    if (level) stroke.setComponentLevel(level);
    if (symmetry) {
        stroke.setMirrors(symmetry->mirrors());
        if (symmetry->mode == img::SymmetryMode::Path) stroke.setLocalMirror([axis = *symmetry](double x, double y) { return axis.localMirror(x, y); });
    }
    if (source) stroke.setSource(source(reach), replace);
    if (dabs) dabs(stroke);
}

bool PaintPlan::same(const PaintPlan& o) const
{
    return kind == o.kind && brush == o.brush && color == o.color && erase == o.erase && keepAlpha == o.keepAlpha && lab8 == o.lab8 &&
           symmetry == o.symmetry && replace == o.replace && sourceKey == o.sourceKey && retouch == o.retouch && seesAll == o.seesAll && healMode == o.healMode &&
           healReplace == o.healReplace;
}

img::Rect repaintedArea(const img::Document& now, const std::vector<img::Document::EffectFrame>& frames, const std::vector<img::Document::EffectFrame>& was, const img::Rect& changed)
{
    if (now.filterMargin() >= 0) return now.bounds();
    // Les styles de calque peignent autour de ce qui change (ombres, lueurs, contours)
    const int m = now.styleMargin();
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

// Ce que le clic peut lire autour de lui, large : la pointe, sa diffusion et le voisinage d'une retouche. Sans symétrie, que les
// outils qui lisent toute l'image n'ont pas
static img::Rect readAround(const Job& job)
{
    const img::BrushSettings& b = job.plan.brush;
    const double half = std::min(b.size * (1.0 + (b.scattering.enabled ? b.scattering.scatter.jitter : 0)) + 64, 1e6);
    const int x = static_cast<int>(std::floor(job.x - half)), y = static_cast<int>(std::floor(job.y - half)), side = static_cast<int>(2 * half) + 2;
    return {x, y, side, side};
}

static img::Rect paint(img::Plane& target, const img::Document& doc, const Job& job)
{
    const PaintPlan& plan = job.plan;
    const img::Rect all = doc.bounds(), reach = readAround(job);
    if (plan.kind == PaintPlan::Kind::Retouch) {
        img::RetouchStroke stroke(target, plan.brush, plan.retouch, all, doc.selection(), plan.keepAlpha);
        if (plan.seesAll) stroke.setVisible(img::mergedPart(*job.document, reach));
        return stroke.begin(job.x, job.y, 1, job.pose);
    }
    if (plan.kind == PaintPlan::Kind::Heal) {
        // Le pinceau ne peint que la couverture, comme CanvasWidget::finishPaint
        const img::Plane before = target;
        img::Plane mask;
        img::BrushStroke stroke(mask, plan.brush, plan.color, false, all, doc.selection());
        if (stroke.begin(job.x, job.y, 1, job.pose).united(stroke.finish()).empty()) return {};
        return img::healStroke(target, before, mask, plan.source(&reach), plan.healMode, plan.healReplace, plan.keepAlpha, all, 0);
    }
    img::BrushStroke stroke(target, plan.brush, plan.color, plan.erase, all, doc.selection());
    plan.dress(stroke, &reach);
    const img::Rect first = stroke.begin(job.x, job.y, 1, job.pose);
    return first.united(stroke.finish());
}

img::Rect click(img::Document& doc, const Job& job)
{
    img::Layer* const layer = doc.activeLayer();
    const Target& to = job.target;
    img::Rect changed;
    if (to.channel >= 0) {
        img::LayerMask& plane = doc.channels[static_cast<size_t>(to.channel)].plane;
        plane.pixels.setColor(img::coverageColor(doc.color.format.sample));
        changed = paint(plane, doc, job);
    } else if (!layer) {
        return {};
    } else {
        if (to.mask && !layer->mask) return {};
        changed = paint(to.mask ? static_cast<img::Plane&>(*doc.chosenMask()) : *layer, doc, job);
    }
    if (changed.empty()) return {};
    img::cancellationPoint();
    // Ce que fait ensuite Session::commit : les couches non visées reviennent, les pixels prennent leurs valeurs exactes
    const auto keepOthers = [&] {
        if (!to.allColors && to.channel < 0 && layer && layer->hasPixels())
            changed = changed.united(img::keepChannels(*layer, *job.document->activeLayer(), to.colors, doc.color));
    };
    if (job.plan.indexed && layer) {
        // Les entrées de la table que la Forme d'historique reprend, comme CanvasWidget::finishPaint
        const auto& now = *layer;
        const img::Layer& before = *job.document->activeLayer();
        img::recordPaintedIndices(doc.color, doc.bounds(), now, before, *job.plan.indexed, [&](int x, int y) { return now.pixelAt(x, y) != before.pixelAt(x, y); }, changed);
    }
    const bool plain = doc.color.format.plainRgb8();
    if (plain) keepOthers();
    changed = changed.united(img::settle(doc, &job.document->layers(), &job.document->channels));
    if (!plain) keepOthers();
    return changed;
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
        if (job.plan.brush.size <= 128 && !job.plan.symmetry) alone.emplace();
        result->changed = click(doc, job);
    }
    if (result->changed.empty()) return result;
    img::cancellationPoint();
    result->repainted = repaintedArea(doc, doc.effectFrames(), job.document->effectFrames(), result->changed);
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

// Aperçu du prochain clic sous la pointe (Préférences › Curseurs) : le tampon se peint sur une copie du document, dans un
// autre fil, et la vue montre les tuiles obtenues à la place des siennes. Ni le document ni sa pyramide ne changent.
#pragma once

#include "core/arthistory.h"
#include "core/brush.h"
#include "core/colormode.h"
#include "core/document.h"
#include "core/heal.h"
#include "core/mixer.h"
#include "core/pyramid.h"
#include "core/retouch.h"
#include "core/smartobject.h"
#include "core/symmetry.h"

#include <QString>

#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

// Ce que lit un outil (point source, motif, état d'historique), figé : lu à la première demande, qui peut être longue
class LazySource {
public:
    explicit LazySource(std::function<img::PixelSource()> make) : make_(std::move(make)) {}
    const img::PixelSource& get()
    {
        const std::lock_guard guard(lock_);
        if (!value_) value_ = make_();
        return *value_;
    }

private:
    std::mutex lock_;
    std::function<img::PixelSource()> make_;
    std::optional<img::PixelSource> value_;
};

// Ce qu'un appui peindra, sans rien changer : CanvasWidget::beginPaint le pose sur la cible, l'aperçu sur une copie. Rien n'y
// tient à la session, un autre fil peut donc s'en servir
struct PaintPlan {
    enum class Kind { Stroke, Retouch, Heal, Spot, Mixer, Art };
    Kind kind = Kind::Stroke;
    img::BrushSettings brush;
    img::ToolColor color;
    bool erase = false, keepAlpha = false, lab8 = false, channelMultiply = false, ink = false, toneSource = false;
    std::optional<std::array<float, 4>> picked; // BrushStroke::setPicked
    std::optional<img::Symmetry> symmetry;
    std::vector<img::Mirror> copies; // Aperçu du motif : le trait repris à chaque pas de l'image (sourceKey en répond)
    std::function<img::ToolColor(const img::ToolColor&)> target; // BrushStroke::setTargetColor
    std::function<std::optional<float>(const img::ToolColor&)> level; // BrushStroke::setComponentLevel
    // Ce que l'outil recopie, à l'endroit du clic. reach : la zone de la destination qui le lira (nullptr : toute)
    std::function<img::PixelSource(const img::Rect* reach)> source;
    std::function<img::PixelSource(const img::Plane&)> sourceOf;    // Correcteur : la source, lue dans le calque tel qu'il sera alors
    std::function<void(img::BrushStroke&)> dabs;                    // Tampon de motif, « Impressionniste »
    bool replace = false;                                           // BrushStroke::setSource
    QString sourceKey;                                              // ce dont la source dépend, le document mis à part
    img::RetouchSettings retouch;
    bool seesAll = false; // « Échantillonner tous les calques » : outils de retouche, Correcteur localisé, Pinceau mélangeur
    bool unlocks = false; // Gomme d'arrière-plan : l'arrière-plan devient un calque
    img::BlendMode healMode = img::BlendMode::Normal;
    bool healReplace = false;
    img::SpotType spot = img::SpotType::ContentAware;
    img::MixerSettings mixer;
    img::MixerState mixerState; // la peinture que porte la forme, le trait commencé
    img::ArtHistorySettings art;
    std::shared_ptr<const img::Plane> artSource; // l'état source ; sourceKey en répond
    // Maj + clic : le trait part de là et va droit au clic
    struct From {
        float x = 0, y = 0, pressure = 1;
        bool operator==(const From&) const = default;
    };
    std::optional<From> from;
    std::shared_ptr<const img::IndexedSource> indexed; // Forme d'historique en Couleurs indexées : les entrées à garder

    // Le trait qui commence, prêt pour son premier point
    void dress(img::BrushStroke& stroke, const img::Rect* reach = nullptr) const;
    // Même clic, au même endroit d'un même document ? Les fonctions ne se comparent pas : sourceKey et les réglages en répondent
    bool same(const PaintPlan& o) const;
};

// Zone à recomposer quand changed a changé d'un document à l'autre : styles autour, cadres d'effets, filtres. frames, was : les
// cadres du nouveau et de l'ancien
img::Rect repaintedArea(const img::Document& now, const std::vector<img::Document::EffectFrame>& frames, const std::vector<img::Document::EffectFrame>& was, const img::Rect& changed);

namespace brushpreview {

// Ce que le clic vise dans le document copié
struct Target {
    int channel = -1; // couche alpha ; sinon le calque actif
    bool mask = false;
    uint8_t colors = 0; // couches de couleur visées
    bool allColors = true;
    // Pinceau de réglage : le document avec le calque que l'appui créera, son masque visé, et la zone que ce calque change déjà
    std::shared_ptr<const img::Document> prepared;
    img::Rect preparedArea;
    // Masque filtrant de l'objet actif : sa copie de travail et les filtres déjà calculés, que ready attend au besoin
    std::shared_ptr<const img::LayerMask> filterMask;
    std::shared_ptr<const img::FilterMaskRender> filters;
    std::shared_future<void> ready;
    // Le même document étant copié, le masque filtrant est le même aussi
    bool operator==(const Target& o) const
    {
        return channel == o.channel && mask == o.mask && colors == o.colors && allColors == o.allColors && prepared == o.prepared && filters == o.filters && !filterMask == !o.filterMask;
    }
};

struct Tile {
    std::shared_ptr<const img::Tile> tile;
    uint64_t base = 0;    // version de la tuile de la vue qu'elle remplace
    uint64_t version = 0; // la sienne, distincte de toutes celles d'une pyramide
    img::Rect part;       // ce qui y diffère de la tuile remplacée
};

struct Job {
    std::shared_ptr<const img::Document> document; // d'avant le clic
    PaintPlan plan;
    Target target;
    float x = 0, y = 0;
    img::PenPose pose;
    img::Pyramid::Look look;
    int level = 0;
    img::Rect visible;                                     // au niveau level
    std::unordered_map<uint64_t, img::Pyramid::Slot> base; // les tuiles valides de la vue, dans visible
};

struct Result {
    int level = 0;
    img::Rect changed; // ce que le clic peint, puis ce qu'il faut redessiner, en pixels du document
    img::Rect repainted;
    std::unordered_map<uint64_t, Tile> tiles;
};

// Le document tel que le clic le laisserait. Rend la zone peinte
img::Rect click(img::Document& doc, const Job& job);
// À lancer dans un autre fil, sous CancelScope : lance img::Cancelled une fois abandonné
std::shared_ptr<const Result> run(const Job& job);

} // namespace brushpreview

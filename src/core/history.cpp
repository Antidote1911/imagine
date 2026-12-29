#include "history.h"
#include "colormode.h"
#include "depthlink.h"
#include "displacelink.h"
#include "dynamicmask.h"
#include "parallel.h"
#include "perspective.h"
#include "smartobject.h"

#include <algorithm>
#include <atomic>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace img {

namespace {

// L'œil des couches n'est pas dans l'historique (affichage seulement) : il reste comme il est, à sa couche
void restoreChannels(Document& doc, const std::vector<AlphaChannel>& saved)
{
    const std::vector<AlphaChannel> shown = std::exchange(doc.channels, saved);
    keepEyes(doc.channels, shown);
}

} // namespace

History::State History::capture(const Document& doc)
{
    State s{{}, 0, doc.layers(), doc.activeOrNone(), doc.selection(), doc.width(), doc.height(), doc.countGroups, doc.activeCountGroup, doc.notes, doc.samplers, doc.paths, doc.activePath, doc.symmetryLayer, doc.slices, doc.guides, doc.light, doc.channels, doc.resolution, doc.pixelAspect, doc.scale, doc.comps, doc.textStyles, doc.color, doc.variables, doc.timeline, doc.fromOpened, doc.openedSize, doc.ruler, doc.rulerFrame, doc.info, doc.xmp};
    for (Layer& l : s.layers) doc.tagged(l); // relus tels quels : les formes d'historique y prennent les valeurs exactes
    return s;
}

void History::apply(const State& s, Document& doc)
{
    if (s.width != doc.width() || s.height != doc.height()) doc.setSize(s.width, s.height);
    doc.restore(s.layers, s.active, s.selection);
    doc.countGroups = s.counts;
    doc.activeCountGroup = s.activeCount;
    doc.notes = s.notes;
    doc.samplers = s.samplers;
    doc.paths = s.paths;
    doc.activePath = s.activePath;
    doc.symmetryLayer = s.symmetryLayer;
    doc.slices = s.slices;
    doc.guides = s.guides;
    doc.light = s.light;
    doc.resolution = s.resolution;
    doc.pixelAspect = s.pixelAspect;
    doc.scale = s.scale;
    doc.comps = s.comps;
    doc.textStyles = s.textStyles;
    doc.variables = s.variables;
    doc.timeline = s.timeline;
    doc.color = s.color;
    doc.fromOpened = s.fromOpened;
    doc.openedSize = s.openedSize;
    doc.ruler = s.ruler;
    doc.rulerFrame = s.rulerFrame;
    doc.info = s.info;
    doc.xmp = s.xmp;
    restoreChannels(doc, s.channels);
}

void History::reset(const Document& doc, std::string label, std::string snapshotName)
{
    states_.clear();
    snapshots_.clear();
    kept_.clear();
    restartColdTiles();
    index_ = -1;
    nextSnapshot_ = 1;
    openSnapshot_.reset();
    sourceState_.reset();
    sourceSnapshot_.reset();
    keptSource_.reset();
    branches_.clear();
    branch_ = 1;
    nextBranch_ = 2;
    branchName_.clear();
    if (snapshotName.empty()) snapshotName = label;
    push(doc, std::move(label));
    if (autoFirstSnapshot) {
        snapshots_.push_back({0, std::move(snapshotName), states_.front()});
        openSnapshot_ = 0;
    }
}

void History::addTextStyles(const TextStyles& styles)
{
    for (State& s : states_) addMissingTextStyles(s.textStyles, styles);
    if (cleared_)
        for (State& s : cleared_->states) addMissingTextStyles(s.textStyles, styles);
    if (held_) addMissingTextStyles(held_->textStyles, styles);
    for (Branch& b : branches_)
        for (State& s : b.states) addMissingTextStyles(s.textStyles, styles);
}

void History::setTextStyles(const TextStyles& styles)
{
    if (index_ < 0 || index_ >= count()) return;
    State& s = states_[static_cast<size_t>(index_)];
    for (Layer& l : s.layers) {
        if (!l.text) continue;
        TextContent t = followingTextStyles(*l.text, s.textStyles, styles);
        if (t != *l.text) l.text = std::make_shared<const TextContent>(std::move(t));
    }
    s.textStyles = styles;
}

void History::setSnapshot(const Document& doc)
{
    if (!openSnapshot_) return;
    for (Snapshot& s : snapshots_)
        if (s.id == *openSnapshot_) {
            std::string label = s.state.label;
            s.state = capture(doc);
            s.state.label = std::move(label);
        }
}

void History::setOpenSnapshotName(std::string name)
{
    if (!openSnapshot_ || name.empty()) return;
    for (Snapshot& s : snapshots_)
        if (s.id == *openSnapshot_) s.name = std::move(name);
}

int History::newSnapshot(const Document& doc, std::string name, SnapshotFrom from, bool replaceExisting, const std::string& mergedName)
{
    State state = capture(doc);
    if (from != SnapshotFrom::Document) {
        Layer layer;
        if (from == SnapshotFrom::ActiveLayer) {
            const Layer* active = doc.activeLayer();
            if (!active) return -1;
            layer = *active;
        } else {
            // Calques fusionnés : l'image fusionnée sur un seul calque (transparence gardée), comme flattened() de PhotoCraft
            layer.name = mergedName;
            // Un arrière-plan visible le reste, sous son nom (PhotoCraft #30373), sauf le calque d'index, qui a de la transparence
            if (doc.hasBackground() && doc.layer(0).visible && !isIndexLayer(doc, 0)) {
                layer.name = doc.layer(0).name;
                layer.background = true;
            }
            if (!doc.color.format.plainRgb8()) {
                layer.pixels = doc.nativePixels(doc.bounds(), false);
            } else {
                std::vector<uint8_t> buf(static_cast<size_t>(kTile) * kTile * 4);
                for (int ty = 0; ty * kTile < doc.height(); ++ty)
                    for (int tx = 0; tx * kTile < doc.width(); ++tx) {
                        const Rect part = Rect{tx * kTile, ty * kTile, kTile, kTile}.intersected(doc.bounds());
                        std::fill(buf.begin(), buf.end(), uint8_t(0));
                        doc.composite(part, buf.data(), kTile * 4);
                        if (std::any_of(buf.begin(), buf.end(), [](uint8_t v) { return v != 0; })) layer.pixels.writeRect(part, buf.data(), kTile * 4);
                    }
            }
        }
        state.layers.clear();
        state.layers.push_back(std::move(layer));
        doc.tagged(state.layers.back());
        state.active = 0;
    }
    if (name.empty()) name = "Instantané " + std::to_string(nextSnapshot_);
    if (replaceExisting) std::erase_if(snapshots_, [&](const Snapshot& s) { return s.name == name; });
    state.label = name;
    snapshots_.push_back({nextSnapshot_++, std::move(name), std::move(state)});
    return snapshotCount() - 1;
}

bool History::renameSnapshot(int i, std::string name)
{
    if (i < 0 || i >= snapshotCount() || name.empty()) return false;
    snapshots_[static_cast<size_t>(i)].name = std::move(name);
    return true;
}

bool History::deleteSnapshot(int i)
{
    if (i < 0 || i >= snapshotCount()) return false;
    snapshots_.erase(snapshots_.begin() + i);
    return true;
}

bool History::restoreSnapshot(int i, Document& doc) const
{
    if (i < 0 || i >= snapshotCount() || !load(snapshots_[static_cast<size_t>(i)].state)) return false;
    apply(snapshots_[static_cast<size_t>(i)].state, doc);
    return true;
}

std::optional<Document> History::copyDocument(const Document& current, int i, bool snapshot) const
{
    if (i < 0 || i >= (snapshot ? snapshotCount() : count())) return std::nullopt;
    Document copy = current; // garder aussi les données hors historique
    if (snapshot) {
        if (!restoreSnapshot(i, copy)) return std::nullopt;
    } else if (i != index_) {
        if (!loadState(i)) return std::nullopt;
        apply(states_[static_cast<size_t>(i)], copy);
    }

    // De nouveaux identifiants, y compris dans les références aux calques (PhotoCraft reidentify_copied_layers).
    std::unordered_map<uint64_t, uint64_t> ids;
    for (int k = 0; k < copy.layerCount(); ++k) {
        Layer& layer = copy.layer(k);
        const uint64_t uid = newLayerUid();
        ids.emplace(layer.uid, uid);
        layer.uid = uid;
    }
    const auto remap = [&](uint64_t& id) {
        if (const auto it = ids.find(id); it != ids.end()) id = it->second;
    };
    const auto remapComp = [&](LayerComp& comp) {
        for (auto& state : comp.states) remap(state.layer);
    };
    for (auto& comp : copy.comps.list) remapComp(comp);
    if (copy.comps.lastState) remapComp(*copy.comps.lastState);
    copy.comps.left.clear();
    for (auto& def : copy.variables.defs) remap(def.layer);
    for (auto& slice : copy.slices) remap(slice.layerUid);
    if (hasDisplaceLinks(copy) || hasDepthLinks(copy)) {
        std::vector<Layer> layers = copy.layers();
        remapDisplaceLinks(layers, ids);
        for (int k = 0; k < copy.layerCount(); ++k) copy.layer(k) = std::move(layers[static_cast<size_t>(k)]);
    }
    for (int k = 0; k < copy.layerCount(); ++k) {
        Layer& layer = copy.layer(k);
        if (!layer.smart || std::none_of(layer.smart->filters.begin(), layer.smart->filters.end(), [](const SmartFilter& f) { return f.mockup; })) continue;
        auto smart = std::make_shared<SmartObject>(*layer.smart);
        for (auto& filter : smart->filters) {
            if (!filter.mockup) continue;
            auto mockup = std::make_shared<Mockup>(*filter.mockup);
            remap(mockup->base);
            remap(mockup->depthLayer);
            filter.mockup = std::move(mockup);
        }
        layer.smart = std::move(smart);
    }
    return copy;
}

const History::State* History::source() const
{
    const auto snapshot = [this](uint64_t id) -> const State* {
        for (const Snapshot& s : snapshots_)
            if (s.id == id) return &s.state;
        return nullptr;
    };
    if (sourceSnapshot_) return snapshot(*sourceSnapshot_);
    if (sourceState_) {
        for (const State& s : states_)
            if (s.id == *sourceState_) return &s;
        for (const Branch& b : branches_)
            for (const State& s : b.states)
                if (s.id == *sourceState_) return &s;
        return nullptr; // supprimé : plus de source
    }
    if (openSnapshot_) return snapshot(*openSnapshot_);
    return states_.empty() ? nullptr : &states_.front();
}

int History::sourceStateIndex() const
{
    const State* s = source();
    for (int i = 0; s && i < count(); ++i)
        if (&states_[static_cast<size_t>(i)] == s) return i;
    return -1;
}

int History::sourceSnapshotIndex() const
{
    const State* s = source();
    for (int i = 0; s && i < snapshotCount(); ++i)
        if (&snapshots_[static_cast<size_t>(i)].state == s) return i;
    return -1;
}

bool History::setSourceState(int index)
{
    if (index < 0 || index >= count()) return false;
    const uint64_t id = states_[static_cast<size_t>(index)].id;
    if (keptSource_ && *keptSource_ != id) dropKeptSource();
    sourceState_ = id;
    sourceSnapshot_.reset();
    return true;
}

bool History::setSourceSnapshot(int snapshot)
{
    if (snapshot < 0 || snapshot >= snapshotCount()) return false;
    dropKeptSource(); // aucun état n'est plus la source : aucun n'est gardé au-delà de son temps
    sourceState_.reset();
    sourceSnapshot_ = snapshots_[static_cast<size_t>(snapshot)].id;
    return true;
}

void History::dropKeptSource()
{
    if (!keptSource_) return;
    // Toujours le dernier de la liste, jamais l'état courant
    if (!states_.empty() && states_.back().id == *keptSource_ && index_ + 1 < count()) states_.pop_back();
    keptSource_.reset();
}

const Layer* History::sourceLayer(uint64_t uid) const
{
    if (const State* s = source())
        for (const Layer& l : s->layers)
            if (l.uid == uid) return &l;
    return nullptr;
}

const AlphaChannel* History::sourceChannel(int k, bool quickMask) const
{
    const State* s = source();
    if (!s) return nullptr;
    if (quickMask) {
        for (const auto& channel : s->channels)
            if (channel.quickMask) return &channel;
        return nullptr;
    }
    if (k < 0 || k >= static_cast<int>(s->channels.size())) return nullptr;
    const auto& channel = s->channels[static_cast<size_t>(k)];
    return channel.quickMask ? nullptr : &channel;
}

const Layer* History::currentLayer(uint64_t uid) const
{
    if (index_ < 0 || index_ >= count()) return nullptr;
    for (const Layer& l : states_[static_cast<size_t>(index_)].layers)
        if (l.uid == uid) return &l;
    return nullptr;
}

const Layer* History::layerAt(int index, uint64_t uid) const
{
    if (index < 0 || index >= count()) return nullptr;
    for (const Layer& l : states_[static_cast<size_t>(index)].layers)
        if (l.uid == uid) return &l;
    return nullptr;
}

const std::vector<AlphaChannel>* History::channelsAt(int index) const
{
    return index < 0 || index >= count() ? nullptr : &states_[static_cast<size_t>(index)].channels;
}

const std::vector<Layer>* History::layersAt(int index) const
{
    return index < 0 || index >= count() ? nullptr : &states_[static_cast<size_t>(index)].layers;
}

namespace {

// Les calques peuvent changer de place ou de groupe entre deux états.
std::unordered_map<uint64_t, bool> visibilityOf(const std::vector<Layer>& layers)
{
    std::unordered_map<uint64_t, bool> result;
    result.reserve(layers.size());
    for (const auto& layer : layers) result.emplace(layer.uid, layer.visible);
    return result;
}

void noteVisibility(const std::vector<Layer>& before, const std::vector<Layer>& after, std::vector<uint64_t>& changed)
{
    // La plupart des étapes gardent exactement la même pile.
    const bool same = before.size() == after.size() && std::equal(before.begin(), before.end(), after.begin(),
        [](const Layer& a, const Layer& b) { return a.uid == b.uid; });
    if (same) {
        for (size_t i = 0; i < before.size(); ++i)
            if (before[i].visible != after[i].visible) changed.push_back(before[i].uid);
    } else {
        const auto visible = visibilityOf(before);
        for (const auto& layer : after)
            if (auto it = visible.find(layer.uid); it != visible.end() && it->second != layer.visible) changed.push_back(layer.uid);
    }
}

} // namespace

int History::origin(int i) const
{
    if (i <= 0 || i >= count()) return -1;
    const auto id = states_[static_cast<size_t>(i)].origin;
    return id == stateId(i - 1) ? i - 1 : rowOf(id);
}

// Lorsqu'une ligne disparaît, l'étape qui la suit franchit aussi ses changements de visibilité.
void History::mergeVisibility(int first, int last, State& target) const
{
    const size_t old = target.visibility.size();
    for (int i = first; i < last; ++i) {
        const auto& ids = states_[static_cast<size_t>(i)].visibility;
        target.visibility.insert(target.visibility.end(), ids.begin(), ids.end());
    }
    if (target.visibility.size() == old) return;
    std::sort(target.visibility.begin(), target.visibility.end());
    target.visibility.erase(std::unique(target.visibility.begin(), target.visibility.end()), target.visibility.end());
}

void History::discardLater()
{
    if (stored_) {
        keptSource_.reset(); // la source reste dans la branche
        std::vector<State> tail(std::make_move_iterator(states_.begin() + index_ + 1), std::make_move_iterator(states_.end()));
        states_.resize(static_cast<size_t>(index_ + 1));
        park(std::move(tail), true);
        return;
    }
    // La source de la Forme d'historique reste la dernière ligne, hors de Rétablir (#12844).
    const int source = rowOf(sourceState_);
    keptSource_.reset();
    if (source > index_) {
        auto& kept = states_[static_cast<size_t>(source)];
        mergeVisibility(index_ + 1, source, kept);
        keptSource_ = kept.id;
        states_.resize(static_cast<size_t>(source + 1));
        states_.erase(states_.begin() + index_ + 1, states_.begin() + source);
    } else {
        states_.resize(static_cast<size_t>(index_ + 1));
    }
}

void History::push(const Document& doc, std::string label, Change change)
{
    if (change == Change::Visibility && !visibilityUndoable && index_ >= 0) {
        // Un clic sur l'œil change le document courant, sans consommer Rétablir ni créer d'étape.
        auto& state = states_[static_cast<size_t>(index_)];
        const auto visible = visibilityOf(doc.layers());
        for (auto& layer : state.layers)
            if (auto it = visible.find(layer.uid); it != visible.end()) layer.visible = it->second;
        return;
    }
    endLegacy();
    cleared_.reset();
    State next = capture(doc);
    next.label = std::move(label);
    next.id = nextId_++;
    next.change = change;
    if (index_ >= 0) {
        next.origin = stateId(index_);
        noteVisibility(states_[static_cast<size_t>(index_)].layers, next.layers, next.visibility);
    }
    if (nonLinear) {
        // L'ancienne source retenue redevient une étape ordinaire. Annuler rejoint la dernière
        // ligne conservée, même si la retouche est partie d'une ligne antérieure.
        mergeVisibility(index_ + 1, count(), next);
        keptSource_.reset();
        index_ = count() - 1;
    } else if (index_ + 1 < count()) {
        discardLater();
    }
    ++index_;
    states_.insert(states_.begin() + index_, std::move(next));
    trim();
    forgetKept();
}

void History::amend(const Document& doc)
{
    if (index_ < 0 || index_ >= count()) return;
    endLegacy();
    cleared_.reset();
    if (!nonLinear && index_ + 1 < count()) discardLater();
    State& current = states_[static_cast<size_t>(index_)];
    State next = capture(doc);
    next.label = std::move(current.label);
    next.id = current.id;
    next.change = current.change;
    next.origin = current.origin;
    next.visibility = std::move(current.visibility);
    noteVisibility(current.layers, next.layers, next.visibility);
    current = std::move(next);
}

void History::updateTimeline(const Document& doc)
{
    if (index_ < 0 || index_ >= count()) return;
    State& current = states_[static_cast<size_t>(index_)];
    State next = capture(doc);
    next.label = std::move(current.label);
    next.id = current.id;
    next.change = current.change;
    next.origin = current.origin;
    next.visibility = std::move(current.visibility);
    current = std::move(next);
}

void History::updateSamplerModes(const Document& doc)
{
    if (index_ < 0 || index_ >= count()) return;
    const auto& current = states_[static_cast<size_t>(index_)];
    // S'arrêter au premier changement de repère (recadrage, rotation ou redimensionnement).
    const auto same = [&](int i) {
        const auto& state = states_[static_cast<size_t>(i)];
        return state.width == current.width && state.height == current.height;
    };
    int first = index_, last = index_;
    while (first > 0 && same(first - 1)) --first;
    while (last + 1 < count() && same(last + 1)) ++last;
    for (int i = first; i <= last; ++i)
        for (auto& sampler : states_[static_cast<size_t>(i)].samplers)
            for (const auto& changed : doc.samplers)
                if (sampler[0] == changed[0] && sampler[1] == changed[1]) sampler[2] = changed[2];
}

template <class F> void History::eachState(F&& f)
{
    for (State& s : states_) f(s);
    for (Snapshot& s : snapshots_) f(s.state);
    if (held_) f(*held_);
    const auto branches = [&](std::vector<Branch>& list) {
        for (Branch& b : list)
            for (State& s : b.states) f(s);
    };
    branches(branches_);
    if (cleared_) {
        for (State& s : cleared_->states) f(s);
        branches(cleared_->branches);
    }
}

void History::updateRuler(const Document& doc)
{
    eachState([&](State& s) {
        if (s.rulerFrame == doc.rulerFrame) s.ruler = doc.ruler;
    });
}

void History::updateLayers(const Document& before, const Document& made)
{
    if (index_ >= 0 && index_ < count()) {
        takeRefreshed(states_[static_cast<size_t>(index_)].layers, before, made);
        takeRefreshedMasks(states_[static_cast<size_t>(index_)].layers, before, made);
    }
}

void History::updateGroupView(const Document& doc) { updateView(doc, true); }
void History::updateTarget(const Document& doc) { updateView(doc, false); }

void History::updateView(const Document& doc, bool groups)
{
    if (index_ < 0 || index_ >= count()) return;
    auto& state = states_[static_cast<size_t>(index_)];
    const auto& layers = doc.layers();
    // Une opération en cours peut avoir changé la pile sans avoir encore enregistré son étape.
    if (state.layers.size() != layers.size()) return;
    for (size_t i = 0; i < layers.size(); ++i)
        if (state.layers[i].uid != layers[i].uid) return;
    state.active = doc.activeOrNone();
    for (size_t i = 0; i < layers.size(); ++i) {
        if (groups && layers[i].group) state.layers[i].expanded = layers[i].expanded;
        state.layers[i].selected = layers[i].selected;
    }
}

void History::setLimit(int n)
{
    limit_ = std::max(n, 1);
    trim();
}

// ---------------------------------------------------------------- branches

// rename : la branche garde le nom de la courante, qui en change (c'est elle qui continue autrement)
void History::park(std::vector<State> tail, bool rename)
{
    if (tail.empty()) return;
    Branch b;
    b.fork = stateId(index_);
    b.states = std::move(tail);
    if (rename) {
        b.id = std::exchange(branch_, nextBranch_++);
        b.name = std::exchange(branchName_, {});
    } else b.id = nextBranch_++;
    branches_.push_back(std::move(b));
}

void History::reattach(uint64_t gone, std::optional<uint64_t> to)
{
    for (Branch& b : branches_) {
        if (b.fork == gone) b.fork = to;
        if (b.at == gone) b.at.reset();
    }
}

const History::Branch* History::branchOf(uint64_t state) const
{
    for (const Branch& b : branches_)
        for (const State& s : b.states)
            if (s.id == state) return &b;
    return nullptr;
}

std::optional<std::string> History::branchStart(int i) const
{
    const auto fork = branches_[static_cast<size_t>(i)].fork;
    if (!fork) return std::nullopt;
    if (const int row = rowOf(fork); row >= 0) return label(row);
    if (const Branch* b = branchOf(*fork))
        for (const State& s : b->states)
            if (s.id == *fork) return s.label;
    return std::nullopt;
}

bool History::branchHasSource(int i) const
{
    const State* s = source();
    return s && std::ranges::any_of(branches_[static_cast<size_t>(i)].states, [s](const State& o) { return &o == s; });
}

bool History::renameBranch(uint64_t id, std::string name)
{
    if (id == branch_) {
        branchName_ = std::move(name);
        return true;
    }
    const auto b = std::ranges::find(branches_, id, &Branch::id);
    if (b == branches_.end()) return false;
    b->name = std::move(name);
    return true;
}

int History::stateTotal() const
{
    size_t n = states_.size();
    for (const Branch& b : branches_) n += b.states.size();
    return static_cast<int>(n) - (keptSource_ ? 1 : 0); // l'état gardé comme source ne compte pas
}

bool History::deleteBranch(int i)
{
    if (i < 0 || i >= branchCount()) return false;
    const Branch gone = std::move(branches_[static_cast<size_t>(i)]);
    branches_.erase(branches_.begin() + i);
    for (const State& s : gone.states) reattach(s.id, gone.fork); // celles qui en partaient restent
    return true;
}

bool History::switchBranch(int i, Document& doc)
{
    if (i < 0 || i >= branchCount()) return false;
    // De cette branche à la liste, en passant par celles dont elle part
    std::vector<uint64_t> chain;
    for (const Branch* b = &branches_[static_cast<size_t>(i)]; b && std::ranges::find(chain, b->id) == chain.end();) {
        chain.push_back(b->id);
        b = !b->fork || rowOf(b->fork) >= 0 ? nullptr : branchOf(*b->fork);
    }
    const Branch& aim = branches_[static_cast<size_t>(i)];
    const State* target = &aim.states.back();
    for (const State& s : aim.states)
        if (aim.at == s.id) target = &s;
    if (!load(*target)) return false;
    const uint64_t to = target->id;
    endLegacy();
    keptSource_.reset();
    for (auto id = chain.rbegin(); id != chain.rend(); ++id) {
        const auto at = std::ranges::find(branches_, *id, &Branch::id);
        Branch next = std::move(*at);
        branches_.erase(at);
        const int row = rowOf(next.fork); // -1 : son point de départ a disparu, la liste entière devient l'autre branche
        if (row + 1 < count()) {
            Branch left{branch_, std::move(branchName_), {}, {}, {}};
            if (index_ > row) left.at = stateId(index_);
            if (row >= 0) {
                left.fork = stateId(row);
                if (index_ > row) carryVisibility(index_, row);
            }
            left.states.assign(std::make_move_iterator(states_.begin() + row + 1), std::make_move_iterator(states_.end()));
            states_.resize(static_cast<size_t>(row + 1));
            branches_.push_back(std::move(left));
        }
        index_ = std::max(std::min(index_, row), 0);
        std::ranges::move(next.states, std::back_inserter(states_));
        branch_ = next.id;
        branchName_ = std::move(next.name);
    }
    const int row = rowOf(to);
    carryVisibility(index_, row);
    index_ = row;
    ++stepsBack_;
    apply(states_[static_cast<size_t>(index_)], doc);
    return true;
}

// La limite compte toutes les branches ; les plus anciens états partent d'abord, d'où qu'ils soient. L'état courant, ceux qui se
// rétablissent et l'état source restent
void History::trimBranches()
{
    for (int extra = stateTotal() - limit_; extra > 0; --extra) {
        const bool pinned = limit_ > 1 && sourceState_ && !sourceSnapshot_;
        const auto skips = [&](const std::vector<State>& list) { return pinned && list.front().id == *sourceState_ ? 1 : 0; };
        const int first = skips(states_);
        std::optional<uint64_t> oldest;
        if (first < index_) oldest = stateId(first);
        Branch* from = nullptr;
        for (Branch& b : branches_) {
            const size_t k = static_cast<size_t>(skips(b.states));
            if (k < b.states.size() && (!oldest || b.states[k].id < *oldest)) oldest = b.states[k].id, from = &b;
        }
        if (!oldest) return;
        if (!from) {
            mergeVisibility(first, first + 1, states_[static_cast<size_t>(first + 1)]);
            states_.erase(states_.begin() + first);
            --index_;
            reattach(*oldest, first ? std::optional(stateId(first - 1)) : std::nullopt);
            continue;
        }
        const size_t k = static_cast<size_t>(skips(from->states));
        const std::optional<uint64_t> before = k ? std::optional(from->states[k - 1].id) : from->fork;
        from->states.erase(from->states.begin() + static_cast<std::ptrdiff_t>(k));
        if (from->states.empty()) branches_.erase(branches_.begin() + (from - branches_.data()));
        reattach(*oldest, before);
    }
}

bool History::purgeUndo()
{
    held_.reset(); // jamais en branche
    endLegacy();
    if (cleared_) {
        cleared_.reset();
        return true;
    }
    if (index_ <= 0) return false;
    for (int i = index_ + 1; i < count(); ++i) reattach(stateId(i), stateId(index_));
    reattach(stateId(index_ - 1), index_ > 1 ? std::optional(stateId(index_ - 2)) : std::nullopt);
    states_.erase(states_.begin() + index_ + 1, states_.end());
    mergeVisibility(index_ - 1, index_, states_[static_cast<size_t>(index_)]);
    states_.erase(states_.begin() + index_ - 1);
    --index_;
    keptSource_.reset();
    return true;
}

bool History::dropFrom(int index, Document& doc)
{
    if (!canDrop(index)) return false;
    endLegacy();
    if (!nonLinear) {
        if (!moveTo(index - 1, doc)) return false;
        for (int i = index; i < count(); ++i) reattach(stateId(i), stateId(index - 1));
        states_.resize(static_cast<size_t>(index));
        keptSource_.reset();
    } else {
        if (index == index_ && !moveTo(index - 1, doc)) return false;
        if (isKeptSource(index)) keptSource_.reset();
        reattach(stateId(index), stateId(index - 1));
        if (index + 1 < count()) mergeVisibility(index, index + 1, states_[static_cast<size_t>(index + 1)]);
        states_.erase(states_.begin() + index);
        if (index < index_) --index_;
    }
    return true;
}

bool History::purgeAll(bool panel)
{
    if (count() <= 1 && branches_.empty() && (panel || !hasStoredStates())) return false;
    endLegacy();
    State keep = std::move(states_[static_cast<size_t>(index_)]);
    // La place vide de l'état courant recevra le même état lors de l'annulation.
    // Aucun calque n'est recopié, et la vue des groupes peut encore évoluer entre-temps.
    if (panel) cleared_ = Cleared{std::move(states_), index_, sourceState_, sourceSnapshot_, keptSource_, std::move(branches_), branch_, branchName_};
    else cleared_.reset();
    branches_.clear();
    states_.clear();
    states_.push_back(std::move(keep));
    index_ = 0;
    keptSource_.reset();
    // Panneau › Effacer l'historique : un état source devient l'état qui reste ; Edition › Purger › Historiques : la
    // source par défaut (les instantanés restent, et un instantané source aussi)
    if (sourceState_) {
        if (panel) sourceState_ = states_.front().id;
        else sourceState_.reset();
    }
    return true;
}

bool History::undo(Document& doc)
{
    if (!cleared_) return jumpTo(index_ - 1, doc);
    index_ = cleared_->index;
    cleared_->states[static_cast<size_t>(index_)] = std::move(states_.front());
    states_ = std::move(cleared_->states);
    sourceState_ = cleared_->sourceState;
    sourceSnapshot_ = cleared_->sourceSnapshot;
    keptSource_ = cleared_->keptSource;
    branches_ = std::move(cleared_->branches);
    branch_ = cleared_->branch;
    branchName_ = std::move(cleared_->branchName);
    cleared_.reset();
    trim();
    return true;
}

void History::endLegacy()
{
    if (stored_ && held_) { // l'action retirée par Ctrl+Z ne se perd pas non plus
        std::vector<State> one;
        one.push_back(std::move(*held_));
        park(std::move(one), true);
    }
    held_.reset();
    stepAnchor_.reset();
    stepReturn_.reset();
}

int History::rowOf(std::optional<uint64_t> id) const
{
    if (id)
        for (int i = 0; i < count(); ++i)
            if (stateId(i) == *id) return i;
    return -1;
}

History::LegacyToggle History::legacyToggle() const
{
    if (cleared_) return LegacyToggle::UndoClear;
    if (held_) return LegacyToggle::Restore;
    const int anchor = rowOf(stepAnchor_);
    if (anchor >= 0 && (!stepReturn_ || rowOf(stepReturn_) >= 0)) {
        if (anchor != index_) return LegacyToggle::Revert;
        if (stepReturn_ && stepReturn_ != stepAnchor_) return LegacyToggle::Resume;
    }
    if (canRedo()) return LegacyToggle::Redo;
    return canUndo() ? LegacyToggle::Hold : LegacyToggle::Nothing;
}

bool History::stepLegacy(Document& doc, bool back)
{
    if (isCleared()) return back && undo(doc);
    if (index_ < 0 || !(back ? canUndo() : canRedo())) return false;
    // L'identifiant survit au décalage des rangs quand la limite d'historique change.
    const auto anchor = rowOf(stepAnchor_) >= 0 ? *stepAnchor_ : stateId(index_);
    if (!(back ? undo(doc) : redo(doc))) return false;
    stepAnchor_ = anchor;
    return true;
}

bool History::toggleLegacy(Document& doc)
{
    // PhotoCraft, ops::History::legacy_toggle et session/history.rs.
    const auto action = legacyToggle();
    switch (action) {
    case LegacyToggle::UndoClear: return undo(doc);
    case LegacyToggle::Redo: return redo(doc);
    case LegacyToggle::Hold:
        // L'état retiré n'est pas une ligne grisée. Un éventuel état gardé uniquement
        // comme source reste le dernier de la liste.
        if (!moveTo(index_ - 1, doc)) return false;
        held_ = std::move(states_[static_cast<size_t>(index_ + 1)]);
        states_.erase(states_.begin() + index_ + 1);
        stepAnchor_.reset();
        stepReturn_.reset();
        return true;
    case LegacyToggle::Restore:
        if (!load(*held_)) return false;
        states_.insert(states_.begin() + index_ + 1, std::move(*held_));
        held_.reset();
        moveTo(index_ + 1, doc);
        endLegacy();
        trim();
        return true;
    case LegacyToggle::Revert:
    case LegacyToggle::Resume: {
        const auto anchor = stepAnchor_;
        const auto current = stateId(index_);
        const bool revert = action == LegacyToggle::Revert;
        if (!jumpTo(rowOf(revert ? anchor : stepReturn_), doc)) return false;
        stepAnchor_ = anchor;
        if (revert) stepReturn_ = current;
        return true;
    }
    case LegacyToggle::Nothing: return false;
    }
    return false;
}

void History::trim()
{
    if (!branches_.empty()) return trimBranches();
    // Les plus anciens partent d'abord ; l'état courant reste toujours, et l'état source aussi (comme dans Photoshop :
    // le suivant part à sa place). L'état gardé comme source ne compte pas.
    const int listed = count() - (keptSource_ ? 1 : 0);
    const bool pinned = limit_ > 1 && sourceState_ && !sourceSnapshot_ && !states_.empty() && states_.front().id == *sourceState_ && index_ > 0;
    const int from = pinned ? 1 : 0;
    const int extra = std::min(listed - limit_, index_ - from);
    if (extra <= 0) return;
    if (pinned) mergeVisibility(from, from + extra, states_[static_cast<size_t>(from + extra)]);
    states_.erase(states_.begin() + from, states_.begin() + from + extra);
    index_ -= extra;
}

void History::revert(Document& doc) const
{
    if (index_ < 0 || index_ >= count()) return;
    apply(states_[static_cast<size_t>(index_)], doc);
}

bool History::jumpTo(int index, Document& doc)
{
    if (index < 0 || index >= count() || index == index_) return false;
    if (!load(states_[static_cast<size_t>(index)])) return false;
    endLegacy();
    // Aller sur l'état gardé comme source en fait l'état courant : il cesse d'être gardé
    if (keptSource_ && states_[static_cast<size_t>(index)].id == *keptSource_) keptSource_.reset();
    moveTo(index, doc);
    return true;
}

// Comme autant de pas Annuler/Rétablir, mais une seule restauration des pixels. L'œil
// suit le calque sauf quand une étape (composition, instantané…) l'a elle-même changé.
void History::carryVisibility(int from, int to)
{
    if (visibilityUndoable) return;
    const int step = to > from ? 1 : -1;
    for (int i = from; i != to; i += step) {
        auto visible = visibilityOf(states_[static_cast<size_t>(i)].layers);
        for (auto id : states_[static_cast<size_t>(std::max(i, i + step))].visibility) visible.erase(id);
        for (auto& layer : states_[static_cast<size_t>(i + step)].layers)
            if (auto it = visible.find(layer.uid); it != visible.end()) layer.visible = it->second;
    }
}

bool History::moveTo(int index, Document& doc)
{
    if (!load(states_[static_cast<size_t>(index)])) return false;
    carryVisibility(index_, index);
    if (index < index_) ++stepsBack_;
    index_ = index;
    apply(states_[static_cast<size_t>(index_)], doc);
    return true;
}

// ---------------------------------------------------------------- dans le fichier du document

bool StoredHistory::valid() const
{
    std::unordered_set<uint64_t> ids, branchIds{branch}, snapshotIds;
    constexpr uint64_t kMost = uint64_t{1} << 62; // le suivant reste loin du débordement
    const auto take = [&](const std::vector<StoredState>& list) {
        return !list.empty() && std::ranges::all_of(list, [&](const StoredState& s) {
            return s.id < kMost && s.change <= static_cast<uint8_t>(History::Change::Fade) && ids.insert(s.id).second;
        });
    };
    if (!take(states) || index < 0 || index >= static_cast<int>(states.size()) || branch >= kMost) return false;
    for (const StoredBranch& b : branches)
        if (b.id >= kMost || !branchIds.insert(b.id).second || !take(b.states)) return false;
    for (const StoredSnapshot& s : snapshots)
        if (s.id >= kMost || s.state.change > static_cast<uint8_t>(History::Change::Fade) || !snapshotIds.insert(s.id).second) return false;
    if (openSnapshot && !snapshotIds.contains(*openSnapshot)) return false;
    // Un point de départ disparu se dit par une absence, jamais par un identifiant sans état
    for (const StoredBranch& b : branches)
        if (b.fork && !ids.contains(*b.fork)) return false;
    return !keptSource || (states.back().id == *keptSource && index + 1 < static_cast<int>(states.size()));
}

StoredHistory History::store() const
{
    const auto stored = [](const State& s) {
        StoredState out{s.label, s.id, static_cast<uint8_t>(s.change), s.origin, s.visibility, s.symmetryLayer, Document(s.width, s.height)};
        apply(s, out.doc);
        return out;
    };
    StoredHistory h;
    for (int i = 0; i < count(); ++i) {
        h.states.push_back(stored(states_[static_cast<size_t>(i)]));
        if (i == index_ && held_) h.states.push_back(stored(*held_));
    }
    h.index = index_;
    for (const Branch& b : branches_) {
        StoredBranch& to = h.branches.emplace_back(StoredBranch{b.id, b.name, b.fork, b.at, {}});
        for (const State& s : b.states) to.states.push_back(stored(s));
    }
    h.branch = branch_;
    h.branchName = branchName_;
    for (const Snapshot& s : snapshots_) h.snapshots.push_back({s.id, s.name, stored(s.state)});
    h.openSnapshot = openSnapshot_;
    h.sourceState = sourceState_;
    h.sourceSnapshot = sourceSnapshot_;
    h.keptSource = keptSource_;
    return h;
}

bool History::adopt(StoredHistory h)
{
    if (count() != 1 || !branches_.empty() || cleared_ || held_ || !h.valid()) return false;
    // L'original est désormais le document qui s'ouvre, l'état courant : la géométrie des autres se compte depuis lui. Un fichier d'une
    // version qui ne la gardait pas n'en a aucune, et ses états n'ont pas de comparaison
    const Document& opened = h.states[static_cast<size_t>(h.index)].doc;
    const auto back = opened.fromOpened ? Homography{*opened.fromOpened}.inverted() : std::nullopt;
    Document::OpenedSize was = opened.openedSize;
    const bool turned = back && std::abs((*opened.fromOpened)[1]) > std::abs((*opened.fromOpened)[0]); // ses axes ont changé de sens
    const auto state = [&back, was, turned](StoredState& from) {
        if (from.doc.fromOpened) {
            from.doc.fromOpened = back ? std::optional((Homography{*from.doc.fromOpened} * *back).m) : std::nullopt;
            Document::OpenedSize& size = from.doc.openedSize;
            size.x /= was.x, size.y /= was.y;
            if (turned) std::swap(size.x, size.y);
        }
        State s = capture(from.doc);
        s.label = std::move(from.label);
        s.id = from.id;
        s.change = static_cast<Change>(from.change);
        s.origin = from.origin;
        s.visibility = std::move(from.visibility);
        s.symmetryLayer = from.symmetryLayer;
        return s;
    };
    std::vector<State> states;
    uint64_t last = 0, lastBranch = h.branch, lastSnapshot = 0;
    for (size_t i = 0; i < h.states.size(); ++i) {
        last = std::max(last, h.states[i].id);
        if (static_cast<int>(i) != h.index) {
            states.push_back(state(h.states[i]));
            continue;
        }
        // L'état courant est le document tel qu'il s'est ouvert
        StoredState& from = h.states[i];
        State now = std::move(states_.front());
        now.label = std::move(from.label);
        now.id = from.id;
        now.change = static_cast<Change>(from.change);
        now.origin = from.origin;
        now.visibility = std::move(from.visibility);
        states.push_back(std::move(now));
    }
    states_ = std::move(states);
    index_ = h.index;
    for (StoredBranch& b : h.branches) {
        Branch& to = branches_.emplace_back(Branch{b.id, std::move(b.name), b.fork, b.at, {}});
        for (StoredState& s : b.states) last = std::max(last, s.id), to.states.push_back(state(s));
        lastBranch = std::max(lastBranch, b.id);
    }
    branch_ = h.branch;
    branchName_ = std::move(h.branchName);
    nextBranch_ = lastBranch + 1;
    nextId_ = last + 1;
    snapshots_.clear();
    for (StoredSnapshot& s : h.snapshots) {
        lastSnapshot = std::max(lastSnapshot, s.id);
        snapshots_.push_back({s.id, std::move(s.name), state(s.state)});
    }
    nextSnapshot_ = lastSnapshot + 1;
    openSnapshot_ = h.openSnapshot;
    sourceState_ = h.sourceState;
    sourceSnapshot_ = h.sourceSnapshot;
    keptSource_ = h.keptSource;
    stored_ = true;
    spilled_ = spilled_ || h.spilled;
    // Le fichier ne garde pas les repères : les états de même taille et de même règle sont du même. D'une version qui ne
    // gardait pas la règle des états, la taille seule compte
    {
        struct Frame {
            int width, height;
            std::optional<Document::RulerLine> ruler;
            uint64_t id;
        };
        const State* now = &states_[static_cast<size_t>(index_)];
        bool known = !now->ruler;
        eachState([&](State& s) { known = known || (&s != now && s.ruler); });
        std::vector<Frame> frames{{now->width, now->height, now->ruler, now->rulerFrame}};
        eachState([&](State& s) {
            const auto same = std::ranges::find_if(frames, [&](const Frame& f) { return f.width == s.width && f.height == s.height && (!known || f.ruler == s.ruler); });
            if (same != frames.end()) {
                s.rulerFrame = same->id;
                s.ruler = same->ruler;
                return;
            }
            Document frame(1, 1);
            frame.newRulerFrame();
            s.rulerFrame = frame.rulerFrame;
            frames.push_back({s.width, s.height, s.ruler, s.rulerFrame});
        });
    }
    kept_.clear();
    restartColdTiles();
    trim();
    return true;
}

void History::purgeStored(const Document& doc)
{
    if (index_ < 0) return;
    cleared_.reset();
    held_.reset();
    stepAnchor_.reset();
    stepReturn_.reset();
    State keep = std::move(states_[static_cast<size_t>(index_)]);
    keep.visibility.clear();
    keep.origin.reset();
    states_.clear();
    states_.push_back(std::move(keep));
    index_ = 0;
    branches_.clear();
    branch_ = 1;
    nextBranch_ = 2;
    branchName_.clear();
    // L'instantané d'ouverture montre désormais le document ; les autres portaient d'anciens contenus
    std::erase_if(snapshots_, [this](const Snapshot& s) { return !openSnapshot_ || s.id != *openSnapshot_; });
    setSnapshot(doc);
    sourceState_.reset();
    sourceSnapshot_.reset();
    keptSource_.reset();
    kept_.clear();
    restartColdTiles();
}

// ---------------------------------------------------------------- fichier d'échange

const TileBuffer* History::bufferOf(const State& s, uint64_t layer, int part)
{
    if (part == 2) return layer < s.channels.size() ? &s.channels[static_cast<size_t>(layer)].plane.pixels : nullptr;
    for (const Layer& l : s.layers)
        if (l.uid == layer) return part == 0 ? &l.pixels : l.mask ? &l.mask->pixels : nullptr;
    return nullptr;
}

std::vector<const History::State*> History::otherStates() const
{
    std::vector<const State*> out;
    if (cleared_) {
        for (const State& s : cleared_->states) out.push_back(&s);
        for (const Branch& b : cleared_->branches)
            for (const State& s : b.states) out.push_back(&s);
    }
    for (const Branch& b : branches_)
        for (const State& s : b.states) out.push_back(&s);
    for (const Snapshot& s : snapshots_) out.push_back(&s.state);
    for (int far = std::max(index_, count() - 1 - index_); far > 0; --far)
        for (const int i : {index_ - far, index_ + far})
            if (i >= 0 && i < count()) out.push_back(&states_[static_cast<size_t>(i)]);
    if (held_) out.push_back(&*held_);
    return out;
}

void History::forgetKept()
{
    std::erase_if(kept_, [](const auto& k) { return k.second.tile.use_count() == 1; });
}

bool History::coldTiles(size_t bytes, std::chrono::microseconds most, std::vector<ColdTile>& out)
{
    const auto end = std::chrono::steady_clock::now() + most;
    if (index_ < 0 || index_ >= count()) return true;
    if (scan_.layersDone) {
        size_t got = 0;
        return sharedTiles(bytes, got, end, out);
    }
    if (scan_.state == 0 && scan_.buffer == 0 && scan_.tile == 0) {
        forgetKept();
        census_.reset();
    }
    const State& current = states_[static_cast<size_t>(index_)];
    const std::vector<const State*> others = otherStates();
    size_t got = 0;
    unsigned steps = 0;
    std::vector<const TileBuffer*> same; // le même tampon dans chaque autre état
    for (; scan_.state < others.size(); ++scan_.state, scan_.buffer = scan_.tile = 0) {
        const State& s = *others[scan_.state];
        const size_t planes = s.layers.size() * 2;
        for (; scan_.buffer < planes + s.channels.size(); ++scan_.buffer, scan_.tile = 0) {
            if ((++steps & 63) == 0 && std::chrono::steady_clock::now() >= end) return false;
            const int part = scan_.buffer >= planes ? 2 : static_cast<int>(scan_.buffer % 2);
            const uint64_t id = part == 2 ? scan_.buffer - planes : s.layers[scan_.buffer / 2].uid;
            const TileBuffer* const buffer = bufferOf(s, id, part);
            if (!buffer || buffer->tiles().empty()) continue;
            // Une révision égale : les mêmes tuiles. Le courant les tient, ou un état plus proche les donnera à son tour
            const TileBuffer* const now = bufferOf(current, id, part);
            if (now && now->revision() == buffer->revision()) continue;
            same.assign(others.size(), nullptr);
            bool nearer = false;
            for (size_t i = 0; i < others.size() && !nearer; ++i) {
                same[i] = bufferOf(*others[i], id, part);
                nearer = i > scan_.state && same[i] && same[i]->revision() == buffer->revision();
            }
            if (nearer) continue;
            auto it = buffer->tiles().begin();
            const auto last = buffer->tiles().end();
            for (size_t i = 0; i < scan_.tile && it != last; ++i) ++it;
            for (; it != last; ++it, ++scan_.tile) {
                if ((++steps & 63) == 0 && std::chrono::steady_clock::now() >= end) return false;
                const std::shared_ptr<Tile>& t = it->second;
                const int tx = tileKeyX(it->first), ty = tileKeyY(it->first);
                if (t->away || (now && now->tile(tx, ty) == t.get())) continue;
                long held = kept_.contains(t.get()) ? 1 : 0;
                bool later = false;
                for (size_t i = 0; i < others.size() && !later; ++i)
                    if (same[i] && same[i]->tile(tx, ty) == t.get()) {
                        ++held;
                        later = i > scan_.state;
                    }
                if (later || t.use_count() != held || !ownsPixels(*t)) continue;
                out.push_back({.tile = t, .layer = id, .part = part, .key = it->first});
                if ((got += tileBytes(*t)) >= bytes) {
                    ++scan_.tile;
                    return false;
                }
            }
        }
    }
    scan_.layersDone = true;
    return sharedTiles(bytes, got, end, out);
}

bool History::Census::holds() const
{
    const bool same = std::ranges::all_of(holders, [](const Holder& h) { return h.open || h.uses() == h.refs; });
    std::atomic_thread_fence(std::memory_order_acquire); // un autre fil a pu lire ce qu'ils contiennent avant de les rendre
    return same;
}

void History::beginCensus()
{
    census_.emplace();
    Census& c = *census_;
    c.stamp = Stamp::now;
    c.index = index_;
    std::unordered_map<const void*, size_t> known;
    std::unordered_set<uint64_t> revisions; // des tampons de l'état courant : leurs tuiles servent, inutile de les compter
    const auto visit = [&](const auto& self, const std::vector<Layer>& layers, const std::vector<AlphaChannel>& channels, size_t inside, bool current) -> void {
        const auto buffer = [&](const TileBuffer& b, size_t holder) {
            if (b.tiles().empty()) return;
            if (current) revisions.insert(b.revision());
            else if (!revisions.contains(b.revision())) c.items.push_back({.buffer = &b, .holder = holder});
        };
        // Rend son rang la première fois, rien ensuite
        const auto hold = [&](Census::Holder h, const void* id, size_t by) -> std::optional<size_t> {
            const auto [it, fresh] = known.emplace(id, c.holders.size());
            if (fresh) c.holders.push_back(std::move(h));
            ++c.holders[it->second].refs;
            if (by != SIZE_MAX) c.holders[by].inside.push_back(it->second);
            return fresh ? std::optional(it->second) : std::nullopt;
        };
        for (const Layer& l : layers) {
            buffer(l.pixels, inside);
            if (l.mask) l.mask->each([&](const LayerMask& m) { buffer(m.pixels, inside); });
            if (!l.smart) continue;
            if (current) {
                if (!known.emplace(l.smart.get(), 0).second) continue;
                if (l.smart->filterMask) buffer(l.smart->filterMask->pixels, inside);
                if (l.smart->contents && known.emplace(l.smart->contents.get(), 0).second) self(self, l.smart->contents->layers(), l.smart->contents->channels, inside, true);
                continue;
            }
            const auto smart = hold({.smart = &l.smart}, l.smart.get(), inside);
            if (!smart) continue;
            if (l.smart->filterMask) buffer(l.smart->filterMask->pixels, *smart);
            if (!l.smart->contents) continue;
            if (const auto contents = hold({.contents = &l.smart->contents}, l.smart->contents.get(), *smart))
                self(self, l.smart->contents->layers(), l.smart->contents->channels, *contents, false);
        }
        for (const AlphaChannel& a : channels) buffer(a.plane.pixels, inside);
    };
    const State& current = states_[static_cast<size_t>(index_)];
    visit(visit, current.layers, current.channels, SIZE_MAX, true);
    known.clear(); // un objet de l'état courant sera compté une fois de moins qu'il n'est tenu : il restera
    const std::vector<const State*> others = otherStates();
    for (auto s = others.rbegin(); s != others.rend(); ++s) {
        visit(visit, (*s)->layers, (*s)->channels, SIZE_MAX, false);
        if (!(*s)->selection.empty()) c.items.push_back({.mask = &(*s)->selection});
    }
    // Ce que contient un objet tenu ailleurs l'est aussi
    std::vector<size_t> open;
    for (size_t i = 0; i < c.holders.size(); ++i)
        if (c.holders[i].uses() != c.holders[i].refs) c.holders[i].open = true, open.push_back(i);
    while (!open.empty()) {
        const size_t i = open.back();
        open.pop_back();
        for (const size_t k : c.holders[i].inside)
            if (!std::exchange(c.holders[k].open, true)) open.push_back(k);
    }
    std::erase_if(c.items, [&](const Census::Item& i) { return i.holder != SIZE_MAX && c.holders[i.holder].open; });
    std::vector<const Document*> cold;
    for (const Census::Holder& h : c.holders)
        if (h.contents && !h.open) cold.push_back(h.contents->get());
    if (!cold.empty()) unused_ = forgetSmartContents(cold);
}

bool History::sharedTiles(size_t bytes, size_t& got, std::chrono::steady_clock::time_point end, std::vector<ColdTile>& out)
{
    if (!census_ || !stands(*census_)) {
        beginCensus();
        return false; // la suite au prochain appel, les images inutiles libérées
    }
    Census& c = *census_;
    unsigned steps = 0;
    const auto late = [&] { return (++steps & 63) == 0 && std::chrono::steady_clock::now() >= end; };
    const auto add = [&c](const void* id, const std::shared_ptr<Tile>* tile, const std::shared_ptr<MaskTile>* mask) {
        const auto [it, fresh] = c.row.emplace(id, c.counts.size());
        if (fresh) c.counts.push_back({tile, mask, 0});
        ++c.counts[it->second].refs;
    };
    for (; c.item < c.items.size(); ++c.item, c.slot = 0, c.within = false) {
        const Census::Item& item = c.items[c.item];
        if (item.mask) {
            const auto& tiles = item.mask->tiles();
            for (; c.slot < tiles.size(); ++c.slot) {
                if (late()) return false;
                if (const auto& t = tiles[c.slot]; t && !t->away) add(t.get(), nullptr, &t);
            }
            continue;
        }
        if (!std::exchange(c.within, true)) c.at = item.buffer->tiles().begin();
        for (; c.at != item.buffer->tiles().end(); ++c.at) {
            if (late()) return false;
            if (const auto& t = c.at->second; !t->away) add(t.get(), &t, nullptr);
        }
    }
    // Les plus éloignées du courant sont les dernières comptées
    for (; !c.counts.empty(); c.counts.pop_back()) {
        if (late()) return false;
        const Census::Count& n = c.counts.back();
        const auto take = [&](const auto& t) {
            if (t->away || t.use_count() != n.refs + (kept_.contains(t.get()) ? 1 : 0)) return false;
            if constexpr (std::is_same_v<std::decay_t<decltype(*t)>, Tile>) {
                if (!ownsPixels(*t)) return false;
                out.push_back({.tile = t, .part = 3, .refs = n.refs});
            } else {
                std::atomic_thread_fence(std::memory_order_acquire);
                out.push_back({.tile = {}, .mask = t, .part = 3, .refs = n.refs});
            }
            got += tileBytes(*t);
            return true;
        };
        if ((n.tile ? take(*n.tile) : take(*n.mask)) && got >= bytes) {
            c.counts.pop_back();
            return false;
        }
    }
    // Le compte sert encore à putAway ; restartColdTiles ou un état changé l'oublie
    scan_ = {};
    c.row.clear();
    return true;
}

std::shared_ptr<const SpilledTile> History::keptPlace(const ColdTile& t) const
{
    const auto it = kept_.find(t.id());
    return it == kept_.end() ? nullptr : it->second.place;
}

size_t History::putAway(std::span<const ColdTile> tiles, std::span<const std::shared_ptr<const SpilledTile>> places, LoosePixels& out)
{
    if (index_ < 0 || index_ >= count()) return 0;
    const std::vector<const State*> others = otherStates();
    std::vector<const TileBuffer*> same;
    const TileBuffer* now = nullptr;
    std::optional<std::pair<uint64_t, int>> at;
    size_t bytes = 0;
    const bool counted = census_ && stands(*census_);
    const auto take = [&](const auto& t, size_t k) {
        bytes += tileBytes(*t);
        takePixels(*t, places[k], out);
        kept_.erase(t.get());
        spilled_ = true;
    };
    for (size_t k = 0; k < tiles.size() && k < places.size(); ++k) {
        const ColdTile& c = tiles[k];
        if (c.part == 3) {
            // Nos références n'ont pas changé depuis le compte : une seule de plus est celle de l'écriture
            const long most = c.refs + 1 + (kept_.contains(c.id()) ? 1 : 0);
            if (!counted || !places[k]) continue;
            if (c.tile && !c.tile->away && c.tile.use_count() == most && ownsPixels(*c.tile)) take(c.tile, k);
            if (c.mask && !c.mask->away && c.mask.use_count() == most) {
                std::atomic_thread_fence(std::memory_order_acquire);
                take(c.mask, k);
            }
            continue;
        }
        if (!places[k] || !c.tile || c.tile->away) continue;
        if (at != std::pair(c.layer, c.part)) {
            at = std::pair(c.layer, c.part);
            now = bufferOf(states_[static_cast<size_t>(index_)], c.layer, c.part);
            same.clear();
            for (const State* s : others)
                if (const TileBuffer* b = bufferOf(*s, c.layer, c.part)) same.push_back(b);
        }
        const int tx = tileKeyX(c.key), ty = tileKeyY(c.key);
        if (now && now->tile(tx, ty) == c.tile.get()) continue;
        const long in = std::count_if(same.begin(), same.end(), [&](const TileBuffer* b) { return b->tile(tx, ty) == c.tile.get(); });
        // Une seule référence de plus que les nôtres, et la tuile sert ailleurs
        if (in == 0 || c.tile.use_count() != in + 1 + (kept_.contains(c.tile.get()) ? 1 : 0) || !ownsPixels(*c.tile)) continue;
        take(c.tile, k);
    }
    return bytes;
}

// Les tuiles parties d'un état, une fois chacune, jusque dans le contenu de ses objets dynamiques
struct History::AwayTiles {
    struct One {
        Tile* tile = nullptr;
        MaskTile* mask = nullptr;
        std::shared_ptr<const void> owner;
        std::shared_ptr<const SpilledTile> place;
    };
    std::vector<One> list;
    std::unordered_set<const void*> seen;

    void add(const TileBuffer& b)
    {
        for (const auto& [key, t] : b.tiles())
            if (t->away && seen.insert(t.get()).second) list.push_back({t.get(), nullptr, t, t->away});
    }
    void add(const Mask& m)
    {
        for (const auto& t : m.tiles())
            if (t && t->away && seen.insert(t.get()).second) list.push_back({nullptr, t.get(), t, t->away});
    }
    void add(const std::vector<Layer>& layers, const std::vector<AlphaChannel>& channels)
    {
        for (const Layer& l : layers) {
            add(l.pixels);
            if (l.mask) l.mask->each([&](const LayerMask& m) { add(m.pixels); });
            if (hasDepthLink(l) && seen.insert(l.filterLayer->depth.get()).second) {
                add(l.filterLayer->depth->values.pixels);
                if (l.filterLayer->depth->seen) l.filterLayer->depth->seen->each([&](const LayerMask& m) { add(m.pixels); });
            }
            if (!l.smart || !seen.insert(l.smart.get()).second) continue;
            if (l.smart->filterMask) add(l.smart->filterMask->pixels);
            if (l.smart->contents && seen.insert(l.smart->contents.get()).second) add(l.smart->contents->layers(), l.smart->contents->channels);
        }
        for (const AlphaChannel& c : channels) add(c.plane.pixels);
    }
};

bool History::fetch(const AwayTiles& away) const
{
    if (away.list.empty()) return true;
    std::atomic<bool> all = true;
    parallelFor(away.list.size(), [&](size_t i) {
        const auto& one = away.list[i];
        if (!(one.tile ? fetchPixels(*one.tile) : fetchPixels(*one.mask))) all = false;
    });
    for (const auto& one : away.list)
        if (!(one.tile ? one.tile->away : one.mask->away)) kept_.insert_or_assign(one.owner.get(), Kept{one.owner, one.place});
    if (!all) unreadable_ = true;
    return all;
}

bool History::load(const Plane& plane) const
{
    if (!spilled_) return true;
    AwayTiles away;
    away.add(plane.pixels);
    return fetch(away);
}

bool History::load(const State& s) const
{
    if (!spilled_) return true;
    AwayTiles away;
    away.add(s.layers, s.channels);
    away.add(s.selection);
    return fetch(away);
}

std::optional<Rect> paintedArea(const Document& a, const Document& b)
{
    if (a.width() != b.width() || a.height() != b.height() || a.layerCount() != b.layerCount() || a.color != b.color ||
        a.light.angle != b.light.angle || a.light.altitude != b.light.altitude || a.colorShown != b.colorShown || a.timeline || b.timeline ||
        a.channels.size() != b.channels.size())
        return std::nullopt;
    for (size_t i = 0; i < a.channels.size(); ++i) {
        const AlphaChannel &p = a.channels[i], &q = b.channels[i];
        if (p.visible != q.visible || p.quickMask != q.quickMask || p.spot != q.spot || p.selectedAreas != q.selectedAreas || p.color != q.color ||
            p.opacity != q.opacity || p.plane.x != q.plane.x || p.plane.y != q.plane.y || p.plane.pixels.fillValue() != q.plane.pixels.fillValue() ||
            !p.plane.pixels.sameTiles(q.plane.pixels))
            return std::nullopt;
    }
    Rect area;
    const auto add = [&area](const Plane& p, const Plane& q) {
        if (p.x != q.x || p.y != q.y || p.pixels.fillValue() != q.pixels.fillValue()) return false;
        const auto missing = [&](const TileBuffer& from, const TileBuffer& in) {
            for (const auto& [key, tile] : from.tiles())
                if (in.tile(tileKeyX(key), tileKeyY(key)) != tile.get()) area = area.united(Rect{tileKeyX(key) * kTile, tileKeyY(key) * kTile, kTile, kTile}.translated(p.x, p.y));
        };
        missing(p.pixels, q.pixels);
        missing(q.pixels, p.pixels);
        return true;
    };
    for (int i = 0; i < a.layerCount(); ++i) {
        const Layer &p = a.layer(i), &q = b.layer(i);
        if (!sameLayerSettings(p, q) || !add(p, q) || p.mask.has_value() != q.mask.has_value()) return std::nullopt;
        if (!p.mask) continue;
        if (p.mask->count() != q.mask->count()) return std::nullopt;
        for (int k = 0; k < p.mask->count(); ++k) {
            const LayerMask &m = p.mask->at(k), &n = q.mask->at(k);
            if (m.enabled != n.enabled || m.linked != n.linked || m.density != n.density || m.feather != n.feather || m.inverted != n.inverted || m.op != n.op ||
                !add(m, n))
                return std::nullopt;
            // Densité et contour progressif : le masque s'étend au-delà des tuiles peintes
            if (m.feather > 0 && !m.pixels.sameTiles(n.pixels)) return std::nullopt;
        }
    }
    return area.intersected(b.bounds());
}

bool sameButSelection(const Document& a, const Document& b)
{
    if (!paintedArea(a, b)) return false; // les réglages des calques, les couches et le mode
    for (int i = 0; i < a.layerCount(); ++i) {
        const Layer &p = a.layer(i), &q = b.layer(i);
        if (!p.pixels.sameTiles(q.pixels) || p.video != q.video) return false;
        for (int k = 0; p.mask && k < p.mask->count(); ++k) {
            const LayerMask &m = p.mask->at(k), &n = q.mask->at(k);
            if (!m.pixels.sameTiles(n.pixels) || m.id != n.id || m.name != n.name || m.dynamic != n.dynamic) return false;
        }
    }
    for (size_t i = 0; i < a.channels.size(); ++i)
        if (a.channels[i].name != b.channels[i].name) return false;
    return a.resolution == b.resolution && a.pixelAspect == b.pixelAspect && a.scale == b.scale && a.notes == b.notes && a.paths == b.paths &&
           a.symmetryLayer == b.symmetryLayer && a.countGroups == b.countGroups && a.samplers == b.samplers && a.slices == b.slices && a.guides == b.guides &&
           a.comps == b.comps && a.textStyles == b.textStyles && a.variables == b.variables && a.info == b.info && a.xmp == b.xmp;
}

bool History::onlySelectionChanged(const Document& doc) const
{
    if (index_ < 0) return false;
    Document was = doc;
    apply(states_[static_cast<size_t>(index_)], was);
    return sameButSelection(was, doc);
}

} // namespace img

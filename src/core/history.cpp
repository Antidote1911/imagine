#include "history.h"

#include <algorithm>
#include <utility>

namespace img {

namespace {

// L'œil des couches n'est pas dans l'historique (affichage seulement) : il reste comme il est
void restoreChannels(Document& doc, const std::vector<AlphaChannel>& saved)
{
    std::vector<bool> shown;
    for (const AlphaChannel& c : doc.channels) shown.push_back(c.visible);
    doc.channels = saved;
    for (size_t k = 0; k < doc.channels.size(); ++k) doc.channels[k].visible = k < shown.size() && shown[k];
}

} // namespace

void History::reset(const Document& doc, std::string label)
{
    states_.clear();
    index_ = -1;
    push(doc, std::move(label));
    snapshot_ = states_.front();
}

void History::setSnapshot(const Document& doc)
{
    History other;
    other.reset(doc, snapshot_.label);
    snapshot_ = std::move(other.snapshot_);
}

const Layer* History::snapshotLayer(uint64_t uid) const
{
    for (const Layer& l : snapshot_.layers)
        if (l.uid == uid) return &l;
    return nullptr;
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

void History::push(const Document& doc, std::string label)
{
    states_.resize(static_cast<size_t>(index_ + 1));
    states_.push_back({std::move(label), doc.layers(), doc.activeOrNone(), doc.selection(), doc.width(), doc.height(), doc.countGroups, doc.activeCountGroup, doc.notes, doc.paths, doc.activePath, doc.slices, doc.guides, doc.light, doc.channels, doc.resolution, doc.scale, doc.comps, doc.textStyles, doc.color, doc.variables});
    for (Layer& l : states_.back().layers) doc.tagged(l); // relus tels quels : les formes d'historique y prennent les valeurs exactes
    index_ = count() - 1;
    trim();
}

void History::amend(const Document& doc)
{
    if (index_ < 0 || index_ >= count()) return;
    std::string label = std::move(states_[static_cast<size_t>(index_)].label);
    --index_; // push() repart de l'état d'avant et remplace celui-ci (les états rétablissables partent)
    push(doc, std::move(label));
}

void History::setLimit(int n)
{
    limit_ = std::max(n, 1);
    trim();
}

bool History::purgeUndo()
{
    if (index_ <= 0) return false;
    states_.erase(states_.begin() + index_ + 1, states_.end());
    states_.erase(states_.begin() + index_ - 1);
    --index_;
    return true;
}

bool History::dropFrom(int index, Document& doc)
{
    if (index <= 0 || index >= count()) return false;
    if (index_ >= index && !jumpTo(index - 1, doc)) return false;
    states_.erase(states_.begin() + index, states_.end());
    return true;
}

bool History::purgeAll()
{
    if (count() <= 1) return false;
    State keep = std::move(states_[static_cast<size_t>(index_)]);
    states_.clear();
    states_.push_back(std::move(keep));
    index_ = 0;
    return true;
}

void History::trim()
{
    // Les plus anciens partent d'abord ; l'état courant reste toujours
    const int extra = std::min(count() - limit_, index_);
    if (extra <= 0) return;
    states_.erase(states_.begin(), states_.begin() + extra);
    index_ -= extra;
}

void History::revert(Document& doc) const
{
    if (index_ < 0 || index_ >= count()) return;
    const State& s = states_[static_cast<size_t>(index_)];
    if (s.width != doc.width() || s.height != doc.height()) doc.setSize(s.width, s.height);
    doc.restore(s.layers, s.active, s.selection);
    doc.countGroups = s.counts;
    doc.activeCountGroup = s.activeCount;
    doc.notes = s.notes;
    doc.paths = s.paths;
    doc.activePath = s.activePath;
    doc.slices = s.slices;
    doc.guides = s.guides;
    doc.light = s.light;
    doc.resolution = s.resolution;
    doc.scale = s.scale;
    doc.comps = s.comps;
    doc.textStyles = s.textStyles;
    doc.variables = s.variables;
    doc.color = s.color;
    restoreChannels(doc, s.channels);
}

bool History::jumpTo(int index, Document& doc)
{
    if (index < 0 || index >= count() || index == index_) return false;
    index_ = index;
    const State& s = states_[static_cast<size_t>(index)];
    if (s.width != doc.width() || s.height != doc.height()) doc.setSize(s.width, s.height);
    doc.restore(s.layers, s.active, s.selection);
    doc.countGroups = s.counts;
    doc.activeCountGroup = s.activeCount;
    doc.notes = s.notes;
    doc.paths = s.paths;
    doc.activePath = s.activePath;
    doc.slices = s.slices;
    doc.guides = s.guides;
    doc.light = s.light;
    doc.resolution = s.resolution;
    doc.scale = s.scale;
    doc.comps = s.comps;
    doc.textStyles = s.textStyles;
    doc.variables = s.variables;
    doc.color = s.color;
    restoreChannels(doc, s.channels);
    return true;
}

} // namespace img

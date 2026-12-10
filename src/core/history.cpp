#include "history.h"

#include <algorithm>
#include <utility>

namespace img {

void History::reset(const Document& doc, std::string label)
{
    states_.clear();
    index_ = -1;
    push(doc, std::move(label));
}

void History::push(const Document& doc, std::string label)
{
    states_.resize(static_cast<size_t>(index_ + 1));
    states_.push_back({std::move(label), doc.layers(), doc.active(), doc.selection(), doc.width(), doc.height()});
    index_ = count() - 1;
    trim();
}

void History::setLimit(int n)
{
    limit_ = std::max(n, 1);
    trim();
}

void History::trim()
{
    // Les plus anciens partent d'abord ; l'état courant reste toujours
    const int extra = std::min(count() - limit_, index_);
    if (extra <= 0) return;
    states_.erase(states_.begin(), states_.begin() + extra);
    index_ -= extra;
}

bool History::jumpTo(int index, Document& doc)
{
    if (index < 0 || index >= count() || index == index_) return false;
    index_ = index;
    const State& s = states_[static_cast<size_t>(index)];
    if (s.width != doc.width() || s.height != doc.height()) doc.setSize(s.width, s.height);
    doc.restore(s.layers, s.active, s.selection);
    return true;
}

} // namespace img

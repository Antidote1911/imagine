#include "history.h"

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
    states_.push_back({std::move(label), doc.layers(), doc.active()});
    if (states_.size() > kMaxStates) states_.erase(states_.begin());
    index_ = count() - 1;
}

bool History::jumpTo(int index, Document& doc)
{
    if (index < 0 || index >= count() || index == index_) return false;
    index_ = index;
    const State& s = states_[static_cast<size_t>(index)];
    doc.restore(s.layers, s.active);
    return true;
}

} // namespace img

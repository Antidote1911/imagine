// Historique d'annulation : chaque état garde la pile de calques (tuiles partagées, donc peu coûteux).
#pragma once

#include "document.h"

#include <string>
#include <vector>

namespace img {

class History {
public:
    static constexpr size_t kMaxStates = 100;

    // Vide l'historique et pose l'état initial.
    void reset(const Document& doc, std::string label);
    // Enregistre l'état actuel après une modification ; les états rétablissables sont abandonnés.
    void push(const Document& doc, std::string label);

    bool canUndo() const { return index_ > 0; }
    bool canRedo() const { return index_ + 1 < count(); }
    bool undo(Document& doc) { return jumpTo(index_ - 1, doc); }
    bool redo(Document& doc) { return jumpTo(index_ + 1, doc); }
    bool jumpTo(int index, Document& doc);

    int index() const { return index_; }
    int count() const { return static_cast<int>(states_.size()); }
    const std::string& label(int i) const { return states_[static_cast<size_t>(i)].label; }

private:
    struct State {
        std::string label;
        std::vector<Layer> layers;
        int active = 0;
    };
    std::vector<State> states_;
    int index_ = -1;
};

} // namespace img

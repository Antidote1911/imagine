// Historique d'annulation : chaque état garde la taille du document, la pile de calques et la sélection (tuiles partagées, donc
// peu coûteux).
#pragma once

#include "document.h"

#include <string>
#include <vector>

namespace img {

class History {
public:
    // Nombre d'états gardés (Préférences › Performances › États d'historique ; 50 dans Photoshop)
    static inline int defaultLimit = 50;
    int limit() const { return limit_; }
    void setLimit(int n); // les états les plus anciens au-delà de la limite sont abandonnés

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
        Mask selection;
        int width = 0, height = 0;
    };
    void trim();

    std::vector<State> states_;
    int index_ = -1;
    int limit_ = defaultLimit;
};

} // namespace img

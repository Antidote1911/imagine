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
    // Remplace l'état courant par le document (même libellé) : une retouche qui fait partie de la même action
    void amend(const Document& doc);

    bool canUndo() const { return index_ > 0; }
    bool canRedo() const { return index_ + 1 < count(); }
    bool undo(Document& doc) { return jumpTo(index_ - 1, doc); }
    bool redo(Document& doc) { return jumpTo(index_ + 1, doc); }
    bool jumpTo(int index, Document& doc);
    // Edition › Purger (règles de PhotoCraft) : purgeUndo() oublie l'état d'avant le courant et les états
    // rétablissables (la dernière action ne s'annule plus) ; purgeAll() ne garde que l'état courant.
    // L'instantané d'ouverture reste.
    bool purgeUndo();
    bool purgeAll();
    // Panneau Historique › Supprimer (historique linéaire de Photoshop) : l'état index et tous ceux qui le suivent
    // disparaissent ; le document revient à l'état d'avant s'il était sur l'un d'eux
    bool dropFrom(int index, Document& doc);
    // Rend au document l'état courant (abandonne ce qui n'a pas été gardé)
    void revert(Document& doc) const;

    int index() const { return index_; }
    int count() const { return static_cast<int>(states_.size()); }
    const std::string& label(int i) const { return states_[static_cast<size_t>(i)].label; }

    // Instantané du document à l'ouverture (premier état, gardé même quand il sort de la liste) : source de la
    // Forme d'historique et de « Effacer de l'historique », comme l'instantané par défaut de Photoshop.
    // Renvoie le calque d'identifiant uid, ou nullptr ; width, height : taille du document de l'instantané.
    const Layer* snapshotLayer(uint64_t uid) const;
    const Layer* currentLayer(uint64_t uid) const; // le calque dans l'état courant de l'historique
    const Layer* layerAt(int index, uint64_t uid) const; // le calque dans l'état index
    const std::vector<Layer>* layersAt(int index) const;
    const std::vector<AlphaChannel>* channelsAt(int index) const;
    int widthAt(int index) const { return states_[static_cast<size_t>(index)].width; }
    int heightAt(int index) const { return states_[static_cast<size_t>(index)].height; }
    // Photomerge : l'instantané montre les calques avant leur fusion
    void setSnapshot(const Document& doc);
    int snapshotWidth() const { return snapshot_.width; }
    int snapshotHeight() const { return snapshot_.height; }
    PixelFormat snapshotFormat() const { return snapshot_.color.format; }

private:
    struct State {
        std::string label;
        std::vector<Layer> layers;
        int active = 0;
        Mask selection;
        int width = 0, height = 0;
        std::vector<CountGroup> counts;
        int activeCount = 0;
        std::vector<Note> notes;
        std::vector<NamedPath> paths;
        int activePath = -1;
        std::vector<Slice> slices;
        std::vector<Guide> guides;
        GlobalLight light;
        std::vector<AlphaChannel> channels;
        double resolution = 72.0;
        MeasurementScale scale;
        LayerComps comps;
        TextStyles textStyles;
        DocumentColor color;
        Variables variables;
    };
    void trim();

    std::vector<State> states_;
    State snapshot_;
    int index_ = -1;
    int limit_ = defaultLimit;
};

} // namespace img

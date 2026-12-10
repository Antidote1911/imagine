// Document : une pile de calques (index 0 = calque du bas) et le calque actif.
//
// Les groupes restent dans la pile plate, comme dans un PSD : un groupe est une entrée sans pixels dont les
// enfants sont les entrées juste en dessous, d'une profondeur de plus (Layer::depth). Un calque et ses
// descendants forment un bloc contigu [subtreeStart(i), i].
#pragma once

#include "layer.h"
#include "mask.h"

#include <cstddef>
#include <string>
#include <vector>

namespace img {

class Document {
public:
    Document() = default;
    Document(int width, int height) : w_(width), h_(height) {}

    int width() const { return w_; }
    int height() const { return h_; }
    Rect bounds() const { return {0, 0, w_, h_}; }
    // Change la taille de la zone de travail sans toucher aux calques ; la sélection est retirée.
    void setSize(int width, int height);

    const std::vector<Layer>& layers() const { return layers_; }
    Layer& layer(int i) { return layers_[static_cast<size_t>(i)]; }
    int layerCount() const { return static_cast<int>(layers_.size()); }
    int active() const { return active_; }
    void setActive(int i, bool keepSelection = false); // sans keepSelection, seul ce calque est sélectionné
    Layer* activeLayer() { return layers_.empty() ? nullptr : &layers_[static_cast<size_t>(active_)]; }

    // Nouveau calque transparent au-dessus du calque actif (en haut du groupe si c'est un groupe) ; il devient
    // actif. Renvoie son index.
    int addLayer(std::string name);
    int addGroup(std::string name);  // groupe vide, placé comme un nouveau calque
    bool removeLayer(int i);         // un groupe part avec son contenu ; refuse de vider la pile
    int duplicateLayer(int i);       // un groupe est copié avec son contenu ; renvoie l'index de la copie
    bool moveLayer(int from, int to); // ancienne forme (pile sans groupe) : le bloc de from arrive en to
    // Déplace le bloc du calque i : son bas arrive à l'index at (compté sans le bloc), son sommet à la
    // profondeur depth. Renvoie le nouvel index du calque, -1 si rien n'a changé ou si la pile serait invalide.
    int moveSubtree(int i, int at, int depth);
    // En avant (+1) ou en arrière (-1) d'un niveau parmi ses frères ; au bord d'un groupe, le calque en sort.
    bool stepLayer(int i, int delta);
    bool moveLayerToEdge(int i, bool top); // premier ou arrière-plan, dans son groupe
    bool canMergeDown(int i) const;  // le calque du dessous est un calque de pixels frère
    bool mergeDown(int i);           // fusionne le calque i dans le calque i - 1 ; un groupe devient un calque
    void flatten(std::string name); // un seul calque : l'arrière-plan, blanc là où l'image était transparente

    // Groupes
    bool isGroup(int i) const { return layers_[static_cast<size_t>(i)].group; }
    int depth(int i) const { return layers_[static_cast<size_t>(i)].depth; }
    int parentOf(int i) const;         // -1 : niveau supérieur
    int subtreeStart(int i) const;     // index le plus bas du bloc du calque i
    std::vector<int> childrenOf(int group) const; // enfants directs, du bas vers le haut ; -1 : niveau supérieur
    bool shown(int i) const;           // le calque et tous ses groupes sont visibles
    int groupLayers(int lo, int hi, std::string name); // regroupe les blocs frères [lo, hi] ; renvoie le groupe
    bool ungroup(int group);
    bool validTree() const; // imbrication des groupes, et arrière-plan seulement en bas de la pile
    bool hasBackground() const { return !layers_.empty() && layers_.front().background; }

    // Sélection de plusieurs calques (panneau Calques) ; le calque actif en fait toujours partie.
    bool isSelected(int i) const { return i == active_ || layers_[static_cast<size_t>(i)].selected; }
    void setLayerSelected(int i, bool on) { layers_[static_cast<size_t>(i)].selected = on; }
    std::vector<int> selectedLayers() const; // du bas vers le haut
    // Sommets des blocs sélectionnés, sans ceux qui sont dans un groupe déjà sélectionné ; du bas vers le haut.
    std::vector<int> selectedBlocks() const;
    // Rassemble les blocs sélectionnés sous le plus haut, à sa profondeur, et les met dans un nouveau groupe
    // (Calque › Associer les calques). Renvoie l'index du groupe, -1 en cas d'échec (pile inchangée).
    int groupSelected(std::string name);

    // Déplace un calque dans le document (ses pixels ne sont pas copiés).
    void moveLayerBy(int i, int dx, int dy); // le masque lié suit
    void moveMaskBy(int i, int dx, int dy);

    // Sélection : masque de la taille du document, vide s'il n'y a pas de sélection.
    const Mask& selection() const { return selection_; }
    bool hasSelection() const { return !selection_.empty(); }
    void setSelection(Mask mask);
    void clearSelection() { selection_ = Mask(); }

    // Un calque visible a-t-il des pixels dans le rectangle r ? (faux : l'image fusionnée y est transparente)
    bool hasContent(Rect r) const;
    // Image fusionnée du rectangle r (limité au document), écrite en RGBA prémultiplié dans out.
    void composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const;

    // Remplace toute la pile et la sélection (historique, lecture d'un fichier). repair : une imbrication
    // de groupes invalide est mise à plat (sinon elle est gardée, et validTree() la signale).
    void restore(std::vector<Layer> layers, int active, Mask selection = {}, bool repair = true);

private:
    void clearSelected();
    void compositeInto(int parent, Rect r, uint8_t* out, std::ptrdiff_t stride) const;

    int w_ = 0, h_ = 0;
    std::vector<Layer> layers_;
    int active_ = 0;
    Mask selection_;
};

} // namespace img

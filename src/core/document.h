// Document : une pile de calques (index 0 = calque du bas) et le calque actif.
#pragma once

#include "layer.h"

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

    const std::vector<Layer>& layers() const { return layers_; }
    Layer& layer(int i) { return layers_[static_cast<size_t>(i)]; }
    int layerCount() const { return static_cast<int>(layers_.size()); }
    int active() const { return active_; }
    void setActive(int i);
    Layer* activeLayer() { return layers_.empty() ? nullptr : &layers_[static_cast<size_t>(active_)]; }

    // Nouveau calque transparent au-dessus du calque actif ; il devient actif. Renvoie son index.
    int addLayer(std::string name);
    bool removeLayer(int i);      // refuse de supprimer le dernier calque
    int duplicateLayer(int i);    // renvoie l'index de la copie, placée au-dessus
    bool moveLayer(int from, int to);
    bool mergeDown(int i);        // fusionne le calque i dans le calque i - 1
    void flatten(std::string name);

    // Image fusionnée du rectangle r (limité au document), écrite en RGBA prémultiplié dans out.
    void composite(Rect r, uint8_t* out, std::ptrdiff_t stride) const;

    // Remplace toute la pile (historique).
    void restore(std::vector<Layer> layers, int active);

private:
    int w_ = 0, h_ = 0;
    std::vector<Layer> layers_;
    int active_ = 0;
};

} // namespace img

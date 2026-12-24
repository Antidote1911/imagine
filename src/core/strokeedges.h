// Position sous-pixellaire du bord lissé d'une forme pour l'effet Contour.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace img {

class StrokeEdges {
public:
    static constexpr float epsilon = 0.5f / 255.f;
    static constexpr int radius = 3; // portée de l'ajustement de la normale, à inclure dans la marge
    enum class Field { Inside, Outside, OutsideExact };

    StrokeEdges(std::span<const float> alpha, int w, int h);
    float coverage(size_t i) const { return coverage_.empty() ? 1.f : coverage_[i]; }
    bool hasPartial() const { return !coverage_.empty(); }
    bool hasSharp() const { return !edges_.empty(); }

    // Corrige la distance initiale au voisinage des pixels de bord. nearest donne le germe de
    // chaque distance, propagé par le chanfrein ou par la transformée euclidienne.
    void refine(Field field, float width, std::span<const uint32_t> nearest, std::span<float> distance) const;

private:
    struct Edge {
        size_t at;
        float nx, ny, offset;
        bool corner = false;
    };
    void fitNormals();
    const Edge* edge(size_t i) const { return !slot_.empty() && slot_[i] ? &edges_[slot_[i] - 1] : nullptr; }

    std::span<const float> alpha_;
    int w_, h_;
    std::vector<float> coverage_;
    std::vector<uint32_t> slot_;
    std::vector<Edge> edges_;
};

} // namespace img

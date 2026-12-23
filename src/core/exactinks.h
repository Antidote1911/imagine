// Encres CMJN (0 à 1) de couleurs qu'un PSD ou une conversion en CMJN donne en encres. PhotoCraft garde chaque couleur dans son
// modèle ; ici la couleur reste en RVB et ses encres l'accompagnent. Une autre couleur choisie ensuite n'en a plus.
#pragma once

#include <array>
#include <utility>
#include <vector>

namespace img {

class ExactInks {
public:
    using Rgb = std::array<float, 3>;
    using Cmyk = std::array<float, 4>;

    const Cmyk* find(const Rgb& c) const
    {
        for (const auto& [rgb, inks] : held_)
            if (rgb == c) return &inks;
        return nullptr;
    }
    // La couleur à garder pour ces encres : shown, écartée d'un rien quand d'autres encres se montrent pareilles (deux noirs)
    Rgb add(Rgb shown, const Cmyk& inks)
    {
        for (const Cmyk* k = find(shown); k; k = find(shown)) {
            if (*k == inks) return shown;
            shown[0] += shown[0] < 0.5f ? 1e-6f : -1e-6f;
        }
        held_.emplace_back(shown, inks);
        return shown;
    }
    const std::vector<std::pair<Rgb, Cmyk>>& all() const { return held_; }
    bool operator==(const ExactInks&) const = default;

private:
    std::vector<std::pair<Rgb, Cmyk>> held_;
};

} // namespace img

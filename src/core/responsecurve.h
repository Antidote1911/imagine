// Courbe de réponse d'un pilotage du pinceau (pression, inclinaison, molette, rotation, fondu) : de l'entrée 0..1 à la
// valeur 0..1. Croissante, sans dépassement (règles de PhotoCraft, crates/paint/src/curve.rs).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace img {

class ResponseCurve {
public:
    static constexpr size_t kMaxPoints = 16;
    ResponseCurve() = default; // la diagonale
    // Points (entrée, sortie), dans n'importe quel ordre. Moins de deux points utilisables : la diagonale
    explicit ResponseCurve(std::span<const std::pair<float, float>> points);
    bool linear() const { return n_ == 2 && xs_[0] == 0 && xs_[1] == 1 && ys_[0] == 0 && ys_[1] == 1; }
    float eval(float x) const;
    std::vector<std::pair<float, float>> points() const;
    bool operator==(const ResponseCurve&) const = default;

private:
    uint8_t n_ = 2;
    std::array<float, kMaxPoints> xs_{0, 1}, ys_{0, 1}, ms_{1, 1}; // ms_ : pentes
};

} // namespace img

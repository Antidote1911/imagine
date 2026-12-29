#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace img
{
// Les corrections que le fabricant écrit dans un DNG (OpcodeList1 à 3 ; DNG 1.7, chapitre 7) et que PhotoCraft applique
// au développement (opcodes.rs, #18717) : gains d'ombrage, polynômes et distorsion de l'objectif. Les autres sont ignorées.
struct DngArea {
    size_t top = 0, left = 0, bottom = 0, right = 0, plane = 0, planes = 0, rowPitch = 1, colPitch = 1;
    bool covers(size_t x, size_t y, size_t c) const
    {
        return c >= plane && c - plane < planes && y >= top && y < bottom && x >= left && x < right && (y - top) % rowPitch == 0 && (x - left) % colPitch == 0;
    }
};
struct DngGainMap {
    DngArea area;
    size_t pointsV = 0, pointsH = 0, mapPlanes = 0;
    std::array<double, 2> spacing{}, origin{}; // vertical, horizontal ; de 0 à 1 sur l'image
    std::vector<float> gains;
    float at(double v, double h, size_t plane) const;
};
struct DngPolynomial {
    DngArea area;
    std::vector<double> coefficients; // c0 à c8
    double at(double x) const;        // entrée et résultat ramenés de 0 à 1
};
struct DngWarp {
    std::vector<std::array<double, 6>> planes; // kr0 à kr3, kt0, kt1 ; un seul jeu vaut pour toutes les couches
    std::array<double, 2> center{};            // (0, 0) : premier pixel, (1, 1) : dernier
};
struct DngCorrections {
    std::vector<DngPolynomial> polynomials;
    std::vector<DngGainMap> gains;
    std::vector<DngWarp> warps;
    bool levels() const { return !polynomials.empty() || !gains.empty(); }
};
constexpr size_t kMaxDngWarps = 8;   // chacune rééchantillonne toute l'image
constexpr size_t kMaxDngLevels = 64; // polynômes, et autant de gains : chacun se lit à chaque pixel

// Ajoute les corrections d'une liste. La distorsion ne se lit que dans la troisième. Une opération mal formée est laissée ;
// une liste coupée garde celles d'avant.
void readDngOpcodes(std::span<const uint8_t> list, bool third, DngCorrections& out);

// Une ligne de couche c, de 0 à 1 (noir retiré, blanc à 1), sur une image de w × h : les polynômes puis les gains
float dngLevel(const DngCorrections& corrections, float value, size_t x, size_t y, size_t c, size_t w, size_t h);

// Redresse des pixels de quatre canaux, dont les colors premiers comptent ; faux si rien n'est à redresser
bool warpDng(const DngWarp& warp, std::vector<std::array<uint16_t, 4>>& pixels, size_t w, size_t h, size_t colors);
} // namespace img

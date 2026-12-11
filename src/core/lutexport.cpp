#include "lutexport.h"

#include "document.h"

#include <charconv>
#include <cmath>

namespace img {

std::vector<int> lutLayers(const Document& doc)
{
    std::vector<int> out;
    for (int i = 0; i < doc.layerCount(); ++i) {
        const Layer& l = doc.layer(i);
        if (l.visible && l.isAdjustment() && l.depth == 0) out.push_back(i);
    }
    return out;
}

std::vector<std::array<float, 3>> bakeLut(const Document& doc, int n)
{
    n = std::max(2, n);
    // La grille : colonne b·n + r, rangée g
    const int w = n * n, h = n;
    Document lattice(w, h);
    const int base = lattice.addLayer("Grille");
    std::vector<uint8_t> px(static_cast<size_t>(w) * h * 4);
    const auto level = [n](int i) { return static_cast<uint8_t>(std::lround(i * 255.0 / (n - 1))); };
    for (int g = 0; g < n; ++g)
        for (int b = 0; b < n; ++b)
            for (int r = 0; r < n; ++r) {
                uint8_t* p = &px[(static_cast<size_t>(g) * w + static_cast<size_t>(b) * n + r) * 4];
                p[0] = level(r);
                p[1] = level(g);
                p[2] = level(b);
                p[3] = 255;
            }
    lattice.layer(base).pixels.writeRect({0, 0, w, h}, px.data(), static_cast<std::ptrdiff_t>(w) * 4);
    for (int i : lutLayers(doc)) {
        Layer copy = doc.layer(i);
        copy.mask.reset(); // une table n'a pas de position : ni masque ni écrêtage
        copy.vmask.reset();
        copy.clipped = false;
        const int k = lattice.addLayer(copy.name);
        lattice.layer(k) = std::move(copy);
    }
    std::vector<uint8_t> out(px.size());
    lattice.composite(lattice.bounds(), out.data(), static_cast<std::ptrdiff_t>(w) * 4);
    std::vector<std::array<float, 3>> table;
    table.reserve(static_cast<size_t>(n) * n * n);
    for (int b = 0; b < n; ++b)
        for (int g = 0; g < n; ++g)
            for (int r = 0; r < n; ++r) {
                const uint8_t* p = &out[(static_cast<size_t>(g) * w + static_cast<size_t>(b) * n + r) * 4];
                table.push_back({p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f});
            }
    return table;
}

namespace {
std::string num(double v)
{
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 6);
    return std::string(buf, r.ptr);
}
std::string quoted(const std::string& s)
{
    std::string out;
    for (char c : s) out += (c == '"' || static_cast<unsigned char>(c) < 0x20) ? '\'' : c;
    return out;
}
} // namespace

std::string cubeText(const std::vector<std::array<float, 3>>& table, int n, const std::string& title, const std::string& copyright)
{
    std::string s = "TITLE \"" + quoted(title) + "\"\n# Créé avec Imagine\n";
    if (!copyright.empty()) s += "# Copyright " + quoted(copyright) + "\n";
    s += "LUT_3D_SIZE " + std::to_string(n) + "\nDOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n";
    for (const auto& c : table) s += num(c[0]) + " " + num(c[1]) + " " + num(c[2]) + "\n";
    return s;
}

} // namespace img

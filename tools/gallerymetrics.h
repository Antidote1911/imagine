#pragma once

// Mesures sur les PNG opaques RVB 8 bits du banc de la Galerie de filtres.
// Deux grains placés différemment peuvent avoir la même répartition de tons
// et la même structure, même si leurs pixels sont très éloignés.
#include <QImage>

#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace gallerymetrics {

inline constexpr std::array steps{1, 4, 16};
using Histogram = std::array<std::array<std::int64_t, 256>, 3>;
using Contrast = std::array<double, 4>;

struct Profile {
    QSize size;
    Histogram bins{};
    std::array<Contrast, steps.size()> contrast{};
};

inline Profile profile(const QImage& image)
{
    if (image.format() != QImage::Format_RGBA8888 || image.isNull())
        throw std::invalid_argument("Image RGBA 8 bits attendue");
    Profile result{image.size()};
    const int w = image.width(), h = image.height();
    for (int y = 0; y < h; ++y) {
        const auto* p = image.constScanLine(y);
        for (int x = 0; x < w; ++x, p += 4)
            for (int c = 0; c < 3; ++c) ++result.bins[c][p[c]];
    }
    // Ne jamais prolonger le bord pour ces mesures. Aucun couple n'est
    // disponible dans une direction si le pas dépasse la taille de l'image.
    const auto difference = [&](int dx, int dy) {
        const int nx = w - std::abs(dx), ny = h - dy;
        if (nx <= 0 || ny <= 0) return 0.0;
        double sum = 0;
        for (int y = 0; y < ny; ++y) {
            const auto* p = image.constScanLine(y) + (dx < 0 ? -4 * dx : 0);
            const auto* q = image.constScanLine(y + dy) + (dx > 0 ? 4 * dx : 0);
            for (int x = 0; x < nx; ++x, p += 4, q += 4)
                for (int c = 0; c < 3; ++c) sum += std::abs(p[c] - q[c]);
        }
        return sum / (3.0 * nx * ny);
    };
    for (size_t i = 0; i < steps.size(); ++i) {
        const int d = steps[i];
        result.contrast[i] = {difference(d, 0), difference(0, d), difference(d, d), difference(-d, d)};
    }
    return result;
}

// Distance de Wasserstein d'ordre 1 sur les trois histogrammes normalisés.
// Décaler tous les gris d'un niveau donne une distance de 1 sur 255.
inline double tones(const Profile& a, const Profile& b)
{
    if (a.size != b.size || a.size.isEmpty()) throw std::invalid_argument("Dimensions différentes ou vides");
    double total = 0;
    for (int c = 0; c < 3; ++c) {
        std::int64_t delta = 0;
        for (int j = 0; j < 256; ++j) {
            delta += a.bins[c][j] - b.bins[c][j];
            total += static_cast<double>(std::abs(delta));
        }
    }
    return total / (3.0 * a.size.width() * a.size.height());
}

struct Differences {
    double imagine = 0, photoshop = 0;
};

// Comparer chaque direction séparément avant de moyenner. Une rotation
// des traits peut laisser le contraste global de la texture inchangé.
inline Differences texture(const Profile& rendered, const Profile& a, const Profile& b, size_t scale)
{
    if (rendered.size != a.size || a.size != b.size || scale >= steps.size())
        throw std::invalid_argument("Dimensions ou échelle incorrectes");
    const bool across = a.size.width() > steps[scale], down = a.size.height() > steps[scale];
    const std::array valid{across, down, across && down, across && down};
    Differences sum;
    int count = 0;
    for (size_t i = 0; i < valid.size(); ++i) {
        if (!valid[i]) continue;
        const double v = rendered.contrast[scale][i], x = a.contrast[scale][i], y = b.contrast[scale][i];
        sum.imagine += (std::abs(v - x) + std::abs(v - y)) / 2;
        sum.photoshop += std::abs(x - y);
        ++count;
    }
    if (count == 0) throw std::invalid_argument("Pas supérieur aux dimensions de la mire");
    return {sum.imagine / count, sum.photoshop / count};
}

} // namespace gallerymetrics

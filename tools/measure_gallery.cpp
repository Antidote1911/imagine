// Compare les réglages initiaux d'Imagine à deux passages de photoshop_gallery.jsx.
// Les deux séries permettent de distinguer les motifs fixes des effets aléatoires.
#include "core/filtergallery.h"
#include "gallerymetrics.h"

#include <QDir>
#include <QImage>

#include <algorithm>
#include <cmath>
#include <optional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

struct Score {
    std::string key;
    double mean = 0, variation = 0;
    int peak = 0;
    size_t changed = 0;
    gallerymetrics::Differences histogram{};
    std::array<std::optional<gallerymetrics::Differences>, gallerymetrics::steps.size()> textures{};
};

QImage load(const QDir& dir, const std::string& key, QSize expected = {})
{
    const QString file = dir.filePath(QString::fromStdString(key + ".png"));
    const auto image = QImage(file).convertToFormat(QImage::Format_RGBA8888);
    if (image.isNull() || (expected.isValid() && image.size() != expected))
        throw std::runtime_error("PNG absent, illisible ou de dimensions incorrectes : " + file.toStdString());
    return image;
}

Score measure(const img::gallery::Filter& filter, const QImage& src, const QDir& first, const QDir& second, bool textures)
{
    const auto a = load(first, filter.key, src.size()), b = load(second, filter.key, src.size());
    const int w = src.width(), h = src.height();
    const auto effect = img::gallery::makeEffect(img::gallery::find(filter.key));
    img::FloatImage px(static_cast<size_t>(w) * h * 4);
    for (size_t i = 0; i < px.size(); ++i) px[i] = src.constBits()[i] / 255.f;
    img::gallery::apply({effect}, px, w, h, 0, 0, {0, 0, w, h});
    Score score{filter.key};
    QImage rendered;
    if (textures) rendered = src.copy();
    auto* out = rendered.bits();
    for (size_t i = 0; i < px.size(); i += 4) {
        if (src.constBits()[i + 3] != 255 || a.constBits()[i + 3] != 255 || b.constBits()[i + 3] != 255)
            throw std::runtime_error("La série doit être opaque : " + filter.key);
        bool changed = false;
        for (size_t k = i; k < i + 3; ++k) {
            if (!std::isfinite(px[k])) throw std::runtime_error("Valeur non finie : " + filter.key);
            const int v = static_cast<int>(std::lround(255 * std::clamp(px[k], 0.f, 1.f)));
            if (out) out[k] = static_cast<uchar>(v);
            const int u = a.constBits()[k], t = b.constBits()[k];
            score.mean += 0.5 * (std::abs(v - u) + std::abs(v - t));
            score.variation += std::abs(u - t);
            score.peak = std::max({score.peak, std::abs(v - u), std::abs(v - t)});
            changed |= u != t;
        }
        score.changed += changed;
    }
    score.mean /= 3.0 * w * h;
    score.variation /= 3.0 * w * h;
    if (textures) {
        const auto im = gallerymetrics::profile(rendered), left = gallerymetrics::profile(a), right = gallerymetrics::profile(b);
        score.histogram = {(tones(im, left) + tones(im, right)) / 2, tones(left, right)};
        for (size_t i = 0; i < gallerymetrics::steps.size(); ++i)
            if (std::max(w, h) > gallerymetrics::steps[i])
                score.textures[i] = texture(im, left, right, i);
    }
    return score;
}

} // namespace

int main(int argc, char** argv)
{
    const bool textures = argc > 1 && std::string(argv[1]) == "--textures";
    const int firstArg = textures ? 2 : 1;
    if (argc != firstArg + 2) {
        std::cerr << "Usage : measure_gallery [--textures] dossier_A dossier_B\n";
        return 2;
    }
    try {
        const QDir first(QString::fromLocal8Bit(argv[firstArg])), second(QString::fromLocal8Bit(argv[firstArg + 1]));
        if (first.canonicalPath() == second.canonicalPath()) throw std::runtime_error("Deux dossiers distincts sont nécessaires");
        const auto src = load(first, "original");
        if (src != load(second, "original")) throw std::runtime_error("Mires différentes");
        std::vector<Score> scores;
        for (const auto& filter : img::gallery::filters()) scores.push_back(measure(filter, src, first, second, textures));
        std::stable_sort(scores.begin(), scores.end(), [](const Score& a, const Score& b) {
            if ((a.changed == 0) != (b.changed == 0)) return a.changed == 0;
            return a.mean > b.mean;
        });
        std::cout << "filtre,ecart_moyen_Imagine,maximum,variation_Photoshop,pixels_variables";
        if (textures) {
            std::cout << ",ecart_histogrammes,variation_histogrammes";
            for (int step : gallerymetrics::steps)
                std::cout << ",ecart_texture_" << step << ",variation_texture_" << step;
        }
        std::cout << '\n';
        for (const auto& sc : scores) {
            std::cout << sc.key << ',' << sc.mean << ',' << sc.peak << ',' << sc.variation << ',' << sc.changed;
            if (textures) {
                std::cout << ',' << sc.histogram.imagine << ',' << sc.histogram.photoshop;
                for (const auto& d : sc.textures) {
                    if (d) std::cout << ',' << d->imagine << ',' << d->photoshop;
                    else std::cout << ",,";
                }
            }
            std::cout << '\n';
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

#include "toolcolor.h"

#include "core/color.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <utility>

namespace {

using Rgb = std::array<float, 3>;

Rgb coded(const QColor& c) { return {static_cast<float>(c.redF()), static_cast<float>(c.greenF()), static_cast<float>(c.blueF())}; }

// Les dernières couleurs posées, la plus récente devant (fil de l'interface)
std::deque<std::pair<Rgb, Rgb>>& known()
{
    static std::deque<std::pair<Rgb, Rgb>> colors;
    return colors;
}

const Rgb* exact(const Rgb& key)
{
    for (const auto& [color, light] : known())
        if (color == key) return &light;
    return nullptr;
}

} // namespace

QColor lightColor(const Rgb& light)
{
    Rgb v;
    for (size_t i = 0; i < 3; ++i) v[i] = std::clamp(img::linearToSrgb(light[i]), -65504.f, 65504.f); // la portée d'une QColor
    const QColor c = QColor::fromRgbF(v[0], v[1], v[2]);
    auto& colors = known();
    const Rgb key = coded(c);
    std::erase_if(colors, [&](const auto& e) { return e.first == key; });
    colors.emplace_front(key, light);
    if (colors.size() > 64) colors.pop_back();
    return c;
}

Rgb lightOf(const QColor& c)
{
    const Rgb key = coded(c);
    if (const Rgb* light = exact(key)) return *light;
    return {img::srgbToLinear(key[0]), img::srgbToLinear(key[1]), img::srgbToLinear(key[2])};
}

bool beyondWhite(const QColor& c)
{
    const Rgb v = coded(c);
    return std::any_of(v.begin(), v.end(), [](float x) { return x < 0 || x > 1; });
}

Rgb toolRgb(const QColor& c, bool light)
{
    Rgb v = coded(c);
    if (light) {
        if (const Rgb* own = exact(v); own || beyondWhite(c)) {
            v = own ? *own : lightOf(c);
            for (float& x : v) x = img::linearToSrgb(x);
        }
    } else
        for (float& x : v) x = std::clamp(x, 0.f, 1.f);
    return v;
}

QColor codedColor(const Rgb& rgb)
{
    if (const QColor c = QColor::fromRgbF(std::clamp(rgb[0], 0.f, 1.f), std::clamp(rgb[1], 0.f, 1.f), std::clamp(rgb[2], 0.f, 1.f)); coded(c) == rgb) return c;
    Rgb light;
    for (size_t i = 0; i < 3; ++i) {
        light[i] = img::srgbToLinear(rgb[i]);
        // Le codage a pu perdre le dernier chiffre d'une valeur saisie : la plus courte qui donne la même couleur
        for (int digits = 1; digits <= 7; ++digits) {
            const float v = QByteArray::number(static_cast<double>(light[i]), 'g', digits).toFloat();
            if (img::linearToSrgb(v) != rgb[i]) continue;
            light[i] = v;
            break;
        }
    }
    return lightColor(light);
}

QColor toolColor(const img::ToolColor& c)
{
    if (c.light && std::any_of(c.light->begin(), c.light->end(), [](float x) { return x < 0 || x > 1; })) return lightColor(*c.light);
    return c.light ? codedColor(img::codedRgb(c)) : QColor(c.r, c.g, c.b);
}

img::ToolColor toToolColor(const QColor& c)
{
    return {{static_cast<uint8_t>(c.red()), static_cast<uint8_t>(c.green()), static_cast<uint8_t>(c.blue()), static_cast<uint8_t>(c.alpha())}, lightOf(c)};
}

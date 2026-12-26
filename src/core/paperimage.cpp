#include "paperimage.h"

#include "colormanage.h"
#include "document.h"
#include "parallel.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {

bool printsInks(const DocumentColor& c) { return c.format.mode == ColorMode::Duotone && c.duotone && !c.duotone->inks.empty(); }

uint8_t byte(float v) { return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); }

// Les valeurs exactes du document servent ; sinon celles de l'image affichable (Lab, 32 bits par couche, bichromie…)
bool exactChannels(const DocumentColor& c)
{
    if (c.format.mode == ColorMode::Cmyk) return true;
    return !linearLight(c.format) && ((c.format.mode == ColorMode::Rgb && !c.format.plainRgb8()) || c.format.mode == ColorMode::Grayscale);
}

} // namespace

int paperChannels(const DocumentColor& c)
{
    if (c.format.mode == ColorMode::Cmyk) return 4;
    return c.format.colors() == 1 && !printsInks(c) ? 1 : 3;
}

IccProfilePtr paperSource(const DocumentColor& c) { return c.format.mode == ColorMode::Cmyk ? documentProfile(c) : compositeProfile(c); }

IccProfilePtr paperProfile(const DocumentColor& c)
{
    const ColorMode m = c.format.mode;
    if (m == ColorMode::Lab || m == ColorMode::Multichannel || printsInks(c) || !embeddedProfile(c)) return nullptr;
    return paperSource(c);
}

std::vector<double> paperColor(const DocumentColor& c, const std::array<float, 3>& rgb, const std::array<float, 4>* inks)
{
    if (c.format.mode == ColorMode::Cmyk) {
        const std::array<float, 4> k = inks ? *inks : rgbToCmyk(rgb, c.cmyk.get());
        return {k[0], k[1], k[2], k[3]};
    }
    if (c.format.colors() > 1) return {rgb[0], rgb[1], rgb[2]};
    const float gray = rgb[0] == rgb[1] && rgb[1] == rgb[2] ? rgb[0] : rgbToGray(rgb);
    if (!printsInks(c)) return {gray};
    const std::array<float, 3> v = c.duotone->render(gray);
    return {v[0], v[1], v[2]};
}

PaperImage paperImage(const Document& doc, Rect r, const ColorTransformPtr& to, bool cleanPaper)
{
    const DocumentColor& c = doc.color;
    const int own = paperChannels(c);
    if (r.w <= 0 || r.h <= 0 || (to && to->inputs() != own)) return {};
    PaperImage out;
    out.width = r.w;
    out.height = r.h;
    out.channels = to ? to->outputs() : own;
    if (!to) out.profile = paperProfile(c);
    const size_t w = static_cast<size_t>(r.w), n = static_cast<size_t>(own), count = static_cast<size_t>(out.channels);
    out.px.resize(w * static_cast<size_t>(r.h) * count);
    const bool exact = exactChannels(c), inks = printsInks(c);
    const auto hold = doc.spatialHold();
    const size_t stored = static_cast<size_t>(c.format.channels());
    std::vector<float> values;
    std::vector<uint8_t> shown;
    // Par bandes : une page n'a jamais ses valeurs flottantes entières en mémoire
    for (int y = r.y; y < r.bottom();) {
        const Rect band{r.x, y, r.w, std::min((floorDiv(y, kTile) + 1) * kTile, r.bottom()) - y};
        const size_t pixels = w * static_cast<size_t>(band.h);
        uint8_t* o = out.px.data() + static_cast<size_t>(y - r.y) * w * count;
        y = band.bottom();
        if (exact) {
            values.assign(pixels * stored, 0.f);
            doc.compositeChannels(band, values.data(), true);
        } else {
            shown.assign(pixels * 4, 0);
            doc.composite(band, shown.data(), static_cast<std::ptrdiff_t>(w) * 4);
        }
        parallelFor(static_cast<size_t>(band.h), [&](size_t row) {
            float last[4] = {-1, -1, -1, -1};
            uint8_t converted[4] = {};
            for (size_t x = 0; x < w; ++x) {
                const size_t i = row * w + x;
                float v[4] = {};
                uint8_t b[4] = {};
                if (exact) {
                    const float* p = values.data() + i * stored;
                    // Hors du document : du papier
                    for (size_t k = 0; k < n; ++k) v[k] = p[n] > 0.f ? p[k] : n == 4 ? 0.f : 1.f;
                    for (size_t k = 0; k < n; ++k) b[k] = byte(v[k]);
                } else {
                    const uint8_t* p = shown.data() + i * 4;
                    for (size_t k = 0; k < 3; ++k) b[k] = static_cast<uint8_t>(std::min(255, p[k] + 255 - p[3]));
                    if (inks) {
                        const std::array<float, 3> e = c.duotone->render(static_cast<float>(b[0]) / 255.f);
                        for (size_t k = 0; k < 3; ++k) b[k] = byte(e[k]);
                    }
                    for (size_t k = 0; k < n; ++k) v[k] = static_cast<float>(b[k]) / 255.f;
                }
                uint8_t* d = o + i * count;
                if (!to) {
                    std::copy_n(b, count, d);
                    continue;
                }
                if (!std::equal(v, v + 4, last)) {
                    float t[4] = {};
                    to->fast(v, t);
                    const bool white = cleanPaper && std::all_of(v, v + n, [](float c) { return c >= 1.f; });
                    for (size_t k = 0; k < count; ++k) converted[k] = white ? 0 : byte(t[k]);
                    std::copy_n(v, 4, last);
                }
                std::copy_n(converted, count, d);
            }
        });
    }
    return out;
}

} // namespace img

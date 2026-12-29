#include "channels.h"

#include "colormanage.h"
#include "colormode.h"
#include "document.h"
#include "imagefile.h"

#include <algorithm>
#include <atomic>
#include <cmath>

namespace img {

namespace {
const LayerMask* viewedMask(const Document& doc) { return doc.maskView == 0 ? nullptr : doc.chosenMask(); }
// Ses valeurs telles qu'elles se montrent, avant inversion : avec un contour progressif, celles que le calque applique, flou et
// densité compris (PhotoCraft #5342) ; sinon celles qui sont peintes
void readViewedRow(const Document& doc, const LayerMask& m, int x, int y, int n, uint8_t* out)
{
    if (!m.enabled || m.feather <= 0.f) return readMaskRow(m, x, y, n, out);
    readOwnMaskRow(m, doc.bounds(), x, y, n, out);
    if (m.inverted)
        for (int i = 0; i < n; ++i) out[i] = static_cast<uint8_t>(255 - out[i]);
}
const LayerMask* tintedMask(const Document& doc)
{
    if (!doc.maskTint) return nullptr;
    const Layer* l = doc.activeLayer();
    return l && l->adjustment && l->mask ? &*l->mask : nullptr;
}
} // namespace

int panelColors(const Document& doc)
{
    switch (doc.color.format.mode) {
    case ColorMode::Rgb:
    case ColorMode::Lab: return 3;
    case ColorMode::Cmyk: return 4;
    default: return 0;
    }
}
bool hasComposite(const Document& doc) { return doc.color.format.mode != ColorMode::Multichannel; }
namespace {
int colorsIn(ColorMode mode)
{
    switch (mode) {
    case ColorMode::Rgb: case ColorMode::Lab: return 3;
    case ColorMode::Cmyk: return 4;
    case ColorMode::Multichannel: return 0; // ses encres sont dans Document::channels
    default: return 1;
    }
}
} // namespace

int usedChannels(const Document& doc) { return colorsIn(doc.color.format.mode) + static_cast<int>(doc.channels.size()); }

int channelsNeeded(const Document& doc, ColorMode mode)
{
    const ColorMode from = doc.color.format.mode;
    if (from == mode) return usedChannels(doc);
    int kept = static_cast<int>(doc.channels.size()), colors = colorsIn(mode);
    const auto count = [&](bool AlphaChannel::*flag) { return static_cast<int>(std::count_if(doc.channels.begin(), doc.channels.end(), [&](const AlphaChannel& c) { return c.*flag; })); };
    if (mode == ColorMode::Multichannel) colors = from == ColorMode::Duotone && doc.color.duotone && !doc.color.duotone->inks.empty() ? static_cast<int>(doc.color.duotone->inks.size()) : colorsIn(from);
    if (mode == ColorMode::Multichannel || mode == ColorMode::Indexed) kept -= count(&AlphaChannel::quickMask);
    else if (from == ColorMode::Multichannel) kept -= count(&AlphaChannel::spot);
    return colors + kept;
}

void numberChannels(std::vector<AlphaChannel>& channels)
{
    static std::atomic<uint64_t> next{1};
    for (auto c = channels.begin(); c != channels.end(); ++c)
        if (!c->id.value || std::any_of(channels.begin(), c, [&](const AlphaChannel& o) { return o.id.value == c->id.value; })) c->id.value = next++;
}

int channelPlace(const std::vector<AlphaChannel>& channels, ChannelId id)
{
    const auto it = std::ranges::find_if(channels, [&](const AlphaChannel& c) { return c.id.value == id.value; });
    return id.value && it != channels.end() ? static_cast<int>(it - channels.begin()) : -1;
}

void keepEyes(std::vector<AlphaChannel>& channels, const std::vector<AlphaChannel>& shown)
{
    for (size_t k = 0; k < channels.size(); ++k) {
        AlphaChannel& c = channels[k];
        if (!c.id.value) c.visible = k < shown.size() && shown[k].visible; // sans numéro, l'œil reste à son rang
        else if (const int at = channelPlace(shown, c.id); at >= 0) c.visible = shown[static_cast<size_t>(at)].visible;
    }
}

int alphaBase(const Document& doc) { return panelColors(doc) == 4 ? 4 : 3; }
int colorsShown(const Document& doc)
{
    int n = 0;
    for (int k = 0; k < alphaBase(doc); ++k) n += doc.colorShown[static_cast<size_t>(k)];
    return n;
}
bool allColorsShown(const Document& doc) { return colorsShown(doc) == alphaBase(doc); }

void channelTones(const Document& doc, Rect r, float* out)
{
    const int n = panelColors(doc);
    if (!n || r.empty()) return;
    const size_t count = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
    if (doc.color.format.plainRgb8()) {
        std::vector<uint8_t> px(count * 4);
        doc.composite(r, px.data(), r.w * 4);
        for (size_t i = 0; i < count; ++i)
            for (size_t k = 0; k < 3; ++k) out[i * 3 + k] = static_cast<float>(px[i * 4 + k] + 255 - px[i * 4 + 3]) / 255.f;
        return;
    }
    const auto c = static_cast<size_t>(doc.color.format.channels());
    std::vector<float> px(count * c);
    mergedNative(doc, r, px.data());
    const ColorMode mode = doc.color.format.mode;
    const bool linear = linearLight(doc.color.format);
    for (size_t i = 0; i < count; ++i) {
        const float* p = &px[i * c];
        const float a = std::clamp(p[c - 1], 0.f, 1.f);
        for (size_t k = 0; k < static_cast<size_t>(n); ++k) {
            const float white = mode == ColorMode::Cmyk ? 0.f : mode == ColorMode::Lab && k > 0 ? 128.f / 255.f : 1.f;
            float v = p[k] * a + white * (1.f - a);
            if (linear) v = linearToSrgb(std::clamp(v, 0.f, 1.f));
            out[i * static_cast<size_t>(n) + k] = std::clamp(mode == ColorMode::Cmyk ? 1.f - v : v, 0.f, 1.f);
        }
    }
}

namespace {
std::atomic<bool> inColor{false};
}
void setChannelsInColor(bool on) { inColor = on; }
bool channelsInColor() { return inColor; }

std::array<uint8_t, 3> channelTint(ColorMode mode, int channel, uint8_t v)
{
    std::array<uint8_t, 3> c{v, v, v};
    if (!inColor || channel < 0 || channel > 2) return c;
    if (mode == ColorMode::Rgb) c = {}, c[static_cast<size_t>(channel)] = v; // du noir à la couleur
    else if (mode == ColorMode::Cmyk) c = {255, 255, 255}, c[static_cast<size_t>(channel)] = v; // du blanc à l'encre
    return c;
}

namespace {
// Les couches de couleur montrées : une seule, son ton en gris ; plusieurs, l'image sans les autres (encre absente,
// a et b neutres)
void shownColors(const Document& doc, Rect r, int shown, uint8_t* out, std::ptrdiff_t stride)
{
    const auto n = static_cast<size_t>(panelColors(doc));
    const ColorMode mode = doc.color.format.mode;
    std::vector<float> tones(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * n);
    channelTones(doc, r, tones.data());
    size_t only = 0;
    while (only + 1 < n && !doc.colorShown[only]) ++only;
    const auto level = [](float v) { return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255.f + 0.5f); };
    // Les tons de 32 bits sont déjà encodés en sRVB : l'image 8 bits s'en déduit sans repasser par le document
    const bool direct = mode == ColorMode::Rgb;
    const bool colored = inColor; // la couche seule passe alors par l'image sans les autres, une encre à sa vraie couleur
    std::array<float, 5> last{-1.f};
    Rgba8 color{};
    const float* t = tones.data();
    for (int y = 0; y < r.h; ++y) {
        uint8_t* p = out + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4, t += n) {
            if (shown == 1 && !colored) {
                p[0] = p[1] = p[2] = level(t[only]);
            } else if (direct) {
                for (size_t k = 0; k < 3; ++k) p[k] = doc.colorShown[k] ? level(t[k]) : 0;
            } else {
                std::array<float, 5> v{};
                for (size_t k = 0; k < n; ++k)
                    v[k] = doc.colorShown[k] ? (mode == ColorMode::Cmyk ? 1.f - t[k] : t[k]) : mode == ColorMode::Lab && (k > 0 || (colored && shown == 1)) ? 128.f / 255.f : 0.f;
                v[n] = 1.f;
                if (v != last) {
                    last = v;
                    color = proxyPixel(doc.color, v.data());
                }
                p[0] = color.r, p[1] = color.g, p[2] = color.b;
            }
            p[3] = 255;
        }
    }
}
} // namespace

float dotGain(float v, float percent)
{
    v = std::clamp(v, 0.f, 1.f);
    const float g = std::clamp(percent, 0.f, 49.f) / 100.f;
    return g <= 0.f ? v : 1.f - std::pow(1.f - v, std::log(0.5f - g) / std::log(0.5f));
}

namespace {
// Les encres de la tranche sur l'image under (8 bits, posée sur du papier blanc) : R, V et B de 0 à 1, sans arrondi.
// Vide : aucune encre à imprimer.
std::vector<float> inkedPixels(const Document& doc, Rect r, const uint8_t* under, std::ptrdiff_t stride, bool visibleOnly)
{
    const bool paper = doc.color.format.mode == ColorMode::Multichannel;
    std::vector<float> px, row(static_cast<size_t>(r.w));
    for (const AlphaChannel& c : doc.channels) {
        if ((!c.spot && !paper) || c.quickMask || (visibleOnly && !c.visible)) continue;
        if (px.empty()) { // sur du papier blanc
            px.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h) * 3);
            for (int y = 0; y < r.h; ++y) {
                const uint8_t* p = under + y * stride;
                float* o = &px[static_cast<size_t>(y) * static_cast<size_t>(r.w) * 3];
                for (int x = 0; x < r.w; ++x, p += 4)
                    for (int k = 0; k < 3; ++k) *o++ = static_cast<float>(p[k] + 255 - p[3]) / 255.f;
            }
        }
        std::array<float, 3> ink = c.spot ? c.color : std::array<float, 3>{0, 0, 0};
        if (c.spot) ink = fromSrgb(doc.color, ink);
        std::array<std::array<float, 2>, 256> coverage; // encre et couvrance de chaque valeur
        for (size_t v = 0; v < 256; ++v) {
            const float d = dotGain(static_cast<float>(c.spot ? v : 255 - v) / 255.f, colorSettings().spotDotGain);
            coverage[v] = {d, c.spot ? std::clamp(c.opacity, 0.f, 1.f) * d : 0.f};
        }
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(c.plane, r.x, r.y + y, r.w, row.data());
            float* o = &px[static_cast<size_t>(y) * static_cast<size_t>(r.w) * 3];
            for (int x = 0; x < r.w; ++x, o += 3) {
                // Une valeur 16 ou 32 bits tombe entre deux niveaux
                const float at = row[static_cast<size_t>(x)] * 255.f;
                const auto lo = static_cast<size_t>(at), hi = std::min<size_t>(lo + 1, 255);
                const float t = at - static_cast<float>(lo);
                const float d = coverage[lo][0] + (coverage[hi][0] - coverage[lo][0]) * t, s = coverage[lo][1] + (coverage[hi][1] - coverage[lo][1]) * t;
                for (size_t k = 0; k < 3; ++k) o[k] = (1.f - s) * o[k] * (1.f - d + d * ink[k]) + s * ink[k];
            }
        }
    }
    return px;
}
} // namespace

void printInks(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride, bool visibleOnly)
{
    const std::vector<float> px = inkedPixels(doc, r, out, stride, visibleOnly);
    if (px.empty()) {
        if (doc.color.format.mode == ColorMode::Multichannel)
            for (int y = 0; y < r.h; ++y) std::fill_n(out + y * stride, static_cast<size_t>(r.w) * 4, uint8_t{255});
        return;
    }
    const float* o = px.data();
    for (int y = 0; y < r.h; ++y) {
        uint8_t* p = out + y * stride;
        for (int x = 0; x < r.w; ++x, p += 4) {
            for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>(std::clamp(*o++, 0.f, 1.f) * 255.f + 0.5f);
            p[3] = 255;
        }
    }
}

void printInksExact(const Document& doc, Rect r, const uint8_t* under, std::ptrdiff_t stride, float* out)
{
    const std::vector<float> px = inkedPixels(doc, r, under, stride, false);
    const size_t count = static_cast<size_t>(r.w) * static_cast<size_t>(r.h);
    for (size_t i = 0; i < count; ++i, out += 4) {
        for (size_t k = 0; k < 3; ++k) out[k] = px.empty() ? 1.f : std::clamp(px[i * 3 + k], 0.f, 1.f);
        out[3] = 1.f;
    }
}

int loneChannel(const Document& doc)
{
    if (hasComposite(doc)) return -1;
    int found = -1;
    for (size_t k = 0; k < doc.channels.size(); ++k) {
        if (doc.channels[k].quickMask) continue;
        if (found >= 0) return -1;
        found = static_cast<int>(k);
    }
    return found;
}

bool viewIsPlain(const Document& doc)
{
    if (loneChannel(doc) >= 0) return false;
    if (viewedMask(doc) || tintedMask(doc)) return false;
    if (!allColorsShown(doc)) return false;
    for (const AlphaChannel& c : doc.channels)
        if (c.visible) return false;
    return true;
}

bool shownGray(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    const LayerMask* plane = doc.maskView == 1 ? viewedMask(doc) : nullptr;
    if (!plane && hasComposite(doc) && colorsShown(doc) == 0) {
        const auto shown = [&](bool quick) {
            const auto c = std::ranges::find_if(doc.channels, [&](const AlphaChannel& a) { return a.visible && a.quickMask == quick; });
            return c == doc.channels.end() ? nullptr : &c->plane;
        };
        plane = shown(false);
        if (!plane) plane = shown(true);
        if (!plane) plane = viewedMask(doc);
    }
    if (!plane) return false;
    std::vector<uint8_t> row(static_cast<size_t>(r.w));
    for (int y = 0; y < r.h; ++y) {
        readMaskRow(*plane, r.x, r.y + y, r.w, row.data());
        uint8_t* p = out + y * stride;
        for (const uint8_t v : row) p[0] = p[1] = p[2] = v, p[3] = 255, p += 4;
    }
    return true;
}

void compositeView(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    if (r.empty()) return;
    if (const LayerMask* m = viewedMask(doc); m && doc.maskView == 1) {
        // Le masque seul : ses valeurs en gris, opaques (Alt + clic sur la vignette)
        std::vector<uint8_t> row(static_cast<size_t>(r.w));
        for (int y = 0; y < r.h; ++y) {
            readViewedRow(doc, *m, r.x, r.y + y, r.w, row.data());
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) p[0] = p[1] = p[2] = row[static_cast<size_t>(x)], p[3] = 255;
        }
        return;
    }
    const bool inks = doc.color.format.mode == ColorMode::Multichannel; // l'image n'est que ses encres
    const int shown = inks ? 3 : colorsShown(doc), colors = panelColors(doc);
    const AlphaChannel* alone = nullptr;
    bool tinted = false; // des couches alpha sans l'image : leurs couleurs sur du blanc
    if (shown == 0) {
        int visible = viewedMask(doc) ? 1 : 0;
        bool spot = false;
        for (const AlphaChannel& c : doc.channels) {
            if (!c.visible) continue;
            if (!alone) alone = &c;
            ++visible;
            spot = spot || c.spot;
        }
        tinted = alone && visible > 1 && !spot; // PhotoCraft #29069
        if (tinted) alone = nullptr;
    }
    const int lone = viewedMask(doc) ? -1 : loneChannel(doc);
    if (lone >= 0) {
        // La seule couche d'un document Multicouche est l'image : ses valeurs en gris, sans attendre son œil. En mode Masque,
        // elle se montre comme une couche parmi d'autres, et le masque reste seul quand elle est cachée (PhotoCraft #28410, #28416)
        const AlphaChannel& only = doc.channels[static_cast<size_t>(lone)];
        const auto quick = std::find_if(doc.channels.begin(), doc.channels.end(), [](const AlphaChannel& c) { return c.quickMask && c.visible; });
        if (quick == doc.channels.end()) alone = &only;
        else if (!only.visible) alone = &*quick;
        else if (!only.spot && doc.alphaPicture) alone = &only;
        else tinted = !only.spot;
    }
    const bool picture = lone >= 0 && alone;
    std::vector<uint8_t> row(static_cast<size_t>(r.w));
    if (alone) {
        // Une couche alpha seule : ses valeurs en gris, opaques
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(alone->plane, r.x, r.y + y, r.w, row.data());
            uint8_t* p = out + y * stride;
            const uint8_t flip = picture && alone->spot ? 255 : 0; // une encre : 255 où elle s'imprime, donc noir
            for (int x = 0; x < r.w; ++x, p += 4) p[0] = p[1] = p[2] = row[static_cast<size_t>(x)] ^ flip, p[3] = 255;
        }
    } else if (tinted) {
        for (int y = 0; y < r.h; ++y) std::fill_n(out + y * stride, static_cast<size_t>(r.w) * 4, uint8_t{255});
    } else {
        if (inks) {
            for (int y = 0; y < r.h; ++y) std::fill_n(out + y * stride, static_cast<size_t>(r.w) * 4, uint8_t{0});
        } else if (colors && shown > 0 && shown < colors) {
            shownColors(doc, r, shown, out, stride);
        } else {
            doc.composite(r, out, stride);
            if (shown == 0) // seule une surimpression reste montrée, sur du noir
                for (int y = 0; y < r.h; ++y)
                    for (uint8_t *p = out + y * stride, *end = p + r.w * 4; p < end; p += 4) p[0] = p[1] = p[2] = 0, p[3] = 255;
        }
        printInks(doc, r, out, stride, true);
    }
    // Surimpression du masque de fusion (touche « \ ») : sa couleur sur les zones masquées, comme Photoshop
    if (const LayerMask* m = viewedMask(doc); m && doc.maskView == 2) {
        const int op = std::clamp<int>(doc.maskOverlayOpacity, 0, 100) * 255 / 100;
        std::vector<uint8_t> mrow(static_cast<size_t>(r.w));
        for (int y = 0; y < r.h; ++y) {
            readViewedRow(doc, *m, r.x, r.y + y, r.w, mrow.data());
            if (m->inverted) // la couleur va sur ce que le masque cache vraiment
                for (uint8_t& v : mrow) v = static_cast<uint8_t>(255 - v);
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) {
                const int a = (255 - mrow[static_cast<size_t>(x)]) * op / 255;
                if (!a) continue;
                const int keep = 255 - a;
                for (int k = 0; k < 3; ++k) p[k] = static_cast<uint8_t>((doc.maskOverlayColor[static_cast<size_t>(k)] * a + p[k] * keep + 127) / 255);
                p[3] = static_cast<uint8_t>((255 * a + p[3] * keep + 127) / 255);
            }
        }
    }
    // Pinceau de réglage, « Incrustation » : magenta à 50 % là où le masque révèle le réglage
    if (const LayerMask* m = tintedMask(doc)) {
        std::vector<uint8_t> mrow(static_cast<size_t>(r.w));
        for (int y = 0; y < r.h; ++y) {
            if (m->composed() || m->inverted) readEffectiveMaskRow(*m, doc.bounds(), r.x, r.y + y, r.w, mrow.data());
            else readMaskRow(*m, r.x, r.y + y, r.w, mrow.data());
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) {
                const int a = (mrow[static_cast<size_t>(x)] + 1) / 2;
                if (!a) continue;
                const int keep = 255 - a;
                p[0] = static_cast<uint8_t>((255 * a + p[0] * keep + 127) / 255);
                p[1] = static_cast<uint8_t>((p[1] * keep + 127) / 255);
                p[2] = static_cast<uint8_t>((255 * a + p[2] * keep + 127) / 255);
                p[3] = static_cast<uint8_t>((255 * a + p[3] * keep + 127) / 255);
            }
        }
    }
    // Surimpressions : la couleur de la couche, plus ou moins opaque selon ses valeurs
    for (const AlphaChannel& c : doc.channels) {
        if (!c.visible || &c == alone || (c.spot && !alone) || (inks && !tinted && !c.quickMask)) continue;
        const int cr = static_cast<int>(std::lround(c.color[0] * 255)), cg = static_cast<int>(std::lround(c.color[1] * 255)),
                  cb = static_cast<int>(std::lround(c.color[2] * 255));
        const int op = static_cast<int>(std::lround(std::clamp(c.opacity, 0.f, 1.f) * 255));
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(c.plane, r.x, r.y + y, r.w, row.data());
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) {
                const int m = row[static_cast<size_t>(x)];
                const int a = (c.selectedAreas && c.quickMask ? m : 255 - m) * op / 255;
                if (!a) continue;
                const int keep = 255 - a;
                p[0] = static_cast<uint8_t>((cr * a + p[0] * keep + 127) / 255);
                p[1] = static_cast<uint8_t>((cg * a + p[1] * keep + 127) / 255);
                p[2] = static_cast<uint8_t>((cb * a + p[2] * keep + 127) / 255);
                p[3] = static_cast<uint8_t>((255 * a + p[3] * keep + 127) / 255);
            }
        }
    }
}

Rect keepChannels(Layer& now, const Layer& before, uint8_t targets)
{
    if ((targets & 7) == 7 || now.x != before.x || now.y != before.y) return {};
    std::vector<uint64_t> keys;
    for (const auto& [k, t] : now.pixels.tiles()) keys.push_back(k);
    for (const auto& [k, t] : before.pixels.tiles())
        if (!now.pixels.tile(tileKeyX(k), tileKeyY(k))) keys.push_back(k);
    Rect changed;
    std::vector<uint8_t> a(static_cast<size_t>(kTile) * kTile * 4), b(a.size());
    for (uint64_t k : keys) {
        const int tx = tileKeyX(k), ty = tileKeyY(k);
        const Tile* tn = now.pixels.tile(tx, ty);
        const Tile* tb = before.pixels.tile(tx, ty);
        if (tn == tb) continue; // tuile partagée : rien n'a changé
        const Rect r{tx * kTile, ty * kTile, kTile, kTile};
        now.pixels.readRect(r, a.data(), kTile * 4);
        before.pixels.readRect(r, b.data(), kTile * 4);
        if (a == b) continue;
        for (size_t i = 0; i < a.size(); i += 4) {
            uint8_t* n = a.data() + i;
            const uint8_t* o = b.data() + i;
            if (std::equal(n, n + 4, o)) continue;
            // Valeurs non prémultipliées ; la transparence reste celle d'avant
            uint8_t out[3];
            for (int c = 0; c < 3; ++c) {
                const int sn = n[3] ? std::min(255, (n[c] * 255 + n[3] / 2) / n[3]) : 0;
                const int so = o[3] ? std::min(255, (o[c] * 255 + o[3] / 2) / o[3]) : 0;
                out[c] = static_cast<uint8_t>(((targets >> c) & 1) ? sn : so);
            }
            for (int c = 0; c < 3; ++c) n[c] = static_cast<uint8_t>((out[c] * o[3] + 127) / 255);
            n[3] = o[3];
        }
        now.pixels.writeRect(r, a.data(), kTile * 4);
        changed = changed.empty() ? r : changed.united(r);
    }
    now.pixels.pruneEmpty();
    return changed.translated(now.x, now.y);
}

Rect keepChannels(Layer& now, const Layer& before, uint8_t targets, const DocumentColor& color)
{
    if (color.format.plainRgb8()) return keepChannels(now, before, targets);
    const int colors = color.format.colors();
    const int all = (1 << colors) - 1;
    if ((targets & all) == all || now.x != before.x || now.y != before.y) return {};
    std::vector<uint64_t> keys;
    for (const auto& [k, t] : now.pixels.tiles()) keys.push_back(k);
    for (const auto& [k, t] : before.pixels.tiles())
        if (!now.pixels.tile(tileKeyX(k), tileKeyY(k))) keys.push_back(k);
    Rect changed;
    const auto bytes = static_cast<size_t>(color.format.pixelBytes()), unit = static_cast<size_t>(sampleBytes(color.format.sample));
    for (const uint64_t k : keys) {
        const int tx = tileKeyX(k), ty = tileKeyY(k);
        const Tile* tn = now.pixels.tile(tx, ty);
        const Tile* tb = before.pixels.tile(tx, ty);
        if (tn == tb) continue; // tuile partagée : rien n'a changé
        if (!tb) { // rien n'y était : la transparence d'avant, donc rien
            now.pixels.setTile(tx, ty, nullptr);
        } else {
            const auto a = nativeOf(tn, color), b = nativeOf(tb, color);
            auto out = std::make_shared<NativePixels>(*b);
            if (a)
                for (size_t i = 0; i < out->px.size(); i += bytes)
                    for (size_t c = 0; c < static_cast<size_t>(colors); ++c)
                        if ((targets >> c) & 1) std::copy_n(&a->px[i + c * unit], unit, &out->px[i + c * unit]);
            now.pixels.setTile(tx, ty, tileFromNative(std::move(out), color));
        }
        const Rect r{tx * kTile, ty * kTile, kTile, kTile};
        changed = changed.empty() ? r : changed.united(r);
    }
    now.pixels.pruneEmpty();
    return changed.translated(now.x, now.y);
}

bool blackSelects(const AlphaChannel& c) { return c.selectedAreas && !c.quickMask && !c.spot; }

Mask selectionFromChannel(const AlphaChannel& c, int width, int height)
{
    Mask m = selectionFromMask(c.plane, width, height);
    if (blackSelects(c)) m.invert();
    return m;
}

void storeSelection(AlphaChannel& c, Mask selection)
{
    if (blackSelects(c)) selection.invert();
    c.plane = channelFromSelection(selection);
}

LayerMask channelFromSelection(const Mask& selection) { return maskFromSelection(selection, true); }

LayerMask channelFromColor(const Document& doc, int channel)
{
    LayerMask out(0);
    const auto colors = static_cast<size_t>(panelColors(doc)), at = static_cast<size_t>(std::max(channel, 0));
    if (colors ? channel < 0 || at >= colors : channel >= 0 || !hasComposite(doc)) return out;
    const auto n = colors ? colors : static_cast<size_t>(doc.color.format.channels());
    const auto w = static_cast<size_t>(doc.width());
    const bool linear = linearLight(doc.color.format);
    std::vector<float> px(w * static_cast<size_t>(kTile) * n), values(w * static_cast<size_t>(kTile));
    for (int y = 0; y < doc.height(); y += kTile) {
        const Rect band{0, y, doc.width(), std::min(kTile, doc.height() - y)};
        const size_t count = w * static_cast<size_t>(band.h);
        if (colors) channelTones(doc, band, px.data());
        else mergedNative(doc, band, px.data());
        for (size_t i = 0; i < count; ++i) {
            float v = px[i * n + at];
            if (!colors) { // le gris, sur du blanc comme channelTones
                const float a = std::clamp(px[i * n + n - 1], 0.f, 1.f);
                v = v * a + 1.f - a;
                if (linear) v = linearToSrgb(std::clamp(v, 0.f, 1.f));
            }
            values[i] = std::clamp(v, 0.f, 1.f);
        }
        writeCoverage(out.pixels, doc.color.format.sample, band, values.data());
    }
    return out;
}

Mask selectionFromColorChannel(const Document& doc, int channel)
{
    const int w = doc.width(), h = doc.height(), colors = panelColors(doc);
    if (channel >= 0 && colors && !doc.color.format.plainRgb8()) {
        const auto n = static_cast<size_t>(colors), at = static_cast<size_t>(std::min(channel, colors - 1));
        std::vector<float> tones(static_cast<size_t>(w) * n);
        std::vector<uint8_t> plane(static_cast<size_t>(w) * static_cast<size_t>(h));
        for (int y = 0; y < h; ++y) {
            channelTones(doc, {0, y, w, 1}, tones.data());
            for (size_t x = 0; x < static_cast<size_t>(w); ++x) plane[static_cast<size_t>(y) * static_cast<size_t>(w) + x] = static_cast<uint8_t>(tones[x * n + at] * 255.f + 0.5f);
        }
        return Mask::fromBytes(w, h, plane.data(), w);
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * 4), values(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        std::fill(rgba.begin(), rgba.end(), uint8_t(0));
        doc.composite({0, y, w, 1}, rgba.data(), w * 4);
        for (int x = 0; x < w; ++x) {
            const uint8_t* p = rgba.data() + static_cast<size_t>(x) * 4;
            int v[3];
            for (int k = 0; k < 3; ++k) v[k] = p[k] + 255 - p[3];
            values[static_cast<size_t>(y) * w + x] =
                static_cast<uint8_t>(channel < 0 ? (v[0] * 30 + v[1] * 59 + v[2] * 11 + 50) / 100 : v[std::clamp(channel, 0, 2)]);
        }
    }
    return Mask::fromBytes(w, h, values.data(), w);
}

// ---------------------------------------------------------------- Diviser, fusionner

namespace {
// Plans de couleur de l'image sur du blanc, dans le format du document (une encre en ton)
std::vector<float> flatNative(const Document& doc)
{
    const auto c = static_cast<size_t>(doc.color.format.channels());
    std::vector<float> px(static_cast<size_t>(doc.width()) * static_cast<size_t>(doc.height()) * c);
    mergedNative(doc, doc.bounds(), px.data());
    return px;
}
Document grayDocument(const Document& like, const std::vector<float>& values, const std::string& background)
{
    FlatImage f;
    f.allocate(like.width(), like.height(), {ColorMode::Grayscale, like.color.format.sample});
    f.dpi = like.resolution;
    for (size_t i = 0; i < f.pixels(); ++i) {
        writeSample(f.at(i), f.format.sample, 0, std::clamp(values[i], 0.f, 1.f));
        writeSample(f.at(i), f.format.sample, 1, 1.f);
    }
    return documentFromFlat(f, background, background);
}
std::vector<float> planeValues(const Document& doc, const LayerMask& m)
{
    const auto w = static_cast<size_t>(doc.width());
    std::vector<float> out(w * static_cast<size_t>(doc.height()));
    for (int y = 0; y < doc.height(); ++y) readMaskRow(m, 0, y, doc.width(), out.data() + static_cast<size_t>(y) * w);
    return out;
}
} // namespace

bool extractChannel(Document& doc, int color, int alpha, const std::string& background)
{
    const PixelFormat f = doc.color.format;
    const bool colors = f.mode == ColorMode::Rgb || f.mode == ColorMode::Cmyk || f.mode == ColorMode::Lab;
    if (!colors && f.mode != ColorMode::Indexed) return false;
    std::vector<float> plane;
    if (color >= 0) {
        if (!colors || color >= f.colors()) return false;
        const std::vector<float> px = flatNative(doc);
        const auto c = static_cast<size_t>(f.channels()), k = static_cast<size_t>(color);
        plane.resize(px.size() / c);
        for (size_t i = 0; i < plane.size(); ++i) plane[i] = f.mode == ColorMode::Cmyk ? 1.f - px[i * c + k] : px[i * c + k];
    } else {
        if (alpha < 0 || alpha >= static_cast<int>(doc.channels.size())) return false;
        const AlphaChannel& a = doc.channels[static_cast<size_t>(alpha)];
        plane = planeValues(doc, a.plane);
        if (a.spot)
            for (float& v : plane) v = 1.f - v;
    }
    const Document gray = grayDocument(doc, plane, background);
    doc.color = gray.color;
    const IccProfilePtr profile = workingProfile(ColorMode::Grayscale);
    doc.color.setProfile(linearLight(doc.color.format) ? linearVariant(profile) : profile);
    doc.channels.clear();
    doc.colorShown.fill(true);
    doc.restore(gray.layers(), 0, doc.selection());
    return true;
}

bool canSplit(const Document& doc)
{
    if (doc.layerCount() != 1 || doc.layer(0).group) return false;
    const size_t colors = doc.color.format.mode == ColorMode::Multichannel ? 0 : static_cast<size_t>(doc.color.format.colors());
    return colors + doc.channels.size() >= 2;
}

bool canMergeChannels(const Document& doc, const Document& like)
{
    return doc.color.format.mode == ColorMode::Grayscale && doc.color.format.sample == like.color.format.sample && doc.width() == like.width() &&
           doc.height() == like.height() && (doc.layerCount() == 0 || (doc.layerCount() == 1 && doc.layer(0).background));
}

std::vector<Document> splitChannels(const Document& doc, const std::string& background)
{
    std::vector<Document> out;
    if (!canSplit(doc)) return out;
    if (doc.color.format.mode != ColorMode::Multichannel) {
        const std::vector<float> px = flatNative(doc);
        const auto c = static_cast<size_t>(doc.color.format.channels());
        std::vector<float> plane(px.size() / c);
        for (size_t k = 0; k + 1 < c; ++k) {
            for (size_t i = 0; i < plane.size(); ++i) plane[i] = doc.color.format.mode == ColorMode::Cmyk ? 1.f - px[i * c + k] : px[i * c + k];
            out.push_back(grayDocument(doc, plane, background));
        }
    }
    for (const AlphaChannel& a : doc.channels) out.push_back(grayDocument(doc, planeValues(doc, a.plane), background));
    return out;
}

Document channelDocument(const Document& like, const LayerMask& plane, const std::string& background, bool tones)
{
    std::vector<float> values = planeValues(like, plane);
    if (tones && linearLight(like.color.format))
        for (float& v : values) v = srgbToLinear(v);
    return grayDocument(like, values, background);
}

std::optional<Document> mergeChannels(const std::vector<const Document*>& sources, ColorMode mode, const std::string& background, const std::string& alpha)
{
    const auto colors = static_cast<size_t>(colorChannels(mode));
    if ((mode != ColorMode::Rgb && mode != ColorMode::Cmyk && mode != ColorMode::Lab) || sources.size() < colors) return {};
    const Document& first = *sources[0];
    for (const Document* d : sources)
        if (d->width() != first.width() || d->height() != first.height() || d->color.format.mode != ColorMode::Grayscale) return {};
    FlatImage f;
    if (!f.allocate(first.width(), first.height(), {mode, first.color.format.sample})) return {};
    f.dpi = first.resolution;
    for (size_t k = 0; k < sources.size(); ++k) {
        const std::vector<float> px = flatNative(*sources[k]);
        if (k < colors) {
            for (size_t i = 0; i < f.pixels(); ++i) {
                const float v = std::clamp(px[i * 2], 0.f, 1.f);
                writeSample(f.at(i), f.format.sample, static_cast<int>(k), mode == ColorMode::Cmyk ? 1.f - v : v);
                writeSample(f.at(i), f.format.sample, static_cast<int>(colors), 1.f);
            }
        } else {
            FlatImage::Extra e;
            e.name = alpha + " " + std::to_string(k - colors + 1);
            e.a.resize(f.pixels());
            for (size_t i = 0; i < f.pixels(); ++i) e.a[i] = std::clamp(px[i * 2], 0.f, 1.f);
            f.extras.push_back(std::move(e));
        }
    }
    return documentFromFlat(f, background, background);
}

bool mergeSpotChannel(Document& doc, int k, const std::string& background)
{
    if (k < 0 || k >= static_cast<int>(doc.channels.size()) || !doc.channels[static_cast<size_t>(k)].spot || !hasComposite(doc)) return false;
    const AlphaChannel ch = doc.channels[static_cast<size_t>(k)];
    const std::vector<float> ink = planeValues(doc, ch.plane);
    // L'encre opaque à 100 % de densité, multipliée (transparente) à 0 % : calculée sur les couleurs montrées. Un pixel
    // sans encre garde ses valeurs exactes.
    std::vector<float> px = flatNative(doc);
    const PixelFormat fmt = doc.color.format;
    const auto c = static_cast<size_t>(fmt.channels());
    const bool linear = linearLight(fmt);
    const float solid = std::clamp(ch.opacity, 0.f, 1.f);
    FlatImage f;
    if (!f.allocate(doc.width(), doc.height(), fmt)) return false;
    for (size_t i = 0; i < f.pixels(); ++i) {
        float* p = &px[i * c];
        const float a = std::clamp(p[c - 1], 0.f, 1.f), v = ink[i];
        for (size_t n = 0; n + 1 < c; ++n) {
            const float white = fmt.mode == ColorMode::Cmyk ? 0.f : fmt.mode == ColorMode::Lab && n > 0 ? 128.f / 255.f : 1.f;
            p[n] = p[n] * a + white * (1.f - a);
        }
        p[c - 1] = 1.f;
        if (v > 0) {
            std::array<float, 4> under = pixelToRgba(fmt, p, doc.color.cmyk.get());
            for (size_t n = 0; n < 3; ++n) {
                if (linear) under[n] = linearToSrgb(std::clamp(under[n], 0.f, 1.f));
                const float over = solid * ch.color[n] + (1.f - solid) * under[n] * ch.color[n];
                under[n] += (over - under[n]) * v;
                if (linear) under[n] = srgbToLinear(under[n]);
            }
            under[3] = 1.f;
            pixelFromRgba(fmt, under, p, doc.color.cmyk.get());
        }
        for (size_t n = 0; n < c; ++n) writeSample(f.at(i), fmt.sample, static_cast<int>(n), p[n]);
    }
    f.dpi = doc.resolution;
    Document flat = documentFromFlat(f, background, background);
    Layer& l = flat.layer(0);
    if (!fmt.plainRgb8()) writeNative(l.pixels, doc.color, doc.bounds(), px.data()); // dans le profil du document
    doc.restore({flat.layers().begin(), flat.layers().end()}, 0);
    doc.channels.erase(doc.channels.begin() + k);
    return true;
}

} // namespace img

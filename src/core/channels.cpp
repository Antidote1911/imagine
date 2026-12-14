#include "channels.h"

#include "document.h"

#include <algorithm>
#include <cmath>

namespace img {

namespace {
const LayerMask* viewedMask(const Document& doc)
{
    if (doc.maskView == 0) return nullptr;
    const Layer* l = doc.activeLayer();
    return l && l->mask ? &*l->mask : nullptr;
}
const LayerMask* tintedMask(const Document& doc)
{
    if (!doc.maskTint) return nullptr;
    const Layer* l = doc.activeLayer();
    return l && l->adjustment && l->mask ? &*l->mask : nullptr;
}
} // namespace

bool viewIsPlain(const Document& doc)
{
    if (viewedMask(doc) || tintedMask(doc)) return false;
    if (!doc.colorShown[0] || !doc.colorShown[1] || !doc.colorShown[2]) return false;
    for (const AlphaChannel& c : doc.channels)
        if (c.visible) return false;
    return true;
}

void compositeView(const Document& doc, Rect r, uint8_t* out, std::ptrdiff_t stride)
{
    if (r.empty()) return;
    if (const LayerMask* m = viewedMask(doc); m && doc.maskView == 1) {
        // Le masque seul : ses valeurs en gris, opaques (Alt + clic sur la vignette)
        std::vector<uint8_t> row(static_cast<size_t>(r.w));
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(*m, r.x, r.y + y, r.w, row.data());
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) p[0] = p[1] = p[2] = row[static_cast<size_t>(x)], p[3] = 255;
        }
        return;
    }
    const int shown = doc.colorShown[0] + doc.colorShown[1] + doc.colorShown[2];
    const AlphaChannel* alone = nullptr;
    if (shown == 0)
        for (const AlphaChannel& c : doc.channels)
            if (c.visible) {
                alone = &c;
                break;
            }
    std::vector<uint8_t> row(static_cast<size_t>(r.w));
    if (alone) {
        // Une couche alpha seule : ses valeurs en gris, opaques
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(alone->plane, r.x, r.y + y, r.w, row.data());
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) p[0] = p[1] = p[2] = row[static_cast<size_t>(x)], p[3] = 255;
        }
    } else {
        doc.composite(r, out, stride);
        if (shown < 3) {
            // Les couches de couleur sur blanc (là où l'image est transparente), comme Photoshop les montre
            for (int y = 0; y < r.h; ++y) {
                uint8_t* p = out + y * stride;
                for (int x = 0; x < r.w; ++x, p += 4) {
                    int v[3];
                    for (int k = 0; k < 3; ++k) v[k] = p[k] + 255 - p[3];
                    if (shown == 1) {
                        const int k = doc.colorShown[0] ? 0 : doc.colorShown[1] ? 1 : 2;
                        p[0] = p[1] = p[2] = static_cast<uint8_t>(v[k]);
                    } else {
                        for (int k = 0; k < 3; ++k) p[k] = doc.colorShown[k] ? static_cast<uint8_t>(v[k]) : 0;
                    }
                    p[3] = 255;
                }
            }
        }
    }
    // Surimpression du masque de fusion (touche « \ ») : sa couleur sur les zones masquées, comme Photoshop
    if (const LayerMask* m = viewedMask(doc); m && doc.maskView == 2) {
        const int op = std::clamp<int>(doc.maskOverlayOpacity, 0, 100) * 255 / 100;
        std::vector<uint8_t> mrow(static_cast<size_t>(r.w));
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(*m, r.x, r.y + y, r.w, mrow.data());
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
            readMaskRow(*m, r.x, r.y + y, r.w, mrow.data());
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
        if (!c.visible || &c == alone) continue;
        const int cr = static_cast<int>(std::lround(c.color[0] * 255)), cg = static_cast<int>(std::lround(c.color[1] * 255)),
                  cb = static_cast<int>(std::lround(c.color[2] * 255));
        const int op = static_cast<int>(std::lround(std::clamp(c.opacity, 0.f, 1.f) * 255));
        for (int y = 0; y < r.h; ++y) {
            readMaskRow(c.plane, r.x, r.y + y, r.w, row.data());
            uint8_t* p = out + y * stride;
            for (int x = 0; x < r.w; ++x, p += 4) {
                const int m = row[static_cast<size_t>(x)];
                const int a = (c.selectedAreas ? m : 255 - m) * op / 255;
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

Mask selectionFromChannel(const AlphaChannel& c, int width, int height) { return selectionFromMask(c.plane, width, height); }

LayerMask channelFromSelection(const Mask& selection) { return maskFromSelection(selection, true); }

Mask selectionFromColorChannel(const Document& doc, int channel)
{
    const int w = doc.width(), h = doc.height();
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

} // namespace img

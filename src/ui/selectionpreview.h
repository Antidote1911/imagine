// Voiles communs à Plage de couleurs et Zone de mise au point, superposés à la vue du document.
#pragma once

#include <QImage>

#include <cstdint>
#include <span>

enum class SelectionPreview { Gray = 1, Black, White, Overlay };

inline QImage selectionOverlay(int width, int height, std::span<const uint8_t> mask, SelectionPreview mode)
{
    QImage overlay(width, height, QImage::Format_ARGB32_Premultiplied);
    if (overlay.isNull() || mask.size() != size_t(width) * height) return {};
    for (int y = 0; y < height; ++y) {
        auto* row = reinterpret_cast<QRgb*>(overlay.scanLine(y));
        for (int x = 0; x < width; ++x) {
            const int v = mask[size_t(y) * width + x], a = 255 - v;
            switch (mode) {
            case SelectionPreview::Gray: row[x] = qRgb(v, v, v); break;
            case SelectionPreview::Black: row[x] = qRgba(0, 0, 0, a); break;
            case SelectionPreview::White: row[x] = qRgba(a, a, a, a); break;
            case SelectionPreview::Overlay: row[x] = qRgba((a + 1) / 2, 0, 0, (a + 1) / 2); break;
            }
        }
    }
    return overlay;
}

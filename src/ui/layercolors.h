// Couleurs des calques (Photoshop : clic droit sur l'œil, boîte Nouveau calque), dans l'ordre de son menu.
// Teintes de PhotoCraft : l'échantillon du menu et le fond de la colonne de l'œil.
#pragma once

#include <QColor>
#include <QCoreApplication>
#include <QIcon>
#include <QPainter>
#include <QString>

#include <array>

struct LayerColor {
    const char* name;
    QColor swatch, eye;
};

inline const std::array<LayerColor, 12>& layerColors()
{
    static const std::array<LayerColor, 12> colors{{
        {QT_TRANSLATE_NOOP("LayerColor", "Aucune couleur"), {}, {}},
        {QT_TRANSLATE_NOOP("LayerColor", "Rouge"), QColor(0xFC, 0x5D, 0x5B), QColor(0x9F, 0x2F, 0x30)},
        {QT_TRANSLATE_NOOP("LayerColor", "Orange"), QColor(0xF7, 0x97, 0x44), QColor(0x93, 0x4F, 0x0C)},
        {QT_TRANSLATE_NOOP("LayerColor", "Jaune"), QColor(0xDC, 0xD6, 0x4B), QColor(0x99, 0x78, 0x0C)},
        {QT_TRANSLATE_NOOP("LayerColor", "Vert"), QColor(0x85, 0xDC, 0x6A), QColor(0x4E, 0x71, 0x2E)},
        {QT_TRANSLATE_NOOP("LayerColor", "Vert d'eau"), QColor(0x1C, 0x84, 0x88), QColor(0x0B, 0x54, 0x4F)},
        {QT_TRANSLATE_NOOP("LayerColor", "Bleu"), QColor(0x78, 0xAD, 0xF6), QColor(0x41, 0x5B, 0x87)},
        {QT_TRANSLATE_NOOP("LayerColor", "Indigo"), QColor(0x54, 0x4B, 0xE7), QColor(0x36, 0x34, 0x8E)},
        {QT_TRANSLATE_NOOP("LayerColor", "Magenta"), QColor(0xCC, 0x1A, 0x7E), QColor(0x98, 0x1B, 0x51)},
        {QT_TRANSLATE_NOOP("LayerColor", "Fuchsia"), QColor(0xB0, 0x14, 0xC0), QColor(0x71, 0x0F, 0x74)},
        {QT_TRANSLATE_NOOP("LayerColor", "Violet"), QColor(0x91, 0x76, 0xD5), QColor(0x5D, 0x3F, 0x8E)},
        {QT_TRANSLATE_NOOP("LayerColor", "Gris"), QColor(0x9C, 0x9C, 0x9C), QColor(0x57, 0x57, 0x57)},
    }};
    return colors;
}

inline QString layerColorName(int i) { return QCoreApplication::translate("LayerColor", layerColors()[static_cast<size_t>(i)].name); }

inline QIcon layerColorIcon(int i)
{
    QPixmap swatch(24, 24);
    swatch.setDevicePixelRatio(2);
    swatch.fill(Qt::transparent);
    QPainter p(&swatch);
    p.setRenderHint(QPainter::Antialiasing);
    if (i == 0) {
        p.setPen(QColor(0x9c, 0x9c, 0x9c));
        p.drawEllipse(QRectF(0.5, 0.5, 11, 11));
        p.drawLine(2, 10, 10, 2);
    } else {
        p.setPen(Qt::NoPen);
        p.setBrush(layerColors()[static_cast<size_t>(i)].swatch);
        p.drawEllipse(QRectF(0, 0, 12, 12));
    }
    return QIcon(swatch);
}

// Les pointillés animés d'un contour de sélection, les mêmes dans l'image et dans Sélectionner et masquer
#pragma once

#include "core/mask.h"

#include <QBrush>
#include <QImage>
#include <QPainter>
#include <QTransform>

#include <cmath>

inline constexpr int kAntsStepMs = 120; // un pas de l'animation, sur un cycle de huit

// Pointillés du contour de sélection : rayures diagonales noires et blanches, décalées pour l'animation.
// Sur un trait d'un pixel, horizontal ou vertical, elles donnent des tirets de quatre pixels.
inline QBrush antsBrush()
{
    QImage im(8, 8, QImage::Format_RGB32);
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) im.setPixel(x, y, ((x + y) & 7) < 4 ? 0xff000000u : 0xffffffffu);
    return QBrush(im);
}

// À une échelle d'affichage comme 125 % ou 150 %, un point n'est pas un nombre entier de pixels : un bord du contour aurait 2 pixels
// et le suivant 1. Les pointillés se tracent donc en pixels de l'appareil, tous de la même épaisseur, avec des tirets de
// quatre fois l'épaisseur (PhotoCraft #7489). Vue tournée : comme avant, en points
struct AntsScale {
    QTransform to; // des points de la vue à ceux où l'on trace
    int line = 1;
    double unit = 1;
    explicit AntsScale(QPainter& p)
    {
        const QTransform device = p.deviceTransform();
        if (device.type() > QTransform::TxScale || device.m11() <= 1 || device.m11() != device.m22()) return;
        to = device;
        unit = device.m11();
        line = static_cast<int>(std::ceil(unit - 1e-6));
        p.setWorldTransform(device.inverted(), true);
    }
    QBrush brush() const
    {
        QBrush b = antsBrush();
        b.setTransform(QTransform::fromScale(line, line));
        return b;
    }
    QRect edge(const img::Edge& e, double zoom, QPointF offset) const { return edge(QPointF(e.x0, e.y0), QPointF(e.x1, e.y1), zoom, offset); }
    QRect edge(QPointF from, QPointF until, double zoom, QPointF offset) const
    {
        const QPointF a = to.map(from * zoom + offset), b = to.map(until * zoom + offset);
        const int x0 = static_cast<int>(std::floor(a.x())), y0 = static_cast<int>(std::floor(a.y()));
        const int x1 = static_cast<int>(std::floor(b.x())), y1 = static_cast<int>(std::floor(b.y()));
        return {x0, y0, x1 - x0 + line, y1 - y0 + line};
    }
};

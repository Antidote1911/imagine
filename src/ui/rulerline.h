// Dessin et contrainte angulaire de l’outil Règle et de la règle temporaire d’Analyse.
#pragma once

#include <QPainter>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

// Maj : au pas de 45° le plus proche, sans jamais allonger la règle ; en biais, le plus petit des deux écarts (PhotoCraft #11985)
inline QPointF constrainRulerPoint(QPointF origin, QPointF point)
{
    const QPointF v = point - origin;
    const int step = static_cast<int>(std::lround(std::atan2(v.y(), v.x()) / (std::numbers::pi / 4))) & 3;
    if (step == 0) return origin + QPointF(v.x(), 0);
    if (step == 2) return origin + QPointF(0, v.y());
    const double leg = std::min(std::abs(v.x()), std::abs(v.y()));
    return origin + QPointF(std::copysign(leg, v.x()), std::copysign(leg, v.y()));
}

inline void drawRulerLine(QPainter& p, QPointF a, QPointF b, std::optional<QPointF> protractor = {})
{
    p.setRenderHint(QPainter::Antialiasing);
    const auto line = [&p](QPointF from, QPointF to) {
        p.setPen(QPen(QColor(0, 0, 0, 160), 3));
        p.drawLine(from, to);
        p.setPen(QPen(QColor(255, 255, 255, 230), 1));
        p.drawLine(from, to);
    };
    const auto cross = [&](QPointF c) {
        line(c + QPointF(-5, 0), c + QPointF(5, 0));
        line(c + QPointF(0, -5), c + QPointF(0, 5));
    };
    line(a, b);
    cross(a);
    cross(b);
    if (protractor) {
        const QPointF q = *protractor;
        line(a, q);
        cross(q);
    }
}

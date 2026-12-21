// Dessin et contrainte angulaire de l’outil Règle et de la règle temporaire d’Analyse.
#pragma once

#include <QPainter>

#include <cmath>
#include <numbers>
#include <optional>

inline QPointF constrainRulerPoint(QPointF origin, QPointF point)
{
    const QPointF v = point - origin;
    const double len = std::hypot(v.x(), v.y());
    constexpr double step = std::numbers::pi / 4;
    const double a = std::round(std::atan2(v.y(), v.x()) / step) * step;
    return origin + QPointF(len * std::cos(a), len * std::sin(a));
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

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
    // Une règle simple n'a pas de marque à ses bouts ; un rapporteur, un point au sommet et une croix au bout de sa branche
    // (PhotoCraft #11988)
    line(a, b);
    if (protractor) {
        const QPointF q = *protractor;
        line(a, q);
        line(q + QPointF(-5, 0), q + QPointF(5, 0));
        line(q + QPointF(0, -5), q + QPointF(0, 5));
        p.setPen(QPen(QColor(0, 0, 0, 160), 1));
        p.setBrush(QColor(255, 255, 255, 230));
        p.drawEllipse(a, 3, 3);
        p.setBrush(Qt::NoBrush);
    }
}

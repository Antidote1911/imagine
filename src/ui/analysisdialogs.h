// Boîtes de dialogue du menu Image › Analyse, dans la disposition de Photoshop : Échelle de mesure, Sélectionner des
// points de données, Marqueur d'échelle de mesure.
#pragma once

#include "core/measure.h"

#include <QString>
#include <functional>
#include <optional>

class CanvasWidget;
class QDialog;
class QWidget;

// Image › Analyse › Définir l'échelle de mesure › Personnalisé…
QDialog* measurementScaleDialog(CanvasWidget* canvas, std::function<void(const img::MeasurementScale&)> apply);

// Image › Analyse › Sélectionner des points de données › Personnalisé… : modifie points si OK
bool askDataPoints(QWidget* parent, std::array<bool, img::kDataPointCount>& points);

// Image › Analyse › Placer le marqueur d'échelle…
struct ScaleMarkerOptions {
    double length = 0;     // en unités logiques
    QString family;        // police
    double fontSize = 12;  // en points
    bool showText = true;
    bool textTop = false;  // Position du texte : Haut ou Bas
    bool white = false;    // Couleur : Noir ou Blanc
};
std::optional<ScaleMarkerOptions> askScaleMarker(QWidget* parent, const img::Document& doc, ScaleMarkerOptions start);

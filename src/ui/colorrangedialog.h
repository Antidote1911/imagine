// Boîte Sélection › Plage de couleurs, dans la disposition de Photoshop : Sélection, Détecter les visages,
// Groupes de couleurs localisés, Tolérance, Plage, aperçu (Sélection ou Image), Aperçu de la sélection,
// pipettes (échantillon, ajouter, soustraire), Inverser.
#pragma once

#include "core/colorrange.h"

#include <QColor>
#include <optional>

class QWidget;
class CanvasWidget;

// Les pipettes lisent le composite original. La vue ne reçoit que le masque temporaire.
std::optional<img::ColorRangeOptions> askColorRange(QWidget* parent, CanvasWidget* canvas, const QColor& first);

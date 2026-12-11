// Boîte Sélection › Plage de couleurs, dans la disposition de Photoshop : Sélection, Détecter les visages,
// Groupes de couleurs localisés, Tolérance, Plage, aperçu (Sélection ou Image), Aperçu de la sélection,
// pipettes (échantillon, ajouter, soustraire), Inverser.
#pragma once

#include "core/colorrange.h"

#include <QColor>
#include <QImage>
#include <optional>

class QWidget;

// composite : l'image fusionnée du document (RGBA prémultipliée) ; first : la couleur de départ des couleurs
// échantillonnées (la couleur de premier plan, comme Photoshop)
std::optional<img::ColorRangeOptions> askColorRange(QWidget* parent, const QImage& composite, const QColor& first);

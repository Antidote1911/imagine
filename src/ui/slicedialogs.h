// Boîtes de dialogue des tranches : Options de tranche et Diviser la tranche, comme dans Photoshop
#pragma once

#include "core/slices.h"

#include <QSize>

#include <functional>
#include <optional>
#include <vector>

class QWidget;

// Options de tranche : type, nom, URL, cible, texte du message, balise Alt, dimensions, couleur d'arrière-plan ;
// pour « Aucune image », le texte de la cellule et son alignement
std::optional<img::Slice> askSliceOptions(QWidget* parent, const img::Slice& slice, QSize document);

// Diviser la tranche : coupures intérieures (xs depuis le bord gauche, ys depuis le haut) ; preview reçoit les
// coupures à chaque changement tant que « Aperçu » est cochée
struct SliceCuts {
    std::vector<int> xs, ys;
};
std::optional<SliceCuts> askDivideSlice(QWidget* parent, QSize slice, const std::function<void(const SliceCuts&)>& preview);

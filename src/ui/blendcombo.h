// Liste des modes de fusion, dans l'ordre et avec les groupes du menu de Photoshop. La même liste sert au
// panneau Calques, à la boîte Remplir et aux barres d'options du pot de peinture et du dégradé.
#pragma once

#include "core/blend.h"

class QComboBox;

void fillBlendModes(QComboBox* combo);
// Groupe : « Passe-transmission » en tête de liste ; sinon retiré. Pour une liste déjà remplie.
void setPassThroughOffered(QComboBox* combo, bool offered);
img::BlendMode blendModeOf(const QComboBox* combo);
void selectBlendMode(QComboBox* combo, img::BlendMode mode);

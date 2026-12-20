// Réglages d'image appliqués en filtres dynamiques. Un contenu imbriqué, l'historique ou un
// fichier relu sans fenêtre doivent pouvoir refaire le même calcul que la boîte de réglage.
#pragma once

#include "adjust.h"
#include "smartobject.h"

namespace img {

std::string smartAdjustmentValue(const Adjustment& adjustment);
std::optional<Adjustment> storedSmartAdjustment(const std::vector<std::string>& values);
PlaneFilter recordedAdjustmentFilter(const SmartFilter& filter);
// Photoshop n'enregistre le filtre Tons foncés/Tons clairs sans descripteur qu'aux valeurs par défaut.
std::optional<ShadowsHighlights> smartShadows(const SmartFilter& filter);
bool defaultSmartShadows(const SmartFilter& filter);

} // namespace img

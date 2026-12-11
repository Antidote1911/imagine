// Filtre › Correction de l'objectif… (Ctrl+Maj+R) : la boîte de Photoshop, avec sa vue d'aperçu, ses outils
// (Suppression de la déformation, Redressement, Déplacement de la grille, Main, Zoom) et ses onglets Correction
// automatique et Personnalisé. Calcul : core/lens.h.
#pragma once

#include "filterdialogs.h"

#include "core/lens.h"

#include <optional>

class QDialog;

std::optional<LastFilter> runLensCorrection(QWidget* parent, Session* session);

// Pour les tests : la boîte ouverte et les réglages qu'elle appliquerait
QDialog* currentLensDialog();
img::LensCorrection currentLensSettings();

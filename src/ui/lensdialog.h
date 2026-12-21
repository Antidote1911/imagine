// Filtre › Correction de l'objectif… (Ctrl+Maj+R) : la boîte de Photoshop, avec sa vue d'aperçu, ses outils
// (Suppression de la déformation, Redressement, Déplacement de la grille, Main, Zoom) et ses onglets Correction
// automatique et Personnalisé. Calcul : core/lens.h.
#pragma once

#include "filterdialogs.h"

#include "core/lens.h"

#include <optional>

class QDialog;

std::optional<LastFilter> runLensCorrection(QWidget* parent, Session* session);

// Le préréglage complet comprend le profil LCP ou Lensfun. La reconstruction ne consulte aucun fichier.
std::string captureLensCorrection();
bool restoreLensCorrection(const std::vector<std::string>& values);
std::optional<FilterFn> recordedLensCorrection(const std::vector<std::string>& values);

// Pour les tests : la boîte ouverte et les réglages qu'elle appliquerait
QDialog* currentLensDialog();
img::LensCorrection currentLensSettings();

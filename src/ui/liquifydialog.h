// Filtre › Fluidité… (Ctrl+Maj+X) : l'espace de travail de Photoshop, outils à gauche, aperçu au centre, panneau
// Propriétés à droite (Options de la forme, Fluidité de visage, Options de chargement du maillage, Options du
// masque, Options d'affichage, Options de reconstruction de la forme). Le calcul est celui de PhotoCraft
// (core/liquify.h).
#pragma once

#include "filterdialogs.h"

#include <optional>

class QWidget;
class Session;

std::optional<LastFilter> runLiquify(QWidget* parent, Session* session);
// Le calcul d'un filtre dynamique Fluidité, d'après ses réglages gardés ; vide s'ils sont illisibles
Session::Filter recordedLiquify(const std::vector<std::string>& values);

// Pour les tests : la dernière boîte ouverte (nullptr hors de runLiquify)
class LiquifyDialog;
LiquifyDialog* currentLiquifyDialog();

#pragma once

#include "core/adjust.h"
#include "core/cameraraw.h"
#include "core/document.h"

#include <QString>

#include <functional>
#include <optional>

class QWidget;
class Session;

// Calque de réglage Développement RAW (PhotoCraft #1755) : ses réglages sont ceux de la fenêtre du filtre

// Ce que reçoit le calque de réglage index, fondu en un seul calque, avec les couleurs du document. Hors du fil de l'interface
img::Document belowAdjustment(img::Document doc, int index);

// La fenêtre du filtre, sur cette image ; les réglages d'OK, sans la courbe du document
std::optional<img::CameraRaw> askDevelopLayer(QWidget* parent, img::Document below, const img::Adjustment& current);

// Dans le panneau Propriétés : combien de réglages sont posés, et le bouton qui ouvre la fenêtre (grisé, avec sa raison, si refusal)
void runDevelopLayer(QWidget* host, Session* session, const QString& refusal, std::function<void()> open);

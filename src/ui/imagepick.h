// Prélèvement sur l'image pendant une boîte de réglage (pipettes de Niveaux et de Courbes) : la boîte peut être
// modale et bloquer la fenêtre de l'image ; une fenêtre surgissante transparente, posée sur la vue, reçoit alors
// les clics (une fenêtre surgissante n'est pas bloquée par la boîte qui l'ouvre).
#pragma once

#include <QPoint>
#include <QRect>

#include <functional>
#include <optional>

class QWidget;

namespace imagepick {

// Fournis par la fenêtre principale
struct Source {
    std::function<QRect()> viewRect;                              // la vue de l'image, en coordonnées de l'écran
    std::function<std::optional<QPoint>(QPoint global)> docPoint; // le pixel du document sous ce point de l'écran
    std::function<int()> sampleSize;                              // « Taille d'échantillonnage » de la Pipette
};
void setSource(Source s);
int sampleSize();

// Arme la prise : chaque clic sur la vue appelle picked (pixel du document) ; Échap, un clic hors de la vue ou
// stop() l'arrêtent, puis ended est appelé
void start(QWidget* owner, std::function<void(QPoint)> picked, std::function<void()> ended);
void stop();
bool active();
// Pour les tests : un clic à ce point de l'écran
void clickAt(QPoint global);

} // namespace imagepick

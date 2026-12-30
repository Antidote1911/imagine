// Prélèvement sur l'image pendant une boîte de réglage (pipettes de Niveaux et de Courbes) : la boîte peut être
// modale et bloquer la fenêtre de l'image ; une fenêtre surgissante transparente, posée sur la vue, reçoit alors
// les clics (une fenêtre surgissante n'est pas bloquée par la boîte qui l'ouvre).
#pragma once

#include <QCursor>
#include <QPoint>
#include <QPointF>
#include <QRect>

#include <functional>
#include <optional>

class QKeyEvent;
class QObject;
class QWidget;
class QPainter;
class ColorPickerDialog;

namespace imagepick {

// Fournis par la fenêtre principale
struct Source {
    std::function<QRect()> viewRect;                              // la vue de l'image, en coordonnées de l'écran
    std::function<std::optional<QPoint>(QPoint global)> docPoint; // le pixel du document sous ce point de l'écran
    std::function<int()> sampleSize;                              // « Taille d'échantillonnage » de la Pipette
    std::function<std::optional<QPointF>(QPoint global)> docPointF; // le point du document, sans arrondi
    std::function<QWidget*()> view;                               // la vue (reçoit la molette pendant un glisser)
    std::function<bool(const QKeyEvent&)> viewKey = {};           // une touche de zoom ou d'épreuve, prise par la vue
    std::function<bool()> precise = {};                           // Préférences › Curseurs › Autres curseurs : Précis
    std::function<void(ColorPickerDialog&)> colorPicker = {};     // un clic sur l'image donne sa couleur à ce sélecteur
};
void setSource(QObject* owner, Source s); // jusqu'à la destruction de owner ; la fenêtre précédente reprend alors la main
int sampleSize();
void samplesImage(ColorPickerDialog& picker); // à appeler avant de l'ouvrir
// Le curseur de la fenêtre que rend attachPick : une pipette, qui devient la croix avec « Autres curseurs : Précis » (Verr. maj
// inverse, PhotoCraft #9836), ou un autre curseur, que rien ne remplace
void setPipette(QWidget* pick, const QCursor& own);
void setPlainCursor(QWidget* pick, const QCursor& cursor);
QWidget* view(); // la vue de l'image active, ou nullptr

// Les touches du clic suivent celui-ci, même si la prise de focus d'une fenêtre a changé le clavier.
using Pick = std::function<void(QPoint, Qt::KeyboardModifiers)>;

// Arme la prise : chaque clic sur la vue appelle picked (pixel du document) ; Échap, un clic hors de la vue ou
// stop() l'arrêtent, puis ended est appelé
// dragged : le glisser qui suit un clic, en pixels de l'écran depuis lui
void start(QWidget* owner, Pick picked, std::function<void()> ended, std::function<void(QPoint, Qt::KeyboardModifiers)> dragged = {});
void stop();
bool active();
void setEmbedded(bool on); // pour les tests : la fenêtre de prise fille de celle de l'image, comme sous Wayland
// Pour les tests : un clic à ce point de l'écran
void clickAt(QPoint global, Qt::KeyboardModifiers mods = {}, QPoint dragged = {});

// Glisser sur la vue pendant une boîte modale (motif d'un Remplissage de motif, PhotoCraft #12834) : une fenêtre
// transparente rattachée à la boîte, posée sur la vue, reçoit le bouton gauche ; la molette passe à la vue. Elle
// reste tant que la boîte est ouverte ; enabled dit si un glisser peut commencer. Points en pixels du document
struct Drag {
    std::function<bool()> enabled;
    std::function<void(QPointF, Qt::KeyboardModifiers)> press;
    std::function<void(QPointF)> move, release;
    std::function<void(QPainter&)> paint = {}; // poignées en coordonnées de la vue
    std::function<QCursor(QPointF)> cursor = {};
};
// Ce qu'aucun champ de la boîte n'a pris : zoom, Épreuvage et Couleurs non imprimables agissent sur l'image (PhotoCraft #14022)
void takeViewKeys(QWidget* dialog);
QWidget* attachDrag(QWidget* dialog, Drag d);
void placeBeside(QWidget* dialog, QWidget* view);
// Pipette disponible tant que la boîte reste ouverte, sans intercepter les clics dans celle-ci.
// menu : le clic droit sur l'image (pixel du document, point de l'écran) ; sans lui, il ne fait rien
QWidget* attachPick(QWidget* dialog, Pick picked, std::function<void(QPoint, QPoint)> menu = {}); // la fenêtre dont la boîte peut régler le curseur
// De même, et le glisser continue le prélèvement (pixel du document, point de l'écran)
QWidget* attachEyedropper(QWidget* dialog, std::function<void(QPoint, QPoint)> picked, std::function<void(QPoint, QPoint)> menu = {});
// Pour les tests : un glisser de a à b (points de l'écran) sur la fenêtre de la boîte
void dragAt(QWidget* dialog, QPoint from, QPoint to, Qt::KeyboardModifiers mods = {});

} // namespace imagepick

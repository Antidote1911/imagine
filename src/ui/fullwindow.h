// Espaces de travail plein écran (Fluidité, Galerie de filtres), comme ceux de PhotoCraft : la boîte couvre la fenêtre
// d'Imagine, une ligne de titre en haut (nom, calque, zoom). Paliers de zoom et règle de la molette communs.
#pragma once

#include <QPointF>
#include <QString>

class QDialog;
class QWheelEvent;

namespace fullwindow {

// Couvre la fenêtre du parent et la suit ; ajoute la ligne de titre au-dessus du contenu (disposition déjà posée). Sans
// fenêtre visible derrière, une taille ordinaire
void cover(QDialog* dialog);
// « Fluidité (Calque 1, 66,67 %) » ; les points de suspension du nom de la commande tombent
QString title(QString name, const QString& subject, double zoom);
// « 66,67 % » : deux décimales au plus
QString percent(double zoom);
constexpr double kMaxFit = 4; // Ctrl+0 et l'ouverture agrandissent une petite image jusqu'à 400 %
// Molette : facteur de zoom (Alt, ou sans Alt avec la préférence « Zoom avec la molette de défilement »), sinon 1 et le
// défilement dans pan (Ctrl : horizontal)
double wheel(const QWheelEvent* e, bool wheelZooms, QPointF& pan);

} // namespace fullwindow

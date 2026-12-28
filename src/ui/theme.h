#pragma once

class QApplication;
class QColor;
class QKeySequence;
class QString;

namespace theme {

// Sans couleur choisie, les tracés suivent l'accent du thème.
QColor pathColor(const QColor& chosen);
// Style Fusion sombre, appliqué à toute l'application.
void apply(QApplication& app);
// Un raccourci tel qu'il se montre : hors du Mac, Alt puis Maj puis Ctrl, comme Photoshop (PhotoCraft #14549)
QString shownKeys(const QKeySequence& keys);
// Complément de style pour les panneaux ancrables (Qt Advanced Docking System).
QString dockStyleSheet();

} // namespace theme

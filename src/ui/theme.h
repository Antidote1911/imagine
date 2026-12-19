#pragma once

class QApplication;
class QColor;
class QString;

namespace theme {

// Sans couleur choisie, les tracés suivent l'accent du thème.
QColor pathColor(const QColor& chosen);
// Style Fusion sombre, appliqué à toute l'application.
void apply(QApplication& app);
// Complément de style pour les panneaux ancrables (Qt Advanced Docking System).
QString dockStyleSheet();

} // namespace theme

#pragma once

class QApplication;
class QString;

namespace theme {

// Style Fusion sombre, appliqué à toute l'application.
void apply(QApplication& app);
// Complément de style pour les panneaux ancrables (Qt Advanced Docking System).
QString dockStyleSheet();

} // namespace theme

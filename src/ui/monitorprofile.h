// Profil ICC que le bureau donne à l'écran, pour Couleurs… › Profil du moniteur › Automatique (PhotoCraft #569, #2963).
// Sous Linux, colord le donne pour chaque sortie d'une session X11 ; sous Wayland, le compositeur l'applique déjà lui-même.
#pragma once
#include "core/color.h"

#include <QString>

#include <functional>

class QWidget;
#ifdef IMAGINE_COLORD
class QDBusConnection;
#endif

namespace monitorprofile {

#ifdef IMAGINE_COLORD
// Le profil de cette sortie (« DP-1 ») ; nul sans colord, sans profil, ou si deux moniteurs de ce nom en ont chacun un autre
img::IccProfilePtr fromColord(const QDBusConnection& bus, const QString& service, const QString& output);
#endif
QString name(); // nom du profil lu ; vide si l'affichage reste en sRVB
// Lit le profil de l'écran de la fenêtre quand elle s'affiche, change d'écran ou revient au premier plan ; changed quand il change
void watch(QWidget* window, std::function<void()> changed);

} // namespace monitorprofile

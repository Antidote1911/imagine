// Touches tenues au lancement (PhotoCraft launch_keys.rs, #25984) : Ctrl+Alt ouvre les disques de travail. La fenêtre
// n'a pas encore le clavier : l'état se demande au système, ce que seuls X11 et Windows permettent.
#pragma once

#include <QString>

namespace launchkeys {
// Faux sous Wayland, XWayland compris : il n'apprend les touches qu'avec le clavier
bool supported(const QString& platform, bool waylandSession);
bool supported();
bool ctrlAltHeld();
}

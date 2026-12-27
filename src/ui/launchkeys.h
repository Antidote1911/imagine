// Touches tenues au lancement : Ctrl+Alt ouvre les disques de travail, Ctrl+Alt+Maj propose de réinitialiser
// les préférences. La fenêtre n'a pas encore le clavier, seuls X11 et Windows donnent l'état des touches.
#pragma once

#include <QDir>
#include <QLockFile>

namespace launchkeys {
// Faux sous Wayland, XWayland compris : il n'apprend les touches qu'avec le clavier
bool supported(const QString& platform, bool waylandSession);
bool supported();
bool ctrlAltHeld();
bool resetHeld();

// Plusieurs instances peuvent travailler ensemble. Seule la réinitialisation demande qu'elles aient toutes quitté.
class PreferencesSession {
public:
    explicit PreferencesSession(const QString& folder);
    enum class Result { Ready, Reset, Busy, Error };
    Result start(bool requestReset);

private:
    QDir dir_;
    QLockFile running_;
};
}

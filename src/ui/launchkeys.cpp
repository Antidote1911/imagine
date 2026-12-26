#include "launchkeys.h"

#include <QGuiApplication>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace launchkeys {

bool supported(const QString& platform, bool waylandSession)
{
    return platform == QLatin1String("windows") || (platform == QLatin1String("xcb") && !waylandSession);
}

bool supported()
{
    return supported(QGuiApplication::platformName(),
                     qEnvironmentVariableIsSet("WAYLAND_DISPLAY") || qEnvironmentVariable("XDG_SESSION_TYPE") == QLatin1String("wayland"));
}

bool ctrlAltHeld()
{
    if (!supported()) return false;
#ifdef Q_OS_WIN
    const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    // AltGr seul se lit comme Ctrl gauche et Alt droite : il ne compte pas
    const bool altGrOnly = !down(VK_LMENU) && !down(VK_RCONTROL);
    return down(VK_CONTROL) && down(VK_MENU) && !altGrOnly && !down(VK_SHIFT);
#else
    const Qt::KeyboardModifiers held = QGuiApplication::queryKeyboardModifiers();
    return (held & (Qt::ControlModifier | Qt::AltModifier)) == (Qt::ControlModifier | Qt::AltModifier) && !(held & Qt::ShiftModifier);
#endif
}

}

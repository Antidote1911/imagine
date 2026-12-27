#include "launchkeys.h"
#include "preferences.h"

#include <QGuiApplication>
#include <QMessageBox>
#include <QUuid>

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

bool resetHeld()
{
    if (!supported()) return false;
#ifdef Q_OS_WIN
    // AltGr + Maj sert à saisir des caractères : seul Alt gauche compte (PhotoCraft #29434).
    const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; };
    return down(VK_CONTROL) && down(VK_LMENU) && down(VK_SHIFT);
#else
    constexpr auto keys = Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier;
    return (QGuiApplication::queryKeyboardModifiers() & keys) == keys;
#endif
}

PreferencesSession::PreferencesSession(const QString& folder)
    : dir_(folder), running_(dir_.filePath(QStringLiteral("session-%1.lock").arg(QUuid::createUuid().toString(QUuid::WithoutBraces))))
{
}

PreferencesSession::Result PreferencesSession::start(bool requestReset)
{
    // Une autre fenêtre pourrait réécrire ses réglages à sa fermeture. Garder l'entrée jusqu'à la réponse, puis
    // le seul verrou de notre fenêtre jusqu'à sa fermeture. QLockFile reconnaît aussi les sessions interrompues.
    if (!dir_.mkpath(QStringLiteral(".")) || (requestReset && !dir_.isReadable())) return Result::Error;
    QLockFile entry(dir_.filePath(QStringLiteral("startup.lock")));
    entry.setStaleLockTime(0);
    if (!entry.tryLock(1000)) return entry.error() == QLockFile::LockFailedError ? Result::Busy : Result::Error;
    if (requestReset) {
        for (const QString& name : dir_.entryList({QStringLiteral("session-*.lock")}, QDir::Files)) {
            QLockFile other(dir_.filePath(name));
            other.setStaleLockTime(0);
            if (!other.tryLock()) return other.error() == QLockFile::LockFailedError ? Result::Busy : Result::Error;
        }
    }
    running_.setStaleLockTime(0);
    if (!running_.tryLock()) return Result::Error;
    if (!requestReset) return Result::Ready;

    QMessageBox box(QMessageBox::Warning, QStringLiteral("Imagine"),
                    QCoreApplication::translate("main", "Réinitialiser toutes les préférences d’Imagine ? Les fichiers récents, les paramètres prédéfinis et les jeux de raccourcis enregistrés seront conservés."),
                    QMessageBox::Yes | QMessageBox::No);
    box.setObjectName(QStringLiteral("resetOnStartupConfirm"));
    box.setDefaultButton(QMessageBox::No);
    if (box.exec() != QMessageBox::Yes) return Result::Ready;
    return resetSavedSettings() ? Result::Reset : Result::Error;
}

}

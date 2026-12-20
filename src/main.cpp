#include "i18n.h"
#include "diagnostics.h"
#include "kys.h"
#include "mainwindow.h"
#include "theme.h"

#include <QIcon>
#include <QDir>
#include <QFile>
#include <QApplication>
#include <QCommandLineParser>
#include <QImageReader>
#include <QSurfaceFormat>
#include <QSettings>
#include <QScopeGuard>
#include <QMessageBox>
#include <QTimer>

int main(int argc, char** argv)
{
    // Surface OpenGL en 8 bits par couche : sans tailles demandées, le pilote peut choisir une surface 16 bits
    // (RGB565) pour la fenêtre, et l'image comme l'ombre s'affichent alors en paliers de 8 niveaux.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setRedBufferSize(8);
    format.setGreenBufferSize(8);
    format.setBlueBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QApplication app(argc, argv);
    // Dans les distributions portables, les décodeurs libheif accompagnent le programme.
    if (!qEnvironmentVariableIsSet("LIBHEIF_PLUGIN_PATH")) {
        const QDir bin(QCoreApplication::applicationDirPath());
        for (const auto& relative : {QStringLiteral("../lib/libheif"), QStringLiteral("libheif")}) {
            const QDir codecs(bin.absoluteFilePath(relative));
            if (!codecs.exists()) continue;
            qputenv("LIBHEIF_PLUGIN_PATH", QFile::encodeName(codecs.canonicalPath()));
            break;
        }
    }
    QApplication::setOrganizationName(QStringLiteral("Imagine"));
    QApplication::setApplicationName(QStringLiteral("Imagine"));
    QApplication::setApplicationVersion(QStringLiteral(IMAGINE_VERSION));
    // Lien avec le fichier .desktop installé (icône et nom dans la barre des tâches sous Wayland)
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.antidote1911.Imagine"));
    QIcon icon;
    for (int size : {16, 32, 48, 64, 128, 256, 512}) icon.addFile(QStringLiteral(":/app/imagine-%1.png").arg(size), QSize(size, size));
    QApplication::setWindowIcon(icon);
    QImageReader::setAllocationLimit(4096); // Mo : les grandes photos dépassent la limite par défaut de Qt

    i18n::install(app); // langue choisie dans Préférences › Interface (sinon celle du système)
    theme::apply(app);

    QCommandLineParser parser;
    parser.setApplicationDescription(QCoreApplication::translate("main", "Imagine — éditeur d'images à calques"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QCoreApplication::translate("main", "fichiers"), QCoreApplication::translate("main", "Images à ouvrir."),
                                 QCoreApplication::translate("main", "[fichiers…]"));
    // Pour les essais : enregistre une capture de la fenêtre puis quitte.
    const QCommandLineOption screenshot(QStringLiteral("capture"), QCoreApplication::translate("main", "Enregistre une capture de la fenêtre puis quitte."),
                                        QCoreApplication::translate("main", "fichier.png"));
    parser.addOption(screenshot);
    // Fichier › Automatisation › Créer un droplet… : le lanceur d'un droplet passe son fichier et les fichiers déposés
    const QCommandLineOption droplet(QStringLiteral("droplet"), QCoreApplication::translate("main", "Exécute un droplet sur les fichiers donnés."),
                                     QCoreApplication::translate("main", "droplet"));
    parser.addOption(droplet);
    parser.process(app);

    const bool diagnostic = QSettings().value(QStringLiteral("prefs/crashReports"), false).toBool();
    const bool started = diagnostic && diagnostics::start();
    const auto stop = qScopeGuard([] { diagnostics::stop(); });
    const bool interactive = !parser.isSet(screenshot) && !parser.isSet(droplet);
    const auto recovered = interactive && diagnostic ? diagnostics::recover() : QStringList{};
    MainWindow window;
    window.show();
    diagnostics::graphicsReady();
    if (interactive && diagnostic && !started)
        QMessageBox::warning(&window, QCoreApplication::translate("main", "Diagnostic"), QCoreApplication::translate("main", "Impossible de démarrer le journal de diagnostic. Vérifiez les droits d’écriture et l’espace disponible."));
    if (interactive && !recovered.isEmpty())
        QTimer::singleShot(0, &window, [&window, file = recovered.last()] { diagnostics::showReports(&window, file); });
    window.fireScriptEvent(QStringLiteral("startApplication"));
    if (parser.isSet(droplet)) {
        const QString path = parser.value(droplet);
        const QStringList files = parser.positionalArguments();
        QTimer::singleShot(0, &window, [&window, path, files] { window.runDroplet(path, files); });
    } else {
        for (const QString& path : parser.positionalArguments()) window.openFile(path);
        if (!parser.isSet(screenshot))
            QTimer::singleShot(0, &window, [&window] { window.offerPhotoshopShortcuts(kys::liveSet); });
    }

    if (parser.isSet(screenshot)) {
        QTimer::singleShot(700, &window, [&] {
            window.grab().save(parser.value(screenshot));
            QApplication::exit(0);
        });
    }
    return QApplication::exec();
}

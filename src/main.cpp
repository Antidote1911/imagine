#include "mainwindow.h"
#include "theme.h"

#include <QIcon>
#include <QApplication>
#include <QCommandLineParser>
#include <QHash>
#include <QImageReader>
#include <QSurfaceFormat>
#include <QTimer>
#include <QTranslator>

#include <cstring>

namespace {

// Les textes d'Imagine sont écrits en français ; ceux des panneaux ancrables (Qt Advanced Docking System)
// sont en anglais : ce traducteur fournit leur version française (comme dans DollyDbg).
class AdsFrench : public QTranslator {
public:
    using QTranslator::QTranslator;
    QString translate(const char* context, const char* sourceText, const char*, int) const override
    {
        if (!context || !sourceText || (std::strncmp(context, "ads::", 5) != 0 && std::strcmp(context, "QObject") != 0)) return {};
        static const QHash<QByteArray, QString> fr{
            {"Bottom", QStringLiteral("Bas")},
            {"Close", QStringLiteral("Fermer")},
            {"Close Active Tab", QStringLiteral("Fermer l'onglet actif")},
            {"Close Group", QStringLiteral("Fermer le groupe")},
            {"Close Other Groups", QStringLiteral("Fermer les autres groupes")},
            {"Close Others", QStringLiteral("Fermer les autres")},
            {"Close Tab", QStringLiteral("Fermer l'onglet")},
            {"Detach", QStringLiteral("Détacher")},
            {"Detach Group", QStringLiteral("Détacher le groupe")},
            {"Left", QStringLiteral("Gauche")},
            {"List All Tabs", QStringLiteral("Liste des onglets")},
            {"Minimize", QStringLiteral("Réduire")},
            {"Pin", QStringLiteral("Épingler")},
            {"Pin Active Tab (Press Ctrl to Pin Group)", QStringLiteral("Épingler l'onglet actif (Ctrl : tout le groupe)")},
            {"Pin Group", QStringLiteral("Épingler le groupe")},
            {"Pin Group To...", QStringLiteral("Épingler le groupe sur…")},
            {"Pin To...", QStringLiteral("Épingler sur…")},
            {"Right", QStringLiteral("Droite")},
            {"Show View", QStringLiteral("Afficher le panneau")},
            {"Top", QStringLiteral("Haut")},
            {"Unpin (Dock)", QStringLiteral("Détacher de la bordure (ancrer)")},
        };
        return fr.value(QByteArray(sourceText));
    }
    bool isEmpty() const override { return false; }
};

} // namespace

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
    QApplication::setOrganizationName(QStringLiteral("Imagine"));
    QApplication::setApplicationName(QStringLiteral("Imagine"));
    QApplication::setApplicationVersion(QStringLiteral(IMAGINE_VERSION));
    // Lien avec le fichier .desktop installé (icône et nom dans la barre des tâches sous Wayland)
    QGuiApplication::setDesktopFileName(QStringLiteral("io.github.antidote1911.Imagine"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/app/imagine.svg")));
    QImageReader::setAllocationLimit(4096); // Mo : les grandes photos dépassent la limite par défaut de Qt

    AdsFrench adsFrench;
    QApplication::installTranslator(&adsFrench);
    theme::apply(app);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Imagine — éditeur d'images à calques"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(QStringLiteral("fichiers"), QStringLiteral("Images à ouvrir."), QStringLiteral("[fichiers…]"));
    // Pour les essais : enregistre une capture de la fenêtre puis quitte.
    const QCommandLineOption screenshot(QStringLiteral("capture"), QStringLiteral("Enregistre une capture de la fenêtre puis quitte."),
                                        QStringLiteral("fichier.png"));
    parser.addOption(screenshot);
    parser.process(app);

    MainWindow window;
    window.show();
    for (const QString& path : parser.positionalArguments()) window.openFile(path);

    if (parser.isSet(screenshot)) {
        QTimer::singleShot(700, &window, [&] {
            window.grab().save(parser.value(screenshot));
            QApplication::exit(0);
        });
    }
    return QApplication::exec();
}

#include "i18n.h"
#include "appfolders.h"
#include "diagnostics.h"
#include "kys.h"
#include "launchkeys.h"
#include "mainwindow.h"
#include "presetguard.h"
#include "recovery.h"
#include "remote/appcontrol.h"
#include "singleinstance.h"
#include "theme.h"
#include "ui/imageio.h"
#include "ui/screenfit.h"

#include <QIcon>
#include <QDir>
#include <QFile>
#include <QApplication>
#include <QCommandLineParser>
#include <QImageReader>
#include <QSurfaceFormat>
#include <QSettings>
#include <QStandardPaths>
#include <QScopeGuard>
#include <QMessageBox>
#include <QTimer>
#include <QElapsedTimer>
#include <QHash>
#include <QPointer>
#include <QScreen>
#include <QSet>
#include <algorithm>
#include <cstdio>
#include <QWidget>

namespace {
// Sans attente à la présentation, rien ne limite plus le nombre d'images. Pendant un geste (bouton enfoncé) : au plus
// 240 par seconde et par fenêtre, comme PhotoCraft sans synchronisation verticale (#4472). Le reste du temps : la
// cadence de l'écran, comme avec l'attente. Une demande trop proche de la précédente est remise à plus tard, jamais
// perdue.
class FrameCap : public QObject {
public:
    using QObject::QObject;
    static qint64 gapNs(const QObject* o)
    {
        if (QGuiApplication::mouseButtons() != Qt::NoButton) return 4'000'000;
        const QScreen* screen = static_cast<const QWidget*>(o)->screen();
        const double rate = screen ? screen->refreshRate() : 60;
        return static_cast<qint64>(1e9 / std::clamp(rate, 30.0, 240.0));
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override
    {
        if (e->type() != QEvent::UpdateRequest || replaying_ || !o->isWidgetType()) return false;
        if (!clock_.isValid()) clock_.start();
        const qint64 now = clock_.nsecsElapsed();
        auto it = last_.find(o);
        if (it == last_.end()) {
            connect(o, &QObject::destroyed, this, [this, o] { last_.remove(o); pending_.remove(o); });
            it = last_.insert(o, now - 1'000'000'000);
        }
        if (pending_.contains(o)) return true; // déjà remise à plus tard
        const qint64 wait = gapNs(o) - (now - it.value());
        if (wait <= 0) {
            it.value() = now;
            return false;
        }
        pending_.insert(o);
        QTimer::singleShot(std::chrono::nanoseconds(wait), Qt::PreciseTimer, o, [this, w = QPointer<QObject>(o), o] {
            pending_.remove(o);
            if (!w) return;
            last_[w] = clock_.nsecsElapsed();
            replaying_ = true;
            QEvent request(QEvent::UpdateRequest);
            QCoreApplication::sendEvent(w, &request);
            replaying_ = false;
        });
        return true;
    }

private:
    QElapsedTimer clock_;
    QHash<QObject*, qint64> last_;
    QSet<QObject*> pending_;
    bool replaying_ = false;
};
}

int main(int argc, char** argv)
{
    // Surface OpenGL en 8 bits par couche : sans tailles demandées, le pilote peut choisir une surface 16 bits
    // (RGB565) pour la fenêtre, et l'image comme l'ombre s'affichent alors en paliers de 8 niveaux.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setRedBufferSize(8);
    format.setGreenBufferSize(8);
    format.setBlueBufferSize(8);
    // Sans attente à la présentation : sous Wayland, Qt retient sinon chaque image déjà dessinée jusqu'au
    // rafraîchissement suivant et bloque la souris pendant ce temps, donc un trait a une image de retard de plus.
    // Le compositeur évite les déchirures et cadence les mises à jour. Ailleurs, l'attente les évite : on la garde,
    // sauf si Préférences › Performances › Dessin à faible latence l'enlève (PhotoCraft #1343).
    const bool unpaced = qEnvironmentVariableIsSet("WAYLAND_DISPLAY");
    const appfolders::Place place = appfolders::resolve(appfolders::programDir(argv[0]));
    if (!place.dir.isEmpty()) appfolders::use(place.dir);
    const QSettings saved(QSettings::defaultFormat(), QSettings::UserScope, QStringLiteral("Imagine"), QStringLiteral("Imagine")); // avant QApplication, qui fixe la surface et l'échelle
    if (unpaced || saved.value(QStringLiteral("prefs/lowLatency")).toBool()) format.setSwapInterval(0);
    QSurfaceFormat::setDefaultFormat(format);
    Preferences::applyUiScale(saved.value(QStringLiteral("prefs/uiScale")).toInt());
    QApplication app(argc, argv);
    int code = 0;
    const auto last = qScopeGuard([&code] { imageio::leaveSvg(code); }); // après la fenêtre, avant l'application
    const bool resetKeys = launchkeys::resetHeld();
    if (unpaced && QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) app.installEventFilter(new FrameCap(&app));
    // Dans les distributions portables, les modules libheif accompagnent le programme.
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

    const auto systemTranslators = app.findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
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
    const QCommandLineOption reset(QStringLiteral("reset-preferences"), QCoreApplication::translate("main", "Propose de réinitialiser les préférences avant d’ouvrir la fenêtre."));
    parser.addOption(reset);
    // Fichier › Automatisation › Créer un droplet… : le lanceur d'un droplet passe son fichier et les fichiers déposés
    const QCommandLineOption droplet(QStringLiteral("droplet"), QCoreApplication::translate("main", "Exécute un droplet sur les fichiers donnés."),
                                     QCoreApplication::translate("main", "droplet"));
    parser.addOption(droplet);
    // Pilotage externe (src/remote) : rien n'écoute sans --control
    const auto option = [&](const char* name, const QString& about, const char* value) {
        const QCommandLineOption o(QLatin1String(name), about, QLatin1String(value));
        parser.addOption(o);
        return o;
    };
    const auto control = option("control", QCoreApplication::translate("main", "Laisse un programme de cette machine piloter la fenêtre par ce port de 127.0.0.1, avec un jeton (0 : un port libre)."), "PORT");
    const auto token = option("control-token", QCoreApplication::translate("main", "Le jeton du port, 64 chiffres hexadécimaux (sinon un neuf, écrit sur la sortie d'erreur)."), "64-HEX");
    const auto tokenFile = option("control-token-file", QCoreApplication::translate("main", "Le fichier du jeton, lisible de son seul propriétaire ; créé s'il manque."), "PATH");
    const auto readRoot = option("automation-read-root", QCoreApplication::translate("main", "Un dossier où le pilotage peut lire des fichiers (répétable)."), "DIR");
    const auto writeRoot = option("automation-write-root", QCoreApplication::translate("main", "Le dossier où le pilotage peut écrire des fichiers."), "DIR");
    const QCommandLineOption another(QStringLiteral("new-instance"), QCoreApplication::translate("main", "Ouvre une autre fenêtre d'Imagine au lieu de donner les fichiers à celle qui tourne."));
    parser.addOption(another);
    parser.process(app);
    const bool interactive = !parser.isSet(screenshot) && !parser.isSet(droplet);
    const bool manual = interactive && !parser.isSet(control);
    if (parser.isSet(reset) && !manual) {
        std::fprintf(stderr, "error: %s\n", QCoreApplication::translate("main", "--reset-preferences est incompatible avec --control, --capture et --droplet.").toUtf8().constData());
        return 2;
    }
    remote::Access access;
    quint16 controlPort = 0;
    if (parser.isSet(control)) {
        // Une option donnée l'emporte sur sa variable d'environnement ; tout est vérifié avant d'ouvrir la fenêtre
        const auto given = [&](const QCommandLineOption& o, const char* variable) {
            if (parser.isSet(o)) return parser.values(o);
            const QString v = qEnvironmentVariable(variable).trimmed();
            return v.isEmpty() ? QStringList() : QStringList{v};
        };
        bool ok = false;
        controlPort = parser.value(control).toUShort(&ok);
        const bool own = parser.isSet(token) || parser.isSet(tokenFile);
        access.token = own ? (parser.isSet(token) ? parser.value(token) : QString()) : given(token, "IMAGINE_CONTROL_TOKEN").value(0);
        access.tokenPath = own ? (parser.isSet(tokenFile) ? parser.value(tokenFile) : QString()) : given(tokenFile, "IMAGINE_CONTROL_TOKEN_FILE").value(0);
        access.readRoots = given(readRoot, "IMAGINE_AUTOMATION_READ_ROOT");
        const QStringList write = given(writeRoot, "IMAGINE_AUTOMATION_WRITE_ROOT");
        access.writeRoot = write.value(0);
        QString error;
        remote::Workspace files;
        if (!ok) error = QCoreApplication::translate("main", "--control attend un port de 0 à 65535.");
        else if (write.size() > 1) error = QCoreApplication::translate("main", "--automation-write-root ne se donne qu'une fois.");
        else if (!access.token.isNull() && !access.tokenPath.isNull()) error = QCoreApplication::translate("main", "Donnez --control-token ou --control-token-file, pas les deux.");
        else files.setRoots(access.readRoots, access.writeRoot, error);
        if (!error.isEmpty()) {
            std::fprintf(stderr, "error: %s\n", error.toUtf8().constData());
            return 2;
        }
    } else if (parser.isSet(token) || parser.isSet(tokenFile) || parser.isSet(readRoot) || parser.isSet(writeRoot)) {
        std::fprintf(stderr, "error: %s\n", QCoreApplication::translate("main", "Les options du pilotage demandent --control.").toUtf8().constData());
        return 2;
    }

    // Avant le diagnostic, le chargement des outils et la création de la fenêtre. Un lancement automatique
    // ne pose jamais la question, même si les touches sont tenues (PhotoCraft #29434).
    const bool askReset = manual && (parser.isSet(reset) || resetKeys || launchkeys::resetHeld());
    launchkeys::PreferencesSession session(appfolders::writable(QStandardPaths::AppConfigLocation));
    using Start = launchkeys::PreferencesSession::Result;
    const Start startup = session.start(askReset);
    if (startup == Start::Busy || (askReset && startup == Start::Error)) {
        const QString message = startup == Start::Error ? QCoreApplication::translate("main", "Impossible de réinitialiser les préférences. Vérifiez les droits d’écriture et l’espace disponible.")
                              : askReset ? QCoreApplication::translate("main", "Imagine est déjà ouvert. Les préférences sont inchangées. Quittez Imagine et réessayez.")
                                         : QCoreApplication::translate("main", "Une réinitialisation des préférences est en cours. Réessayez après la confirmation.");
        std::fprintf(stderr, "%s\n", message.toUtf8().constData());
        if (manual) QMessageBox::warning(nullptr, QStringLiteral("Imagine"), message);
        return 1;
    }
    if (startup == Start::Reset && i18n::language() != i18n::savedLanguage()) {
        // Seule la langue avait déjà été lue, pour la question et l'aide en ligne de commande.
        for (auto* t : app.findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly))
            if (!systemTranslators.contains(t)) QApplication::removeTranslator(t);
        i18n::install(app);
        app.setLayoutDirection(QLocale().textDirection());
    }
    // Un fichier ouvert du bureau va dans l'Imagine déjà là. Un mode portable ou des dossiers choisis peuvent servir à plusieurs :
    // chacun a sa fenêtre, comme avec --new-instance (PhotoCraft #3708)
    const bool shared = manual && !askReset && place.dir.isEmpty() && !parser.isSet(another) && qEnvironmentVariableIntValue("IMAGINE_NEW_INSTANCE") == 0;
    SingleInstance single(shared ? SingleInstance::folder() : QString());
    if (shared && single.claim(parser.positionalArguments()) == SingleInstance::Launch::Forwarded) return 0;
    const bool diagnostic = QSettings().value(QStringLiteral("prefs/crashReports"), false).toBool();
    const bool started = diagnostic && diagnostics::start();
    const auto stop = qScopeGuard([] { diagnostics::stop(); });
    const auto recovered = interactive && diagnostic ? diagnostics::recover() : QStringList{};
    MainWindow window;
    screenfit::fitWindow(&window);
    window.firstTool();
    window.show();
    const bool scratchKeys = manual && !askReset && launchkeys::ctrlAltHeld(); // lu ici : plus tôt, ce serait le raccourci du bureau qui lance le programme
    diagnostics::graphicsReady();
    if (parser.isSet(control)) {
        auto* pilot = new remote::AppControl(window);
        QString announce, error;
        if (!pilot->start(controlPort, access, announce, error)) {
            std::fprintf(stderr, "error: %s\n", error.toUtf8().constData());
            return 2;
        }
        std::fprintf(stderr, "%s\n", announce.toUtf8().constData());
    }
    if (interactive && diagnostic && !started)
        QMessageBox::warning(&window, QCoreApplication::translate("main", "Diagnostic"), QCoreApplication::translate("main", "Impossible de démarrer le journal de diagnostic. Vérifiez les droits d’écriture et l’espace disponible."));
    if (interactive && !place.refused.isEmpty())
        QTimer::singleShot(0, &window, [&window, dir = place.refused] {
            QMessageBox::warning(&window, QCoreApplication::translate("main", "Mode portable"),
                                 QCoreApplication::translate("main", "Imagine ne peut pas écrire dans « %1 ». Les réglages sont gardés dans votre dossier personnel.").arg(QDir::toNativeSeparators(dir)));
        });
    if (interactive && !recovered.isEmpty())
        QTimer::singleShot(0, &window, [&window, file = recovered.last()] { diagnostics::showReports(&window, file); });
    if (interactive) presetguard::showWith(&window);
    if (interactive && scratchKeys) window.askScratchDisks();
    if (interactive) window.startScratch();
    if (interactive) window.startRecovery(RecoveryStore::folder());
    single.setOpener([&window](const QStringList& files) { window.openFromLaunch(files); });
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
    return code = QApplication::exec();
}

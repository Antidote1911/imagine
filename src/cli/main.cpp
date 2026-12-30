// imagine-cli : Imagine en ligne de commande, sans écran (les sous-commandes de photocraft-cli)
#include "remote/commands.h"
#include "tasks.h"

#include "files.h"
#include "i18n.h"
#include "imageio.h"
#include "info.h"
#include "session.h"

#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>

#include <shellapi.h>
#endif

namespace cli {

void convert(const Args& args)
{
    const QString& input = args.positionals[0];
    const QString& output = args.positionals[1];
    refuseOverwriting(args, input, output);
    const PdfPages pages = pdfPages(args);
    Warnings warnings;
    QStringList notes;
    const Stamp read = Session::fileStampOf(input);
    const img::Document doc = open(input, notes, pages);
    warnings.say(notes);
    warnings.say(missingFontWarnings(doc));
    warnings.say(save(doc, output, args.value("format"), args, nullptr, sameFile(input, output) ? read : Stamp()));
}

void info(const Args& args)
{
    const QString& file = args.positionals[0];
    QStringList notes;
    const img::Document doc = open(file, notes);
    img::json::Value v = describe(doc, file, args.has("detail")), list = img::json::Value::array();
    for (const QString& w : notes + missingFontWarnings(doc)) list.items().push_back(img::json::Value(w.toStdString()));
    v.set("warnings", list);
    v.set("file", file.toStdString());
    print(args.has("compact") ? QString::fromStdString(v.dump()) : pretty(v));
}

} // namespace cli

namespace {

// Les arguments, sans le nom du programme ; faux : l'un d'eux n'est pas un texte lisible
bool arguments(int argc, char** argv, QStringList& out)
{
#ifdef Q_OS_WIN
    Q_UNUSED(argc)
    Q_UNUSED(argv)
    int n = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; wide && i < n; ++i) out << QString::fromWCharArray(wide[i]);
    LocalFree(wide);
    return true;
#else
    for (int i = 1; i < argc; ++i) {
        QStringDecoder utf8(QStringDecoder::Utf8);
        out << QString(utf8(QByteArrayView(argv[i])));
        if (utf8.hasError()) return false;
    }
    return true;
#endif
}

void silent(QtMsgType type, const QMessageLogContext&, const QString& message)
{
    // Les remarques de Qt ne sont pas des sorties de la commande ; IMAGINE_CLI_DEBUG les montre
    if (type == QtFatalMsg || qEnvironmentVariableIsSet("IMAGINE_CLI_DEBUG")) std::fprintf(stderr, "%s\n", message.toLocal8Bit().constData());
}

class NoBrowser : public QObject {
    Q_OBJECT
public slots:
    void open(const QUrl&) {}
};

} // namespace

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", "offscreen"); // jamais d'écran, même s'il y en a un
    qInstallMessageHandler(silent);
#ifdef Q_OS_WIN
    SetConsoleOutputCP(CP_UTF8);
#endif
    int one = 1;
    QApplication app(one, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    if (!qEnvironmentVariableIsSet("LIBHEIF_PLUGIN_PATH")) { // comme le programme : les modules des distributions portables
        const QDir bin(QCoreApplication::applicationDirPath());
        for (const auto& relative : {QStringLiteral("../lib/libheif"), QStringLiteral("libheif")})
            if (const QDir codecs(bin.absoluteFilePath(relative)); codecs.exists()) {
                qputenv("LIBHEIF_PLUGIN_PATH", QFile::encodeName(codecs.canonicalPath()));
                break;
            }
    }
    QApplication::setOrganizationName(QStringLiteral("Imagine"));
    QApplication::setApplicationName(QStringLiteral("Imagine"));
    QApplication::setApplicationVersion(QStringLiteral(IMAGINE_VERSION));
    QImageReader::setAllocationLimit(4096);
    i18n::install(app); // la langue du programme

    // Puis des réglages neufs, jamais ceux de l'utilisateur : le résultat ne dépend pas de ses outils, et rien n'y est changé
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QApplication::setApplicationName(QStringLiteral("imagine-cli-%1").arg(QCoreApplication::applicationPid()));
    QSettings().setValue(QStringLiteral("update/auto"), false);
    NoBrowser browser;
    for (const char* scheme : {"http", "https", "file", "mailto"}) QDesktopServices::setUrlHandler(QLatin1String(scheme), &browser, "open");

    QStringList line;
    if (!arguments(argc, argv, line)) {
        cli::complain(QStringLiteral("error: ") + cli::text(QT_TRANSLATE_NOOP("cli", "un argument n'est pas en UTF-8")));
        return 2;
    }
    cli::Args args;
    QString out, err;
    int code = cli::parse(line, args, out, err);
    if (code >= 0) {
        std::fputs(out.toUtf8().constData(), stdout);
        std::fputs(err.toUtf8().constData(), stderr);
    } else {
        code = 0;
        const std::string name = args.command->name;
        try {
            if (name == "convert") cli::convert(args);
            else if (name == "info") cli::info(args);
            else if (name == "run" && args.has("control")) code = remote::runScript(args);
            else if (name == "run") cli::runCommands(args);
            else if (name == "batch") cli::batch(args);
            else if (name == "droplet") cli::droplet(args);
            else if (name == "serve") code = remote::serve(args);
            else if (name == "mcp") code = remote::mcp(args);
            else cli::listCommands(args);
        } catch (const cli::Error& e) {
            cli::complain(QStringLiteral("error: ") + e.message);
            code = 1;
        } catch (const std::bad_alloc&) {
            cli::complain(QStringLiteral("error: ") + cli::text(QT_TRANSLATE_NOOP("cli", "mémoire insuffisante")));
            code = 1;
        }
    }
    // Les dossiers de données propres à cette exécution
    for (const auto where : {QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation, QStandardPaths::AppConfigLocation, QStandardPaths::CacheLocation}) {
        const QString dir = QStandardPaths::writableLocation(where);
        if (QDir(dir).dirName() == QCoreApplication::applicationName()) QDir(dir).removeRecursively();
    }
    if (imageio::svgLeft()) {
        settings.remove();
        imageio::leaveSvg(code);
    }
    return code;
}

#include "main.moc"

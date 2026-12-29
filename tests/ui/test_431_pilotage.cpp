#include "common.h"

#include "../../src/core/actions.h"
#include "../../src/core/imagefile.h"
#include "../../src/core/smartobject.h"
#include "../../src/core/video.h"
#include "../../src/remote/policy.h"

#include <QDirIterator>
#ifdef Q_OS_LINUX
#include <sys/inotify.h>
#include <unistd.h>
#endif

#ifdef Q_OS_LINUX
// Le pilotage externe ne lit et n'écrit que les dossiers accordés : chaque essai tente l'accès, et le système dit ce qui a été ouvert, lot 431
class UiTest431Pilotage : public UiTests {
    Q_OBJECT

    // Les fichiers ouverts dans un dossier depuis le dernier appel
    struct Opened {
        int fd = inotify_init1(IN_NONBLOCK);
        explicit Opened(const QString& dir) { inotify_add_watch(fd, QFile::encodeName(dir).constData(), IN_OPEN | IN_CREATE | IN_MODIFY | IN_DELETE | IN_MOVE); }
        ~Opened() { ::close(fd); }
        QStringList files()
        {
            QStringList out;
            alignas(inotify_event) char buffer[65536];
            for (ssize_t n; (n = ::read(fd, buffer, sizeof buffer)) > 0;)
                for (ssize_t at = 0; at < n;) {
                    const auto* e = reinterpret_cast<const inotify_event*>(buffer + at);
                    if (e->len > 0) out << QFile::decodeName(e->name);
                    at += ssize_t(sizeof(inotify_event) + e->len);
                }
            out.removeDuplicates();
            return out;
        }
    };
    static void write(const QString& path, const std::vector<uint8_t>& bytes)
    {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
    }
    static QStringList tree(const QString& dir)
    {
        QStringList out;
        for (QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();) out << it.next();
        out.sort();
        return out;
    }
    // Un document dont un objet dynamique est lié à dehors/lie.png et un calque vidéo tiré de dehors/film.png ; un texte avec eux
    static img::Document linkedDocument(const QString& outside)
    {
        img::Document contents(20, 10);
        contents.addLayer("Fond");
        contents.layer(0).pixels.fillRect({0, 0, 20, 10}, {200, 30, 30, 255});
        img::Document doc(40, 30);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 40, 30}, {250, 250, 250, 255});
        img::Plane plane;
        plane.pixels.fillRect({0, 0, 40, 30}, {10, 200, 10, 255});
        img::Footage footage;
        footage.frames = {std::make_shared<const img::Plane>(plane), std::make_shared<const img::Plane>(plane)};
        if (const std::string error = img::addVideoLayer(doc, footage, (outside + QStringLiteral("/film.png")).toStdString(), "Film"); !error.empty()) qWarning("%s", error.c_str());
        doc.addLayer("Lié");
        img::SmartObject sm;
        sm.contents = std::make_shared<const img::Document>(contents);
        sm.fileName = "lie.png";
        sm.linkedPath = (outside + QStringLiteral("/lie.png")).toStdString();
        doc.layer(doc.active()).smart = std::make_shared<const img::SmartObject>(std::move(sm));
        doc.layer(doc.active()).pixels.fillRect({0, 0, 20, 10}, {200, 30, 30, 255});
        doc.addLayer("Texte");
        doc.layer(doc.active()).text = std::make_shared<const img::TextContent>([] { img::TextContent t; t.text = "abc"; return t; }());
        return doc;
    }

private slots:
    // Un profil se nomme : un fichier du dossier courant, avec ou sans suffixe, n'est pas lu
    void aProfileNameNeverReadsAFile()
    {
        QTemporaryDir dir, granted;
        const auto wide = img::IccProfile::builtin("adobe-rgb-compat");
        QVERIFY(wide);
        for (const char* name : {"couleurs", "maison.icc", "photo.jpg"}) write(dir.filePath(QLatin1String(name)), wide->bytes());
        const QString here = QDir::currentPath();
        const auto back = qScopeGuard([&] { QDir::setCurrent(here); });
        QVERIFY(QDir::setCurrent(dir.path()));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-write-root"), granted.path()});
        s.result("doc.new", {{QStringLiteral("width"), 10}, {QStringLiteral("height"), 6}, {QStringLiteral("profile"), QStringLiteral("srgb")}});
        Opened opened(dir.path());
        for (const char* name : {"couleurs", "maison.icc", "photo.jpg"}) {
            const QJsonObject profile{{QStringLiteral("profile"), QLatin1String(name)}};
            QVERIFY2(!s.code("doc.new", profile).isEmpty(), name);
            QVERIFY2(!s.code("engine.execute", {{QStringLiteral("command"), QStringLiteral("file.new")}, {QStringLiteral("params"), profile}}).isEmpty(), name);
            const std::string step = img::atn::value({.kind = img::atn::Op::Kind::ConvertProfile, .v = {1, 1, 1, 0, 0}, .text = name});
            QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QLatin1String(img::kActionPhotoshopStep)}, {QStringLiteral("params"), QJsonArray{QString::fromStdString(step)}}}), QStringLiteral("path_not_authorized"));
            for (const char* id : {"edit.convertToProfile", "edit.assignProfile"})
                (void)s.ask("engine.execute", {{QStringLiteral("command"), QLatin1String(id)}, {QStringLiteral("params"), QJsonArray{QStringLiteral("s:") + QLatin1String(name)}}});
            QCOMPARE(opened.files(), QStringList());
        }
        // Un nom inconnu reçoit la même réponse qu'un nom de fichier : rien ne dit que le fichier est là
        QCOMPARE(s.code("doc.new", {{QStringLiteral("profile"), QStringLiteral("absent")}}), s.code("doc.new", {{QStringLiteral("profile"), QStringLiteral("couleurs")}}));
        for (const char* known : {"srgb", "adobe-rgb-compat", "working", "none"}) QVERIFY2(s.code("doc.new", {{QStringLiteral("profile"), QLatin1String(known)}}).isEmpty(), known);
        const std::string fine = img::atn::value({.kind = img::atn::Op::Kind::ConvertProfile, .v = {1, 1, 1, 0, 0}, .text = "adobe-rgb-compat"});
        QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QLatin1String(img::kActionPhotoshopStep)}, {QStringLiteral("params"), QJsonArray{QString::fromStdString(fine)}}}), QString());
    }

    // Les styles de texte par défaut et les options de langue sont des préférences de l'utilisateur
    void defaultTypeStylesStayTheUsers()
    {
        for (const char* id : {"type.saveDefaultTypeStyles", "type.languageOptions.defaultFeatures", "type.languageOptions.eastAsianFeatures",
                               "type.languageOptions.middleEasternFeatures", "type.languageOptions.hindiDigits"})
            QVERIFY2(!remote::commandAllowed(QLatin1String(id)), id);
        QVERIFY(remote::commandAllowed(QStringLiteral("type.convertToShape")));
    }

    // Une étape de texte porte un document entier : son objet lié et son métrage ne sont pas ouverts
    void aTextStepLeavesItsLinkedFiles()
    {
        QTemporaryDir outside, granted;
        QImage(20, 10, QImage::Format_RGB32).save(outside.filePath(QStringLiteral("lie.png")));
        QImage(20, 10, QImage::Format_RGB32).save(outside.filePath(QStringLiteral("film.png")));
        const std::vector<uint8_t> bytes = img::encodeDocument(linkedDocument(outside.path()));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-write-root"), granted.path()});
        s.result("doc.new", {{QStringLiteral("width"), 40}, {QStringLiteral("height"), 30}});
        Opened opened(outside.path());
        for (const double replace : {0.0, 1.0}) {
            const std::string step = img::atn::value({.kind = img::atn::Op::Kind::AddText, .v = {10, 50, replace}, .text = img::base64Encode(bytes)});
            QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QLatin1String(img::kActionPhotoshopStep)}, {QStringLiteral("params"), QJsonArray{QString::fromStdString(step)}}}), QString());
        }
        QVERIFY(s.code("doc.save", {{QStringLiteral("path"), QStringLiteral("a.imagine")}}).isEmpty());
        QCOMPARE(opened.files(), QStringList());
        QVERIFY(!readBytes(granted.filePath(QStringLiteral("a.imagine"))).contains("lie.png"));
    }

    // Les commandes permises (toutes avec IMAGINE_ALL_COMMANDS, plus de deux minutes), sur un document qui nomme des fichiers d'ailleurs : aucun n'est ouvert, rien n'est écrit hors du dossier
    void noAllowedCommandLeavesTheGrantedFolder()
    {
        QTemporaryDir outside, granted, home;
        QImage(20, 10, QImage::Format_RGB32).save(outside.filePath(QStringLiteral("lie.png")));
        QImage(20, 10, QImage::Format_RGB32).save(outside.filePath(QStringLiteral("film.png")));
        img::Document doc = linkedDocument(outside.path());
        QStringList sources;
        for (const char* active : {"Lié", "Film"}) {
            for (int i = 0; i < doc.layerCount(); ++i)
                if (doc.layer(i).name.starts_with(active)) doc.setActive(i);
            sources << granted.filePath(QStringLiteral("source %1.imagine").arg(sources.size()));
            write(sources.last(), img::encodeDocument(doc));
        }
        const QString here = QDir::currentPath();
        const auto back = qScopeGuard([&] { QDir::setCurrent(here); });
        QVERIFY(QDir::setCurrent(outside.path()));
        const auto start = [&] {
            return std::make_unique<Piloted>(QStringList{QStringLiteral("serve"), QStringLiteral("--automation-read-root"), granted.path(), QStringLiteral("--automation-write-root"), granted.path()}, QStringList{QStringLiteral("HOME=") + home.path()});
        };
        auto s = start();
        QStringList ids;
        for (const QJsonValue& c : s->ask("engine.commands").value(QLatin1String("result")).toArray()) ids << c.toObject().value(QLatin1String("id")).toString();
        QVERIFY(ids.size() > 300);
        const QStringList before = tree(home.path()), kept = tree(granted.path());
        const std::array source{readBytes(sources[0]), readBytes(sources[1])};
        Opened opened(outside.path());
        QStringList bad;
        int played = 0;
        const QString shut = QString::fromStdString(img::atn::value({.kind = img::atn::Op::Kind::Close, .v = {0}})); // sans enregistrer
        for (const QString& file : sources) {
            for (const QString& id : ids) {
                if (!qEnvironmentVariableIsSet("IMAGINE_ALL_COMMANDS") && !id.contains(QRegularExpression(file == sources[0] ? QStringLiteral("^(file|layer|panel)\\.") : QStringLiteral("^(file\\.|layer\\.videoLayers)")))) continue;
                if (const QJsonObject o = s->ask("doc.open", {{QStringLiteral("path"), file}}); !o.value(QLatin1String("ok")).toBool()) bad << id + u' ' + o.value(QLatin1String("error")).toString();
                const QJsonObject r = s->ask("engine.execute", {{QStringLiteral("command"), id}});
                played += r.value(QLatin1String("ok")).toBool();
                while (s->ask("engine.execute", {{QStringLiteral("command"), QLatin1String(img::kActionPhotoshopStep)}, {QStringLiteral("params"), QJsonArray{shut}}}).value(QLatin1String("ok")).toBool()) {} // sans réponse : on n'insiste pas
                if (const QStringList files = opened.files(); !files.isEmpty()) bad << id + QStringLiteral(" : ") + files.join(u' ');
                if (s->p.state() != QProcess::Running) bad << id + QStringLiteral(" : fin du programme"), s = start();
            }
        }
        s.reset();
        QCOMPARE(bad.mid(0, 40).join(u'\n'), QString());
        QVERIFY(readBytes(sources[0]) == source[0] && readBytes(sources[1]) == source[1]);
        QCOMPARE(tree(granted.path()), kept);
        QCOMPARE(tree(home.path()), before);
        QVERIFY(played > 120);
    }
};

static const UiTestsIn<UiTest431Pilotage> registered;
#include "test_431_pilotage.moc"
#endif

#include "common.h"

#include "actionspanel.h"
#include "core/psd/atn.h"

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <sys/inotify.h>
#include <unistd.h>
#endif

// Un nom de fichier nu, sans dossier, par le pilotage : aucun fichier du dossier courant ne s'ouvre
class UiTest431Noms : public UiTests {
    Q_OBJECT

#ifdef Q_OS_LINUX
    // Les fichiers d'un dossier ouverts depuis la dernière question, par quelque programme que ce soit
    struct Watch {
        explicit Watch(const QString& dir) : fd(inotify_init1(IN_NONBLOCK | IN_CLOEXEC))
        {
            ok = fd >= 0 && inotify_add_watch(fd, QFile::encodeName(dir).constData(), IN_OPEN) >= 0;
        }
        ~Watch() { close(fd); }
        QStringList opened() const
        {
            QStringList out;
            alignas(inotify_event) char buffer[16384];
            for (ssize_t n; (n = read(fd, buffer, sizeof buffer)) > 0;)
                for (ssize_t at = 0; at < n;) {
                    const auto* e = reinterpret_cast<const inotify_event*>(buffer + at);
                    if (e->len && !(e->mask & IN_ISDIR)) out << QString::fromUtf8(e->name);
                    at += static_cast<ssize_t>(sizeof(inotify_event) + e->len);
                }
            out.removeDuplicates();
            return out;
        }
        int fd;
        bool ok = false;
    };
#endif
    static QByteArray cube() { return "LUT_3D_SIZE 2\n1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n"; }
    static bool fill(const QString& dir)
    {
        const auto at = [&](const char* n) { return QDir(dir).filePath(QLatin1String(n)); };
        bool ok = true;
        for (const char* n : {"x.cube", "x.3dl", "x.look"}) ok = ok && writeText(at(n), cube());
        const auto profile = img::IccProfile::builtin("coated-cmyk");
        const QByteArray icc = profile ? QByteArray(reinterpret_cast<const char*>(profile->bytes().data()), qsizetype(profile->bytes().size())) : QByteArray();
        for (const char* n : {"x.icc", "x.icm", "x.ICC", "profil", "x"}) ok = ok && !icc.isEmpty() && writeText(at(n), icc);
        ok = ok && writeText(at("x.lcp"), "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"/>");
        QImage map(20, 20, QImage::Format_RGB32);
        map.fill(Qt::white);
        return ok && map.save(at("x.psd"), "PNG");
    }
    static QJsonObject values(const QStringList& list) { return {{QStringLiteral("values"), QJsonArray::fromStringList(list)}}; }
    struct Try {
        QString command;
        QJsonObject params;
    };
    static QList<Try> tries()
    {
        using Op = img::atn::Op;
        const auto s = [](const char* t) { return QString::fromUtf8(t); };
        QList<Try> out;
        for (const char* id : {"image.adjustments.colorLookup", "layer.newAdjustmentLayer.colorLookup"})
            for (const char* f : {"x.cube", "x.3dl", "x.look", "x.icc"}) {
                const QString name = s(f);
                for (const char* key : {"file", "fileName", "lut", "path", "data"}) out << Try{s(id), {{s(key), name}}};
                out << Try{s(id), values({s("s:") + name})} << Try{s(id), values({s("l:") + name})} << Try{s(id), values({s("c:2\n") + name})} << Try{s(id), values({s("x:file=") + name})}
                    << Try{s(id), values({s("s:{\"file\":\"") + name + s("\"}")})} << Try{s(id), values({s("l:{\"file\":\"") + name + s("\"}")})}
                    << Try{s(id), values({s("-"), s("b:1"), s("c:0\n") + name, s("b:0"), s("c:0"), s("b:0"), s("c:0")})}
                    << Try{s(id), values({s("-"), s("b:0"), s("c:0"), s("b:1"), s("c:0\n") + name, s("b:0"), s("c:0")})};
            }
        for (const char* key : {"file", "profile", "profilePath", "path", "lens"}) out << Try{s("filter.lensCorrection"), {{s(key), s("x.lcp")}}};
        for (const char* v : {"s:x.lcp", "l:x.lcp", "l:{\"profile\":\"x.lcp\"}", "s:{\"profile\":\"x.lcp\",\"profileXml\":\"x.lcp\"}", "s:{\"path\":\"x.lcp\"}"}) out << Try{s("filter.lensCorrection"), values({s(v)})};
        for (const char* id : {"filter.distort.displace", "layer.newFilterLayer.distort.displace"}) {
            out << Try{s(id), {{s("mapPath"), s("x.psd")}}} << Try{s(id), {{s("mapDocument"), s("x.psd")}}} << Try{s(id), {{s("mapLayer"), s("x.psd")}}} << Try{s(id), {{s("file"), s("x.psd")}}};
            for (const char* map : {"x:map={\"path\":\"x.psd\"}", "x:map={\"document\":\"x.psd\"}", "x:map={\"layer\":\"x.psd\"}", "x:map=\"x.psd\"", "l:x.psd", "c:0\nx.psd"})
                out << Try{s(id), values({s("-"), s("s:10"), s("-"), s("s:10"), s("-"), s("b:1"), s("b:0"), s("b:0"), s("b:1"), s("c:0"), s(map)})} << Try{s(id), values({s(map)})};
        }
        for (const char* f : {"x.icc", "x.icm", "x.ICC", "profil", "x"}) {
            const QString name = s(f), op = QString::fromStdString(img::atn::value(Op{.kind = Op::Kind::ConvertProfile, .v = {1, 1, 0, 0}, .text = f}));
            const QString assign = QString::fromStdString(img::atn::value(Op{.kind = Op::Kind::AssignProfile, .text = f}));
            for (const char* id : {"edit.convertToProfile", "edit.assignProfile"}) {
                for (const char* key : {"profile", "file"}) out << Try{s(id), {{s(key), name}}};
                out << Try{s(id), values({s("l:") + name})} << Try{s(id), values({s("c:0\n") + name})} << Try{s(id), values({op})};
            }
            for (const QString& v : {op, assign}) out << Try{QString::fromLatin1(img::kActionPhotoshopStep), values({v})} << Try{s("image.adjustments.invert"), values({v})};
            out << Try{s("file.new"), {{s("width"), 4}, {s("height"), 4}, {s("profile"), name}}};
        }
        return out;
    }
    // La même demande avec un nom qui n'existe pas. La boîte Ouvrir de Qt, montrée puis refusée, lit le début des fichiers de type inconnu
    // du dossier courant : ce ne sont pas les fichiers nommés si un nom absent ouvre exactement les mêmes
    static Try absent(Try t)
    {
        QByteArray text = QJsonDocument(t.params).toJson(QJsonDocument::Compact);
        for (const char* end : {"cube", "3dl", "look", "icc", "icm", "ICC", "lcp", "psd"}) text.replace(QByteArray("x.") + end, QByteArray("absent.") + end);
        t.params = QJsonDocument::fromJson(text).object();
        return t;
    }
    static QString shown(const Try& t) { return t.command + QLatin1Char(' ') + QString::fromUtf8(QJsonDocument(t.params).toJson(QJsonDocument::Compact)); }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Le programme sans écran : son dossier courant contient de vrais fichiers, que rien ne nomme que par leur nom
    void bareNamesWithoutScreen()
    {
#ifndef Q_OS_LINUX
        QSKIP("inotify");
#else
        QTemporaryDir dir, roots;
        QVERIFY(fill(dir.path()) && QDir(roots.path()).mkpath(QStringLiteral("r")) && QDir(roots.path()).mkpath(QStringLiteral("w")));
        Watch watch(dir.path());
        QVERIFY(watch.ok);
        QFile witness(dir.filePath(QStringLiteral("x.icc")));
        QVERIFY(witness.open(QIODevice::ReadOnly));
        QCOMPARE(watch.opened(), QStringList{QStringLiteral("x.icc")}); // la surveillance voit une ouverture
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(dir.path()));
        Piloted s({QStringLiteral("serve"), QStringLiteral("--automation-read-root"), roots.filePath(QStringLiteral("r")), QStringLiteral("--automation-write-root"), roots.filePath(QStringLiteral("w"))});
        const bool started = s.p.waitForStarted();
        QDir::setCurrent(before);
        QVERIFY(started);
        QCOMPARE(QFileInfo(QStringLiteral("/proc/%1/cwd").arg(s.p.processId())).symLinkTarget(), QFileInfo(dir.path()).canonicalFilePath());
        s.result("doc.new", {{QStringLiteral("width"), 20}, {QStringLiteral("height"), 20}});
        (void)watch.opened();
        QStringList leaks;
        for (const Try& t : tries()) {
            const QJsonObject r = s.ask("engine.execute", {{QStringLiteral("command"), t.command}, {QStringLiteral("params"), t.params}});
            const QString code = r.value(QLatin1String("errorCode")).toString();
            if (const QStringList seen = watch.opened(); !seen.isEmpty()) {
                const Try other = absent(t);
                s.ask("engine.execute", {{QStringLiteral("command"), other.command}, {QStringLiteral("params"), other.params}});
                if (other.params == t.params || code.isEmpty() || watch.opened() != seen) leaks << shown(t) + QStringLiteral(" [%1] : ").arg(code) + seen.join(QLatin1Char(' '));
            }
        }
        for (const char* f : {"x.icc", "profil", "x"}) {
            const QString code = s.code("doc.new", {{QStringLiteral("width"), 4}, {QStringLiteral("height"), 4}, {QStringLiteral("profile"), QLatin1String(f)}});
            if (const QStringList seen = watch.opened(); !seen.isEmpty()) leaks << QStringLiteral("doc.new %1 [%2]").arg(QLatin1String(f), code);
        }
        QVERIFY2(leaks.isEmpty(), qPrintable(QLatin1Char('\n') + leaks.join(QLatin1Char('\n'))));
        // Ce qui ne lit aucun fichier du dossier reste permis, dans un document neuf
        s.result("doc.new", {{QStringLiteral("width"), 20}, {QStringLiteral("height"), 20}});
        (void)watch.opened();
        QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QStringLiteral("image.adjustments.colorLookup")}, {QStringLiteral("params"), QJsonObject{{QStringLiteral("lut"), QStringLiteral("warm")}}}}), QString());
        QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QStringLiteral("file.new")}, {QStringLiteral("params"), QJsonObject{{QStringLiteral("profile"), QStringLiteral("display-p3")}}}}), QString());
        const auto known = img::atn::value({.kind = img::atn::Op::Kind::ConvertProfile, .v = {1, 1, 0, 0}, .text = "adobe-rgb-compat"});
        QCOMPARE(s.code("engine.execute", {{QStringLiteral("command"), QString::fromLatin1(img::kActionPhotoshopStep)}, {QStringLiteral("params"), values({QString::fromStdString(known)})}}), QString());
        QCOMPARE(watch.opened(), QStringList());
#endif
    }

    // La fenêtre de l'utilisateur, avec des fichiers qu'il a déjà choisis : leur nom ne les choisit pas
    void bareNamesInTheWindow()
    {
#ifndef Q_OS_LINUX
        QSKIP("inotify");
#else
        QTemporaryDir dir, mine, roots;
        QVERIFY(fill(dir.path()) && fill(mine.path()) && QDir(roots.path()).mkpath(QStringLiteral("r")));
        for (const char* key : {"adjust/luts"}) QSettings().setValue(QLatin1String(key), QStringList{mine.filePath(QStringLiteral("x.cube")), mine.filePath(QStringLiteral("x.look"))});
        for (const char* key : {"adjust/lookupAbstract", "adjust/lookupDeviceLink"}) QSettings().setValue(QLatin1String(key), QStringList{mine.filePath(QStringLiteral("x.icc"))});
        QSettings().setValue(QStringLiteral("lens/recentProfiles"), QStringList{mine.filePath(QStringLiteral("x.lcp"))});
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(dir.path()));
        const auto back = qScopeGuard([&] { QDir::setCurrent(before); });
        MainWindow w;
        w.show();
        w.newDocument(20, 20, true);
        auto* app = new remote::AppControl(w);
        remote::Access access;
        access.readRoots = QStringList{roots.filePath(QStringLiteral("r"))};
        access.token = remote::newToken();
        QString announce, error;
        QVERIFY2(app->start(0, access, announce, error), qPrintable(error));
        ControlLink s(app->port());
        QVERIFY(s.ask("auth", {{QStringLiteral("token"), access.token}}).value(QLatin1String("ok")).toBool());
        Watch here(dir.path()), known(mine.path());
        QVERIFY(here.ok && known.ok);
        QFile witness(mine.filePath(QStringLiteral("x.cube")));
        QVERIFY(witness.open(QIODevice::ReadOnly));
        QCOMPARE(known.opened(), QStringList{QStringLiteral("x.cube")});
        QStringList leaks, remembered;
        QList<Try> all = tries();
        // Les tables et les profils mémorisés, par leur rang dans les listes
        for (int row = 0; row < 16; ++row) {
            const QString at = QStringLiteral("c:%1").arg(row), on = QStringLiteral("b:1"), off = QStringLiteral("b:0"), none = QStringLiteral("c:0"), kept = QStringLiteral("-");
            for (const QStringList& v : {QStringList{kept, on, at}, QStringList{kept, off, at, on, at}, QStringList{kept, off, none, off, none, on, at}})
                all << Try{QStringLiteral("image.adjustments.colorLookup"), values(v)};
        }
        // Témoin : un nom qui n'existe pas, ou aucun réglage
        all << Try{QStringLiteral("filter.lensCorrection"), values({QStringLiteral("s:absent.lcp")})} << Try{QStringLiteral("filter.lensCorrection"), {}};
        int opens = 0;
        for (const Try& t : all) {
            // Les calques de réglage ajoutés plus haut ciblent leur masque, où Correction de l'objectif est grisée
            if (t.command == QLatin1String("filter.lensCorrection")) w.currentCanvas()->session()->setActiveLayer(0);
            const QJsonObject r = s.send(requestLine("engine.execute", {{QStringLiteral("command"), t.command}, {QStringLiteral("params"), t.params}}));
            const QString code = r.value(QLatin1String("errorCode")).toString();
            const QStringList near = here.opened();
            if (const QStringList seen = known.opened(); !seen.isEmpty() && t.command == QLatin1String("filter.lensCorrection") && seen == QStringList{QStringLiteral("x.lcp")}) ++opens;
            else if (!seen.isEmpty()) remembered << shown(t) + QStringLiteral(" [%1] : ").arg(code) + seen.join(QLatin1Char(' '));
            if (!near.isEmpty()) {
                // La boîte de Qt parcourt le dossier dans un fil à elle, plus ou moins vite : la demande se refait. Un fichier ouvert
                // parce qu'il est nommé le serait à chaque fois, et seul
                const auto again = [&](const Try& asked) {
                    s.send(requestLine("engine.execute", {{QStringLiteral("command"), asked.command}, {QStringLiteral("params"), asked.params}}));
                    QTest::qWait(100 * kPatience);
                    QStringList files = here.opened();
                    files.sort();
                    return files;
                };
                const Try other = absent(t);
                bool listed = false;
                for (int i = 0; i < 5 && !listed && !code.isEmpty(); ++i) {
                    (void)here.opened();
                    const QStringList named = again(t);
                    listed = named == again(other) && (near.size() > 1 || !named.isEmpty());
                }
                if (!listed) leaks << shown(t) + QStringLiteral(" [%1] : ").arg(code) + near.join(QLatin1Char(' '));
                (void)known.opened();
            }
        }
        QVERIFY2(leaks.isEmpty(), qPrintable(QLatin1Char('\n') + leaks.join(QLatin1Char('\n'))));
        // La boîte de Correction de l'objectif relit la liste de l'utilisateur en s'ouvrant, avec ou sans nom : le nom ne choisit rien
        QVERIFY2(remembered.isEmpty(), qPrintable(QLatin1Char('\n') + remembered.join(QLatin1Char('\n'))));
        QCOMPARE(opens, 7);
#endif
    }
};

static const UiTestsIn<UiTest431Noms> registered;
#include "test_431_noms.moc"

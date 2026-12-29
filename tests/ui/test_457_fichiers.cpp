#include "common.h"

#include "core/colormanage.h"
#include "core/psd/atn.h"
#include "core/psd/psd.h"
#include "core/smartobject.h"
#include "filebands.h"
#include "files.h"
#include "player.h"
#include "remote/desk.h"
#include "singleinstance.h"
#include "tasks.h"

#include <QImageReader>
#include <QLocalSocket>
#include <QProgressDialog>
#include <QThread>

#include <cerrno>
#include <cstdio>
#ifndef Q_OS_WIN
#include <unistd.h>
#endif

// Avis du dossier en ligne de commande et au pilotage, objets dynamiques calculés à part, rendu vidéo animé
class UiTest457Fichiers : public UiTests {
    Q_OBJECT

    static inline const QString kNotice = QStringLiteral("n'a pas pu mettre son dossier sur disque");

    static qsizetype notices(const img::json::Value& answer)
    {
        const img::json::Value* list = answer.find("warnings");
        return list ? QString::fromStdString(list->dump()).count(kNotice) : 0;
    }

#ifndef Q_OS_WIN
    // Ce que work écrit sur stderr
    static QString complaints(const std::function<void()>& work)
    {
        std::fflush(stderr);
        const int kept = ::dup(2);
        std::FILE* const to = std::tmpfile();
        ::dup2(::fileno(to), 2);
        const auto back = qScopeGuard([&] {
            ::dup2(kept, 2);
            ::close(kept);
            std::fclose(to);
        });
        work();
        std::fflush(stderr);
        std::rewind(to);
        QByteArray out;
        for (int c = std::fgetc(to); c != EOF; c = std::fgetc(to)) out += char(c);
        return QString::fromUtf8(out);
    }
#endif

    static QImage noise(int width, int height, int blue)
    {
        QImage image(width, height, QImage::Format_RGB32);
        for (int y = 0; y < height; ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < width; ++x) row[x] = qRgb((x * y) & 255, (x ^ y) & 255, blue);
        }
        return image;
    }

    // Un film de deux images : un carré rouge à gauche, puis à droite ; le fond est masqué
    static Session* film(MainWindow& w)
    {
        Session* s = w.newDocument(8, 4, false)->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        w.command(QStringLiteral("layer.videoLayers.insertBlankFrame"))->trigger();
        for (int i = 0; i < 2; ++i) {
            s->changeTimeline([&](img::Document& d) { return img::setTimelineFrame(d, i); });
            s->doc().activeLayer()->pixels.fillRect({i * 4, 0, i * 4 + 4, 4}, {255, 0, 0, 255});
            s->commit(QStringLiteral("Remplir"));
        }
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).background) s->setLayerVisible(i, false);
        s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 0); });
        return s;
    }

    static std::vector<QImage> images(const QString& path, int* delay = nullptr)
    {
        QImageReader reader(path);
        std::vector<QImage> out;
        for (QImage image = reader.read(); !image.isNull(); image = reader.read()) {
            out.push_back(image.convertToFormat(QImage::Format_ARGB32));
            if (delay && out.size() == 1) *delay = reader.nextImageDelay();
        }
        return out;
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup()
    {
        QThreadPool::globalInstance()->waitForDone();
        QCoreApplication::processEvents();
        filebands::syncFolder = nullptr;
        QSettings().clear();
    }

    // La ligne de commande dit l'avis du dossier comme un avertissement, le fichier étant écrit (PhotoCraft #5420)
    void commandLineTellsTheFolderNotice()
    {
        QTemporaryDir dir;
        const img::Document doc = Session::documentFromImage(noise(12, 8, 40));
        filebands::syncFolder = [](const QString&) { return EIO; };
        for (const QString suffix : {QStringLiteral("imagine"), QStringLiteral("psd"), QStringLiteral("ora"), QStringLiteral("pdf"), QStringLiteral("png")}) {
            const QString path = dir.filePath(QStringLiteral("a.") + suffix);
            const QStringList said = cli::save(doc, path, {}, {});
            QCOMPARE(said.filter(kNotice).size(), 1);
            QVERIFY(QFileInfo(path).size() > 0);
            QString folder;
            QVERIFY(cli::save(doc, path, {}, {}, &folder).filter(kNotice).isEmpty() && folder.contains(kNotice));
        }
        filebands::syncFolder = [](const QString&) { return 0; };
        QVERIFY(cli::save(doc, dir.filePath(QStringLiteral("b.png")), {}, {}).filter(kNotice).isEmpty());
#ifndef Q_OS_WIN
        // Un lot : une fois pour tous ses fichiers, sans échec
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("entree")));
        for (const char* n : {"entree/un.png", "entree/deux.png"}) QVERIFY(noise(12, 8, 40).save(dir.filePath(QLatin1String(n))));
        img::ActionSet set{.name = "S"};
        set.actions.push_back({.name = "A", .steps = {{.command = "image.adjustments.invert", .label = "x"}}});
        QFile atn(dir.filePath(QStringLiteral("a.atn")));
        img::atn::Report report;
        const auto bytes = img::atn::write({set}, report);
        QVERIFY(atn.open(QIODevice::WriteOnly) && atn.write(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size())) > 0);
        atn.close();
        cli::Args args;
        args.values = {{QStringLiteral("in"), dir.filePath(QStringLiteral("entree"))}, {QStringLiteral("out"), dir.filePath(QStringLiteral("sortie"))},
                       {QStringLiteral("actions"), atn.fileName()}, {QStringLiteral("action"), QStringLiteral("A")}, {QStringLiteral("error-log"), dir.filePath(QStringLiteral("bilan.txt"))}};
        filebands::syncFolder = [](const QString&) { return EIO; };
        const QString said = complaints([&] { cli::batch(args); });
        QCOMPARE(said.count(kNotice), 1);
        QVERIFY(said.contains(QStringLiteral("warning: ")) && !said.contains(QStringLiteral("FAIL")));
        QVERIFY(QFileInfo::exists(dir.filePath(QStringLiteral("sortie/deux.png"))) && QFileInfo::exists(dir.filePath(QStringLiteral("bilan.txt"))));
#endif
    }

    // Une commande jouée sans fenêtre répond aussi cet avis, même quand l'exportation met son dossier sur disque après coup
    void playedExportTellsTheFolderNotice()
    {
        QTemporaryDir dir;
        cli::Player player;
        player.window().newDocument(20, 10, true);
        filebands::syncFolder = [](const QString&) { return EIO; };
        const auto shown = [&] { return bool(filebands::showExportNotice); };
        const bool before = shown();
        const cli::Outcome o = player.guarded([&] { player.window().quickExportPng(player.window().currentCanvas(), dir.filePath(QStringLiteral("a.png"))); });
        QVERIFY(o.ok && QFileInfo::exists(dir.filePath(QStringLiteral("a.png"))));
        QCOMPARE(o.warnings.filter(kNotice).size(), 1);
        QVERIFY(!filebands::noticesAtOnce && shown() == before);
    }

    // Le pilotage le met dans « warnings », et un document enregistré l'est (PhotoCraft #5420)
    void remoteTellsTheFolderNotice()
    {
        QTemporaryDir dir;
        cli::Player player;
        remote::Workspace files;
        QString error;
        QVERIFY(files.setRoots({dir.path()}, dir.path(), error));
        remote::Desk desk(player, files);
        player.window().newDocument(20, 10, true);
        Session* s = player.window().currentSession();
        s->editLayers([](img::Document& d) { return d.addLayer("un") >= 0; }, QStringLiteral("Calque"));
        const auto params = [](std::initializer_list<std::pair<const char*, const char*>> list) {
            img::json::Value v = img::json::Value::object();
            for (const auto& [k, x] : list) v.set(k, x);
            return v;
        };
        for (const int code : {EIO, 0}) {
            filebands::syncFolder = [code](const QString&) { return code; };
            const qsizetype told = code ? 1 : 0;
            for (const char* name : {"a.imagine", "a.psd"}) {
                s->noteStep(QStringLiteral("Retouche"));
                QCOMPARE(notices(desk.handle("doc.save", params({{"path", name}}))), told);
                QVERIFY(!s->isModified());
            }
            QCOMPARE(notices(desk.handle("doc.save", {})), told); // sans chemin : le même fichier, l'avis n'étant pas une perte
            QCOMPARE(notices(desk.handle("doc.render", params({{"path", "vue.png"}}))), told);
            QCOMPARE(notices(desk.handle("doc.exportLayers", params({{"dir", code ? "x" : "y"}}))), told);
        }
    }

    // La méthode d'interpolation, l'empilement, la réinitialisation, un objet de PSD relié et un contenu enregistré se calculent dans un
    // autre fil ; Annuler ne change rien
    void smartObjectsAreRedrawnAside()
    {
        QTemporaryDir dir;
        const QString big = dir.filePath(QStringLiteral("grand.png"));
        QVERIFY(noise(5000, 4000, 90).save(big, "png", 90));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(4000, 3000, true);
        const QPointer<Session> s = w.currentSession();
        w.placeFile(false, big);
        w.currentCanvas()->commitTransform();
        const auto smart = [&] { return s->doc().activeLayer()->smart; };
        QVERIFY(smart());
        bool cancel = true;
        int seen = 0;
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [&] {
            auto* box = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog"));
            if (!box || box->wasCanceled()) return;
            ++seen;
            if (cancel) box->cancel();
        });
        press.start(5);
        const auto both = [&](const char* what, const std::function<void()>& run, const std::function<bool()>& done) {
            const int before = s->history().index();
            cancel = true, seen = 0;
            run();
            QVERIFY2(seen > 0 && !done() && s->history().index() == before, what);
            cancel = false, seen = 0;
            run();
            QVERIFY2(seen > 0 && done() && s->history().index() == before + 1, what);
        };
        both("interpolation", [&] { w.setSmartInterpolation(img::Resample::Bilinear); }, [&] { return smart()->method == img::Resample::Bilinear; });
        both("empilement", [&] { w.setSmartStackMode(0); }, [&] { return smart()->stackMode.has_value(); });
        // Remis à 100 %, il n'est que recopié : un filtre lent laisse le temps d'annuler
        QVERIFY(s->editSmartFilters(s->doc().active(), QStringLiteral("Filtre"), [](img::SmartObject& sm) {
            img::SmartFilter f;
            f.command = "filter.essai", f.name = "Lent";
            f.fn = [](img::Plane&, const img::FilterArea&, const img::Mask&) { return QThread::msleep(150), img::Rect{}; };
            sm.filters.push_back(f);
        }));
        both("réinitialiser", [&] { w.resetSmartTransform(); }, [&] { return img::smartTransformIsIdentity(*s->doc().activeLayer()); });

        // Le contenu ouvert, retouché puis enregistré : annulé, il reste à enregistrer
        QSettings().setValue(QStringLiteral("dialogs/editContentsSkip"), true);
        w.editSmartContents();
        CanvasWidget* inside = w.currentCanvas();
        QVERIFY(inside->session() != s && inside->session()->smartParent() == s);
        inside->session()->doc().layer(0).pixels.fillRect({0, 0, 50, 50}, {1, 2, 3, 255});
        inside->session()->commit(QStringLiteral("Retouche"));
        const auto was = smart()->contents;
        cancel = true, seen = 0;
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY(seen > 0 && inside->session()->isModified() && smart()->contents == was);
        cancel = false;
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY(!inside->session()->isModified() && smart()->contents != was);
        w.dropDocuments();

        // Un objet de PSD gardé en pixels
        QFile fixture(QStringLiteral(IMAGINE_TEST_FIXTURES "/psd/objet_bibliotheque.psd"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        QByteArray bytes = fixture.readAll();
        bytes.replace("elementReference", "ignoredReference");
        img::Document doc(1, 1);
        std::string why;
        QVERIFY(img::readPsd({reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size())}, doc, why));
        doc.setActive(1);
        Session* p = w.newDocument(doc.width(), doc.height(), false)->session();
        QVERIFY(p->editLayers([&](img::Document& d) { d = std::move(doc); return true; }, QStringLiteral("PSD")));
        const int before = p->history().index();
        cancel = true, seen = 0;
        QVERIFY(!w.relinkSmartObject(big)); // sans le message « Impossible de restituer… »
        QVERIFY(seen > 0 && p->history().index() == before && !p->doc().layer(1).smart);
        cancel = false;
        QVERIFY(w.relinkSmartObject(big));
        QVERIFY(p->history().index() == before + 1 && p->doc().layer(1).smart);
        press.stop();
    }

    // Un second lancement donne ses fichiers au premier et s'arrête ; le premier fermé, le suivant prend sa place (PhotoCraft #3708)
    void secondLaunchHandsItsFiles()
    {
#ifdef Q_OS_WIN
        QTemporaryDir dir;
#else
        QTemporaryDir dir(QStringLiteral("/tmp/imagine-XXXXXX")); // le chemin d'une prise a moins de 108 octets
#endif
        using Launch = SingleInstance::Launch;
        QCOMPARE(SingleInstance(QString()).claim({}), Launch::Alone);
        const auto later = [&](const QStringList& files) {
            Launch got = Launch::Alone;
            bool over = false;
            const std::unique_ptr<QThread> thread(QThread::create([&] { got = SingleInstance(dir.path()).claim(files, 5000); }));
            connect(thread.get(), &QThread::finished, this, [&] { over = true; });
            thread->start();
            [[maybe_unused]] const bool ended = QTest::qWaitFor([&] { return over; }, 10000);
            thread->wait();
            return got;
        };
        auto first = std::make_unique<SingleInstance>(dir.path());
        QCOMPARE(first->claim({}), Launch::First);
        const QString image = dir.filePath(QStringLiteral("été 1.png"));
        QVERIFY(noise(12, 8, 40).save(image));
        QCOMPARE(later({image}), Launch::Forwarded); // la fenêtre n'est pas encore là
        MainWindow w;
        w.show();
        int calls = 0;
        first->setOpener([&](const QStringList& files) {
            ++calls;
            w.openFromLaunch(files);
        });
        QCOMPARE(calls, 1);
        QTRY_VERIFY(w.currentSession() && w.currentSession()->path() == image);
        QCOMPARE(later({}), Launch::Forwarded); // sans fichier : la fenêtre passe devant
        QTRY_COMPARE(calls, 2);
        // Une boîte ouverte : le fichier attend qu'elle se ferme
        const QString other = dir.filePath(QStringLiteral("autre.png"));
        QVERIFY(noise(12, 8, 90).save(other));
        QTimer::singleShot(0, &w, [&] {
            w.openFromLaunch({other});
            QTimer::singleShot(500, &w, [] { static_cast<QDialog*>(QApplication::activeModalWidget())->reject(); });
        });
        QDialog box(&w);
        QCOMPARE(box.exec(), int(QDialog::Rejected));
        QCOMPARE(w.currentSession()->path(), image);
        QTRY_COMPARE(w.currentSession()->path(), other);
#ifndef Q_OS_WIN
        // Une demande qui n'en est pas une est laissée là ; la prise n'est qu'à l'utilisateur
        const QString name = dir.filePath(QStringLiteral("imagine.sock"));
        QCOMPARE(QFile::permissions(name) & (QFile::ReadGroup | QFile::WriteGroup | QFile::ReadOther | QFile::WriteOther), QFile::Permissions());
        QLocalSocket wrong;
        wrong.connectToServer(name);
        QVERIFY(wrong.waitForConnected(1000));
        wrong.write("n'importe quoi\n");
        QTRY_COMPARE(wrong.state(), QLocalSocket::UnconnectedState);
        QVERIFY(wrong.readAll().isEmpty() && calls == 2);
#endif
        first.reset();
        QCOMPARE(later({image}), Launch::First);
    }
};

static const UiTestsIn<UiTest457Fichiers> registered;
#include "test_457_fichiers.moc"

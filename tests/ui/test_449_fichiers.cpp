#include "common.h"

#include "core/colormanage.h"
#include "core/exif.h"
#include "batchdialog.h"
#include "documentio.h"
#include "filebands.h"

#include <QProgressDialog>
#include <QThread>

#include <cerrno>

// Enregistrement, objets dynamiques hors du fil principal et profil EXIF
class UiTest449Fichiers : public UiTests {
    Q_OBJECT

    static void noise(const QString& path, int width, int height)
    {
        QImage image(width, height, QImage::Format_RGB32);
        for (int y = 0; y < height; ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < width; ++x) row[x] = qRgb(200, (x * y) & 255, (x ^ y) & 255);
        }
        QVERIFY(image.save(path, "png", 90));
    }

private slots:
    // Deux fenêtres d'Imagine : enregistrer les réglages de l'une garde ceux que l'autre a changés (PhotoCraft #475)
    void otherWindowsSettingsAreKept()
    {
        Preferences().save();
        Preferences here = Preferences::load(), there = Preferences::load();
        QCOMPARE(here, there);
        const int states = here.historyStates;
        there.historyStates = states + 7;
        there.save();
        here.largeTabs = !here.largeTabs;
        here.save();
        Preferences now = Preferences::load();
        QCOMPARE(now.historyStates, states + 7);
        QCOMPARE(now.largeTabs, here.largeTabs);
        here.historyStates = states + 1; // changé ici aussi : le dernier enregistré l'emporte
        here.save();
        QCOMPARE(Preferences::load().historyStates, states + 1);
    }

    // Une taille démesurée est refusée avant tout calcul ; la résolution seule passe (PhotoCraft #1544)
    void hugeResampleIsRefused()
    {
        MainWindow w;
        w.show();
        w.newDocument(64, 48, true);
        Session* s = w.currentSession();
        QSignalSpy refused(s, &Session::refused);
        s->resizeImage(300000, 300000, img::Resample::Bicubic, 0, true, 0);
        QCOMPARE(refused.size(), 1);
        QCOMPARE(s->docRect().size(), QSize(64, 48));
        QVERIFY(!s->isModified());
        s->resizeImage(64, 48, img::Resample::Bicubic, 300, true, 0);
        s->resizeImage(32, 24, img::Resample::Bicubic, 0, true, 0);
        QCOMPARE(refused.size(), 1);
        QCOMPARE(s->docRect().size(), QSize(32, 24));
    }

    // Le lanceur d'un droplet : un raccourci sous Windows (PhotoCraft #13718), un fichier pour soi seul ailleurs (#8870)
    void dropletLauncherTakesNamesAsTheyAre()
    {
        const QString target = QStringLiteral("C:\\Imagine\\é&x.exe"), args = QStringLiteral("--droplet \"C:\\a&calc&b.droplet\"");
        const QByteArray link = shellLink(target, args);
        const auto u16 = [&](qsizetype at) { return static_cast<ushort>(static_cast<uchar>(link[at]) | static_cast<uchar>(link[at + 1]) << 8); };
        const auto text = [&](qsizetype at, qsizetype n) {
            QString out;
            for (qsizetype i = 0; i < n; ++i) out += QChar(u16(at + 2 * i));
            return out;
        };
        QCOMPARE(link.left(20).toHex(), QByteArray("4c0000000114020000000000c000000000000046"));
        QCOMPARE(link.size(), 0x4c + 2 + 2 * args.size() + 0x314 + 4);
        QCOMPARE(u16(20), ushort(0x2a0));
        QCOMPARE(u16(60), ushort(1));
        QCOMPARE(qsizetype(u16(0x4c)), args.size());
        QCOMPARE(text(0x4e, args.size()), args);
        const qsizetype block = 0x4e + 2 * args.size();
        QCOMPARE(link.mid(block, 8).toHex(), QByteArray("14030000010000a0"));
        QCOMPARE(link.mid(block + 8, target.size()), QByteArray("C:\\Imagine\\?&x.exe"));
        QCOMPARE(text(block + 268, target.size() + 1), target + QChar());
        QVERIFY(shellLink(QString(260, u'a'), args).isEmpty());
#ifndef Q_OS_WIN
        QTemporaryDir dir;
        BatchSettings st;
        st.dropletPath = dir.filePath(QStringLiteral("a.droplet"));
        QString launcher, error;
        QVERIFY(writeDroplet(st, {.name = "A", .steps = {{.command = "image.adjustments.invert", .label = "x"}}}, QStringLiteral("imagine"), launcher, error));
        QVERIFY(QFileInfo(launcher).isExecutable());
        QVERIFY(!(QFile::permissions(launcher) & (QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther)));
#endif
    }

    // Ctrl + Inser et Maj + Inser copient et collent, avec F3 et F4 (PhotoCraft #531)
    void insertKeysCopyAndPaste()
    {
#ifdef Q_OS_MACOS
        QSKIP("Pas de touche Inser sur un clavier de Mac.");
#endif
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(40, 30, true);
        canvas->setFocus();
        const auto keys = [&](const char* id) { return w.command(QLatin1String(id))->shortcuts(); };
        QVERIFY(keys("edit.copy").contains(QKeySequence(QStringLiteral("F3"))));
        QVERIFY(keys("edit.paste").contains(QKeySequence(QStringLiteral("F4"))));
        const int layers = w.currentSession()->doc().layerCount();
        w.command(QStringLiteral("select.all"))->trigger();
        QTest::keyClick(canvas, Qt::Key_Insert, Qt::ControlModifier);
        QTest::keyClick(canvas, Qt::Key_Insert, Qt::ShiftModifier);
        QTRY_COMPARE(w.currentSession()->doc().layerCount(), layers + 1);
    }

    void init() { QSettings().clear(); }
    void cleanup()
    {
        QSettings().clear();
        filebands::syncFolder = nullptr;
        documentio::comparing = nullptr;
    }

    // Le dossier pas mis sur disque : le fichier est enregistré, et la barre d'état le dit (PhotoCraft #5420, #9440)
    void folderNotOnDiskIsTold()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        w.newDocument(40, 30, true);
        Session* s = w.currentSession();
        int status = 0;
        QString synced;
        filebands::syncFolder = [&](const QString& d) {
            synced = d;
            return status;
        };
        for (const QString suffix : {QStringLiteral("imagine"), QStringLiteral("psd"), QStringLiteral("png"), QStringLiteral("pdf")})
            for (const int code : {0, EINVAL, EIO}) {
                status = code;
                synced.clear();
                const QString path = dir.filePath(QStringLiteral("a.") + suffix);
                QVERIFY(w.writeFile(w.currentCanvas(), path));
                QVERIFY(QFileInfo(path).size() > 0 && !s->isModified());
                QCOMPARE(synced, dir.path());
                QCOMPARE(w.statusBar()->currentMessage().contains(QStringLiteral("n'a pas pu mettre son dossier sur disque")), code == EIO);
            }
        filebands::syncFolder = nullptr;
        QVERIFY(filebands::folderNotice(dir.filePath(QStringLiteral("a.png"))).isEmpty());
        QVERIFY(filebands::folderNotice(dir.filePath(QStringLiteral("absent/a.png"))).isEmpty());
    }

    // Le fichier d'un autre document ouvert se compare dans un autre fil ; annuler n'écrit rien (PhotoCraft #32920)
    void openFilesAreComparedAside()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.png")), other = dir.filePath(QStringLiteral("b.png")), same = dir.filePath(QStringLiteral("lien.png"));
        noise(path, 20, 20);
        noise(other, 20, 20);
        QVERIFY(QFile::link(path, same));
        MainWindow w;
        w.show();
        QVERIFY(w.openFile(path));
        w.newDocument(10, 10, true);
        const Session* s = w.currentSession();
        std::atomic<bool> apart = false;
        std::atomic<int> pause = 150;
        documentio::comparing = [&] {
            apart = !QThread::isMainThread();
            QThread::msleep(pause);
        };
        bool waiting = true, answered = false;
        QTimer::singleShot(0, &w, [&] { answered = waiting; });
        QVERIFY(documentio::keptOpen(s, same).contains(QStringLiteral("autre document ouvert")));
        waiting = false;
        QVERIFY(apart && answered);
        QVERIFY(documentio::keptOpen(s, other).isEmpty());
        QVERIFY(documentio::keptOpen(s, dir.filePath(QStringLiteral("absent.png"))).isEmpty());
        pause = 3000;
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [] {
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QProgressDialog*>(top); box && box->objectName() == QLatin1String("comparingDialog") && box->isVisible()) box->cancel();
        });
        press.start(20);
        QElapsedTimer clock;
        clock.start();
        QVERIFY(documentio::keptOpen(s, other).contains(QStringLiteral("rien n'est écrit")));
        QVERIFY(clock.elapsed() < 2500);
        QThread::msleep(3100); // le fil abandonné finit avant les variables de l'essai
    }

    // Remplacer le contenu, Rééditer le lien et Mettre à jour laissent la fenêtre répondre
    void smartContentsChangeAside()
    {
        QTemporaryDir dir;
        const QString small = dir.filePath(QStringLiteral("petit.png")), big = dir.filePath(QStringLiteral("grand.png")), linked = dir.filePath(QStringLiteral("lie.png"));
        noise(small, 100, 80);
        noise(big, 5000, 4000);
        noise(linked, 100, 80);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(900, 700, true);
        Session* s = w.currentSession();
        const auto smart = [&] { return s->doc().activeLayer()->smart; };
        bool working = false, answered = false;
        const auto watched = [&](const std::function<bool()>& run) {
            working = true, answered = false;
            QTimer::singleShot(0, &w, [&] { answered = working; });
            const bool done = run();
            working = false;
            return done && answered;
        };
        w.placeFile(false, small);
        w.currentCanvas()->commitTransform();
        QVERIFY(smart());
        const int before = s->history().index();
        QVERIFY(watched([&] { return w.replaceSmartContents(big); }));
        QCOMPARE(smart()->contents->width(), 5000);
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QCOMPARE(smart()->contents->width(), 100);

        w.placeFile(true, linked);
        w.currentCanvas()->commitTransform();
        QVERIFY(smart() && smart()->linked());
        QVERIFY(QFile::remove(linked) && QFile::copy(big, linked));
        QVERIFY(watched([&] {
            w.updateLinkedContent(false);
            return smart()->contents->width() == 5000;
        }));
        QVERIFY(w.relinkSmartObject(small));
        QCOMPARE(smart()->contents->width(), 100);
        QCOMPARE(smart()->linkedPath, small.toStdString());
        QVERIFY(watched([&] { return w.relinkSmartObject(big); }));
        QCOMPARE(smart()->contents->width(), 5000);
    }

    // Un document changé, ou qui n'est plus devant, pendant le calcul ne reçoit pas un résultat périmé
    void staleSmartResultIsDropped()
    {
        MainWindow w;
        w.show();
        w.newDocument(900, 700, true);
        Session* s = w.currentSession();
        const auto slow = [](img::Document& d) {
            QThread::msleep(200);
            d.layer(0).name = "Fini";
            return true;
        };
        QVERIFY(w.editLayersAside(s, QStringLiteral("Essai"), slow, QStringLiteral("Essai")));
        QCOMPARE(s->doc().layer(0).name, std::string("Fini"));
        s->undo();
        const std::string name = s->doc().layer(0).name;
        QTimer::singleShot(0, &w, [&] {
            s->doc().layer(0).pixels.fillRect({0, 0, 5, 5}, {0, 0, 255, 255});
            s->commit(QStringLiteral("Autre"));
        });
        QVERIFY(!w.editLayersAside(s, QStringLiteral("Essai"), slow, QStringLiteral("Essai")));
        QCOMPARE(s->doc().layer(0).name, name);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("a changé")));
        QTimer::singleShot(0, &w, [&] { w.newDocument(20, 20, true); });
        QVERIFY(!w.editLayersAside(s, QStringLiteral("Essai"), slow, QStringLiteral("Essai")));
        QCOMPARE(s->doc().layer(0).name, name);
    }

    // Ouvrir en tant qu'objet dynamique suit la balise sRVB des données EXIF et les règles de couleur, comme Ouvrir (PhotoCraft #204)
    void smartObjectOpensWithItsColours()
    {
        const auto kept = img::colorSettings();
        const auto restore = qScopeGuard([&] { img::colorSettings() = kept; });
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("photo.jpg"));
        QImage image(12, 8, QImage::Format_RGB32);
        image.fill(QColor(200, 60, 40));
        QByteArray jpeg;
        QBuffer buffer(&jpeg);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "jpeg"));
        img::ExifFields fields;
        fields.photo.push_back({0xA001, 3, 1, {1, 0}});
        const std::vector<uint8_t> block = img::exifBlock(fields);
        QByteArray app(reinterpret_cast<const char*>(block.data()), qsizetype(block.size()));
        if (!app.startsWith("Exif")) app.prepend(QByteArray("Exif\0\0", 6));
        const int size = int(app.size()) + 2;
        jpeg.insert(2, QByteArray("\xff\xe1", 2) + char(size >> 8) + char(size & 255) + app);
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly) && file.write(jpeg) == jpeg.size());
        file.close();
        for (const bool ignore : {false, true}) {
            Preferences prefs = Preferences::load();
            prefs.ignoreExifProfile = ignore;
            prefs.save();
            MainWindow w; // relit les réglages de couleur
            img::colorSettings().rgb = "display-p3";
            img::colorSettings().askMismatch = false;
            w.openAsSmartObject(path);
            const img::Document& doc = w.currentSession()->doc();
            QVERIFY(doc.layer(0).smart);
            QVERIFY(doc.color.profile == img::IccProfile::builtin(ignore ? "display-p3" : "srgb"));
            QCOMPARE(doc.layer(0).smart->contents->color.profile != nullptr, !ignore);
        }
        // Une règle Convertir s'applique au document, comme à l'ouverture
        Preferences prefs = Preferences::load();
        prefs.ignoreExifProfile = false;
        prefs.save();
        MainWindow w;
        img::colorSettings().rgb = "display-p3";
        img::colorSettings().askMismatch = false;
        img::colorSettings().policyRgb = img::ColorPolicy::Convert;
        w.openAsSmartObject(path);
        QVERIFY(w.currentSession()->doc().color.profile == img::IccProfile::builtin("display-p3"));
        QVERIFY(w.currentSession()->doc().layer(0).smart);
    }
};

static const UiTestsIn<UiTest449Fichiers> registered;
#include "test_449_fichiers.moc"

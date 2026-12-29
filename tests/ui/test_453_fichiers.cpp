#include "common.h"

#include "appfolders.h"
#include "core/colormanage.h"
#include "core/smartobject.h"
#include "filebands.h"
#include "recovery.h"

#include <QProgressDialog>
#include <QThread>

#include <cerrno>

// Dossier d'une exportation mis sur disque, et liens relus hors du fil principal
class UiTest453Fichiers : public UiTests {
    Q_OBJECT

    static void flat(const QString& path, int width, int height, const QColor& color)
    {
        QImage image(width, height, QImage::Format_RGB32);
        for (int y = 0; y < height; ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < width; ++x) row[x] = qRgb(color.red(), color.green(), (x * y) & 255);
        }
        QVERIFY(image.save(path, "png", 90));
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

    // Une exportation dont le dossier n'est pas mis sur disque le dit, comme un enregistrement, sans retenir la fenêtre (PhotoCraft #5420)
    void exportFolderNotOnDiskIsTold()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        w.newDocument(40, 30, true);
        std::atomic<int> status = 0, count = 0;
        std::atomic<bool> apart = true;
        filebands::syncFolder = [&](const QString& d) {
            if (d == dir.path()) ++count;
            if (QThread::isMainThread()) apart = false;
            return status.load();
        };
        const QString notice = QStringLiteral("n'a pas pu mettre son dossier sur disque");
        for (const int code : {0, int(EINVAL), int(EIO)}) {
            status = code, count = 0;
            w.statusBar()->clearMessage();
            QVERIFY(w.quickExportPng(w.currentCanvas(), dir.filePath(QStringLiteral("a.png"))));
            const QString told = w.statusBar()->currentMessage();
            QTRY_COMPARE(count.load(), 1);
            QThreadPool::globalInstance()->waitForDone();
            QCoreApplication::processEvents();
            QCOMPARE(w.statusBar()->currentMessage().contains(notice), code == EIO);
            QVERIFY(w.statusBar()->currentMessage().startsWith(told)); // le message de l'exportation reste
        }
        QVERIFY(apart);
        count = 0; // cent fichiers : un seul passage
        for (int i = 0; i < 100; ++i) filebands::exported(dir.filePath(QString::number(i)));
        QTRY_COMPARE(count.load(), 1);
    }

    // Un fichier lié enregistré, ou changé par une autre application, se relit et se calcule dans un autre fil
    void linksRefreshAside()
    {
        QTemporaryDir dir;
        const QString linked = dir.filePath(QStringLiteral("lie.png")), big = dir.filePath(QStringLiteral("grand.png")), small = dir.filePath(QStringLiteral("petit.png"));
        flat(linked, 100, 80, Qt::red);
        flat(small, 60, 50, Qt::red);
        flat(big, 5000, 4000, Qt::blue);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(900, 700, true);
        Session* s = w.currentSession();
        w.placeFile(true, linked);
        w.currentCanvas()->commitTransform();
        const auto width = [&] { return s->doc().activeLayer()->smart->contents->width(); };
        QCOMPARE(width(), 100);
        const int before = s->history().index();
        const auto put = [&](const QString& from) { return QFile::remove(linked) && QFile::copy(from, linked); };

        w.newDocument(20, 20, true); // le document qui utilise le lien n'est pas devant
        QVERIFY(put(big));
        bool working = true, answered = false;
        QTimer::singleShot(0, &w, [&] { answered = working; });
        w.refreshLinked(linked);
        working = false;
        QVERIFY(answered);
        QCOMPARE(width(), 5000);
        QCOMPARE(s->history().index(), before + 1);

        // Retouché pendant le calcul : rien n'est écrasé, et la veille des liens reprend une fois ce document devant
        QVERIFY(put(small));
        w.refreshLinked(linked);
        QCOMPARE(width(), 60);
        QVERIFY(put(big));
        QTimer::singleShot(0, &w, [&] {
            s->doc().layer(0).pixels.fillRect({0, 0, 5, 5}, {0, 0, 255, 255});
            s->commit(QStringLiteral("Autre"));
        });
        w.refreshLinked(linked);
        QVERIFY(width() == 5000 || width() == 60); // la retouche peut être passée avant le calcul, pendant la lecture
        QCOMPARE(s->doc().layer(0).pixelAt(2, 2), (img::Rgba8{0, 0, 255, 255}));
        bool aside = false;
        QTimer look;
        connect(&look, &QTimer::timeout, &w, [&] { aside |= w.findChild<QProgressDialog*>(QStringLiteral("asideDialog")) != nullptr; });
        look.start(5);
        w.findChild<DocumentArea*>()->tabs()->setCurrentIndex(0);
        QTRY_COMPARE_WITH_TIMEOUT(width(), 5000, 20000);
        QVERIFY(put(small));
        QTRY_COMPARE_WITH_TIMEOUT(width(), 60, 20000);
        aside = false;
        QVERIFY(put(big));
        QTRY_COMPARE_WITH_TIMEOUT(width(), 5000, 20000);
        QVERIFY(aside);
    }

    // Annuler la mise à jour d'un lien la laisse de côté jusqu'au prochain changement du fichier
    void linkRefreshCanBeCancelled()
    {
        QTemporaryDir dir;
        const QString linked = dir.filePath(QStringLiteral("lie.png")), big = dir.filePath(QStringLiteral("grand.png")), small = dir.filePath(QStringLiteral("petit.png"));
        flat(linked, 100, 80, Qt::red);
        flat(small, 60, 50, Qt::red);
        flat(big, 5000, 4000, Qt::blue);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(900, 700, true);
        Session* s = w.currentSession();
        w.placeFile(true, linked);
        w.currentCanvas()->commitTransform();
        const auto width = [&] { return s->doc().activeLayer()->smart->contents->width(); };
        const int before = s->history().index();
        const auto put = [&](const QString& from) { return QFile::remove(linked) && QFile::copy(from, linked); };
        int stopped = 0;
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [&] {
            if (auto* box = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog")); box && !box->wasCanceled()) box->cancel(), ++stopped;
        });
        press.start(5);
        for (const bool saved : {true, false}) { // après un enregistrement, puis par la veille
            stopped = 0;
            QVERIFY(put(saved ? big : small) && (saved || put(big)));
            if (saved) w.refreshLinked(linked);
            else {
                QFile file(linked);
                QVERIFY(file.open(QIODevice::ReadWrite) && file.setFileTime(QDateTime::currentDateTime().addSecs(30), QFileDevice::FileModificationTime));
            }
            QTRY_VERIFY_WITH_TIMEOUT(stopped > 0, 20000);
            const int once = stopped;
            QTest::qWait(4500);
            QCOMPARE(stopped, once); // pas redemandé toutes les deux secondes
            QCOMPARE(width(), 100);
            QCOMPARE(s->history().index(), before);
        }
        press.stop();
        QVERIFY(put(small));
        QTRY_COMPARE_WITH_TIMEOUT(width(), 60, 20000);
    }

    // Un fichier « portable.txt » à côté du programme garde réglages et données dans ImagineData (PhotoCraft #228)
    void portableCopyKeepsItsSettings()
    {
        QTemporaryDir dir;
        const auto touch = [](const QString& path) { return QFile(path).open(QIODevice::WriteOnly); };
        QVERIFY(appfolders::resolve({}).dir.isEmpty());
        QVERIFY(appfolders::resolve(dir.path()).dir.isEmpty());
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("ImagineData"))));
        QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("portable.txt"))); // un dossier de ce nom ne compte pas
        QVERIFY(appfolders::resolve(dir.path()).dir.isEmpty());
        QVERIFY(QDir(dir.path()).rmdir(QStringLiteral("portable.txt")));
        for (const QString& mark : {QStringLiteral("portable.txt"), QStringLiteral("Imagine.portable")}) {
            QVERIFY(touch(dir.filePath(mark)));
            const appfolders::Place place = appfolders::resolve(dir.path());
            QCOMPARE(place.dir, dir.filePath(QStringLiteral("ImagineData")));
            QVERIFY(place.refused.isEmpty() && QDir(place.dir).isEmpty());
            QVERIFY(QFile::remove(dir.filePath(mark)));
        }
        const QString data = dir.filePath(QStringLiteral("ImagineData"));
        const auto format = QSettings::defaultFormat();
        const QString config = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        {
            const auto back = qScopeGuard([&] {
                appfolders::use({});
                QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
                QSettings::setDefaultFormat(format);
            });
            appfolders::use(data);
            QVERIFY(QSettings().fileName().startsWith(data));
            QVERIFY(RecoveryStore::folder().startsWith(data));
            QVERIFY(appfolders::writable(QStandardPaths::AppConfigLocation).startsWith(data));
            QCOMPARE(appfolders::writable(QStandardPaths::DocumentsLocation), QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
        }
        QCOMPARE(appfolders::writable(QStandardPaths::AppConfigLocation), config);
        QVERIFY(QDir().rmdir(data) && touch(data) && touch(dir.filePath(QStringLiteral("portable.txt")))); // un fichier à sa place
        const appfolders::Place place = appfolders::resolve(dir.path());
        QVERIFY(place.dir.isEmpty());
        QCOMPARE(place.refused, data);
    }
};

static const UiTestsIn<UiTest453Fichiers> registered;
#include "test_453_fichiers.moc"

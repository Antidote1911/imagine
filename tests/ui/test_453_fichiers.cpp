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

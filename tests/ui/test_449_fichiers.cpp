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
};

static const UiTestsIn<UiTest449Fichiers> registered;
#include "test_449_fichiers.moc"

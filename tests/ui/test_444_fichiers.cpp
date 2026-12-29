#include "common.h"

#include "core/parallel.h"
#include "core/pngtext.h"

#include <QProgressDialog>
#include <QThread>

// Fichiers et boîtes : suites du lot de fin décembre
class UiTest444Fichiers : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Les textes d'information d'un PNG survivent à l'enregistrement, au fichier natif et à un titre changé (PhotoCraft #1684)
    void pngTextsAreKept()
    {
        QTemporaryDir dir;
        const auto read = [](const QString& path) {
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) return img::PngTexts{};
            const QByteArray b = f.readAll();
            return img::pngTexts({reinterpret_cast<const uint8_t*>(b.constData()), static_cast<size_t>(b.size())});
        };
        const img::TextMetadata texts{{"Title", "Ancien"}, {"parameters", "seed: 12"}, {"Comment", "日本"}, {"Comment", "deux"}};
        const QString path = dir.filePath(QStringLiteral("a.png"));
        QImage image(20, 10, QImage::Format_RGB32);
        image.fill(Qt::red);
        QByteArray plain;
        QBuffer buffer(&plain);
        buffer.open(QIODevice::WriteOnly);
        QVERIFY(image.save(&buffer, "png"));
        const auto bytes = img::pngWithTexts(std::vector<uint8_t>(plain.begin(), plain.end()), texts);
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        out.close();

        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        QCOMPARE(s->doc().info.title, std::string("Ancien"));
        QVERIFY(s->doc().textMetadata == texts);
        s->doc().layer(0).pixels.fillRect({0, 0, 5, 5}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("file.save"))->trigger();
        QTRY_VERIFY(!s->isModified());
        QVERIFY(read(path).entries == texts);

        img::Document::FileInfo info = s->doc().info;
        info.title = "Neuf";
        s->setFileInfo(info);
        w.command(QStringLiteral("file.save"))->trigger();
        QTRY_VERIFY(!s->isModified());
        img::TextMetadata now = texts;
        now[0].second = "Neuf";
        QVERIFY(read(path).entries == now);

        const QString native = dir.filePath(QStringLiteral("a.imagine"));
        QVERIFY(w.writeSessionFile(s, native));
        img::Document back;
        QString error;
        QVERIFY(Session::readNative(native, back, error));
        QCOMPARE(back.textMetadata.size(), texts.size());
    }

    // Importer décode et met à l'échelle dans un autre fil : la fenêtre répond, et Annuler arrête tout (PhotoCraft #10147)
    void placingRunsAside()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("grande.png"));
        QImage image(6000, 4000, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y) {
            auto* row = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) row[x] = qRgb(200, (x * y) & 255, (x ^ y) & 255);
        }
        QVERIFY(image.save(path, "png", 90));

        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(300, 200, true);
        Session* s = w.currentSession();
        bool placing = true, answered = false;
        QTimer::singleShot(0, &w, [&] { answered = placing; });
        w.placeFile(false, path);
        placing = false;
        QVERIFY(answered);
        QTRY_VERIFY(w.currentCanvas()->isTransforming());
        w.currentCanvas()->commitTransform();
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(s->doc().layer(1).smart);
        QCOMPARE(s->doc().layer(1).smart->contents->width(), 6000);

        // Annuler dans la boîte d'attente
        bool other = false, cancelled = false;
        QString error;
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [&] {
            if (auto* box = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog")); box && box->isVisible()) box->cancel();
        });
        press.start(20);
        QVERIFY(!w.awaitAside(QStringLiteral("Essai"), [&] {
            other = QThread::currentThread() != w.thread();
            for (;;) {
                img::cancellationPoint();
                QThread::msleep(1);
            }
        }, cancelled, error));
        QVERIFY(other && cancelled && error.isEmpty());
        // Un document illisible le dit, sans rien importer
        QVERIFY(!w.awaitAside(QStringLiteral("Essai"), [] { throw std::bad_alloc(); }, cancelled, error));
        QVERIFY(!cancelled && !error.isEmpty());
    }
};

static const UiTestsIn<UiTest444Fichiers> registered;
#include "test_444_fichiers.moc"

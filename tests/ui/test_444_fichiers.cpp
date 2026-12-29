#include "common.h"

#include "core/pngtext.h"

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
};

static const UiTestsIn<UiTest444Fichiers> registered;
#include "test_444_fichiers.moc"

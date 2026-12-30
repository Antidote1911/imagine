#include "common.h"

#include "core/parallel.h"
#include "core/zip.h"
#include "imageio.h"
#include "orafile.h"

#include <QImageReader>

// En-têtes abîmés, OpenRaster écrit sur plusieurs fils, Réduction du bruit d'un .atn
class UiTest470Fichiers : public UiTests {
    Q_OBJECT

private slots:
    // Un BMP de 50 Ko qui annonce 8 388 758 pixels sur une rangée prenait 8 Gio de tuiles
    void oneRowOfMillionsIsRefused()
    {
        QByteArray file(54 + 4000, '\x55');
        const auto put = [&](int at, quint32 v, int n) {
            for (int i = 0; i < n; ++i) file[at + i] = char(v >> 8 * i);
        };
        file[0] = 'B', file[1] = 'M';
        put(2, quint32(file.size()), 4), put(6, 0, 4), put(10, 54, 4), put(14, 40, 4);
        put(18, 0x800096, 4), put(22, 1, 4), put(26, 1, 2), put(28, 24, 2);
        put(30, 0, 4), put(34, 4000, 4), put(38, 2835, 4), put(42, 2835, 4), put(46, 0, 4), put(50, 0, 4);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.bmp"));
        QVERIFY(writeFile(path, file));
        QCOMPARE(QImageReader(path).size(), QSize(0x800096, 1));
        img::Document doc;
        QString error;
        QVERIFY(!imageio::read(path, {}, doc, error));
        QCOMPARE(error, QStringLiteral("Image trop grande."));
        put(18, 1300, 4); // la même image à une taille honnête
        QVERIFY(writeFile(path, file));
        QVERIFY(imageio::read(path, {}, doc, error) && doc.width() == 1300);
    }

    // Le fichier ne dépend ni du nombre de fils ni des bandes : le même qu'écrit par un seul, et ses calques reviennent
    void openRasterOnSeveralThreads()
    {
        for (const auto sample : {img::SampleType::U8, img::SampleType::U16}) {
            img::Document doc(700, 900);
            doc.color.format.sample = sample;
            for (int k = 0; k < 5; ++k) {
                const int i = doc.addLayer("Calque " + std::to_string(k));
                std::vector<float> px(size_t(300) * 520 * 4);
                for (size_t p = 0; p < px.size() / 4; ++p) {
                    const int x = int(p % 300), y = int(p / 300);
                    px[p * 4] = float((x * 7 + y * k) % 97) / 96, px[p * 4 + 1] = float((x ^ y) & 63) / 63, px[p * 4 + 2] = float(k) / 5;
                    px[p * 4 + 3] = x < 3 || y > 510 ? 0.f : float((x + y) % 51) / 50;
                }
                img::writeRgba(doc.layer(i).pixels, doc.color.format.plainRgb8() ? nullptr : &doc.color, {90 * k - 40, 80 * k + 11, 300, 520}, px.data());
                doc.layer(i).fillOpacity = uint8_t(255 - 40 * k);
            }
            const int empty = doc.addLayer("Vide");
            Q_UNUSED(empty);
            QString error;
            const QByteArray several = orafile::encode(doc, error);
            QByteArray one;
            {
                const img::SerialScope alone;
                one = orafile::encode(doc, error);
            }
            QVERIFY(!several.isEmpty() && several == one);
            const std::vector<uint8_t> bytes(several.begin(), several.end());
            const auto zip = img::ZipReader::open(bytes);
            QVERIFY(zip);
            const auto xml = zip->read("stack.xml", size_t(1) << 20);
            QVERIFY(xml);
            const QByteArray text(reinterpret_cast<const char*>(xml->data()), qsizetype(xml->size()));
            QVERIFY2(text.contains("x=\"53\" y=\"91\" src=\"data/layer4.png\""), text.constData()); // le cadre serré du calque 1
            img::Document back;
            QVERIFY(orafile::decode(several, back, error));
            QCOMPARE(back.layerCount(), doc.layerCount());
            const auto near = [](int a, int b) { return std::abs(a - b) <= 1; };
            for (const auto& [x, y] : {std::pair(100, 200), std::pair(260, 333), std::pair(420, 640), std::pair(40, 30)}) {
                const auto a = mergedAt(doc, x, y), b = mergedAt(back, x, y);
                QVERIFY(near(a.r, b.r) && near(a.g, b.g) && near(a.b, b.b) && near(a.a, b.a));
            }
        }
    }

    // Un calque déplacé garde tous ses pixels : son cadre se cherchait là où il était avant
    void openRasterKeepsMovedLayers()
    {
        img::Document doc(1500, 1200), back;
        doc.addLayer("a");
        doc.layer(0).pixels.fillRect({10, 10, 40, 30}, {200, 30, 30, 255});
        for (const auto& [x, y] : {std::pair(900, 700), std::pair(-1000, 40), std::pair(1490, 0)}) {
            doc.layer(0).x = x, doc.layer(0).y = y;
            QString error;
            QVERIFY2(orafile::decode(orafile::encode(doc, error), back, error), qPrintable(error));
            const img::Rect r = back.layer(0).pixels.bounds();
            QVERIFY(r.x <= x + 10 && r.right() >= x + 50);
            QCOMPARE(back.layer(0).pixelAt(x + 10, y + 10), (img::Rgba8{200, 30, 30, 255}));
            QCOMPARE(back.layer(0).pixelAt(x + 49, y + 39), (img::Rgba8{200, 30, 30, 255}));
            QCOMPARE(back.layer(0).pixelAt(x + 50, y + 39).a, uint8_t(0));
        }
    }

    // Trop grand pour être relu : refusé avant d'écrire le moindre calque
    void openRasterRefusesATooLargeLayer()
    {
        img::Document doc(9000, 9000);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect(doc.bounds(), {10, 20, 30, 255});
        QString error;
        QVERIFY(orafile::encode(doc, error).isEmpty());
        QVERIFY2(error.contains("9000 × 9000"), qPrintable(error)); // le cadre des pixels, pas celui des tuiles
    }

    // Les pourcentages à décimales d'une étape « denoise » s'appliquent tels quels (PhotoCraft #31790)
    void denoiseStepKeepsItsDecimals()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, false)->session();
        for (int i = 0; i < 1600; ++i) s->doc().activeLayer()->pixels.fillRect({i % 40, i / 40, 1, 1}, {uint8_t(i * 37 % 256), uint8_t(i * 91 % 256), uint8_t(i * 53 % 256), 255});
        s->commit(QStringLiteral("Bruit"));
        img::ActionStep step{.command = "filter.noise.reduceNoise",
                             .values = {"-", "b:1", "b:0", "s:10", "r:10", "s:0", "r:0", "s:37.25", "r:37", "s:36.5", "r:37", "b:0"}};
        step.hasDialog = step.dialog = true;
        double color = 0, sharpen = 0;
        QTimer::singleShot(300, &w, [&] { // la boîte a reçu ses valeurs
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            color = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("denoiseColor"))->value();
            sharpen = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("denoiseSharpen"))->value();
            dlg->accept();
        });
        const auto before = s->render();
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step}));
        QCOMPARE(color, 37.25);
        QCOMPARE(sharpen, 36.5);
        QVERIFY(s->render() != before);
    }
};

static const UiTestsIn<UiTest470Fichiers> registered;
#include "test_470_fichiers.moc"

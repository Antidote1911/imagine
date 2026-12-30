#include "common.h"

#include "core/fileformat.h"
#include "core/parallel.h"
#include "core/zip.h"
#include "imageio.h"
#include "orafile.h"
#include "psdfiles.h"
#include "session.h"
#include "camerarawdialog.h"
#include "filterdialogs.h"
#include "imageprocessor.h"
#include "kys.h"
#include "lensprofile.h"
#include "toolpresets.h"

#include <QImageReader>
#include <QProgressDialog>

#include <random>

// Ce qui s'écrit doit se rouvrir ; toute lecture hors du fil de la fenêtre, avec Annuler
class UiTest478Fichiers : public UiTests {
    Q_OBJECT

    static QByteArray readFile(const QString& path)
    {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }

private slots:
    // Plus d'un Gio de calques : écrit et relu. La mémoire décide, plus une limite fixe
    void openRasterReopensManyLayers()
    {
        const int most = QImageReader::allocationLimit();
        QImageReader::setAllocationLimit(4096); // comme le programme
        const auto reset = qScopeGuard([most] { QImageReader::setAllocationLimit(most), psdfiles::setReadBudget(0); });
        psdfiles::setReadBudget(uint64_t(600) << 20);
        img::Document doc(9000, 5000), back;
        for (int k = 0; k < 3; ++k) {
            doc.addLayer("Calque");
            doc.layer(k).pixels.fillRect(doc.bounds(), {uint8_t(40 * k), 20, 30, 255});
        }
        QString error;
        QStringList notes;
        const QByteArray file = orafile::encode(doc, error, &notes);
        QVERIFY2(!file.isEmpty(), qPrintable(error));
        QCOMPARE(notes, QStringList());
        QVERIFY2(orafile::decode(file, back, error), qPrintable(error));
        QCOMPARE(back.layerCount(), 3);
        QCOMPARE(back.layer(2).pixelAt(8999, 4999), (img::Rgba8{80, 20, 30, 255}));
    }

    // Moins de mémoire libre que de pixels : signalé. Plus que l'ordinateur n'en a : refusé, l'ancien fichier reste
    void openRasterSaysWhatCannotReopen()
    {
        const auto reset = qScopeGuard([] { psdfiles::setReadBudget(0); });
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.ora"));
        img::Document doc(300, 200), back;
        doc.addLayer("a");
        doc.layer(0).pixels.fillRect(doc.bounds(), {200, 30, 30, 255});
        QString error;
        QStringList notes;
        psdfiles::setReadBudget(100000, 1000000);
        QVERIFY2(orafile::write(path, doc, error, &notes), qPrintable(error));
        QCOMPARE(notes.size(), 1);
        QVERIFY(notes.first().startsWith(QStringLiteral("Rouvrir ce fichier demanderait")));
        QVERIFY(!orafile::read(path, back, error));
        psdfiles::setReadBudget(100000, 200000);
        const QByteArray before = readFile(path);
        QVERIFY(!orafile::write(path, doc, error));
        QVERIFY2(error.startsWith(QStringLiteral("Rouvrir ce fichier demanderait")), qPrintable(error));
        QCOMPARE(readFile(path), before);
        // Trop loin de l'image
        psdfiles::setReadBudget(0);
        doc.layer(0).x = 1300000;
        QVERIFY(!orafile::write(path, doc, error));
        QCOMPARE(readFile(path), before);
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

    // Un caractère de commande dans un nom rendait stack.xml illisible
    void openRasterNamesStayReadable()
    {
        img::Document doc(20, 20), back;
        doc.addLayer(std::string("a\x01" "b\x1b é\n<&\"😀"));
        doc.layer(0).pixels.fillRect(doc.bounds(), {200, 30, 30, 255});
        QString error;
        const QByteArray file = orafile::encode(doc, error);
        QVERIFY2(orafile::decode(file, back, error), qPrintable(error));
        QCOMPARE(QString::fromStdString(back.layer(0).name), QStringLiteral("ab é\n<&\"😀"));
    }

    // Qt écrit ces images sans pouvoir les relire
    void qtFormatsRefuseWhatTheyCannotRead()
    {
        QTemporaryDir dir;
        const auto refused = [&](const char* suffix, int w, int h) {
            img::Document doc(w, h);
            doc.addLayer("Fond");
            doc.layer(0).pixels.fillRect({0, 0, std::min(w, 50), std::min(h, 50)}, {200, 30, 30, 255});
            QString error;
            const QByteArray bytes = imageio::write(doc, QLatin1String(suffix), {}, error);
            if (bytes.isEmpty()) return error;
            const QString path = dir.filePath(QStringLiteral("a.") + QLatin1String(suffix));
            img::Document back;
            return writeFile(path, bytes) && imageio::read(path, {}, back, error) && back.width() == w ? QStringLiteral("relu") : QStringLiteral("piège");
        };
        QCOMPARE(refused("xbm", 32768, 2), QStringLiteral("XBM : 32767 × 32767 pixels au plus."));
        QCOMPARE(refused("xpm", 2, 32768), QStringLiteral("XPM : 32767 × 32767 pixels au plus."));
        QCOMPARE(refused("xbm", 32767, 2), QStringLiteral("relu"));
        QCOMPARE(refused("xpm", 32767, 2), QStringLiteral("relu"));
        QCOMPARE(refused("gif", 65536, 2), QStringLiteral("GIF : 65535 × 65535 pixels au plus."));
        QCOMPARE(refused("gif", 65535, 2), QStringLiteral("relu"));
        QCOMPARE(refused("bmp", 30000, 10000), QStringLiteral("BMP : 268 millions de pixels au plus."));
        QCOMPARE(refused("gif", 30000, 10000), QStringLiteral("GIF : 268 millions de pixels au plus."));
        QCOMPARE(refused("bmp", 40000, 3), QStringLiteral("relu"));
    }

    // Un .imagine que la lecture refuserait ne remplace pas l'ancien
    void nativeFileKeepsTheOldOne()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.imagine"));
        img::Document doc(20, 20);
        doc.addLayer("Fond");
        QString error;
        QVERIFY(Session::writeCopy(doc, path, error, false));
        const QByteArray before = readFile(path);
        doc.layer(0).x = 1 << 29;
        QVERIFY(!Session::writeCopy(doc, path, error, false));
        QVERIFY(error.contains(QStringLiteral("trop loin")));
        QCOMPARE(readFile(path), before);
    }

    // La vignette d'un PSD vient des rangées de l'image fusionnée : la même que composée à part
    void psdPreviewFromTheMergedImage()
    {
        img::Document doc(900, 700);
        for (int k = 0; k < 3; ++k) {
            doc.addLayer("Calque");
            for (int i = 0; i < 60; ++i) doc.layer(k).pixels.fillRect({(i * 97 + k * 31) % 800, i * 11, 120, 60}, {uint8_t(i * 4), uint8_t(k * 90), uint8_t(255 - i * 3), uint8_t(120 + i * 2)});
        }
        doc.layer(1).blend = img::BlendMode::Multiply;
        imageio::ThumbnailSum sum(900, 700, 160);
        for (int y = 0; y < 700; y += 256) {
            const int n = std::min(256, 700 - y);
            std::vector<uint8_t> px(size_t(900) * size_t(n) * 4);
            doc.composite({0, y, 900, n}, px.data(), 900 * 4);
            sum.add(px.data(), y, n);
            QCOMPARE(sum.whole(), y + n == 700);
        }
        QCOMPARE(sum.image(), imageio::thumbnail(doc, 160));
        // Et le fichier la porte, que l'image fusionnée soit composée ou laissée blanche
        QTemporaryDir dir;
        QString error;
        QByteArray jpeg[2];
        for (const bool merged : {true, false}) {
            const QString path = dir.filePath(QStringLiteral("a.psd"));
            QVERIFY2(psdfiles::write(path, doc, error, nullptr, merged, true, true), qPrintable(error));
            const QByteArray bytes = readFile(path);
            const auto from = bytes.indexOf(QByteArray::fromHex("ffd8ff"));
            const auto to = bytes.indexOf(QByteArray::fromHex("ffd9"), from);
            QVERIFY(from > 0 && to > from);
            jpeg[merged] = bytes.mid(from, to - from);
        }
        QVERIFY(jpeg[0] == jpeg[1]);
    }

    // Les préréglages que l'interface lit elle-même, abîmés au hasard : refusés ou lus, sans planter ni boucler
    void damagedPresetsAreReadSafely()
    {
        struct Kind {
            const char* name;
            QByteArray good;
            std::function<bool(const QByteArray&)> read;
        };
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("a.tpl"));
        ToolPresetLibrary& tools = ToolPresetLibrary::instance();
        const auto clean = qScopeGuard([&] {
            QString error;
            tools.resetSet(ToolPresetLibrary::Mode::Replace, error);
        });
        QString error;
        QVERIFY2(tools.saveSet(file, error), qPrintable(error));
        ImageProcessorSettings processor;
        processor.jpeg = true;
        img::CameraRaw raw;
        raw.exposure = 1;
        LensPreset lens;
        lens.correction.vignetteAmount = 20;
        const std::vector<Kind> kinds{
            {"tpl", readFile(file), [&](const QByteArray& b) { return writeFile(file, b) && tools.loadSet(file, ToolPresetLibrary::Mode::Replace, error); }},
            {"kys", "<photoshop-keyboard-shortcuts filename=\"Retouche\"><command name=\"Ouvrir\" id=\"1\"><shortcut>Ctrl+O</shortcut></command></photoshop-keyboard-shortcuts>",
             [](const QByteArray& b) { return kys::read(b).error.isEmpty(); }},
            {"xmp", saveCameraRawXmp(raw), [&](const QByteArray& b) { return loadCameraRawXmp(b, {}, nullptr, &error).has_value(); }},
            {"lens", encodeLensPreset(lens), [](const QByteArray& b) { return decodeLensPreset(b).has_value(); }},
            {"denoise", encodeDenoisePreset({}), [](const QByteArray& b) { return decodeDenoisePreset(b).has_value(); }},
            {"processeur", processor.encode(), [](const QByteArray& b) { return ImageProcessorSettings::decode(b).has_value(); }},
            {"processeur.xml", processor.encodeXml(), [&](const QByteArray& b) { return ImageProcessorSettings::decodeXml(b, processor).has_value(); }},
            {"pal", "JASC-PAL\n0100\n3\n1 2 3\n4 5 6\n7 8 9\n", [](const QByteArray& b) { return colorui::readTable(b, QStringLiteral("pal")).has_value(); }},
        };
        std::mt19937 rng(478);
        for (const Kind& k : kinds) {
            QVERIFY2(!k.good.isEmpty() && k.read(k.good), k.name);
            QElapsedTimer clock;
            clock.start();
            for (int i = 0; i < 400; ++i) {
                QByteArray b = k.good;
                for (int hits = 1 + int(rng() % 4); hits > 0 && !b.isEmpty(); --hits) {
                    const auto at = qsizetype(rng() % size_t(b.size())), n = 1 + qsizetype(rng() % 40);
                    switch (rng() % 5) {
                    case 0: b[at] = char(rng()); break;
                    case 1: b.truncate(at); break;
                    case 2: b.remove(at, n); break;
                    case 3: b.insert(qsizetype(rng() % size_t(b.size())), b.mid(at, n)); break;
                    default: b.replace(at, std::min<qsizetype>(4, b.size() - at), QByteArray("\xff\xff\xff\xff999999999").mid(rng() % 2 ? 0 : 4)); break;
                    }
                }
                (void)k.read(b);
            }
            QVERIFY2(clock.elapsed() < 60000, k.name);
        }
    }

    // Plusieurs fichiers choisis dans Ouvrir en tant qu'objet dynamique : un document chacun, dans l'ordre choisi, le dernier devant ;
    // un fichier illisible n'arrête pas les autres (PhotoCraft #28779)
    void severalFilesOpenAsSmartObjects()
    {
        QTemporaryDir dir;
        QStringList paths;
        for (const char* name : {"zeta.png", "mauvais.png", "alpha.png"}) {
            paths << dir.filePath(QLatin1String(name));
            QImage image(8, 6, QImage::Format_RGB32);
            image.fill(Qt::white);
            if (paths.size() == 2) QVERIFY(writeFile(paths.last(), "pas une image"));
            else QVERIFY(image.save(paths.last(), "png"));
        }
        MainWindow w;
        w.show();
        QTimer close;
        int said = 0;
        connect(&close, &QTimer::timeout, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) ++said, box->accept();
        });
        close.start(20);
        const auto choose = [&](const QStringList& files) { // dans la boîte de Qt
            QStringList names;
            for (const QString& f : files) names << QLatin1Char('"') + f + QLatin1Char('"');
            QTimer::singleShot(100, &w, [names] {
                if (auto* box = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                    box->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(names.join(QLatin1Char(' ')));
                    static_cast<QDialog*>(box)->accept();
                }
            });
            w.openAsSmartObject();
        };
        choose(paths);
        QCOMPARE(said, 1);
        const auto* tabs = w.findChild<DocumentArea*>()->tabs();
        QCOMPARE(tabs->count(), 2);
        QVERIFY(tabs->tabText(0).startsWith(QStringLiteral("zeta-1")) && tabs->tabText(1).startsWith(QStringLiteral("alpha-1")));
        QVERIFY(w.currentSession()->title() == QStringLiteral("alpha-1") && w.currentSession()->doc().layer(0).smart);
        // Annuler la lecture d'un grand fichier : les suivants ne s'ouvrent pas
        const QString big = dir.filePath(QStringLiteral("grande.png"));
        QImage image(6000, 4000, QImage::Format_RGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) reinterpret_cast<QRgb*>(image.scanLine(y))[x] = qRgb(200, (x * y) & 255, (x ^ y) & 255);
        QVERIFY(image.save(big, "png", 90));
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [&] {
            if (auto* box = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog"))) box->cancel();
        });
        press.start(2);
        choose({big, paths[0]});
        QCOMPARE(tabs->count(), 2);
        QCOMPARE(said, 1);
    }

    // Ouvrir et Version précédente : lus dans un autre fil, la fenêtre répond ; Annuler garde tout
    void filesAreReadAside()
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
        bool cancel = false;
        int seen = 0;
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [&] {
            auto* box = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog"));
            if (!box || box->wasCanceled()) return;
            ++seen;
            if (cancel) box->cancel();
        });
        press.start(2);
        QVERIFY(w.openFile(path));
        QVERIFY(seen > 0);
        Session* s = w.currentSession();
        const int documents = w.findChild<DocumentArea*>()->tabs()->count();
        s->doc().layer(0).pixels.fillRect({0, 0, 50, 50}, {1, 2, 3, 255});
        s->commit(QStringLiteral("Retouche"));
        const int state = s->history().index();
        cancel = true, seen = 0;
        w.command(QStringLiteral("file.revert"))->trigger();
        QVERIFY(seen > 0);
        QCOMPARE(s->history().index(), state);
        QCOMPARE(s->doc().layer(0).pixelAt(5, 5), (img::Rgba8{1, 2, 3, 255}));
        QVERIFY(s->isModified());
        const QString other = dir.filePath(QStringLiteral("autre.png"));
        QVERIFY(QFile::copy(path, other));
        QVERIFY(!w.openFile(other));
        QCOMPARE(w.findChild<DocumentArea*>()->tabs()->count(), documents);
        // Plusieurs fichiers : Annuler arrête tout, sans demander les suivants
        seen = 0;
        QVERIFY(!w.loadFilesIntoStack({path, other}, false));
        QCOMPARE(seen, 1);
        QString error;
        seen = 0;
        PhotomergeChoice choice;
        choice.paths = {path, other};
        QVERIFY(!w.photomerge(choice, error) && error.isEmpty());
        QCOMPARE(seen, 1);
        cancel = false;
        w.command(QStringLiteral("file.revert"))->trigger();
        QVERIFY(s->history().index() == state + 1 && s->doc().layer(0).pixelAt(5, 5).r == 200);
    }
};

static const UiTestsIn<UiTest478Fichiers> registered;
#include "test_478_fichiers.moc"

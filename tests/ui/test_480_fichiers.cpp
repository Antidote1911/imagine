#include "common.h"

#include "../rawfixture.h"
#include "camerarawdialog.h"
#include "core/colormode.h"
#include "core/imagefile.h"
#include "core/zip.h"
#include "fileinfodialog.h"
#include "imageio.h"
#include "krafile.h"
#include "psdfiles.h"
#include "rawopen.h"
#include "rawseries.h"
#include "session.h"

#include <QLocale>
#include <QProgressDialog>
#include <QTranslator>

// Lot 480 : formats Krita et RAW, lectures hors du fil de la fenêtre
class UiTest480Fichiers : public UiTests {
    Q_OBJECT

    // Un document Krita d'un calque, dont chaque tuile couvre tile × tile pixels bleus, et son pixel par défaut
    static QByteArray krita(int w, int h, int tile, const std::vector<std::pair<int, int>>& at, bool filled = false)
    {
        std::string head = "VERSION 2\nTILEWIDTH " + std::to_string(tile) + "\nTILEHEIGHT " + std::to_string(tile) + "\nPIXELSIZE 4\nDATA " + std::to_string(at.size()) + "\n";
        std::vector<uint8_t> tiles(head.begin(), head.end()), raw{0};
        for (int i = 0; i < tile * tile; ++i) raw.insert(raw.end(), {255, 0, 0, 255});
        for (const auto& [x, y] : at) {
            const std::string l = std::to_string(x) + "," + std::to_string(y) + ",LZF," + std::to_string(raw.size()) + "\n";
            tiles.insert(tiles.end(), l.begin(), l.end());
            tiles.insert(tiles.end(), raw.begin(), raw.end());
        }
        const std::string mime = "application/x-krita", doc = "<DOC><IMAGE name=\"e\" width=\"" + std::to_string(w) + "\" height=\"" + std::to_string(h) +
            "\" colorspacename=\"RGBA\"><layers><layer nodetype=\"paintlayer\" name=\"a\" filename=\"l\" colorspacename=\"RGBA\"/></layers></IMAGE></DOC>";
        img::ZipWriter z;
        z.add("mimetype", {mime.begin(), mime.end()}, true);
        z.add("maindoc.xml", {doc.begin(), doc.end()});
        z.add("e/layers/l", tiles);
        if (filled) z.add("e/layers/l.defaultpixel", {0, 255, 0, 255});
        const std::vector<uint8_t> file = z.finish();
        return QByteArray(reinterpret_cast<const char*>(file.data()), qsizetype(file.size()));
    }

    // Compte les boîtes d'attente de w, et les annule si cancel
    struct Boxes {
        QTimer look;
        int seen = 0;
        bool cancel = false;
        QStringList labels;
        explicit Boxes(MainWindow& w)
        {
            connect(&look, &QTimer::timeout, &w, [this, &w] {
                auto* box = w.findChild<QProgressDialog*>(QStringLiteral("asideDialog"));
                if (!box || box->wasCanceled()) return;
                ++seen;
                if (!labels.contains(box->labelText())) labels << box->labelText();
                if (cancel) box->cancel();
            });
            look.start(2);
        }
    };

private slots:
    // Les messages du format Krita se cherchent dans le contexte « Krita » : ils y sont traduits
    void kritaMessagesAreTranslated()
    {
        QTranslator english;
        QVERIFY(english.load(QStringLiteral(":/i18n/imagine_en.qm")));
        for (const char* text : {"en-tête de fichier de tuiles abîmé", "les calques décodés dépassent les %1 qu'Imagine peut prendre en ce moment sur cet ordinateur"})
            QVERIFY2(!english.translate("Krita", text).isEmpty(), text);
    }

    // Le canevas et les calques de plus d'un Gio s'ouvrent : la mémoire décide, et le refus dit combien
    void kritaReadsWhatMemoryAllows()
    {
        const auto reset = qScopeGuard([] { psdfiles::setReadBudget(0); });
        img::Document doc;
        QString error;
        psdfiles::setReadBudget(uint64_t(2) << 30);
        QVERIFY2(krafile::decode(krita(20000, 15000, 64, {{0, 0}, {19936, 14912}}), doc, error), qPrintable(error));
        QCOMPARE(doc.width(), 20000);
        QCOMPARE(doc.layer(0).pixelAt(19940, 14920), (img::Rgba8{0, 0, 255, 255}));
        // Deux tuiles du document, à 4 octets par pixel en 8 bits
        const QByteArray two = krita(1000, 800, 64, {{0, 0}, {512, 512}});
        psdfiles::setReadBudget(2 * 256 * 256 * 4);
        QVERIFY2(krafile::decode(two, doc, error), qPrintable(error));
        psdfiles::setReadBudget(2 * 256 * 256 * 4 - 1);
        QVERIFY(!krafile::decode(two, doc, error));
        QVERIFY2(error.contains(QStringLiteral("qu'Imagine peut prendre")) && error.contains(QLocale().formattedDataSize(2 * 256 * 256 * 4 - 1)), qPrintable(error));
        // Le pixel par défaut remplit toute l'image, et compte aussi
        const QByteArray filled = krita(1000, 800, 64, {{0, 0}}, true);
        psdfiles::setReadBudget(1000 * 800 * 4);
        QVERIFY(!krafile::decode(filled, doc, error));
        psdfiles::setReadBudget(1000 * 800 * 4 + 256 * 256 * 4);
        QVERIFY2(krafile::decode(filled, doc, error), qPrintable(error));
        QCOMPARE(doc.layer(0).pixelAt(999, 799), (img::Rgba8{0, 255, 0, 255}));
        QCOMPARE(doc.layer(0).pixelAt(10, 10), (img::Rgba8{0, 0, 255, 255}));
    }

    // Enregistrer les images : la netteté de sortie, aux forces mesurées, suit la résolution sur papier et laisse les aplats
    // (PhotoCraft #28746)
    void rawOutputSharpening()
    {
        constexpr int w = 960, h = 640;
        const auto chart = [&](int medium, int level, double ppi) {
            img::FlatImage f;
            f.allocate(w, h, {img::ColorMode::Rgb, img::SampleType::U16});
            const auto fill = [&](QRect r, float red, float green, float blue) {
                for (int y = r.top(); y <= r.bottom(); ++y)
                    for (int x = r.left(); x <= r.right(); ++x) {
                        uint8_t* px = f.at(size_t(y) * w + size_t(x));
                        const float v[] = {red, green, blue, 255};
                        for (int c = 0; c < 4; ++c) img::writeSample(px, f.format.sample, c, v[c] / 255);
                    }
            };
            const auto grey = [&](QRect r, float v) { fill(r, v, v, v); };
            grey({0, 0, w, h}, 118);
            for (int x = 80; x < w; x += 160) grey({x, 0, 1, h}, 20);
            for (int y = 80; y < h; y += 160) grey({0, y, w, 1}, 20);
            const float patches[6][3] = {{200, 40, 40}, {40, 180, 60}, {40, 80, 200}, {210, 190, 40}, {180, 50, 180}, {40, 180, 190}};
            for (int i = 0; i < 6; ++i) fill({48 + i * 144, 48, 112, 144}, patches[i][0], patches[i][1], patches[i][2]);
            const float steps[] = {0, 23, 46, 70, 93, 116, 139, 162, 185, 209, 232, 255};
            for (int i = 0; i < 12; ++i) grey({48 + i * 72, 260, 72, 160}, steps[i]);
            const float bright[] = {0.75f, 0.85f, 0.95f, 1};
            for (int i = 0; i < 4; ++i) grey({48 + i * 216, 470, 176, 120}, bright[i] * 255);
            img::Document doc = img::documentFromFlat(f, "a", "b");
            rawio::sharpenOutput(doc, medium, level, ppi);
            std::vector<float> px(size_t(w) * h * 4);
            img::readRgba(doc.layer(0).pixels, &doc.color, {0, 0, w, h}, px.data());
            return px;
        };
        const auto base = chart(0, 1, 300);
        const auto change = [&](const std::vector<float>& px) {
            double sum = 0;
            for (size_t i = 0; i < px.size(); ++i)
                if (i % 4 != 3) sum += std::pow((double(px[i]) - double(base[i])) * 255, 2);
            return std::sqrt(sum / (double(w) * h * 3));
        };
        const double targets[3][3] = {{1.50, 2.52, 4.08}, {3.43, 5.82, 10.34}, {3.07, 5.20, 9.16}};
        for (int medium = 1; medium <= 3; ++medium)
            for (int level = 0; level < 3; ++level) {
                const double got = change(chart(medium, level, 300)), want = targets[medium - 1][level];
                QVERIFY2(std::abs(got - want) <= want / 4, qPrintable(QStringLiteral("%1 %2 : %3 pour %4").arg(medium).arg(level).arg(got).arg(want)));
            }
        QVERIFY(std::abs(change(chart(3, 1, 150)) - 4.47) <= 4.47 / 4);
        QVERIFY(chart(1, 1, 72) == chart(1, 1, 300));
        const auto standard = chart(2, 1, 300);
        const size_t flat = (size_t(220) * w + 780) * 4; // loin de tout bord
        QVERIFY(std::abs(standard[flat] - base[flat]) < 1e-4f);
    }

    // Elle passe après la réduction, en plus de la netteté de la photo
    void rawOutputSharpeningComesLast()
    {
        QTemporaryDir dir;
        const auto dng = bayerDng({}, {}, {.level = [](unsigned x, unsigned y) { return (x / 16 + y / 16) % 2 ? 30000u : 6000u; }});
        const QString path = dir.filePath(QStringLiteral("a.dng"));
        QVERIFY(writeFile(path, QByteArray(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()))));
        const auto saved = [&](int sharpen, float detail) {
            rawio::SaveImages o;
            o.format = QStringLiteral("tif");
            o.depth = 16;
            o.resize = true;
            o.fit = rawio::SaveImages::Fit::LongSide;
            o.side = 64;
            o.sharpen = sharpen;
            rawio::Recipe recipe;
            recipe.settings.sharpenAmount = detail;
            const auto report = rawio::saveImages({{path, recipe}}, o);
            img::Document doc;
            QString error;
            if (report.files.size() != 1 || !imageio::read(report.files[0], {}, doc, error)) return std::vector<float>();
            std::vector<float> px(64 * 48 * 4);
            img::readRgba(doc.layer(0).pixels, &doc.color, {0, 0, 64, 48}, px.data());
            return px;
        };
        for (const float detail : {0.f, 60.f}) {
            const auto plain = saved(0, detail), sharp = saved(3, detail);
            QVERIFY(!plain.empty() && plain.size() == sharp.size());
            // Le même calcul que sharpenOutput sur le fichier réduit sans netteté de sortie
            img::FlatImage f;
            f.allocate(64, 48, {img::ColorMode::Rgb, img::SampleType::U16});
            for (size_t i = 0; i < plain.size(); ++i) img::writeSample(f.at(i / 4), f.format.sample, int(i % 4), plain[i]);
            img::Document doc = img::documentFromFlat(f, "a", "b");
            rawio::sharpenOutput(doc, 3, rawio::SaveImages().amount, rawio::SaveImages().resolution);
            std::vector<float> want(plain.size());
            img::readRgba(doc.layer(0).pixels, &doc.color, {0, 0, 64, 48}, want.data());
            float worst = 0, effect = 0;
            for (size_t i = 0; i < want.size(); ++i) worst = std::max(worst, std::abs(want[i] - sharp[i])), effect = std::max(effect, std::abs(want[i] - plain[i]));
            QVERIFY2(worst < 0.002f && effect > 0.05f, qPrintable(QStringLiteral("%1 %2").arg(worst).arg(effect)));
        }
    }

    // Une photo dont le nom commence par un point, sans extension, propose et lit « .nom.xmp » (PhotoCraft #28701)
    void rawSettingsOfADotFile()
    {
        QTemporaryDir dir;
        img::FlatImage flat;
        QVERIFY(flat.allocate(60, 40, {img::ColorMode::Rgb, img::SampleType::U16}));
        const auto session = std::make_unique<Session>(img::documentFromFlat(flat, "a", "b"), QString());
        for (const auto& [name, wanted] : {std::pair{".cachee", ".cachee.xmp"}, std::pair{"photo.v2.dng", "photo.v2.xmp"}}) {
            CameraRawDialog dlg(nullptr, session.get());
            dlg.opening(dir.filePath(QString::fromLatin1(name)), {}, {}, {});
            QCOMPARE(dlg.suggestedXmp(), dir.filePath(QString::fromLatin1(wanted)));
        }
    }

    // Un geste avant la fin de la lecture de l'historique : une boîte, dont Annuler garde le document sans son historique
    void storedHistoryWaitCanBeCancelled()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.imagine"));
        {
            MainWindow w;
            auto* canvas = w.newDocument(3000, 2000, true);
            Session* s = canvas->session();
            s->setHistoryStored(true);
            uint32_t seed = 9;
            for (int k = 0; k < 6; ++k) {
                for (int ty = 0; ty < 7; ++ty)
                    for (int tx = 0; tx < 11; ++tx)
                        for (uint8_t& v : s->doc().activeLayer()->pixels.writable(tx, ty).px) v = uint8_t((seed = seed * 1664525u + 1013904223u) >> 24) | 128;
                s->commit(QStringLiteral("Bruit"));
            }
            QVERIFY(w.writeFile(canvas, path, false));
            s->setUnsaved(false);
        }
        for (const bool cancel : {false, true}) {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QVERIFY(w.openFile(path));
            Session* s = w.currentSession();
            if (!s->loadingHistory()) QSKIP("historique lu trop vite");
            Boxes boxes(w);
            boxes.cancel = cancel;
            // La lecture ne finit qu'une fois la boîte vue, si rapide que soit la machine
            bool asked = false;
            s->waitHistory = [&, wait = s->waitHistory](const std::function<bool()>& ended, std::atomic<bool>& stop) {
                asked = true;
                wait([&] { return ended() && (boxes.seen > 0 || stop); }, stop);
            };
            QTest::keyClick(w.currentCanvas(), Qt::Key_X);
            QVERIFY(!s->loadingHistory());
            if (!asked) QSKIP("historique lu trop vite");
            QVERIFY(boxes.seen > 0);
            QVERIFY(boxes.labels.first().contains(QStringLiteral("historique")));
            QCOMPARE(s->history().count(), cancel ? 1 : 7);
            QVERIFY(!s->isModified() && s->historyStored());
            auto* told = w.findChild<QMessageBox*>(QStringLiteral("historyLost"));
            QCOMPARE(told != nullptr, cancel);
            if (told) {
                QVERIFY(told->text().contains(QStringLiteral("Lecture annulée")));
                told->close();
            }
        }
    }

    // Une photo RAW se lit et se développe hors du fil de la fenêtre ; Annuler n'ouvre rien et ne dit rien
    void rawPhotoIsReadAside()
    {
        const auto before = rawio::Defaults::load();
        const auto restore = qScopeGuard([&] { before.save(); });
        rawio::Defaults defaults;
        defaults.interactive = false;
        defaults.save();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.dng"));
        const auto dng = bayerDng({}, {}, {.level = [](unsigned x, unsigned y) { return 2000 + (x * 13 + y * 7) % 40000; }, .width = 3000, .height = 2000});
        QVERIFY(writeFile(path, QByteArray(reinterpret_cast<const char*>(dng.data()), qsizetype(dng.size()))));
        img::Document plain;
        QString error;
        QVERIFY2(imageio::read(path, {}, plain, error), qPrintable(error));
        readFileMetadata(path, {}, plain);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Boxes boxes(w);
        const auto documents = [&] { return w.findChild<DocumentArea*>()->tabs()->count(); };
        const int start = documents();
        QVERIFY(w.openFile(path));
        QVERIFY(boxes.seen > 0);
        QCOMPARE(documents(), start + 1);
        QCOMPARE(w.currentSession()->doc().layer(0).pixels.pixel(1234, 987), plain.layer(0).pixels.pixel(1234, 987));
        QVERIFY(plain.camera != img::CameraRows{} && w.currentSession()->doc().camera == plain.camera); // les métadonnées aussi
        // Annuler, et aucune boîte d'erreur ne vient
        const QString other = dir.filePath(QStringLiteral("b.dng"));
        QVERIFY(QFile::copy(path, other));
        boxes.cancel = true, boxes.seen = 0;
        QVERIFY(!w.openFile(other));
        QVERIFY(boxes.seen > 0);
        QCOMPARE(documents(), start + 1);
        // Par la lecture commune aussi : pile de fichiers, objet dynamique
        QString why;
        bool cancelled = false;
        QVERIFY(!w.readContents(other, &why, &cancelled) && cancelled);
    }
};

static const UiTestsIn<UiTest480Fichiers> registered;
#include "test_480_fichiers.moc"

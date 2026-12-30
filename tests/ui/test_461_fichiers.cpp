#include "common.h"

#include "../rawfixture.h"
#include "actionspanel.h"
#include "batchdialog.h"
#include "camerarawdialog.h"
#include "core/imagefile.h"
#include "core/parallel.h"
#include "documentio.h"
#include "imageio.h"
#include "imageprocessor.h"
#include "psdfiles.h"

#include <QtEndian>
#include <zlib.h>

// Images lues et écrites par bandes, lots et actions
class UiTest461Fichiers : public UiTests {
    Q_OBJECT

    // Un dégradé dont l'alpha varie, dans un document d'un calque
    static img::Document shaded(int w, int h, bool alpha)
    {
        QImage image(w, h, alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) reinterpret_cast<QRgb*>(image.scanLine(y))[x] = qRgba(x * 255 / w, y * 255 / h, (x / 40 + y / 40) % 2 * 90, alpha && y >= h / 2 ? 255 - x % 128 : 255);
        return Session::documentFromImage(image);
    }

private slots:
    // Un WebP écrit et lu par bandes : sans perte, les pixels du document ; avec perte, aucune couture entre deux bandes
    void webpGoesByBands()
    {
        QTemporaryDir dir;
        for (const bool alpha : {false, true}) {
            const img::Document doc = shaded(301, 701, alpha);
            for (const int quality : {100, 85}) {
                const QString path = dir.filePath(QStringLiteral("a%1%2.webp").arg(alpha).arg(quality));
                QString error;
                imageio::WriteOptions options;
                options.quality = quality;
                const QByteArray bytes = imageio::write(doc, QStringLiteral("webp"), options, error);
                QVERIFY2(!bytes.isEmpty(), qPrintable(error));
                QFile f(path);
                QVERIFY(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size());
                f.close();
                img::Document back;
                QImage shown;
                QVERIFY2(imageio::read(path, {}, back, error, &shown), qPrintable(error));
                QCOMPARE(QSize(back.width(), back.height()), QSize(301, 701));
                QCOMPARE(back.layer(0).background, !alpha);
                int worst = 0;
                for (int y = 0; y < 701; ++y)
                    for (int x = 0; x < 301; x += 3) {
                        const auto a = doc.layer(0).pixels.pixel(x, y), b = back.layer(0).pixels.pixel(x, y);
                        for (const int d : {a.r - b.r, a.g - b.g, a.b - b.b, a.a - b.a}) {
                            if (quality == 100) QCOMPARE(d, 0);
                            if (x % 40 > 4 && x % 40 < 36 && y % 40 > 4 && y % 40 < 36) worst = std::max(worst, std::abs(d)); // loin des arêtes du damier
                        }
                    }
                QVERIFY2(worst < 24, qPrintable(QString::number(worst)));
            }
        }
    }

    // L'avancement d'un JPEG XL suit son calcul : libjxl demande les rangées au fur et à mesure
    void jxlTellsItsProgress()
    {
        const img::Document doc = shaded(64, 4300, false);
        std::atomic<int> at{0};
        const img::ProgressScope scope(&at);
        QString error;
        imageio::WriteOptions options;
        QVERIFY2(!imageio::write(doc, QStringLiteral("jxl"), options, error).isEmpty(), qPrintable(error));
        QCOMPARE(at.load(), 950);
    }

    // Traitement par lots de photos RAW : la première demande ses réglages dans Camera Raw et les suivantes les prennent ; la case
    // « Supprimer les boîtes… » et un traitement que personne ne regarde ouvrent sans question. Annuler : le fichier est en échec
    void batchAsksRawSettingsOnce()
    {
        QTemporaryDir in;
        const auto bytes = bayerDng();
        for (const char* name : {"a.dng", "b.dng"}) {
            QFile f(in.filePath(QLatin1String(name)));
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write(reinterpret_cast<const char*>(bytes.data()), qint64(bytes.size())) == qint64(bytes.size()));
        }
        MainWindow w;
        w.show();
        w.actionsPanel()->setSets({{.name = "S", .actions = {{.name = "A", .steps = {{.command = "select.all", .label = "x"}}}}}});
        BatchSettings st;
        st.set = st.action = 0;
        st.inputDir = in.path();
        st.destination = BatchSettings::Destination::Folder;
        st.naming = {{img::BatchName::DocName, {}}, {img::BatchName::Extension, {}}};
        st.logErrors = st.suppressProfileWarnings = true;
        int asked = 0;
        bool accept = true;
        QTimer answer;
        connect(&answer, &QTimer::timeout, &w, [&] {
            auto* box = currentCameraRawDialog();
            if (!box || !box->isVisible()) return;
            ++asked;
            if (!accept) return box->reject();
            auto settings = box->settings();
            settings.exposure = 2;
            box->setSettings(settings);
            box->accept();
        });
        answer.start(20);
        // La clarté de chaque sortie
        const auto run = [&](bool interactive, bool quiet, QStringList& errors) {
            QTemporaryDir out;
            st.outputDir = out.path();
            st.suppressOpenDialogs = quiet;
            asked = 0;
            errors.clear();
            w.runBatch(st, &errors, interactive);
            QList<int> light;
            for (const QFileInfo& f : QDir(out.path()).entryInfoList(QDir::Files, QDir::Name)) {
                img::Document doc;
                QString why;
                QStringList notes;
                light << (documentio::readLayered(f.filePath(), {}, doc, why, notes).value_or(false) ? int(doc.activeLayer()->pixelAt(doc.width() / 2, doc.height() / 2).g) : -1);
            }
            return light;
        };
        QStringList errors;
        const QList<int> plain = run(true, true, errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QCOMPARE(plain.size(), 2);
        QVERIFY(plain[0] >= 0);
        QCOMPARE(asked, 0);
        QCOMPARE(run(false, false, errors), plain);
        QCOMPARE(asked, 0);
        const QList<int> bright = run(true, false, errors);
        QCOMPARE(asked, 1);
        QCOMPARE(bright.size(), 2);
        QCOMPARE(bright[0], bright[1]);
        QVERIFY2(bright[0] > plain[0] + 20, qPrintable(QStringLiteral("%1 %2").arg(bright[0]).arg(plain[0])));
        accept = false;
        QVERIFY(run(true, false, errors).isEmpty());
        QCOMPARE(asked, 2); // sans réglages encore donnés, le suivant demande à son tour
        QCOMPARE(errors.size(), 2);
    }

    // Processeur d'images : le fichier de réglages de Photoshop (PhotoCraft image_processor_ui/settings.rs)
    void imageProcessorXml()
    {
        ImageProcessorSettings st;
        st.useOpen = st.sameLocation = false;
        st.inputDir = QStringLiteral("/photos/a & b");
        st.outputDir = QStringLiteral("/sortie <1>");
        st.subfolders = st.openFirst = st.psd = st.jpegResize = st.keepStructure = st.runAction = st.skipExisting = true;
        st.quality = 9;
        st.jpegWidth = 800;
        st.jpegHeight = 600;
        st.psdWidth = st.psdHeight = st.tiffWidth = st.tiffHeight = 1;
        st.copyright = QStringLiteral("© É\nsuite");
        st.actionSetName = QStringLiteral("Mes actions");
        st.actionName = QStringLiteral("Contour");
        const QByteArray xml = st.encodeXml();
        QVERIFY(xml.startsWith("\xef\xbb\xbf<ImageProcessor>\n") && xml.contains("\t<useopen>false</useopen>\n\t<includesub>true</includesub>\n\t<source>/photos/a &amp; b</source>\n") && xml.contains("&#10;suite"));
        const auto back = ImageProcessorSettings::decodeXml(xml, {});
        QVERIFY(back && *back == st);
        // Un élément absent garde la valeur de la boîte, un inconnu est passé
        const auto some = ImageProcessorSettings::decodeXml("<ImageProcessor><q> 3 </q><neuf><a/></neuf></ImageProcessor>", st);
        QVERIFY(some && some->quality == 3 && some->inputDir == st.inputDir);
        const auto refused = [&](const QByteArray& inside) { return !ImageProcessorSettings::decodeXml("<ImageProcessor>" + inside + "</ImageProcessor>", st); };
        for (const char* bad : {"<q>13</q>", "<q>0</q>", "<q>3</q><q>3</q>", "<jpeg>oui</jpeg>", "<jpegw>30001</jpegw>", "<jpegw>1.5</jpegw>", "<source>a & b</source>", "<source><b/></source>", "<version>2</version>", "texte", "<source>&inconnu;</source>"})
            QVERIFY2(refused(bad), bad);
        QVERIFY(!ImageProcessorSettings::decodeXml("<!DOCTYPE ImageProcessor><ImageProcessor/>", st) && !ImageProcessorSettings::decodeXml("<Autre/>", st));
        st.quality = 0;
        QVERIFY(st.encodeXml().isEmpty());
        // La boîte : le fichier .xml, puis ce qu'il ne sait pas dire
        QTemporaryDir dir;
        MainWindow w;
        ImageProcessorDialog dlg(&w, true, {{"Mes actions", {{"Contour"}}}});
        const QString path = dir.filePath(QStringLiteral("a.xml"));
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(xml) == xml.size());
        f.close();
        QString error;
        QVERIFY2(dlg.loadPreset(path, error), qPrintable(error));
        QCOMPARE(dlg.settings().quality, 9);
        QVERIFY(dlg.settings().runAction);
        const QString copy = dir.filePath(QStringLiteral("b.xml"));
        QVERIFY2(dlg.savePreset(copy, error), qPrintable(error));
        QFile g(copy);
        QVERIFY(g.open(QIODevice::ReadOnly));
        QCOMPARE(g.readAll(), xml);
    }

    // L'action du Processeur d'images voit l'image aplatie pour le JPEG, les calques pour le PSD ; elle n'enregistre rien elle-même
    // et rien n'est écrit si elle échoue (PhotoCraft run_processor_action)
    void processorActionSeesTheFlatImage()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.newDocument(40, 30, true); // un fond blanc
        Session* s = w.currentSession();
        s->addLayer();
        const uint8_t red[4]{200, 0, 0, 255};
        s->doc().layer(1).pixels.writeRect({5, 5, 1, 1}, red, 4);
        // Négatif du calque actif : sur l'image aplatie, tout devient noir ; sur les calques, le fond reste blanc
        img::ActionStep save{.command = "file.save", .label = "Enregistrer"};
        w.actionsPanel()->setSets({{.name = "S", .actions = {{.name = "A", .steps = {{.command = "image.adjustments.invert", .label = "x"}, save}}}}});
        ImageProcessorSettings st;
        st.sameLocation = false;
        st.outputDir = dir.path();
        st.psd = st.runAction = true;
        QStringList written, errors;
        processImages(st, w.processorSources(st), written, errors, w.processorAction(st));
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        QCOMPARE(written.size(), 2);
        img::Document jpeg, psd;
        QString why;
        for (const QString& path : written) QVERIFY2((path.endsWith(QStringLiteral(".jpg")) ? imageio::read(path, {}, jpeg, why) : psdfiles::read(path, psd, why)), qPrintable(why));
        QVERIFY(jpeg.layer(0).pixelAt(20, 20).r < 10);
        QCOMPARE(psd.layerCount(), 2);
        QCOMPARE(int(psd.layer(0).pixelAt(20, 20).r), 255);
        QCOMPARE(int(psd.layer(1).pixelAt(5, 5).r), 55);
    }

    // Un PNG avec les blocs annexes d'ImageMagick (fond, bits utiles) passe par bandes ; un PNG entrelacé a les mêmes pixels
    void pngWithBackgroundGoesByBands()
    {
        const int w = 3001, h = 2801;
        QImage image(w, h, QImage::Format_RGB32);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) reinterpret_cast<QRgb*>(image.scanLine(y))[x] = qRgb(x / 12, y / 11, (x + y) / 23);
        QByteArray bytes;
        QBuffer buffer(&bytes);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG", 90));
        const auto chunk = [](const char* kind, const QByteArray& body) {
            const QByteArray inside = QByteArray(kind, 4) + body;
            QByteArray size(4, 0), crc(4, 0);
            qToBigEndian<quint32>(quint32(body.size()), size.data());
            qToBigEndian<quint32>(quint32(crc32(0, reinterpret_cast<const Bytef*>(inside.constData()), uInt(inside.size()))), crc.data());
            return QByteArray(size + inside + crc);
        };
        QTemporaryDir dir;
        const auto read = [&](const QByteArray& file, img::Document& doc, QImage& shown) {
            QFile f(dir.filePath(QStringLiteral("a.png")));
            QString error;
            return f.open(QIODevice::WriteOnly) && f.write(file) == file.size() && (f.close(), imageio::read(f.fileName(), {}, doc, error, &shown));
        };
        img::Document doc;
        QImage shown;
        QVERIFY(read(bytes.first(33) + chunk("sBIT", QByteArray(3, 8)) + chunk("bKGD", QByteArray(6, 1)) + bytes.mid(33), doc, shown));
        QVERIFY(shown.isNull()); // aucune image entière
        // Entrelacé : les sept passes, sans filtre
        QByteArray raw;
        constexpr int x0[] = {0, 4, 0, 2, 0, 1, 0}, y0[] = {0, 0, 4, 0, 2, 0, 1}, dx[] = {8, 8, 4, 4, 2, 2, 1}, dy[] = {8, 8, 8, 4, 4, 2, 2};
        for (int pass = 0; pass < 7; ++pass)
            for (int y = y0[pass]; y < h; y += dy[pass]) {
                raw.append(char(0));
                for (int x = x0[pass]; x < w; x += dx[pass]) {
                    const QRgb c = image.pixel(x, y);
                    raw.append(char(qRed(c))).append(char(qGreen(c))).append(char(qBlue(c)));
                }
            }
        QByteArray head = bytes.mid(16, 13);
        head[12] = 1;
        img::Document woven;
        QVERIFY(read(bytes.first(8) + chunk("IHDR", head) + chunk("IDAT", qCompress(raw, 1).mid(4)) + chunk("IEND", {}), woven, shown));
        QCOMPARE(woven.width(), w);
        for (int y = 0; y < h; y += 7)
            for (int x = 0; x < w; x += 5) {
                const QRgb c = image.pixel(x, y);
                const img::Rgba8 want{uint8_t(qRed(c)), uint8_t(qGreen(c)), uint8_t(qBlue(c)), 255};
                QVERIFY(doc.layer(0).pixels.pixel(x, y) == want && woven.layer(0).pixels.pixel(x, y) == want);
            }
    }
};

static const UiTestsIn<UiTest461Fichiers> registered;
#include "test_461_fichiers.moc"

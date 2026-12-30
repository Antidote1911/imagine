#include "common.h"

#include "../rawfixture.h"
#include "actionspanel.h"
#include "batchdialog.h"
#include "camerarawdialog.h"
#include "core/imagefile.h"
#include "documentio.h"
#include "imageio.h"
#include "imageprocessor.h"
#include "psdfiles.h"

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
};

static const UiTestsIn<UiTest461Fichiers> registered;
#include "test_461_fichiers.moc"

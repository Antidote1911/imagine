#include "common.h"

#include "actionspanel.h"
#include "core/psd/atn.h"
#include "core/base64.h"
#include "core/psd/descriptor.h"
#include "adjustdialogs.h"
#include "core/colorrange.h"
#include "core/smartadjustment.h"
#include "exportdialog.h"
#include "camerarawdialog.h"
#include "core/cameraraw.h"
#include "savewebdialog.h"

// Exporter sous en ICO, étapes d'action qui gardent tout leur réglage, étapes de Photoshop : dix-septième passage
class UiTest425Fichiers : public UiTests {
    Q_OBJECT

    // Ouvre la commande id et agit dans sa boîte une fois affichée ; act la ferme, sinon elle est annulée
    static void open(MainWindow& w, const QString& id, const std::function<void(QDialog*)>& act)
    {
        bool seen = false;
        auto* wait = new QTimer(&w);
        QObject::connect(wait, &QTimer::timeout, &w, [&, wait] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg || !dlg->isVisible()) return;
            wait->stop();
            wait->deleteLater();
            const auto close = qScopeGuard([dlg] {
                if (dlg->isVisible()) dlg->reject();
            });
            act(dlg);
            seen = true;
        });
        wait->start(20);
        w.command(id)->trigger();
        QVERIFY(seen);
    }
    static void capture(QWidget* d, const char* name)
    {
        QApplication::processEvents();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) d->grab().save(dir + QLatin1Char('/') + QLatin1String(name));
    }
    using Descriptor = img::psd::Descriptor;
    using Value = img::psd::Value;
    static std::optional<img::ActionStep> through(const img::ActionStep& step, QByteArray* file = nullptr)
    {
        img::atn::Report report, back;
        const auto bytes = img::atn::write({{"Ensemble", {{.name = "Script", .steps = {step}}}}}, report);
        if (!report.own.empty()) return {};
        if (file) *file = QByteArray(reinterpret_cast<const char*>(bytes.data()), qsizetype(bytes.size()));
        const auto sets = img::atn::read(bytes, back);
        if (sets.size() != 1 || sets[0].actions.size() != 1 || sets[0].actions[0].steps.size() != 1) return {};
        return sets[0].actions[0].steps[0];
    }
    // L'étape que donne un évènement de Photoshop, nommé
    static img::ActionStep event(const char* name, const Descriptor& d)
    {
        img::psd::Writer raw;
        for (const int b : {0, 1, 0, 0}) raw.u8(static_cast<uint8_t>(b));
        raw.tag("TEXT");
        for (int i = 0; i < 2; ++i) {
            raw.u32(static_cast<uint32_t>(std::strlen(name)));
            raw.tag(name);
        }
        raw.i32(-1);
        img::psd::writeDescriptor(raw, d);
        img::ActionStep kept{.command = img::kActionPhotoshopStep};
        kept.photoshop = img::base64Encode(raw.out);
        return through(kept).value_or(img::ActionStep{});
    }
    static bool kept(const img::ActionStep& s) { return s.command == img::kActionPhotoshopStep && s.values.empty(); }
    // La boîte reçoit les réglages d'une étape ; ce qu'elle contient alors
    static std::vector<std::string> shown(QDialog* dlg, const std::vector<std::string>& values)
    {
        std::vector<std::string> out, details;
        ActionsPanel::applyDialog(dlg, values);
        ActionsPanel::captureDialog(dlg, out, details);
        return out;
    }
    static QList<double> numbers(const std::vector<std::string>& values)
    {
        QList<double> out;
        for (const auto& v : values)
            if (v.starts_with("s:")) out << QString::fromStdString(v.substr(2)).toDouble();
        return out;
    }

private slots:
    // Exporter sous en ICO : 256 pixels au plus, l'échelle ou la zone de travail réduite passe ; ni profil ni métadonnées (PhotoCraft #4744)
    void exportIco()
    {
        QSettings().remove(QStringLiteral("exportAs"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("exportAs")); });
        MainWindow w;
        w.newDocument(300, 200, true);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 150, 200}, {200, 40, 20, 255});
        ExportAsDialog dlg(&w, s);
        auto* format = dlg.findChild<QComboBox*>(QStringLiteral("exportFormat"));
        format->setCurrentIndex(format->findData(QStringLiteral("ico")));
        QCOMPARE(dlg.suffix(), QStringLiteral("ico"));
        QTemporaryDir dir;
        QString error;
        QVERIFY(!dlg.exportTo(dir.filePath(QStringLiteral("grand.ico")), &error));
        QVERIFY2(error.contains(QStringLiteral("256 × 256")) && error.contains(QStringLiteral("échelle")), qPrintable(error));
        QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral("grand.ico"))));
        dlg.findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"))->setValue(50);
        QImage back;
        QVERIFY(!dlg.encoded(1, &back).isEmpty());
        QCOMPARE(back.size(), QSize(150, 100));
        QVERIFY(dlg.exportTo(dir.filePath(QStringLiteral("petit.ico")), &error));
        const QImage file(dir.filePath(QStringLiteral("petit.ico")));
        QCOMPARE(file.size(), QSize(150, 100));
        QVERIFY(qAbs(qRed(file.pixel(20, 50)) - 200) <= 1 && qAbs(qGreen(file.pixel(20, 50)) - 40) <= 1);
        dlg.findChild<QSpinBox*>(QStringLiteral("exportCanvasWidth"))->setValue(400);
        QVERIFY(dlg.encoded(1).isEmpty());
        QVERIFY(!dlg.exportTo(dir.filePath(QStringLiteral("large.ico")), &error));
        QVERIFY2(error.contains(QStringLiteral("zone de travail")), qPrintable(error));
        // Un calque troué garde sa transparence
        s->doc().activeLayer()->pixels.fillRect({0, 0, 300, 200}, {0, 0, 0, 0});
        s->doc().activeLayer()->pixels.fillRect({0, 0, 150, 200}, {200, 40, 20, 255});
        ExportAsDialog again(&w, s);
        QCOMPARE(again.suffix(), QStringLiteral("ico")); // le dernier format
        again.findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"))->setValue(50);
        QVERIFY(!again.encoded(1, &back).isEmpty());
        QCOMPARE(qAlpha(back.pixel(140, 50)), 0);
        QCOMPARE(qAlpha(back.pixel(20, 50)), 255);
    }

    // Une étape enregistrée garde le réglage entier : la couleur d'un Filtre photo, un dégradé, une table 3D
    void adjustmentStepsKeepEverything_data()
    {
        QTest::addColumn<QString>("id");
        QTest::addColumn<bool>("written"); // en étape de Photoshop dans un .atn
        QTest::newRow("filtre photo") << QStringLiteral("photoFilter") << true;
        QTest::newRow("dégradé") << QStringLiteral("gradientMap") << true;
        QTest::newRow("table") << QStringLiteral("colorLookup") << true;
        QTest::newRow("table tétraédrique") << QStringLiteral("colorLookup") << false;
        QTest::newRow("niveaux") << QStringLiteral("levels") << true;
    }
    void adjustmentStepsKeepEverything()
    {
        QFETCH(QString, id);
        QFETCH(bool, written);
        img::Adjustment want;
        if (id == QLatin1String("photoFilter")) {
            want.kind = img::Adjustment::Kind::PhotoFilter;
            want.filterColor = {0.2f, 0.4f, 1.f};
            want.density = 0.8f;
        } else if (id == QLatin1String("gradientMap")) {
            want.kind = img::Adjustment::Kind::GradientMap;
            img::setGradientMapColors(want, {0.f, 0.2f, 0.4f}, {1.f, 0.8f, 0.2f});
        } else if (id == QLatin1String("levels")) {
            want.kind = img::Adjustment::Kind::Levels;
            want.levelsMaster.inBlack = 40 / 255.f;
            want.levelsMaster.gamma = 1.5f;
        } else {
            want.kind = img::Adjustment::Kind::ColorLookup;
            std::string cube = "LUT_3D_SIZE 2\n";
            for (const char* row : {"1 1 1", "0 1 1", "1 0 1", "0 0 1", "1 1 0", "0 1 0", "1 0 0", "0 0 0"}) cube += std::string(row) + "\n";
            QVERIFY(img::loadColorLookup(want, "negatif.cube", cube, nullptr, std::nullopt, nullptr));
            want.tetrahedral = id.endsWith(QLatin1String("Lookup")) && !written; // Photoshop n'a pas l'interpolation tétraédrique
        }
        const QString command = QStringLiteral("image.adjustments.") + id;
        // La boîte part du réglage et l'enregistre
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {180, 90, 60, 255});
        const auto before = s->doc().layer(0).pixelAt(30, 20);
        img::ActionStep step{.command = command.toStdString(), .hasDialog = true};
        {
            const AdjustDialog::SmartEdit from(want);
            open(w, command, [&](QDialog* dlg) {
                std::vector<std::string> details;
                ActionsPanel::captureDialog(dlg, step.values, details);
            });
        }
        const auto held = img::storedSmartAdjustment(step.values);
        QVERIFY(held && held->kind == want.kind);
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        // Rejouée : le même résultat que le réglage lui-même
        img::Document model = s->doc();
        img::Plane plane;
        plane.pixels = model.layer(0).pixels;
        img::applyAdjustment(plane, model.bounds(), *held, {});
        const auto expected = plane.pixelAt(30, 20);
        QVERIFY(!(expected == before));
        QVERIFY(panel->playSteps({step}));
        QTRY_VERIFY(!s->isLate());
        QCOMPARE(s->doc().layer(0).pixelAt(30, 20).r, expected.r);
        QCOMPARE(s->doc().layer(0).pixelAt(30, 20).g, expected.g);
        QCOMPARE(s->doc().layer(0).pixelAt(30, 20).b, expected.b);
        const auto back = through(step);
        QCOMPARE(back.has_value(), written);
        if (back) {
            // Un point médian au milieu et son absence disent la même chose
            const auto bytes = [](img::Adjustment a) {
                if (std::ranges::all_of(a.gradientMidpoints, [](float m) { return m == 0.5f; })) a.gradientMidpoints.clear();
                return img::encodeAdjustment(a);
            };
            const auto same = img::storedSmartAdjustment(back->values);
            QVERIFY(same);
            QVERIFY(bytes(*same) == bytes(*held));
        }
    }

    // Remplacement de couleur : la couleur et la boîte Lab passent par l'étape et par l'évènement de Photoshop
    void replaceColorStep()
    {
        const auto lab = [](double l, double a, double b) { return Value::obj(std::move(Descriptor("LbCl").with("Lmnc", Value::dbl(l)).with("A   ", Value::dbl(a)).with("B   ", Value::dbl(b)))); };
        Descriptor d;
        d.with("Fzns", Value::integer(60)).with("Mnm ", lab(40, 30, 20)).with("Mxm ", lab(60, 70.5, 60)).with("H   ", Value::integer(90));
        d.with("Strt", Value::integer(-10)).with("Lght", Value::integer(5)).with("colorModel", Value::integer(0));
        const auto step = event("replaceColor", d);
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("image.adjustments.replaceColor"));
        QSettings().remove(QStringLiteral("adjust"));
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        std::vector<std::string> values;
        open(w, QStringLiteral("image.adjustments.replaceColor"), [&](QDialog* dlg) {
            std::vector<std::string> details;
            ActionsPanel::captureDialog(dlg, values, details);
            values = shown(dlg, step.values);
        });
        QCOMPARE(numbers(values), (QList<double>{60, 90, -10, 5}));
        const auto back = through({.command = step.command, .values = values});
        QVERIFY(back && back->command == step.command);
        QCOMPARE(back->values, step.values);
        QVERIFY(kept(event("replaceColor", std::move(Descriptor().with("Fzns", Value::integer(60))))));
        // Une seule couleur : l'étape la garde, l'évènement de Photoshop ne la dirait pas
        std::vector<std::string> one;
        open(w, QStringLiteral("image.adjustments.replaceColor"), [&](QDialog* dlg) {
            std::vector<std::string> given = values;
            given.back() = "l:[0,0.5,1]";
            one = shown(dlg, given);
            QCOMPARE(static_cast<ColorSwatch*>(dlg->findChild<QPushButton*>(QStringLiteral("color")))->color().name(), QStringLiteral("#0080ff"));
        });
        QCOMPARE(numbers(one), (QList<double>{60, 90, -10, 5}));
        QVERIFY(!through({.command = step.command, .values = one}).has_value());
    }

    // Flou de forme : le rayon seul joue avec le cercle ; une forme de Photoshop se joue d'après son identifiant (shapeBlurShapeStep452)
    void shapeBlurStep()
    {
        const auto step = event("shapeBlur", std::move(Descriptor().with("Rds ", Value::unit("#Pxl", 25))));
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("filter.blur.shapeBlur"));
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        std::vector<std::string> values;
        open(w, QStringLiteral("filter.blur.shapeBlur"), [&](QDialog* dlg) {
            auto* shape = dlg->findChild<QComboBox*>(QStringLiteral("shapeBlurPreset"));
            shape->setCurrentIndex(3);
            values = shown(dlg, step.values);
            QCOMPARE(shape->currentIndex(), 0);
        });
        QCOMPARE(numbers(values), (QList<double>{25}));
        const auto back = through({.command = step.command, .values = values});
        QVERIFY(back && back->values == step.values);
        QVERIFY(kept(event("shapeBlur", std::move(Descriptor().with("Rds ", Value::unit("#Pxl", 3))))));
        Descriptor shaped;
        shaped.with("Rds ", Value::unit("#Pxl", 25)).with("customShape", Value::obj(std::move(Descriptor("customShape").with("Nm  ", Value::str("Carré")).with("Idnt", Value::str("x")))));
        QVERIFY(!kept(event("shapeBlur", shaped)));
    }

    // Correspondance de couleurs de Photoshop : la table 3D ; un profil ou un autre type garde l'étape
    void colorLookupStep()
    {
        const std::string cube = "LUT_3D_SIZE 2\n1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n";
        const auto lookup = [&](const char* type, const std::string& profile) {
            Descriptor d;
            d.with("lookupType", Value::enumeration("colorLookupType", type)).with("Nm  ", Value::str("Négatif")).with("Dthr", Value::boolean(false));
            d.with("profile", Value::rawData({profile.begin(), profile.end()})).with("LUTFormat", Value::enumeration("LUTFormatType", "LUTFormatCUBE"));
            return std::move(d.with("LUT3DFileData", Value::rawData({cube.begin(), cube.end()})).with("LUT3DFileName", Value::str("negatif.cube")));
        };
        const auto step = event("colorLookup", lookup("3DLUT", ""));
        QCOMPARE(QString::fromStdString(step.command), QStringLiteral("image.adjustments.colorLookup"));
        const auto a = img::storedSmartAdjustment(step.values);
        QVERIFY(a && a->lutSize == 2 && a->lutName == "negatif.cube" && !a->dither);
        const auto back = through(step);
        QVERIFY(back);
        QCOMPARE(back->values, step.values);
        QVERIFY(kept(event("colorLookup", lookup("3DLUT", "abc"))));
        QVERIFY(kept(event("colorLookup", lookup("abstractProfile", ""))));
        MainWindow w;
        w.show();
        w.newDocument(60, 40, true);
        Session* s = w.currentSession();
        s->doc().activeLayer()->pixels.fillRect(s->doc().bounds(), {255, 255, 0, 255});
        QVERIFY(w.findChild<ActionsPanel*>()->playSteps({step}));
        const auto px = s->doc().layer(0).pixelAt(10, 10);
        QCOMPARE(int(px.r), 0);
        QCOMPARE(int(px.g), 0);
        QCOMPARE(int(px.b), 255);
    }

private:
    // Facteurs d'échantillonnage de la luminance dans un JPEG, 0x22 pour une chrominance réduite, et première table
    static int sampling(const QByteArray& b)
    {
        for (qsizetype i = 0; i + 11 < b.size(); ++i)
            if (uchar(b[i]) == 0xff && uchar(b[i + 1]) >= 0xc0 && uchar(b[i + 1]) <= 0xc2) return uchar(b[i + 11]);
        return -1;
    }
    static QList<int> firstEntries(const QByteArray& b, int id)
    {
        for (qsizetype i = 2; i + 4 < b.size() && uchar(b[i]) == 0xff && uchar(b[i + 1]) != 0xda;) {
            const qsizetype end = i + 2 + (uchar(b[i + 2]) << 8 | uchar(b[i + 3]));
            for (qsizetype t = i + 4; uchar(b[i + 1]) == 0xdb && t + 64 < end; t += 65)
                if (uchar(b[t]) == id) return {uchar(b[t + 1]), uchar(b[t + 2]), uchar(b[t + 6]), uchar(b[t + 7])}; // (0,0), (1,0), (2,0), (3,0) en zigzag
            i = end;
        }
        return {};
    }

private slots:
    // Enregistrer pour le Web, Exportation rapide et Exporter sous : la chrominance entière, les tables du cran 6
    void jpegChroma()
    {
        QImage image(64, 48, QImage::Format_RGBA8888);
        for (int y = 0; y < 48; ++y)
            for (int x = 0; x < 64; ++x) image.setPixelColor(x, y, QColor(x % 2 ? 255 : 0, 40, x % 2 ? 0 : 255));
        img::Document doc(64, 48);
        doc.resolution = 300;
        img::web::Settings web;
        web.format = img::web::Format::Jpeg;
        for (const bool progressive : {false, true})
            for (const auto [quality, factors] : {std::pair{0, 0x22}, {50, 0x22}, {51, 0x11}, {80, 0x11}, {100, 0x11}}) {
                web.quality = quality;
                web.progressive = progressive;
                const auto out = encodeWebImage(image, web, doc);
                QVERIFY2(!out.bytes.isEmpty(), qPrintable(out.error));
                QCOMPARE(sampling(out.bytes), factors);
                QImage back;
                QVERIFY(back.loadFromData(out.bytes, "jpg"));
                QCOMPARE(back.size(), image.size());
                QCOMPARE(qRound(back.dotsPerMeterX() * 0.0254), 300);
            }
        ExportEncoding e;
        e.format = QStringLiteral("jpg");
        e.metadata.copyright = "Moi";
        for (const auto [step, quality, factors] : {std::tuple{1, 20, 0x22}, {4, 65, 0x22}, {5, 75, 0x11}, {6, 93, 0x11}, {7, 100, 0x11}, {0, 50, 0x22}, {0, 60, 0x11}}) {
            e.jpgStep = step;
            e.quality = quality;
            e.embed = step == 6;
            QImage back;
            const QByteArray bytes = encodeExport(image, e, &back);
            QCOMPARE(sampling(bytes), factors);
            QCOMPARE(back.size(), image.size());
            QVERIFY(bytes.contains("Copyright: Moi"));
            QCOMPARE(bytes.contains("ICC_PROFILE"), step == 6);
            if (step == 6) {
                QCOMPARE(firstEntries(bytes, 0), (QList<int>{2, 2, 2, 2}));
                QCOMPARE(firstEntries(bytes, 1), (QList<int>{3, 3, 5, 9}));
            }
        }
        // Une chrominance entière garde les colonnes de couleur que la moitié mélange
        QImage half, full;
        e.jpgStep = 4, e.quality = 65;
        encodeExport(image, e, &half);
        e.jpgStep = 5, e.quality = 75;
        encodeExport(image, e, &full);
        QVERIFY(qRed(full.pixel(21, 20)) - qRed(full.pixel(20, 20)) > 200);
        QVERIFY(qRed(half.pixel(21, 20)) - qRed(half.pixel(20, 20)) < 200);
    }

    // Fichier › Enregistrer garde un WebP sans perte, ou à sa qualité ; un autre document s'enregistre sans perte
    void webpKeepsItsEncoding()
    {
        QTemporaryDir dir;
        QImage noise(96, 80, QImage::Format_RGBA8888);
        for (int y = 0; y < noise.height(); ++y)
            for (int x = 0; x < noise.width(); ++x) noise.setPixel(x, y, qRgb(x * 2, y * 3, int(128 + 100 * std::sin(x * .3) * std::cos(y * .2))));
        const auto fileOf = [](const QString& path) {
            QFile f(path);
            f.open(QIODevice::ReadOnly);
            return f.readAll();
        };
        const auto estimated = [](const QByteArray& b) { return img::webpFileQuality({reinterpret_cast<const uint8_t*>(b.constData()), size_t(b.size())}); };
        for (const int quality : {20, 50, 75, 90, 100}) {
            const QString path = dir.filePath(QStringLiteral("q%1.webp").arg(quality));
            {
                QImageWriter writer(path, "imagine-webp");
                writer.setSubType(quality == 100 ? "lossless" : "lossy");
                writer.setQuality(quality);
                QVERIFY(writer.write(noise));
            }
            const int first = estimated(fileOf(path));
            QVERIFY2(std::abs(first - quality) <= (quality == 100 ? 0 : 1), qPrintable(QStringLiteral("%1 : %2").arg(quality).arg(first)));
            MainWindow w;
            QVERIFY(w.openFile(path));
            QCOMPARE(w.currentSession()->doc().sourceWebpQuality, first);
            w.command(QStringLiteral("image.adjustments.invert"))->trigger();
            QVERIFY(w.writeFile(w.currentCanvas(), path));
            const QByteArray after = fileOf(path);
            QCOMPARE(after.contains("VP8L"), quality == 100);
            QVERIFY2(std::abs(estimated(after) - quality) <= (quality == 100 ? 0 : 2), qPrintable(QStringLiteral("%1 : %2").arg(quality).arg(estimated(after))));
            // Le document natif s'en souvient aussi
            const QString native = dir.filePath(QStringLiteral("q%1.imagine").arg(quality));
            QVERIFY(w.writeFile(w.currentCanvas(), native));
            MainWindow again;
            QVERIFY(again.openFile(native));
            QCOMPARE(again.currentSession()->doc().sourceWebpQuality, first);
        }
        // Tous les niveaux se relisent à un près, et des enregistrements répétés ne les font pas dériver
        const auto encoded = [](const QImage& image, int quality) {
            QByteArray out;
            QBuffer to(&out);
            QImageWriter writer(&to, "imagine-webp");
            writer.setSubType("lossy");
            writer.setQuality(quality);
            return writer.write(image) ? out : QByteArray();
        };
        QImage flat(64, 48, QImage::Format_RGBA8888);
        flat.fill(QColor(200, 40, 20));
        for (const QImage& image : {noise, flat})
            for (int quality = 1; quality < 100; ++quality) {
                const int read = estimated(encoded(image, quality));
                QVERIFY2(std::abs(read - quality) <= 1, qPrintable(QStringLiteral("%1 : %2").arg(quality).arg(read)));
            }
        QCOMPARE(estimated(encoded(noise, 75)), 75);
        for (const int start : {33, 50, 75, 90}) {
            QImage image = noise;
            int quality = start;
            for (int turn = 0; turn < 8; ++turn) {
                const QByteArray bytes = encoded(image, quality);
                quality = estimated(bytes);
                QVERIFY(image.loadFromData(bytes));
            }
            QVERIFY2(std::abs(quality - start) <= 2, qPrintable(QStringLiteral("%1 : %2").arg(start).arg(quality)));
        }
        MainWindow w;
        w.newDocument(40, 30, true);
        w.currentSession()->doc().activeLayer()->pixels.fillRect({0, 0, 20, 30}, {201, 40, 21, 255});
        const QString fresh = dir.filePath(QStringLiteral("neuf.webp"));
        QVERIFY(w.writeFile(w.currentCanvas(), fresh));
        const QByteArray bytes = fileOf(fresh);
        QVERIFY(bytes.contains("VP8L"));
        // Des octets coupés ou abîmés ne donnent rien de faux
        for (qsizetype n = 0; n < 60; ++n) QVERIFY(estimated(bytes.left(n)) == -1 || estimated(bytes.left(n)) == 100);
        QCOMPARE(estimated(QByteArray("RIFF\0\0\0\0WAVE", 12)), -1);
    }

    // Le nom d'une action se modifie sur place par un double clic ; Échap le laisse, à côté du nom la boîte s'ouvre
    void actionRenamedInPlace()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        w.newDocument(60, 40, true);
        auto* panel = w.findChild<ActionsPanel*>();
        auto* tree = panel->findChild<QTreeWidget*>(QStringLiteral("actionsTree"));
        img::Action caller{.name = "Appelle"};
        caller.steps.push_back(img::ActionStep{.command = "select.all", .label = "Tout"});
        panel->setSets({{"Ensemble", {img::Action{.name = "Ancien"}, caller}}});
        w.command(QStringLiteral("window.panel.actions"))->trigger();
        QTRY_VERIFY(tree->isVisible());
        // Le champ se ferme quand il perd le focus : la fenêtre doit avoir fini de s'activer
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QCoreApplication::processEvents();
        tree->topLevelItem(0)->setExpanded(true);
        const auto onName = [&](int row) {
            QTreeWidgetItem* item = tree->topLevelItem(0)->child(row);
            tree->scrollToItem(item);
            const QRect cell = tree->visualRect(tree->indexFromItem(item, 2));
            return QPoint(cell.left() + 8, cell.center().y());
        };
        const auto field = [&] { return tree->viewport()->findChild<QLineEdit*>(QStringLiteral("actionNameField")); };
        QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, onName(0));
        QPointer<QLineEdit> edit = field();
        QVERIFY(edit);
        QCOMPARE(edit->selectedText(), QStringLiteral("Ancien"));
        capture(panel, "425-nom.png");
        QVERIFY(edit && edit->isVisible());
        QTest::keyClicks(edit, QStringLiteral("Nouveau"));
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(panel->sets()[0].actions[0].name, std::string("Nouveau"));
        QTRY_VERIFY(!edit);
        QCOMPARE(tree->topLevelItem(0)->child(0)->text(2), QStringLiteral("Nouveau"));
        QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, onName(1));
        edit = field();
        QVERIFY(edit);
        QTest::keyClicks(edit, QStringLiteral("Rien"));
        QTest::keyClick(edit, Qt::Key_Escape);
        QTRY_VERIFY(!edit);
        QCOMPARE(panel->sets()[0].actions[1].name, std::string("Appelle"));
        // À droite du nom : Options d'action, comme avant
        bool options = false;
        QTimer wait;
        connect(&wait, &QTimer::timeout, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            options = dlg->objectName() == QStringLiteral("actionOptionsDialog");
            dlg->reject();
        });
        wait.start(20);
        const QPoint beside(tree->viewport()->width() - 12, onName(1).y());
        QCOMPARE(tree->itemAt(beside), tree->topLevelItem(0)->child(1));
        QTest::mouseClick(tree->viewport(), Qt::LeftButton, {}, beside); // mouseDClick n'envoie que le second appui
        QTest::mouseDClick(tree->viewport(), Qt::LeftButton, {}, beside);
        QVERIFY(options);
        QVERIFY(!field());
    }

    // Histogramme du développement RAW : une pointe déborde en haut au lieu d'aplatir le reste
    void rawHistogramSpike()
    {
        img::CrHistogram h;
        for (auto& c : h.bins) {
            for (int i = 0; i < 256; ++i) c[size_t(i)] = unsigned(14000 * std::exp(-std::pow((i / 255. - .5) / .18, 2))) + 3000;
            c[1] = 88000;
            c[2] = 42000;
        }
        const auto curves = h.curves();
        QVERIFY(curves[1][128] > .5f && curves[1][128] < .75f);
        QCOMPARE(curves[1][1], 1.f);
        img::CrHistogram flat;
        for (auto& c : flat.bins) c.fill(3);
        QVERIFY(qAbs(flat.curves()[0][100] - 1 / 1.1f) < 1e-4f);
        img::CrHistogram black;
        for (auto& c : black.bins) c[0] = 50;
        QVERIFY(black.curves()[2][0] > .9f && black.curves()[2][5] == 0);
        QCOMPARE(img::CrHistogram().curves()[0][0], 0.f);
    }

    // Rails en couleurs : balance des blancs et Mélangeur ; la teinte va d'une voisine à l'autre
    void rawColoredTracks()
    {
        QSettings().remove(QStringLiteral("cameraRaw/section"));
        const auto clean = qScopeGuard([] { QSettings().remove(QStringLiteral("cameraRaw/section")); });
        MainWindow w;
        w.show();
        w.newDocument(80, 60, true);
        CameraRawDialog dlg(&w, w.currentSession());
        dlg.show();
        const auto track = [&](const char* key) {
            auto* spin = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("cr_") + QLatin1String(key));
            return spin ? spin->parentWidget()->findChild<QSlider*>()->property("trackColors").value<QList<QColor>>() : QList<QColor>();
        };
        const auto reds = track("hslHue0"), magentas = track("hslHue7");
        QCOMPARE(reds.size(), 3);
        QCOMPARE(reds[0].hsvHue(), 330);
        QCOMPARE(reds[1].hsvHue(), 0);
        QCOMPARE(reds[2].hsvHue(), 30);
        QCOMPARE(magentas[2].hsvHue(), 330);
        QVERIFY(track("hslSat3")[0].hsvSaturationF() < .2 && track("hslSat3")[1].hsvSaturationF() > .9);
        QCOMPARE(track("temperature").size(), 3);
        QCOMPARE(track("tint").size(), 3);
        QVERIFY(track("contrast").isEmpty());
        for (const char* key : {"light", "color", "colorMixer"}) dlg.findChild<QAbstractButton*>(QStringLiteral("crSection_") + QLatin1String(key))->click();
        QTest::qWait(50);
        capture(&dlg, "425-rails.png");
        // Le rail coloré règle toujours la valeur
        auto* spin = dlg.findChild<QDoubleSpinBox*>(QStringLiteral("cr_temperature"));
        spin->parentWidget()->findChild<QSlider*>()->setValue(25);
        QCOMPARE(spin->value(), 25.);
    }
};

static const UiTestsIn<UiTest425Fichiers> registered;
#include "test_425_fichiers.moc"

#include "common.h"

#include "actionspanel.h"
#include "core/camerasettings.h"
#include "core/psd/atn.h"
#include "core/colormode.h"
#include "core/nativepixels.h"
#include "core/smartadjustment.h"
#include "developlayer.h"
#include "mainwindow_p.h"
#include "propertiespanel.h"

// Calque de réglage Développement RAW (PhotoCraft #1755) : création, fenêtre, panneau Propriétés, modes, actions et imagine-cli
class UiTest469ObjetsB : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    static CanvasWidget* document(MainWindow& w)
    {
        CanvasWidget* c = w.newDocument(80, 60, true);
        Session* s = c->session();
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 80; ++x) s->doc().activeLayer()->pixels.fillRect({x, y, 1, 1}, {uint8_t(20 + x * 2), uint8_t(40 + y * 2), uint8_t(150 - x), 255});
        s->commit(QStringLiteral("Dégradé"));
        return c;
    }
    // Joue act ; la prochaine fenêtre de développement passe par use, puis se ferme par OK si use rend vrai
    static int with(const std::function<void()>& act, const std::function<bool(CameraRawDialog*)>& use)
    {
        int seen = 0;
        QTimer timer;
        timer.callOnTimeout(&timer, [&] {
            QWidget* box = QApplication::activeModalWidget();
            if (auto* d = qobject_cast<CameraRawDialog*>(box)) {
                ++seen;
                use(d) ? d->accept() : d->reject();
            } else if (auto* q = qobject_cast<QDialog*>(box); q && !qobject_cast<QProgressDialog*>(q)) q->accept(); // Nouveau calque
        });
        timer.start(5);
        act();
        QTest::qWait(60);
        return seen;
    }
    static const img::CameraRaw* develop(const Session* s, int layer = 1)
    {
        const auto& a = s->doc().layer(layer).adjustment;
        return a && a->kind == img::Adjustment::Kind::CameraRaw ? a->develop.get() : nullptr;
    }
    static std::vector<uint8_t> picture(const img::Document& d)
    {
        std::vector<uint8_t> px(static_cast<size_t>(d.width()) * static_cast<size_t>(d.height()) * 4);
        d.composite(d.bounds(), px.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
        return px;
    }

private slots:
    void developLayerFromTheMenu()
    {
        MainWindow w;
        show(w);
        Session* s = document(w)->session();
        const auto before = picture(s->doc());
        QAction* create = w.command(QStringLiteral("layer.newAdjustmentLayer.rawDevelop"));
        QVERIFY(create && create->isEnabled());
        const int steps = s->history().count();
        // Annuler la fenêtre laisse le calque, neutre
        QCOMPARE(with([&] { create->trigger(); }, [&](CameraRawDialog* d) {
            [&] {
                QCOMPARE(d->windowTitle(), QStringLiteral("Développement RAW (Développement RAW 1)"));
                QVERIFY(d->settings().isIdentity());
            }();
            return false;
        }), 1);
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(QString::fromStdString(s->doc().layer(1).name), QStringLiteral("Développement RAW 1"));
        QVERIFY(s->doc().layer(1).mask && s->doc().layer(1).adjustment);
        QCOMPARE(s->history().count(), steps + 1);
        QVERIFY(picture(s->doc()) == before);
        // Le panneau Propriétés rouvre la fenêtre ; OK garde les réglages en un état
        auto* panel = w.findChild<PropertiesPanel*>();
        QVERIFY(panel);
        const auto edit = [&] { return panel->findChild<QPushButton*>(QStringLiteral("developEdit")); };
        QTRY_VERIFY(edit() && edit()->isEnabled());
        QCOMPARE(panel->findChild<QLabel*>(QStringLiteral("developSummary"))->text(), QStringLiteral("Aucun réglage : l'image reste la même."));
        img::CameraRaw p;
        p.exposure = 1.5f, p.vignetteAmount = -40, p.grainAmount = 30, p.pointCurve = {{0, 0}, {128, 150}, {255, 255}};
        QCOMPARE(with([&] { edit()->click(); QTest::qWait(40); }, [&](CameraRawDialog* d) { return d->setSettings(p), true; }), 1);
        QVERIFY(develop(s) && *develop(s) == p && s->doc().layer(1).adjustment->grainSeed != 0);
        QCOMPARE(s->history().count(), steps + 2);
        const auto after = picture(s->doc());
        QVERIFY(after != before);
        QTRY_COMPARE(panel->findChild<QLabel*>(QStringLiteral("developSummary"))->text(), QStringLiteral("Réglages modifiés : 4"));
        // Rouverte, la fenêtre montre l'image sous le calque et ses réglages ; les valider tels quels ne change rien
        QCOMPARE(with([&] { w.command(QStringLiteral("layer.layerContentOptions"))->trigger(); }, [&](CameraRawDialog* d) {
            [&] {
                QCOMPARE(d->settings().exposure, 1.5f);
                QCOMPARE(d->settings().pointCurve, p.pointCurve);
                d->setBefore(true);
                QCOMPARE(d->image().size(), QSize(80, 60));
                const QColor c = d->image().pixelColor(30, 20);
                const size_t at = (20 * 80 + 30) * 4;
                QCOMPARE(c, QColor(before[at], before[at + 1], before[at + 2]));
            }();
            return true;
        }), 1);
        QCOMPARE(s->history().count(), steps + 2);
        // Réinitialiser, puis revenir ; Annuler et Rétablir rendent les deux images
        QTRY_VERIFY(panel->findChild<QToolButton*>(QStringLiteral("adjustReset")) && panel->findChild<QToolButton*>(QStringLiteral("adjustReset"))->isEnabled());
        const int seed = s->doc().layer(1).adjustment->grainSeed;
        panel->findChild<QToolButton*>(QStringLiteral("adjustReset"))->click();
        QVERIFY(!develop(s) || develop(s)->isIdentity());
        QVERIFY(picture(s->doc()) == before);
        QCOMPARE(s->doc().layer(1).adjustment->grainSeed, seed);
        s->undo();
        QVERIFY(picture(s->doc()) == after);
        s->undo();
        QVERIFY(picture(s->doc()) == before);
    }

    // Ce que montre la fenêtre : tout ce qui est sous le calque, à la profondeur du document, sans ce qui est au-dessus
    void developLayerReadsBelow()
    {
        img::Document d(40, 30);
        d.color.format = {img::ColorMode::Rgb, img::SampleType::F32};
        d.addLayer("Fond");
        const auto paint = [&](int layer, img::Rect r, std::array<float, 4> c) {
            std::vector<float> px;
            for (int i = 0; i < r.w * r.h; ++i) px.insert(px.end(), c.begin(), c.end());
            img::writeNative(d.layer(layer).pixels, d.color, r, px.data());
        };
        paint(0, {0, 0, 40, 30}, {.25f, .5f, 3.f, 1.f});
        d.addLayer("Dessous");
        paint(1, {0, 0, 20, 30}, {1.f, 0.f, 0.f, 1.f});
        d.layer(1).opacity = 51;
        const int at = d.addLayer("RAW");
        d.layer(at).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::CameraRaw, .exposure = 0});
        d.addLayer("Dessus");
        paint(3, {0, 0, 40, 30}, {0.f, 0.f, 0.f, 1.f});
        const img::Document below = belowAdjustment(d, at);
        QCOMPARE(below.layerCount(), 1);
        QVERIFY(below.color.format == d.color.format);
        std::vector<float> px(size_t(40) * 30 * 4);
        below.compositeNative(below.bounds(), px.data());
        const float* right = &px[30 * 4];
        QVERIFY(std::abs(right[0] - .25f) < 1e-3f && std::abs(right[2] - 3.f) < 1e-3f);
        QVERIFY(std::abs(px[0] - .4f) < 1e-3f);
    }

    // RVB et niveaux de gris seulement, comme le filtre ; un calque gardé par une conversion ne se modifie plus là
    void developLayerModes()
    {
        MainWindow w;
        show(w);
        Session* s = document(w)->session();
        QAction* create = w.command(QStringLiteral("layer.newAdjustmentLayer.rawDevelop"));
        const auto refresh = [&] {
            w.command(QStringLiteral("select.all"))->trigger();
            QApplication::processEvents();
        };
        for (const auto mode : {img::ColorMode::Rgb, img::ColorMode::Grayscale, img::ColorMode::Cmyk, img::ColorMode::Lab, img::ColorMode::Indexed, img::ColorMode::Bitmap, img::ColorMode::Multichannel, img::ColorMode::Duotone})
            for (const auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32})
                QCOMPARE(mainwindow::adjustmentLayerRefusal({mode, depth}, img::Adjustment::Kind::CameraRaw).isEmpty(), mode == img::ColorMode::Rgb || mode == img::ColorMode::Grayscale);
        img::Adjustment a{.kind = img::Adjustment::Kind::CameraRaw};
        img::CameraRaw p;
        p.exposure = 1;
        a.develop = std::make_shared<const img::CameraRaw>(p);
        s->newAdjustmentLayer(a, QStringLiteral("RAW"), QStringLiteral("Développement RAW"));
        const auto light = picture(s->doc());
        img::Document inks = s->doc();
        QVERIFY(img::convertMode(inks, img::ColorMode::Cmyk, false, "Fond"));
        QVERIFY(inks.layerCount() == 2 && inks.layer(1).adjustment);
        // L'image garde l'effet du calque : plus claire que sans lui
        const auto shown = picture(inks);
        inks.layer(1).visible = false;
        const auto plain = picture(inks);
        long sum = 0;
        for (size_t i = 0; i < shown.size(); ++i) sum += int(shown[i]) - int(plain[i]);
        QVERIFY(sum > long(shown.size()) * 5);
        inks.layer(1).visible = true;
        s->replaceColors(std::move(inks), QStringLiteral("CMJN"));
        refresh();
        QVERIFY(!create->isEnabled());
        auto* panel = w.findChild<PropertiesPanel*>();
        QTRY_VERIFY(panel->findChild<QPushButton*>(QStringLiteral("developEdit")));
        QVERIFY(!panel->findChild<QPushButton*>(QStringLiteral("developEdit"))->isEnabled());
        QCOMPARE(with([&] { w.command(QStringLiteral("layer.layerContentOptions"))->trigger(); }, [](CameraRawDialog*) { return true; }), 0);
        QVERIFY(develop(s) && *develop(s) == p);
    }

    // Une action enregistre le calque, puis ses réglages, et les rejoue sans ouvrir la fenêtre
    void developLayerRecordedAndPlayed()
    {
        MainWindow w;
        show(w);
        Session* s = document(w)->session();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "RAW"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        img::CameraRaw p;
        p.temperature = 40, p.hslSat[0] = -60, p.shadows = 30;
        QCOMPARE(with([&] { w.command(QStringLiteral("layer.newAdjustmentLayer.rawDevelop"))->trigger(); }, [&](CameraRawDialog* d) { return d->setSettings(p), true; }), 1);
        // Une modification du menu est une étape à part ; annulée, elle n'en laisse pas
        p.exposure = -1;
        QAction* options = w.command(QStringLiteral("layer.layerContentOptions"));
        QCOMPARE(with([&] { options->trigger(); }, [&](CameraRawDialog* d) { return d->setSettings(p), true; }), 1);
        QCOMPARE(with([&] { options->trigger(); }, [](CameraRawDialog*) { return false; }), 1);
        panel->stop();
        QVERIFY(develop(s) && *develop(s) == p);
        const auto steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(2));
        QCOMPARE(QString::fromStdString(steps[0].command), QStringLiteral("layer.newAdjustmentLayer.rawDevelop"));
        const auto created = img::storedSmartAdjustment(steps[0].values);
        QVERIFY(created && created->develop && created->develop->temperature == 40 && created->develop->exposure == 0);
        QCOMPARE(img::atn::ops(steps[1].values).at(0).kind, img::atn::Op::Kind::SetAdjustment);
        Session* other = document(w)->session();
        QCOMPARE(with([&] { QVERIFY(panel->playAction(0, 0)); }, [](CameraRawDialog*) { return false; }), 0);
        QCOMPARE(other->doc().layerCount(), 2);
        QVERIFY(develop(other) && *develop(other) == p);
        QVERIFY(picture(other->doc()) == picture(s->doc()));
    }

    // imagine-cli : les réglages par leur nom, les mêmes que ceux du filtre, et l'état du document
    void developLayerFromTheCommandLine()
    {
        QTemporaryDir dir;
        QImage image(48, 36, QImage::Format_RGB32);
        for (int y = 0; y < 36; ++y)
            for (int x = 0; x < 48; ++x) image.setPixelColor(x, y, QColor(x * 5, y * 7, (x / 6 + y / 6) % 2 * 200));
        QVERIFY(image.save(dir.filePath(QStringLiteral("a.png"))));
        const auto play = [&](const char* id, const char* params, const QString& out) {
            return imagineCli(dir.path(), {QStringLiteral("run"), QStringLiteral("a.png"), QStringLiteral("--cmd"), QLatin1String(id), QStringLiteral("--params"), QString::fromUtf8(params), QStringLiteral("--out"), out});
        };
        const char* params = R"({"exposure":1,"dehaze":20,"hslSat":[0,0,50,0,0,0,0,0],"gradeShadows":{"hue":40,"sat":30},"pointCurve":[[0,0],[128,160],[255,255]],"grainAmount":40,"seed":5})";
        CliRun r = play("layer.newAdjustmentLayer.rawDevelop", params, QStringLiteral("calque.png"));
        QVERIFY2(r.code == 0, qPrintable(r.err));
        r = play("filter.cameraRaw", params, QStringLiteral("filtre.png"));
        QVERIFY2(r.code == 0, qPrintable(r.err));
        const QImage layer = QImage(dir.filePath(QStringLiteral("calque.png"))).convertToFormat(QImage::Format_RGB32), filter = QImage(dir.filePath(QStringLiteral("filtre.png"))).convertToFormat(QImage::Format_RGB32);
        QCOMPARE(layer.size(), image.size());
        QVERIFY(layer != image);
        int off = 0;
        for (int y = 0; y < 36; ++y)
            for (int x = 0; x < 48; ++x) {
                const QRgb a = layer.pixel(x, y), b = filter.pixel(x, y);
                off = std::max({off, std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b))});
            }
        QVERIFY2(off <= 1, qPrintable(QString::number(off)));
        r = play("layer.newAdjustmentLayer.rawDevelop", R"({"exposure":1,"hslSat":[0,0,50,0,0,0,0,0],"vignetteStyle":"paintOverlay","name":"Ciel"})", QStringLiteral("c.imagine"));
        QVERIFY2(r.code == 0, qPrintable(r.err));
        r = imagineCli(dir.path(), {QStringLiteral("info"), QStringLiteral("c.imagine")});
        QVERIFY2(r.code == 0, qPrintable(r.err));
        QVERIFY2(r.out.contains(QLatin1String("rawDevelop")) && r.out.contains(QLatin1String("paintOverlay")) && r.out.contains(QLatin1String("Ciel")), qPrintable(r.out));
        r = play("layer.newAdjustmentLayer.rawDevelop", R"({"hslHue":[1]})", QStringLiteral("refus.png"));
        QVERIFY(r.code != 0 && r.err.contains(QStringLiteral("hslHue")));
    }

    // Les textes du calque en anglais
    void developLayerEnglish()
    {
        QTranslator english;
        QVERIFY(english.load(QStringLiteral(":/i18n/imagine_en.qm")));
        for (const auto& [context, source, text] : {std::tuple{"MainWindow", "Développement RAW", "RAW Develop"}, {"QObject", "Modifier les réglages…", "Edit Settings…"},
                                                    {"QObject", "Réglages modifiés : %1", "Changed settings: %1"}, {"MainWindow", "Préparation de l'image…", "Preparing the image…"}})
            QCOMPARE(english.translate(context, source), QString::fromUtf8(text));
    }
};

static const UiTestsIn<UiTest469ObjetsB> registered;
#include "test_469_objetsb.moc"

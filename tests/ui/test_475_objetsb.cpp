#include "common.h"

#include "core/camerasettings.h"
#include "mainwindow_p.h"

// Une grande image sous un réglage qui la lit en entier (Développement RAW, Lumière) : le geste montre des ébauches, l'image exacte
// le suit
class UiTest475ObjetsB : public UiTests {
    Q_OBJECT

    static constexpr int W = 2400, H = 1600;

    static CanvasWidget* scene(MainWindow& w, bool light)
    {
        w.resize(1200, 850);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(W, H, true);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                for (int k = 0; k < 2; ++k) {
                    const int i = d.addLayer(k ? "Dessus" : "Motif");
                    for (int y = k * 300; y < (k ? 1100 : H); y += 20)
                        for (int x = k * 500; x < (k ? 1700 : W); x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 10 + k * 40), uint8_t(y / 7), uint8_t(x * y % 256), 255});
                }
                return true;
            },
            QStringLiteral("Test"));
        const int drawn = s->doc().activeOrNone();
        img::Adjustment a{.kind = img::Adjustment::Kind::Light};
        if (light) {
            a.shadows = 40;
        } else {
            a.kind = img::Adjustment::Kind::CameraRaw;
            img::CameraRaw p;
            p.exposure = .4f, p.clarity = 40, p.shadows = 30, p.dehaze = 20;
            a.develop = std::make_shared<const img::CameraRaw>(p);
        }
        s->newAdjustmentLayer(a, QStringLiteral("R"), QStringLiteral("R"));
        s->setActiveLayer(drawn);
        canvas->fitToWindow();
        canvas->grab();
        return canvas;
    }
    // La vue au repos, puis la même recomposée sur place
    static void same(CanvasWidget* canvas)
    {
        QTRY_VERIFY_WITH_TIMEOUT(!canvas->pictureLate(), 60000 * kPatience);
        const QImage shown = canvas->grab().toImage();
        QVERIFY(!canvas->pictureLate());
        emit canvas->session()->pixelsChanged(QRect(0, 0, W, H));
        canvas->finishPicture();
        QVERIFY(canvas->grab().toImage() == shown);
    }

private slots:
    // Peindre et déplacer dessous : l'image change pendant le geste, sans attendre l'image exacte, qui arrive ensuite
    void draftsUnderWholeImage()
    {
        QSettings().clear();
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        for (const bool light : {false, true}) {
            MainWindow w;
            CanvasWidget* canvas = scene(w, light);
            QVERIFY(canvas);
            Session* s = canvas->session();
            QVERIFY(s->doc().readsWholeImage());
            same(canvas);
            for (const Tool tool : {Tool::Brush, Tool::Move}) {
                w.setTool(tool);
                w.tools().brush.size = 120;
                w.tools().foreground = QColor(255, 0, 60);
                const QImage before = canvas->grab().toImage();
                const QPoint from = canvas->fromDoc({900, 600}).toPoint();
                QTest::mousePress(canvas, Qt::LeftButton, {}, from);
                QTest::mouseMove(canvas, from + QPoint(30, 10));
                QTest::mouseMove(canvas, from + QPoint(60, 20));
                // Bouton encore appuyé, l'image a changé, et ce n'est qu'une ébauche
                QTRY_VERIFY_WITH_TIMEOUT(canvas->grab().toImage().copy(QRect(from, QSize(60, 30))) != before.copy(QRect(from, QSize(60, 30))), 60000 * kPatience);
                QVERIFY(canvas->pictureLate());
                QTest::mouseRelease(canvas, Qt::LeftButton, {}, from + QPoint(60, 20));
                same(canvas);
                const QImage after = canvas->grab().toImage();
                QVERIFY(after != before);
                s->undo();
                same(canvas);
                QVERIFY(canvas->grab().toImage() == before);
                s->redo();
                same(canvas);
                QVERIFY(canvas->grab().toImage() == after);
            }
        }
    }

    // Sous un réglage qui calcule chaque pixel seul (exposition), un trait ne recompose que ses tuiles, même le premier après une
    // image composée à part
    void strokeKeepsReadyPicture()
    {
        QSettings().clear();
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        CanvasWidget* canvas = scene(w, false);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                img::Adjustment a{.kind = img::Adjustment::Kind::CameraRaw};
                img::CameraRaw p;
                p.exposure = .4f;
                a.develop = std::make_shared<const img::CameraRaw>(p);
                d.layer(d.layerCount() - 1).adjustment = std::make_shared<const img::Adjustment>(a);
                return true;
            },
            QStringLiteral("Test"));
        QVERIFY(!s->doc().readsWholeImage() && s->doc().retouchReach() == 0);
        same(canvas);
        s->undo();
        s->redo();
        QTRY_VERIFY_WITH_TIMEOUT(!canvas->pictureLate(), 60000 * kPatience);
        w.setTool(Tool::Brush);
        w.tools().brush.size = 60;
        const QPoint at = canvas->fromDoc({900, 600}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at);
        QTest::mouseMove(canvas, at + QPoint(20, 5));
        QVERIFY(!canvas->pictureLate());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at + QPoint(20, 5));
        same(canvas);
    }

    // Un geste abandonné, un document fermé pendant une ébauche
    void draftsGivenUp()
    {
        QSettings().clear();
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        auto w = std::make_unique<MainWindow>();
        CanvasWidget* canvas = scene(*w, false);
        QVERIFY(canvas);
        same(canvas);
        const QImage before = canvas->grab().toImage();
        const int states = canvas->session()->history().count();
        w->setTool(Tool::Move);
        const QPoint from = canvas->fromDoc({900, 600}).toPoint();
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, from + QPoint(40, 10));
        canvas->grab();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, from + QPoint(40, 10));
        same(canvas);
        if (canvas->session()->history().count() == states) QVERIFY(canvas->grab().toImage() == before);
        w->setTool(Tool::Brush);
        QTest::mousePress(canvas, Qt::LeftButton, {}, from);
        QTest::mouseMove(canvas, from + QPoint(40, 10));
        canvas->grab();
        QVERIFY(canvas->pictureLate());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, from + QPoint(40, 10));
        canvas->session()->markSaved(QStringLiteral("x.png"));
        w.reset();
    }

    // Le panneau Informations ne recalcule pas toute l'image pour une couleur : il l'attend, puis la montre
    void readingWaitsForPicture()
    {
        QSettings().clear();
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        CanvasWidget* canvas = scene(w, false);
        QVERIFY(canvas);
        same(canvas);
        QVERIFY(!canvas->readingWaits());
        Session* s = canvas->session();
        s->setLayerOpacity(s->doc().activeOrNone(), 50);
        QVERIFY(canvas->readingWaits());
        s->commit(QStringLiteral("Opacité"));
        same(canvas);
        QVERIFY(!canvas->readingWaits());
    }
};

static const UiTestsIn<UiTest475ObjetsB> registered;
#include "test_475_objetsb.moc"

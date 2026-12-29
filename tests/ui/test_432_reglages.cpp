#include "common.h"

#include "../../src/ui/curveeditor.h"
#include "../../src/ui/icons.h"

// Gestes des réglages, répartition dans Propriétés et cadre du calque glissé, lot 432
class UiTest432Reglages : public UiTests {
    Q_OBJECT

    static void wheel(QWidget* w, int angle, Qt::KeyboardModifiers mods = {})
    {
        const QPointF at(w->width() / 2., w->height() / 2.);
        QWheelEvent e(at, w->mapToGlobal(at), {}, {0, angle}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
        QApplication::sendEvent(w, &e);
    }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Teinte/Saturation : un fondu tiré emmène ses deux poignées, la pleine prise les quatre (PhotoCraft #9252)
    void hueFadesMoveTheirSide()
    {
        img::HueRange reds;
        reds.bounds = {-45, -15, 15, 45};
        const auto moved = [&](int handle, float by) {
            img::HueRange r = reds;
            r.slide(handle, by);
            return r.bounds;
        };
        QVERIFY((moved(4, -19) == decltype(reds.bounds){-64, -34, 15, 45}));
        QVERIFY((moved(5, 19) == decltype(reds.bounds){-45, -15, 34, 64}));
        QVERIFY((moved(4, 100) == decltype(reds.bounds){-15, 15, 15, 45})); // un côté s'arrête à l'autre
        QVERIFY((moved(5, -100) == decltype(reds.bounds){-45, -15, -15, 15}));
        const auto wide = moved(5, 500);
        QVERIFY(wide[3] - wide[0] <= 359.01f);

        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {200, 60, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        bool done = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            dlg->findChild<QComboBox*>(QStringLiteral("range"))->setCurrentIndex(1);
            auto* bars = dlg->findChild<QWidget*>(QStringLiteral("hueBars"));
            const auto band = [&] { return dlg->adjustment()->ranges[0].bounds; };
            const auto drag = [&](double from, double to) {
                const auto at = [&](double angle) { return QPoint(qRound((angle + 180) * bars->width() / 360), 24); };
                QTest::mousePress(bars, Qt::LeftButton, {}, at(from));
                QTest::mouseMove(bars, at(to));
                QTest::mouseRelease(bars, Qt::LeftButton, {}, at(to));
            };
            const auto start = band();
            drag((start[0] + start[1]) / 2, (start[0] + start[1]) / 2 - 20);
            auto b = band();
            QVERIFY(std::abs(b[0] - start[0] + 20) < 3 && std::abs(b[1] - b[0] - start[1] + start[0]) < 0.5f);
            QVERIFY(b[2] == start[2] && b[3] == start[3]);
            drag((b[2] + b[3]) / 2, (b[2] + b[3]) / 2 + 30);
            const auto c = band();
            QVERIFY(c[0] == b[0] && c[1] == b[1] && std::abs(c[2] - b[2] - 30) < 3 && std::abs(c[3] - b[3] - 30) < 3);
            drag(0, 12);
            const auto d = band();
            for (int i = 0; i < 4; ++i) QVERIFY(std::abs(d[i] - c[i] - 12) < 3);
            done = true;
        });
        w.command(QStringLiteral("image.adjustments.hueSaturation"))->trigger();
        QVERIFY(done);
        w.dropDocuments();
    }
};

static const UiTestsIn<UiTest432Reglages> registered;
#include "test_432_reglages.moc"

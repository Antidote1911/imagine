#include "common.h"

#include "mainwindow_p.h"

// Vitesse sur les grands documents, lot 473
class UiTest473Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* big(MainWindow& w, int width = 6000, int height = 4000)
    {
        CanvasWidget* canvas = w.newDocument(width, height, true);
        canvas->session()->editLayers([&](img::Document& d) {
            for (int y = 0; y < height; y += 8)
                for (int x = 0; x < width; x += 8) d.layer(0).pixels.fillRect({x, y, 8, 8}, {uint8_t(x / 24 + (x * 7 + y * 3) % 23), uint8_t(y / 17), uint8_t(x * y % 97 + 80), 255});
            return true;
        }, QStringLiteral("Test"));
        return canvas;
    }
    std::vector<QImage> pictures;

private slots:
    // Un filtre ou un réglage de commande sur un grand calque : calculé à part, le même résultat, un seul état, et Annuler
    void filtersOfALargeTarget473()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        Session s(img::Document(900, 700), "filtre");
        s.editLayers([](img::Document& d) {
            if (!d.layerCount()) d.addLayer("Calque");
            for (int y = 0; y < 700; y += 7)
                for (int x = 0; x < 900; x += 9) d.layer(0).pixels.fillRect({x, y, 9, 7}, {uint8_t(x * 7 + y), uint8_t(y / 3), uint8_t(x * y % 251), uint8_t(x < 700 ? 255 : 120)});
            d.layer(0).mask = img::LayerMask(255);
            for (int y = 0; y < 700; y += 10) d.layer(0).mask->pixels.fillRect({y, y, 200, 10}, {uint8_t(y / 4), 0, 0, 255});
            img::AlphaChannel alpha;
            alpha.name = "Profondeur";
            for (int y = 0; y < 700; y += 10) alpha.plane.pixels.fillRect({900 - y, y, 200, 10}, {uint8_t(80 + y / 4), 0, 0, 255});
            d.channels.push_back(alpha);
            return true;
        }, QStringLiteral("Test"));
        const Session::Filter blur = makeFilter(true, FilterFn([](img::FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, 4); }, img::FilterReach::Layer));
        const std::function<bool()> changes[] = {[&] { return s.applyFilterNow(blur, "Flou"); }, [&] { return s.adjust({.kind = img::Adjustment::Kind::Invert}, "Flou"); }};
        for (const int target : {0, 1, 2})
            for (const bool selected : {false, true})
                for (const auto& change : changes) {
                    s.selectChannel(target == 2 ? 0 : -1, false);
                    s.setEditingMask(target == 1);
                    if (selected) s.combineSelection(img::Mask::rect(900, 700, {50, 60, 500, 400}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
                    else s.deselect();
                    const int from = s.history().index();
                    const img::Plane before = *s.paintTarget();
                    QVERIFY(change());
                    QCOMPARE(s.history().index(), from + 1);
                    const img::Plane direct = *s.paintTarget();
                    QVERIFY(!sameValues(before, direct));
                    s.undo();
                    {
                        const Session::Later later(&s);
                        for (const int wait : {60000, 0}) {
                            Session::wholeWaitMs = wait;
                            QVERIFY(change());
                            if (!wait && s.isWholeLate()) QVERIFY(sameValues(*s.paintTarget(), before) && s.history().index() == from);
                            s.finishLate();
                            QCOMPARE(s.history().index(), from + 1);
                            QVERIFY(sameValues(*s.paintTarget(), direct));
                            QCOMPARE(s.history().label(from + 1), "Flou");
                            s.undo();
                            QVERIFY(sameValues(*s.paintTarget(), before));
                        }
                        // Abandonné : rien n'a changé
                        const bool started = change() && s.isWholeLate();
                        s.cancelLate();
                        s.finishLate();
                        if (started) QVERIFY(s.history().index() == from && sameValues(*s.paintTarget(), before));
                        else s.undo();
                    }
                }
    }

    // Un changement étendu d'une grande image se compose dans un autre fil, dégradé compris : la même image à la fin
    void wideChangesAreShownLater473()
    {
        const auto clean = qScopeGuard([area = CanvasWidget::wideArea] { CanvasWidget::wideArea = area; });
        MainWindow w;
        w.resize(1100, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = big(w, 1600, 1200);
        Session* s = canvas->session();
        w.command(QStringLiteral("view.fitOnScreen"))->trigger();
        const auto settle = [&] {
            canvas->grab(); // demande l'image
            QTRY_VERIFY_WITH_TIMEOUT(!canvas->pictureLate(), 20000 * kPatience);
        };
        const int first = s->history().index();
        const auto play = [&](bool late) {
            CanvasWidget::wideArea = late ? 100000 : std::numeric_limits<int64_t>::max();
            std::vector<QImage> seen;
            const auto keep = [&] {
                settle();
                seen.push_back(canvas->grab().toImage());
            };
            bool waited = false;
            w.setTool(Tool::Gradient);
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(300, 300));
            for (const QPoint& p : {at(700, 500), at(1100, 900)}) {
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
                waited |= canvas->pictureLate();
                keep();
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(1100, 900));
            keep();
            // Un petit changement ensuite, puis Annuler
            s->editLayers([](img::Document& d) {
                d.layer(0).pixels.fillRect({40, 40, 60, 60}, {255, 0, 0, 255});
                return true;
            }, QStringLiteral("Test"));
            keep();
            s->jumpTo(first);
            waited |= canvas->pictureLate();
            keep();
            QCOMPARE(waited, late);
            pictures = seen;
        };
        play(false);
        if (QTest::currentTestFailed()) return;
        const auto wanted = std::exchange(pictures, {});
        play(true);
        if (QTest::currentTestFailed()) return;
        QCOMPARE(pictures.size(), wanted.size());
        for (size_t i = 0; i < wanted.size(); ++i) QVERIFY2(pictures[i] == wanted[i], QByteArray::number(int(i)).constData());
        QVERIFY(wanted[0] != wanted[1]);
    }
};

static const UiTestsIn<UiTest473Peinture> registered;
#include "test_473_peinture.moc"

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

    // Les pipettes de chaque réglage du panneau Propriétés prélèvent sous le calque, et font ce qu'elles disent
    void panelPickers473()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        s->editLayers([](img::Document& d) {
            d.layer(0).pixels.fillRect({0, 0, 20, 30}, {60, 80, 100, 255});
            d.layer(0).pixels.fillRect({20, 0, 20, 30}, {200, 150, 120, 255});
            return true;
        }, QStringLiteral("Test"));
        const auto click = [&](int x, int y) {
            const QPointF c = canvas->fromDoc({x + 0.5, y + 0.5});
            imagepick::clickAt(canvas->mapToGlobal(QPoint(static_cast<int>(std::floor(c.x())), static_cast<int>(std::floor(c.y())))));
        };
        const auto shown = [&](int x) {
            std::array<uint8_t, 4> px{};
            s->doc().composite({x, 5, 1, 1}, px.data(), 4);
            return px;
        };
        const int first = s->history().index();
        const auto add = [&](const char* kind) {
            QTimer::singleShot(0, [] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
            });
            w.command(QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(kind))->trigger();
            QTest::qWait(50); // le panneau s'ouvre : la vue se redimensionne
            return w.propertiesPanel()->adjustmentEditor();
        };
        for (const char* kind : {"levels", "curves"}) {
            for (const auto& [name, x] : {std::pair{"pickBlack", 5}, {"pickGray", 30}, {"pickWhite", 30}}) {
                AdjustDialog* editor = add(kind);
                QVERIFY2(editor, kind);
                auto* button = editor->findChild<QToolButton*>(QLatin1String(name));
                QVERIFY2(button && button->isEnabled(), name);
                button->click();
                QVERIFY(imagepick::active());
                click(x, 5);
                const auto wanted = [&, name = QLatin1String(name)] {
                    const auto p = shown(x);
                    if (name == QLatin1String("pickBlack")) return p[0] <= 1 && p[1] <= 1 && p[2] <= 1;
                    if (name == QLatin1String("pickWhite")) return p[0] >= 254 && p[1] >= 254 && p[2] >= 254;
                    return std::abs(p[0] - p[1]) <= 3 && std::abs(p[1] - p[2]) <= 3;
                };
                QTRY_VERIFY2(wanted(), qPrintable(QString("%1 %2 : %3 %4 %5").arg(kind, name).arg(shown(x)[0]).arg(shown(x)[1]).arg(shown(x)[2])));
                const auto once = shown(x);
                click(x, 5); // prélevé sous le calque : rien ne bouge
                QTest::qWait(10);
                QCOMPARE(shown(x), once);
                button->click();
                QVERIFY(!imagepick::active());
                editor->flush();
                s->jumpTo(first);
            }
        }
        // Teinte/Saturation : la couleur cliquée choisit la plage, puis l'étend et la réduit
        AdjustDialog* editor = add("hueSaturation");
        QVERIFY(editor);
        img::HueRange wanted = img::HueRange::neutral(0);
        const auto pick = [&](const char* tool, int x, int hue, img::HueRange::Pick mode) {
            wanted.sample(static_cast<float>(hue), mode);
            auto* button = editor->findChild<QToolButton*>(QLatin1String(tool));
            button->click();
            QVERIFY(imagepick::active() && button->isChecked());
            click(x, 5);
            QTRY_COMPARE(s->doc().activeLayer()->adjustment->ranges[0].bounds, wanted.bounds);
            editor->flush();
        };
        const int red = QColor(200, 150, 120).hslHue(), blue = QColor(60, 80, 100).hslHue();
        pick("huePick0", 30, red, img::HueRange::Pick::Center);
        pick("huePick1", 5, blue, img::HueRange::Pick::Add);
        pick("huePick2", 5, blue, img::HueRange::Pick::Subtract);
        editor->findChild<QToolButton*>("huePick2")->click();
        QVERIFY(!imagepick::active());
    }
};

static const UiTestsIn<UiTest473Peinture> registered;
#include "test_473_peinture.moc"

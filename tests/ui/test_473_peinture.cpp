#include "common.h"

#include "mainwindow_p.h"

// Vitesse sur les grands documents, lot 473
class UiTest473Peinture : public UiTests {
    Q_OBJECT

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
};

static const UiTestsIn<UiTest473Peinture> registered;
#include "test_473_peinture.moc"

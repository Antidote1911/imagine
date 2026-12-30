#include "common.h"

#include "mainwindow_p.h"

#include "adjustdialogs.h"
#include "filterdialogs.h"
#include "patternpicker.h"
#include "core/colormanage.h"

// Peinture et réglages, lot 476
class UiTest476Peinture : public UiTests {
    Q_OBJECT

    // Une machine lente : le premier dessin de chaque boîte prend ce temps
    struct SlowPaint : QObject {
        SlowPaint() { qApp->installEventFilter(this); }
        bool eventFilter(QObject* o, QEvent* e) override
        {
            if (e->type() == QEvent::Paint && !seen.contains(o) && qobject_cast<QDialog*>(o)) {
                seen << o;
                QThread::msleep(80);
            }
            return false;
        }
        QSet<QObject*> seen;
    };
    static void rest()
    {
        for (int i = 0; i < 6; ++i) QTest::qWait(5);
    }

private slots:
    // Le premier réglage d'une boîte se défait, même fait avant que la boîte ait fini de s'ouvrir
    void firstSettingIsUndone476()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 150, true);
        const SlowPaint slow;
        const auto play = [&](const char* id, bool typed) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<AdjustDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->reject(); });
                if (!typed) QVERIFY(stepsKept(dlg)); // un réglage posé par le programme n'a pas de geste avant lui
                auto* field = dlg->findChild<QAbstractSpinBox*>();
                QVERIFY(field);
                const QString was = field->text();
                if (typed) QTest::keyClick(field, Qt::Key_Up);
                else field->stepUp();
                const QString changed = field->text();
                QVERIFY(changed != was);
                rest();
                QTest::keyClick(dlg, Qt::Key_Z, Qt::ControlModifier);
                rest();
                QCOMPARE(field->text(), was);
                QTest::keyClick(dlg, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
                rest();
                QCOMPARE(field->text(), changed);
                seen = true;
            });
            w.command(QLatin1String(id))->trigger();
            QVERIFY2(seen, id);
        };
        for (const char* id : {"image.adjustments.levels", "image.adjustments.blackWhite", "image.adjustments.hueSaturation", "filter.blur.motionBlur"})
            for (const bool typed : {true, false}) play(id, typed);
    }

    // Pendant le calcul d'un filtre, un autre calque, le masque ou d'autres réglages de couleur ne changent ni sa cible ni son résultat.
    // À jouer aussi avec ThreadSanitizer : l'image se compose pendant ce temps
    void lateFilterKeepsItsTarget476()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs, colors = img::colorSettings()] {
            Session::wholeWaitMs = wait;
            img::colorSettings() = colors;
        });
        const img::ColorSettings colors = img::colorSettings();
        Session s(img::Document(900, 700), "filtre");
        s.editLayers([](img::Document& d) {
            while (d.layerCount() < 2) d.addLayer("Calque");
            for (int i = 0; i < 2; ++i)
                for (int y = 0; y < 700; y += 7)
                    for (int x = 0; x < 900; x += 9) d.layer(i).pixels.fillRect({x, y, 9, 7}, {uint8_t(x * 7 + y), uint8_t(y / 3), uint8_t(x * y % 251), uint8_t(x < 700 ? 255 : 120)});
            d.layer(0).mask = img::LayerMask(255);
            d.layer(0).mask->pixels.fillRect({100, 100, 300, 300}, {90, 0, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        const Session::Filter blur = makeFilter(&s, FilterFn([](img::FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, 9); }, img::FilterReach::Layer));
        img::Adjustment hue{.kind = img::Adjustment::Kind::HueSaturation};
        hue.hue = 40;
        const std::function<bool()> changes[] = {[&] { return s.applyFilterNow(blur, "Filtre"); }, [&] { return s.adjust(hue, "Filtre"); }, [&] { return s.equalize(true); }};
        for (const bool mask : {false, true})
            for (const auto& change : changes) {
                if (mask && &change == &changes[1]) continue; // un gris n'a pas de teinte
                s.setActiveLayer(0);
                s.setEditingMask(mask);
                const int from = s.history().index();
                Session::wholeWaitMs = 60000;
                QVERIFY(change());
                QCOMPARE(s.history().index(), from + 1);
                const img::Document wanted = s.doc();
                s.undo();
                const img::Document before = s.doc();
                {
                    const Session::Later later(&s);
                    Session::wholeWaitMs = 0;
                    QVERIFY(change());
                    const bool late = s.isWholeLate();
                    if (late) {
                        s.setEditingMask(!mask);
                        s.setActiveLayer(1);
                        img::colorSettings().rgb = "display-p3";
                        for (int i = 0; i < 3; ++i) s.render();
                    }
                    s.finishLate();
                    img::colorSettings() = colors;
                    QCOMPARE(s.history().index(), from + 1);
                }
                QVERIFY(sameValues(s.doc().layer(1), before.layer(1)));
                QVERIFY(sameValues(s.doc().layer(0), wanted.layer(0)));
                QVERIFY(sameValues(*s.doc().layer(0).mask, *wanted.layer(0).mask));
                s.undo();
                QVERIFY(sameValues(s.doc().layer(0), before.layer(0)) && sameValues(*s.doc().layer(0).mask, *before.layer(0).mask));
            }
    }

    // Info-bulle d'un motif : le mode est donné pour tous, RVB compris
    void everyPatternTipNamesItsMode476()
    {
        PatternPicker picker;
        const auto& groups = PatternLibrary::instance().groups();
        QVERIFY(!groups.empty());
        QCOMPARE(picker.topLevelItemCount(), static_cast<int>(groups.size()));
        int plain = 0;
        for (size_t g = 0; g < groups.size(); ++g)
            for (size_t i = 0; i < groups[g].items.size(); ++i) {
                const img::Pattern& p = groups[g].items[i];
                const QString tip = picker.topLevelItem(static_cast<int>(g))->child(static_cast<int>(i))->toolTip(0);
                QVERIFY2(tip.contains(QStringLiteral("pixels, mode ")), qPrintable(tip));
                if (p.table || p.exact) continue;
                ++plain;
                QCOMPARE(tip, QStringLiteral("%1 (%2 × %3 pixels, mode RVB)").arg(QString::fromStdString(p.name)).arg(p.width).arg(p.height));
            }
        QVERIFY(plain > 0);
    }
};

static const UiTestsIn<UiTest476Peinture> registered;
#include "test_476_peinture.moc"

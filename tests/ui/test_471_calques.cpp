#include "common.h"

#include "../../src/ui/propertiespanel.h"

// Réinitialiser d'un calque Courbes ou Mélangeur de couches hors du RVB, lot 471
class UiTest471Calques : public UiTests {
    Q_OBJECT

private slots:
    // Le bouton de Propriétés garde les encres du CMJN et les composantes du Lab, et l'image redevient celle du dessous
    // (PhotoCraft #25709)
    void toneSpaceReset()
    {
        using Kind = img::Adjustment::Kind;
        using Space = img::Adjustment::ToneSpace;
        for (const auto& [mode, space] : {std::pair{"image.mode.cmyk", Space::Cmyk}, std::pair{"image.mode.lab", Space::Lab}})
            for (const Kind kind : {Kind::Curves, Kind::ChannelMixer}) {
                MainWindow w;
                w.resize(1300, 900);
                w.show();
                QVERIFY(QTest::qWaitForWindowExposed(&w));
                Session* s = w.newDocument(60, 40, true)->session();
                w.command(QLatin1String(mode))->trigger();
                s->doc().activeLayer()->pixels.fillRect({0, 0, 60, 40}, {200, 60, 160, 255});
                s->notifyPixels(s->docRect());
                const QImage below = s->render();
                const img::Adjustment fresh{.kind = kind, .toneSpace = space};
                img::Adjustment a = fresh;
                a.curveChannels[1] = {{0, 0}, {128, 200}, {255, 255}};
                a.inkMixer[1][0] = a.mixer[1][0] = .5f;
                s->newAdjustmentLayer(a, QStringLiteral("Réglage 1"), QStringLiteral("Réglage"));
                const int layer = s->doc().active(), before = s->history().count();
                QVERIFY(s->render() != below);
                PropertiesPanel* panel = w.propertiesPanel();
                QTRY_VERIFY(panel->adjustmentEditor() && panel->isVisible());
                auto* reset = panel->findChild<QToolButton*>(QStringLiteral("adjustReset"));
                QVERIFY(reset && reset->isEnabled());
                reset->click();
                QCOMPARE(s->history().count(), before + 1);
                QVERIFY(img::encodeAdjustment(*s->doc().layer(layer).adjustment) == img::encodeAdjustment(fresh));
                QCOMPARE(s->render(), below);
                s->undo();
                QCOMPARE(s->doc().layer(layer).adjustment->toneSpace, space);
                s->setUnsaved(false);
            }
    }
};
static const UiTestsIn<UiTest471Calques> registered;

#include "test_471_calques.moc"

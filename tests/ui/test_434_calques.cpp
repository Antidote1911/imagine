#include "common.h"

#include "../../src/ui/gradientpicker.h"
#include "../../src/ui/icons.h"
#include "../../src/ui/patternpicker.h"
#include "../../src/ui/presetpanel.h"
#include "../../src/ui/selectmaskdialog.h"
#include "../../src/ui/shapepicker.h"

// Échap pendant un glisser, icônes des outils et règles visibles, lot 434
class UiTest434Calques : public UiTests {
    Q_OBJECT

    static QImage iconOf(Tool tool) { return icons::pixmap(QString::fromLatin1(toolInfo(tool).icon), 48, Qt::black).toImage(); }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Échap, bouton tenu : le calque revient, avec ou sans le cadre, la copie d'Alt s'en va, et le relâchement ne fait rien
    void escapeAbandonsALayerDrag()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        for (const int x : {10, 40}) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({x, 10, 20, 20}, {200, 40, 30, 255});
            s->commit(QStringLiteral("Remplir"));
        }
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        const auto left = [&](int i) { return img::contentBounds(s->doc().layer(i)).x; };
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const int step = s->history().index();
        const auto drag = [&](Qt::KeyboardModifiers mods, bool escape) {
            QTest::mousePress(c, Qt::LeftButton, mods, at(50, 20));
            QTest::mouseMove(c, at(60, 25));
            QTest::mouseMove(c, at(75, 30));
            if (escape) QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseMove(c, at(80, 35));
            QTest::mouseRelease(c, Qt::LeftButton, mods, at(80, 35));
        };
        for (const bool outline : {false, true}) {
            w.tools().outlineLayerDrags = outline;
            for (const auto mods : {Qt::NoModifier, Qt::AltModifier}) {
                drag(mods, true);
                QCOMPARE(left(2), 40);
                QCOMPARE(s->doc().layerCount(), 3);
                QCOMPARE(s->doc().active(), 2);
                QCOMPARE(s->history().index(), step);
            }
            // Deux calques, puis avec une sélection emportée
            s->selectLayerRange(1, {1, 2});
            drag(Qt::NoModifier, true);
            QCOMPARE(left(1), 10);
            QCOMPARE(left(2), 40);
            QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
            s->setActiveLayer(2);
            drag(Qt::NoModifier, false); // le geste suivant marche
            QVERIFY(left(2) > 60);
            QCOMPARE(s->history().index(), step + 1);
            s->undo();
        }
        w.dropDocuments();
    }

    // De même pour les pixels sélectionnés, le contour de la sélection, un calque verrouillé et l'arrière-plan
    void escapeAbandonsTheOtherDrags()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 80, false);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 100, 80}, {90, 140, 200, 255});
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 60, 50}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto drag = [&] {
            QTest::mousePress(c, Qt::LeftButton, {}, at(30, 30));
            QTest::mouseMove(c, at(40, 35));
            QTest::mouseMove(c, at(50, 40));
            QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseMove(c, at(55, 45));
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(55, 45));
        };
        s->selectMask(img::Mask::rect(100, 80, {20, 20, 20, 20}), QStringLiteral("Sélection"));
        const int step = s->history().index();
        const QImage before = s->render();
        for (const Tool tool : {Tool::Move, Tool::RectMarquee, Tool::Lasso}) {
            w.setTool(tool);
            drag();
            QCOMPARE(s->doc().selection().bounds().x, 20);
            QCOMPARE(s->render(), before);
            QCOMPARE(s->history().index(), step);
        }
        // Un rectangle ou une ellipse en cours : la sélection d'avant reste
        for (const Tool tool : {Tool::RectMarquee, Tool::EllipseMarquee}) {
            w.setTool(tool);
            QTest::mousePress(c, Qt::LeftButton, {}, at(60, 5));
            QTest::mouseMove(c, at(80, 30));
            QTest::mouseMove(c, at(90, 60));
            QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(90, 60));
            QCOMPARE(s->doc().selection().bounds().x, 20);
            QCOMPARE(s->history().index(), step);
        }
        s->deselect();
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        s->doc().activeLayer()->locks = img::LockPosition;
        const int locked = s->history().index();
        drag(); // le message ne vient pas : le geste est fini
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(s->history().index(), locked);
        QCOMPARE(img::contentBounds(s->doc().layer(1)).x, 10);
        w.dropDocuments();
    }

    // Gommes, tampons, formes d'historique, masques de texte, Yeux rouges, Remplissage de contour : chacun son icône
    void toolsOfAGroupHaveTheirOwnIcons()
    {
        const std::vector<std::vector<Tool>> groups{{Tool::Eraser, Tool::BackgroundEraser, Tool::MagicEraser},
            {Tool::CloneStamp, Tool::PatternStamp}, {Tool::HistoryBrush, Tool::ArtHistoryBrush, Tool::Remove, Tool::SpotHealing},
            {Tool::HorizontalTypeMask, Tool::VerticalTypeMask, Tool::Type, Tool::VerticalType}, {Tool::OutlineFill, Tool::Lasso}, {Tool::RedEye, Tool::Zoom}};
        for (const auto& group : groups)
            for (size_t i = 0; i < group.size(); ++i) {
                const QImage image = iconOf(group[i]);
                int ink = 0;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) ink += image.pixelColor(x, y).alpha() > 100;
                QVERIFY2(ink > 60, toolInfo(group[i]).icon);
                for (size_t k = 0; k < i; ++k) QVERIFY2(image != iconOf(group[k]), toolInfo(group[i]).icon);
            }
    }
};

static const UiTestsIn<UiTest434Calques> registered;
#include "test_434_calques.moc"

#include "common.h"

// Nouveautés de PhotoCraft du 29 décembre 2026 : flèches de l'outil Tranche, Pixelliser › Tous les calques
class UiTest419Nouveautes : public UiTests {
    Q_OBJECT

private slots:
    // Outil Tranche : une flèche déplace la tranche choisie d'un pixel, dix avec Maj, une seule fois si elle est tenue (#26605)
    void sliceToolArrows()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        w.setTool(Tool::Slice);
        const uint32_t id = s->addSlice({50, 50, 40, 40}, QStringLiteral("t"));
        s->selectSlices({id});
        const int before = s->history().index();
        const auto press = [&](int key, Qt::KeyboardModifiers mods, bool repeat) {
            QKeyEvent e(QEvent::KeyPress, key, mods, QString(), repeat);
            QApplication::sendEvent(canvas, &e);
        };
        press(Qt::Key_Right, {}, false);
        QCOMPARE(s->slice(id)->rect.x, 51);
        press(Qt::Key_Right, {}, true);
        press(Qt::Key_Right, {}, true);
        QCOMPARE(s->slice(id)->rect.x, 51);
        QCOMPARE(s->history().index(), before + 1);
        press(Qt::Key_Down, Qt::ShiftModifier, false);
        QCOMPARE(s->slice(id)->rect.y, 60);
        // La Sélection de tranche répète
        w.setTool(Tool::SliceSelect);
        press(Qt::Key_Right, {}, false);
        press(Qt::Key_Right, {}, true);
        QCOMPARE(s->slice(id)->rect.x, 53);
        s->setUnsaved(false);
    }

    // Tous les calques : grisé sans rien à pixelliser, proposé pour un objet dynamique
    void rasterizeAllNeedsSomething()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 60, true)->session();
        QAction* all = w.command(QStringLiteral("layer.rasterize.allLayers"));
        w.updateActions();
        QVERIFY(!all->isEnabled());
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        w.updateActions();
        QVERIFY(all->isEnabled());
        all->trigger();
        QVERIFY(!s->doc().activeLayer()->smart);
        w.updateActions();
        QVERIFY(!all->isEnabled());
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest419Nouveautes> registered;
#include "test_419_nouveautes.moc"

#include "common.h"
#include "panelicons.h"

// Règles reprises de PhotoCraft : panneau Annotations réduit en icône
class UiTest438ObjetsB : public UiTests {
    Q_OBJECT

private slots:
    // Dans une colonne d'icônes, le bouton du panneau Annotations suit son volet, ouvert ou fermé d'où que ce soit (PhotoCraft #26223)
    void notesToggleFollowsItsFlyout()
    {
        const auto forget = [] {
            for (const char* k : {"window/docks", "window/icons", "window/iconColumns", "workspace/current", "workspace/modified", "workspace/custom", "workspace/saved"})
                QSettings().remove(QLatin1String(k));
        };
        forget();
        const auto clean = qScopeGuard(forget);
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(300, 200, true));
        w.setTool(Tool::Note);
        auto* toggle = w.findChild<QToolButton*>(QStringLiteral("notesPanelToggle"));
        QVERIFY(toggle && !toggle->isChecked());
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* notes = manager->findDockWidget(QStringLiteral("notes"));
        ads::CDockWidget* layers = manager->findDockWidget(QStringLiteral("layers"));
        manager->addDockWidgetTabToArea(notes, layers->dockAreaWidget());
        notes->toggleView(true);
        notes->setAsCurrentTab();
        QTRY_VERIFY(toggle->isChecked());
        w.collapseColumn(layers->dockAreaWidget()->parentWidget());
        PanelIcons* column = w.iconColumn(1);
        QTRY_VERIFY(column->isVisible() && column->isRevealed(QStringLiteral("notes")));
        QTRY_VERIFY(!toggle->isChecked());
        toggle->click();
        QCOMPARE(column->openPanel(), QStringLiteral("notes"));
        QVERIFY(toggle->isChecked());
        column->close();
        QVERIFY(!toggle->isChecked());
        column->open(QStringLiteral("notes"));
        QVERIFY(toggle->isChecked());
        column->open(QStringLiteral("layers")); // un autre onglet du même volet
        QVERIFY(!toggle->isChecked());
        column->open(QStringLiteral("notes"));
        toggle->click();
        QVERIFY(column->openPanel().isEmpty() && !toggle->isChecked());
    }
};

static const UiTestsIn<UiTest438ObjetsB> registered;
#include "test_438_objetsb.moc"

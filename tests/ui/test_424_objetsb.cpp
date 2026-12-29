#include "common.h"

// Règles reprises de PhotoCraft : panneaux Navigation, Histogramme et Historique, molette des champs, ajustement à l'ouverture,
// clic du milieu sur un onglet, onglet d'Enregistrer pour le Web, Sélection d'objet sur un calque vide
class UiTest424ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // Un panneau fermé n'est pas un enfant de la fenêtre
    template <class T> static T* panel(MainWindow& w, const char* name)
    {
        T* p = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* found = qobject_cast<T*>(x)) p = found;
        if (p && !p->isVisible()) w.command(QStringLiteral("window.panel.") + QLatin1String(name))->trigger();
        if (p && !p->isVisible())
            if (auto* dock = qobject_cast<ads::CDockWidget*>(p->parentWidget())) dock->toggleView(true);
        return p && QTest::qWaitFor([p] { return p->isVisible(); }) ? p : nullptr;
    }

private slots:
    // L'image du panneau Navigation attend la fin d'un trait (PhotoCraft #1631)
    void navigatorWaitsForStroke()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        auto* nav = panel<NavigatorPanel>(w, "navigator");
        QVERIFY(nav);
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        const auto colour = [&] { return proxy->grab().toImage().pixelColor(nav->thumbnailRect().center().toPoint()); };
        QTRY_COMPARE(colour(), QColor(Qt::white));
        w.setTool(Tool::Brush);
        QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc({20, 20}).toPoint());
        QVERIFY(c->movesPixels());
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 200}, {0, 0, 255, 255});
        s->notifyPixels(s->docRect());
        QTest::qWait(400);
        QCOMPARE(colour(), QColor(Qt::white));
        QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc({20, 20}).toPoint());
        QTRY_COMPARE(colour(), QColor(Qt::blue));
        s->setUnsaved(false);
    }

    // Choisir un calque garde le compte sans cache (PhotoCraft #125)
    void histogramKeepsExactCount()
    {
        QSettings().remove(QStringLiteral("histogram"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("histogram")); });
        img::Document doc(6000, 3000);
        doc.addLayer("Blanc");
        doc.layer(0).pixels.fillRect(doc.bounds(), {255, 255, 255, 255});
        doc.addLayer("Noir");
        doc.layer(1).pixels.fillRect({0, 0, 6000, 1500}, {0, 0, 0, 255});
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        HistogramPanel p;
        p.setView(HistogramPanel::View::Expanded);
        p.setCacheLevels(4);
        p.resize(350, 300);
        p.show();
        QVERIFY(QTest::qWaitForWindowExposed(&p));
        s.setActiveLayer(1);
        p.setSession(&s);
        QTRY_COMPARE(p.histogram().cacheLevel, 4);
        p.findChild<QToolButton*>(QStringLiteral("histogramRefresh"))->click();
        QTRY_COMPARE_WITH_TIMEOUT(p.histogram().cacheLevel, 1, 15000);
        s.setActiveLayer(0);
        QTest::qWait(600);
        QCOMPARE(p.histogram().cacheLevel, 1);
        QVERIFY(!p.findChild<QToolButton*>(QStringLiteral("histogramWarning"))->isVisible());
        // Une autre source se compte sans cache aussi ; une retouche rend le niveau automatique
        p.setSource(1);
        QTRY_COMPARE_WITH_TIMEOUT(p.histogram().bins[0][255], 18000000u, 15000);
        s.setActiveLayer(1);
        QTRY_COMPARE_WITH_TIMEOUT(p.histogram().bins[0][0], 9000000u, 15000);
        QCOMPARE(p.histogram().cacheLevel, 1);
        s.doc().layer(1).pixels.fillRect({0, 0, 6000, 3000}, {0, 0, 0, 255});
        s.notifyPixels(s.docRect());
        QTRY_COMPARE(p.histogram().cacheLevel, 4);
    }
};
static const UiTestsIn<UiTest424ObjetsB> registered;
#include "test_424_objetsb.moc"

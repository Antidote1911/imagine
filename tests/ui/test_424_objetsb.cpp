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
};
static const UiTestsIn<UiTest424ObjetsB> registered;
#include "test_424_objetsb.moc"

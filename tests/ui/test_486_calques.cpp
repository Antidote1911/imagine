#include "common.h"

#include "dropmarks.h"
#include "mainwindow_p.h"

// Fenêtres et panneaux vus sur un vrai écran X11, lot 486
class UiTest486Calques : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Le carré entre les deux barres de défilement cache l'image, comme elles ; il part avec elles
    void scrollBarsCornerIsFilled()
    {
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        CanvasWidget* c = w.newDocument(3000, 3000, true);
        c->zoomTo(1, {0, 0});
        QTRY_VERIFY(c->horizontalScrollBar()->isVisible());
        auto* corner = c->findChild<QWidget*>(QStringLiteral("canvasScrollCorner"));
        QVERIFY(corner && corner->isVisible());
        const auto fits = [&] {
            return corner->geometry() == QRect(c->verticalScrollBar()->x(), c->horizontalScrollBar()->y(), c->verticalScrollBar()->width(), c->horizontalScrollBar()->height()) &&
                   corner->geometry().bottomRight() == c->rect().bottomRight();
        };
        QVERIFY(fits());
        w.resize(800, 600);
        QTRY_VERIFY(fits());
        const QColor shown = c->grab().toImage().pixelColor(corner->geometry().center());
        QCOMPARE(shown, corner->palette().color(QPalette::Window));
        c->setScreenMode(1);
        QVERIFY(!corner->isVisible());
        c->setScreenMode(0);
        QVERIFY(corner->isVisible());
    }

    // Un champ sans flèches donne toute sa place au nombre : « 100 % » se lit en entier à côté de la flèche du curseur
    void sliderFieldsShowTheirText()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        w.newDocument(40, 40, true);
        int seen = 0;
        for (const Tool tool : {Tool::SelectionBrush, Tool::Brush, Tool::Gradient, Tool::PaintBucket}) {
            w.setTool(tool);
            QCoreApplication::processEvents();
            for (const QSpinBox* box : w.findChildren<QSpinBox*>()) {
                if (!box->isVisible() || box->buttonSymbols() != QAbstractSpinBox::NoButtons || !box->findChild<QAction*>(QStringLiteral("sliderArrow"))) continue;
                const QLineEdit* line = box->findChild<QLineEdit*>();
                int arrow = line->width();
                for (const auto* b : line->findChildren<QToolButton*>())
                    if (b->isVisible()) arrow = std::min(arrow, b->x());
                const int text = line->fontMetrics().horizontalAdvance(box->prefix() + QString::number(box->maximum()) + box->suffix());
                QVERIFY2(text + 4 <= arrow, qPrintable(QStringLiteral("%1 : %2 dans %3").arg(box->objectName()).arg(text).arg(arrow)));
                ++seen;
            }
        }
        QVERIFY(seen >= 4);
    }

    // Un panneau seul dans sa fenêtre garde son onglet et son menu, donc Réduire en icônes ; la colonne d'icônes n'en a pas
    void lonePanelKeepsItsMenu()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(40, 40, true);
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* layers = manager->findDockWidget(QStringLiteral("layers"));
        QVERIFY(layers);
        ads::CFloatingDockContainer* window = manager->addDockWidgetFloating(layers);
        QTRY_VERIFY(layers->isVisible() && layers->isInFloatingContainer());
        ads::CDockAreaWidget* area = layers->dockAreaWidget();
        QTRY_VERIFY(area->titleBar()->isVisible());
        auto* menu = area->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(menu && menu->isVisible());
        window->hide(); // cachée avec la principale puis remontrée
        window->show();
        QTRY_VERIFY(area->titleBar()->isVisible());
        w.collapseFloating(window);
        PanelIcons* icons = w.iconColumn(1);
        QTRY_VERIFY(icons->isVisible());
        QTest::qWait(50);
        for (ads::CDockAreaWidget* a : window->dockContainer()->openedDockAreas()) QVERIFY(!a->titleBar()->isVisible());
        // Le volet d'une icône touche la colonne, restée au bord de la fenêtre même quand celle-ci est plus large
        window->resize(window->width() + 60, window->height());
        QToolButton* icon = nullptr;
        for (auto* b : icons->findChildren<QToolButton*>())
            if (b->accessibleName() == icons->title(QStringLiteral("layers")) && !b->isHidden()) icon = b;
        QVERIFY(icon);
        const int left = icons->mapTo(window, QPoint()).x();
        QVERIFY(left < 10);
        icon->click();
        QTRY_VERIFY(icons->flyout() && icons->flyout()->isVisible());
        QTest::qWait(50);
        QCOMPARE(icons->mapTo(window, QPoint()).x(), left);
        QVERIFY(icons->flyout()->x() <= left + icons->width() + 2);
    }

    // Panneau Couleur étroit : le code hexadécimal passe au-dessus des trois valeurs, rien ne se recouvre
    void narrowColorPanelStacksItsFields()
    {
        ToolState tools;
        QWidget host; // une fenêtre ne descendrait pas sous sa largeur minimale, un panneau ancré si
        host.resize(500, 300);
        auto& panel = *new ColorPanel(&tools, &host);
        panel.setMode(ColorPanel::HueCube);
        host.show();
        const auto* hex = panel.findChild<QLineEdit*>(QStringLiteral("colorHex"));
        QVERIFY(hex);
        const auto apart = [&] {
            const QWidget* last = hex;
            for (int i = 0; i < 3; ++i) {
                const auto* s = panel.findChild<QSpinBox*>(QStringLiteral("colorChannel%1").arg(i));
                if (!s || s->geometry().intersects(last->geometry()) || s->geometry().right() >= s->parentWidget()->width()) return false;
                last = s;
            }
            return true;
        };
        const auto* first = panel.findChild<QSpinBox*>(QStringLiteral("colorChannel0"));
        panel.resize(420, 230);
        QTRY_VERIFY(apart() && first->y() < hex->geometry().bottom());
        panel.resize(235, 230);
        QTRY_VERIFY(apart() && first->y() > hex->geometry().bottom());
        panel.resize(420, 230);
        QTRY_VERIFY(apart() && first->y() < hex->geometry().bottom());
    }

    // La barre d'options flottante est opaque sur l'image
    void floatingOptionsBarIsOpaque()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        CanvasWidget* c = w.newDocument(3000, 3000, true);
        c->session()->doc().activeLayer()->pixels.fillRect({0, 0, 3000, 3000}, {255, 0, 0, 255});
        c->session()->commit(QStringLiteral("Rouge"));
        c->zoomTo(1, {0, 0});
        auto* bar = w.findChild<OptionsBar*>();
        emit bar->gripDragged(w.mapToGlobal(QPoint(155, 410)), {5, 10}, true); // la poignée lâchée sur l'image
        QTRY_VERIFY(bar->isVisible() && bar->geometry().topLeft() == QPoint(150, 400));
        const QImage shown = w.grab().toImage();
        const qreal dpr = shown.devicePixelRatio();
        for (const QPoint& at : {QPoint(1, 1), QPoint(2, bar->height() / 2), QPoint(bar->width() - 3, bar->height() - 2)})
            QCOMPARE(shown.pixelColor(((bar->pos() + at) * dpr)), bar->palette().color(QPalette::Window));
    }

    // La barre des tâches d'une forme se retire pendant un geste sur l'image : elle couvrait la forme déplacée ; elle revient
    // sous la forme au relâchement
    void shapeTaskBarLeavesDuringAGesture()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        CanvasWidget* c = w.newDocument(400, 300, true);
        w.setTool(Tool::Rectangle);
        QTRY_VERIFY(c->isVisible());
        const auto send = [&](QEvent::Type type, QPointF at) {
            const QPointF p = c->fromDoc(at);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, {40, 40});
        send(QEvent::MouseMove, {120, 90});
        send(QEvent::MouseButtonRelease, {120, 90});
        w.setTool(Tool::Move);
        const auto bar = [&]() -> ContextTaskBar* {
            for (auto* b : c->findChildren<ContextTaskBar*>())
                if (b->isVisible()) return b;
            return nullptr;
        };
        QTRY_VERIFY(bar());
        const QPoint before = bar()->pos();
        send(QEvent::MouseButtonPress, {80, 60});
        QVERIFY(!bar());
        send(QEvent::MouseMove, {95, 80});
        send(QEvent::MouseMove, {110, 100});
        QVERIFY(!bar());
        send(QEvent::MouseButtonRelease, {110, 100});
        QTRY_VERIFY(bar() && bar()->pos() != before);
    }

    // Les repères d'ancrage ne couvrent que ce qu'ils dessinent : sans compositeur, leurs fenêtres seraient noires
    void dropMarksAreCutOut()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* layers = manager->findDockWidget(QStringLiteral("layers"));
        auto* place = manager->findChild<ads::CDockOverlay*>();
        auto* cross = manager->findChild<ads::CDockOverlayCross*>(); // les deux premiers vont ensemble
        QVERIFY(layers && place && cross);
        QCursor::setPos(w.mapToGlobal(QPoint(5, 5)));
        place->showOverlay(layers->dockAreaWidget());
        QTRY_VERIFY(!cross->mask().isEmpty() && !place->mask().isEmpty());
        QCOMPARE(place->mask().boundingRect().size(), QSize(1, 1)); // rien n'est visé
        QVERIFY(!cross->mask().contains(QPoint(1, 1)));
        QWidget* centre = nullptr;
        for (QLabel* icon : cross->findChildren<QLabel*>())
            if (icon->property("dockWidgetArea").toInt() == ads::CenterDockWidgetArea) centre = icon;
        QVERIFY(centre);
        QTRY_VERIFY(cross->mask().contains(centre->geometry()));
        place->hideOverlay();
    }
};

static const UiTestsIn<UiTest486Calques> registered;
#include "test_486_calques.moc"

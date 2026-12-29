#include "common.h"
#include "icons.h"

// Règles reprises de PhotoCraft : panneaux Navigation, Historique, Histogramme et Couches, couleur dans le mode Masque, image
// centrée au pixel entier quand elle peut dépasser les bords
class UiTest423ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static QPointF centre(CanvasWidget* c)
    {
        const QPolygonF a = c->visibleDocArea();
        return (a[0] + a[2]) / 2;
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
    // La molette sur l'aperçu zoome autour du centre de la vue ; rien pendant un geste (PhotoCraft #2724)
    void navigatorWheelZooms()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        auto* nav = panel<NavigatorPanel>(w, "navigator");
        QVERIFY(nav);
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        c->zoomTo(8, QRectF(c->viewRect()).center());
        c->centerOn({150, 120});
        const auto wheel = [&](int angle, Qt::KeyboardModifiers mods) {
            const QPointF p = QRectF(proxy->rect()).center();
            QWheelEvent e(p, proxy->mapToGlobal(p), {}, {0, angle}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QApplication::sendEvent(proxy, &e);
        };
        const QPointF at = centre(c);
        wheel(120, {});
        QVERIFY(std::abs(c->zoom() - 9.6) < 1e-6);
        QVERIFY(QLineF(centre(c), at).length() < 1e-6);
        wheel(-120, Qt::ControlModifier);
        QVERIFY(std::abs(c->zoom() - 8) < 1e-6);
        QTest::mousePress(proxy, Qt::LeftButton, {}, nav->thumbnailRect().center().toPoint());
        wheel(120, {});
        QVERIFY(std::abs(c->zoom() - 8) < 1e-6);
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, nav->thumbnailRect().center().toPoint());
        c->session()->setUnsaved(false);
    }

    // Un appui sur le cadre le déplace de la distance parcourue ; ailleurs, la vue vient sous le pointeur. Échap la remet en place
    void navigatorDragsTheFrame()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        auto* nav = panel<NavigatorPanel>(w, "navigator");
        QVERIFY(nav);
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        c->zoomTo(8, QRectF(c->viewRect()).center());
        c->centerOn({200, 150});
        const QRectF t = nav->thumbnailRect();
        const double scale = 400 / t.width();
        const QPointF from = centre(c);
        const QPoint in = t.center().toPoint() + QPoint(3, 2);
        QTest::mouseClick(proxy, Qt::LeftButton, {}, in);
        QCOMPARE(centre(c), from);
        QTest::mousePress(proxy, Qt::LeftButton, {}, in);
        QTest::mouseMove(proxy, in + QPoint(10, 5));
        QVERIFY(QLineF(centre(c), from + QPointF(10, 5) * scale).length() < 1e-6);
        QTest::keyClick(proxy, Qt::Key_Escape);
        QVERIFY(QLineF(centre(c), from).length() < 1e-6);
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, in + QPoint(10, 5));
        QVERIFY(QLineF(centre(c), from).length() < 1e-6);
        QVERIFY(nav->isVisible());
        const QPoint out = t.topLeft().toPoint() + QPoint(12, 12);
        QTest::mousePress(proxy, Qt::LeftButton, {}, out);
        QVERIFY(QLineF(centre(c), (out - t.topLeft()) * scale).length() < 1e-6);
        QTest::mouseMove(proxy, out + QPoint(4, 0));
        QTest::mouseRelease(proxy, Qt::LeftButton, {}, out + QPoint(4, 0));
        QVERIFY(QLineF(centre(c), (out + QPoint(4, 0) - t.topLeft()) * scale).length() < 1e-6);
        c->session()->setUnsaved(false);
    }

    // L'aperçu au clavier : flèches d'un dixième de la vue, de la moitié avec Maj, Début au centre, + et −
    void navigatorKeys()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        auto* nav = panel<NavigatorPanel>(w, "navigator");
        QVERIFY(nav);
        auto* proxy = nav->findChild<QWidget*>(QStringLiteral("navigatorPreview"));
        QCOMPARE(proxy->focusPolicy(), Qt::TabFocus);
        c->zoomTo(8, QRectF(c->viewRect()).center());
        c->centerOn({200, 150});
        proxy->setFocus();
        QPointF at = centre(c);
        const QPolygonF v = c->visibleDocArea();
        const double wide = v[1].x() - v[0].x(), high = v[3].y() - v[0].y();
        QTest::keyClick(proxy, Qt::Key_Right);
        QVERIFY(QLineF(centre(c), at + QPointF(wide / 10, 0)).length() < 1e-6);
        QTest::keyClick(proxy, Qt::Key_Up, Qt::ShiftModifier);
        QVERIFY(QLineF(centre(c), at + QPointF(wide / 10, -high / 2)).length() < 1e-6);
        QTest::keyClick(proxy, Qt::Key_Home);
        QVERIFY(QLineF(centre(c), {200, 150}).length() < 1e-6);
        const double zoom = c->zoom();
        QTest::keyClick(proxy, Qt::Key_Plus);
        QCOMPARE(c->zoom(), CanvasWidget::nextZoomStop(zoom, true));
        QTest::keyClick(proxy, Qt::Key_Minus);
        QCOMPARE(c->zoom(), zoom);
        c->session()->setUnsaved(false);
    }

    // La liste ne défile jusqu'à l'état actuel que si l'historique a bougé (PhotoCraft #5909)
    void historyKeepsItsScroll()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 40, true)->session();
        s->setHistoryLimit(200);
        for (int i = 0; i < 90; ++i) s->commit(QStringLiteral("Étape %1").arg(i));
        auto* history = panel<HistoryPanel>(w, "history");
        QVERIFY(history);
        auto* list = history->findChild<QListWidget*>(QStringLiteral("historyList"));
        auto* bar = list->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > 0 && bar->value() == bar->maximum());
        bar->setValue(0);
        s->setHistorySource(3);
        QCoreApplication::processEvents();
        QCOMPARE(bar->value(), 0);
        s->commit(QStringLiteral("Encore"));
        QTRY_COMPARE(bar->value(), bar->maximum());
        s->setUnsaved(false);
    }

    // Une icône par sorte d'étape, à droite de la colonne de la source
    void historyStepIcons()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 40, true)->session();
        for (const char* step : {"Pinceau", "Gomme", "Nouveau calque", "Rectangle de sélection", "Remplir", "Flou gaussien"}) s->commit(QString::fromUtf8(step));
        auto* history = panel<HistoryPanel>(w, "history");
        QVERIFY(history);
        auto* list = history->findChild<QListWidget*>(QStringLiteral("historyList"));
        const auto icon = [&](int state) { return list->item(history->stateRow(state))->icon().pixmap(QSize(40, 16)).toImage().copy(24, 0, 16, 16); };
        QTRY_COMPARE(list->count(), history->stateRow(6) + 1);
        const auto drawn = [](const char* name) {
            QImage image(16, 16, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QPainter p(&image);
            icons::get(QLatin1String(name)).paint(&p, image.rect());
            return image;
        };
        const char* const names[] = {"image", "brush", "brush", "layers", "square-dashed", "paint-bucket", "sliders-horizontal"};
        for (int i = 0; i < 7; ++i) QVERIFY2(icon(i).convertToFormat(QImage::Format_ARGB32_Premultiplied) == drawn(names[i]), names[i]);
        s->setUnsaved(false);
    }

    // La vue compacte garde la source ; « Composite de réglage » revient à l'image entière pour de bon sur un autre calque
    void histogramKeepsItsSource()
    {
        QSettings().remove(QStringLiteral("histogram"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("histogram")); });
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(32, 32, true)->session();
        auto* histogram = panel<HistogramPanel>(w, "histogram");
        QVERIFY(histogram);
        histogram->setView(HistogramPanel::View::Expanded);
        const int adjust = s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        s->addLayer();
        s->doc().layer(2).pixels.fillRect({0, 0, 16, 32}, {128, 128, 128, 255});
        s->notifyPixels(s->docRect());
        const auto count = [&](int level) { return histogram->histogram().bins[0][level]; };
        s->setActiveLayer(2);
        histogram->setSource(1);
        histogram->setView(HistogramPanel::View::Compact);
        histogram->refreshNow();
        QCOMPARE(count(0), 0u); // le calque seul, pas le blanc inversé
        QCOMPARE(count(128), 512u);
        s->setActiveLayer(adjust);
        histogram->setSource(2);
        QTRY_COMPARE(count(0), 1024u);
        s->setActiveLayer(2);
        QTRY_COMPARE(count(128), 512u);
        s->setActiveLayer(adjust);
        QTRY_COMPARE(count(0), 512u); // l'image entière
        QCOMPARE(count(128), 512u);
        s->setUnsaved(false);
    }

    // Un ton direct (rangé avant les alpha) et le mode Masque en italique, l'encre dans le coin de la vignette
    void channelRowsShowTheirKind()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 40, true)->session();
        QVERIFY(s->newChannel(QStringLiteral("Alpha")));
        img::AlphaChannel ink;
        ink.name = "Encre";
        ink.spot = true;
        ink.color = {0, 0, 1};
        QVERIFY(s->newSpotChannel(ink));
        s->toggleQuickMask();
        auto* channels = panel<ChannelsPanel>(w, "channels");
        QVERIFY(channels);
        auto* list = channels->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 7);
        const auto italic = [&](int row) { return list->item(row)->data(Qt::UserRole + 4).toBool(); };
        QVERIFY(!italic(0) && italic(4) && !italic(5) && italic(6));
        const auto corner = [&](int row) {
            const QImage t = list->item(row)->data(Qt::DecorationRole).value<QPixmap>().toImage();
            return t.pixelColor(t.width() - 2, t.height() - 2);
        };
        QCOMPARE(corner(4), QColor(0, 0, 255));
        QVERIFY(corner(5) != QColor(0, 0, 255));
        s->setUnsaved(false);
    }

    // « Récupérer la couche comme sélection » sur la composite, puis sur une couche de couleur
    void loadButtonTakesColorChannels()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 40}, {0, 0, 0, 255});
        s->doc().layer(0).pixels.fillRect({0, 0, 20, 40}, {0, 255, 0, 255});
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 10}, {255, 255, 255, 255});
        s->notifyPixels(s->docRect());
        auto* channels = panel<ChannelsPanel>(w, "channels");
        QVERIFY(channels);
        auto* load = channels->findChild<QToolButton*>(QStringLiteral("loadChannel"));
        QTRY_VERIFY(load->isEnabled());
        load->click();
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(int(s->doc().selection().at(30, 5)), 255);
        QCOMPARE(int(s->doc().selection().at(30, 30)), 0);
        s->selectChannel(1, false);
        QTRY_VERIFY(load->isEnabled());
        load->click();
        QCOMPARE(int(s->doc().selection().at(5, 30)), 255);
        s->selectChannel(0, false);
        QTRY_VERIFY(load->isEnabled());
        load->click();
        QCOMPARE(int(s->doc().selection().at(5, 30)), 0);
        QCOMPARE(int(s->doc().selection().at(5, 5)), 255);
        s->setUnsaved(false);
    }

    // Glisser sur les yeux donne à chaque couche l'état du premier
    void eyesAreSwept()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 40, true)->session();
        auto* channels = panel<ChannelsPanel>(w, "channels");
        QVERIFY(channels);
        auto* list = channels->findChild<QListWidget*>(QStringLiteral("channelList"));
        QTRY_COMPARE(list->count(), 4);
        const auto eye = [&](int row) { return QPoint(10, list->visualItemRect(list->item(row)).center().y()); };
        const auto shownColors = [&] { const auto& v = s->doc().colorShown; return QList<bool>{v[0], v[1], v[2]}; };
        QTest::mousePress(list->viewport(), Qt::LeftButton, {}, eye(1));
        QCoreApplication::processEvents();
        QCOMPARE(shownColors(), (QList<bool>{false, true, true}));
        const QPoint to = eye(2);
        QMouseEvent move(QEvent::MouseMove, to, list->viewport()->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(list->viewport(), &move);
        QCoreApplication::processEvents();
        QCOMPARE(shownColors(), (QList<bool>{false, false, true}));
        QTest::mouseRelease(list->viewport(), Qt::LeftButton, {}, to);
        QCoreApplication::processEvents();
        QCOMPARE(shownColors(), (QList<bool>{false, false, true}));
        s->setUnsaved(false);
    }

    // Une couleur dans le mode Masque d'un document en gris, CMJN ou Lab : le gris d'une couleur de premier plan (PhotoCraft #17487)
    void quickMaskFillColors()
    {
        for (const img::ColorMode mode : {img::ColorMode::Grayscale, img::ColorMode::Cmyk, img::ColorMode::Lab}) {
            MainWindow w;
            QVERIFY(shown(w));
            Session* s = w.newDocument(20, 20, true)->session();
            QVERIFY(img::convertMode(s->doc(), mode, false, "Arrière-plan"));
            s->toggleQuickMask();
            QVERIFY(s->quickMaskTargeted());
            const auto level = [&](img::Rgba8 color) {
                s->fill(color, {}, QStringLiteral("Remplir"));
                return int(s->doc().channels.back().plane.value(10, 10));
            };
            QVERIFY(std::abs(level({200, 30, 30, 255}) - 104) <= 1);
            QVERIFY(std::abs(level({0, 255, 0, 255}) - 219) <= 1);
            QCOMPARE(level({0, 0, 0, 255}), 0);
            QCOMPARE(level({255, 255, 255, 255}), 255);
            s->setUnsaved(false);
        }
    }

    // Avec le défilement au-delà des bords, une image entière au centre se pose sur un pixel entier ; déplacée, elle reste où on l'a mise
    void overscrollCentresOnPixels()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.tools().overscroll = true;
        for (const int side : {300, 301}) {
            CanvasWidget* c = w.newDocument(side, side + 1, true);
            QCoreApplication::processEvents();
            c->zoomTo(1, QRectF(c->viewRect()).center());
            const QPointF at = c->fromDoc({0, 0});
            QCOMPARE(at, QPointF(std::round(at.x()), std::round(at.y())));
            // Au centre de la vue aussi, barres de défilement comprises : à moins d'un pixel du milieu exact
            c->centerOn(QPointF(side, side + 1) / 2);
            const QPointF mid = c->fromDoc({0, 0});
            QCOMPARE(mid, QPointF(std::round(mid.x()), std::round(mid.y())));
            QVERIFY(QLineF(c->fromDoc(QPointF(side, side + 1) / 2), QRectF(c->viewRect()).center()).length() < 1);
            c->panBy({40, 30});
            QCOMPARE(c->fromDoc({0, 0}), mid + QPointF(40, 30));
            c->session()->setUnsaved(false);
        }
        w.tools().overscroll = false;
    }
};
static const UiTestsIn<UiTest423ObjetsB> registered;
#include "test_423_objetsb.moc"

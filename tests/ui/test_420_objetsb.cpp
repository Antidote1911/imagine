#include "common.h"

// Règles reprises de PhotoCraft : « Comparer avec l'original » d'un historique relu, titres des onglets, Même position, Lasso
// magnétique hors du RVB, menu du Comptage
class UiTest420ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    // Un calque plein de cette zone, au-dessus du fond
    static int block(Session* s, img::Rect r)
    {
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({r.x - l.x, r.y - l.y, r.w, r.h}, {200, 40, 40, 255});
        emit s->pixelsChanged(QRect(0, 0, s->doc().width(), s->doc().height()));
        return s->doc().active();
    }

    static void send(CanvasWidget* c, QEvent::Type type, QPointF doc)
    {
        const QPointF p = c->fromDoc(doc);
        QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(c, &e);
    }

private slots:
    // L'historique relu garde la place de l'image d'origine dans chaque état
    void compareInStoredHistory()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.imagine"));
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 100, true);
        Session* s = c->session();
        s->setHistoryStored(true);
        s->resizeCanvas(QRect(-10, -20, 220, 140), {255, 255, 255, 255});
        s->turn(img::Turn::FlipHorizontal);
        QVERIFY(w.writeFile(c, path));
        s->setUnsaved(false);
        QVERIFY(w.closeDocumentView(c));
        QVERIFY(w.openFile(path));
        c = w.currentCanvas();
        s = c->session();
        QTRY_VERIFY(!s->loadingHistory());
        QCOMPARE(s->history().count(), 3);
        const auto at = [&](double x, double y) {
            const auto [a, b] = img::Homography{*s->doc().fromOpened}.apply(x, y);
            return QPointF(std::round(a * 100) / 100, std::round(b * 100) / 100);
        };
        // L'original est l'image ouverte : 220 × 140, retournée
        QVERIFY(c->canCompare());
        QCOMPARE(at(20, 30), QPointF(20, 30));
        s->undo();
        QVERIFY(c->canCompare());
        QCOMPARE(at(20, 30), QPointF(200, 30));
        s->undo();
        QVERIFY(c->canCompare());
        QCOMPARE(at(20, 30), QPointF(190, 10));
        s->setUnsaved(false);
    }

    // Onglet : © d'un document protégé, calque avant la couche, Masque sans profondeur en Couleurs indexées, aperçu d'une
    // conversion de profil (PhotoCraft #13821, #6660, #19009)
    void documentTitles()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(60, 40, true);
        Session* s = c->session();
        QTabWidget* tabs = w.findChild<QTabWidget*>();
        const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
        QVERIFY(!title().contains(QChar(0xa9)));
        img::Document::FileInfo info = s->doc().info;
        info.copyrightStatus = 1;
        s->setFileInfo(info);
        QTRY_VERIFY2(title().startsWith(QStringLiteral("© ")), qPrintable(title()));
        QVERIFY(w.windowTitle().startsWith(QStringLiteral("© ")));
        s->undo();
        QTRY_VERIFY(!title().contains(QChar(0xa9)));
        QVERIFY(!w.windowTitle().contains(QChar(0xa9)));

        s->addLayer();
        s->toggleQuickMask();
        QTRY_VERIFY2(title().contains(QStringLiteral("(Calque 1, Masque/8)")), qPrintable(title()));
        s->toggleQuickMask();
        s->setActiveLayer(0);
        s->toggleQuickMask();
        QTRY_VERIFY2(title().contains(QStringLiteral("(Masque/8)")), qPrintable(title()));
        s->toggleQuickMask();

        // Convertir en profil, Aperçu coché : le mode d'avant, suivi d'« Aperçu »
        s->setActiveLayer(1);
        QString during, unticked;
        QTimer::singleShot(400, this, [&] {
            QWidget* box = QApplication::activeModalWidget();
            if (!box) return;
            during = title();
            if (auto* p = box->findChild<QCheckBox*>(QStringLiteral("preview"))) p->setChecked(false);
            unticked = title();
            static_cast<QDialog*>(box)->reject();
        });
        w.command(QStringLiteral("edit.convertToProfile"))->trigger();
        QVERIFY2(during.contains(QStringLiteral("/Aperçu)")), qPrintable(during));
        QVERIFY(during.contains(QStringLiteral("RVB/8")));
        QVERIFY(!unticked.contains(QStringLiteral("Aperçu")));
        QVERIFY(!title().contains(QStringLiteral("Aperçu")));

        img::IndexedOptions o;
        CanvasWidget* index = w.newDocument(20, 20, true);
        QVERIFY(img::convertToIndexed(index->session()->doc(), o, "Index", "Fond"));
        index->session()->commit(QStringLiteral("Couleurs indexées"));
        index->session()->toggleQuickMask();
        QTRY_VERIFY2(title().contains(QStringLiteral("Masque)")), qPrintable(title()));
        index->session()->setUnsaved(false);
        s->setUnsaved(false);
    }

    // Même position : un onglet caché se place dans la taille qu'il aura une fois montré (PhotoCraft #20532)
    void matchLocationOfHiddenTab()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* hidden = w.newDocument(2000, 1500, true);
        QCoreApplication::processEvents();
        CanvasWidget* c = w.newDocument(2000, 1500, true);
        QCoreApplication::processEvents();
        w.resize(900, 640); // l'onglet caché garde l'ancienne taille
        QCoreApplication::processEvents();
        for (CanvasWidget* v : {hidden, c}) v->zoomTo(1, QPointF(v->viewRect().center()));
        c->centerOn({1990, 1490}); // au-delà de ce que la vue permet
        c->keepInEdges();
        const QPointF centre = c->toDoc(QPointF(c->viewRect().center()));
        w.command(QStringLiteral("window.arrange.matchLocation"))->trigger();
        QCOMPARE(hidden->size(), c->size());
        QTabWidget* tabs = w.findChild<QTabWidget*>();
        tabs->setCurrentIndex(0);
        QCoreApplication::processEvents();
        QCOMPARE(w.currentCanvas(), hidden);
        QVERIFY(QLineF(hidden->toDoc(QPointF(hidden->viewRect().center())), centre).length() < 1.5);
        hidden->session()->setUnsaved(false);
        c->session()->setUnsaved(false);
    }

    // Lasso magnétique hors du RVB : un calque de forme n'a pas de pixels, la fusion visible donne les contours (PhotoCraft #11686)
    void magneticFollowsCompositeWithoutPixels()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 80}, {0, 0, 0, 255});
        QVERIFY(img::convertMode(s->doc(), img::ColorMode::Grayscale, false, "Fond"));
        s->commit(QStringLiteral("Niveaux de gris"));
        img::Path p;
        p.subpaths.push_back(img::Subpath{true, {img::Knot::corner(2, 150), img::Knot::corner(8, 150), img::Knot::corner(8, 156)}, img::PathOp::Combine});
        QVERIFY(s->newShapeLayer(p, img::ToolColor{}, QStringLiteral("Forme"), std::nullopt, QStringLiteral("Forme")) >= 0);
        w.setTool(Tool::MagneticLasso);
        c->zoomTo(2, QPointF(c->viewRect().center()));
        c->centerOn({100, 100});
        send(c, QEvent::MouseButtonPress, {30, 84}); // à 4 pixels du bord, qui est à y = 80
        send(c, QEvent::MouseButtonRelease, {30, 84});
        QVERIFY(!c->magneticOutline().empty());
        QVERIFY2(std::abs(c->magneticOutline().front().y() - 80) <= 1.5, qPrintable(QString::number(c->magneticOutline().front().y())));
        QTest::keyClick(c, Qt::Key_Escape);
        s->setUnsaved(false);
    }

    // Un clic droit pendant un contour du Lasso magnétique : pas de menu, le contour reste (PhotoCraft #11689)
    void noMenuOverMagneticOutline()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 200, true);
        w.setTool(Tool::MagneticLasso);
        c->zoomTo(2, QPointF(c->viewRect().center()));
        c->centerOn({100, 100});
        QSignalSpy menu(c, &CanvasWidget::contextMenuRequested);
        c->disconnect(&w);
        const auto rightClick = [&] {
            const QPoint p = c->fromDoc({120, 60}).toPoint();
            QTest::mouseClick(c, Qt::RightButton, Qt::NoModifier, p);
            QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &e);
        };
        rightClick();
        QCOMPARE(menu.count(), 1);
        send(c, QEvent::MouseButtonPress, {30, 84});
        send(c, QEvent::MouseButtonRelease, {30, 84});
        const QPointF start = c->magneticOutline().front();
        rightClick();
        QCOMPARE(menu.count(), 1);
        QVERIFY(!c->magneticOutline().empty());
        QCOMPARE(c->magneticOutline().front(), start);
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(c->magneticOutline().empty());
        rightClick();
        QCOMPARE(menu.count(), 2);
        c->session()->setUnsaved(false);
    }

    // Comptage, clic droit avec plusieurs calques de pixels choisis : ce qui n'agit que sur un seul est grisé (PhotoCraft #12358)
    void countMenuWithSeveralLayers()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        const int a = block(s, {10, 10, 20, 20});
        const int b = block(s, {50, 10, 20, 20});
        w.setTool(Tool::Count);
        const auto on = [&](const char* id) {
            for (const auto& it : w.canvasContextItems({5, 5}))
                if (it.id == QLatin1String(id)) return it.enabled ? 1 : 0;
            return -1;
        };
        for (const char* id : {"layer.layerStyle.blendingOptions", "select.colorRange"}) QCOMPARE(on(id), 1);
        s->setActiveLayer(a);
        s->toggleLayerSelected(b);
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
        for (const char* id : {"layer.layerStyle.blendingOptions", "select.colorRange", "select.loadSelection"}) QCOMPARE(on(id), 0);
        QCOMPARE(on("layer.duplicate"), 1);
        w.setTool(Tool::Type);
        QCOMPARE(on("select.colorRange"), 1);
        s->setUnsaved(false);
    }

    // Plusieurs calques dupliqués : l'état porte le nom d'un seul (PhotoCraft #14611)
    void duplicatesNamedAlike()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(100, 80, true)->session();
        const int a = block(s, {10, 10, 20, 20});
        const int b = block(s, {50, 10, 20, 20});
        s->setActiveLayer(a);
        s->toggleLayerSelected(b);
        QVERIFY(s->duplicateLayer());
        QCOMPARE(s->doc().layerCount(), 5);
        QCOMPARE(s->history().label(s->history().index()), std::string("Dupliquer le calque"));
        s->setUnsaved(false);
    }

    // Barre du Zoom et de la Main : une bulle pour chaque bouton (PhotoCraft #12068)
    void zoomBarTooltips()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.newDocument(100, 80, true);
        for (const Tool tool : {Tool::Zoom, Tool::Hand}) {
            w.setTool(tool);
            QCoreApplication::processEvents();
            int found = 0;
            for (const QPushButton* b : w.findChild<OptionsBar*>()->findChildren<QPushButton*>()) {
                if (!b->isVisible() || (b->text() != QStringLiteral("100 %") && b->text() != QStringLiteral("Adapter à l'écran") && b->text() != QStringLiteral("Remplir l'écran"))) continue;
                QVERIFY(!b->toolTip().isEmpty());
                ++found;
            }
            QCOMPARE(found, 3);
        }
        w.currentSession()->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest420ObjetsB> registered;
#include "test_420_objetsb.moc"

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

    // Suppr, le pointeur sur la liste, supprime la ligne choisie ; ailleurs la touche garde son rôle
    void historyDeleteKey()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(40, 40, true);
        Session* s = c->session();
        s->commit(QStringLiteral("Un"));
        s->commit(QStringLiteral("Deux"));
        auto* history = panel<HistoryPanel>(w, "history");
        QVERIFY(history);
        auto* list = history->findChild<QListWidget*>(QStringLiteral("historyList"));
        QTRY_COMPARE(list->currentRow(), history->stateRow(2));
        const auto over = [&](bool on) {
            if (on) {
                QEnterEvent e({5, 5}, {5, 5}, {5, 5});
                QApplication::sendEvent(list->viewport(), &e);
            } else {
                QEvent e(QEvent::Leave);
                QApplication::sendEvent(list->viewport(), &e);
            }
        };
        c->setFocus();
        over(true);
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(s->history().index(), 1);
        QCOMPARE(s->history().count(), 2);
        // Une saisie garde la touche
        QLineEdit edit(&w);
        edit.setText(QStringLiteral("ab"));
        edit.show();
        edit.setFocus();
        edit.setCursorPosition(0);
        QTest::keyClick(&edit, Qt::Key_Delete);
        QCOMPARE(edit.text(), QStringLiteral("b"));
        QCOMPARE(s->history().count(), 2);
        // Le premier état ne part pas
        c->setFocus();
        over(true);
        QTRY_COMPARE(list->currentRow(), history->stateRow(1)); // la liste se refait après coup
        QTest::keyClick(c, Qt::Key_Backspace);
        QCOMPARE(s->history().count(), 1);
        QTest::keyClick(c, Qt::Key_Delete);
        QCOMPARE(s->history().count(), 1);
        over(false);
        s->addLayer(); // sur l'arrière-plan, Suppr ouvrirait Remplir
        s->doc().layer(1).pixels.fillRect({0, 0, 40, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Trois"));
        s->combineSelection(img::Mask::rect(40, 40, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const int count = s->history().count();
        QTest::keyClick(c, Qt::Key_Delete);
        QVERIFY(s->history().count() >= count);
        s->setUnsaved(false);
    }

    // Clic droit sur un instantané : Renommer ouvre le champ sur sa ligne ; un état n'a pas cette entrée
    void historyRenameRow()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(40, 40, true)->session();
        auto* history = panel<HistoryPanel>(w, "history");
        QVERIFY(history);
        auto* list = history->findChild<QListWidget*>(QStringLiteral("historyList"));
        QVERIFY(s->newSnapshot(QStringLiteral("Avant")) >= 0);
        const int row = s->history().snapshotCount() - 1;
        QTRY_COMPARE(list->item(row)->text(), QStringLiteral("Avant"));
        history->contextChoice_ = 5; // Avancer, Reculer, ---, Nouveau document, Nouvel instantané, Renommer
        emit list->customContextMenuRequested(list->visualItemRect(list->item(row)).center());
        auto* field = list->viewport()->findChild<QLineEdit*>();
        QVERIFY(field);
        field->setText(QStringLiteral("Après"));
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_COMPARE(s->history().snapshotName(row), std::string("Après"));
        s->setUnsaved(false);
    }

    // Champ cliqué de la barre d'options : Maj avance de dix, Alt et Ctrl laissent un champ au dixième ; un geste du pavé tactile qui
    // sort du champ est à la vue jusqu'à sa fin (PhotoCraft #19749, #5473)
    void wheelInClickedField()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        w.setTool(Tool::RectMarquee);
        QDoubleSpinBox* field = nullptr;
        for (auto* f : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>())
            if (f->isVisible() && f->isEnabled() && f->singleStep() < 1) field = f;
        QVERIFY(field);
        field->setFocus();
        field->setValue(0.5);
        const auto wheel = [&](int angle, Qt::KeyboardModifiers mods, Qt::ScrollPhase phase = Qt::NoScrollPhase, QPoint global = {}) {
            const QPointF p(5, 5);
            QWheelEvent e(p, global.isNull() ? field->mapToGlobal(p) : QPointF(global), {}, {0, angle}, Qt::NoButton, mods, phase, false);
            QApplication::sendEvent(field, &e);
        };
        const auto near = [&](double v) { return std::abs(field->value() - v) < 1e-6; };
        wheel(120, Qt::AltModifier);
        wheel(1200, Qt::ControlModifier);
        QVERIFY(near(0.5));
        wheel(120, {});
        QVERIFY(near(0.6));
        wheel(120, Qt::ShiftModifier);
        QVERIFY(near(1.6));
        for (int i = 0; i < 3; ++i) wheel(40, {}); // un cran entier en trois morceaux
        QVERIFY(near(1.7));
        wheel(240, {});
        QVERIFY(near(1.9));
        // Le geste commence sur le champ, puis en sort
        c->zoomTo(8, QRectF(c->viewRect()).center());
        const QPointF at = c->fromDoc({0, 0});
        const QPoint out = c->mapToGlobal(c->rect().center());
        wheel(120, {}, Qt::ScrollBegin);
        const double value = field->value();
        wheel(-120, {}, Qt::ScrollUpdate, out);
        QCOMPARE(field->value(), value);
        QVERIFY(c->fromDoc({0, 0}).y() < at.y());
        wheel(120, {}, Qt::ScrollUpdate); // revenu sur le champ, le geste reste à la vue
        QCOMPARE(field->value(), value);
        wheel(0, {}, Qt::ScrollEnd);
        c->session()->setUnsaved(false);
    }

    // L'ajustement de l'ouverture est refait quand la fenêtre change encore de taille, jusqu'au premier geste (PhotoCraft #24491)
    void openFitFollowsTheWindow()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(4000, 3000, true);
        QTRY_VERIFY(c->width() > 100);
        const double zoom = c->zoom();
        w.resize(1500, 1100);
        QTRY_VERIFY(c->zoom() > zoom);
        // Au palier qui tient (PhotoCraft #17927)
        const double stop = c->zoom();
        c->fitToWindow();
        const double wide = c->zoom();
        QVERIFY(stop <= wide && CanvasWidget::nextZoomStop(stop, true) > wide);
        QTest::keyClick(c, Qt::Key_Shift);
        w.resize(1200, 900);
        QCoreApplication::processEvents();
        QCOMPARE(c->zoom(), wide);
        // Une vue déplacée garde sa place sans autre geste
        CanvasWidget* d = w.newDocument(4000, 3000, true);
        QTRY_VERIFY(d->width() > 100);
        d->zoomTo(1, QRectF(d->viewRect()).center());
        w.resize(1500, 1100);
        QCoreApplication::processEvents();
        QCOMPARE(d->zoom(), 1.0);
        c->session()->setUnsaved(false);
        d->session()->setUnsaved(false);
    }

    // Un clic du milieu ferme l'onglet, l'actif reste ; relâché ailleurs, rien
    void middleClickClosesTab()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* a = w.newDocument(40, 40, true);
        CanvasWidget* b = w.newDocument(50, 50, true);
        a->session()->setUnsaved(false);
        b->session()->setUnsaved(false);
        auto* area = w.findChild<DocumentArea*>();
        QTabBar* bar = area->tabs()->tabBar();
        QCOMPARE(w.currentCanvas(), b);
        QTest::mousePress(bar, Qt::MiddleButton, {}, bar->tabRect(0).center());
        QTest::mouseRelease(bar, Qt::MiddleButton, {}, bar->tabRect(1).center());
        QCOMPARE(area->count(), 2);
        QTest::mouseClick(bar, Qt::MiddleButton, {}, bar->tabRect(0).center());
        QCOMPARE(area->count(), 1);
        QCOMPARE(w.currentCanvas(), b);
    }

    // Le même clic dans un cadre de la mosaïque et dans une fenêtre flottante (PhotoCraft #2570)
    void middleClickClosesTabElsewhere()
    {
        MainWindow w;
        QVERIFY(shown(w));
        std::vector<CanvasWidget*> docs;
        for (int i = 0; i < 4; ++i) {
            docs.push_back(w.newDocument(100 + i, 80, true));
            docs.back()->session()->setUnsaved(false);
        }
        auto* area = w.findChild<DocumentArea*>();
        w.command(QStringLiteral("window.arrange.twoUpVertical"))->trigger();
        QCoreApplication::processEvents();
        QTabWidget* frame = nullptr;
        for (auto* f : area->findChildren<QTabWidget*>(QStringLiteral("documentFrame")))
            if (f->count() > 1) frame = f;
        QVERIFY(frame);
        QPointer<QWidget> gone = frame->widget(0);
        QTest::mouseClick(frame->tabBar(), Qt::MiddleButton, {}, frame->tabBar()->tabRect(0).center());
        QCoreApplication::processEvents();
        QCOMPARE(area->count(), 3);
        QVERIFY(!gone || area->indexOf(gone) < 0);

        std::erase_if(docs, [&](CanvasWidget* c) { return area->indexOf(c) < 0; });
        QCOMPARE(docs.size(), size_t(3));
        w.command(QStringLiteral("window.arrange.consolidateAllToTabs"))->trigger();
        area->tabs()->setCurrentIndex(area->indexOf(docs[1]));
        w.command(QStringLiteral("window.arrange.floatInWindow"))->trigger();
        QCoreApplication::processEvents();
        auto* pane = area->floatingFrame(docs[1])->findChild<QTabWidget*>(QStringLiteral("floatingTabs"));
        QVERIFY(area->gatherInto(docs[1], docs[1]));
        QCoreApplication::processEvents();
        QCOMPARE(pane->count(), 3);
        gone = pane->widget(0);
        QTest::mouseClick(pane->tabBar(), Qt::MiddleButton, {}, pane->tabBar()->tabRect(0).center());
        QCoreApplication::processEvents();
        QCOMPARE(area->count(), 2);
        QCOMPARE(pane->count(), 2);
        QVERIFY(!gone || area->indexOf(gone) < 0);
    }

    // Enregistrer pour le Web se rouvre sur le dernier onglet choisi (PhotoCraft #9174)
    void saveForWebKeepsItsTab()
    {
        QSettings().remove(QStringLiteral("saveForWeb"));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("saveForWeb")); });
        MainWindow w;
        Session* s = w.newDocument(60, 40, true)->session();
        {
            SaveForWebDialog d(&w, s);
            QCOMPARE(d.view(), SaveForWebDialog::TwoUp);
            d.findChild<QTabBar*>(QStringLiteral("webTabs"))->setCurrentIndex(SaveForWebDialog::Optimized);
        }
        {
            SaveForWebDialog d(&w, s);
            QCOMPARE(d.view(), SaveForWebDialog::Optimized);
            d.findChild<QTabBar*>(QStringLiteral("webTabs"))->setCurrentIndex(SaveForWebDialog::Original);
        }
        SaveForWebDialog d(&w, s);
        QCOMPARE(d.view(), SaveForWebDialog::Original);
        s->setUnsaved(false);
    }

    // Sélection d'objet : là où le calque actif est vide, l'aide au survol le dit ; le clic, lui, reste muet (PhotoCraft #6549)
    void objectClickOnEmptyLayer()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 150, true);
        Session* s = c->session();
        s->addLayer();
        w.setTool(Tool::ObjectSelection);
        w.tools().object.finder = true;
        w.tools().object.allLayers = false;
        QSignalSpy said(c, &CanvasWidget::message);
        const auto hint = [&] { return w.statusBar()->currentMessage().startsWith(QStringLiteral("Le calque actif ne contient aucun pixel ici")); };
        const QPoint empty = c->fromDoc({100, 70}).toPoint();
        QTest::mouseMove(c, empty);
        QTRY_VERIFY(hint());
        QTest::mouseClick(c, Qt::LeftButton, {}, empty);
        QTest::qWait(50);
        QCOMPARE(said.count(), 0);
        QVERIFY(!c->findChild<QMessageBox*>(QStringLiteral("objectNotFound")));
        QVERIFY(!s->doc().hasSelection());
        w.tools().object.allLayers = true;
        QTest::mouseMove(c, empty + QPoint(3, 3));
        QTRY_VERIFY(!hint());
        s->setUnsaved(false);
    }
};
static const UiTestsIn<UiTest424ObjetsB> registered;
#include "test_424_objetsb.moc"

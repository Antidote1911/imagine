#include "common.h"

// Règles reprises de PhotoCraft : polices récentes, lignes d'alignement d'une transformation, outils vectoriels sur la grille de
// pixels, pourcentages d'une disposition de repères par plan de travail
class UiTest407ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }
    static void send(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = Qt::NoModifier)
    {
        const QPointF p = c->fromDoc(doc);
        QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }

private slots:
    // Un pourcentage tapé le reste, et chaque plan de travail prend la part de sa propre taille
    void guidePercentPerBoard()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/guideLayout")); });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        MainWindow w;
        const auto unit = qScopeGuard([&w] { w.setRulerUnit(0); });
        w.setRulerUnit(0);
        Session* s = w.newDocument(400, 200, true)->session();
        const int a = s->makeArtboard(QRect(0, 0, 80, 100), QStringLiteral("A"), {});
        const uint64_t first = s->doc().layer(a).uid;
        s->makeArtboard(QRect(200, 0, 140, 60), QStringLiteral("B"), {});
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).uid == first) s->doc().setLayerSelected(i, true);
        const auto open = [&](const std::function<void(QDialog*, QDoubleSpinBox*)>& act) {
            QTimer::singleShot(0, &w, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                act(dlg, dlg->findChild<QDoubleSpinBox*>(QStringLiteral("columnsSize")));
            });
            w.command(QStringLiteral("view.newGuideLayout"))->trigger();
        };
        open([&](QDialog* dlg, QDoubleSpinBox* width) {
            dlg->findChild<QComboBox*>(QStringLiteral("guideTarget"))->setCurrentIndex(1);
            dlg->findChild<QSpinBox*>(QStringLiteral("columnsCount"))->setValue(1);
            dlg->findChild<QCheckBox*>(QStringLiteral("centerColumns"))->setChecked(true);
            auto* edit = width->findChild<QLineEdit*>();
            dlg->activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(dlg));
            edit->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, QStringLiteral("50%"));
            QTest::keyClick(edit, Qt::Key_Tab);
            QCOMPARE(width->suffix(), QStringLiteral(" %"));
            QCOMPARE(QLocale().toDouble(width->cleanText()), 50.0);
        });
        std::vector<double> at;
        for (const img::Guide& g : s->doc().guides) at.push_back(g.position);
        std::ranges::sort(at);
        QCOMPARE(at, (std::vector<double>{20, 60, 235, 305}));
        s->setGuides({}, QStringLiteral("Effacer"));
        open([&](QDialog* dlg, QDoubleSpinBox* width) {
            QCOMPARE(width->suffix(), QStringLiteral(" %"));
            QCOMPARE(QLocale().toDouble(width->cleanText()), 50.0);
            dlg->findChild<QComboBox*>(QStringLiteral("guideTarget"))->setCurrentIndex(0); // la moitié de 400
            QCOMPARE(width->value(), 200.0);
            auto* edit = width->findChild<QLineEdit*>();
            dlg->activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(dlg));
            edit->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, QStringLiteral("60 px"));
            QTest::keyClick(edit, Qt::Key_Tab);
            QCOMPARE(width->suffix(), QStringLiteral(" px"));
        });
        at.clear();
        for (const img::Guide& g : s->doc().guides) at.push_back(g.position);
        std::ranges::sort(at);
        QCOMPARE(at, (std::vector<double>{170, 230}));
    }

    // Le coin des règles : tirer le point zéro, le remettre ; règles, grille et panneau Informations en partent (PhotoCraft
    // #2955, #5728, #19589, #19590)
    void rulerZeroPoint()
    {
        MainWindow w;
        QVERIFY(shown(w));
        const auto unit = qScopeGuard([&w] { w.setRulerUnit(0); });
        w.setRulerUnit(0);
        CanvasWidget* c = w.newDocument(600, 400, true);
        Session* s = c->session();
        auto extras = c->extras();
        extras.rulers = true;
        extras.snap = false;
        c->setExtras(extras);
        w.setTool(Tool::Move);
        c->zoomTo(1, QPointF());
        const auto at = [&](QEvent::Type type, QPointF p, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        const QPointF corner(6, 6);
        using Zero = std::array<double, 2>;
        const int states = s->history().count();
        at(QEvent::MouseButtonPress, corner);
        at(QEvent::MouseMove, c->fromDoc({123, 77}));
        QCOMPARE(c->cursor().shape(), Qt::CrossCursor);
        QCOMPARE(s->doc().rulerZero, (Zero{0, 0})); // un aperçu jusqu'au relâchement
        at(QEvent::MouseButtonRelease, c->fromDoc({123, 77}));
        QVERIFY(std::abs(s->doc().rulerZero[0] - 123) < 0.01 && std::abs(s->doc().rulerZero[1] - 77) < 0.01);
        QCOMPARE(s->history().count(), states);
        QVERIFY(s->isModified());
        // Échap abandonne ; ramené sur le coin, rien ne bouge
        at(QEvent::MouseButtonPress, corner);
        at(QEvent::MouseMove, c->fromDoc({200, 200}));
        QTest::keyClick(c, Qt::Key_Escape);
        at(QEvent::MouseButtonRelease, c->fromDoc({200, 200}));
        at(QEvent::MouseButtonPress, corner);
        at(QEvent::MouseMove, c->fromDoc({200, 200}));
        at(QEvent::MouseMove, corner);
        at(QEvent::MouseButtonRelease, corner);
        QVERIFY(std::abs(s->doc().rulerZero[0] - 123) < 0.01);
        // Maj : les graduations comptées depuis lui, pour un repère comme pour le point zéro
        s->setRulerZero({123, 77});
        at(QEvent::MouseButtonPress, {6, 200});
        at(QEvent::MouseMove, c->fromDoc({150, 200}), Qt::ShiftModifier);
        auto* x = w.findChild<InfoPanel*>()->findChild<QLabel*>(QStringLiteral("infoX"));
        auto* y = w.findChild<InfoPanel*>()->findChild<QLabel*>(QStringLiteral("infoY"));
        QVERIFY(x && y);
        const double guide = c->draggedGuide()->position;
        QVERIFY(guide != 150 && std::abs(std::remainder(guide - 123, 5)) < 1e-6);
        QTRY_COMPARE(x->text(), QString::number(std::llround(guide - 123)));
        QVERIFY(!y->text().contains(QRegularExpression(QStringLiteral("[0-9]"))));
        at(QEvent::MouseButtonRelease, c->fromDoc({150, 200}), Qt::ShiftModifier);
        QCOMPARE(s->doc().guides.back().position, guide);
        QTest::qWait(40);
        at(QEvent::MouseMove, c->fromDoc({173.5, 87.5}));
        QTRY_COMPARE(x->text(), QStringLiteral("50"));
        QCOMPARE(y->text(), QStringLiteral("10"));
        // Hors de l'historique : une annulation le laisse
        s->undo();
        QCOMPARE(s->doc().rulerZero, (Zero{123, 77}));
        // Le magnétisme de la grille le suit
        extras.snap = extras.grid = extras.snapGrid = true;
        c->setExtras(extras);
        const double step = extras.prefs.gridPixels(600, s->doc().resolution) / std::max(1, extras.prefs.subdivisions);
        at(QEvent::MouseButtonPress, {6, 200});
        at(QEvent::MouseMove, c->fromDoc({124 + step, 200}));
        QVERIFY(std::abs(c->draggedGuide()->position - 123 - step) < 1e-6);
        at(QEvent::MouseButtonRelease, {6, 200}); // rendu à la règle
        // Un clic droit sur le coin n'ouvre rien ; sur une règle, le menu des unités
        QSignalSpy menu(c, &CanvasWidget::rulerMenuRequested);
        c->disconnect(&w);
        for (const QPoint p : {QPoint(6, 6), QPoint(200, 6)}) {
            QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &e);
        }
        QCOMPARE(menu.count(), 1);
        // Double-clic sur le coin
        at(QEvent::MouseButtonDblClick, corner);
        QCOMPARE(s->doc().rulerZero, (Zero{0, 0}));
    }

    // La molette hors de l'image garde l'image en vue (PhotoCraft #3720)
    void wheelZoomOverThePasteboard()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(3000, 2000, true);
        c->zoomTo(0.2, QRectF(c->rect()).center());
        c->zoomTo(0.6, c->fromDoc({0, 0})); // plus grande que la vue, qui sinon la centre
        const QPointF p = c->fromDoc({0, 0}) - QPointF(30, 25), hold = c->fromDoc({0, 0});
        const auto wheel = [&](QPointF at, Qt::KeyboardModifiers mods) {
            QWheelEvent e(at, c->mapToGlobal(at), {}, QPoint(0, 120), Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QApplication::sendEvent(c, &e);
        };
        const double zoom = c->zoom();
        for (int i = 0; i < 12; ++i) wheel(p, Qt::AltModifier);
        for (int i = 0; i < 3; ++i) wheel(p, Qt::AltModifier | Qt::ShiftModifier);
        QVERIFY(c->zoom() > zoom * 5);
        const QPointF now = c->fromDoc({0, 0});
        QVERIFY2(QLineF(now, hold).length() < 0.01, qPrintable(QStringLiteral("%1 %2, %3 %4, %5").arg(now.x()).arg(now.y()).arg(hold.x()).arg(hold.y()).arg(c->zoom())));
        // Sur l'image, le point sous le pointeur reste l'ancre
        const QPointF on = hold + QPointF(40, 40), doc = c->toDoc(on);
        wheel(on, Qt::AltModifier);
        QVERIFY(QLineF(c->fromDoc(doc), on).length() < 0.01);
    }

    // Une ligne de l'historique tirée sur la corbeille (PhotoCraft #5324)
    void historyRowsToTrash()
    {
        QVERIFY(!Session::historyOption(Session::HistoryOption::NonLinear));
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(60, 40, true)->session();
        HistoryPanel own;
        HistoryPanel* panel = &own;
        panel->setSession(s);
        panel->resize(260, 500);
        panel->show();
        QVERIFY(QTest::qWaitForWindowExposed(panel));
        for (int i = 0; i < 3; ++i) s->addLayer();
        s->newSnapshot(QStringLiteral("Essai"));
        QCoreApplication::processEvents();
        auto* list = panel->findChild<QListWidget*>(QStringLiteral("historyList"));
        auto* trash = panel->findChild<QToolButton*>(QStringLiteral("historyDelete"));
        const auto drag = [&](int row, bool there) {
            const QPoint from = list->visualItemRect(list->item(row)).center();
            const QPoint to = there ? list->viewport()->mapFromGlobal(trash->mapToGlobal(trash->rect().center())) : from + QPoint(0, 60);
            QTest::mousePress(list->viewport(), Qt::LeftButton, {}, from);
            QMouseEvent move(QEvent::MouseMove, to, list->viewport()->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(list->viewport(), &move);
            QTest::mouseRelease(list->viewport(), Qt::LeftButton, {}, to);
            QCoreApplication::processEvents();
        };
        const int states = s->history().count(), shots = s->history().snapshotCount();
        drag(panel->stateRow(2), false); // lâchée ailleurs : ni choisie ni supprimée
        QCOMPARE(s->history().index(), states - 1);
        drag(panel->snapshotRow(shots - 1), true);
        QCOMPARE(s->history().snapshotCount(), shots - 1);
        QCOMPARE(s->history().count(), states);
        drag(panel->stateRow(0), true); // le plus ancien reste
        QVERIFY(s->history().count() == states);
        s->jumpTo(states - 1);
        QCoreApplication::processEvents();
        drag(panel->stateRow(2), true); // lui et ce qui le suit
        QCOMPARE(s->history().count(), 2);
        QCOMPARE(s->history().index(), 1);
        // Un simple clic choisit toujours
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(panel->stateRow(0))).center());
        QCOMPARE(s->history().index(), 0);
    }

    // Recadrage de perspective, un cadre tiré : Maj un carré, Alt depuis le centre, sans surface aucun (PhotoCraft #7061)
    void perspectiveCropDrawnBox()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        w.setTool(Tool::PerspectiveCrop);
        const auto drag = [&](QPointF to, Qt::KeyboardModifiers mods) {
            send(c, QEvent::MouseButtonPress, {150, 120}, mods);
            send(c, QEvent::MouseMove, to, mods);
            send(c, QEvent::MouseButtonRelease, to, mods);
        };
        const auto box = [&](double x0, double y0, double x1, double y1) {
            const auto& q = c->perspectiveQuad();
            return q && std::abs((*q)[0][0] - x0) + std::abs((*q)[0][1] - y0) + std::abs((*q)[2][0] - x1) + std::abs((*q)[2][1] - y1) < 0.01;
        };
        drag({150, 200}, {});
        QVERIFY(!c->perspectiveQuad());
        // Le glisser sans surface n'a pas posé de coin : il en faut encore quatre
        for (const QPointF p : {QPointF(20, 20), QPointF(120, 20), QPointF(120, 90)}) {
            send(c, QEvent::MouseButtonPress, p);
            send(c, QEvent::MouseButtonRelease, p);
        }
        QVERIFY(!c->perspectiveQuad());
        QTest::keyClick(c, Qt::Key_Escape);
        drag({200, 150}, {});
        QVERIFY(box(150, 120, 200, 150));
        QTest::keyClick(c, Qt::Key_Escape);
        drag({200, 150}, Qt::ShiftModifier);
        QVERIFY(box(150, 120, 200, 170));
        QTest::keyClick(c, Qt::Key_Escape);
        drag({200, 150}, Qt::AltModifier);
        QVERIFY(box(100, 90, 200, 150));
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(!c->perspectiveQuad());
    }

    // Un autre document devient actif : le recadrage de perspective et le lasso commencés s'en vont (PhotoCraft #7130, #5015)
    void draftsStayWithTheirDocument()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* a = w.newDocument(300, 200, true);
        CanvasWidget* b = w.newDocument(300, 200, true);
        const auto show = [&](CanvasWidget* c) { w.documentArea()->tabs()->setCurrentIndex(c == a ? 0 : 1); };
        const auto click = [&](CanvasWidget* c, QPointF p) {
            send(c, QEvent::MouseButtonPress, p);
            send(c, QEvent::MouseButtonRelease, p);
        };
        for (const bool drawn : {true, false}) {
            show(a);
            QCOMPARE(w.currentCanvas(), a);
            w.setTool(Tool::PerspectiveCrop);
            if (drawn) {
                send(a, QEvent::MouseButtonPress, {40, 40});
                send(a, QEvent::MouseMove, {120, 100});
                send(a, QEvent::MouseButtonRelease, {120, 100});
            } else {
                click(a, {40, 40});
            }
            QVERIFY(a->hasDraft());
            show(b);
            QVERIFY(!a->hasDraft());
        }
        show(a);
        w.setTool(Tool::PolygonLasso);
        for (const QPointF p : {QPointF(40, 40), QPointF(140, 50), QPointF(90, 120)}) click(a, p);
        QVERIFY(a->hasDraft());
        show(b);
        QVERIFY(!a->hasDraft());
        QVERIFY(!a->session()->doc().hasSelection() && !b->session()->doc().hasSelection());
    }
};

static const UiTestsIn<UiTest407ObjetsB> registered;

#include "test_407_objetsb.moc"

#include "common.h"

#include "../../src/ui/propertiespanel.h"

// Roue dentée de l'Ellipse, menu des Niveaux, taille des glyphes et champs repris de PhotoCraft, lot 464
class UiTest464Calques : public UiTests {
    Q_OBJECT

    static CanvasWidget* opened(MainWindow& w, int width, int height)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        c->zoomTo(1, QRectF(c->rect()).center());
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        return c;
    }
    // Un glisser, les touches enfoncées après son début
    static void drag(CanvasWidget* c, QPointF from, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
        const auto move = [&](QPointF p) {
            QMouseEvent e(QEvent::MouseMove, QPointF(at(p)), c->mapToGlobal(QPointF(at(p))), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        QTest::mousePress(c, Qt::LeftButton, {}, at(from));
        move((from + to) / 2);
        move(to);
        QTest::mouseRelease(c, Qt::LeftButton, mods, at(to));
    }

private slots:
    // Roue dentée de l'Ellipse : cercle, taille fixe, proportions et centre, à part de celle du Rectangle ; Créer une ellipse suit À
    // partir du centre et l'allume (PhotoCraft #13233)
    void ellipseGear()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 300, 200);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::EllipseShape);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        const auto drawn = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            const int before = s->history().index();
            drag(c, a, b, mods);
            if (s->history().index() == before) return QRectF();
            const auto r = *s->doc().activeLayer()->vmask->path.controlBounds();
            s->undo();
            return QRectF(QPointF(r[0], r[1]), QPointF(r[2], r[3]));
        };
        const auto radio = [&](const char* name) { return w.findChild<QAbstractButton*>(QLatin1String(name)); };
        const auto field = [&](const char* name) { return w.findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto& gear = w.tools().shape.ellipse;
        QCOMPARE(radio("ellipseSquare")->text(), QStringLiteral("Cercle (tracé du diamètre ou du rayon)"));
        radio("ellipseSquare")->click();
        QCOMPARE(gear.constraint, ToolState::ShapeGear::Square);
        QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 10, 10));
        QCOMPARE(drawn({40, 30}, {60, 40}, Qt::ShiftModifier), QRectF(40, 30, 20, 10)); // Maj l'enlève
        radio("ellipseFixed")->click();
        field("ellipseFixedWidth")->setValue(12);
        field("ellipseFixedHeight")->setValue(6);
        QCOMPARE(drawn({60, 40}, {90, 80}), QRectF(90, 80, 12, 6)); // posée sous le pointeur, comme le Rectangle
        radio("ellipseRatio")->click();
        field("ellipseRatioWidth")->setValue(2);
        QCOMPARE(drawn({40, 30}, {60, 50}), QRectF(40, 30, 20, 10));
        // L'outil prédéfini garde la roue dentée ; Réinitialiser l'outil ne touche que la sienne
        const QVariantMap kept = captureToolOptions(w.tools(), Tool::EllipseShape);
        QCOMPARE(w.tools().shape.constraint, ToolState::ShapeGear::Unconstrained);
        w.tools().shape.constraint = ToolState::ShapeGear::Square;
        resetTool(w.tools(), Tool::EllipseShape);
        QVERIFY(gear.constraint == ToolState::ShapeGear::Unconstrained && gear.ratioWidth == 1);
        QCOMPARE(w.tools().shape.constraint, ToolState::ShapeGear::Square);
        QCOMPARE(drawn({40, 30}, {60, 40}), QRectF(40, 30, 20, 10)); // le carré du Rectangle ne la contraint pas
        QVERIFY(applyToolOptions(w.tools(), Tool::EllipseShape, kept).isEmpty());
        QVERIFY(gear.constraint == ToolState::ShapeGear::Proportional && gear.ratioWidth == 2 && gear.fixedWidth == 12 && gear.fixedHeight == 6);
        resetTool(w.tools(), Tool::EllipseShape);
        resetTool(w.tools(), Tool::Rectangle);
        // Créer une ellipse
        const auto create = [&](bool expected, bool checked, bool accept) {
            QTimer::singleShot(0, this, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([=] { accept ? dlg->accept() : dlg->reject(); });
                auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("fromCenter"));
                QCOMPARE(box->isChecked(), expected);
                box->setChecked(checked);
                // Tab va de Largeur à Hauteur (PhotoCraft #33980)
                auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeWidth"));
                QVERIFY(QTest::qWaitForWindowActive(dlg));
                width->setFocus();
                QTest::keyClick(width, Qt::Key_Tab);
                QTRY_VERIFY(dlg->findChild<QDoubleSpinBox*>(QStringLiteral("shapeHeight"))->hasFocus());
            });
            emit c->shapeDialogRequested(QPointF(100, 100));
        };
        create(false, true, false);
        QVERIFY(!gear.fromCenter);
        create(false, true, true);
        QVERIFY(gear.fromCenter && !w.tools().shape.fromCenter);
        create(true, false, true); // décochée, elle ne sert que cette fois
        QVERIFY(gear.fromCenter);
        s->setActiveLayer(0);
        QCOMPARE(drawn({40, 30}, {50, 35}), QRectF(30, 25, 20, 10));
        QCOMPARE(drawn({40, 30}, {50, 35}, Qt::AltModifier), QRectF(40, 30, 10, 5));
        s->setUnsaved(false);
    }

    // Conversion de point : la barre d'espace déplace le point avec les tangentes qu'on tire (PhotoCraft #33082)
    void convertPointSpace()
    {
        MainWindow w;
        CanvasWidget* c = opened(w, 400, 400);
        QVERIFY(c);
        Session* s = c->session();
        img::Subpath square;
        square.closed = true;
        square.knots = {img::Knot::corner(100, 100), img::Knot::corner(300, 100), img::Knot::corner(300, 300), img::Knot::corner(100, 300)};
        s->newPath(QStringLiteral("T"));
        s->pathAt(0)->subpaths = {square};
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(0);
        w.setTool(Tool::ConvertPoint);
        const int before = s->history().index();
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto near = [](img::PathPoint p, double x, double y) { return std::hypot(p.x - x, p.y - y) <= 1.0; };
        QTest::mousePress(c, Qt::LeftButton, {}, at(300, 100));
        QTest::mouseMove(c, at(340, 100));
        QTest::keyPress(c, Qt::Key_Space);
        QTest::mouseMove(c, at(340, 140));
        QTest::keyRelease(c, Qt::Key_Space);
        QTest::mouseMove(c, at(350, 140));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(350, 140));
        const img::Knot& k = s->paths()[0].path.subpaths[0].knots[1];
        QVERIFY2(near(k.anchor, 300, 140) && near(k.out, 350, 140) && near(k.in, 250, 140),
                 qPrintable(QStringLiteral("%1,%2 %3,%4 %5,%6").arg(k.anchor.x).arg(k.anchor.y).arg(k.out.x).arg(k.out.y).arg(k.in.x).arg(k.in.y)));
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QVERIFY(near(s->paths()[0].path.subpaths[0].knots[1].anchor, 300, 100));
        s->setUnsaved(false);
    }

    // Créer un tracé consomme la sélection dans la même étape (PhotoCraft #31561)
    void workPathTakesSelection()
    {
        MainWindow w;
        Session* s = w.newDocument(200, 200, true)->session();
        s->combineSelection(img::Mask::rect(200, 200, {20, 20, 60, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const int before = s->history().index();
        QSignalSpy changed(s, &Session::selectionChanged);
        QVERIFY(s->workPathFromSelection(1));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), QStringLiteral("Créer un tracé"));
        QVERIFY(!s->doc().hasSelection() && changed.count() > 0);
        QCOMPARE(s->paths().size(), size_t(1));
        QVERIFY(!s->workPathFromSelection(1)); // plus rien à tracer
        s->undo();
        QVERIFY(s->doc().hasSelection() && s->doc().selection().at(50, 50) == 255 && s->paths().empty());
        s->redo();
        QVERIFY(!s->doc().hasSelection() && s->paths().size() == 1);
        s->reselect();
        QVERIFY(s->doc().hasSelection() && s->doc().selection().at(50, 50) == 255);
        s->setUnsaved(false);
    }







};
static const UiTestsIn<UiTest464Calques> registered;

#include "test_464_calques.moc"

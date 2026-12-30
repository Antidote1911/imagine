#include "common.h"

#include "mainwindow_p.h"

// Contracter hors de l'image et aide de l'échelle basée sur le contenu, lot 493
class UiTest493ObjetsB : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Aux limites de la zone de travail, Contracter part du vrai contour, même hors de l'image : là où il la traverse, il n'y a pas
    // de bord. Case décochée, rien ne change ; ce qui dépasse encore suit la sélection (PhotoCraft #26970)
    void contractFollowsOutlineBeyondCanvas()
    {
        const auto polygon = [](QRect r) { return img::Mask::rect(r.width(), r.height(), {0, 0, r.width(), r.height()}); };
        const QRect image(0, 0, 400, 300);
        for (const QRect bounds : {QRect(300, -30, 80, 70), QRect(300, 260, 80, 70), QRect(-30, 100, 70, 80), QRect(360, 100, 70, 80)}) {
            for (const bool checked : {false, true}) {
                Session s(img::Document(400, 300), QStringLiteral("Nouveau"));
                const QRect in = bounds.intersected(image);
                s.combineSelection(img::Mask::rect(400, 300, {in.x(), in.y(), in.width(), in.height()}), img::Mask::Op::Replace, QStringLiteral("Lasso polygonal"), polygon(bounds), bounds.topLeft());
                s.modifySelection(Session::Modify::Contract, 10, checked);
                const auto got = [&] {
                    const img::Rect b = s.doc().selection().bounds();
                    return QRect(b.x, b.y, b.w, b.h);
                };
                const QRect left = bounds.adjusted(10, 10, -10, -10);
                QCOMPARE(got(), left.intersected(image));
                if (!checked) continue;
                // Une seconde fois : le contour retenu a suivi
                s.modifySelection(Session::Modify::Contract, 5, true);
                QCOMPARE(got(), left.adjusted(5, 5, -5, -5).intersected(image));
                // Ramenée dans l'image, elle montre ce qui dépassait
                const QPoint by = QPoint(150, 120) - left.topLeft();
                s.moveOutlineTo(s.doc().selection(), by.x(), by.y(), false);
                QCOMPARE(got(), left.adjusted(5, 5, -5, -5).translated(by));
            }
        }
        // Un contour plus grand que l'image ne passe pas à « Tout sélectionner », égal dans l'image
        Session s(img::Document(400, 300), QStringLiteral("Nouveau"));
        s.combineSelection(img::Mask::all(400, 300), img::Mask::Op::Replace, QStringLiteral("Lasso polygonal"), polygon({-50, -50, 500, 400}), {-50, -50});
        s.modifySelection(Session::Modify::Contract, 10, true);
        QCOMPARE(s.doc().selection().bounds(), (img::Rect{0, 0, 400, 300}));
        s.selectAll();
        s.modifySelection(Session::Modify::Contract, 10, true);
        QCOMPARE(s.doc().selection().bounds(), (img::Rect{10, 10, 380, 280}));
    }

    // Échelle basée sur le contenu : « Faites glisser pour déplacer la boîte » là où un glisser la déplace, l'aide de l'outil sur
    // une poignée, le point de référence, avec Alt et pendant un glisser, la validation ailleurs (PhotoCraft #30956)
    void contentAwareScaleHints()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({100, 100, 160, 120}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.setTool(Tool::SelectionBrush);
        w.tools().showReferencePoint = true;
        const QString bar = QStringLiteral("\nLa barre d’espace donne accès aux outils de navigation."),
                      off = QStringLiteral("Entrée valide la transformation ; Échap l’annule.") + bar,
                      inside = QStringLiteral("Faites glisser pour déplacer la boîte. ") + off;
        const QString tool = c->infoHint();
        QVERIFY(tool.contains(QStringLiteral("Pinceau de sélection")));
        QStringList told; // tout ce qui est annoncé en chemin
        const auto note = [&] {
            if (const QString t = c->infoHint(); told.isEmpty() || told.last() != t) told << t;
        };
        connect(c, &CanvasWidget::infoHintChanged, &w, note);
        connect(c, &CanvasWidget::transformChanged, &w, note);
        const auto send = [&](QEvent::Type type, QPointF at, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc(at);
            const bool down = c->property("held").toBool() ? type != QEvent::MouseButtonRelease : type == QEvent::MouseButtonPress;
            c->setProperty("held", down);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, down ? Qt::LeftButton : Qt::NoButton, mods);
            told.clear();
            QApplication::sendEvent(c, &e);
        };
        const auto key = [&](QEvent::Type type, int k, Qt::KeyboardModifiers mods) {
            QKeyEvent e(type, k, mods);
            told.clear();
            QApplication::sendEvent(c, &e);
        };
        const QPointF body(130, 130), out(300, 250), corner(258, 218), side(258, 160), centre(180, 160);
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(c->isTransforming());
        const QPointF entry = c->fromDoc(out);
        QEnterEvent enter(entry, entry, c->mapToGlobal(entry));
        QApplication::sendEvent(c, &enter);
        send(QEvent::MouseMove, out);
        QCOMPARE(c->infoHint(), off);
        send(QEvent::MouseMove, body);
        QCOMPARE(c->infoHint(), inside);
        for (const QPointF at : {corner, side, centre}) {
            send(QEvent::MouseMove, at);
            QCOMPARE(c->infoHint(), tool);
            send(QEvent::MouseButtonPress, at);
            QCOMPARE(c->infoHint(), tool);
            send(QEvent::MouseButtonRelease, at);
            QCOMPARE(told, QStringList(tool));
        }
        // Un appui sans mouvement garde l'aide ; Alt, au même endroit, poserait le point de référence
        send(QEvent::MouseMove, body);
        send(QEvent::MouseButtonPress, body);
        QCOMPARE(c->infoHint(), inside);
        send(QEvent::MouseButtonRelease, body);
        QCOMPARE(told, QStringList(inside));
        key(QEvent::KeyPress, Qt::Key_Alt, Qt::AltModifier);
        QCOMPARE(c->infoHint(), tool);
        key(QEvent::KeyRelease, Qt::Key_Alt, Qt::NoModifier);
        QCOMPARE(c->infoHint(), inside);
        // Un déplacement : l'aide de l'outil, puis celle de la boîte au relâchement, sans passer par une autre
        send(QEvent::MouseButtonPress, body);
        send(QEvent::MouseMove, body + QPointF(6, 9));
        QCOMPARE(c->infoHint(), tool);
        send(QEvent::MouseButtonRelease, body + QPointF(6, 9));
        QCOMPARE(c->infoHint(), inside);
        QVERIFY(!told.contains(off));
        // Échap pendant un déplacement : de même, la boîte revient où elle était et reste ouverte
        const QPointF placed = w.tools().transform.pivot();
        send(QEvent::MouseButtonPress, body);
        send(QEvent::MouseMove, body + QPointF(6, 9));
        key(QEvent::KeyPress, Qt::Key_Escape, {});
        key(QEvent::KeyRelease, Qt::Key_Escape, {});
        QVERIFY(c->isTransforming());
        QCOMPARE(w.tools().transform.pivot(), placed);
        QCOMPARE(c->infoHint(), inside);
        send(QEvent::MouseButtonRelease, body + QPointF(6, 9));
        QCOMPARE(told, QStringList(inside));
        QCOMPARE(w.tools().transform.pivot(), placed);
        // Hors de la vue, ou la boîte fermée
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(c, &leave);
        QCOMPARE(c->infoHint(), off);
        key(QEvent::KeyPress, Qt::Key_Escape, {});
        QVERIFY(!c->isTransforming());
        QCOMPARE(c->infoHint(), tool);
    }

    // Échap, bouton tenu, rend la boîte ou la grille telle qu'à l'appui ; un second Échap annule la transformation
    void escapeEndsBoxDrag()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({100, 100, 160, 120}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        const int state = s->history().index();
        const auto at = [&](double x, double y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to) {
            QTest::mousePress(c, Qt::LeftButton, {}, from);
            QMouseEvent move(QEvent::MouseMove, to, c->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(c, &move);
        };
        for (const char* id : {"edit.freeTransform", "edit.transform.warp"}) {
            w.command(QLatin1String(id))->trigger();
            QVERIFY(c->isTransforming());
            for (const auto& [from, to] : {std::pair(at(260, 220), at(300, 260)), std::pair(at(130, 130), at(150, 170))}) {
                const TransformState before = w.tools().transform;
                const auto same = [&] {
                    const TransformState& t = w.tools().transform;
                    return t.map(QPointF(100, 100)) == before.map(QPointF(100, 100)) && t.map(QPointF(260, 220)) == before.map(QPointF(260, 220)) &&
                           (!t.warp || !t.warp->mesh || t.warp->mesh->points == before.warp->mesh->points);
                };
                drag(from, to);
                QVERIFY(!same());
                QTest::keyClick(c, Qt::Key_Escape);
                QVERIFY(c->isTransforming());
                QVERIFY(same());
                QTest::mouseRelease(c, Qt::LeftButton, {}, to);
                QVERIFY(c->isTransforming() && same());
            }
            QTest::keyClick(c, Qt::Key_Escape);
            QVERIFY(!c->isTransforming());
        }
        QCOMPARE(s->history().index(), state);
    }
};

static const UiTestsIn<UiTest493ObjetsB> registered;
#include "test_493_objetsb.moc"

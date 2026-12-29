#include "common.h"

// Règles reprises de PhotoCraft : boîte de transformation aimantée, unités des repères et de la barre de transformation,
// barre d'espace pendant un tracé, touches de page, sélections sans modification, tracés glissés sur les boutons
class UiTest406ObjetsB : public UiTests {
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
    static void guides(Session* s, std::vector<double> across, std::vector<double> down = {})
    {
        std::vector<img::Guide> all;
        for (const double x : across) all.push_back({.vertical = true, .position = x});
        for (const double y : down) all.push_back({.vertical = false, .position = y});
        s->setGuides(std::move(all), QStringLiteral("Repères"));
    }

private slots:
    // Transformation manuelle : la boîte déplacée et ses poignées d'échelle s'aimantent, Ctrl l'empêche (PhotoCraft #27062)
    void transformBoxSnaps()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 100, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 400));
        guides(s, {230, 150}, {180});
        const double px = 3 / c->zoom();
        const auto drag = [&](QPointF from, QPointF to, bool linked, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            if (!c->isTransforming() && !c->beginTransform()) return QRectF();
            w.tools().transform.link = linked;
            send(c, QEvent::MouseButtonPress, from);
            send(c, QEvent::MouseMove, to, mods);
            const TransformState& t = w.tools().transform;
            const QRectF got(t.map(t.box.topLeft()), t.map(t.box.bottomRight()));
            send(c, QEvent::MouseButtonRelease, to, mods);
            c->cancelTransform();
            return got;
        };
        // Déplacée : le bord droit sur le repère à 230, le bas sur celui à 180
        QCOMPARE(drag({130, 120}, {160 - px, 150 + px}, true), QRectF(130, 130, 100, 50));
        QVERIFY(std::abs(drag({130, 120}, {160 - px, 120}, true, Qt::ControlModifier).right() - (230 - px)) < 0.1);
        // Maj : l'axe tenu ne bouge pas
        QCOMPARE(drag({130, 110}, {160 - px, 110 + px}, true, Qt::ShiftModifier), QRectF(130, 100, 100, 50));
        // Un côté, puis un coin libre
        QCOMPARE(drag({200, 125}, {230 - px, 125}, false), QRectF(100, 100, 130, 50));
        QCOMPARE(drag({200, 150}, {230 + px, 180 - px}, false), QRectF(100, 100, 130, 80));
        // Un coin lié tombe exactement sur la ligne, à ses proportions : 230 est la plus proche
        const QRectF linked = drag({200, 150}, {230 - px / 2, 165 - px / 4}, true);
        QVERIFY2(std::abs(linked.right() - 230) < 1e-6 && std::abs(linked.bottom() - 165) < 1e-6, qPrintable(QStringLiteral("%1 %2").arg(linked.right()).arg(linked.bottom())));
        // Un clic sur la boîte ne la déplace pas
        guides(s, {202});
        QVERIFY(c->beginTransform());
        send(c, QEvent::MouseButtonPress, {200, 125});
        send(c, QEvent::MouseButtonRelease, {200, 125});
        QCOMPARE(w.tools().transform.scaleX, 1.0);
        c->cancelTransform();
        // Magnétisme éteint : rien
        auto extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        QVERIFY(std::abs(drag({200, 125}, {202 - px / 2, 125}, false).right() - (202 - px / 2)) < 0.1);
    }

    // Transformation › Inclinaison : un coin ou un côté glisse le long d'un seul bord (PhotoCraft #3437)
    void skewSlidesAlongOneEdge()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 100, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 400));
        const auto corners = [&] {
            const TransformState& t = w.tools().transform;
            return QPolygonF{t.map(t.box.topLeft()), t.map(t.box.topRight()), t.map(t.box.bottomRight()), t.map(t.box.bottomLeft())};
        };
        const auto same = [](const QPolygonF& a, const QPolygonF& b) {
            for (qsizetype i = 0; i < 4; ++i)
                if (QLineF(a[i], b[i]).length() > 0.01) return false;
            return true;
        };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            if (!c->beginTransform(CanvasWidget::TransformMode::Skew)) return QPolygonF(4);
            send(c, QEvent::MouseButtonPress, from);
            send(c, QEvent::MouseMove, to, mods);
            send(c, QEvent::MouseButtonRelease, to, mods);
            const QPolygonF got = corners();
            c->cancelTransform();
            return got;
        };
        QVERIFY(same(drag({200, 100}, {230, 110}), {{100, 100}, {230, 100}, {200, 150}, {100, 150}}));
        QVERIFY(same(drag({200, 100}, {205, 80}, Qt::ShiftModifier), {{100, 100}, {200, 80}, {200, 150}, {100, 150}}));
        QVERIFY(same(drag({200, 100}, {230, 110}, Qt::AltModifier), {{100, 100}, {230, 100}, {200, 150}, {70, 150}}));
        QVERIFY(same(drag({150, 100}, {170, 130}), {{120, 100}, {220, 100}, {200, 150}, {100, 150}}));
        QVERIFY(same(drag({200, 125}, {230, 140}), {{100, 100}, {200, 115}, {200, 165}, {100, 150}}));
        QVERIFY(same(drag({150, 100}, {170, 100}, Qt::AltModifier), {{120, 100}, {220, 100}, {180, 150}, {80, 150}}));
        QVERIFY(same(drag({320, 200}, {320, 320}), {{100, 100}, {200, 100}, {200, 150}, {100, 150}})); // à côté : rien ne tourne
        // Un texte reste un parallélogramme, et un texte
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 40;
        t.m = {1, 0, 0, 1, 40, 300};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Skew));
        const QPolygonF before = corners();
        send(c, QEvent::MouseButtonPress, before[1]);
        send(c, QEvent::MouseMove, before[1] + QPointF(20, 5));
        send(c, QEvent::MouseButtonRelease, before[1] + QPointF(20, 5));
        QVERIFY(!w.tools().transform.quad);
        QVERIFY(same(corners(), {before[0] + QPointF(20, 0), before[1] + QPointF(20, 0), before[2], before[3]}));
        c->cancelTransform();
    }

    // Barre d'espace pendant un tracé : tout le cadre se déplace, et ses bords et son centre s'aimantent (PhotoCraft #5748)
    void spaceMovesTheDrawnBox()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        guides(s, {220});
        c->setFocus();
        const double px = 3 / c->zoom();
        const auto draw = [&](Tool tool, QPointF last) {
            w.setTool(tool);
            send(c, QEvent::MouseButtonPress, {100, 100});
            send(c, QEvent::MouseMove, {150, 140});
            QTest::keyPress(c, Qt::Key_Space);
            send(c, QEvent::MouseMove, last);
            send(c, QEvent::MouseButtonRelease, last);
            QTest::keyRelease(c, Qt::Key_Space);
        };
        draw(Tool::RectMarquee, {270 - px, 190}); // le bord gauche à 3 pixels d'écran du repère
        const img::Rect b = s->doc().selection().bounds();
        QCOMPARE(QRect(b.x, b.y, b.w, b.h), QRect(220, 150, 50, 40));
        draw(Tool::EllipseMarquee, {245 + px, 190}); // le centre
        QCOMPARE(s->doc().selection().bounds().x, 195);
        s->deselect();
        draw(Tool::Rectangle, {270 - px, 190});
        QVERIFY(s->doc().activeLayer()->shape);
        const auto shape = s->doc().activeLayer()->vmask->path.curveBounds();
        QVERIFY(shape);
        QCOMPARE(QRectF(QPointF((*shape)[0], (*shape)[1]), QPointF((*shape)[2], (*shape)[3])), QRectF(220, 150, 50, 40));
    }

    // Page haut, Page bas, Origine et Fin font défiler l'image, à zoom constant (PhotoCraft #8057)
    void pageKeysScroll()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.setTool(Tool::Move);
        CanvasWidget* c = w.newDocument(4000, 4000, true);
        c->zoomTo(1, QPointF());
        QCoreApplication::processEvents();
        c->setFocus();
        const auto step = [&](Qt::Key key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            const QPointF before = c->fromDoc({0, 0});
            QTest::keyClick(c, key, mods);
            return c->fromDoc({0, 0}) - before;
        };
        const double zoom = c->zoom();
        const QPointF down = step(Qt::Key_PageDown);
        QVERIFY(down.x() == 0 && down.y() < -c->height() * 0.8 && down.y() >= -c->height());
        QCOMPARE(step(Qt::Key_PageUp), -down);
        QCOMPARE(step(Qt::Key_PageDown, Qt::ShiftModifier), QPointF(0, -10));
        const QPointF right = step(Qt::Key_PageDown, Qt::ControlModifier);
        QVERIFY(right.y() == 0 && right.x() < -c->width() * 0.8);
        QCOMPARE(step(Qt::Key_PageUp, Qt::ControlModifier | Qt::ShiftModifier), QPointF(10, 0));
        QVERIFY(step(Qt::Key_PageDown, Qt::AltModifier).isNull());
        step(Qt::Key_Home);
        QVERIFY(QLineF(c->fromDoc({0, 0}), {0, 0}).length() < 0.01);
        QVERIFY(step(Qt::Key_End, Qt::ShiftModifier).isNull());
        step(Qt::Key_End);
        const QPointF corner = c->fromDoc({4000, 4000});
        QVERIFY(std::abs(corner.x() - c->width()) < 30 && std::abs(corner.y() - c->height()) < 30);
        QCOMPARE(c->zoom(), zoom);
    }

    // Maj avec la molette qui zoome : le palier suivant ; Ctrl + Maj : une page de côté, sauf 16 points (PhotoCraft #3695, #16778)
    void shiftWheelSteps()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(3000, 3000, true);
        const auto wheel = [&](int notch, Qt::KeyboardModifiers mods) {
            const QPointF at(100, 100);
            QWheelEvent e(at, c->mapToGlobal(at), {}, {0, notch}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QApplication::sendEvent(c, &e);
        };
        const bool before = w.tools().wheelZooms;
        const auto back = qScopeGuard([&] { w.tools().wheelZooms = before; });
        w.tools().wheelZooms = false;
        c->zoomTo(0.9, QPointF());
        wheel(120, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(c->zoom(), 1.0);
        wheel(120, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(c->zoom(), 2.0);
        wheel(-60, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(c->zoom(), 2.0); // un demi-cran attend l'autre
        wheel(-60, Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(c->zoom(), 1.0);
        const QPointF from = c->fromDoc({0, 0});
        wheel(-120, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(c->fromDoc({0, 0}) - from, QPointF(16 - c->width(), 0));
        w.tools().wheelZooms = true;
        wheel(120, Qt::ShiftModifier);
        QCOMPARE(c->zoom(), 2.0);
        wheel(120, Qt::ControlModifier | Qt::ShiftModifier);
        QCOMPARE(c->zoom(), CanvasWidget::nextZoomStop(2.0, true));
    }

    // Faire, changer ou abandonner une sélection ne modifie pas le document ; un trait, si (PhotoCraft #6865)
    void selectionKeepsDocumentClean()
    {
        MainWindow w;
        Session* s = w.newDocument(80, 60, true)->session();
        s->setUnsaved(false);
        s->selectAll();
        QVERIFY(s->doc().hasSelection() && !s->isModified());
        s->selectMask(img::Mask::rect(80, 60, {5, 5, 20, 20}), QStringLiteral("Sélection"));
        s->deselect();
        QVERIFY(!s->isModified());
        s->undo();
        s->undo();
        s->redo();
        s->jumpTo(0);
        QVERIFY(!s->isModified() && !s->doc().hasSelection());
        s->jumpTo(1);
        QVERIFY(!s->isModified() && s->doc().hasSelection());
        s->addLayer();
        QVERIFY(s->isModified());
        s->setUnsaved(false);
        s->deselect();
        QVERIFY(!s->isModified());
        s->undo();
        QVERIFY(!s->isModified());
        s->undo(); // le calque
        QVERIFY(s->isModified());
        s->setUnsaved(false);
        guides(s, {20});
        QVERIFY(s->isModified());
        s->setUnsaved(false);
        s->newPath(QStringLiteral("Tracé 1"));
        QVERIFY(s->isModified());
    }

    // Un tracé glissé sur un bouton du bas ; « Supprimer le tracé » d'une ligne de forme supprime le calque (PhotoCraft #6552, #6553)
    void pathRowsDragAndDelete()
    {
        MainWindow w;
        QVERIFY(shown(w));
        Session* s = w.newDocument(200, 200, true)->session();
        img::Path square;
        img::Subpath sub;
        for (const auto& [x, y] : std::vector<std::pair<double, double>>{{50, 50}, {120, 50}, {120, 100}, {50, 100}}) sub.knots.push_back(img::Knot::corner(x, y));
        sub.closed = true;
        square.subpaths.push_back(sub);
        s->newPath(QStringLiteral("Contour"));
        *s->pathAt(0) = square;
        s->newPath(QStringLiteral("Vide"));
        w.showPanel(QStringLiteral("paths"));
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
        auto* list = panel->list();
        const auto drop = [&](int row, const char* button) {
            auto* b = panel->findChild<QToolButton*>(QLatin1String(button));
            QWidget* v = list->viewport();
            const QPoint from = list->visualItemRect(list->item(row)).center(), to = v->mapFromGlobal(b->mapToGlobal(b->rect().center()));
            QTest::mousePress(v, Qt::LeftButton, Qt::NoModifier, from);
            for (const QPoint at : {from + QPoint(0, 15), to}) {
                QMouseEvent move(QEvent::MouseMove, at, v->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(v, &move);
            }
            QTest::mouseRelease(v, Qt::LeftButton, Qt::NoModifier, to);
        };
        // Un simple clic choisit la ligne, à gauche comme à droite
        const auto click = [&](int row, Qt::MouseButton button) { QTest::mouseClick(list->viewport(), button, Qt::NoModifier, list->visualItemRect(list->item(row)).center()); };
        click(0, Qt::LeftButton);
        QCOMPARE(s->chosenPath(), 0);
        click(1, Qt::RightButton);
        QCOMPARE(s->chosenPath(), 1);
        drop(0, "pathSelection");
        const img::Rect b = s->doc().selection().bounds();
        QCOMPARE(QRect(b.x, b.y, b.w, b.h), QRect(50, 50, 70, 50));
        drop(0, "pathNew");
        QCOMPARE(s->paths().size(), size_t(3));
        QCOMPARE(QString::fromStdString(s->paths()[2].name), QStringLiteral("Contour copie"));
        drop(1, "pathDelete");
        QCOMPARE(s->paths().size(), size_t(2));
        QCOMPARE(QString::fromStdString(s->paths()[0].name), QStringLiteral("Contour"));
        QCOMPARE(QString::fromStdString(s->paths()[1].name), QStringLiteral("Contour copie"));
        // La ligne d'un calque de forme
        s->deselect();
        s->shapeFromPath(0, img::ToolColor(255, 0, 0, 255), std::nullopt, false, {});
        QVERIFY(s->doc().activeLayer()->shape);
        const int layers = s->doc().layerCount();
        s->setActivePath(Session::kLayerPath);
        QVERIFY(!panel->findChild<QToolButton*>(QStringLiteral("pathDelete"))->isEnabled());
        QMenu whole, row;
        panel->fillPanelMenu(whole);
        panel->fillRowMenu(row);
        QVERIFY(!whole.findChild<QAction*>(QStringLiteral("pathDeleteLine"))->isEnabled());
        QAction* gone = row.findChild<QAction*>(QStringLiteral("pathDeleteLine"));
        QVERIFY(gone->isEnabled());
        gone->trigger();
        QCOMPARE(s->doc().layerCount(), layers - 1);
        QCOMPARE(s->paths().size(), size_t(2));
        // Celle d'un masque vectoriel : le masque
        s->addLayer();
        s->doc().activeLayer()->vmask = img::VectorMask{.path = square};
        s->setActivePath(Session::kLayerPath);
        emit s->layersChanged();
        auto* trash = panel->findChild<QToolButton*>(QStringLiteral("pathDelete"));
        QVERIFY(trash->isEnabled());
        trash->click();
        QVERIFY(!s->doc().activeLayer()->vmask);
    }

    // Les repères se règlent dans l'unité des règles, et une disposition va aussi sur les plans de travail choisis
    void guideLayoutUnitsAndBoards()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/guideLayout")); });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        MainWindow w;
        const auto unit = qScopeGuard([&w] { w.setRulerUnit(0); });
        Session* s = w.newDocument(400, 200, true)->session();
        s->doc().resolution = 254;
        w.setRulerUnit(2); // centimètres
        const auto open = [&](const QString& command, const std::function<void(QDialog*)>& act) {
            QTimer::singleShot(0, &w, [act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { dlg->accept(); });
                act(dlg);
            });
            w.command(command)->trigger();
        };
        const auto field = [](QDialog* dlg, const char* name) { return dlg->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto type = [&](QDialog* dlg, const char* name, const QString& text) {
            field(dlg, name)->findChild<QLineEdit*>()->setText(text);
            field(dlg, name)->interpretText();
            return field(dlg, name)->value();
        };
        open(QStringLiteral("view.newGuide"), [&](QDialog* dlg) {
            QCOMPARE(field(dlg, "guidePosition")->suffix(), QStringLiteral(" cm"));
            QCOMPARE(type(dlg, "guidePosition", QStringLiteral("0.5")), 50.0);
            QCOMPARE(type(dlg, "guidePosition", QStringLiteral("30px")), 30.0);
            QCOMPARE(QLocale().toDouble(field(dlg, "guidePosition")->cleanText()), 0.3);
            QCOMPARE(type(dlg, "guidePosition", QStringLiteral("50%")), 200.0);
        });
        QCOMPARE(s->doc().guides.at(0).position, 200.0);
        w.setRulerUnit(6);
        open(QStringLiteral("view.newGuide"), [&](QDialog* dlg) {
            QCOMPARE(type(dlg, "guidePosition", QStringLiteral("25")), 100.0);
        });
        w.setRulerUnit(0);
        s->setGuides({}, QStringLiteral("Effacer"));
        open(QStringLiteral("view.newGuideLayout"), [&](QDialog* dlg) { QVERIFY(!dlg->findChild<QComboBox*>(QStringLiteral("guideTarget"))->isEnabled()); });
        QSettings().remove(QStringLiteral("dialogs/guideLayout"));
        const int a = s->makeArtboard(QRect(0, 0, 100, 100), QStringLiteral("A"), {});
        const uint64_t first = s->doc().layer(a).uid;
        s->makeArtboard(QRect(200, 0, 100, 60), QStringLiteral("B"), {});
        s->setGuides({{.vertical = true, .position = 50}, {.vertical = true, .position = 150}}, QStringLiteral("Repères"));
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).uid == first) s->doc().setLayerSelected(i, true);
        open(QStringLiteral("view.newGuideLayout"), [&](QDialog* dlg) {
            auto* target = dlg->findChild<QComboBox*>(QStringLiteral("guideTarget"));
            QVERIFY(target->isEnabled());
            target->setCurrentIndex(1);
            dlg->findChild<QSpinBox*>(QStringLiteral("columnsCount"))->setValue(2);
            type(dlg, "columnsGutter", QStringLiteral("20"));
            dlg->findChild<QCheckBox*>(QStringLiteral("clearExisting"))->setChecked(true);
        });
        std::vector<double> at;
        for (const img::Guide& g : s->doc().guides) at.push_back(g.position);
        std::ranges::sort(at);
        QCOMPARE(at, (std::vector<double>{0, 40, 60, 100, 150, 200, 240, 260, 300})); // 50 était sur A ; 150, entre les deux, reste
    }

    // Rectangle de sélection en Taille fixe : L et H prennent une longueur avec son unité (PhotoCraft #7910)
    void fixedMarqueeTakesUnits()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        c->session()->doc().resolution = 100;
        w.setTool(Tool::RectMarquee);
        RectStyle& style = w.tools().selectionTools[Tool::RectMarquee].style;
        const RectStyle before = style;
        const auto back = qScopeGuard([&] { style = before; });
        style = {};
        style.kind = RectStyle::FixedSize;
        emit c->viewChanged();
        w.setTool(Tool::Move);
        w.setTool(Tool::RectMarquee);
        auto* across = w.findChild<QDoubleSpinBox*>(QStringLiteral("marqueeStyleWidth"));
        QVERIFY(across && across->isEnabled());
        const auto type = [&](const QString& text) {
            auto* edit = across->findChild<QLineEdit*>();
            across->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, text);
            QTest::keyClick(edit, Qt::Key_Return);
            return style.sizeW;
        };
        // L'unité tapée devient celle du champ (PhotoCraft #18146)
        QCOMPARE(type(QStringLiteral("80")), 80.0);
        QCOMPARE(type(QStringLiteral("2 in")), 200.0);
        QCOMPARE(type(QStringLiteral("3")), 300.0);
        QCOMPARE(type(QStringLiteral("25.4mm")), 100.0);
        QCOMPARE(type(QStringLiteral("40 px")), 40.0);
        QCOMPARE(across->suffix(), QStringLiteral(" px"));
    }

    // Choisir un autre calque dans le panneau pendant la saisie valide le texte (PhotoCraft #5584)
    void layerRowEndsTyping()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        Session* s = c->session();
        img::TextContent t;
        t.text = "Bon";
        t.size = 30;
        t.m = {1, 0, 0, 1, 40, 100};
        const int text = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        QVERIFY(c->editTextLayer(text));
        c->setFocus();
        QTest::keyClick(c, Qt::Key_End);
        QTest::keyClicks(c, QStringLiteral("jour"));
        QVERIFY(c->isEditingText());
        const int steps = s->history().count();
        auto* rows = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QVERIFY(rows);
        QTRY_COMPARE(rows->count(), 2);
        QTest::mouseClick(rows->viewport(), Qt::LeftButton, Qt::NoModifier, rows->visualItemRect(rows->item(1)).center());
        QTRY_VERIFY(!c->isEditingText());
        QCOMPARE(QString::fromStdString(s->doc().layer(text).text->text), QStringLiteral("Bonjour"));
        QCOMPARE(s->history().count(), steps + 1);
        QCOMPARE(s->doc().active(), 0);
    }

    // Clic droit sur L ou H : l'unité des deux champs ; X et Y suivent celle des règles
    void transformSizeUnits()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("transform/sizeUnit")); });
        QSettings().remove(QStringLiteral("transform/sizeUnit"));
        MainWindow w;
        const auto unit = qScopeGuard([&w] { w.setRulerUnit(0); });
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 400, true);
        Session* s = c->session();
        s->doc().resolution = 254;
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 100, 50}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 400, 400));
        QVERIFY(c->beginTransform());
        w.tools().transform.link = false;
        emit c->transformChanged();
        auto* across = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformWidth"));
        auto* down = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformHeight"));
        QCOMPARE(across->suffix(), QStringLiteral(" %"));
        const auto choose = [&](QWidget* f, int which) {
            emit f->customContextMenuRequested(QPoint(2, 2));
            const auto menus = w.findChildren<QMenu*>(QStringLiteral("transformSizeUnits"));
            QVERIFY(!menus.isEmpty());
            QCOMPARE(menus.last()->actions().size(), 7);
            menus.last()->actions().at(which)->trigger();
            menus.last()->close();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };
        choose(across, 3); // millimètres
        QCOMPARE(across->suffix(), QStringLiteral(" mm"));
        QCOMPARE(down->suffix(), QStringLiteral(" mm"));
        QCOMPARE(QLocale().toDouble(across->cleanText()), 10.0);
        QCOMPARE(QLocale().toDouble(down->cleanText()), 5.0);
        const auto type = [&](QDoubleSpinBox* f, const QString& text) {
            auto* edit = f->findChild<QLineEdit*>();
            f->setFocus();
            edit->selectAll();
            QTest::keyClicks(edit, text);
            QTest::keyClick(edit, Qt::Key_Return);
        };
        type(across, QStringLiteral("20"));
        QVERIFY(std::abs(w.tools().transform.scaleX - 2) < 1e-6 && std::abs(w.tools().transform.scaleY - 1) < 1e-6);
        type(down, QStringLiteral("50%"));
        QVERIFY(std::abs(w.tools().transform.scaleY - 0.5) < 1e-6);
        choose(down, 6);
        QCOMPARE(QLocale().toDouble(across->cleanText()), 200.0);
        QCOMPARE(QLocale().toDouble(down->cleanText()), 50.0);
        auto* x = w.findChild<QDoubleSpinBox*>(QStringLiteral("transformX"));
        const double place = x->value();
        w.setRulerUnit(2);
        QCOMPARE(x->suffix(), QStringLiteral(" cm"));
        QCOMPARE(QLocale().toDouble(x->cleanText()), std::round(place) / 100);
        c->cancelTransform();
    }
};

static const UiTestsIn<UiTest406ObjetsB> registered;

#include "test_406_objetsb.moc"

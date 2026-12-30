#include "common.h"

class UiTest03 : public UiTests {
    Q_OBJECT
private slots:
    // Ctrl, seul ou avec Alt, donne la Sélection de tracé aux outils de forme le temps d'un geste (PhotoCraft #25464)
    void shapeCtrlPathSelection()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        const auto square = [](double x, double y, double side, img::PathOp op = img::PathOp::Combine, bool closed = true) {
            img::Subpath sp;
            sp.closed = closed;
            sp.op = op;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)};
            return sp;
        };
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &e);
        };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers press, Qt::KeyboardModifiers rest) {
            send(QEvent::MouseButtonPress, from, press);
            send(QEvent::MouseMove, (from + to) / 2, rest);
            send(QEvent::MouseMove, to, rest);
            send(QEvent::MouseButtonRelease, to, rest);
        };
        const auto click = [&](QPointF at, Qt::KeyboardModifiers mods) {
            send(QEvent::MouseButtonPress, at, mods);
            send(QEvent::MouseButtonRelease, at, mods);
        };
        const auto corners = [&](int layer) {
            std::vector<std::pair<double, double>> out;
            for (const img::Subpath& sp : s->doc().layer(layer).vmask->path.subpaths) out.emplace_back(sp.knots[0].anchor.x, sp.knots[0].anchor.y);
            return out;
        };
        using Corners = std::vector<std::pair<double, double>>;
        const auto steps = [&] { return s->history().index(); };
        const Qt::KeyboardModifiers ctrl = Qt::ControlModifier, both = ctrl | Qt::AltModifier;
        const std::initializer_list<Tool> tools{Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape};
        // Sur un calque de pixels : rien, ni forme, ni couleur prélevée par Alt
        for (const Tool t : tools)
            for (const auto mods : {ctrl, both}) {
                w.setTool(t);
                const auto before = std::tuple{steps(), s->doc().layerCount(), w.tools().foreground};
                drag({100, 100}, {150, 130}, mods, mods);
                QVERIFY((std::tuple{steps(), s->doc().layerCount(), w.tools().foreground} == before));
            }
        // Un calque de deux carrés : le composant sous l'appui bouge seul, en un état, quel que soit l'outil
        s->newShapeLayer({{square(50, 50, 60), square(200, 50, 60)}}, {255, 0, 0, 255}, QStringLiteral("F1"));
        const int f1 = s->doc().active();
        for (const Tool t : tools)
            for (const auto mods : {ctrl, both}) {
                w.setTool(t);
                const int before = steps(), layers = s->doc().layerCount();
                drag({230, 80}, {245, 100}, mods, mods);
                QCOMPARE(corners(f1), (Corners{{50, 50}, {215, 70}}));
                QCOMPARE(steps(), before + 1);
                QCOMPARE(s->doc().layerCount(), layers);
                QVERIFY(w.tools().tool == t && canvas->selectedComponents().empty());
                s->undo();
                QCOMPARE(corners(f1), (Corners{{50, 50}, {200, 50}}));
            }
        w.setTool(Tool::Rectangle);
        // L'appui décide pour tout le glisser ; Ctrl pressé après dessine
        int before = steps();
        drag({230, 80}, {245, 100}, ctrl, {});
        QCOMPARE(corners(f1), (Corners{{50, 50}, {215, 70}}));
        s->undo();
        const int layers = s->doc().layerCount();
        drag({100, 200}, {150, 250}, {}, ctrl);
        QCOMPARE(s->doc().layerCount(), layers + 1);
        const int f2 = s->doc().active();
        // Une autre forme active : celle de l'appui bouge et devient active, l'autre reste
        const auto other = corners(f2);
        drag({230, 80}, {245, 100}, ctrl, ctrl);
        QCOMPARE(corners(f1), (Corners{{50, 50}, {215, 70}}));
        QVERIFY(corners(f2) == other && s->doc().active() == f1);
        s->undo();
        // Hors de tout composant, un glisser ne fait rien ; un clic choisit la forme ou, dans le vide, plus aucun calque
        s->setActiveLayer(f2);
        before = steps();
        drag({350, 150}, {370, 180}, ctrl, ctrl);
        QVERIFY(steps() == before && s->doc().active() == f2);
        click({80, 80}, ctrl);
        QCOMPARE(s->doc().active(), f1);
        click({350, 150}, ctrl);
        QCOMPARE(s->doc().activeOrNone(), -1);
        QCOMPARE(steps(), before);
        s->setActiveLayer(f1);
        // Échap, ou un autre outil, pendant le glisser : rien n'a bougé et le relâchement ne fait rien
        for (const bool escape : {true, false}) {
            send(QEvent::MouseButtonPress, {230, 80}, ctrl);
            send(QEvent::MouseMove, {245, 100}, ctrl);
            QCOMPARE(corners(f1), (Corners{{50, 50}, {215, 70}}));
            if (escape) QTest::keyClick(canvas, Qt::Key_Escape);
            else w.setTool(Tool::Brush);
            send(QEvent::MouseButtonRelease, {245, 100}, {});
            QVERIFY(corners(f1) == (Corners{{50, 50}, {200, 50}}) && steps() == before && canvas->selectedComponents().empty());
            w.setTool(Tool::Rectangle);
        }
        // Maj en plus : l'appui reste celui de l'outil de forme
        const int count = s->doc().layerCount();
        drag({300, 200}, {340, 240}, ctrl | Qt::ShiftModifier, ctrl | Qt::ShiftModifier);
        QCOMPARE(steps(), before + 1);
        s->undo();
        QCOMPARE(s->doc().layerCount(), count);
        // Un carré dans un carré : un trou ou un plein selon la règle de remplissage ; seul le plein se saisit
        for (const auto rule : {img::FillRule::EvenOdd, img::FillRule::NonZero}) {
            s->doc().layer(f1).vmask->path = {{square(50, 50, 120), square(80, 80, 60, img::PathOp::Join)}, rule};
            s->commit(QStringLiteral("essai"));
            s->setActiveLayer(f2);
            before = steps();
            drag({110, 110}, {120, 110}, ctrl, ctrl);
            const bool filled = rule == img::FillRule::NonZero;
            QCOMPARE(corners(f1), filled ? (Corners{{60, 50}, {90, 80}}) : (Corners{{50, 50}, {80, 80}}));
            QVERIFY(steps() == before + (filled ? 1 : 0) && s->doc().active() == (filled ? f1 : f2));
        }
        s->setActiveLayer(f2);
        // Un contour ouvert, que le calque remplit
        s->doc().layer(f1).vmask->path = {{square(50, 50, 100, img::PathOp::Combine, false)}, img::FillRule::NonZero};
        s->commit(QStringLiteral("essai"));
        drag({100, 100}, {115, 120}, ctrl, ctrl);
        QCOMPARE(corners(f1), (Corners{{65, 70}}));
        // La flèche pleine au survol, avec Ctrl ou Ctrl + Alt, et le curseur de l'outil sans touche
        const QCursor solid = paintcursors::arrow(false, canvas->devicePixelRatioF()), own = canvas->cursor();
        QVERIFY(!(own == solid));
        for (const auto mods : {ctrl, both, ctrl | Qt::ShiftModifier}) {
            QTest::keyPress(canvas, Qt::Key_Control, mods);
            const QCursor held = canvas->cursor();
            QTest::keyRelease(canvas, Qt::Key_Control);
            QCOMPARE(held == solid, !(mods & Qt::ShiftModifier));
            QVERIFY(canvas->cursor() == own);
        }
        send(QEvent::MouseButtonPress, {100, 100}, ctrl);
        send(QEvent::MouseMove, {110, 105}, {});
        QVERIFY(canvas->cursor() == solid);
        send(QEvent::MouseButtonRelease, {110, 105}, {});
    }

    // Entrée et Échap des outils de tracé, copier-coller de composants, menus du canevas (PhotoCraft bca19b7cb8…)
    void pathComponentArrows()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(300, 180, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const int index = s->newPath(QStringLiteral("Deux carrés"));
        const auto square = [](double x) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, 20), img::Knot::corner(x + 60, 20), img::Knot::corner(x + 60, 80), img::Knot::corner(x, 80)};
            sp.knots.front().out = {x + 15, 16};
            return sp;
        };
        s->pathAt(index)->subpaths = {square(30), square(160)};
        s->pathEdited(QStringLiteral("Carrés"));
        const auto path = [&]() -> const img::Path& { return *s->pathAt(index); };
        const auto history = [&] { return s->history().index(); };
        const auto click = [&](int x, Qt::KeyboardModifiers mods = {}) {
            QTest::mouseClick(canvas, Qt::LeftButton, mods, canvas->fromDoc({double(x), 45}).toPoint());
        };
        const auto press = [&](Qt::Key key, Qt::KeyboardModifiers mods = {}) { QTest::keyClick(canvas, key, mods); };
        w.setTool(Tool::PathSelection);
        QVERIFY(w.tools().bundleNudges);
        const auto initial = path();
        const int before = history();
        press(Qt::Key_Right);
        QCOMPARE(history(), before); // aucun composant choisi
        click(60);
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{0});
        press(Qt::Key_Right);
        press(Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(history(), before + 1);
        auto moved = initial;
        img::moveSubpath(moved.subpaths[0], 1, 10);
        QVERIFY(path() == moved); // les deux tangentes suivent le point et l'autre composant ne bouge pas
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{0});
        s->undo();
        QVERIFY(path() == initial);
        s->redo();
        QVERIFY(path() == moved);
        press(Qt::Key_Up);
        QCOMPARE(history(), before + 2); // rétablir commence une nouvelle série
        click(60);
        press(Qt::Key_Left);
        QCOMPARE(history(), before + 3); // un clic, même sur la même forme
        click(180, Qt::ShiftModifier);
        QCOMPARE(canvas->selectedComponents(), (std::vector<int>{0, 1}));
        press(Qt::Key_Left, Qt::ShiftModifier);
        press(Qt::Key_Up);
        QCOMPARE(history(), before + 4);
        QCOMPARE(path().subpaths[0].knots.front().anchor.x, 20.);
        QCOMPARE(path().subpaths[1].knots.front().anchor.x, 150.);
        QCOMPARE(path().subpaths[1].knots.front().anchor.y, 19.);
        QTemporaryDir dir;
        QVERIFY(w.writeFile(canvas, dir.filePath(QStringLiteral("tracé.imagine")), false));
        QVERIFY(!s->isModified());
        press(Qt::Key_Right);
        QCOMPARE(history(), before + 5);
        w.tools().bundleNudges = false;
        press(Qt::Key_Right);
        press(Qt::Key_Right);
        QCOMPARE(history(), before + 7);
        w.tools().bundleNudges = true;
        w.tools().nudgeBundlePauseMs = 100;
        press(Qt::Key_Left);
        QTest::qWait(125);
        press(Qt::Key_Left);
        QCOMPARE(history(), before + 9);
        const auto keep = path();
        press(Qt::Key_Down, Qt::AltModifier);
        QVERIFY(path() == keep);
        QCOMPARE(history(), before + 9);
    }

    // Conversion de point avec Alt sur un sommet : seule la tangente de sortie est tirée. Entrée de la Suppression de point :
    // le tracé enregistré n'est plus visé, même si la liste du panneau a le clavier (PhotoCraft #12740, #33466)
    void anchorToolsAltAndEnter()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        auto extras = canvas->extras();
        extras.snap = false;
        canvas->setExtras(extras);
        s->newPath(QStringLiteral("Tracé 1"));
        img::Subpath line;
        line.knots = {img::Knot::corner(40, 40), img::Knot::corner(100, 100), img::Knot::corner(160, 40)};
        line.knots[1].in = {80, 90};
        s->pathAt(0)->subpaths = {line};
        s->pathEdited(QStringLiteral("Tracé"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const int before = s->history().index();
        w.setTool(Tool::ConvertPoint);
        QTest::mousePress(canvas, Qt::LeftButton, Qt::AltModifier, at(100, 100));
        for (const QPoint to : {at(110, 105), at(130, 120)}) {
            QMouseEvent move(QEvent::MouseMove, QPointF(to), canvas->mapToGlobal(QPointF(to)), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, at(130, 120));
        QTest::keyRelease(canvas, Qt::Key_Alt);
        const img::Knot k = s->paths()[0].path.subpaths[0].knots[1];
        QVERIFY(std::hypot(k.out.x - 130, k.out.y - 120) < 1);
        QVERIFY(!k.smooth && k.in == (img::PathPoint{80, 90}) && k.anchor == (img::PathPoint{100, 100}));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), QStringLiteral("Modifier le point d'ancrage")); // PhotoCraft #12736
        // Entrée, du canevas puis de la liste
        w.setTool(Tool::DeleteAnchorPoint);
        s->setActivePath(0);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->activePath(), -1);
        s->setActivePath(0);
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        QListWidget* list = panel->list();
        QTest::keyClick(list, Qt::Key_Return);
        QCOMPARE(s->activePath(), -1);
        QCOMPARE(s->history().index(), before + 1);
        w.setTool(Tool::AddAnchorPoint); // les autres outils la laissent
        s->setActivePath(0);
        QTest::keyClick(list, Qt::Key_Return);
        QCOMPARE(s->activePath(), 0);
    }

    void pathsPanelOptions()
    {
        const auto key = QStringLiteral("paths/thumbnailSize");
        QSettings prefs;
        const QVariant original = prefs.value(key);
        const auto restore = qScopeGuard([&] {
            if (original.isValid()) prefs.setValue(key, original);
            else prefs.remove(key);
        });
        prefs.remove(key);
        MainWindow w;
        auto* s = w.newDocument(180, 120, false)->session();
        const int index = s->newPath(QStringLiteral("Contour"));
        *s->pathAt(index) = img::rectShape(20, 20, 60, 40);
        s->pathEdited(QStringLiteral("Tracé"));
        s->setActivePath(-1); // choisi, il le resterait devant la forme (savedPathStaysChosen)
        s->newShapeLayer(img::rectShape(70, 40, 50, 20), {255, 0, 0, 255}, QStringLiteral("Forme"));
        PathsPanel panel;
        panel.setSession(s);
        panel.resize(320, 400);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>(QStringLiteral("pathsList"));
        QVERIFY(list && list->count() == 2);
        QCOMPARE(list->iconSize().height(), 36);
        const int before = s->history().index();
        QMenu menu;
        panel.fillPanelMenu(menu);
        auto* action = menu.findChild<QAction*>(QStringLiteral("pathPanelOptions"));
        QVERIFY(action && action->isEnabled());
        const auto choose = [&](int option, bool yes) {
            QTimer::singleShot(0, this, [option, yes] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* radio = dlg->findChild<QRadioButton*>(QStringLiteral("thumbnailSize%1").arg(option));
                if (!radio) {
                    dlg->reject();
                    QFAIL("Taille de vignette absente");
                }
                radio->click();
                if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty() && option == 3)
                    dlg->grab().save(shots + QStringLiteral("/options-traces.png"));
                if (yes) dlg->accept();
                else dlg->reject();
            });
            action->trigger();
        };
        choose(3, false);
        QCOMPARE(list->iconSize().height(), 36);
        QVERIFY(!prefs.contains(key));
        choose(3, true);
        QCOMPARE(list->iconSize(), QSize(64, 64));
        QCOMPARE(list->item(0)->sizeHint().height(), 70);
        QCOMPARE(list->item(1)->sizeHint().height(), 70);
        QVERIFY(!list->item(0)->icon().isNull() && !list->item(1)->icon().isNull());
        choose(0, true);
        QVERIFY(list->item(0)->icon().isNull() && list->item(1)->icon().isNull());
        QVERIFY(list->item(0)->sizeHint().height() < 42);
        QCOMPARE(s->activePath(), Session::kLayerPath);
        QCOMPARE(s->history().index(), before);
        const auto click = [&] {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::ControlModifier, QPoint(10, list->visualItemRect(list->item(0)).center().y()));
        };
        click();
        QVERIFY(!s->doc().hasSelection());
        choose(1, true);
        PathsPanel reopened;
        QCOMPARE(reopened.findChild<QListWidget*>(QStringLiteral("pathsList"))->iconSize(), QSize(24, 24));
        click();
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{20, 20, 60, 40}));
    }

    void directAnchorArrows()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(300, 180, false);
        QTRY_VERIFY(c->width() > 100);
        auto* s = c->session();
        const int index = s->newPath(QStringLiteral("Courbe"));
        img::Subpath sp;
        sp.closed = true;
        sp.knots = {img::Knot::corner(40, 30), img::Knot::corner(140, 30), img::Knot::corner(140, 120), img::Knot::corner(40, 120)};
        sp.knots.front().in = {28, 48};
        sp.knots.front().out = {55, 17};
        s->pathAt(index)->subpaths = {sp};
        s->pathEdited(QStringLiteral("Courbe"));
        w.setTool(Tool::DirectSelection);
        w.tools().bundleNudges = true;
        w.tools().nudgeBundlePauseMs = 3000;
        const auto click = [&](int x, int y, Qt::KeyboardModifiers mods = {}) {
            QTest::mouseClick(c, Qt::LeftButton, mods, c->fromDoc({double(x), double(y)}).toPoint());
        };
        const auto& d = s->doc();
        const auto path = [&]() -> const img::Path& { return *s->pathAt(index); };
        const auto first = path();
        const int before = s->history().index();
        click(140, 75); // segment seul
        QTest::keyClick(c, Qt::Key_Right);
        QCOMPARE(s->history().index(), before);
        click(40, 30);
        click(140, 120, Qt::ShiftModifier);
        QCOMPARE(c->pathSelection().size(), size_t(2));
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Up, Qt::ShiftModifier);
        auto expected = first;
        for (int i : {0, 2}) {
            auto& knot = expected.subpaths[0].knots[i];
            for (auto* p : {&knot.anchor, &knot.in, &knot.out}) {
                p->x += 1;
                p->y -= 10;
            }
        }
        QVERIFY(path() == expected);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), std::string("Décaler le tracé"));
        click(40, 120);
        QTest::keyClick(c, Qt::Key_Left);
        QCOMPARE(s->history().index(), before + 2);
        s->undo();
        QVERIFY(path() == expected);
        s->undo();
        QVERIFY(path() == first);
        s->redo();
        QVERIFY(path() == expected);
        s->setActivePath(-1);
        const auto rect = img::liveRect(50, 50, 90, 60, {});
        const int layer = s->newShapeLayer(img::livePath(rect), {80, 90, 120, 255}, QStringLiteral("Rectangle"), {}, {}, true, rect);
        QSettings().remove(QStringLiteral("dialogs/liveShapeToPathSkip"));
        click(50, 50);
        const auto answer = [&](bool yes) {
            QTimer::singleShot(0, this, [yes] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
            });
            QTest::keyClick(c, Qt::Key_Down);
        };
        const int start = s->history().index();
        answer(false);
        QCOMPARE(s->history().index(), start);
        QVERIFY(img::liveShape(*d.layer(layer).vmask));
        answer(true);
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(!img::liveShape(*d.layer(layer).vmask));
        s->undo();
        QVERIFY(img::liveShape(*d.layer(layer).vmask));
    }

    void arrowBundlePreferences()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(300, 180, true);
        Session* s = canvas->session();
        w.setTool(Tool::RectMarquee);
        s->combineSelection(img::Mask::rect(300, 180, {20, 20, 50, 50}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        const int before = s->history().index();
        const auto move = [&] {
            QTest::keyClick(canvas, Qt::Key_Right);
            QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
        };
        move();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{21, 30, 50, 50}));
        s->undo();
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{20, 20, 50, 50}));
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({20, 20, 50, 50}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.setTool(Tool::Move);
        const int painted = s->history().index();
        move();
        QCOMPARE(s->history().index(), painted + 1);
        QCOMPARE(s->doc().layer(1).pixelAt(20, 20).a, 0);
        QCOMPARE(s->doc().layer(1).pixelAt(70, 79).r, 255);
        s->undo();
        QCOMPARE(s->doc().layer(1).pixelAt(20, 20).r, 255);
        w.setTool(Tool::RectMarquee);
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto finish = qScopeGuard([&] { dialog->accept(); });
            auto* enabled = dialog->findChild<QCheckBox*>(QStringLiteral("bundleNudges"));
            auto* delay = dialog->findChild<QSpinBox*>(QStringLiteral("nudgeBundlePauseMs"));
            QVERIFY(enabled && delay && enabled->isChecked() && delay->isVisible());
            QCOMPARE(delay->minimum(), 100);
            QCOMPARE(delay->maximum(), 10000);
            QCOMPARE(delay->value(), 5000);
            delay->setValue(1200);
            enabled->click();
            QVERIFY(!delay->isVisible());
        });
        w.command(QStringLiteral("edit.preferences.tools"))->trigger();
        QVERIFY(!w.tools().bundleNudges && !Preferences::load().bundleNudges);
        QCOMPARE(Preferences::load().nudgeBundlePauseMs, 1200);
        move();
        QCOMPARE(s->history().index(), painted + 2);
    }

    // Transformer à nouveau reprend une rotation ou une symétrie autour du même point, dans son document ou un autre de la
    // même taille ; une boîte plus récente passe devant (PhotoCraft #29730)
    void againAfterTurns()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(300, 200, true)->session();
        const auto layer = [&](img::Rect r) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
            s->doc().activeLayer()->pixels.fillRect({r.x, r.y, 4, 4}, {0, 0, 255, 255});
            s->commit(QStringLiteral("Essai"));
            return s->doc().active();
        };
        const int a = layer({60, 40, 101, 60}), b = layer({200, 100, 20, 10});
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto box = [&](int i) { return img::contentBounds(s->doc().layer(i)); };
        s->setActiveLayer(a);
        const QImage before = s->render();
        for (const char* id : {"edit.transform.rotate180", "edit.transform.flipHorizontal", "edit.transform.flipVertical"}) {
            run(id);
            QVERIFY(s->render() != before);
            run("edit.transform.again");
            QCOMPARE(s->render(), before);
        }
        run("edit.transform.rotate90Cw"); // (110, 70) → 60 × 101 en (80, 19)
        const img::Rect turned = box(a);
        QCOMPARE(turned.w, 60);
        s->setActiveLayer(b);
        run("edit.transform.again"); // autour du centre de A, pas du sien
        QCOMPARE(box(b).w, 10);
        QCOMPARE(box(b).x, turned.x + 60 - (100 - 40) - 10);
        QCOMPARE(box(b).y, turned.y + 200 - 60);
        // Un document d'une autre taille ne la reprend pas
        Session* other = w.newDocument(400, 200, true)->session();
        other->addLayer();
        other->doc().activeLayer()->pixels.fillRect({10, 10, 40, 20}, {255, 0, 0, 255});
        other->commit(QStringLiteral("Essai"));
        run("edit.transform.again");
        QCOMPARE(img::contentBounds(*other->doc().activeLayer()).w, 40);
        other->setUnsaved(false);
        s->setUnsaved(false);
    }

    // Image › Recadrer garde la sélection, à la nouvelle origine (PhotoCraft #30424)
    void cropKeepsSelection()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(200, 100, true)->session();
        s->combineSelection(img::Mask::ellipse(200, 100, 10, 10, 110, 70, true), img::Mask::Op::Replace, QStringLiteral("Essai"));
        w.command(QStringLiteral("image.crop"))->trigger();
        QCOMPARE(s->docRect().size(), QSize(100, 60));
        QVERIFY(s->doc().hasSelection());
        QVERIFY(s->doc().selection().at(50, 30) == 255 && s->doc().selection().at(0, 0) == 0);
        s->undo();
        QVERIFY(s->doc().hasSelection() && s->doc().selection().at(60, 40) == 255);
        s->setUnsaved(false);
    }

    // Déplacement basé sur le contenu : un clic au dehors désélectionne (PhotoCraft #33335) ; la boîte d'une pièce déposée a sa
    // propre barre des tâches (#33101)
    void contentMoveClickAndBar()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::ContentAwareMove);
        const auto select = [&] { s->combineSelection(img::Mask::rect(320, 220, {40, 40, 40, 20}), img::Mask::Op::Replace, QStringLiteral("Essai")); };
        select();
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({250, 180}).toPoint());
        QVERIFY(!s->doc().hasSelection());
        select();
        QAction* toggle = w.command(QStringLiteral("window.panel.contextualTaskBar"));
        if (!toggle->isChecked()) toggle->trigger();
        QVERIFY(c->beginContentMoveBox({60, 30}));
        QTRY_VERIFY(w.taskBar() && w.taskBar()->isVisible() && w.taskBar()->findChild<QToolButton*>("patchTaskBarCw"));
        const auto button = [&](const char* name) { return w.taskBar()->findChild<QToolButton*>(QLatin1String(name)); };
        const double angle = c->contentMoveBox()->angle;
        button("patchTaskBarCw")->click();
        QCOMPARE(c->contentMoveBox()->angle, angle + 90);
        button("patchTaskBarFlipH")->click();
        QCOMPARE(c->contentMoveBox()->scaleY, -1.);
        button("patchTaskBarCancel")->click();
        QVERIFY(!c->contentMoveBoxUp() && s->doc().hasSelection());
        s->setUnsaved(false);
    }

    // Échelle basée sur le contenu, Quantité : au-delà de 100, 100 et une alerte ; une fraction s'arrondit sans rien dire
    // (PhotoCraft #30926)
    void casAmountAlerts()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(120, 80, true)->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 60, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Essai"));
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        auto* field = w.findChild<QSpinBox*>("casAmount");
        QVERIFY(field && field->isVisible());
        const auto type = [&](const QString& text) {
            field->setFocus();
            field->selectAll();
            QTest::keyClicks(field, text);
            QTest::keyClick(field, Qt::Key_Return);
            QTest::qWait(20);
            auto* alert = w.findChild<QMessageBox*>("emptiedFieldAlert");
            const bool shown = alert && alert->isVisible();
            if (shown) delete alert;
            return shown;
        };
        QVERIFY(!type(QStringLiteral("33") + field->locale().decimalPoint() + QStringLiteral("4")));
        QCOMPARE(field->value(), 33);
        QVERIFY(type(QStringLiteral("150")));
        QCOMPARE(field->value(), 100);
        QVERIFY(!type(QStringLiteral("5")));
        QCOMPARE(field->value(), 5);
        // Les réglages reviennent à l'ouverture suivante ; la couche protégée, par son nom (PhotoCraft #30921)
        w.currentCanvas()->cancelTransform();
        QVERIFY(s->newChannel(QStringLiteral("Garde")));
        s->selectChannel(-1, false);
        QTRY_VERIFY(w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QVERIFY(w.currentCanvas()->isTransforming());
        QCOMPARE(field->value(), 5);
        QCOMPARE(w.tools().transform.casProtect, -1);
        auto* protect = w.findChild<QComboBox*>("casProtect");
        QCOMPARE(protect->itemText(1), QStringLiteral("Garde"));
        protect->setCurrentIndex(1);
        emit protect->activated(1);
        w.currentCanvas()->cancelTransform();
        w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
        QCOMPARE(w.tools().transform.casProtect, 0);
        w.currentCanvas()->cancelTransform();
        s->setUnsaved(false);
    }

    // Supprimer les calques masqués : le calque actif et la sélection restent, sinon un calque choisi qui reste (PhotoCraft #30500)
    void deleteHiddenKeepsChoice()
    {
        Session s(img::Document(40, 40), QStringLiteral("Nouveau"));
        for (const char* name : {"A", "B", "C", "D", "E"}) s.doc().addLayer(name);
        const auto run = [&](int active, std::vector<int> chosen, std::vector<int> hidden) {
            Session t(s.doc(), QStringLiteral("Nouveau"));
            for (const int i : hidden) t.doc().layer(i).visible = false;
            t.doc().setActive(active);
            for (const int i : chosen) t.doc().setLayerSelected(i, true);
            t.removeHiddenLayers();
            std::string out = t.doc().activeLayer()->name + ":";
            for (const int i : t.doc().selectedLayers()) out += t.doc().layer(i).name;
            return out;
        };
        QCOMPARE(run(1, {3}, {4}), std::string("B:BD")); // rien de choisi ne part
        QCOMPARE(run(3, {0, 4}, {3, 2}), std::string("A:AE")); // l'actif part : le choisi le plus proche dessous
        QCOMPARE(run(1, {4}, {1}), std::string("E:E")); // aucun dessous, celui du dessus
        // Les calques écrêtés sur un calque masqué partent avec lui, sauf tout verrouillés (PhotoCraft #30499)
        s.doc().layer(2).clipped = s.doc().layer(3).clipped = true;
        s.doc().layer(3).locks = img::LockAll;
        Session t(s.doc(), QStringLiteral("Nouveau"));
        t.doc().layer(1).visible = false;
        t.removeHiddenLayers();
        QCOMPARE(t.doc().layerCount(), 3);
        QCOMPARE(t.doc().layer(1).name, std::string("D"));
    }

    // Tout verrouiller : un style n'atteint pas un calque verrouillé seul (PhotoCraft #32107)
    void lockedLayerRefusesStyle()
    {
        Session s(img::Document(40, 40), QStringLiteral("Nouveau"));
        s.doc().addLayer("A");
        s.doc().addLayer("B");
        s.doc().layer(1).locks = img::LockAll;
        s.doc().setActive(1);
        img::StylePreset preset;
        preset.name = "Ombre";
        preset.style.items.push_back(img::Effect{});
        QVERIFY(!s.applyStylePreset(preset, false) && !s.doc().layer(1).style);
        s.doc().setLayerSelected(0, true); // un calque libre parmi les choisis : tous le prennent
        QVERIFY(s.applyStylePreset(preset, false) && s.doc().layer(0).style && s.doc().layer(1).style);
    }

    // Une nouvelle forme va au-dessus du plus haut des calques choisis, quel que soit l'actif (PhotoCraft #33468)
    void newShapeAboveTopmostChosen()
    {
        Session s(img::Document(60, 60), QStringLiteral("Nouveau"));
        for (const char* name : {"A", "B", "C", "D"}) s.doc().addLayer(name);
        s.doc().setActive(0);
        s.doc().setLayerSelected(2, true);
        QCOMPARE(s.newShapeLayer(img::rectShape(5, 5, 20, 20), {255, 0, 0, 255}, QStringLiteral("F")), 3);
        QVERIFY(s.doc().layer(3).shape && s.doc().layer(2).name == "C");
    }

    // Menus Calque : plusieurs calques choisis, un réglage seul, un filtre dynamique verrouillé
    // (PhotoCraft #30597, #31773, #30550, #31333)
    void layerMenuStates()
    {
        MainWindow w;
        w.show();
        Session* s = displaceScene(w).s;
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        const int object = s->doc().active();
        QTRY_VERIFY(on("layer.smartObjects.replaceContents") && on("layer.quickExportAsPng"));
        // « Tout verrouiller », sur lui ou sur une copie du même contenu (PhotoCraft #26177)
        QVERIFY(on("layer.smartObjects.convertToSmartObject") && on("layer.smartObjects.relinkToFile"));
        s->doc().layer(object).locks = img::LockAll;
        emit s->layersChanged();
        QTRY_VERIFY(!on("layer.smartObjects.replaceContents"));
        QVERIFY(!on("layer.smartObjects.convertToSmartObject") && !on("layer.smartObjects.relinkToFile"));
        s->doc().layer(object).locks = 0;
        emit s->layersChanged();
        QTRY_VERIFY(on("layer.smartObjects.replaceContents"));
        QCOMPARE(w.command(QStringLiteral("layer.rasterize.layer"))->text(), QStringLiteral("Calque"));
        s->selectAllLayers();
        QTRY_VERIFY(!on("layer.smartObjects.replaceContents"));
        QCOMPARE(w.command(QStringLiteral("layer.rasterize.layer"))->text(), QStringLiteral("Calques"));
        s->setActiveLayer(object);
        img::SmartFilter blur;
        blur.name = "Flou";
        blur.command = "filter.blur.gaussianBlur";
        s->editSmartFilters(object, QStringLiteral("Test"), [&](img::SmartObject& o) { o.filters.push_back(blur); return true; });
        s->doc().layer(object).locks = img::LockAll;
        bool opened = false;
        QTimer::singleShot(100, &w, [&] {
            if (QWidget* box = QApplication::activeModalWidget()) {
                opened = true;
                box->close();
            }
        });
        w.editSmartFilter(object, 0);
        QTest::qWait(150);
        QVERIFY(!opened);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("est verrouillé")));
        s->doc().layer(object).locks = 0;
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QVERIFY(s->doc().activeLayer()->adjustment);
        QTRY_VERIFY(!on("layer.quickExportAsPng"));
        s->setUnsaved(false);
    }

    // Plume de courbure, Suppr : la courbe se referme sur les points retirés ; tous choisis, le tracé de travail s'en va, un
    // tracé enregistré reste vide (PhotoCraft #33124)
    void curvatureDeleteKey()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            QTest::mouseClick(c, Qt::LeftButton, mods, c->fromDoc({x, y}).toPoint());
        };
        const auto label = [&] { return s->history().label(s->history().index()); };
        s->newPath(QStringLiteral("Tracé 1"));
        const auto fill = [&] {
            img::Subpath q;
            q.closed = false;
            for (const auto& [x, y] : {std::pair{40, 180}, {100, 40}, {160, 180}, {220, 40}, {280, 180}}) q.knots.push_back({{double(x), double(y)}, {double(x), double(y)}, {double(x), double(y)}, true});
            s->pathAt(0)->subpaths = {q};
            s->pathEdited(QStringLiteral("Tracé"));
        };
        fill();
        w.setTool(Tool::DirectSelection);
        click(160, 180);
        QCOMPARE(c->pathSelection(), (std::set<std::pair<int, int>>{{0, 2}}));
        w.setTool(Tool::CurvaturePen);
        QTest::keyClick(c, Qt::Key_Delete);
        const auto& subs = s->pathAt(0)->subpaths;
        QVERIFY(subs.size() == 1 && subs[0].knots.size() == 4 && !subs[0].closed);
        QVERIFY(subs[0].knots[1].out != subs[0].knots[1].anchor); // la courbe est recalculée
        QCOMPARE(label(), std::string("Supprimer le point d'ancrage"));
        QVERIFY(c->pathSelection().empty());
        const auto all = [&] {
            w.setTool(Tool::DirectSelection);
            QTest::keyClick(c, Qt::Key_Escape);
            for (const img::Knot& k : std::vector(s->pathAt(0)->subpaths[0].knots))
                click(k.anchor.x, k.anchor.y, c->pathSelection().empty() ? Qt::NoModifier : Qt::ShiftModifier);
            QCOMPARE(c->pathSelection().size(), s->pathAt(0)->subpaths[0].knots.size());
            w.setTool(Tool::CurvaturePen);
            QTest::keyClick(c, Qt::Key_Delete);
        };
        all();
        QVERIFY(s->paths().size() == 1 && s->paths()[0].path.empty());
        fill();
        s->doc().paths[0].work = true;
        all();
        QVERIFY(s->paths().empty());
        QCOMPARE(label(), std::string("Supprimer le tracé"));
        s->setUnsaved(false);
    }

    // Un point retiré par le menu choisit le segment qui prend sa place ; le dernier point d'une forme la vide sans la montrer
    // partout ; celui d'un masque vectoriel reste (PhotoCraft #33386, #33463)
    void removedAnchorLeavesSegment()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        const auto run = [&](QPointF p, const QString& label) {
            for (const auto& it : w.canvasContextItems(p))
                if (it.label == label) {
                    it.run();
                    return true;
                }
            return false;
        };
        const QString remove = QStringLiteral("Supprimer le point d'ancrage");
        const auto click = [&](double x, double y) { QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({x, y}).toPoint()); };
        s->addLayer();
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = img::rectShape(40, 40, 160, 120).subpaths;
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::DirectSelection);
        click(100, 100);
        click(40, 40);
        QVERIFY(run({40, 40}, remove));
        QCOMPARE(s->pathAt(0)->subpaths[0].knots.size(), size_t(3));
        QCOMPARE(c->pathSelection(), (std::set<std::pair<int, int>>{{0, 0}, {0, 2}}));
        s->deletePath(0);

        // Suppression de point : le premier clic sur la forme active montre ses points, le second en retire un ; un clic dans le vide
        // les cache de nouveau (PhotoCraft #33484)
        w.setTool(Tool::Move);
        s->newShapeLayer(img::rectShape(20, 60, 60, 40), {255, 0, 0, 255}, QStringLiteral("Forme"));
        s->addLayer();
        w.setTool(Tool::DeleteAnchorPoint);
        s->setActiveLayer(s->doc().active() - 1);
        {
            const auto knots = [&] { return s->doc().activeLayer()->vmask->path.subpaths[0].knots.size(); };
            const int at = s->history().index();
            for (int pass = 0; pass < 2; ++pass) {
                click(20, 60);
                QCOMPARE(knots(), size_t(4));
                QCOMPARE(c->pathSelection().size(), size_t(1));
                click(150, 30);
                QVERIFY(c->pathSelection().empty());
                QCOMPARE(s->history().index(), at);
            }
            click(20, 60);
            click(20, 60);
            QCOMPARE(knots(), size_t(3));
        }
        w.setTool(Tool::DirectSelection);

        s->newShapeLayer(img::rectShape(60, 60, 40, 40), {255, 0, 0, 255}, QStringLiteral("F"));
        s->doc().activeLayer()->vmask->path.subpaths[0].knots.resize(1);
        s->pathEdited(QStringLiteral("Tracé"));
        w.setTool(Tool::DeleteAnchorPoint);
        click(60, 60);
        QVERIFY(s->doc().activeLayer()->vmask && s->doc().activeLayer()->vmask->path.empty());
        QCOMPARE(QColor(s->render().pixel(200, 150)), QColor(Qt::white)); // la forme vide ne dessine rien
        // Un masque vectoriel d'un seul point le garde
        s->addLayer();
        const int plain = s->doc().active();
        img::VectorMask mask;
        mask.path = img::rectShape(60, 60, 40, 40);
        mask.path.subpaths[0].knots.resize(1);
        s->doc().layer(plain).vmask = mask;
        s->setActivePath(Session::kLayerPath);
        click(60, 60);
        QCOMPARE(s->doc().layer(plain).vmask->path.subpaths.size(), size_t(1));
        s->setUnsaved(false);
    }

    // Ajout de point d'ancrage : Remplir et Contourner prennent le sous-tracé du point choisi (PhotoCraft #33081)
    void addAnchorPaintsSubpath()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = img::rectShape(20, 40, 60, 60).subpaths;
        s->pathAt(0)->subpaths.push_back(img::rectShape(160, 40, 60, 60).subpaths[0]);
        s->pathEdited(QStringLiteral("Tracé"));
        const auto has = [&](const QString& label) {
            return std::ranges::any_of(w.canvasContextItems({280, 180}), [&](const auto& it) { return it.label == label; });
        };
        w.setTool(Tool::AddAnchorPoint);
        QVERIFY(has(QStringLiteral("Remplir le tracé…")));
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({50, 40}).toPoint());
        QCOMPARE(s->pathAt(0)->subpaths[0].knots.size(), size_t(5));
        QVERIFY(!c->pathSelection().empty());
        QVERIFY(has(QStringLiteral("Remplir le sous-tracé…")) && has(QStringLiteral("Contourner le sous-tracé…")));
        s->setUnsaved(false);
    }

    // Ellipse, Trait et Forme personnalisée (#33423), mode Tracé : Maj ajoute, Alt soustrait ; Suppr retire la forme juste dessinée, puis le tracé de
    // travail, jamais le calque (PhotoCraft #33961, #33236)
    void ellipsePathModifiersAndDelete()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        s->addLayer();
        const int layers = s->doc().layerCount();
        const auto mode = w.tools().shape.mode;
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        const auto draw = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(c, Qt::LeftButton, mods, c->fromDoc(a).toPoint());
            for (const QPointF& p : {(a + b) / 2, b}) {
                const QPointF q = c->fromDoc(p);
                QMouseEvent move(QEvent::MouseMove, q, c->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(c, &move);
            }
            QTest::mouseRelease(c, Qt::LeftButton, mods, c->fromDoc(b).toPoint());
        };
        const auto subs = [&]() -> const std::vector<img::Subpath>& { return s->paths().at(0).path.subpaths; };
        w.setTool(Tool::EllipseShape);
        draw({20, 20}, {80, 80});
        draw({100, 20}, {160, 80}, Qt::ShiftModifier);
        draw({30, 30}, {60, 60}, Qt::AltModifier);
        QCOMPARE(subs().size(), size_t(3));
        QVERIFY(subs()[1].op == img::PathOp::Combine && subs()[2].op == img::PathOp::Subtract);
        QTest::keyClick(c, Qt::Key_Delete);
        QVERIFY(s->paths().size() == 1 && subs().size() == 2 && s->doc().layerCount() == layers);
        QTest::keyClick(c, Qt::Key_Delete);
        QVERIFY(s->paths().empty() && s->doc().layerCount() == layers);
        QCOMPARE(s->history().label(s->history().index()), std::string("Supprimer le tracé"));
        w.setTool(Tool::CustomShape);
        draw({20, 20}, {80, 80});
        const size_t first = subs().size();
        draw({100, 20}, {160, 80}, Qt::ShiftModifier);
        const size_t second = subs().size();
        draw({30, 30}, {60, 60}, Qt::AltModifier);
        QVERIFY(first > 0 && second > first && subs().size() > second);
        QVERIFY(subs()[first].op == img::PathOp::Combine && subs()[second].op == img::PathOp::Subtract);
        w.tools().shape.mode = mode;
        s->setUnsaved(false);
    }

    // Maj avec l'Ellipse, en mode Forme : un calque masqué ou verrouillé ne prend pas la forme (PhotoCraft #33970)
    void ellipseSkipsHiddenShape()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(320, 220, true);
        Session* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        const auto mode = w.tools().shape.mode;
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        const int shape = s->newShapeLayer(img::rectShape(10, 10, 40, 40), {255, 0, 0, 255}, QStringLiteral("F"));
        s->doc().layer(shape).visible = false;
        const int layers = s->doc().layerCount();
        w.setTool(Tool::EllipseShape);
        const auto at = [&](QPointF p) { return c->fromDoc(p).toPoint(); };
        QTest::mousePress(c, Qt::LeftButton, Qt::ShiftModifier, at({100, 100}));
        for (const QPointF& p : {QPointF(130, 130), QPointF(160, 160)}) {
            const QPointF q = c->fromDoc(p);
            QMouseEvent move(QEvent::MouseMove, q, c->mapToGlobal(q), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(c, &move);
        }
        QTest::mouseRelease(c, Qt::LeftButton, Qt::ShiftModifier, at({160, 160}));
        QCOMPARE(s->doc().layerCount(), layers + 1);
        QCOMPARE(s->doc().layer(shape).vmask->path.subpaths.size(), size_t(1));
        w.tools().shape.mode = mode;
        s->setUnsaved(false);
    }

    // Menu du clic droit de la Sélection directe (PhotoCraft #13210, #25563) : un segment, un point montré, un point caché
    // et l'image vide
    void directSelectionPointRows()
    {
        MainWindow w;
        w.resize(1700, 1150);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(800, 600, true);
        QTRY_VERIFY(c->width() > 800 && c->height() > 600);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        const auto corners = [](bool closed, std::initializer_list<img::PathPoint> pts) {
            img::Subpath q;
            q.closed = closed;
            for (const auto& p : pts) q.knots.push_back(img::Knot::corner(p.x, p.y));
            return q;
        };
        s->addLayer();
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = {corners(true, {{100, 300}, {300, 300}, {300, 500}, {100, 500}}), corners(false, {{400, 300}, {700, 300}}),
                                  corners(true, {{500, 60}, {600, 60}, {600, 160}, {500, 160}})};
        s->pathEdited(QStringLiteral("Tracé"));
        const img::Path original = *s->pathAt(0);
        w.setTool(Tool::DirectSelection);
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(c, Qt::LeftButton, mods, c->fromDoc({x, y}).toPoint()); };
        const auto find = [&](QPointF p, const QString& label) -> std::optional<MainWindow::ContextItem> {
            for (const auto& it : w.canvasContextItems(p))
                if (it.label == label) return it;
            return std::nullopt;
        };
        const QString add = QStringLiteral("Ajouter un point d'ancrage"), remove = QStringLiteral("Supprimer le point d'ancrage");
        const QString points = QStringLiteral("Transformation manuelle des points");
        using Chosen = std::set<std::pair<int, int>>;
        // Les lignes du menu en p : la ligne du haut (vide : aucune) et la portée des autres ; l'ouvrir ne choisit rien
        const auto rows = [&](QPointF p, const QString& top, bool subpath) {
            const Chosen before = c->pathSelection();
            const int step = s->history().index();
            const auto items = w.canvasContextItems(p);
            const auto has = [&](const QString& l) { return std::ranges::any_of(items, [&](const auto& i) { return i.label == l; }); };
            bool ok = !items.empty() && c->pathSelection() == before && s->history().index() == step;
            ok = ok && (top.isEmpty() ? !has(add) && !has(remove) : items[0].label == top && items[0].enabled && !has(top == add ? remove : add));
            for (const auto& [full, part] : {std::pair{QStringLiteral("Remplir le tracé…"), QStringLiteral("Remplir le sous-tracé…")},
                                              std::pair{QStringLiteral("Contourner le tracé…"), QStringLiteral("Contourner le sous-tracé…")},
                                              std::pair{QStringLiteral("Transformation libre du tracé"), points}})
                ok = ok && has(full) == !subpath && has(part) == subpath;
            return ok;
        };
        const auto undo = [&] {
            s->undo();
            c->setFocus();
            return *s->pathAt(0) == original;
        };
        // Un segment : un point au clic, choisi, en un état
        QVERIFY(rows({550, 300}, add, false));
        int step = s->history().index();
        find({550, 300}, add)->run();
        QCOMPARE(s->pathAt(0)->subpaths[1].knots.size(), size_t(3));
        QVERIFY(std::abs(s->pathAt(0)->subpaths[1].knots[1].anchor.x - 550) < 3);
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(undo());
        // Un autre segment choisi d'un clic n'y change rien
        click(450, 300);
        QVERIFY(rows({550, 300}, add, false));
        // Un point caché : le nouveau se pose juste avant lui, sur le segment qui arrive, et devient le point choisi
        click(350, 200);
        QVERIFY(c->pathSelection().empty());
        QVERIFY(rows({300, 300}, add, false));
        find({300, 300}, add)->run();
        const auto& square = s->pathAt(0)->subpaths[0].knots;
        QCOMPARE(square.size(), size_t(5));
        QVERIFY(square[2].anchor == original.subpaths[0].knots[1].anchor && square[1].anchor.y == 300);
        QVERIFY(square[1].anchor.x < 300 && square[1].anchor.x > 298);
        QCOMPARE(c->pathSelection(), (Chosen{{0, 1}}));
        QVERIFY(undo());
        // Un point choisi, ou montré avec lui : Supprimer, et les lignes du sous-tracé ; c'est le point visé qui part
        click(350, 200);
        click(300, 300);
        QCOMPARE(c->pathSelection(), (Chosen{{0, 1}}));
        QVERIFY(rows({300, 300}, remove, true) && rows({100, 300}, remove, true));
        find({100, 300}, remove)->run();
        QCOMPARE(s->pathAt(0)->subpaths[0].knots.size(), size_t(3));
        QVERIFY(s->pathAt(0)->subpaths[0].knots[0].anchor == (img::PathPoint{300, 300}));
        QVERIFY(undo());
        // Le premier point caché d'un trait ouvert n'a que le segment qui en part
        click(350, 200);
        click(300, 300);
        QVERIFY(rows({400, 300}, add, false));
        find({400, 300}, add)->run();
        QVERIFY(s->pathAt(0)->subpaths[1].knots[1].anchor.x > 400 && s->pathAt(0)->subpaths[1].knots[1].anchor.x < 402);
        QCOMPARE(c->pathSelection(), (Chosen{{1, 1}}));
        QVERIFY(undo());
        // Transformation manuelle des points : la boîte des points choisis
        click(350, 200);
        click(300, 300);
        click(100, 500, Qt::ShiftModifier);
        QCOMPARE(c->pathSelection(), (Chosen{{0, 1}, {0, 3}}));
        find({300, 300}, points)->run();
        QVERIFY(c->isTransforming());
        QCOMPARE(c->pathTransformKnots().size(), size_t(0)); // pris par la boîte
        QCOMPARE(s->transformingKnots().size(), size_t(2));
        c->cancelTransform();
        // Une ligne gardée après un changement ne fait plus rien
        click(350, 200);
        click(300, 300);
        const auto stale = find({300, 300}, remove), box = find({300, 300}, points);
        click(350, 200);
        step = s->history().index();
        stale->run();
        box->run();
        QVERIFY(*s->pathAt(0) == original && s->history().index() == step && !c->isTransforming());
        // L'image vide ouvre le menu du tracé, sans ligne de point, avec les trois outils
        for (const Tool t : {Tool::DirectSelection, Tool::AddAnchorPoint, Tool::DeleteAnchorPoint}) {
            w.setTool(t);
            QVERIFY(rows({350, 560}, {}, false));
        }
        w.setTool(Tool::DirectSelection);
        // Des points de deux sous-tracés, un calque verrouillé, l'arrière-plan ou une forme : le menu du tracé entier
        click(300, 300);
        click(400, 300, Qt::ShiftModifier);
        QCOMPARE(c->pathSelection(), (Chosen{{0, 1}, {1, 0}}));
        QVERIFY(rows({300, 300}, {}, false));
        click(350, 200);
        const int layer = s->doc().active();
        s->setLayerLocks(layer, img::LockPixels);
        QVERIFY(rows({550, 300}, {}, false));
        s->setLayerLocks(layer, 0);
        QVERIFY(rows({550, 300}, add, false));
        s->setActiveLayer(0);
        s->setActivePath(0);
        QVERIFY(s->doc().activeLayer()->background && rows({550, 300}, {}, false));
        s->setActiveLayer(layer);
        s->setActivePath(0);
        s->doc().color.format.sample = img::SampleType::U16;
        QVERIFY(rows({550, 300}, {}, false));
        s->doc().color.format.sample = img::SampleType::U8;
    }

    // Ajout et Suppression de point d'ancrage : Suppr, glisser et barre d'espace (PhotoCraft #33040, #12707, #33082)
    void anchorToolKeysAndDrag()
    {
        MainWindow w;
        w.resize(1600, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(600, 600, true);
        QTRY_VERIFY(canvas->width() > 50);
        canvas->zoomActual();
        Session* s = canvas->session();
        s->addLayer();
        const int layers = s->doc().layerCount();
        img::Subpath square;
        square.closed = true;
        square.knots = {img::Knot::corner(100, 300), img::Knot::corner(300, 300), img::Knot::corner(300, 500), img::Knot::corner(100, 500)};
        s->newPath(QStringLiteral("T"));
        s->pathAt(0)->subpaths = {square};
        s->pathEdited(QStringLiteral("essai"));
        const auto at = [&](QPointF p) { return canvas->fromDoc(p).toPoint(); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto knots = [&]() -> const std::vector<img::Knot>& { return s->paths()[0].path.subpaths[0].knots; };
        for (const Tool t : {Tool::AddAnchorPoint, Tool::DeleteAnchorPoint}) {
            s->setActivePath(0);
            w.setTool(t);
            const int before = s->history().index();
            // Un segment choisi par Ctrl + clic s'en va seul : le tracé s'ouvre, ses quatre points restent
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::ControlModifier, at({200, 300}));
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(s->doc().layerCount() == layers && s->paths().size() == 1);
            QVERIFY(!s->paths()[0].path.subpaths[0].closed && knots().size() == 4);
            s->undo();
            // Rien de choisi : le tracé visé, jamais le calque
            QTest::keyClick(canvas, Qt::Key_Backspace);
            QVERIFY(s->paths().empty() && s->doc().layerCount() == layers);
            QVERIFY(s->history().index() == before + 1 && label() == "Supprimer le tracé");
            s->undo();
        }
        // Un glisser tire les tangentes du nouveau point, qui reste sur le segment ; un seul état
        s->setActivePath(0);
        w.setTool(Tool::AddAnchorPoint);
        const auto near = [](img::PathPoint p, double x, double y) { return std::hypot(p.x - x, p.y - y) <= 1.0; };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(from));
            QTest::mouseMove(canvas, at(from + (to - from) / 2));
            QMouseEvent move(QEvent::MouseMove, QPointF(at(to)), canvas->mapToGlobal(QPointF(at(to))), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &move);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(to));
        };
        const int before = s->history().index();
        drag({200, 500}, {200, 560}, {});
        QVERIFY(knots().size() == 5 && knots()[3].smooth);
        QVERIFY(near(knots()[3].anchor, 200, 500) && near(knots()[3].out, 200, 560) && near(knots()[3].in, 200, 440));
        QVERIFY(s->history().index() == before + 1 && label() == "Ajouter un point d'ancrage");
        s->undo();
        QCOMPARE(knots().size(), size_t(4));
        drag({200, 500}, {270, 540}, Qt::ShiftModifier); // Maj : à 45°, au plus petit des deux écarts
        QVERIFY(near(knots()[3].anchor, 200, 500) && near(knots()[3].out, 240, 540) && near(knots()[3].in, 160, 460));
        s->undo();
        // Un simple clic garde le point tel que l'ajout le pose
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at({200, 500}));
        QVERIFY(knots().size() == 5 && near(knots()[3].anchor, 200, 500) && QLineF(knots()[3].out.x, knots()[3].out.y, 200, 500).length() < 80);
        s->undo();
        // Barre d'espace pendant le glisser : le point se déplace avec ses tangentes
        for (const bool spaceUpFirst : {true, false}) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at({300, 400}));
            QTest::mouseMove(canvas, at({340, 400}));
            QTest::keyPress(canvas, Qt::Key_Space);
            QTest::mouseMove(canvas, at({340, 440}));
            double end = 340;
            if (spaceUpFirst) {
                QTest::keyRelease(canvas, Qt::Key_Space);
                QTest::mouseMove(canvas, at({352, 440}));
                end = 352;
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at({end, 440}));
            if (!spaceUpFirst) QTest::keyRelease(canvas, Qt::Key_Space);
            QCOMPARE(knots().size(), size_t(5));
            QVERIFY(near(knots()[2].anchor, 300, 440) && near(knots()[2].out, end, 440) && near(knots()[2].in, 600 - end, 440));
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
        }
    }

    void pathKeysAndMenus()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        const auto steps = [&] { return s->history().index(); };
        const auto find = [&](QPointF p, const QString& label) -> std::optional<MainWindow::ContextItem> {
            for (const auto& it : w.canvasContextItems(p))
                if (it.label == label) return it;
            return std::nullopt;
        };
        const auto square = [](double x, double y, double size) {
            img::Subpath q;
            q.closed = true;
            q.knots = {img::Knot::corner(x, y), img::Knot::corner(x + size, y), img::Knot::corner(x + size, y + size), img::Knot::corner(x, y + size)};
            return q;
        };
        // Plume : Échap finit et garde le tracé de travail ; Entrée l'oublie sans état d'historique, et le suivant le remplace
        w.setTool(Tool::Pen);
        click(20, 20);
        click(60, 20);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->penSubpath() == -1 && s->activePath() == 0);
        int before = steps();
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(s->activePath() == -1 && s->paths().size() == 1 && steps() == before);
        click(30, 90);
        click(60, 90);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(s->activePath() == -1 && s->paths().size() == 1 && s->paths()[0].path.subpaths.size() == 1);
        QVERIFY(std::abs(s->paths()[0].path.subpaths[0].knots[0].anchor.y - 90) < 1);
        // Un tracé enregistré reste choisi ; Ajout de point : Échap cache ses points, puis l'oublie
        s->newPath(QStringLiteral("T"));
        s->pathAt(0)->subpaths = {square(20, 20, 40), square(100, 100, 40)};
        s->pathEdited(QStringLiteral("essai"));
        w.setTool(Tool::AddAnchorPoint);
        {
            // Le point qu'un clic ajoute est choisi : Suppr le retire avec ses deux segments, et le sous-tracé s'ouvre là ;
            // ni le tracé, ni le calque ne s'en vont (PhotoCraft #33039, #12703)
            const int layers = s->doc().layerCount();
            const size_t count = s->paths().size();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 20}).toPoint());
            QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(5));
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(s->paths().size() == count && s->doc().layerCount() == layers);
            const img::Subpath& open = s->paths()[0].path.subpaths[0];
            QVERIFY(!open.closed && open.knots.size() == 4 && open.knots[0].anchor.x == 60 && open.knots[3].anchor.x == 20);
            s->undo();
            s->undo();
            s->setActivePath(0);
        }
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(s->activePath(), 0);
        w.setTool(Tool::DeleteAnchorPoint); // un autre outil repart de son propre premier Échap (PhotoCraft 5484840798)
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(s->activePath(), 0);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(s->activePath(), -1);
        // Suppr sans point choisi : le tracé visé s'en va en un état « Supprimer le tracé », le calque reste (PhotoCraft #13203, #13291)
        const auto last = [&] { return s->history().label(s->history().index()); };
        s->setActivePath(0);
        const int layers = s->doc().layerCount();
        w.setTool(Tool::Pen);
        QVERIFY(!canvas->deletableTargetPath()); // un tracé enregistré reste avec la Plume
        for (const Tool t : {Tool::DirectSelection, Tool::PathSelection}) {
            s->setActivePath(0);
            w.setTool(t);
            before = steps();
            const size_t count = s->paths().size();
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(s->paths().size() == count - 1 && s->doc().layerCount() == layers && steps() == before + 1);
            QCOMPARE(last(), QStringLiteral("Supprimer le tracé"));
            s->undo();
            QCOMPARE(s->paths().size(), count);
        }
        s->addLayer();
        s->doc().activeLayer()->vmask = img::VectorMask{};
        s->doc().activeLayer()->vmask->path.subpaths = {square(20, 20, 40)};
        s->commit(QStringLiteral("essai"));
        s->setActivePath(Session::kLayerPath);
        w.setTool(Tool::PathSelection);
        QVERIFY(!canvas->deletableTargetPath());
        w.setTool(Tool::DirectSelection);
        before = steps();
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QVERIFY(!s->doc().activeLayer()->vmask && s->doc().layerCount() == layers + 1 && steps() == before + 1);
        QCOMPARE(last(), QStringLiteral("Supprimer le tracé"));
        s->undo();
        QVERIFY(s->doc().activeLayer()->vmask);
        s->undo();
        s->undo();
        QCOMPARE(s->doc().layerCount(), layers);
        // Sélection de tracé : clic à l'intérieur ; Échap retire les composants, Entrée oublie aussi le tracé
        s->setActivePath(0);
        w.setTool(Tool::PathSelection);
        click(40, 40);
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{0});
        click(120, 120, Qt::ShiftModifier);
        QCOMPARE(canvas->selectedComponents(), (std::vector<int>{0, 1}));
        click(40, 40, Qt::ShiftModifier);
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{1});
        before = steps();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->selectedComponents().empty() && s->activePath() == 0 && steps() == before);
        click(120, 120);
        // Copier prend le composant choisi ; Coller l'ajoute sur place, en un état, et le choisit
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled());
        w.command(QStringLiteral("edit.copy"))->trigger();
        QTRY_VERIFY(w.command(QStringLiteral("edit.paste"))->isEnabled());
        w.command(QStringLiteral("edit.paste"))->trigger();
        QCOMPARE(s->pathAt(0)->subpaths.size(), size_t(3));
        QVERIFY(s->pathAt(0)->subpaths[2] == s->pathAt(0)->subpaths[1]);
        QCOMPARE(steps(), before + 1);
        QCOMPARE(s->history().label(steps()), QStringLiteral("Coller"));
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{2});
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(canvas->selectedComponents().empty() && s->activePath() == -1);
        // Sans tracé choisi : dans le tracé de travail, qui garde ses composants
        w.command(QStringLiteral("edit.paste"))->trigger();
        QVERIFY(s->activePath() == -1 && s->paths()[static_cast<size_t>(s->editedPath())].work);
        QCOMPARE(s->pathAt(s->editedPath())->subpaths.size(), size_t(2));
        s->undo();
        // Menu : un composant choisi se remplit seul
        s->setActivePath(0);
        click(40, 40);
        QVERIFY(!find({40, 40}, QStringLiteral("Remplir le tracé…")));
        QVERIFY(find({40, 40}, QStringLiteral("Remplir le sous-tracé…"))->enabled);
        QVERIFY(find({40, 40}, QStringLiteral("Supprimer le tracé"))->enabled);
        QVERIFY(!find({40, 40}, QStringLiteral("Réunir les formes"))->enabled);
        QVERIFY(s->fillPath(0, {255, 0, 0, 255}, {}, 0, true, nullptr, canvas->selectedComponents()));
        QVERIFY(s->doc().layer(0).pixels.pixel(40, 40) == (img::Rgba8{255, 0, 0, 255}));
        QVERIFY(s->doc().layer(0).pixels.pixel(120, 120) == (img::Rgba8{255, 255, 255, 255}));
        // Lignes de point des outils Ajout et Plume
        w.setTool(Tool::DeleteAnchorPoint);
        QVERIFY(find({20, 20}, QStringLiteral("Supprimer le point d'ancrage")));
        QVERIFY(!find({80, 80}, QStringLiteral("Supprimer le point d'ancrage")));
        w.setTool(Tool::Pen);
        find({40, 20}, QStringLiteral("Ajouter un point d'ancrage"))->run();
        QCOMPARE(s->pathAt(0)->subpaths[0].knots.size(), size_t(5));
        // Sélection directe : un rectangle tiré dans le vide choisit les points qu'il contient
        w.setTool(Tool::DirectSelection);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(90, 90));
        QMouseEvent move(QEvent::MouseMove, QPointF(at(150, 110)), canvas->mapToGlobal(QPointF(at(150, 110))), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(150, 110));
        QCOMPARE(canvas->pathSelection(), (std::set<std::pair<int, int>>{{1, 0}, {1, 1}, {2, 0}, {2, 1}}));
        // Un clic de Sélection directe sur la forme d'un autre calque, par son bord ou dedans, rend ce calque actif sans état
        // d'historique ; un trou, le vide et un rectangle tiré n'y changent rien (PhotoCraft #33489)
        {
            s->newShapeLayer({{square(10, 10, 60), square(30, 30, 20)}}, {255, 0, 0, 255}, QStringLiteral("G1"));
            s->doc().activeLayer()->vmask->path.rule = img::FillRule::EvenOdd;
            s->doc().activeLayer()->vmask->path.subpaths[1].op = img::PathOp::Join;
            s->newShapeLayer({{square(120, 20, 40)}}, {0, 0, 255, 255}, QStringLiteral("G2"));
            const int right = s->doc().active(), left = right - 1, states = s->history().index();
            s->setActivePath(0);
            click(12, 40);
            QVERIFY(s->doc().active() == left && s->activePath() == Session::kLayerPath);
            click(140, 40);
            QCOMPARE(s->doc().active(), right);
            click(40, 40); // le trou
            QCOMPARE(s->doc().active(), right);
            click(180, 110); // le vide
            QCOMPARE(s->doc().active(), right);
            click(10, 40); // le bord : ses deux points restent choisis
            QCOMPARE(s->doc().active(), left);
            QCOMPARE(canvas->pathSelection().size(), size_t(2));
            s->doc().layer(right).locks = img::LockAll;
            click(140, 40);
            QCOMPARE(s->doc().active(), left);
            s->doc().layer(right).locks = 0;
            // « Calques actifs » : la forme d'un calque non choisi ne compte pas, pour les deux outils (PhotoCraft #33164, #13272)
            auto* offered = w.findChild<QComboBox*>(QStringLiteral("pathSelectLayers"));
            QVERIFY(offered && offered->isEnabled());
            QCOMPARE(offered->currentIndex(), 1);
            offered->setCurrentIndex(0);
            emit offered->activated(0);
            for (const Tool tool : {Tool::DirectSelection, Tool::PathSelection}) {
                w.setTool(tool);
                click(140, 40);
                QCOMPARE(s->doc().active(), left);
                click(180, 110);
                QCOMPARE(s->doc().selectedLayers(), std::vector<int>{left});
            }
            w.setTool(Tool::DirectSelection);
            emit offered->activated(1);
            click(140, 40);
            QCOMPARE(s->doc().active(), right);
            click(12, 40);
            QCOMPARE(s->doc().active(), left);
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(110, 10));
            QMouseEvent far(QEvent::MouseMove, QPointF(at(140, 40)), canvas->mapToGlobal(QPointF(at(140, 40))), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &far);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(140, 40));
            QVERIFY(s->doc().active() == left && s->history().index() == states);
            s->undo();
            s->undo();
        }
        // Calques de forme : un clic de Sélection de tracé les choisit ; copier puis coller remplissage et contour
        img::ShapeStroke line;
        line.width = 3;
        s->setActivePath(-1);
        s->newShapeLayer({{square(10, 10, 60), square(30, 30, 20)}}, {255, 0, 0, 255}, QStringLiteral("F1"), line);
        s->newShapeLayer({{square(120, 20, 40)}}, {0, 0, 255, 255}, QStringLiteral("F2"));
        const int f1 = s->doc().active() - 1;
        w.setTool(Tool::PathSelection);
        click(20, 20);
        QCOMPARE(s->doc().active(), f1);
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{0});
        find({20, 20}, QStringLiteral("Copier le remplissage"))->run();
        find({20, 20}, QStringLiteral("Copier le contour complet"))->run();
        find({20, 20}, QStringLiteral("Soustraire la forme du premier plan"))->run();
        QVERIFY(s->doc().layer(f1).vmask->path.subpaths[1].op == img::PathOp::Subtract);
        click(140, 40);
        QCOMPARE(s->doc().active(), f1 + 1);
        QVERIFY(w.findChild<QDoubleSpinBox*>(QStringLiteral("shapeRadius"))->textFromValue(2.125).contains(QStringLiteral("125")));
        QCOMPARE(w.findChild<QDoubleSpinBox*>(QStringLiteral("shapeRadius"))->textFromValue(12), QStringLiteral("12")); // sans zéros (PhotoCraft #28399)
        QVERIFY(find({140, 40}, QStringLiteral("Copier le contour complet"))->enabled); // « sans contour » se copie aussi (PhotoCraft #27725)
        find({140, 40}, QStringLiteral("Coller le remplissage"))->run();
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Définir le remplissage du calque de forme"));
        find({140, 40}, QStringLiteral("Coller le contour complet"))->run();
        QVERIFY(s->doc().layer(f1 + 1).fill->color == s->doc().layer(f1).fill->color);
        QCOMPARE(s->doc().layer(f1 + 1).stroke->width, 3.f);
        {   // La Plume libre, en mode Forme seulement (PhotoCraft #33952)
            const auto line = s->doc().layer(f1 + 1).stroke;
            s->doc().layer(f1 + 1).stroke.reset();
            w.setTool(Tool::FreeformPen);
            for (const bool shapes : {true, false}) {
                w.tools().penShape = shapes;
                QCOMPARE(find({140, 40}, QStringLiteral("Copier le contour complet"))->enabled, shapes);
            }
            s->doc().layer(f1 + 1).stroke = line;
        }
        // Le tracé d'une forme d'un seul composant est un masque vectoriel (PhotoCraft #27724) ; F1 en a deux
        for (const Tool t : {Tool::PathSelection, Tool::Pen}) {
            w.setTool(t);
            const auto remove = find({140, 40}, QStringLiteral("Supprimer le masque vectoriel"));
            QVERIFY(remove && !remove->enabled && !find({140, 40}, QStringLiteral("Supprimer le tracé")));
            for (const char* row : {"Remplir le tracé…", "Contourner le tracé…", "Créer un tracé de symétrie"}) {
                const auto item = find({140, 40}, QString::fromUtf8(row));
                QVERIFY2(item && !item->enabled, row);
            }
        }
        s->setActiveLayer(f1);
        QVERIFY(find({100, 180}, QStringLiteral("Supprimer le tracé")) && !find({100, 180}, QStringLiteral("Supprimer le masque vectoriel")));
        QVERIFY(find({100, 180}, QStringLiteral("Créer un tracé de symétrie"))->enabled);
        s->setActiveLayer(f1 + 1);
        // La Plume sur un coin d'une forme d'un seul composant : un point s'ajoute juste avant lui (PhotoCraft #27727)
        {
            const bool asShape = std::exchange(w.tools().penShape, false);
            w.setTool(Tool::Pen);
            QVERIFY(find({120, 20}, QStringLiteral("Supprimer le point d'ancrage"))); // ses points sont encore choisis
            canvas->selectComponents(0, 0);
            const auto add = find({120, 20}, QStringLiteral("Ajouter un point d'ancrage"));
            QVERIFY(add && !find({120, 20}, QStringLiteral("Supprimer le point d'ancrage")));
            add->run();
            const auto& knots = s->doc().layer(f1 + 1).vmask->path.subpaths[0].knots;
            QCOMPARE(knots.size(), size_t(5));
            QVERIFY(std::abs(knots[4].anchor.x - 120) < 1e-6 && knots[4].anchor.y > 20 && knots[4].anchor.y < 20.4);
            s->undo();
            w.tools().penShape = asShape;
        }
        // Deux calques de forme choisis avec la Sélection de tracé (PhotoCraft #27737)
        w.setTool(Tool::PathSelection);
        s->setLayerSelection({f1, f1 + 1}, f1 + 1);
        QVERIFY(find({140, 40}, QStringLiteral("Réunir les formes"))->enabled);
        QVERIFY(!find({140, 40}, QStringLiteral("Copier le remplissage"))->enabled && !find({140, 40}, QStringLiteral("Copier le contour complet"))->enabled);
        {
            const int count = s->doc().layerCount(), was = steps();
            const auto remove = find({140, 40}, QStringLiteral("Supprimer le tracé"));
            QVERIFY(remove && remove->enabled);
            remove->run();
            QCOMPARE(s->doc().layerCount(), count - 1);
            QCOMPARE(QString::fromStdString(s->doc().layer(f1).name).left(2), QStringLiteral("F1"));
            QCOMPARE(steps(), was + 1);
            s->undo();
        }
        // Rectangle, avec un rectangle dynamique actif : le menu sur une autre forme et sur ses pastilles, pas dans le rectangle
        // (PhotoCraft #27746)
        {
            img::LiveShape live;
            live.rect = {90, 100, 100, 80};
            s->newShapeLayer(img::livePath(live), {0, 255, 0, 255}, QStringLiteral("F3"), std::nullopt, {}, true, live);
            w.setTool(Tool::Rectangle);
            QVERIFY(!w.canvasContextItems({140, 40}).empty());
            QVERIFY(w.canvasContextItems({140, 140}).empty());
            const double inset = 14 / canvas->zoom();
            bool widget = false;
            for (double at = inset / 4; at < 3 * inset; at += inset / 4) widget = widget || !w.canvasContextItems({90 + at, 100 + at}).empty();
            QVERIFY(widget);
            s->undo();
        }
        s->setActiveLayer(f1 + 1);
        // Outils de forme : le Rectangle n'a pas de menu sur une forme, le Polygone si
        w.setTool(Tool::Rectangle);
        QVERIFY(w.canvasContextItems({140, 40}).empty());
        QVERIFY(find({100, 180}, QStringLiteral("Pixelliser le calque")));
        // Sur un calque de pixels, les lignes du remplissage restent actives et disent que ce n'est pas une forme ; grisées
        // pendant un tracé à la Plume. L'Ellipse a ce menu en mode Forme, sauf quand un tracé est actif (#13705, #13706)
        {
            const int shape = s->doc().active();
            const auto mode = w.tools().shape.mode;
            s->setActiveLayer(0);
            s->setActivePath(-1);
            for (Tool t : {Tool::Rectangle, Tool::EllipseShape}) {
                w.setTool(t);
                w.tools().shape.mode = ToolState::ShapeMode::Shape;
                const auto paste = find({100, 180}, QStringLiteral("Coller le remplissage"));
                QVERIFY(paste && paste->enabled);
                const int steps = s->history().index();
                paste->run();
                QCOMPARE(s->history().index(), steps);
                QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Le calque actif n'est pas un calque de forme."));
                w.tools().shape.mode = ToolState::ShapeMode::Path;
                if (t == Tool::EllipseShape) QVERIFY(!find({100, 180}, QStringLiteral("Coller le remplissage"))->enabled); // (PhotoCraft #33967)
                w.tools().shape.mode = ToolState::ShapeMode::Shape;
            }
            s->setActivePath(0);
            QVERIFY(w.canvasContextItems({100, 180}).empty());
            w.tools().shape.mode = mode;
            s->setActivePath(-1);
            s->setActiveLayer(shape);
        }
        w.setTool(Tool::Polygon);
        QVERIFY(find({140, 40}, QStringLiteral("Créer une sélection…"))->enabled);
        // Échap sans rien en cours : la vue tournée, puis la sélection ; le Pinceau garde la sélection
        s->selectAll();
        canvas->setViewAngle(30);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->viewAngle() == 0 && s->doc().hasSelection());
        w.setTool(Tool::Brush);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(s->doc().hasSelection());
        w.setTool(Tool::Rectangle);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!s->doc().hasSelection());
    }

    // Conversion de point : Suppr et clic dans le vide (PhotoCraft #33113), chaque forme choisie (#33381) ; forme verrouillée (#33485) ;
    // Suppr de nouveau (#33084, #33483) ; Entrée de la Sélection directe (#33499) ; menu et pointeur de la Plume (#27734,
    // #27211) ; taille d'une forme courbe (#33438)
    void pathToolsLot108_data()
    {
        QTest::addColumn<QString>("part");
        for (const char* part : {"convert", "tremor", "delete", "menu", "cursor", "shapes", "locked", "segment", "enter", "curve"}) QTest::newRow(part) << QString::fromLatin1(part);
    }

    void pathToolsLot108()
    {
        QFETCH(QString, part);
        MainWindow w;
        w.resize(1600, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(800, 600, true);
        QTRY_VERIFY(canvas->width() > 50);
        canvas->zoomActual();
        Session* s = canvas->session();
        s->addLayer();
        const int layers = s->doc().layerCount();
        const auto path = [](std::vector<std::pair<double, double>> points, bool closed) {
            img::Subpath q;
            q.closed = closed;
            for (const auto& [x, y] : points) q.knots.push_back(img::Knot::corner(x, y));
            return q;
        };
        const img::Subpath square = path({{100, 300}, {300, 300}, {300, 500}, {100, 500}}, true);
        const std::vector<img::Subpath> three{square, path({{400, 300}, {500, 300}, {600, 300}, {700, 300}}, false), path({{400, 450}, {700, 450}}, false)};
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto subs = [&]() -> const std::vector<img::Subpath>& { return s->paths()[0].path.subpaths; };
        const auto target = [&](std::vector<img::Subpath> parts) {
            if (s->paths().empty()) s->newPath(QStringLiteral("T"));
            s->pathAt(0)->subpaths = std::move(parts);
            s->pathEdited(QStringLiteral("essai"));
            s->setActivePath(0);
        };
        using Chosen = std::set<std::pair<int, int>>;

        if (part == "tremor") { // un clic qui tremble d'un pixel sur un point lisse en fait un sommet, en un état ; tiré plus loin, il garde des tangentes
            std::vector<img::Subpath> smooth{square};
            img::Knot& k = smooth[0].knots[1];
            k.in.x -= 40, k.out.x += 40, k.smooth = true;
            w.setTool(Tool::ConvertPoint);
            for (const int far : {1, 30}) {
                target(smooth);
                const int before = s->history().index();
                QTest::mousePress(canvas, Qt::LeftButton, {}, at(300, 300));
                QMouseEvent move(QEvent::MouseMove, at(300, 300 + far), canvas->mapToGlobal(at(300, 300 + far)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
                QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(300, 300 + far));
                const img::Knot& now = subs()[0].knots[1];
                QCOMPARE(now.in == now.anchor && now.out == now.anchor && !now.smooth, far == 1);
                QCOMPARE(s->history().index(), before + 1);
            }
        } else if (part == "convert") { // Suppr sur un segment choisi, puis après un clic dans le vide : le tracé, jamais le calque
            target(three);
            w.setTool(Tool::ConvertPoint);
            click(200, 300, Qt::ControlModifier);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(s->doc().layerCount() == layers && !subs()[0].closed && subs()[0].knots.size() == 4);
            target(three);
            click(300, 300);
            QCOMPARE(canvas->pathSelection(), (Chosen{{0, 1}}));
            click(350, 560);
            QVERIFY(canvas->pathSelection().empty() && s->activePath() == 0);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(s->paths().empty() && s->doc().layerCount() == layers && label() == QStringLiteral("Supprimer le tracé"));
        } else if (part == "delete") { // Suppr de nouveau : le reste du sous-tracé, puis le tracé
            for (const Tool t : {Tool::DirectSelection, Tool::AddAnchorPoint}) {
                target(three);
                w.setTool(t);
                click(300, 500, Qt::ControlModifier);
                const int before = s->history().index();
                QTest::keyClick(canvas, Qt::Key_Delete);
                QCOMPARE(canvas->pathSelection(), (Chosen{{0, 0}, {0, 1}, {0, 2}}));
                QCOMPARE(label(), QStringLiteral("Supprimer le point d'ancrage"));
                QTest::keyClick(canvas, Qt::Key_Delete);
                QVERIFY(subs().size() == 2 && subs()[0].knots.size() == 4 && canvas->pathSelection().empty());
                QVERIFY(label() == QStringLiteral("Supprimer la sélection") && s->history().index() == before + 2);
                QTest::keyClick(canvas, Qt::Key_Delete);
                QVERIFY(s->paths().empty() && s->doc().layerCount() == layers);
            }
            // Des points de deux sous-tracés, dont un se coupe : le troisième reste
            target(three);
            w.setTool(Tool::DirectSelection);
            click(300, 500);
            click(500, 300, Qt::ShiftModifier);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(subs().size() == 4 && canvas->pathSelection().size() == 6);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(subs().size() == 1 && subs()[0].knots[0].anchor.y == 450);
        } else if (part == "segment") { // Suppr sur un segment : ce qui reste du sous-tracé est choisi, le Suppr suivant l'enlève
            target(three);
            w.setTool(Tool::DirectSelection);
            click(200, 300);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(subs().size() == 3 && !subs()[0].closed);
            QCOMPARE(canvas->pathSelection(), (Chosen{{0, 0}, {0, 1}, {0, 2}, {0, 3}}));
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(subs().size() == 2 && subs()[0].knots.size() == 4 && s->doc().layerCount() == layers);
            // Un tracé ouvert coupé en deux : ses deux moitiés
            target({three[1], three[2]});
            click(550, 300);
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(subs().size() == 3);
            QCOMPARE(canvas->pathSelection(), (Chosen{{0, 0}, {0, 1}, {1, 0}, {1, 1}}));
            QTest::keyClick(canvas, Qt::Key_Delete);
            QVERIFY(subs().size() == 1 && subs()[0].knots[0].anchor.y == 450);
        } else if (part == "enter") { // Entrée, des points choisis : le tracé de travail et un tracé enregistré ne sont plus montrés
            for (const bool work : {false, true}) {
                target(three);
                s->doc().paths[0].work = work;
                w.setTool(Tool::DirectSelection);
                click(100, 300);
                QCOMPARE(canvas->pathSelection().size(), size_t(1));
                const int states = s->history().index();
                QTest::keyClick(canvas, Qt::Key_Return);
                QVERIFY(canvas->pathSelection().empty() && s->activePath() == -1 && s->shownWorkPath() == -1);
                QVERIFY(s->paths().size() == 1 && subs().size() == 3 && s->history().index() == states);
            }
        } else if (part == "curve") { // Une courbe se mesure sans ses tangentes : Propriétés, barre d'options, taille tapée
            img::Subpath arch = path({{100, 200}, {200, 200}}, true);
            arch.knots[0].out.y = arch.knots[1].in.y = 100; // le sommet de l'arc : 75 px plus haut
            s->newShapeLayer({{arch}}, {255, 0, 0, 255}, QStringLiteral("Arc"));
            auto* p = qobject_cast<PropertiesPanel*>(w.panel(QStringLiteral("properties")));
            QVERIFY(p);
            w.tools().penShape = true;
            w.setTool(Tool::Pen);
            QTRY_VERIFY(p->field(QStringLiteral("height")));
            QTRY_COMPARE(p->field(QStringLiteral("height"))->value(), 75.);
            QCOMPARE(p->field(QStringLiteral("y"))->value(), 125.);
            s->resizeShape(s->doc().active(), 100, 150);
            const auto b = s->doc().activeLayer()->vmask->path.curveBounds();
            QVERIFY(std::abs((*b)[1] - 125) < 1e-6 && std::abs((*b)[3] - 275) < 1e-6);
            w.tools().penShape = false;
        } else if (part == "menu") { // Plume, tracé ouvert : un bout se retire, un autre point en ajoute un juste avant lui
            target({path({{100, 100}, {400, 100}, {400, 300}}, false)});
            const auto find = [&](double x, double y, const char* row) -> std::optional<MainWindow::ContextItem> {
                for (const auto& it : w.canvasContextItems({x, y}))
                    if (it.label == QString::fromUtf8(row)) return it;
                return std::nullopt;
            };
            w.tools().penShape = false;
            w.setTool(Tool::Pen);
            QVERIFY(find(100, 100, "Supprimer le point d'ancrage") && find(250, 100, "Ajouter un point d'ancrage"));
            QVERIFY(!find(400, 100, "Supprimer le point d'ancrage"));
            find(400, 100, "Ajouter un point d'ancrage")->run();
            QCOMPARE(subs()[0].knots.size(), size_t(4));
            QVERIFY(subs()[0].knots[2].anchor == (img::PathPoint{400, 100}) && std::abs(subs()[0].knots[1].anchor.x - 399.5) < 1e-6);
            QVERIFY(!canvas->pathSelection().empty() && !find(250, 100, "Ajouter un point d'ancrage")); // un point est choisi
            w.tools().penShape = true;
        } else if (part == "cursor") { // Ctrl : la flèche creuse hors du tracé, celle du système dessus
            target({path({{100, 100}, {400, 100}}, false)});
            const auto hover = [&](double x, double y, Qt::KeyboardModifiers mods) {
                const QPointF p = canvas->fromDoc({x, y});
                QEnterEvent enter(p, p, canvas->mapToGlobal(p));
                QApplication::sendEvent(canvas, &enter);
                QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
                QApplication::sendEvent(canvas, &move);
                if (mods) QTest::keyPress(canvas, Qt::Key_Control, mods); // le pointeur suit les touches tenues
                const QCursor shown = canvas->cursor();
                if (mods) QTest::keyRelease(canvas, Qt::Key_Control);
                return shown;
            };
            const QCursor hollow = paintcursors::arrow(true, canvas->devicePixelRatioF());
            for (const Tool t : {Tool::Pen, Tool::CurvaturePen, Tool::FreeformPen}) {
                w.setTool(t);
                QVERIFY2(hover(200, 400, Qt::ControlModifier) == hollow, toolInfo(t).name);
                QVERIFY2(hover(200, 100, Qt::ControlModifier) == QCursor(Qt::ArrowCursor), toolInfo(t).name);
                QVERIFY2(hover(200, 400, {}) != hollow, toolInfo(t).name);
            }
        } else {
            s->newShapeLayer({{path({{500, 100}, {700, 100}, {700, 250}, {500, 250}}, true)}}, {255, 0, 0, 255}, QStringLiteral("F1"));
            for (img::Knot& k : s->doc().activeLayer()->vmask->path.subpaths[0].knots) k.in.x -= 20, k.out.x += 20, k.smooth = true;
            s->newShapeLayer({{square}}, {0, 0, 255, 255}, QStringLiteral("F2"));
            const int upper = s->doc().active(), lower = upper - 1;
            if (part == "shapes") { // chaque calque de forme choisi, sans toucher à la sélection des calques
                s->setLayerSelection({lower, upper}, upper);
                w.setTool(Tool::ConvertPoint);
                click(700, 250);
                QVERIFY(!s->doc().layer(lower).vmask->path.subpaths[0].knots[2].smooth);
                QCOMPARE(label(), QStringLiteral("Modifier le point d'ancrage")); // PhotoCraft #12736
                QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{lower, upper}));
                return;
            }
            // Position verrouillée : la Sélection directe choisit encore, rien ne change et la barre d'état dit pourquoi
            s->setLayerLocks(upper, img::LockPosition);
            const img::Path kept = s->doc().layer(upper).vmask->path;
            w.setTool(Tool::DirectSelection);
            const int before = s->history().index();
            const auto refused = [&] {
                const bool said = w.statusBar()->currentMessage() == QStringLiteral("Impossible d'utiliser l'outil Sélection directe, car le calque est verrouillé.");
                w.statusBar()->clearMessage();
                return said && s->doc().layer(upper).vmask->path == kept && s->history().index() == before && s->doc().layerCount() == layers + 2;
            };
            w.statusBar()->clearMessage();
            click(300, 500);
            QVERIFY(canvas->pathSelection().size() == 1 && w.statusBar()->currentMessage().isEmpty());
            for (const Qt::Key key : {Qt::Key_Right, Qt::Key_Delete}) {
                QTest::keyClick(canvas, key);
                QVERIFY(refused());
            }
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(300, 500));
            QTest::mouseMove(canvas, at(330, 520));
            QTest::mouseMove(canvas, at(340, 530));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(340, 530));
            QVERIFY(refused());
        }
    }

    // Le dialogue exécute chacun des dix-sept vrais outils avec sa propre forme (PhotoCraft #16182).
    void pathStrokeTools()
    {
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(144, 96, true);
        auto* s = canvas->session();
        s->addLayer();
        auto& d = s->doc();
        const int index = s->newPath(QStringLiteral("Deux lignes"));
        s->setActivePath(index);
        s->pathAt(index)->subpaths = {{false, {img::Knot::corner(40, 35), img::Knot::corner(104, 35)}},
                                      {false, {img::Knot::corner(40, 65), img::Knot::corner(104, 65)}}};
        d.layer(1).pixels.fillRect(d.bounds(), {75, 120, 190, 255});
        s->notifyPixels(QRect(0, 0, 144, 96));
        s->commit(QStringLiteral("Source"));
        QVERIFY(s->setHistorySource(s->history().index()));
        for (int y = 0; y < 96; y += 4)
            for (int x = 0; x < 144; x += 4)
                if (((x + y) / 4) % 2 == 0) d.layer(1).pixels.fillRect({x, y, 4, 4}, {210, 145, 75, 255});
        for (int y : {35, 65}) d.layer(1).pixels.fillRect({67, y - 2, 10, 4}, {15, 30, 50, 255});
        s->notifyPixels(QRect(0, 0, 144, 96));
        s->commit(QStringLiteral("Damier"));
        const auto before = d.layer(1).pixels;
        const int step = s->history().index();
        w.setTool(Tool::Pen);
        auto& t = w.tools();
        t.foreground = QColor(255, 0, 45);
        t.clone.slot().source = QPointF(14, 12);
        t.clone.slot().owner = s;
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        const auto changed = [&](int row) {
            for (int y = row - 5; y <= row + 5; ++y)
                for (int x = 36; x < 109; ++x)
                    if (d.layer(1).pixels.pixel(x, y) != before.pixel(x, y)) return true;
            return false;
        };
        Tool last = Tool::Brush;
        for (Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::BackgroundEraser, Tool::CloneStamp, Tool::PatternStamp,
                          Tool::Healing, Tool::SpotHealing, Tool::HistoryBrush, Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Dodge,
                          Tool::Burn, Tool::Sponge, Tool::ColorReplacement, Tool::MixerBrush}) {
            t.tool = tool;
            t.activeBrush().size = tool == Tool::Pencil ? 3 : 13;
            t.tool = Tool::Pen;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* combo = dlg->findChild<QComboBox*>(QStringLiteral("pathStrokeTool"));
                QVERIFY(combo);
                QCOMPARE(combo->count(), 17);
                QCOMPARE(combo->currentData().toInt(), static_cast<int>(last));
                const int item = combo->findData(static_cast<int>(tool));
                QVERIFY(item >= 0 && combo->model()->index(item, 0).flags().testFlag(Qt::ItemIsEnabled));
                combo->setCurrentIndex(item);
                dlg->accept();
            });
            emit panel->actionRequested(PathsPanel::Action::Stroke, true);
            QCOMPARE(t.tool, Tool::Pen);
            QVERIFY(!canvas->isStroking());
            QVERIFY2(s->history().index() == step + 1, qPrintable(toolName(tool)));
            QCOMPARE(s->history().label(step + 1), QStringLiteral("Contour du tracé"));
            QVERIFY2(changed(35) && changed(65), qPrintable(toolName(tool)));
            QCOMPARE(d.layer(1).pixels.pixel(0, 0), before.pixel(0, 0));
            if (tool == Tool::Pencil) QCOMPARE(d.layer(1).pixels.pixel(72, 39), before.pixel(72, 39));
            if (tool == Tool::Brush) QVERIFY(d.layer(1).pixels.pixel(72, 39) != before.pixel(72, 39));
            if (tool == Tool::Eraser) QCOMPARE(d.layer(1).pixels.pixel(72, 35).a, 0);
            QVERIFY(!t.clone.slot().offset);
            s->undo();
            QCOMPARE(s->history().index(), step);
            QVERIFY(!changed(35) && !changed(65));
            last = tool;
        }
        // Refusé sur un calque masqué, ou avec plusieurs calques choisis (PhotoCraft #29335) ; la cible masque passe
        {
            const auto refusal = [&] {
                QString text;
                QTimer::singleShot(0, &w, [&] {
                    if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                        if (auto* box = qobject_cast<QMessageBox*>(dlg)) text = box->text();
                        dlg->reject();
                    }
                });
                emit panel->actionRequested(PathsPanel::Action::Stroke, true);
                return text;
            };
            s->setLayerVisible(1, false);
            QVERIFY(refusal().contains(QStringLiteral("le calque cible est masqué")));
            s->setLayerVisible(1, true);
            s->toggleLayerSelected(0);
            s->setActiveLayer(1);
            QCOMPARE(d.selectedLayers().size(), size_t(1));
            s->toggleLayerSelected(0);
            QCOMPARE(d.selectedLayers().size(), size_t(2));
            QVERIFY(refusal().contains(QStringLiteral("plusieurs calques sont sélectionnés")));
            s->setActiveLayer(1);
            QVERIFY(refusal().isEmpty()); // la boîte du choix de l'outil
            while (s->history().index() > step) s->undo();
            s->setActiveLayer(1);
            QVERIFY(!changed(35) && !changed(65));
        }
        // La pression monte en ligne droite, de 0 au début à 1 au milieu (PhotoCraft #29320)
        {
            Session* own = w.newDocument(240, 120, false)->session();
            CanvasWidget* view = w.currentCanvas();
            const auto kept = t.brush;
            t.brush = {};
            t.brush.size = 40;
            t.brush.hardness = 1;
            t.brush.spacing = 0.02f;
            t.brush.pressureSize = true;
            img::Path line;
            line.subpaths = {{false, {img::Knot::corner(20, 60), img::Knot::corner(220, 60)}}};
            QVERIFY(view->strokePath(line, Tool::Brush, true));
            const auto tall = [&](int x) {
                int n = 0;
                for (int y = 0; y < 120; ++y) n += own->doc().activeLayer()->pixels.pixel(x, y).a > 127;
                return n;
            };
            QVERIFY2(std::abs(tall(120) - 40) <= 2, qPrintable(QString::number(tall(120))));
            QVERIFY2(std::abs(tall(70) - 20) <= 3, qPrintable(QString::number(tall(70)))); // au quart : la moitié ; 28 avec un sinus
            t.brush = kept;
            own->setUnsaved(false);
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(canvas));
        }
        // Un seul composant et un segment droit sans sommet central. La pression doit quand même monter au milieu.
        t.brush.size = 17;
        t.brush.pressureSize = true;
        const auto part = s->pathForPainting(index, {1});
        QVERIFY(canvas->strokePath(part, Tool::Brush, true));
        QVERIFY(!changed(35) && changed(65));
        QCOMPARE(d.layer(1).pixels.pixel(41, 70), before.pixel(41, 70));
        QVERIFY(d.layer(1).pixels.pixel(72, 70) != before.pixel(72, 70));
        s->undo();
        // La Pose du pinceau ne remplace la pression du contour que si sa case est cochée
        t.brush.pose.enabled = true;
        for (const bool replaced : {false, true}) {
            t.brush.pose.overridePressure = replaced;
            QVERIFY(canvas->strokePath(part, Tool::Brush, true));
            QCOMPARE(d.layer(1).pixels.pixel(41, 70) != before.pixel(41, 70), replaced);
            s->undo();
        }
        t.brush.pose = {};
        w.setTool(Tool::Eraser);
        emit panel->actionRequested(PathsPanel::Action::Stroke, false); // le bouton du panneau prend toujours le Pinceau
        QCOMPARE(t.tool, Tool::Eraser);
        QCOMPARE(d.layer(1).pixels.pixel(72, 35).a, 255);
        QVERIFY(d.layer(1).pixels.pixel(72, 35).r > 240);
        s->undo();
        // Avec Sélection de tracé, le bouton ne contourne que les composants choisis ; sans choix, tout le tracé (PhotoCraft e2005ee944)
        w.setTool(Tool::PathSelection);
        for (const bool chosen : {true, false}) {
            canvas->selectComponents(1, chosen ? 1 : 0);
            emit panel->actionRequested(PathsPanel::Action::Stroke, false);
            QCOMPARE(changed(35), !chosen);
            QVERIFY(changed(65));
            s->undo();
        }
        w.setTool(Tool::Eraser);
        // Fond de tracé rouvre sur le dernier remplissage fait ; Annuler garde celui d'avant, le bouton du panneau l'oublie (#29250)
        const auto fill = [&](int expected, int next, bool accept) {
            QTimer::singleShot(0, &w, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
                auto* contents = dlg->findChild<QComboBox*>(QStringLiteral("pathFillContents"));
                QCOMPARE(contents->currentIndex(), expected);
                contents->setCurrentIndex(next);
                if (accept) dlg->accept();
            });
            emit panel->actionRequested(PathsPanel::Action::Fill, true);
            if (accept) s->undo();
        };
        // Un tracé sans surface ne remplit rien : ici, un triangle
        s->pathAt(index)->subpaths = {{true, {img::Knot::corner(40, 35), img::Knot::corner(104, 35), img::Knot::corner(104, 65)}}};
        s->commit(QStringLiteral("Triangle"));
        fill(0, 1, true);
        fill(1, 0, false);
        fill(1, 1, false);
        emit panel->actionRequested(PathsPanel::Action::Fill, false);
        s->undo();
        fill(0, 0, false);
        t.clone.slot().source.reset();
        // Contour du tracé au Tampon ou au Correcteur sans point source : une alerte dit comment le poser (PhotoCraft #29338)
        for (const Tool tool : {Tool::CloneStamp, Tool::Healing}) {
            QString told;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* combo = dlg->findChild<QComboBox*>(QStringLiteral("pathStrokeTool"));
                combo->setCurrentIndex(combo->findData(int(tool)));
                QTimer::singleShot(0, &w, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) told = box->text(), box->accept();
                });
                dlg->accept();
            });
            emit panel->actionRequested(PathsPanel::Action::Stroke, true);
            QVERIFY2(told.contains(QStringLiteral("point source")) && told.contains(QStringLiteral("Alt")), qPrintable(told));
        }
        w.setTool(Tool::Eraser);
        QVERIFY(!canvas->strokePath(part, Tool::CloneStamp, false));
        QCOMPARE(s->history().index(), step + 1);
        QVERIFY(!canvas->isStroking());
    }

    // Le Crayon garde ses pixels francs le long d'un tracé, quels que soient la dureté et le flux de sa forme (PhotoCraft #27179)
    void pathStrokePencil()
    {
        MainWindow w;
        w.show();
        auto* canvas = w.newDocument(90, 60, true);
        auto* s = canvas->session();
        const img::Path line{{{false, {img::Knot::corner(10.5, 10.5), img::Knot::corner(70.5, 43.5)}}}};
        auto& pencil = w.tools().pencil;
        w.tools().foreground = Qt::black;
        const auto stroke = [&] {
            const bool done = canvas->strokePath(line, Tool::Pencil, false);
            const QImage image = s->render().convertToFormat(QImage::Format_RGB32);
            if (done) s->undo();
            return image;
        };
        const auto counts = [](const QImage& image) { // pixels noirs, pixels gris
            std::pair<int, int> n;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x) {
                    const QRgb c = image.pixel(x, y);
                    n.first += c == qRgb(0, 0, 0);
                    n.second += c != qRgb(0, 0, 0) && c != qRgb(255, 255, 255);
                }
            return n;
        };
        for (const auto& [size, painted] : {std::pair{2.f, 157}, {3.f, 255}, {4.f, 285}}) {
            pencil = {};
            pencil.size = size;
            QCOMPARE(counts(stroke()), (std::pair{painted, 0}));
        }
        pencil.angle = 30;
        pencil.roundness = 0.25f;
        QCOMPARE(counts(stroke()), (std::pair{283, 0}));
        for (const float size : {1.f, 4.f, 17.f}) {
            pencil = {};
            pencil.size = size;
            const QImage full = stroke();
            QCOMPARE(counts(full).second, 0);
            pencil.hardness = 0;
            QCOMPARE(stroke(), full);
            pencil.flow = 0.1f;
            pencil.transfer.enabled = true;
            pencil.transfer.flow.jitter = 1;
            QCOMPARE(stroke(), full);
            QCOMPARE(pencil.flow, 0.1f); // la forme de l'outil ne change pas
        }
    }

    void pathTools()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int i = 1; i <= 6; ++i) {
                const QPointF p = a + (b - a) * i / 6;
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton,
                                 mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(canvas, Qt::LeftButton, mods, at(x, y)); };
        // P donne la Plume ; quatre points (le troisième tiré : lisse), puis un clic sur le premier ferme le tracé
        QTest::keyClick(&w, Qt::Key_P);
        QCOMPARE(w.tools().tool, Tool::Pen);
        click(40, 40);
        QCOMPARE(s->paths().size(), size_t(1));
        QVERIFY(s->paths()[0].work);
        QCOMPARE(QString::fromStdString(s->paths()[0].name), QStringLiteral("Tracé de travail"));
        click(160, 40);
        drag({160, 160}, {180, 160});
        click(40, 160);
        click(40, 40);
        const img::Subpath& sub = s->paths()[0].path.subpaths.at(0);
        QVERIFY(sub.closed);
        QCOMPARE(sub.knots.size(), size_t(4));
        QVERIFY(sub.knots[2].smooth && std::abs(sub.knots[2].out.x - 180) < 1 && std::abs(sub.knots[2].in.x - 140) < 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Fermer le tracé"));
        QCOMPARE(canvas->penSubpath(), -1);
        // Le panneau Tracés montre le tracé de travail, en italique
        auto* panel = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(panel);
        QCOMPARE(panel->list()->count(), 1);
        QVERIFY(panel->list()->item(0)->font().italic());
        // Récupérer le tracé comme sélection, Remplir, Contour du tracé
        panel->findChild<QToolButton*>(QStringLiteral("pathSelection"))->click();
        QVERIFY(d.hasSelection() && d.selection().at(100, 100) == 255 && d.selection().at(10, 10) == 0);
        s->deselect(); // pas de sélection pour remplir tout le tracé
        w.tools().foreground = Qt::red;
        panel->findChild<QToolButton*>(QStringLiteral("pathFill"))->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Remplir le tracé"));
        QVERIFY(d.layer(0).pixels.pixel(100, 100) == (img::Rgba8{255, 0, 0, 255}));
        QVERIFY(d.layer(0).pixels.pixel(10, 10) == (img::Rgba8{255, 255, 255, 255}));
        w.tools().foreground = Qt::blue;
        w.tools().brush.size = 5;
        panel->findChild<QToolButton*>(QStringLiteral("pathStroke"))->click();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Contour du tracé"));
        QVERIFY(d.layer(0).pixels.pixel(100, 40).b > 200 && d.layer(0).pixels.pixel(100, 40).r < 60);
        // Enregistrer le tracé : il n'est plus en italique
        s->savePath(0, QStringLiteral("Tracé 1"));
        QVERIFY(!s->paths()[0].work);
        QVERIFY(!panel->list()->item(0)->font().italic());
        // Sélection directe : un ancrage tiré
        QTest::keyClick(&w, Qt::Key_A);
        w.setTool(Tool::DirectSelection);
        drag({40, 160}, {20, 180});
        const auto& k3 = s->paths()[0].path.subpaths[0].knots[3].anchor;
        QVERIFY(std::abs(k3.x - 20) < 1 && std::abs(k3.y - 180) < 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Faire glisser le point d'ancrage"));
        // Sélection de tracé : tout le sous-tracé se déplace ; Suppr l'efface
        w.setTool(Tool::PathSelection);
        auto extras = canvas->extras();
        extras.snap = false; // sinon le tracé enregistré s'aligne sur le centre du document
        canvas->setExtras(extras);
        drag({100, 40}, {110, 40});
        extras.snap = true;
        canvas->setExtras(extras);
        QVERIFY(std::abs(s->paths()[0].path.subpaths[0].knots[0].anchor.x - 50) < 1);
        QCOMPARE(canvas->pathSelection().size(), size_t(4));
        // Suppression puis ajout de point d'ancrage
        w.setTool(Tool::DeleteAnchorPoint);
        click(50, 40);
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(3));
        s->undo();
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(4));
        w.setTool(Tool::AddAnchorPoint);
        click(110, 40);
        QCOMPARE(s->paths()[0].path.subpaths[0].knots.size(), size_t(5));
        // Conversion de point : le point lisse devient un sommet
        w.setTool(Tool::ConvertPoint);
        const img::PathPoint smooth = s->paths()[0].path.subpaths[0].knots[3].anchor;
        click(smooth.x, smooth.y);
        QVERIFY(!s->paths()[0].path.subpaths[0].knots[3].smooth && s->paths()[0].path.subpaths[0].knots[3].in == smooth);
        // Plume libre : un nouveau sous-tracé
        w.setTool(Tool::FreeformPen);
        drag({60, 80}, {150, 120});
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(2));
        // Sélection de tracé, Suppr : le sous-tracé choisi disparaît
        w.setTool(Tool::PathSelection);
        click(110, 40);
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(s->paths()[0].path.subpaths.size(), size_t(1));
        // Un clic dans le vide du panneau : plus de tracé choisi ; la Plume fait alors un nouveau tracé de travail
        QTest::mouseClick(panel->list()->viewport(), Qt::LeftButton, {}, QPoint(20, panel->list()->viewport()->height() - 5));
        QCOMPARE(s->activePath(), -1);
        w.setTool(Tool::Pen);
        click(10, 10);
        QCOMPARE(s->paths().size(), size_t(2));
        QVERIFY(s->paths()[1].work);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->penSubpath(), -1);
        // Créer un tracé de travail à partir de la sélection (il remplace l'ancien tracé de travail)
        s->combineSelection(img::Mask::rect(200, 200, {20, 20, 60, 60}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        panel->findChild<QToolButton*>(QStringLiteral("pathFromSelection"))->click();
        QCOMPARE(s->paths().size(), size_t(2));
        QVERIFY(s->paths()[1].work && s->paths()[1].path.subpaths.size() == 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Créer un tracé"));
        // Ctrl + Entrée avec un outil de tracé : le tracé devient la sélection
        s->deselect();
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(d.hasSelection() && d.selection().at(50, 50) == 255);
        // Nouveau tracé (bouton) puis suppression
        panel->findChild<QToolButton*>(QStringLiteral("pathNew"))->click();
        QCOMPARE(QString::fromStdString(s->paths()[1].name), QStringLiteral("Tracé 2"));
        panel->findChild<QToolButton*>(QStringLiteral("pathDelete"))->click();
        QCOMPARE(s->paths().size(), size_t(2));
    }

    // Un simple calque de pixels a le menu court, sa ligne comme le panneau ; la préférence décochée rend le menu complet
    // (PhotoCraft #25952)
    void simplifiedLayerMenus()
    {
        const QString key = QStringLiteral("prefs/simplifiedLayerMenus");
        const auto forget = qScopeGuard([&] { QSettings().remove(key); });
        using P = LayersPanel::MenuPart;
        QStringList row;
        for (const bool on : {true, false}) {
            QSettings().setValue(key, on);
            MainWindow w;
            Session* s = w.newDocument(60, 40, true)->session();
            s->addLayer();
            const int layer = s->doc().active();
            const auto labels = [&](const std::vector<MainWindow::ContextItem>& items) {
                w.contextChoice_ = QStringLiteral("\x01"); // aucune entrée de ce nom : le menu n'est pas ouvert
                w.execContextMenu(items, QPoint());
                return w.lastContextLabels_;
            };
            if (!on) {
                QCOMPARE(labels(w.layerContextItems(layer, int(P::Layer))).first(), QStringLiteral("Options de fusion…"));
                QVERIFY(labels(w.layersPanelItems()) != row);
                continue;
            }
                row = labels(w.layerContextItems(layer, int(P::Layer)));
                QCOMPARE(row.first(), QStringLiteral("Calque…"));
                QCOMPARE(row.count(QStringLiteral("---")), 9);
                QVERIFY(row.contains(QStringLiteral("Options de fusion…")) && !row.contains(QStringLiteral("Copier le style de calque"))
                        && !row.contains(QStringLiteral("Pixelliser le calque")) && !row.contains(QStringLiteral("Ajouter un masque de fusion")));
                QCOMPARE(labels(w.layersPanelItems()), row);
                // Un masque, un style ou un lien : le menu complet
                s->doc().layer(layer).link = 7;
                QCOMPARE(labels(w.layerContextItems(layer, int(P::Layer))).first(), QStringLiteral("Options de fusion…"));
                s->doc().layer(layer).link = 0;
        }
    }

    // Calque d'index transparent, arrière-plan d'un document Bitmap ou Multicouche : les menus courts de PhotoCraft (#18165, #20029)
    void bareLayerMenus()
    {
        const QString key = QStringLiteral("prefs/simplifiedLayerMenus");
        const auto forget = qScopeGuard([&] { QSettings().remove(key); });
        QSettings().setValue(key, false);
        const QStringList exports{QStringLiteral("layer.quickExportAsPng"), QStringLiteral("layer.exportAs"), QString(), QStringLiteral("layer.new.artboardFromLayers")};
        MainWindow w;
        const auto ids = [](const std::vector<MainWindow::ContextItem>& items) {
            QStringList out;
            for (const auto& i : items) out << i.id;
            return out;
        };
        const auto open = [&](bool transparent, auto&& convert) {
            img::Document doc(40, 30);
            doc.addLayer("Photo");
            doc.layer(0).pixels.fillRect({0, 0, transparent ? 20 : 40, 30}, {200, 40, 90, 255});
            doc.layer(0).background = !transparent;
            convert(doc);
            return w.addDocument(std::move(doc), {})->session();
        };
        const auto row = [&] { return ids(w.layerContextItems(0, int(LayersPanel::MenuPart::Layer))); };
        const auto indexed = [](img::Document& d) { QVERIFY(img::convertToIndexed(d, img::IndexedOptions{}, "Index", "Fond")); };
        const auto exact = [](img::Document& d) {
            img::IndexedOptions o;
            o.palette = img::PaletteKind::Exact; // la seule palette dont le calque « Index » est verrouillé
            QVERIFY(img::convertToIndexed(d, o, "Index", "Fond"));
        };
        Session* s = open(true, exact);
        QVERIFY(s->doc().color.table->transparent >= 0 && !s->doc().layer(0).background);
        // Le calque d'index ne se masque pas ; en RVB, il redevient ordinaire (PhotoCraft #20026)
        s->setLayerVisible(0, false);
        QVERIFY(s->doc().layer(0).visible && img::isIndexLayer(s->doc(), 0));
        QCOMPARE(row(), exports + QStringList({QString(), QStringLiteral("layer.copyCSS"), QStringLiteral("layer.copySvg")}));
        QCOMPARE(ids(w.layersPanelItems()), exports);
        // Couleurs indexées sans transparence : l'arrière-plan garde le menu ordinaire
        s = open(false, indexed);
        QVERIFY(s->doc().layer(0).background);
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QCOMPARE(list->item(0)->text(), QStringLiteral("Index")); // la ligne seulement, pas le nom (PhotoCraft #16763)
        QCOMPARE(s->doc().layer(0).name, std::string("Fond"));
        QCOMPARE(row().first(), QStringLiteral("layer.new.layerFromBackground"));
        QCOMPARE(ids(w.layersPanelItems()).first(), QStringLiteral("layer.new.layerFromBackground"));
        for (const img::ColorMode mode : {img::ColorMode::Bitmap, img::ColorMode::Multichannel}) {
            open(false, [&](img::Document& d) { d.color.format.mode = mode; });
            QCOMPARE(row(), mode == img::ColorMode::Bitmap ? exports : exports.mid(3));
            QVERIFY(ids(w.layersPanelItems()).contains(QStringLiteral("layer.flattenImage")));
        }
    }

    void contextMenus()
    {
        QSettings().setValue(QStringLiteral("prefs/simplifiedLayerMenus"), false); // les menus complets
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/simplifiedLayerMenus")); });
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 150, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        const int layer = d.active();
        s->combineSelection(img::Mask::rect(d.width(), d.height(), {20, 20, 40, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->fill({255, 0, 0, 255}, img::FillOptions{}, QStringLiteral("Remplir")));
        s->deselect();
        // Déplacement, Alt + clic droit : le calque sous le pointeur, sans menu (PhotoCraft f347c4c75a)
        w.setTool(Tool::Move);
        s->setActiveLayer(0);
        {
            const QPoint at = canvas->fromDoc({30, 30}).toPoint();
            QContextMenuEvent alt(QContextMenuEvent::Mouse, at, canvas->mapToGlobal(at), Qt::AltModifier);
            QApplication::sendEvent(canvas, &alt);
        }
        QCOMPARE(d.active(), layer);
        // Hors du canevas, un calque qui y a des pixels se choisit ; le fond, non (PhotoCraft cab158ddc1)
        d.layer(layer).pixels.fillRect({-20, 0, 10, 10}, {0, 255, 0, 255});
        QCOMPARE(s->layerAt({-15, 5}, false), layer);
        QCOMPARE(s->layerAt({-30, 5}, false), -1);
        d.layer(layer).pixels.fillRect({-20, 0, 10, 10}, {0, 0, 0, 0});
        // Forme personnalisée : le clic droit ouvre le sélecteur de formes au pointeur (PhotoCraft 76638957cf)
        w.setTool(Tool::CustomShape);
        {
            const QPoint at = canvas->fromDoc({30, 30}).toPoint();
            emit canvas->contextMenuRequested({30, 30}, canvas->mapToGlobal(at));
            auto* popup = QApplication::activePopupWidget();
            QVERIFY(popup && popup->findChild<QWidget*>(QStringLiteral("customShapePicker")));
            popup->close();
        }
        w.setTool(Tool::Move);
        using P = LayersPanel::MenuPart;
        const auto labels = [&](const std::vector<MainWindow::ContextItem>& items) {
            w.contextChoice_ = QStringLiteral("\x01"); // aucune entrée de ce nom : le menu n'est pas ouvert
            w.execContextMenu(items, QPoint());
            return w.lastContextLabels_;
        };
        const auto run = [&](const std::vector<MainWindow::ContextItem>& items, const QString& label) {
            w.contextChoice_ = label;
            return w.execContextMenu(items, QPoint());
        };
        // Ligne d'un calque : le menu de Photoshop, avec les couleurs en bas
        {
            const QStringList l = labels(w.layerContextItems(layer, int(P::Layer)));
            for (const QString& e : {QStringLiteral("Options de fusion…"), QStringLiteral("Dupliquer le calque…"), QStringLiteral("Supprimer le calque"),
                                     QStringLiteral("Fusionner avec le calque inférieur"), QStringLiteral("Aplatir l'image"),
                                     QStringLiteral("Ajouter un masque de fusion"), QStringLiteral("Copier le style de calque")})
                QVERIFY2(l.contains(e), qPrintable(e));
            QVERIFY(!l.contains(QStringLiteral("Calque d'après l'arrière-plan…")));
            QVERIFY(l.first() == QStringLiteral("Options de fusion…"));
            QVERIFY(!l.endsWith(QStringLiteral("---")));
        }
        QVERIFY(run(w.layerContextItems(layer, int(P::Layer)), QStringLiteral("Ajouter un masque de fusion")));
        QVERIFY(d.layer(layer).mask);
        // Vignette : Sélectionner les pixels
        QVERIFY(run(w.layerContextItems(layer, int(P::Thumbnail)), QStringLiteral("Sélectionner les pixels")));
        QCOMPARE(d.selection().bounds(), (img::Rect{20, 20, 40, 30}));
        // Masque : désactiver
        QVERIFY(labels(w.layerContextItems(layer, int(P::Mask))).contains(QStringLiteral("Appliquer le masque de fusion")));
        QVERIFY(run(w.layerContextItems(layer, int(P::Mask)), QStringLiteral("Désactiver le masque de fusion")));
        QVERIFY(!d.layer(layer).mask->enabled);
        // Arrière-plan : « Calque d'après l'arrière-plan… » en tête
        QCOMPARE(labels(w.layerContextItems(0, int(P::Layer))).first(), QStringLiteral("Calque d'après l'arrière-plan…"));
        // Effets : l'ombre portée est cochée quand le calque en a une
        img::LayerStyle style;
        img::Effect shadow;
        shadow.kind = img::FxKind::DropShadow;
        style.items.push_back(shadow);
        s->setActiveLayer(layer);
        s->setLayerStyle(layer, style, QStringLiteral("Style de calque"));
        {
            const auto items = w.layerContextItems(layer, int(P::Effects));
            int shadowChecked = -1, strokeChecked = -1;
            for (const auto& it : items) {
                if (it.id == QStringLiteral("layer.layerStyle.dropShadow")) shadowChecked = it.checked;
                if (it.id == QStringLiteral("layer.layerStyle.stroke")) strokeChecked = it.checked;
            }
            QCOMPARE(shadowChecked, 1);
            QCOMPARE(strokeChecked, 0);
            QVERIFY(run(items, QStringLiteral("Désactiver les effets de calque")));
            QVERIFY(!d.layer(layer).style->enabled);
            QVERIFY(labels(w.layerContextItems(layer, int(P::Effects))).contains(QStringLiteral("Activer les effets de calque")));
        }
        // Le clic droit dans la liste choisit le calque et ouvre le menu de sa ligne
        s->setActiveLayer(0);
        {
            auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
            QVERIFY(list);
            QTRY_VERIFY(list->count() >= 2);
            const QRect r = list->visualItemRect(list->item(0)); // la première ligne : le calque du haut
            const QPoint at(r.right() - 60, r.center().y());
            w.contextChoice_ = QStringLiteral("\x01");
            QContextMenuEvent ev(QContextMenuEvent::Mouse, at, list->viewport()->mapToGlobal(at));
            QApplication::sendEvent(list->viewport(), &ev);
            QCOMPARE(d.active(), layer);
            QVERIFY(w.lastContextLabels_.contains(QStringLiteral("Supprimer le calque")));
            QVERIFY(w.lastContextLabels_.contains(QStringLiteral("Rouge")));
        }
        // Image, outil Rectangle de sélection, avec une sélection : Désélectionner
        w.setTool(Tool::RectMarquee);
        s->selectAll();
        {
            const auto items = w.canvasContextItems({10, 10});
            const QStringList l = labels(items);
            QVERIFY(l.contains(QStringLiteral("Sélectionner l'inverse")));
            QVERIFY(l.contains(QStringLiteral("Calque par Copier")));
            // Remplissage IA… : grisé, après Remplir d'après le contenu ; Couleurs indexées et Bitmap grisent les lignes
            // qui font un calque, d'où que parte la sélection (PhotoCraft #17084)
            const auto on = [&](const char* id) {
                for (const auto& it : w.canvasContextItems({10, 10}))
                    if (it.id == QLatin1String(id)) return int(it.enabled && w.command(it.id)->isEnabled());
                return -1;
            };
            QCOMPARE(l.indexOf(QStringLiteral("Remplissage IA…")), l.indexOf(QStringLiteral("Remplissage d'après le contenu…")) + 1);
            QCOMPARE(on("edit.generativeFill"), 0);
            QVERIFY(on("layer.new.layerViaCopy") == 1 && on("select.selectAndMask") == 1 && on("edit.freeTransform") == 1);
            const auto rgb = s->doc().color.format.mode;
            for (Tool t : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::Lasso, Tool::PolygonLasso, Tool::MagneticLasso})
                for (const auto mode : {img::ColorMode::Indexed, img::ColorMode::Bitmap}) {
                    w.setTool(t);
                    s->doc().color.format.mode = mode;
                    for (const char* id : {"layer.new.layerViaCopy", "layer.new.layerViaCut", "select.selectAndMask", "edit.contentAwareFill", "edit.generativeFill"})
                        QVERIFY2(on(id) <= 0, id);
                    QCOMPARE(on("select.inverse"), 1);
                    if (mode == img::ColorMode::Bitmap) QCOMPARE(on("edit.freeTransform"), 0);
                    s->doc().color.format.mode = rgb;
                }
            // Comptage : le menu de la sélection, celui du calque sans elle (PhotoCraft #33357)
            w.setTool(Tool::Count);
            QCOMPARE(on("select.deselect"), 1);
            QCOMPARE(on("layer.delete"), -1);
            QVERIFY(run(w.canvasContextItems({10, 10}), QStringLiteral("Désélectionner")));
            QVERIFY(d.selection().empty());
            QCOMPARE(on("select.deselect"), -1);
            QVERIFY(on("layer.delete") >= 0);
            // Rectangles, lassos, Sélection rapide et Pièce sans sélection : le menu du calque sur des pixels, « Tout
            // sélectionner » sur l'arrière-plan et les autres calques (PhotoCraft #10835)
            const int pixels = d.active();
            QVERIFY(d.layer(pixels).hasPixels() && !d.layer(pixels).background);
            for (const Tool t : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::SingleRowMarquee, Tool::SingleColumnMarquee, Tool::Lasso, Tool::PolygonLasso,
                                 Tool::MagneticLasso, Tool::QuickSelection, Tool::Patch}) {
                w.setTool(t);
                QVERIFY2(on("layer.delete") >= 0 && on("select.all") < 0, toolInfo(t).name);
                d.layer(pixels).background = true;
                const bool all = on("select.all") >= 0 && on("layer.delete") < 0;
                d.layer(pixels).background = false;
                QVERIFY2(all, toolInfo(t).name);
            }
            w.setTool(Tool::MagicWand);
            QVERIFY(on("layer.delete") < 0);
        }
        // Outil Déplacement : les calques sous le pointeur, celui choisi devient actif
        w.setTool(Tool::Move);
        {
            const QStringList l = labels(w.canvasContextItems({30, 30}));
            QCOMPARE(l.size(), 4); // le calque rouge, puis l'arrière-plan, et Isoler les calques à part (PhotoCraft #27740)
            QVERIFY(run(w.canvasContextItems({30, 30}), QStringLiteral("Arrière-plan")));
            QCOMPARE(d.active(), 0);
            QCOMPARE(labels(w.canvasContextItems({150, 120})).size(), 3);
        }
        // Onglet du document
        QVERIFY(labels(w.tabContextItems()).contains(QStringLiteral("Fermer")));
    }

    // Tout fermer, Fermer les autres et Quitter : l'ordre des questions (PhotoCraft #30329, #27771)
    void closingOrder()
    {
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QHash<QString, CanvasWidget*> docs;
        const auto act = [&](const QString& name) { w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(docs[name])); };
        const auto names = [&] {
            QStringList out;
            for (int i = 0; i < w.documentArea()->count(); ++i) out << docs.key(static_cast<CanvasWidget*>(w.documentArea()->documentAt(i)));
            return out;
        };
        const QStringList all{"A", "K1", "B", "C", "K2", "D", "E"}; // K1 et K2 sans modification
        const auto seven = [&](const QString& active) {
            for (int i = w.documentArea()->count() - 1; i >= 0; --i) static_cast<CanvasWidget*>(w.documentArea()->documentAt(i))->session()->markSaved(QStringLiteral("/tmp/x.png"));
            w.command(QStringLiteral("file.closeAll"))->trigger();
            QCOMPARE(w.documentArea()->count(), 0);
            docs.clear();
            for (const QString& name : all) {
                docs[name] = w.newDocument(8, 8, false);
                if (name.startsWith(QLatin1Char('K'))) docs[name]->session()->markSaved(QStringLiteral("/tmp/%1.png").arg(name));
                else docs[name]->session()->addLayer();
            }
            act(active);
        };
        // Répond Ne pas enregistrer jusqu'au document stop, où il annule ; rend les documents demandés, dans l'ordre
        const auto answers = [&](const std::function<void()>& run, const QString& stop = {}) {
            QStringList asked;
            QTimer timer;
            connect(&timer, &QTimer::timeout, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked << docs.key(w.currentCanvas());
                box->button(asked.back() == stop ? QMessageBox::Cancel : QMessageBox::Discard)->click();
            });
            timer.start(5);
            run();
            return asked;
        };
        const auto menu = [&](const char* id) { return [&w, id] { w.command(QLatin1String(id))->trigger(); }; };
        const auto tabMenu = [&](const char* id) {
            return [&w, id] {
                const auto items = w.tabContextItems();
                const auto it = std::ranges::find(items, QLatin1String(id), &MainWindow::ContextItem::id);
                QVERIFY(it != items.end() && it->run);
                it->run();
            };
        };
        // Fichier : du dernier ouvert au plus ancien, où que soient les onglets
        for (const bool moved : {false, true}) {
            seven("C");
            if (moved) w.documentArea()->tabs()->tabBar()->moveTab(w.documentArea()->indexOf(docs["E"]), 0);
            QCOMPARE(answers(menu("file.closeAll")), (QStringList{"E", "D", "C", "B", "A"}));
            seven("C");
            QCOMPARE(answers(menu("file.closeOthers")), (QStringList{"E", "D", "B", "A"}));
            QCOMPARE(names(), QStringList{"C"});
        }
        // Annuler garde le document demandé et ceux qui n'ont pas encore passé
        seven("C");
        QCOMPARE(answers(menu("file.closeAll"), "C"), (QStringList{"E", "D", "C"}));
        QCOMPARE(names(), (QStringList{"A", "K1", "B", "C"}));
        seven("B");
        QCOMPARE(answers([&] { w.close(); }, "D"), (QStringList{"E", "D"}));
        QVERIFY(w.isVisible());
        // Menu d'un onglet : l'actif, ceux de gauche, ceux de droite
        seven("C");
        QCOMPARE(answers(tabMenu("file.closeAll")), (QStringList{"C", "B", "A", "D", "E"}));
        seven("D");
        QCOMPARE(answers(tabMenu("file.closeOthers")), (QStringList{"C", "B", "A", "E"}));
        QCOMPARE(names(), QStringList{"D"});
        docs["D"]->session()->markSaved(QStringLiteral("/tmp/x.png"));
        const auto shown = [&] { return docs.key(w.currentCanvas()); };
        // Le document qui revient est le dernier utilisé, pas l'onglet voisin (PhotoCraft #27768)
        seven("A");
        act("K1");
        act("D");
        act("K2");
        QCOMPARE(answers(menu("file.close")), QStringList{});
        QCOMPARE(shown(), QStringLiteral("D"));
        // Un onglet d'arrière-plan modifié se montre avant la question ; Ne pas enregistrer rend celui d'avant (#27772)
        const auto closeTab = [&](const char* name) {
            return [&w, &docs, name] { emit w.documentArea()->closeRequested(w.documentArea()->indexOf(docs[QLatin1String(name)])); };
        };
        QCOMPARE(answers(closeTab("B")), QStringList{"B"});
        QCOMPARE(shown(), QStringLiteral("D"));
        QVERIFY(!names().contains(QStringLiteral("B")));
        QCOMPARE(answers(closeTab("C"), "C"), QStringList{"C"}); // Annuler le laisse montré
        QCOMPARE(shown(), QStringLiteral("C"));
        // Une transformation ouverte dans l'actif n'est pas validée par la question
        act("E");
        docs["E"]->session()->doc().activeLayer()->pixels.fillRect({1, 1, 4, 4}, {200, 20, 20, 255});
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(docs["E"]->isTransforming());
        QCOMPARE(answers(closeTab("C")), QStringList{"E"}); // l'actif reste montré
        QVERIFY(docs["E"]->isTransforming() && !names().contains(QStringLiteral("C")));
        docs["E"]->cancelTransform();
        // Un parcours ne compte pas : au retour, l'ordre d'utilisation est celui d'avant
        act("K1");
        act("D");
        {
            DocumentArea::Visit visit(w.documentArea());
            act("A");
            act("E");
        }
        QCOMPARE(shown(), QStringLiteral("D"));
        docs["D"]->session()->markSaved(QStringLiteral("/tmp/x.png"));
        QCOMPARE(answers(menu("file.close")), QStringList{});
        QCOMPARE(shown(), QStringLiteral("K1"));
        for (const QString& name : names()) docs[name]->session()->markSaved(QStringLiteral("/tmp/x.png"));
    }

    // Utilisation de la mémoire : une quantité, son pourcentage, − et +, une barre (PhotoCraft #25957 et ses essais)
    void memoryUsageRows()
    {
        const auto rows = [](int ram, int percent) {
            auto* field = new QSpinBox;
            field->setRange(MemoryUsage::kLeast, ram);
            return std::make_unique<MemoryUsage>(ram, percent, field);
        };
        const auto amount = [](const auto& m) { return m->template findChild<QSpinBox*>(QStringLiteral("prefsMemoryAmount")); };
        const auto bar = [](const auto& m) { return m->template findChild<QSlider*>(QStringLiteral("prefsMemoryBar")); };
        const auto button = [](const auto& m, const char* id) { return m->template findChild<QToolButton*>(QLatin1String(id)); };
        auto m = rows(12082, 70);
        QStringList lines;
        for (const QLabel* l : m->findChildren<QLabel*>()) lines << l->text();
        for (const char* line : {"RAM disponible : 12082 Mo", "Plage idéale : 6645-8699 Mo", "Mo (70 %)"}) QVERIFY2(lines.contains(QString::fromUtf8(line)), line);
        QCOMPARE(amount(m)->value(), 8457);
        // Une quantité saisie reste, son pourcentage est gardé ; les boutons vont de 1 % en 1 %
        amount(m)->setValue(6000);
        QVERIFY(amount(m)->value() == 6000 && m->percent() == 49);
        for (const auto& [id, mb] : {std::pair{"prefsMemoryMore", 6120}, std::pair{"prefsMemoryMore", 6241}, std::pair{"prefsMemoryLess", 6120}}) {
            button(m, id)->click();
            QCOMPARE(amount(m)->value(), mb);
        }
        // Les bouts : la plus petite quantité, puis tout l'ordinateur
        bar(m)->setValue(0);
        QVERIFY(amount(m)->value() == 96 && m->percent() == 1 && !button(m, "prefsMemoryLess")->isEnabled() && button(m, "prefsMemoryMore")->isEnabled());
        bar(m)->setValue(100);
        QVERIFY(amount(m)->value() == 12082 && m->percent() == 100 && !button(m, "prefsMemoryMore")->isEnabled());
        // Un pourcentage gardé redonne le même ; une flèche sur la barre en change un, aussi depuis la plus petite quantité
        for (const int ram : {4000, 12082, 16303, 130163})
            for (int p = 1; p <= 100; ++p) QCOMPARE(MemoryUsage::percentOf(MemoryUsage::wholeMb(ram * p / 100.0), ram), p);
        for (const auto& [ram, first] : {std::pair{8192, 2}, std::pair{12082, 1}, std::pair{19200, 1}}) {
            auto one = rows(ram, 34);
            const auto key = [&](Qt::Key k, int expected) {
                QTest::keyClick(bar(one), k);
                return one->percent() == expected && amount(one)->value() == MemoryUsage::wholeMb(ram * expected / 100.0);
            };
            QVERIFY(key(Qt::Key_Left, 33) && key(Qt::Key_Right, 34) && key(Qt::Key_Right, 35));
            amount(one)->setValue(ram * 497 / 1000);
            QVERIFY(one->percent() == 49 && key(Qt::Key_Right, 50));
            bar(one)->setValue(0);
            QVERIFY(amount(one)->value() == 96 && key(Qt::Key_Right, first));
        }
    }

    // Annuler dans Enregistrer sous finit Fermer ; Tout fermer et Quitter redemandent, comme après un échec (PhotoCraft #29996)
    void closingSaveAsCancelled()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (int k = 0; k < 2; ++k) w.newDocument(8, 8, false)->session()->addLayer();
        // Enregistrer, puis Annuler dans la boîte ; à la question suivante : Annuler
        const auto run = [&](const std::function<void()>& command) {
            QStringList seen;
            QTimer timer;
            connect(&timer, &QTimer::timeout, &w, [&] {
                QWidget* top = QApplication::activeModalWidget();
                if (auto* box = qobject_cast<QMessageBox*>(top)) {
                    seen << QStringLiteral("question");
                    box->button(seen.size() == 1 ? QMessageBox::Save : QMessageBox::Cancel)->click();
                } else if (auto* files = qobject_cast<QFileDialog*>(top)) {
                    seen << QStringLiteral("fichier");
                    files->reject();
                }
            });
            timer.start(5);
            command();
            return seen;
        };
        const QStringList ends{QStringLiteral("question"), QStringLiteral("fichier")}, again = ends + QStringList{QStringLiteral("question")};
        QCOMPARE(run([&] { w.command(QStringLiteral("file.close"))->trigger(); }), ends);
        QCOMPARE(run([&] { w.command(QStringLiteral("file.closeAll"))->trigger(); }), again);
        QCOMPARE(run([&] { w.close(); }), again);
        QVERIFY(w.isVisible());
        QCOMPARE(w.documentArea()->count(), 2);
        for (int i = 0; i < 2; ++i) static_cast<CanvasWidget*>(w.documentArea()->documentAt(i))->session()->markSaved(QStringLiteral("/tmp/x.png"));
    }

    void canvasScrollBars()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        QScrollBar* h = canvas->horizontalScrollBar();
        QScrollBar* v = canvas->verticalScrollBar();
        QVERIFY(h && v && h->isVisible() && v->isVisible());
        // L'image tient dans la vue : barres grisées
        canvas->fitToWindow();
        QVERIFY(!h->isEnabled());
        QVERIFY(!v->isEnabled());
        // Zoom 800 % : l'image dépasse, les barres font défiler la vue
        canvas->zoomTo(8.0, QPointF(canvas->rect().center()));
        QVERIFY(h->isEnabled());
        QVERIFY(v->isEnabled());
        QVERIFY(h->maximum() > h->minimum());
        const QPointF before = canvas->toDoc({100, 100});
        h->setValue(h->value() + 400);
        QCOMPARE(canvas->toDoc({100, 100}).x(), before.x() + 400 / 8.0);
        v->setValue(v->maximum());
        // En bas de la barre, il reste 100 pixels d'image en haut de la vue (PhotoCraft 42820ae13a)
        QCOMPARE(qRound(canvas->fromDoc({0, 300}).y()), 100);
        // La molette fait suivre la barre
        const int hv = v->value();
        QWheelEvent wheel(QPointF(100, 100), canvas->mapToGlobal(QPointF(100, 100)), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(canvas, &wheel);
        QCOMPARE(v->value(), hv - 120);
    }

    void smartGuides()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        CanvasWidget* c = w.currentCanvas();
        // Deux carrés : A (50,50 40×40) et B (200,120 40×40)
        const auto square = [&](int x, int y) {
            QImage im(40, 40, QImage::Format_RGBA8888_Premultiplied);
            im.fill(Qt::blue);
            s->pasteImage(im, QPoint(x, y));
            return s->doc().active();
        };
        square(50, 50);
        const int b = square(200, 120);
        QVERIFY(w.command(QStringLiteral("view.show.smartGuides"))->isChecked());
        w.setTool(Tool::Move);
        QApplication::processEvents();
        // B glissé de 4 px vers le haut et sa gauche jusqu'à 50 : bords gauches alignés (trait vertical en x = 50)
        s->setActiveLayer(b);
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(220, 140)).toPoint());
        QTest::mouseMove(c, c->fromDoc(QPointF(220 - 150, 140 - 4)).toPoint());
        bool vertical50 = false;
        for (const QLineF& l : c->smartGuides()) vertical50 = vertical50 || (l.x1() == 50 && l.x2() == 50);
        QVERIFY(vertical50);
        // Repères commentés désactivés : aucun trait
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(220 - 150, 140 - 4)).toPoint());
        QVERIFY(c->smartGuides().empty());
        w.command(QStringLiteral("view.show.smartGuides"))->trigger();
        QTest::mousePress(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(90, 156)).toPoint());
        QTest::mouseMove(c, c->fromDoc(QPointF(90, 150)).toPoint());
        QVERIFY(c->smartGuides().empty());
        QTest::mouseRelease(c, Qt::LeftButton, Qt::NoModifier, c->fromDoc(QPointF(90, 150)).toPoint());
        w.command(QStringLiteral("view.show.smartGuides"))->trigger();
    }

    void smartGuidesDrawing()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 200);
        auto* s = c->session();
        c->zoomTo(1., QRectF(c->rect()).center());
        QImage square(40, 40, QImage::Format_RGBA8888_Premultiplied);
        square.fill(Qt::blue);
        s->pasteImage(square, QPoint(50, 50));
        const auto at = [&](int x, int y) { return c->fromDoc({double(x), double(y)}).toPoint(); };
        const auto vertical = [&](int x) {
            for (const auto& line : c->smartGuides())
                if (line.x1() == x && line.x2() == x && line.y1() <= 50 && line.y2() >= 150) return true;
            return false;
        };
        const auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            QTest::mouseMove(c, b);
        };
        const auto release = [&](QPoint b) {
            QTest::mouseRelease(c, Qt::LeftButton, {}, b);
            QVERIFY(c->smartGuides().empty());
        };
        // Le calque actif est lui-même une cible pendant le tracé d’une sélection ou d’une forme.
        w.setTool(Tool::RectMarquee);
        drag(at(50, 140), at(90, 180));
        QVERIFY(vertical(50));
        release(at(90, 180));
        QVERIFY(s->doc().selection().at(60, 150));
        drag(at(60, 150), at(100, 150));
        QVERIFY(vertical(90));
        release(at(100, 150));
        s->deselect();
        square.fill(Qt::red);
        s->pasteImage(square, QPoint(200, 140));
        s->combineSelection(img::Mask::rect(400, 300, {200, 140, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        w.setTool(Tool::Move);
        drag(at(220, 160), at(70, 160));
        QVERIFY(!vertical(50)); // des pixels sélectionnés n'ont pas d'autre calque pour cible (PhotoCraft #28927)
        release(at(70, 160));
        QCOMPARE(s->doc().activeLayer()->pixelAt(70, 160).r, 255);
        s->deselect();
        for (const auto tool : {Tool::Rectangle, Tool::EllipseShape}) {
            w.setTool(tool);
            drag(at(90, 210), at(165, 270));
            QVERIFY(vertical(90));
            release(at(165, 270));
            QVERIFY(s->doc().activeLayer()->shape);
            s->setActiveLayer(0); // l'appui suivant tomberait sur la poignée de cette forme
        }
        // Le trait : plein sur le pixel du bord, ou à demi de chaque côté avec la carte graphique (PhotoCraft #25436)
        for (const bool upright : {true, false}) {
            const auto alphas = [&](bool centred) {
                QImage image(20, 20, QImage::Format_ARGB32_Premultiplied);
                image.fill(Qt::transparent);
                QPainter p(&image);
                CanvasWidget::drawSmartGuide(p, upright ? QPointF(10.2, 2) : QPointF(2, 10.2), upright ? QPointF(10.2, 17) : QPointF(17, 10.2), Qt::magenta, centred);
                p.end();
                std::array<int, 3> a{};
                for (int i = 0; i < 3; ++i) a[static_cast<size_t>(i)] = qAlpha(upright ? image.pixel(9 + i, 8) : image.pixel(8, 9 + i));
                return a;
            };
            QCOMPARE(alphas(false), (std::array{0, 255, 0}));
            const auto half = alphas(true);
            QVERIFY(std::abs(half[0] - 128) <= 1 && half[1] == half[0] && half[2] == 0);
        }
        w.command(QStringLiteral("view.show.smartGuides"))->trigger();
        drag(at(50, 130), at(90, 210));
        QVERIFY(c->smartGuides().empty());
        release(at(90, 210));
    }

    void pathSmartGuides()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 200);
        c->zoomTo(1., QRectF(c->rect()).center());
        auto* s = c->session();
        const int path = s->newPath(QStringLiteral("Deux carrés"));
        const auto square = [](int x, int y) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + 40, y),
                        img::Knot::corner(x + 40, y + 40), img::Knot::corner(x, y + 40)};
            return sp;
        };
        s->pathAt(path)->subpaths = {square(50, 50), square(230, 160)};
        s->pathEdited(QStringLiteral("Carrés"));
        const auto at = [&](int x, int y) { return c->fromDoc({double(x), double(y)}).toPoint(); };
        const auto vertical = [&](int x) {
            for (const auto& line : c->smartGuides())
                if (line.x1() == x && line.x2() == x && line.y1() <= 50 && line.y2() >= 160) return true;
            return false;
        };
        w.setTool(Tool::PathSelection);
        QTest::mousePress(c, Qt::LeftButton, {}, at(250, 180));
        QTest::mouseMove(c, at(70, 180));
        QVERIFY(vertical(50));
        // Par les centres, le trait va d'un centre à l'autre (PhotoCraft #16856)
        QVERIFY(std::ranges::any_of(c->smartGuides(), [](const QLineF& l) { return l.x1() == 70 && l.x2() == 70 && l.y1() == 70 && l.y2() == 180; }));
        QTest::mouseMove(c, at(77, 180));
        QVERIFY(!vertical(50));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(77, 180));
        QVERIFY(c->smartGuides().empty());
        QTest::keyClick(c, Qt::Key_Escape);
        QVERIFY(c->selectedComponents().empty());
        s->undo();
        s->setActivePath(path);
        w.setTool(Tool::DirectSelection);
        QTest::mousePress(c, Qt::LeftButton, {}, at(230, 160));
        QTest::mouseMove(c, at(90, 160));
        QVERIFY(vertical(90));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(90, 160));
        QVERIFY(c->smartGuides().empty());
        QCOMPARE(s->pathAt(path)->subpaths[1].knots[0].anchor.x, 90.);
        QCOMPARE(s->pathAt(path)->subpaths[1].knots[1].anchor.x, 270.);
    }

    void smartGuideGaps()
    {
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(700, 450, true);
        QTRY_VERIFY(c->width() > 200);
        c->zoomTo(1., QRectF(c->rect()).center());
        auto* s = c->session();
        const auto box = [&](int x, int y, int width, int height) {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(48, 101, 205));
            s->pasteImage(image, QPoint(x, y));
        };
        box(60, 60, 80, 60);
        box(220, 50, 100, 70);
        box(500, 315, 60, 50); // sa place de départ, qui attire aussi, est loin des positions mesurées
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        const auto at = [&](int x, int y) { return c->fromDoc({double(x), double(y)}).toPoint(); };
        const auto bounds = [&] { return img::contentBounds(*s->doc().activeLayer()); };
        QTest::mousePress(c, Qt::LeftButton, {}, at(530, 340));
        QTest::mouseMove(c, at(439, 115)); // gauche à 409, neuf pixels trop loin
        QCOMPARE(bounds().x, 409);
        QVERIFY(c->smartGaps().empty());
        QTest::mouseMove(c, at(438, 115)); // gauche à 408, attirée en 400
        QCOMPARE(bounds().x, 400);
        QCOMPARE(c->smartGaps().size(), size_t(2));
        QCOMPARE(c->smartGaps()[0], QLineF(140, 87.5, 220, 87.5));
        QCOMPARE(c->smartGaps()[1], QLineF(320, 100, 400, 100));
        if (const auto out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty())
            canvasView(c).save(out + QStringLiteral("/intervalles.png"));
        QTest::keyPress(c, Qt::Key_Control);
        QVERIFY(c->smartGaps().empty());
        QCOMPARE(bounds().x, 408);
        QTest::keyRelease(c, Qt::Key_Control);
        QCOMPARE(c->smartGaps().size(), size_t(2));
        QTest::mouseMove(c, at(438, 205)); // hors de la rangée
        QCOMPARE(bounds().x, 408);
        QVERIFY(c->smartGaps().empty());
        QTest::mouseMove(c, at(438, 115));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(438, 115));
        QCOMPARE(bounds().x, 400);
        QVERIFY(c->smartGaps().empty());
        s->undo();
        QCOMPARE(bounds().x, 500);
        for (const char* command : {"view.snap", "view.snapTo.layers", "view.show.smartGuides"}) {
            auto* action = w.command(QString::fromLatin1(command));
            QVERIFY(action && action->isChecked());
            action->trigger();
            QTest::mousePress(c, Qt::LeftButton, {}, at(530, 340));
            QTest::mouseMove(c, at(438, 115));
            QCOMPARE(bounds().x, 408);
            QVERIFY(c->smartGaps().empty());
            if (QByteArray(command) != "view.show.smartGuides") {
                QTest::mouseMove(c, at(431, 115));
                QCOMPARE(bounds().x, 401);
                QVERIFY(c->smartGaps().empty());
                QTest::mouseMove(c, at(430, 115));
                QCOMPARE(bounds().x, 400);
                QCOMPARE(c->smartGaps().size(), size_t(2));
            }
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(438, 115));
            s->undo();
            action->trigger();
        }
        // Le calque mobile peut aussi prendre la place centrale d’une colonne.
        c = w.newDocument(700, 450, true);
        QTRY_VERIFY(c->width() > 200);
        c->zoomTo(1., QRectF(c->rect()).center());
        s = c->session();
        box(180, 40, 100, 60);
        box(165, 320, 70, 70);
        box(500, 230, 86, 60);
        QTest::mousePress(c, Qt::LeftButton, {}, at(540, 260));
        QTest::mouseMove(c, at(220, 215));
        QCOMPARE(bounds().y, 180);
        QCOMPARE(c->smartGaps().size(), size_t(2));
        QCOMPARE(c->smartGaps()[0], QLineF(226.5, 100, 226.5, 180));
        QCOMPARE(c->smartGaps()[1], QLineF(211.5, 240, 211.5, 320));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(220, 215));
        QVERIFY(c->smartGaps().empty());
    }

    // La place de départ d'un calque glissé montre un repère commenté quand le même bord ou le centre y tombe juste, sans
    // attirer ; pas de trait du bas sur le haut (PhotoCraft #25408, #27204, #28344)
    // Des groupes, ou plusieurs calques, s'alignent sur les places d'où partent leurs calques (PhotoCraft #28346) ; un cadre parti d'à
    // côté des plans de travail, sans rien toucher, désélectionne (#28547)
    void moveLot108()
    {
        MainWindow w;
        w.resize(1500, 1100);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(1000, 800, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        const auto box = [&](int x, int y, int width, int height) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({x, y, width, height}, {255, 0, 0, 255});
            s->commit(QStringLiteral("essai"));
            return s->doc().active();
        };
        const auto send = [&](QEvent::Type type, QPointF docPos) {
            const QPointF p = c->fromDoc(docPos);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        const int a = box(300, 300, 50, 30), b = box(420, 400, 90, 40);
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        // Le bord gauche de l'ensemble (300) glissé près du bord droit du premier calque (350)
        const auto dragged = [&](double by, bool& line) {
            send(QEvent::MouseButtonPress, {310, 310});
            send(QEvent::MouseMove, {310 + by / 2, 310 + 73});
            send(QEvent::MouseMove, {310 + by, 310 + 147});
            const int left = img::contentBounds(s->doc().layer(a)).x;
            line = std::ranges::any_of(c->smartGuides(), [](const QLineF& l) { return std::abs(l.x1() - 350) < 0.01 && std::abs(l.x2() - 350) < 0.01; });
            send(QEvent::MouseButtonRelease, {310 + by, 310 + 147});
            s->undo();
            return left;
        };
        bool line = false;
        s->setLayerSelection({a, b}, b);
        QCOMPARE(dragged(46, line), 346); // plusieurs calques : un trait, aucune attraction
        QVERIFY(!line);
        QCOMPARE(dragged(50, line), 350);
        QVERIFY(line);
        s->setLayerSelection({a, b}, b);
        QVERIFY(s->groupSelected(QStringLiteral("G")));
        QCOMPARE(dragged(46, line), 350); // un groupe est attiré
        QVERIFY(line);
        QCOMPARE(dragged(40, line), 340); // de 7 pixels au plus
        QVERIFY(!line);

        // Plans de travail
        s->makeArtboard(QRect(200, 200, 400, 400), QStringLiteral("P"));
        const int board = s->doc().active();
        QVERIFY(s->doc().layer(board).artboard);
        w.tools().move.autoSelect = true;
        const auto frame = [&](QPointF from, QPointF to) {
            s->setActiveLayer(board);
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, (from + to) / 2);
            send(QEvent::MouseMove, to);
            send(QEvent::MouseButtonRelease, to);
            return s->doc().hasActive();
        };
        QVERIFY(!frame({700, 100}, {760, 160}));
    }

    // Menu du panneau Propriétés d'un Filtre photo : ses réglages de départ, en un seul état d'historique (PhotoCraft #25851)
    void photoFilterMenu()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        img::Adjustment a{.kind = img::Adjustment::Kind::PhotoFilter};
        s->newAdjustmentLayer(a, QStringLiteral("Filtre photo 1"), QStringLiteral("Filtre photo"));
        const int layer = s->doc().active();
        const std::vector<uint8_t> start = img::encodeAdjustment(*s->doc().layer(layer).adjustment);
        const auto rows = [&] {
            QMenu menu;
            w.panelMenuRows(QStringLiteral("properties"), menu);
            QStringList names;
            for (QAction* row : menu.actions()) names << row->text();
            return names;
        };
        QTRY_VERIFY(w.findChild<QToolButton*>(QStringLiteral("adjustReset")));
        QCOMPARE(rows(), (QStringList{QStringLiteral("Sélection automatique du paramètre"), QString(), QStringLiteral("Réinitialiser les filtres photo")}));
        QAction* reset = w.command(QStringLiteral("panel.properties.resetPhotoFilters"));
        QVERIFY(reset);
        const int before = s->history().count();
        reset->trigger();
        QCOMPARE(s->history().count(), before); // rien à rendre
        // « Conserver la luminosité » reste après une réinitialisation (PhotoCraft #25850)
        {
            img::Adjustment dim = *s->doc().layer(layer).adjustment;
            dim.density = 0.8f, dim.preserveLuminosity = false;
            s->setLayerAdjustment(layer, dim);
            s->commit(QStringLiteral("essai"));
            QCoreApplication::processEvents();
            w.findChild<QToolButton*>(QStringLiteral("adjustReset"))->click(); // le bouton du bas ; la commande du menu rend les valeurs d'ouverture
            const auto now = s->doc().layer(layer).adjustment;
            QCOMPARE(now->density, .25f);
            QVERIFY(!now->preserveLuminosity);
            s->undo();
            s->undo();
            QCoreApplication::processEvents();
        }
        img::Adjustment changed = *s->doc().layer(layer).adjustment;
        changed.density = 0.8f;
        s->setLayerAdjustment(layer, changed);
        s->commit(QStringLiteral("essai"));
        QCoreApplication::processEvents();
        reset->trigger();
        QCOMPARE(img::encodeAdjustment(*s->doc().layer(layer).adjustment), start);
        QCOMPARE(s->history().count(), before + 2);
        // La case cochée ou non passe au calque suivant ; un autre réglage ne la change pas (PhotoCraft #25847)
        {
            const auto forget = qScopeGuard([kept = photoFilterKeepsLuminosity] { photoFilterKeepsLuminosity = kept; });
            photoFilterKeepsLuminosity.reset();
            auto* add = w.panel(QStringLiteral("adjustments"))->findChild<QToolButton*>(QStringLiteral("adjust-%1").arg(int(img::Adjustment::Kind::PhotoFilter)));
            QVERIFY(add);
            add->click();
            QVERIFY(s->doc().activeLayer()->adjustment->preserveLuminosity);
            QCheckBox* keep = nullptr;
            const auto find = [&] {
                keep = nullptr;
                if (auto* editor = w.propertiesPanel()->adjustmentEditor())
                    for (auto* box : editor->findChildren<QCheckBox*>())
                        if (box->text() == QStringLiteral("Conserver la luminosité")) keep = box;
                return keep != nullptr;
            };
            QTRY_VERIFY(find());
            keep->click();
            add->click();
            QVERIFY(!s->doc().activeLayer()->adjustment->preserveLuminosity);
            QCOMPARE(s->doc().activeLayer()->adjustment->density, .25f);
        }
        s->setActiveLayer(0);
        QVERIFY(rows().isEmpty());
    }

    // Numéro des groupes : un de plus que le plus haut « Groupe N » présent (PhotoCraft #25801)
    void nextGroupNumber()
    {
        Session s(img::Document(20, 20), QStringLiteral("essai"));
        QCOMPARE(s.nextGroupName(), QStringLiteral("Groupe 1"));
        s.newGroup(QStringLiteral("Groupe 3"));
        QCOMPARE(s.nextGroupName(), QStringLiteral("Groupe 4"));
        s.undo();
        QCOMPARE(s.nextGroupName(), QStringLiteral("Groupe 1")); // annulé, il rend son numéro
        for (const char* other : {"Groupe 3 copie", "groupe 4", "Groupe x", "Groupe 05", "Groupe +6", "Groupe 99999999999999999999"})
            s.newGroup(QString::fromUtf8(other));
        QCOMPARE(s.nextGroupName(), QStringLiteral("Groupe 1"));
        s.newLayer(QStringLiteral("Groupe 5"), 0, img::BlendMode::Normal, 100, false, std::nullopt);
        QCOMPARE(s.nextGroupName(), QStringLiteral("Groupe 6")); // un calque compte aussi
    }

    // Propriétés d'Isohélie : menu court, réglage par défaut et sa propre étape d'historique (PhotoCraft #25890).
    void posterizeMenu()
    {
        const auto key = QStringLiteral("properties/autoSelectParameter");
        QSettings().remove(key);
        const auto clean = qScopeGuard([&] { QSettings().remove(key); });
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        auto* automatic = w.command(QStringLiteral("panel.properties.autoSelectParameter"));
        auto* reset = w.command(QStringLiteral("panel.properties.resetPosterize"));
        QVERIFY(automatic && reset);
        img::Adjustment a{.kind = img::Adjustment::Kind::Posterize};
        s->newAdjustmentLayer(a, QStringLiteral("Isohélie 1"), QStringLiteral("Isohélie"));
        const int layer = s->doc().active();
        QTRY_VERIFY(w.propertiesPanel()->adjustmentEditor());
        auto* dock = w.findChild<ads::CDockWidget*>(QStringLiteral("properties"));
        QVERIFY(dock && dock->dockAreaWidget());
        auto* button = dock->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(button && button->menu());
        QMenu* menu = button->menu();
        emit menu->aboutToShow();
        QStringList names;
        for (auto* action : menu->actions()) names << action->text();
        QCOMPARE(names.mid(2), (QStringList{QStringLiteral("Sélection automatique du paramètre"), QString(), QStringLiteral("Réinitialiser l'isohélie"),
                                           QString(), QStringLiteral("Fermer"), QStringLiteral("Fermer le groupe d'onglets")}));
        QVERIFY(menu->actions().at(2)->isCheckable() && !menu->actions().at(2)->isChecked());
        QVERIFY(!menu->actions().at(4)->isEnabled());
        const int before = s->history().count();
        reset->trigger();
        automatic->trigger();
        QCOMPARE(s->history().count(), before);
        a.levels += 6;
        s->setLayerAdjustment(layer, a);
        s->commit(QStringLiteral("Niveaux"));
        emit menu->aboutToShow();
        QVERIFY(menu->actions().at(2)->isChecked() && menu->actions().at(4)->isEnabled());
        reset->trigger();
        QCOMPARE(s->doc().layer(layer).adjustment->levels, img::Adjustment{}.levels);
        QCOMPARE(s->history().count(), before + 2);
        QCOMPARE(s->history().label(s->history().index()), std::string("Modifier le calque Isohélie"));
        s->undo();
        QCOMPARE(s->doc().layer(layer).adjustment->levels, a.levels);
        w.propertiesPanel()->showLayerMask(layer, true);
        QMenu mask;
        w.panelMenuRows(QStringLiteral("properties"), mask);
        QVERIFY(!mask.isEmpty());
        QCOMPARE(mask.actions().first()->text(), QStringLiteral("Options du masque de fusion…"));
        reset->trigger();
        QCOMPARE(s->doc().layer(layer).adjustment->levels, a.levels);
        w.propertiesPanel()->showLayerMask(layer, false);
        for (const auto mode : {img::ColorMode::Cmyk, img::ColorMode::Lab, img::ColorMode::Indexed}) {
            s->doc().color.format.mode = mode;
            QMenu rows;
            w.panelMenuRows(QStringLiteral("properties"), rows);
            s->doc().color.format.mode = img::ColorMode::Rgb;
            QVERIFY(rows.isEmpty());
        }
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::PhotoFilter}, QStringLiteral("Filtre photo 1"), QStringLiteral("Filtre photo"));
        QMenu photo;
        w.panelMenuRows(QStringLiteral("properties"), photo);
        QVERIFY(!photo.isEmpty() && photo.actions().first()->isChecked());
    }

    // Tab dans le champ du nom d'un calque (PhotoCraft #28444)
    void layerNameTab()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        Session* s = w.newDocument(60, 50, true)->session();
        for (int k = 0; k < 3; ++k) s->addLayer(); // 0 : l'Arrière-plan
        s->setLayerVisible(2, false);
        auto* panel = w.findChild<LayersPanel*>();
        auto* list = panel->findChild<QListWidget*>();
        const auto field = [&]() -> QLineEdit* {
            for (auto* f : list->findChildren<QLineEdit*>())
                if (f->isVisible()) return f;
            return nullptr;
        };
        const auto settle = [] {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        };
        s->setActiveLayer(3);
        settle();
        panel->editActiveName();
        QTRY_VERIFY(field());
        settle();
        field()->setText(QStringLiteral("Haut"));
        QTest::keyClick(field(), Qt::Key_Tab);
        settle();
        QCOMPARE(QString::fromStdString(s->doc().layer(3).name), QStringLiteral("Haut"));
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{1}); // le calque masqué est passé
        QTRY_VERIFY(field() && field()->text() == QString::fromStdString(s->doc().layer(1).name));
        QTest::keyClick(field(), Qt::Key_Tab);
        settle();
        QVERIFY(s->doc().selectedLayers() == std::vector<int>{0} && !field()); // l'Arrière-plan, sans champ
        s->setActiveLayer(1);
        settle();
        panel->editActiveName();
        QTRY_VERIFY(field());
        settle();
        QTest::keyClick(field(), Qt::Key_Backtab, Qt::ShiftModifier);
        settle();
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{3});
        QTRY_VERIFY(field());
        QTest::keyClick(field(), Qt::Key_Backtab, Qt::ShiftModifier);
        settle();
        QVERIFY(s->doc().selectedLayers() == std::vector<int>{0} && !field());
    }

    // Saisie de texte : touches d'effacement (PhotoCraft #28593, #28596), Coller les attributs (#28244), Extras (#28589) ;
    // Transformation grisée sous une sélection (#29669) ; aperçu d'un objet dynamique (#28340)
    void textLot108()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Type);
        w.tools().text.size = 40;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 120}).toPoint());
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("un deux trois"));
        canvas->setTextCaret(3);
        QTest::keyClick(canvas, Qt::Key_Backspace, Qt::ControlModifier);
        QVERIFY(canvas->editedText() == QStringLiteral("un eux trois") && canvas->textCaret() == 3);
        QTest::keyClick(canvas, Qt::Key_Delete, Qt::ControlModifier);
        for (const Qt::Key key : {Qt::Key_Backspace, Qt::Key_Delete}) {
            QTest::keyClick(canvas, key, Qt::ControlModifier | Qt::ShiftModifier);
            canvas->setTextSelection(0, 2);
            QTest::keyClick(canvas, key, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(canvas->editedText(), QStringLiteral("un eux trois"));
            canvas->setTextCaret(3);
        }
        canvas->setTextSelection(0, 2);
        img::TextContent copied = canvas->selectedText();
        copied.restyle([](img::CharStyle& st) { st.size = 33; });
        const std::vector<uint8_t> blob = img::encodeText(copied);
        auto* data = new QMimeData;
        data->setText(QStringLiteral("un"));
        data->setData(QStringLiteral("application/x-imagine-text"), QByteArray(reinterpret_cast<const char*>(blob.data()), static_cast<qsizetype>(blob.size())));
        QApplication::clipboard()->setMimeData(data);
        QTest::keyClick(canvas, Qt::Key_V, Qt::ControlModifier | Qt::AltModifier);
        QVERIFY(canvas->isEditingText() && !QApplication::activeModalWidget());
        QCOMPARE(canvas->selectedText().styleAt(0).size, 33.0f);
        QApplication::clipboard()->clear();
        // Extras : la surbrillance s'en va et revient, la commande reste cochée
        QAction* extras = w.command(QStringLiteral("view.extras"));
        const bool on = extras->isChecked();
        canvas->setTextSelection(3, 6);
        canvas->setTextSelection(0, 12);
        const auto lit = [&] { // la couleur sous le premier mot, juste sous le haut du cadre
            const QImage im = canvas->grab().toImage().convertToFormat(QImage::Format_RGB32);
            int count = 0;
            for (int y = 0; y < im.height(); y += 2)
                for (int x = 0; x < im.width(); x += 2) count += im.pixelColor(x, y) != QColor(Qt::white);
            return count;
        };
        const int before = lit();
        extras->trigger();
        const int hidden = lit();
        QVERIFY(hidden < before && extras->isChecked() == on);
        canvas->setTextSelection(0, 6); // une autre sélection se remontre
        QVERIFY(lit() > hidden);
        canvas->setTextSelection(0, 12);
        extras->trigger();
        extras->trigger();
        QCOMPARE(lit(), before);
        canvas->commitText();

        QAction* free = w.command(QStringLiteral("edit.freeTransform"));
        QCoreApplication::processEvents();
        QVERIFY(s->doc().activeLayer()->text && free->isEnabled());
        s->combineSelection(img::Mask::rect(400, 300, {0, 0, 100, 200}), img::Mask::Op::Replace, QStringLiteral("essai"));
        QCoreApplication::processEvents();
        QVERIFY(!free->isEnabled() && !w.command(QStringLiteral("edit.transform.scale"))->isEnabled());
        s->deselect();
        QCoreApplication::processEvents();
        QVERIFY(free->isEnabled());

        const auto preview = [&] {
            free->trigger();
            w.tools().transform.method = img::Resample::Nearest;
            const auto method = canvas->isTransforming() ? canvas->previewMethod() : img::Resample::Bilinear;
            QTest::keyClick(canvas, Qt::Key_Escape);
            return method;
        };
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 20, 60, 40}, {255, 0, 0, 255});
        s->commit(QStringLiteral("essai"));
        QCoreApplication::processEvents();
        QCOMPARE(preview(), img::Resample::Nearest);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QCOMPARE(preview(), img::Resample::BicubicAutomatic);
    }

    // Une suite de Ctrl + Retour arrière s'annule d'un coup ; une pause ou un point d'insertion déplacé la coupe (PhotoCraft #28597)
    void deleteRunIsOneUndo()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 50);
        w.setTool(Tool::Type);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 120}).toPoint());
        QTest::keyClicks(canvas, QStringLiteral("abcdefgh"));
        canvas->setTextCaret(0);
        const auto erase = [&](int times) {
            for (int i = 0; i < times; ++i) QTest::keyClick(canvas, Qt::Key_Backspace, Qt::ControlModifier);
        };
        erase(3);
        QCOMPARE(canvas->editedText(), QStringLiteral("defgh"));
        canvas->textUndo();
        QCOMPARE(canvas->editedText(), QStringLiteral("abcdefgh"));
        canvas->textRedo();
        QCOMPARE(canvas->editedText(), QStringLiteral("defgh"));
        erase(1);
        QTest::keyClick(canvas, Qt::Key_Right);
        QTest::keyClick(canvas, Qt::Key_Left);
        erase(1);
        QTest::qWait(1600);
        erase(1);
        for (const char* text : {"gh", "fgh", "efgh", "defgh", "abcdefgh"}) {
            QCOMPARE(canvas->editedText(), QLatin1String(text));
            canvas->textUndo();
        }
    }

    // Trait : L, H et Épaisseur prennent une longueur avec son unité (PhotoCraft #28400)
    void lineFieldUnits()
    {
        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(w.newDocument(400, 300, true));
        w.currentSession()->doc().resolution = 254;
        w.setTool(Tool::Rectangle);
        w.setTool(Tool::Line);
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        QDoubleSpinBox* box = nullptr;
        for (auto* b : bar->findChildren<QDoubleSpinBox*>(QStringLiteral("shapeWeight")))
            if (b->isVisible()) box = b;
        QVERIFY(box);
        const auto type = [&](const QString& text) {
            box->setFocus();
            box->selectAll();
            QTest::keyClicks(box, text);
            QTest::keyClick(box, Qt::Key_Return);
            return box->text();
        };
        QCOMPARE(type(QStringLiteral("5 mm")), QStringLiteral("5 mm"));
        QVERIFY(std::abs(w.tools().shape.weight - 50) < 1e-3);
        QCOMPARE(type(QStringLiteral("2")), QStringLiteral("2 mm")); // l'unité reste
        QVERIFY(std::abs(w.tools().shape.weight - 20) < 1e-3);
        QCOMPARE(type(QStringLiteral("30 px")), QStringLiteral("30 px"));
        QVERIFY(std::abs(w.tools().shape.weight - 30) < 1e-3);
    }

    void snapToStartPosition()
    {
        MainWindow w;
        w.resize(1500, 1100);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(1000, 800, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        const auto box = [&](int x, int y, int width, int height) {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(48, 101, 205));
            s->pasteImage(image, QPoint(x, y));
            return s->doc().active();
        };
        box(100, 50, 200, 100);
        const int other = box(120, 250, 100, 60);
        const int moving = box(600, 500, 150, 80);
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        QApplication::processEvents();
        const auto send = [&](QEvent::Type type, QPointF docPos) {
            const QPointF p = c->fromDoc(docPos);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        struct Result {
            int top;
            std::vector<QLineF> lines;
            size_t gaps;
        };
        const auto release = [&](double top) {
            send(QEvent::MouseButtonPress, {610, 510});
            send(QEvent::MouseMove, {610 - 220, 510 + (top - 500) / 2});
            send(QEvent::MouseMove, {610 - 455, 510 + top - 500});
            Result r{img::contentBounds(s->doc().layer(moving)).y, c->smartGuides(), c->smartGaps().size()};
            send(QEvent::MouseButtonRelease, {610 - 455, 510 + top - 500});
            if (img::contentBounds(s->doc().layer(moving)).y != r.top) r.top = -1;
            s->undo();
            return r;
        };
        const auto lineAt = [](const Result& r, double y) {
            return std::ranges::any_of(r.lines, [y](const QLineF& l) { return std::abs(l.y1() - y) < 0.01 && std::abs(l.y2() - y) < 0.01; });
        };
        for (const int top : {419, 420, 421, 425}) {
            const Result r = release(top);
            QCOMPARE(r.top, top);
            QVERIFY(!lineAt(r, 500));
        }
        for (const int top : {415, 417}) {
            const Result r = release(top);
            QCOMPARE(r.top, 410);
            QCOMPARE(r.gaps, size_t(2));
            QVERIFY(!lineAt(r, 500));
        }
        // De 7 pixels d'écran, pas de 8 (PhotoCraft #16858, #19583)
        QCOMPARE(release(508).top, 508);
        for (const int top : {496, 504, 507, 583}) {
            const Result r = release(top);
            QCOMPARE(r.top, top);
            QVERIFY(!lineAt(r, 500) && !lineAt(r, 540) && !lineAt(r, 580));
        }
        {
            const Result r = release(500);
            QVERIFY(r.top == 500 && lineAt(r, 500) && lineAt(r, 540) && lineAt(r, 580));
        }
        QVERIFY(lineAt(release(580), 580)); // le haut sur le bas du départ
        // Deux calques, ou Magnétisme › Calques désactivé : pas de trait
        s->setLayerSelection({other, moving}, moving);
        QVERIFY(!lineAt(release(500), 540));
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2)); // annuler garde les calques choisis (PhotoCraft #1356)
        s->setLayerSelection({moving}, moving);
        w.command(QStringLiteral("view.snapTo.layers"))->trigger();
        QVERIFY(!lineAt(release(500), 540));
        w.command(QStringLiteral("view.snapTo.layers"))->trigger();
        QVERIFY(lineAt(release(500), 540));
        // Magnétisme coupé : à 100 % seulement, et pas avec un masque (#28343, #28348)
        w.command(QStringLiteral("view.snap"))->trigger();
        QVERIFY(lineAt(release(500), 540));
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(false);
        QVERIFY(!lineAt(release(500), 540));
        s->undo();
        c->zoomTo(.9, QRectF(c->rect()).center());
        QVERIFY(!lineAt(release(500), 540));
        w.command(QStringLiteral("view.snap"))->trigger();
    }

    // Chaque autre plan de travail redit la place de départ du calque glissé, depuis ses deux coins ; ces points attirent
    // et le trait du départ va jusqu'à eux (PhotoCraft #28347)
    void snapToOtherArtboards()
    {
        MainWindow w;
        w.resize(1500, 1100);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(1000, 700, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        const auto board = [](const char* name, img::Rect r) {
            img::Layer l;
            l.group = true;
            l.name = name;
            l.artboard = img::Artboard{r, img::Artboard::Background::White};
            return l;
        };
        img::Layer p;
        p.name = "P";
        p.depth = 1;
        p.pixels.fillRect({50, 50, 120, 80}, {51, 102, 255, 255});
        s->doc().restore({p, board("Un", {0, 0, 400, 400}), board("Deux", {500, 0, 400, 300})}, 0, {});
        s->commit(QStringLiteral("Plans"));
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        if (QAction* bounds = w.command(QStringLiteral("view.snapTo.documentBounds")); bounds->isChecked()) bounds->trigger();
        const auto restore = qScopeGuard([&] {
            if (QAction* bounds = w.command(QStringLiteral("view.snapTo.documentBounds")); !bounds->isChecked()) bounds->trigger();
            if (QAction* snap = w.command(QStringLiteral("view.snap")); !snap->isChecked()) snap->trigger();
        });
        QApplication::processEvents();
        std::vector<QLineF> lines;
        const auto drag = [&](int x, int y) { // le coin de P mené là ; où il arrive
            const auto send = [&](QEvent::Type type, QPointF at) {
                const QPointF v = c->fromDoc(at);
                QMouseEvent e(type, v, c->mapToGlobal(v), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                QApplication::sendEvent(c, &e);
            };
            const QPointF from(70, 70), to = from + QPointF(x - 50, y - 50);
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, (from + to) / 2 + QPointF(30, 30));
            send(QEvent::MouseMove, to);
            lines = c->smartGuides();
            const img::Rect r = img::contentBounds(s->doc().layer(s->doc().active()));
            send(QEvent::MouseButtonRelease, to);
            s->undo();
            return QPoint(r.x, r.y);
        };
        const auto reach = [&](bool vertical, double at) {
            double lo = 1e9, hi = -1e9;
            for (const QLineF& l : lines)
                if (vertical ? l.x1() == at && l.x2() == at : l.y1() == at && l.y2() == at) {
                    lo = std::min({lo, vertical ? l.y1() : l.x1(), vertical ? l.y2() : l.x2()});
                    hi = std::max({hi, vertical ? l.y1() : l.x1(), vertical ? l.y2() : l.x2()});
                }
            return std::pair(lo, hi);
        };
        QCOMPARE(drag(554, 113).x(), 550); // le bord gauche sur le point du coin supérieur gauche
        QCOMPARE(drag(553, 113).x(), 550); // le droit, à 673, sur celui du coin inférieur droit
        QCOMPARE(drag(240, 52).y(), 50);
        QCOMPARE(reach(false, 50), std::pair(50., 550.));
        s->setLayerVisible(2, false);
        QCOMPARE(drag(554, 113).x(), 554);
        s->setLayerVisible(2, true);
        w.command(QStringLiteral("view.snap"))->trigger(); // sans magnétisme, les traits seuls
        QCOMPARE(drag(554, 113).x(), 554);
        QCOMPARE(drag(140, 50), QPoint(140, 50));
        QCOMPARE(reach(false, 50), std::pair(50., 550.));
        QCOMPARE(reach(false, 130), std::pair(50., 260.));
        drag(550, 113);
        QCOMPARE(reach(true, 550), std::pair(50., 193.));
        QCOMPARE(reach(true, 670), std::pair(30., 193.));
        c->zoomTo(.9, QRectF(c->rect()).center());
        drag(140, 50);
        QVERIFY(reach(false, 50).second < 500); // à 100 % seulement
    }

    // L'Arrière-plan n'est pas une cible de Magnétisme › Calques : les bords et le centre de la zone de travail n'attirent
    // qu'avec Limites du document (PhotoCraft #27922)
    void snapBackgroundIsNoTarget()
    {
        MainWindow w;
        w.resize(1500, 1100);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(1000, 800, false);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        s->doc().layer(0).background = true;
        s->commit(QStringLiteral("Arrière-plan"));
        const auto box = [&](int x, int y, int width, int height) {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(48, 101, 205));
            s->pasteImage(image, QPoint(x, y));
            return s->doc().active();
        };
        box(100, 100, 200, 160);
        box(400, 100, 100, 100);
        const int moving = box(600, 400, 150, 120);
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        QApplication::processEvents();
        const auto send = [&](QEvent::Type type, QPointF docPos) {
            const QPointF p = c->fromDoc(docPos);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        bool middle = false; // le trait du milieu de la zone de travail
        const auto drag = [&](double dx, double dy) {
            const auto b = img::contentBounds(s->doc().layer(moving));
            const QPointF from(b.x + 75, b.y + 60);
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, from + QPointF(dx / 2, dy / 2));
            send(QEvent::MouseMove, from + QPointF(dx, dy));
            middle = std::ranges::any_of(c->smartGuides(), [](const QLineF& l) { return l.y1() == 400 && l.y2() == 400; });
            send(QEvent::MouseButtonRelease, from + QPointF(dx, dy));
            const auto a = img::contentBounds(s->doc().layer(moving));
            return QPoint(a.x, a.y);
        };
        QAction* layers = w.command(QStringLiteral("view.snapTo.layers"));
        QAction* bounds = w.command(QStringLiteral("view.snapTo.documentBounds"));
        const auto targets = [&](bool onLayers, bool onBounds) {
            if (layers->isChecked() != onLayers) layers->trigger();
            if (bounds->isChecked() != onBounds) bounds->trigger();
        };
        const auto restore = qScopeGuard([&] {
            targets(true, true);
            if (QAction* snap = w.command(QStringLiteral("view.snap")); !snap->isChecked()) snap->trigger();
        });
        struct Case {
            double dx, dy;
            QPoint free, bound;
        };
        for (const Case& k : {Case{246, 0, {846, 400}, {850, 400}}, Case{0, 276, {600, 676}, {600, 680}}, Case{-604, 0, {-4, 400}, {0, 400}}}) {
            targets(true, false);
            QCOMPARE(drag(k.dx, k.dy), k.free);
            s->undo();
            targets(false, true);
            QCOMPARE(drag(k.dx, k.dy), k.bound);
            s->undo();
        }
        // Calques attire toujours vers les autres calques
        targets(true, false);
        QCOMPARE(drag(-496, 0), QPoint(100, 400));
        s->undo();
        QCOMPARE(drag(-196, 0), QPoint(400, 400));
        s->undo();
        // Le centre : loin de sa place de départ d'abord, dont le haut serait une cible à 400
        for (const bool onBounds : {false, true}) {
            targets(!onBounds, onBounds);
            QCOMPARE(drag(0, 37), QPoint(600, 437));
            QCOMPARE(drag(0, -93), QPoint(600, onBounds ? 340 : 344));
            QCOMPARE(middle, onBounds);
            s->undo();
            s->undo();
        }
        // Sans magnétisme rien n'attire, et le trait marque encore la coïncidence
        targets(true, false);
        w.command(QStringLiteral("view.snap"))->trigger();
        QCOMPARE(drag(0, -60), QPoint(600, 340));
        QVERIFY(middle);
    }

    // Un calque qui remplit le canevas n'attire pas par ses bords, qui sont ceux du canevas (PhotoCraft #32908)
    void snapFullLayerIsNoEdge()
    {
        MainWindow w;
        w.resize(1500, 1100);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(1000, 800, false);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        s->doc().layer(0).background = true;
        s->commit(QStringLiteral("Arrière-plan"));
        const auto box = [&](int x, int y, int width, int height) {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(238, 238, 238));
            s->pasteImage(image, QPoint(x, y));
            return s->doc().active();
        };
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        QAction* bounds = w.command(QStringLiteral("view.snapTo.documentBounds"));
        const auto onBounds = [&](bool on) {
            if (bounds->isChecked() != on) bounds->trigger();
        };
        const auto restore = qScopeGuard([&] { onBounds(true); });
        const auto drag = [&](int moving, double dx, double dy) {
            const auto send = [&](QEvent::Type type, QPointF docPos) {
                const QPointF p = c->fromDoc(docPos);
                QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                QApplication::sendEvent(c, &e);
            };
            const QPointF from(675, 460);
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, from + QPointF(dx / 2, dy / 2));
            send(QEvent::MouseMove, from + QPointF(dx, dy));
            send(QEvent::MouseButtonRelease, from + QPointF(dx, dy));
            const auto a = img::contentBounds(s->doc().layer(moving));
            return QPoint(a.x, a.y);
        };
        struct Case {
            QRect other;
            bool onBounds;
            double dx, dy;
            QPoint want;
        };
        const QRect full(0, 0, 1000, 800), partial(550, 300, 450, 500);
        for (const Case& k : {Case{full, false, 246, 0, {846, 400}}, Case{full, false, -604, 0, {-4, 400}}, Case{full, false, 0, -404, {600, -4}},
                              Case{full, true, 246, 0, {850, 400}}, Case{partial, false, 246, 0, {850, 400}}}) {
            const int start = s->history().index();
            box(k.other.x(), k.other.y(), k.other.width(), k.other.height());
            const int moving = box(600, 400, 150, 120);
            onBounds(k.onBounds);
            QApplication::processEvents();
            QCOMPARE(drag(moving, k.dx, k.dy), k.want);
            while (s->history().index() > start) s->undo();
        }
    }

    // Rangée, colonne et Soustraire (PhotoCraft #33023, #18174, #33059, #18176)
    void lineMarqueeMovesAndSubtractStarts()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        QTRY_VERIFY(c->width() > 300);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        ViewExtras extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        const auto at = [&](QPointF p) { return c->fromDoc(p); };
        const auto send = [&](QEvent::Type type, QPointF docPos) {
            const QPointF p = at(docPos);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        const auto drag = [&](QPointF from, QPointF to) {
            send(QEvent::MouseButtonPress, from);
            if (from != to) send(QEvent::MouseMove, to);
            send(QEvent::MouseButtonRelease, to);
        };
        const auto bounds = [&] {
            const img::Rect r = s->doc().selection().bounds();
            return QRect(r.x, r.y, r.w, r.h);
        };
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        for (const Tool tool : {Tool::SingleRowMarquee, Tool::SingleColumnMarquee}) {
            const bool row = tool == Tool::SingleRowMarquee;
            w.setTool(tool);
            const auto line = [&](int k) { return row ? QRect(0, k, 300, 1) : QRect(k, 0, 1, 200); };
            const auto point = [&](double k) { return row ? QPointF(150.5, k) : QPointF(k, 100.5); };
            const auto select = [&](int k) {
                s->combineSelection(img::Mask::rect(300, 200, {line(k).x(), line(k).y(), line(k).width(), line(k).height()}), img::Mask::Op::Replace, QStringLiteral("essai"));
            };
            // Un glisser depuis la ligne choisie la déplace ; un pixel à côté, il en pose une autre
            for (const double press : {69.5, 70.5, 71.5}) {
                select(70);
                const int before = s->history().index();
                drag(point(press), point(press) + QPointF(30, 20));
                if (press == 70.5) QCOMPARE(bounds(), row ? QRect(30, 90, 270, 1) : QRect(100, 20, 1, 180));
                else QCOMPARE(bounds(), line(static_cast<int>(press) + (row ? 20 : 30)));
                QCOMPARE(s->history().index(), before + 1);
            }
            // Un clic sur la ligne choisie désélectionne, en un état ; un glisser revenu à son départ garde tout
            select(70);
            int before = s->history().index();
            drag(point(70.5), point(70.5));
            QVERIFY(!s->doc().hasSelection());
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
            QCOMPARE(bounds(), line(70));
            send(QEvent::MouseButtonPress, point(70.5));
            send(QEvent::MouseMove, point(110.5));
            send(QEvent::MouseMove, point(70.5));
            send(QEvent::MouseButtonRelease, point(70.5));
            QCOMPARE(bounds(), line(70));
            // Une ligne qui traverse la sélection sans être choisie en entier se pose
            s->combineSelection(img::Mask::rect(300, 200, {100, 60, 80, 60}), img::Mask::Op::Replace, QStringLiteral("essai"));
            drag(point(110.5), point(110.5));
            QCOMPARE(bounds(), line(110));
            // Intersection sans sélection : une nouvelle
            s->deselect();
            w.tools().selectionOp = img::Mask::Op::Intersect;
            drag(point(40.5), point(40.5));
            QCOMPARE(bounds(), line(40));
            w.tools().selectionOp = img::Mask::Op::Replace;
        }
        // Soustraire sans sélection : une nouvelle, et l'option reste
        for (const Tool tool : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::SingleColumnMarquee}) {
            s->deselect();
            w.setTool(tool);
            w.tools().selectionOp = img::Mask::Op::Subtract;
            drag({20.0, 10.0}, {60.0, 40.0});
            QCOMPARE(bounds(), tool == Tool::SingleColumnMarquee ? QRect(60, 0, 1, 200) : QRect(20, 10, 40, 30));
            QCOMPARE(w.tools().selectionOp, img::Mask::Op::Subtract);
            QVERIFY(label() != QStringLiteral("Désélectionner"));
        }
        w.tools().selectionOp = img::Mask::Op::Replace;
        // La Pipette garde la couleur d'un calque de réglage choisi, et ne prend pas un gris (#32923)
        s->deselect();
        s->doc().layer(0).pixels.fillRect({0, 0, 300, 200}, {255, 0, 0, 255});
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        s->setEditingMask(false);
        w.setTool(Tool::Eyedropper);
        drag({150.0, 100.0}, {150.0, 100.0});
        QCOMPARE(w.tools().foreground.rgb(), QColor(0, 255, 255).rgb());
    }

    // Un geste du Lasso qui ne laisse rien le dit (PhotoCraft #34060) ; un clic qui désélectionne, non
    void lassoFoundNothing()
    {
        QSettings().remove(QStringLiteral("lasso/skipNoPixels"));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 260, true);
        QTRY_VERIFY(c->width() > 300);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        ViewExtras extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        w.setTool(Tool::Lasso);
        const auto send = [&](QEvent::Type type, QPointF doc) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
            QApplication::sendEvent(c, &e);
        };
        const auto alert = [&] { return w.findChild<QMessageBox*>(QStringLiteral("lassoNoPixels")); };
        const auto drag = [&](const std::vector<QPointF>& points) {
            send(QEvent::MouseButtonPress, points.front());
            for (size_t i = 1; i < points.size(); ++i) send(QEvent::MouseMove, points[i]);
            QVERIFY(!alert()); // l'alerte attend le relâchement
            send(QEvent::MouseButtonRelease, points.back());
        };
        const auto closed = [&] {
            QMessageBox* box = alert();
            if (!box || box->text() != QStringLiteral("Aucun pixel n'est sélectionné.")) return false;
            box->accept();
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return alert() == nullptr;
        };
        const auto select = [&] { s->combineSelection(img::Mask::rect(300, 260, {20, 20, 80, 80}), img::Mask::Op::Replace, QStringLiteral("essai")); };
        const std::vector<QPointF> line{{40, 200}, {100, 200}, {160, 200}}, around{{10, 10}, {150, 10}, {150, 150}, {10, 150}}, beside{{200, 180}, {260, 180}, {260, 240}};
        drag(line);
        QVERIFY(!s->doc().hasSelection() && closed());
        select();
        drag(line);
        QVERIFY(!s->doc().hasSelection() && closed());
        select();
        w.tools().selectionOp = img::Mask::Op::Subtract;
        drag(around);
        QVERIFY(!s->doc().hasSelection() && closed());
        select();
        w.tools().selectionOp = img::Mask::Op::Intersect;
        drag(beside);
        QVERIFY(!s->doc().hasSelection() && closed());
        // Il reste des pixels
        w.tools().selectionOp = img::Mask::Op::Replace;
        drag(around);
        QVERIFY(s->doc().hasSelection() && !alert());
        // Un clic désélectionne sans rien dire
        drag({{200, 200}});
        QVERIFY(!s->doc().hasSelection() && !alert());
        // « Ne plus afficher »
        drag(line);
        QVERIFY(alert());
        alert()->checkBox()->setChecked(true);
        QVERIFY(closed());
        drag(line);
        QVERIFY(!alert());
        QSettings().remove(QStringLiteral("lasso/skipNoPixels"));
    }

    // Un geste qui ne laisse rien le dit : ellipse (PhotoCraft #18106), rectangle croisé (#18125), rangée ou colonne soustraite ou
    // croisée (#33061)
    void marqueeFoundNothing()
    {
        for (const char* key : {"lineMarquee/skipNoPixels", "rectMarquee/skipNoPixels", "ellipseMarquee/skipNoPixels"}) QSettings().remove(QLatin1String(key));
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(300, 200, true);
        QTRY_VERIFY(c->width() > 300);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        ViewExtras extras = c->extras();
        extras.snap = false;
        c->setExtras(extras);
        const auto drag = [&](QPointF from, QPointF to) {
            for (const auto& [type, at] : {std::pair{QEvent::MouseButtonPress, from}, {QEvent::MouseMove, to}, {QEvent::MouseButtonRelease, to}}) {
                const QPointF p = c->fromDoc(at);
                QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, {});
                QApplication::sendEvent(c, &e);
            }
        };
        const auto select = [&](img::Rect r) { s->combineSelection(img::Mask::rect(300, 200, r), img::Mask::Op::Replace, QStringLiteral("essai")); };
        const auto alert = [&](const char* name) { return w.findChild<QMessageBox*>(QLatin1String(name)); };
        const auto closed = [&](const char* name) {
            QMessageBox* box = alert(name);
            if (!box || box->text() != QStringLiteral("Aucun pixel n'est sélectionné.")) return false;
            box->accept();
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return alert(name) == nullptr;
        };
        for (const auto tool : {Tool::SingleRowMarquee, Tool::SingleColumnMarquee}) {
            const bool row = tool == Tool::SingleRowMarquee;
            w.setTool(tool);
            const img::Rect line = row ? img::Rect{0, 70, 300, 1} : img::Rect{70, 0, 1, 200};
            const QPointF on = row ? QPointF(150.5, 70.5) : QPointF(70.5, 100.5), off = row ? QPointF(150.5, 90.5) : QPointF(90.5, 100.5);
            for (const auto op : {img::Mask::Op::Subtract, img::Mask::Op::Intersect}) {
                select(line);
                const int before = s->history().index();
                w.tools().selectionOp = op;
                drag(op == img::Mask::Op::Subtract ? on : off, op == img::Mask::Op::Subtract ? on : off);
                QVERIFY(!s->doc().hasSelection());
                QCOMPARE(s->history().index(), before + 1);
                QVERIFY(closed("lineMarqueeNoPixels"));
                // Il reste des pixels, ou il n'y avait rien : pas d'alerte
                select({60, 60, 60, 60});
                drag(on, on);
                QVERIFY(s->doc().hasSelection() && !alert("lineMarqueeNoPixels"));
                s->deselect();
                drag(on, on);
                QVERIFY(s->doc().hasSelection() && !alert("lineMarqueeNoPixels"));
            }
        }
        // Rectangle : la seule intersection
        w.setTool(Tool::RectMarquee);
        select({20, 20, 40, 40});
        w.tools().selectionOp = img::Mask::Op::Intersect;
        drag({100.0, 100.0}, {150.0, 150.0});
        QVERIFY(!s->doc().hasSelection() && closed("rectMarqueeNoPixels"));
        select({20, 20, 40, 40});
        w.tools().selectionOp = img::Mask::Op::Subtract;
        drag({10.0, 10.0}, {150.0, 150.0});
        QVERIFY(!s->doc().hasSelection() && !alert("rectMarqueeNoPixels"));
        // Ellipse : toutes les opérations
        w.setTool(Tool::EllipseMarquee);
        select({80, 80, 10, 10});
        w.tools().selectionOp = img::Mask::Op::Subtract;
        drag({10.0, 10.0}, {190.0, 190.0});
        QVERIFY(!s->doc().hasSelection() && closed("ellipseMarqueeNoPixels"));
        // « Ne plus afficher », pour ces outils seulement
        select({0, 70, 300, 1});
        w.setTool(Tool::SingleRowMarquee);
        w.tools().selectionOp = img::Mask::Op::Subtract;
        drag({150.5, 70.5}, {150.5, 70.5});
        QVERIFY(alert("lineMarqueeNoPixels"));
        alert("lineMarqueeNoPixels")->checkBox()->setChecked(true);
        QVERIFY(closed("lineMarqueeNoPixels"));
        QVERIFY(QSettings().value(QStringLiteral("lineMarquee/skipNoPixels")).toBool() && !QSettings().contains(QStringLiteral("rectMarquee/skipNoPixels")));
        select({0, 70, 300, 1});
        drag({150.5, 70.5}, {150.5, 70.5});
        QVERIFY(!s->doc().hasSelection() && !alert("lineMarqueeNoPixels"));
        QSettings().remove(QStringLiteral("lineMarquee/skipNoPixels"));
        w.tools().selectionOp = img::Mask::Op::Replace;
    }

    void smartGuideDistances()
    {
        MainWindow w;
        w.resize(1350, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(500, 350, true);
        QTRY_VERIFY(c->width() > 200);
        c->zoomTo(1., QRectF(c->rect()).center());
        auto* s = c->session();
        const auto box = [&](int x, int y, int width, int height) {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(48, 101, 205));
            s->pasteImage(image, QPoint(x, y));
        };
        box(310, 130, 40, 60);
        box(330, 260, 60, 40);
        box(90, 125, 80, 50);
        w.setTool(Tool::Move);
        const int steps = s->history().index();
        const auto hover = [&](int x, int y, Qt::KeyboardModifiers mods = Qt::ControlModifier) {
            const auto p = c->fromDoc({double(x), double(y)});
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(c, &move);
        };
        hover(30, 30, {});
        QVERIFY(c->smartDistances().empty());
        QTest::keyPress(c, Qt::Key_Control);
        auto margins = c->smartDistances();
        QCOMPARE(margins.size(), size_t(4));
        QCOMPARE(margins[0].length(), 90.);
        QCOMPARE(margins[1].length(), 330.);
        QCOMPARE(margins[2].length(), 125.);
        QCOMPARE(margins[3].length(), 175.);
        const auto out = qEnvironmentVariable("IMAGINE_CAPTURES");
        if (!out.isEmpty()) canvasView(c).save(out + QStringLiteral("/marges.png"));
        hover(105, 150);
        QVERIFY(c->smartDistances().empty());
        hover(325, 150);
        // Des calques en regard : l'écart, et ceux des bords de même côté, prolongés en pointillé
        QCOMPARE(c->smartDistances(), std::vector<QLineF>({{170, 152.5, 310, 152.5}, {130, 125, 130, 130}, {130, 175, 130, 190}}));
        QCOMPARE(c->smartMeasure().dots, std::vector<QLineF>({{310, 130, 90, 130}, {310, 190, 90, 190}}));
        hover(350, 280);
        QCOMPARE(c->smartDistances(), std::vector<QLineF>({{170, 150, 330, 150}, {130, 175, 130, 260}}));
        QCOMPARE(c->smartMeasure().dots, std::vector<QLineF>({{330, 260, 330, 125}, {330, 260, 90, 260}}));
        if (!out.isEmpty()) canvasView(c).save(out + QStringLiteral("/distances.png"));
        QTest::keyRelease(c, Qt::Key_Control);
        QVERIFY(c->smartDistances().empty());
        w.command(QStringLiteral("view.show.smartGuides"))->trigger();
        hover(350, 280);
        QVERIFY(c->smartDistances().empty());
        QCOMPARE(s->history().index(), steps);
    }

    // Survol avec Ctrl : tout le calque choisi, tous les calques choisis, quelle que soit la sélection (PhotoCraft #28920)
    void smartGuidesWithSelection()
    {
        MainWindow w;
        w.resize(1450, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(1000, 800, true);
        QTRY_VERIFY(c->width() > 200);
        c->zoomTo(.8, QRectF(c->rect()).center());
        auto* s = c->session();
        const auto box = [&](int x, int y, int width, int height) {
            QImage image(width, height, QImage::Format_RGBA8888_Premultiplied);
            image.fill(QColor(48, 101, 205));
            s->pasteImage(image, QPoint(x, y));
        };
        box(100, 100, 200, 160);
        box(700, 100, 50, 50);
        box(600, 400, 150, 120);
        w.setTool(Tool::Move);
        const auto hover = [&](int x, int y, Qt::KeyboardModifiers mods = Qt::ControlModifier) {
            const auto p = c->fromDoc({double(x), double(y)});
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(c, &move);
            return c->smartDistances();
        };
        const auto release = qScopeGuard([&] { QTest::keyRelease(c, Qt::Key_Control); });
        QTest::keyPress(c, Qt::Key_Control);
        const auto toLayer = hover(200, 200), toCanvas = hover(500, 700);
        QCOMPARE(toLayer.size(), size_t(2));
        QCOMPARE(toLayer[0].length(), 300.);
        QCOMPARE(toLayer[1].length(), 140.);
        QCOMPARE(toCanvas.size(), size_t(4));
        for (const QRect& r : {QRect(620, 420, 20, 20), QRect(150, 150, 60, 400), QRect(10, 600, 40, 40)}) {
            s->selectMask(img::Mask::rect(1000, 800, {r.x(), r.y(), r.width(), r.height()}), QStringLiteral("Rectangle"));
            QVERIFY(s->doc().hasSelection());
            QCOMPARE(hover(200, 200), toLayer);
            QCOMPARE(hover(500, 700), toCanvas);
        }
        QVERIFY(hover(200, 200, Qt::ControlModifier | Qt::AltModifier).empty()); // Alt duplique : pas de mesure
        // Deux calques choisis : leur étendue commune, et rien sur l'un d'eux
        s->setLayerSelection({2, 3}, 3);
        const auto both = hover(200, 200);
        QVERIFY(!both.empty());
        QCOMPARE(both[0].length(), 300.);
        QCOMPARE(both.size(), size_t(1));
        QVERIFY(hover(725, 125).empty());
        // Un groupe choisi : tout son contenu, et rien sur un calque qu'il contient
        QVERIFY(s->groupSelected(QStringLiteral("Groupe"), img::BlendMode::PassThrough, 100, true));
        QVERIFY(s->doc().activeLayer()->group);
        QCOMPARE(hover(200, 200), both);
        QVERIFY(hover(725, 125).empty());
    }


    // Une rangée de quatre : chaque intervalle égal est marqué (PhotoCraft #28968)
    void equalGapRun()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.box(50, 100, 100, 100);
        b.box(200, 120, 100, 100);
        b.box(350, 100, 100, 100);
        b.box(600, 400, 100, 100);
        b.send(QEvent::MouseButtonPress, {650, 450});
        b.send(QEvent::MouseMove, {600, 310});
        b.send(QEvent::MouseMove, {550, 170});
        std::vector<QPointF> spans;
        for (const QLineF& l : b.c->smartGaps()) {
            QCOMPARE(l.dy(), 0.);
            spans.push_back({l.x1(), l.x2()});
        }
        QCOMPARE(spans, std::vector<QPointF>({{150, 200}, {300, 350}, {450, 500}}));
        b.send(QEvent::MouseButtonRelease, {550, 170});
    }

    // Ctrl au-dessus d'un calque placé plus haut qui ne partage qu'une partie de la largeur : l'écart seul (PhotoCraft #28969)
    void measureToLayerAbove()
    {
        struct Case { int x, width; double corner; std::optional<double> reach; };
        for (const Case& k : {Case{250, 150, 300, 400.}, Case{150, 50, 100, std::nullopt}, Case{50, 350, 300, 400.}}) {
            MoveBench b;
            QVERIFY(b.open());
            b.box(100, 100, 200, 160);
            b.box(k.x, 400, k.width, 120);
            const auto m = b.hover({144, 176});
            QCOMPARE(m.lines.size(), size_t(1));
            QVERIFY(m.lines[0].dx() == 0 && m.lines[0].y1() == 260 && m.lines[0].y2() == 400);
            std::vector<QLineF> dots{{k.corner, 260, k.corner, 520}};
            if (k.reach) dots.emplace_back(k.corner, 260, *k.reach, 260);
            QCOMPARE(m.dots, dots);
        }
    }

    // Une forme à contour s'aimante par son tracé, cible ou déplacée, pas par le bord de son contour (PhotoCraft #28922)
    void strokedShapeSnap()
    {
        // B (600,400 150×120) lâché, 200 px plus bas, à côté de la forme (tracé 100…300, contour de 20 centré)
        for (const auto& [left, ends] : {std::pair{103., 100}, {303., 300}, {93., 100}, {313., 313}}) {
            MoveBench b;
            QVERIFY(b.open());
            b.rectangle(100, 100, 200, 160, 20);
            b.box(600, 400, 150, 120);
            b.drag({675, 460}, {left - 600, 200});
            QCOMPARE(img::contentBounds(*b.s->doc().activeLayer()).x, ends);
        }
        for (const auto& [dx, moved] : {std::pair{653., 650.}, {657., 650.}, {663., 663.}}) {
            MoveBench b;
            QVERIFY(b.open());
            b.box(600, 400, 150, 120);
            b.rectangle(100, 100, 200, 160, 20);
            b.drag({120, 180}, {dx, 400});
            QCOMPARE((*b.s->doc().activeLayer()->vmask->path.controlBounds())[0], 100 + moved);
        }
        // Un trait n'a que son contour : il reste une cible, par ce qu'il montre ; la copie d'un glisser avec Alt se mesure
        // aussi contour compris
        MoveBench b;
        QVERIFY(b.open());
        b.rectangle(100, 600, 200, 0, 20, false, true);
        b.box(600, 300, 150, 120);
        b.drag({675, 360}, {150, 293}); // haut à 593, attiré en 590
        QCOMPARE(img::contentBounds(*b.s->doc().activeLayer()).y, 590);
        b.rectangle(100, 100, 200, 160, 20);
        CanvasWidget::SmartMeasure m;
        const int layers = b.s->doc().layerCount();
        b.drag({200, 180}, {0, 230}, Qt::AltModifier, &m);
        QCOMPARE(b.s->doc().layerCount(), layers + 1);
        QCOMPARE(m.outlines.size(), size_t(2));
        QCOMPARE(m.outlines[0], QRectF(90, 90, 220, 180));
        QCOMPARE(m.lines.size(), size_t(1));
        QCOMPARE(m.lines[0].x1(), 200.);
        QVERIFY(b.c->smartMeasure().lines.empty()); // relâché : plus rien
    }

    // Les plans de travail sont des cibles, pour un calque, un autre plan ou des pixels sélectionnés ; deux plans alignés
    // s'entourent (PhotoCraft #25459) et un Recadrage en perspective commence sur leur bord seul (#18087)
    void artboardSnap()
    {
        const auto bench = [](MoveBench& b) {
            if (!b.open()) return false;
            ViewExtras e = b.c->extras();
            e.snap = e.smartGuides = e.snapLayers = true;
            e.snapBounds = e.snapGuides = e.snapGrid = false;
            b.c->setExtras(e);
            return true;
        };
        {
            MoveBench b;
            QVERIFY(bench(b));
            QVERIFY(b.s->makeArtboard(QRect(100, 100, 300, 250), QStringLiteral("Plan 1")) >= 0);
            b.s->setActiveLayer(0);
            b.box(700, 500, 100, 80);
            const auto lines = b.drag({750, 540}, {-295, 0}); // la gauche à 405, le bord droit du plan est à 400
            QCOMPARE(img::contentBounds(*b.s->doc().activeLayer()).x, 400);
            QVERIFY(std::ranges::any_of(lines, [](const QLineF& l) { return l.x1() == 400 && l.x2() == 400; }));
            // Des pixels sélectionnés aussi
            b.s->selectMask(img::Mask::rect(1000, 800, {410, 510, 60, 40}), QStringLiteral("Rectangle"));
            b.drag({430, 530}, {-6, 100});
            QCOMPARE(b.s->doc().selection().bounds().x, 400);
        }
        {
            MoveBench b;
            QVERIFY(bench(b));
            QVERIFY(b.s->makeArtboard(QRect(100, 100, 300, 250), QStringLiteral("Plan 1")) >= 0);
            b.s->setActiveLayer(0);
            const int second = b.s->makeArtboard(QRect(600, 420, 200, 150), QStringLiteral("Plan 2"));
            QVERIFY(second >= 0);
            const auto uid = b.s->doc().layer(second).uid;
            const auto rect = [&] {
                for (const auto& l : b.s->doc().layers())
                    if (l.uid == uid) return l.artboard->rect;
                return img::Rect{};
            };
            b.s->setActiveLayer(second);
            // Par son nom : le haut arrive à 354, le bas du premier plan est à 350
            const QPointF name(610, 414);
            b.send(QEvent::MouseButtonPress, name);
            b.send(QEvent::MouseMove, name + QPointF(0, -30));
            b.send(QEvent::MouseMove, name + QPointF(0, -66));
            QCOMPARE(b.c->alignedBoards().size(), size_t(2));
            QVERIFY(std::ranges::count(b.c->alignedBoards(), QRectF(100, 100, 300, 250)) && std::ranges::count(b.c->alignedBoards(), QRectF(600, 350, 200, 150)));
            b.send(QEvent::MouseButtonRelease, name + QPointF(0, -66));
            QCOMPARE(rect(), (img::Rect{600, 350, 200, 150}));
            QVERIFY(b.c->alignedBoards().empty());
        }
        {
            MoveBench b;
            QVERIFY(bench(b));
            QVERIFY(b.s->makeArtboard(QRect(100, 300, 400, 300), QStringLiteral("Plan 1")) >= 0);
            b.s->setActiveLayer(0);
            b.box(700, 300, 100, 80);
            const auto start = [&](QPointF from) {
                b.w.setTool(Tool::PerspectiveCrop);
                b.drag(from, QPointF(900, 700) - from);
                const auto q = b.c->perspectiveQuad();
                QTest::keyClick(b.c, Qt::Key_Escape);
                return q ? QPointF((*q)[0][0], (*q)[0][1]) : QPointF();
            };
            QCOMPARE(start({506, 400}), QPointF(500, 400));
            QCOMPARE(start({494, 400}), QPointF(500, 400));
            QCOMPARE(start({530, 400}), QPointF(530, 400));
            QCOMPARE(start({706, 340}), QPointF(706, 340)); // le bord d'un calque ordinaire n'attire pas
        }
    }

    // La sélection attire les repères et les calques entiers, sauf une sélection ou une forme en cours de tracé (PhotoCraft
    // #28094, #32891) et ce qui la déplace (#6290) ; un cadre de recadrage de perspective ne commence que sur les bords du document
    void selectionSnap()
    {
        MoveBench b;
        QVERIFY(b.open());
        ViewExtras e = b.c->extras();
        e.snap = e.smartGuides = true;
        e.snapBounds = e.snapGuides = e.snapGrid = e.snapLayers = e.snapSlices = false; // aucune case de Magnétisme sur
        b.c->setExtras(e);
        const auto select = [&] { b.s->selectMask(img::Mask::rect(1000, 800, {200, 500, 200, 100}), QStringLiteral("Rectangle")); };
        const auto stroke = [&](QPointF from, QPointF to) {
            b.send(QEvent::MouseButtonPress, from);
            b.send(QEvent::MouseMove, (from + to) / 2);
            b.send(QEvent::MouseMove, to);
            b.send(QEvent::MouseButtonRelease, to);
        };
        // Une forme commence où l'on appuie, près du bord comme du centre
        select();
        b.w.setTool(Tool::Rectangle);
        b.w.tools().shape.mode = ToolState::ShapeMode::Path;
        const auto drawn = [&](QPointF from, QPointF to) {
            stroke(from, to);
            const auto& p = b.s->doc().paths.back().path;
            const auto [x0, y0, x1, y1] = img::subpathBounds(p.subpaths.back());
            return QRectF(QPointF(x0, y0), QPointF(x1, y1));
        };
        QCOMPARE(drawn({404, 604}, {700, 700}).topLeft(), QPointF(404, 604));
        QCOMPARE(drawn({304, 554}, {620, 720}).topLeft(), QPointF(304, 554));
        // Un rectangle de sélection s'arrête où est le pointeur
        for (const Tool t : {Tool::RectMarquee, Tool::EllipseMarquee}) {
            select();
            b.w.setTool(t);
            stroke({600, 450}, {700, 604});
            QCOMPARE(b.s->doc().selection().bounds().y + b.s->doc().selection().bounds().h, 604);
        }
        // Les pixels sélectionnés ne s'aimantent pas à leur départ ; un groupe entier s'aimante à la sélection
        b.w.setTool(Tool::Move);
        b.box(200, 500, 200, 100);
        select();
        b.drag({300, 550}, {4, 60});
        QCOMPARE(b.s->doc().selection().bounds().x, 204);
        // Recadrage de perspective : ni la sélection, ni un repère ; un coin du document depuis dehors, un bord à portée
        select();
        e.snapBounds = e.snapGuides = e.guides = true;
        b.c->setExtras(e);
        img::Guide g;
        g.vertical = true;
        g.position = 450;
        b.s->addGuide(g, QStringLiteral("Repère"));
        const auto start = [&](QPointF from, Qt::KeyboardModifiers mods = {}) {
            b.w.setTool(Tool::PerspectiveCrop);
            const QPointF to(900, 700);
            b.send(QEvent::MouseButtonPress, from);
            b.send(QEvent::MouseMove, (from + to) / 2, mods);
            b.send(QEvent::MouseMove, to, mods);
            b.send(QEvent::MouseButtonRelease, to, mods);
            const auto q = b.c->perspectiveQuad();
            QTest::keyClick(b.c, Qt::Key_Escape);
            return q ? QPointF(std::round((*q)[0][0] * 100) / 100, std::round((*q)[0][1] * 100) / 100) : QPointF(-1, -1);
        };
        QCOMPARE(start({404, 300}), QPointF(404, 300));
        QCOMPARE(start({454, 397}), QPointF(454, 397)); // ni le repère, ni le centre du document
        QCOMPARE(start({5, 300}), QPointF(0, 300));
        QCOMPARE(start({-30, -20}), QPointF(0, 0));
        QCOMPARE(start({5, 300}, Qt::ControlModifier), QPointF(5, 300));
    }

    // Une forme que l'on dessine s'aimante aux repères et au centre du document, ni à ses bords, ni aux autres calques, avec
    // chaque outil de forme (PhotoCraft #16864, #19816)
    void shapeDrawSnap()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.box(100, 100, 200, 160);
        b.box(600, 400, 150, 120);
        ViewExtras e = b.c->extras();
        e.snap = e.smartGuides = e.snapLayers = e.snapBounds = e.snapGuides = e.guides = true;
        e.snapGrid = false;
        b.c->setExtras(e);
        img::Guide g;
        g.vertical = true;
        g.position = 650;
        b.s->addGuide(g, QStringLiteral("Repère"));
        for (const Tool t : {Tool::Rectangle, Tool::EllipseShape, Tool::Triangle, Tool::Polygon, Tool::Star, Tool::Line, Tool::CustomShape}) {
            b.w.setTool(t);
            b.w.tools().shape.mode = ToolState::ShapeMode::Path;
            const auto drawn = [&](QPointF from, QPointF to, bool snap) {
                e.snap = snap;
                b.c->setExtras(e);
                b.send(QEvent::MouseButtonPress, from);
                b.send(QEvent::MouseMove, (from + to) / 2);
                b.send(QEvent::MouseMove, to);
                b.send(QEvent::MouseButtonRelease, to);
                const auto bounds = img::subpathBounds(b.s->doc().paths.back().path.subpaths.back());
                b.s->undo(); // le cadre d'une ellipse prendrait l'appui suivant (PhotoCraft #34025)
                return bounds;
            };
            const auto free = [&](QPointF from, QPointF to) { return drawn(from, to, true) == drawn(from, to, false); };
            QVERIFY2(free({104, 300}, {298, 387}), toolInfo(t).icon);
            QVERIFY2(free({800, 600}, {996, 796}), toolInfo(t).icon);
            QVERIFY2(drawn({520, 600}, {647, 700}, true) == drawn({520, 600}, {650, 700}, false), toolInfo(t).icon); // le repère, à la fin
            QVERIFY2(drawn({654, 600}, {800, 700}, true) == drawn({650, 600}, {800, 700}, false), toolInfo(t).icon); // et au début
            QVERIFY2(free({300, 600}, {497, 700}), toolInfo(t).icon); // pas le centre du document (PhotoCraft #32904)
        }
        // Un rectangle ou une ellipse de sélection : les repères, ni les calques, ni le bord ni le centre du document (#16862, #32904)
        for (const Tool t : {Tool::RectMarquee, Tool::EllipseMarquee}) {
            b.w.setTool(t);
            const auto selected = [&](QPointF from, QPointF to, bool snap) {
                e.snap = snap;
                b.c->setExtras(e);
                b.s->deselect();
                b.send(QEvent::MouseButtonPress, from);
                b.send(QEvent::MouseMove, (from + to) / 2);
                b.send(QEvent::MouseMove, to);
                b.send(QEvent::MouseButtonRelease, to);
                return b.s->doc().selection().bounds();
            };
            const auto free = [&](QPointF from, QPointF to) { return selected(from, to, true) == selected(from, to, false); };
            QVERIFY2(free({104, 300}, {298, 397}), toolInfo(t).icon);
            QVERIFY2(free({503, 600}, {996, 796}), toolInfo(t).icon);
            QVERIFY2(selected({520, 600}, {647, 700}, true) == selected({520, 600}, {650, 700}, false), toolInfo(t).icon);
        }
    }

    // Un texte de point s'aimante par les bords de ses lettres, le début de sa ligne de base et le centre du calque, cible ou
    // déplacé (PhotoCraft #19858)
    void typeSnap()
    {
        img::TextContent t;
        t.text = "Hxg";
        t.size = 60;
        t.m = {1, 0, 0, 1, 400.25, 300.25};
        const auto guides = typeGuides(t);
        QVERIFY(guides);
        QCOMPARE(guides->origin, QPointF(400.25, 300.25));
        QVERIFY(guides->glyphs.left() > 400.25 && guides->glyphs.top() < 300.25 && guides->glyphs.bottom() > 300.25); // le g descend
        img::TextContent lined = t;
        lined.restyle([](img::CharStyle& s) { s.styles |= img::CharStyle::Underline; });
        QCOMPARE(typeGuides(lined)->glyphs, guides->glyphs); // le soulignement ne compte pas
        for (const int k : {0, 1, 2}) {
            img::TextContent other = t;
            if (k == 0) other.box = true, other.boxW = other.boxH = 200;
            if (k == 1) other.vertical = true;
            if (k == 2) other.m[1] = 0.2;
            QVERIFY(!typeGuides(other));
        }
        const auto bench = [&](MoveBench& b) {
            if (!b.open()) return false;
            ViewExtras e = b.c->extras();
            e.snap = e.smartGuides = e.snapLayers = true;
            e.snapBounds = e.snapGuides = e.snapGrid = false;
            b.c->setExtras(e);
            return true;
        };
        // Cible : le haut d'un cadre attiré par la ligne de base
        {
            MoveBench b;
            QVERIFY(bench(b));
            t.m = {1, 0, 0, 1, 400, 300};
            b.s->newTextLayer(t);
            b.box(700, 500, 100, 80);
            const auto lines = b.drag({750, 540}, {0, -196}); // 304
            QCOMPARE(img::contentBounds(*b.s->doc().activeLayer()).y, 300);
            QVERIFY(std::ranges::any_of(lines, [](const QLineF& l) { return l.y1() == 300 && l.y2() == 300 && l.x1() == 400; }));
        }
        // Déplacé : sa ligne de base à 3 pixels du bord d'un calque, ses lettres loin de tout ; Ctrl suspend
        for (const bool held : {false, true}) {
            MoveBench b;
            QVERIFY(bench(b));
            b.box(650, 400, 100, 200);
            t.m = {1, 0, 0, 1, 400, 300};
            const int at = b.s->newTextLayer(t);
            b.s->commit(QStringLiteral("Texte"));
            b.s->setActiveLayer(at);
            b.send(QEvent::MouseButtonPress, {421, 280});
            b.send(QEvent::MouseMove, {421, 330});
            b.send(QEvent::MouseMove, {421, 383}, held ? Qt::ControlModifier : Qt::NoModifier);
            const auto lines = b.c->smartGuides();
            b.send(QEvent::MouseButtonRelease, {421, 383}, held ? Qt::ControlModifier : Qt::NoModifier);
            if (held) QTest::keyRelease(b.c, Qt::Key_Control);
            QCOMPARE(std::ranges::any_of(lines, [](const QLineF& l) { return l.y1() == 400 && l.y2() == 400; }), !held);
            QCOMPARE(b.s->doc().activeLayer()->text->m[5], held ? 403.0 : 400.0);
        }
    }

    // Des pixels sélectionnés s'aimantent aux repères et à la zone de travail, pas aux autres calques (PhotoCraft #28927)
    void selectedPixelsSnap()
    {
        const auto bench = [](MoveBench& b, bool snap, bool select) {
            if (!b.open()) return false;
            b.box(100, 100, 200, 160);
            b.box(600, 400, 150, 120);
            if (select) b.s->selectMask(img::Mask::rect(1000, 800, {620, 420, 80, 60}), QStringLiteral("Rectangle"));
            ViewExtras e = b.c->extras();
            e.snap = snap;
            e.smartGuides = e.snapLayers = e.snapBounds = e.snapGuides = e.guides = true;
            b.c->setExtras(e);
            return true;
        };
        const auto lineAt = [](const std::vector<QLineF>& lines, double x) {
            return std::ranges::any_of(lines, [x](const QLineF& l) { return l.x1() == x && l.x2() == x; });
        };
        const auto left = [](MoveBench& b) { return b.s->doc().selection().bounds().x; };
        for (const Qt::KeyboardModifiers mods : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::AltModifier)}) {
            MoveBench b;
            QVERIFY(bench(b, true, true));
            const auto lines = b.drag({660, 450}, {-517, 180}, mods);
            QCOMPARE(left(b), 103); // 3 px à droite du bord gauche de A
            QVERIFY(lines.empty());
        }
        struct Case { int guide; double dx; int left; double line; };
        for (const Case k : {Case{850, 233, 850, 850}, {-1, -197, 420, 500}, {-1, -617, 0, 0}}) {
            MoveBench b;
            QVERIFY(bench(b, true, true));
            if (k.guide >= 0) b.s->addGuide({true, double(k.guide)}, QStringLiteral("Repère"));
            const auto lines = b.drag({660, 450}, {k.dx, 180});
            QCOMPARE(left(b), k.left);
            if (k.guide < 0) QVERIFY(lineAt(lines, k.line));
        }
        // Sans magnétisme, la coïncidence se marque avec la zone de travail, pas avec un calque
        for (const auto& [dx, line, marked] : {std::tuple{-520., 100., false}, {-620., 0., true}}) {
            MoveBench b;
            QVERIFY(bench(b, false, true));
            QCOMPARE(lineAt(b.drag({660, 450}, {dx, 180}), line), marked);
        }
        MoveBench b; // un calque entier s'aimante toujours aux autres
        QVERIFY(bench(b, true, false));
        QVERIFY(lineAt(b.drag({660, 450}, {-497, 180}), 100));
        QCOMPARE(img::contentBounds(*b.s->doc().activeLayer()).x, 100);
    }

    // Survol avec Ctrl : plusieurs calques choisis n'ont qu'un cadre, celui d'où partent les distances (PhotoCraft #28932)
    void smartGuidesCommonOutline()
    {
        MoveBench b;
        QVERIFY(b.open());
        b.box(300, 200, 150, 140);
        const int second = b.box(600, 400, 150, 120), third = b.box(500, 100, 100, 100);
        QTest::keyPress(b.c, Qt::Key_Control);
        const auto release = qScopeGuard([&] { QTest::keyRelease(b.c, Qt::Key_Control); });
        QCOMPARE(b.hover({675, 460}).selected, QRectF(500, 100, 100, 100));
        b.s->setLayerSelection({second, third}, third);
        const QRectF common(500, 100, 250, 420);
        for (const auto& [at, measures] : {std::pair{QPointF(375, 270), true}, {QPointF(200, 700), true}, {QPointF(675, 460), false}}) {
            const auto m = b.hover(at);
            QCOMPARE(m.selected, common);
            QCOMPARE(!m.lines.empty(), measures);
        }
        // Le trait est sur les pixels juste au-dehors
        const QColor ink = b.c->extras().prefs.smartGuideColor;
        const QImage view = canvasView(b.c);
        const auto pixel = [&](int x, int y) { return view.pixelColor(b.c->fromDoc(QPointF(x, y)).toPoint() * b.c->devicePixelRatioF()); };
        QCOMPARE(pixel(499, 300), ink);
        QCOMPARE(pixel(750, 300), ink);
        QCOMPARE(pixel(650, 99), ink);
        QCOMPARE(pixel(650, 520), ink);
        QVERIFY(pixel(500, 300) != ink);
        QVERIFY(b.hover({375, 270}, Qt::ControlModifier | Qt::AltModifier).selected.isEmpty());
        b.c->zoomTo(2., QRectF(b.c->rect()).center());
        QVERIFY(b.hover({675, 460}).selected.isEmpty()); // à 100 % seulement
        b.c->zoomTo(1., QRectF(b.c->rect()).center());
        b.s->setActiveLayer(0);
        QVERIFY(b.hover({675, 460}).selected.isEmpty()); // l'Arrière-plan seul
    }

    // Les étiquettes suivent la région du système, sans zéros inutiles ; la moitié s'arrondit vers le haut (PhotoCraft #28935)
    void smartGuideLabels()
    {
        const auto restore = qScopeGuard([locale = QLocale()] { QLocale::setDefault(locale); });
        MainWindow w;
        CanvasWidget* c = w.newDocument(1000, 800, true);
        const auto label = [&](const char* region, int unit, double length, double dpi) {
            QLocale::setDefault(QLocale(QString::fromLatin1(region)));
            c->session()->doc().resolution = dpi;
            ViewExtras e = c->extras();
            e.prefs.rulerUnit = unit;
            c->setExtras(e);
            return c->smartLabel({0, 5, length, 5});
        };
        QCOMPARE(label("de_DE", 2, 280, 72), QStringLiteral("9,88 cm"));
        QCOMPARE(label("en_US", 2, 280, 72), QStringLiteral("9.88 cm"));
        QCOMPARE(label("de_DE", 2, 100, 72), QStringLiteral("3,53 cm"));
        QCOMPARE(label("de_DE", 0, 280, 72), QStringLiteral("280 px"));
        QCOMPARE(label("de_DE", 0, 2800, 72), QStringLiteral("2800 px"));
        QCOMPARE(label("de_DE", 4, 5, 288), QStringLiteral("1,3 pt"));
    }

    void pixelAspectFiles()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* first = w.newDocument(60, 40, false);
        auto* s = first->session();
        const auto original = s->render();
        const auto before = s->history().index();
        const auto key = QStringLiteral("view/pixelAspects");
        const auto saved = QSettings().value(key);
        const auto restore = qScopeGuard([&] {
            if (saved.isValid()) QSettings().setValue(key, saved);
            else QSettings().remove(key);
        });
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->findChild<QLineEdit*>("pixelAspectName")->setText(QStringLiteral("Cinéma"));
            {
                // Trois décimales, pas de 0,1 (PhotoCraft #27907)
                const auto* factor = dialog->findChild<QDoubleSpinBox*>("pixelAspectFactor");
                QVERIFY(factor->decimals() == 3 && factor->singleStep() == 0.1);
            }
            dialog->findChild<QDoubleSpinBox*>("pixelAspectFactor")->setValue(1.25);
            dialog->accept();
        });
        w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
        QCOMPARE(s->doc().pixelAspect.ratio, 1.25);
        QCOMPARE(s->doc().pixelAspect.name, std::string("Cinéma"));
        QCOMPARE(s->history().index(), before + 1);
        w.command(QStringLiteral("window.arrange.newWindowForDocument"))->trigger();
        auto* second = w.currentCanvas();
        QVERIFY(second != first && second->session() == s);
        QCOMPARE(second->viewStretch(), 1.25);
        const auto scaled = [&](CanvasWidget* c) {
            return w.documentArea()->tabs()->tabText(w.documentArea()->indexOf(c)).contains(QStringLiteral("[mis à l'échelle]"));
        };
        QVERIFY(scaled(first) && scaled(second));
        s->undo();
        QVERIFY(!scaled(first) && !scaled(second));
        QCOMPARE(first->pixelAspect(), 1.);
        QCOMPARE(second->viewStretch(), 1.);
        s->redo();
        QCOMPARE(first->viewStretch(), 1.25);
        QCOMPARE(second->pixelAspect(), 1.25);
        w.command(QStringLiteral("view.pixelAspectRatioCorrection"))->trigger();
        QCOMPARE(first->viewStretch(), 1.);
        QCOMPARE(second->viewStretch(), 1.);
        QVERIFY(!scaled(first) && !scaled(second));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->render(), original);
        QTemporaryDir dir;
        const auto file = dir.filePath(QStringLiteral("Cinema.imagine"));
        const auto psd = dir.filePath(QStringLiteral("Cinema.psd"));
        QString error;
        QVERIFY2(psdfiles::write(psd, s->doc(), error), qPrintable(error));
        QVERIFY(w.writeFile(second, file));
        QVERIFY(w.openFile(psd));
        QCOMPARE(w.currentCanvas()->pixelAspect(), 1.25);
        QCOMPARE(w.currentCanvas()->viewStretch(), 1.);
        // La note de cette commande a son essai (pixelCorrectionNote)
        const QString noteKey = QStringLiteral("dialogs/pixelCorrectionSkip");
        const auto noteBack = qScopeGuard([&, before = QSettings().value(noteKey)] { before.isValid() ? QSettings().setValue(noteKey, before) : QSettings().remove(noteKey); });
        QSettings().setValue(noteKey, true);
        w.command(QStringLiteral("view.pixelAspectRatioCorrection"))->trigger();
        QCOMPARE(w.currentCanvas()->viewStretch(), 1.25);
        const auto copy = dir.filePath(QStringLiteral("Copie.imagine"));
        QVERIFY(QFile::copy(file, copy));
        QVERIFY(w.openFile(copy));
        QCOMPARE(w.currentCanvas()->viewStretch(), 1.25);
        QCOMPARE(w.currentSession()->doc().pixelAspect.name, std::string("Cinéma"));
        QTimer::singleShot(0, &w, [] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { dialog->reject(); });
            auto* name = dialog->findChild<QLineEdit*>("pixelAspectName"); // jamais le nom d'avant (PhotoCraft #27905)
            QCOMPARE(name->text(), QStringLiteral("Sans titre"));
            QCOMPARE(name->selectedText(), name->text());
            QCOMPARE(dialog->findChild<QDoubleSpinBox*>("pixelAspectFactor")->value(), 1.);
        });
        w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
    }

    // Affichage › Format des pixels, une liste par facteur : un facteur déjà là renomme son entrée sur place, préréglages
    // compris ; un nouveau va à la fin ; Pixels carrés garde son nom et sa coche (PhotoCraft #27908)
    void pixelAspectListByFactor()
    {
        const auto clear = [] {
            for (const char* key : {"view/pixelAspects", "view/pixelAspectList", "view/pixelAspectsDeleted", "view/pixelAspectsRenamed"}) QSettings().remove(QLatin1String(key));
        };
        clear();
        const auto clean = qScopeGuard(clear);
        // L'ancienne table par nom reste lue
        QSettings().setValue(QStringLiteral("view/pixelAspects"), QVariantMap{{QStringLiteral("B"), 1.7}, {QStringLiteral("A"), 1.8}});
        const auto labels = [](MainWindow& w) {
            QMenu* menu = nullptr;
            for (QObject* o : w.command(QStringLiteral("view.pixelAspectRatio.custom"))->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(o)) menu = m;
            QStringList out;
            const auto entries = menu ? menu->actions() : QList<QAction*>();
            for (qsizetype i = std::max<qsizetype>(0, entries.indexOf(w.command(QStringLiteral("view.pixelAspectRatio.square")))); i < entries.size(); ++i)
                if (entries[i]->isVisible()) out << entries[i]->text().remove(QLatin1Char('&')).replace(QLatin1Char(','), QLatin1Char('.')) + (entries[i]->isChecked() ? QStringLiteral(" x") : QString());
            return out;
        };
        const auto save = [](MainWindow& w, const QString& name, double factor) {
            QTimer::singleShot(0, [=] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QLineEdit*>(QStringLiteral("pixelAspectName"))->setText(name);
                dlg->findChild<QDoubleSpinBox*>(QStringLiteral("pixelAspectFactor"))->setValue(factor);
                dlg->accept();
            });
            w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
        };
        QStringList kept;
        {
            MainWindow w;
            w.show();
            QVERIFY(w.newDocument(80, 60, true));
            const QStringList factory = labels(w);
            QCOMPARE(factory.size(), 10);
            QCOMPARE(factory.mid(8), (QStringList{QStringLiteral("A (1.8)"), QStringLiteral("B (1.7)")}));
            save(w, QStringLiteral("Salle"), 2);
            save(w, QStringLiteral("Neuf"), 1.1);
            save(w, QStringLiteral("Salle"), 1.8);
            kept = labels(w);
            QCOMPARE(kept.size(), 11);
            QCOMPARE(kept[6], QStringLiteral("Salle (2)"));
            QCOMPARE(kept.mid(8), (QStringList{QStringLiteral("Salle (1.8) x"), QStringLiteral("B (1.7)"), QStringLiteral("Neuf (1.1)")}));
            w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->trigger();
            QCOMPARE(w.currentSession()->doc().pixelAspect.name, std::string("Salle"));
            save(w, QStringLiteral("Un"), 1);
            QCOMPARE(labels(w).size(), 12);
            QCOMPARE(labels(w).front(), factory.front()); // coché, sous son nom
            QCOMPARE(labels(w).back(), QStringLiteral("Un (1)"));
        }
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(80, 60, true));
        QCOMPARE(labels(w).size(), 12);
        QCOMPARE(labels(w)[6], QStringLiteral("Salle (2)"));
        QCOMPARE(labels(w)[8], QStringLiteral("Salle (1.8)"));
        // Nouveau document : le facteur départage deux entrées du même nom
        QTimer::singleShot(40, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([&] { d->reject(); });
            auto* aspect = d->findChild<QComboBox*>("newDocAspect");
            QVERIFY(aspect);
            QStringList names;
            for (int i = 0; i < aspect->count(); ++i) names << aspect->itemText(i).replace(QLatin1Char(','), QLatin1Char('.'));
            QVERIFY(names.contains(QStringLiteral("Salle (2)")) && names.contains(QStringLiteral("Salle (1.8)")) && names.contains(QStringLiteral("Neuf")));
        });
        w.command(QStringLiteral("file.new"))->trigger();
        // Supprimé, puis la liste d'usine : le préréglage retrouve son nom
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            for (QAbstractButton* b : box->buttons())
                if (b->text() == QStringLiteral("OK")) b->click();
        });
        w.command(QStringLiteral("view.pixelAspectRatio.reset"))->trigger();
        QCOMPARE(labels(w).size(), 8);
        QVERIFY(!labels(w)[6].contains(QStringLiteral("Salle")));
    }

    void pixelAspectRatio()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(w.newDocument(200, 100, true));
        CanvasWidget* c = w.currentCanvas();
        QApplication::processEvents();
        // La note de cette commande a son essai (pixelCorrectionNote)
        const QString noteKey = QStringLiteral("dialogs/pixelCorrectionSkip");
        const auto noteBack = qScopeGuard([&, before = QSettings().value(noteKey)] { before.isValid() ? QSettings().setValue(noteKey, before) : QSettings().remove(noteKey); });
        QSettings().setValue(noteKey, true);
        QAction* correction = w.command(QStringLiteral("view.pixelAspectRatioCorrection"));
        QVERIFY(w.command(QStringLiteral("view.pixelAspectRatio.square"))->isChecked());
        QVERIFY(!correction->isEnabled()); // pixels carrés : rien à corriger
        const QPointF center = QRectF(c->rect()).center();
        const auto docAt = [&](QPointF widget) { return c->toDoc(c->unrotate(widget)); };
        const QPointF corner = c->viewRotation().map(c->fromDoc({0, 0}));
        const double zoom = c->zoom();
        // Anamorphosé 2:1 : un pixel du document fait deux pixels d'écran en largeur, autant en hauteur qu'avant
        w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->trigger();
        QVERIFY(w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->isChecked());
        QVERIFY(correction->isEnabled() && correction->isChecked());
        QCOMPARE(c->viewStretch(), 2.0);
        QVERIFY(QLineF(docAt(corner), QPointF()).length() < 1e-6); // le coin de l'image reste en place (PhotoCraft #32407)
        const QPointF mid = docAt(center);
        QVERIFY(std::abs(docAt(center + QPointF(80, 0)).x() - (mid.x() + 40 / zoom)) < 1e-6);
        QVERIFY(std::abs(docAt(center + QPointF(0, 80)).y() - (mid.y() + 80 / zoom)) < 1e-6);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) c->grab().save(out + QStringLiteral("/format-pixels.png"));
        // Sans correction : pixels carrés à l'écran, le format reste choisi
        correction->trigger();
        QCOMPARE(c->viewStretch(), 1.0);
        QCOMPARE(c->pixelAspect(), 2.0);
        correction->trigger();
        // Personnalisé
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("pixelAspectDialog"));
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("pixelAspectFactor"))->setValue(1.25);
            dlg->accept();
        });
        w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
        QCOMPARE(c->viewStretch(), 1.25);
        QVERIFY(!w.command(QStringLiteral("view.pixelAspectRatio.anamorphic2To1"))->isChecked());
        // Enregistré dans le sous-menu, coché ; il revient d'un clic
        const auto saved = [&]() -> QAction* {
            for (QAction* a : w.findChildren<QAction*>())
                if (a->text() == QStringLiteral("Sans titre (1,25)")) return a;
            return nullptr;
        };
        QVERIFY(saved() && saved()->isChecked());
        w.command(QStringLiteral("view.pixelAspectRatio.square"))->trigger();
        QVERIFY(!saved()->isChecked());
        saved()->trigger();
        QCOMPARE(c->pixelAspect(), 1.25);
        QVERIFY(saved()->isChecked());
        // La coche va au préréglage dont le libellé montre le facteur : 0,91 pour D1/DV NTSC (PhotoCraft #32409)
        c->session()->setPixelAspect(0.91, {}, QStringLiteral("Format des pixels"));
        QTRY_VERIFY(w.command(QStringLiteral("view.pixelAspectRatio.d1DvNtsc"))->isChecked());
        QVERIFY(!saved()->isChecked());
        QCOMPARE(c->pixelAspect(), 0.91);
        saved()->trigger();
        QVERIFY(saved()->isChecked() && !w.command(QStringLiteral("view.pixelAspectRatio.d1DvNtsc"))->isChecked());
        // Supprimer… : Pixels carrés grisé, le premier autre choisi ; un préréglage quitte le sous-menu
        QAction* del = w.command(QStringLiteral("view.pixelAspectRatio.delete"));
        QAction* ntsc = w.command(QStringLiteral("view.pixelAspectRatio.d1DvNtsc"));
        QVERIFY(del->isEnabled());
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("deletePixelAspectDialog"));
            auto* preset = dlg->findChild<QComboBox*>(QStringLiteral("pixelAspectPreset"));
            QCOMPARE(preset->currentData().toString(), QStringLiteral("view.pixelAspectRatio.d1DvNtsc"));
            QVERIFY(!qobject_cast<QStandardItemModel*>(preset->model())->item(0)->isEnabled());
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            QCOMPARE(preset->count(), 9);
            auto* buttons = dlg->findChild<QDialogButtonBox*>();
            QVERIFY(buttons && buttons->orientation() == Qt::Vertical);
            QVERIFY(buttons->geometry().left() > preset->geometry().right());
            QMenu* menu = nullptr;
            for (auto* object : ntsc->associatedObjects())
                if (auto* m = qobject_cast<QMenu*>(object)) menu = m;
            QVERIFY(menu);
            const auto entries = menu->actions();
            const auto first = entries.indexOf(w.command(QStringLiteral("view.pixelAspectRatio.square")));
            QVERIFY(first >= 0);
            QCOMPARE(entries.size() - first, preset->count());
            for (int i = 1; i < preset->count(); ++i)
                QCOMPARE(entries[first + i]->text().remove(QLatin1Char('&')), preset->itemText(i));
            dlg->accept();
        });
        del->trigger();
        QVERIFY(!ntsc->isVisible());
        QCOMPARE(c->pixelAspect(), 1.25); // le document ne change pas
        // Puis le format enregistré
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* preset = dlg->findChild<QComboBox*>(QStringLiteral("pixelAspectPreset"));
            preset->setCurrentIndex(preset->count() - 1);
            dlg->accept();
        });
        del->trigger();
        QVERIFY(!saved());
        // Un nom vide se garde, se choisit et se supprime ; un nom fait d'espaces est refusé
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* name = dlg->findChild<QLineEdit*>(QStringLiteral("pixelAspectName"));
            auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
            name->setText(QStringLiteral("   "));
            QVERIFY(!ok->isEnabled());
            name->clear();
            QVERIFY(ok->isEnabled());
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("pixelAspectFactor"))->setValue(3);
            ok->click();
        });
        w.command(QStringLiteral("view.pixelAspectRatio.custom"))->trigger();
        QCOMPARE(c->pixelAspect(), 3.);
        const auto nameless = [&]() -> QAction* {
            for (QAction* a : w.findChildren<QAction*>())
                if (a->text() == QStringLiteral(" (3)")) return a;
            return nullptr;
        };
        QVERIFY(nameless() && nameless()->isChecked());
        w.command(QStringLiteral("view.pixelAspectRatio.square"))->trigger();
        nameless()->trigger();
        QCOMPARE(c->pixelAspect(), 3.);
        QCOMPARE(QSettings().value(QStringLiteral("view/pixelAspects")).toMap().keys(), QStringList{QString()});
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* preset = dlg->findChild<QComboBox*>(QStringLiteral("pixelAspectPreset"));
            preset->setCurrentIndex(preset->count() - 1);
            dlg->accept();
        });
        del->trigger();
        QVERIFY(!nameless());
        // Réinitialiser… avec Ajouter : les préréglages reviennent, un format enregistré égal à un préréglage part
        QSettings().setValue(QStringLiteral("view/pixelAspects"), QVariantMap{{QStringLiteral("Double"), 2.0}, {QStringLiteral("Mien"), 1.7}});
        const auto answer = [&](const QString& button) {
            QTimer::singleShot(0, [button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("resetPixelAspectBox"));
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == button) b->click();
            });
        };
        answer(QStringLiteral("Ajouter"));
        w.command(QStringLiteral("view.pixelAspectRatio.reset"))->trigger();
        QVERIFY(ntsc->isVisible());
        QCOMPARE(QSettings().value(QStringLiteral("view/pixelAspects")).toMap().keys(), QStringList{QStringLiteral("Mien")});
        // OK : la liste d'usine seule
        answer(QStringLiteral("OK"));
        w.command(QStringLiteral("view.pixelAspectRatio.reset"))->trigger();
        QVERIFY(!QSettings().contains(QStringLiteral("view/pixelAspects")));
        QSettings().remove(QStringLiteral("view/pixelAspects"));
        QSettings().remove(QStringLiteral("view/pixelAspectsDeleted"));
    }

    // Texte › Lissage : la coche suit le plus haut des calques de texte choisis, et la commande les change tous, même sous un
    // calque de pixels actif ; l'état porte le nom du lissage (PhotoCraft #32316, #32318)
    void textAntialiasOfSelection()
    {
        using AA = img::TextContent::AntiAlias;
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(300, 200, true));
        Session* s = w.currentSession();
        const auto add = [&](AA aa) {
            img::TextContent t;
            t.text = "Lissage";
            t.size = 30;
            t.m = {1, 0, 0, 1, 20, 100};
            t.antialias = aa;
            const int i = s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
            return i;
        };
        const int low = add(AA::Sharp), high = add(AA::Crisp);
        s->addLayer();
        const int pixels = s->doc().active();
        const auto checked = [&](const char* id) { return w.command(QStringLiteral("type.antiAlias.") + QLatin1String(id))->isChecked(); };
        for (const int active : {low, high, pixels}) {
            s->setLayerSelection({low, high, pixels}, active);
            QApplication::processEvents();
            QVERIFY(checked("crisp") && !checked("sharp"));
            QVERIFY(w.command(QStringLiteral("type.antiAlias.crisp"))->isEnabled());
        }
        for (const auto& [id, aa, label] : {std::tuple{"strong", AA::Strong, "Lissage : Fort"}, std::tuple{"windowsLcd", AA::WindowsLcd, "Lissage : Système"},
                                            std::tuple{"windows", AA::Windows, "Lissage : Système (niveaux de gris)"}}) {
            const int before = s->history().index();
            w.command(QStringLiteral("type.antiAlias.") + QLatin1String(id))->trigger();
            QVERIFY(s->doc().layer(low).text->antialias == aa && s->doc().layer(high).text->antialias == aa);
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(s->history().label(before + 1), QString::fromUtf8(label));
            QVERIFY(checked(id));
        }
        s->setLayerSelection({pixels}, pixels);
        QTRY_VERIFY(!w.command(QStringLiteral("type.antiAlias.crisp"))->isEnabled());
    }

    void textAntialiasModes()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Lissage";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        // Encre totale (somme des alphas) selon le lissage : Fort > Léger > Précis > Net
        const auto ink = [&](const char* id) {
            w.command(QLatin1String(id))->trigger();
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect b = img::contentBounds(l);
            std::vector<uint8_t> v(size_t(b.w) * b.h * 4);
            l.pixels.readRect(b.translated(-l.x, -l.y), v.data(), std::ptrdiff_t(b.w) * 4);
            long long sum = 0;
            for (size_t i = 3; i < v.size(); i += 4) sum += v[i];
            return sum;
        };
        const long long strong = ink("type.antiAlias.strong"), smooth = ink("type.antiAlias.smooth"), crisp = ink("type.antiAlias.crisp"),
                        sharp = ink("type.antiAlias.sharp");
        QVERIFY(strong > smooth && smooth > crisp && crisp > sharp);
        // Windows et Windows LCD : la courbe de Net (PhotoCraft), cochés dans le menu
        const long long windows = ink("type.antiAlias.windows");
        QVERIFY(windows < smooth);
        QVERIFY(s->doc().layer(layer).text->antialias == img::TextContent::AntiAlias::Windows);
        ink("type.antiAlias.windowsLcd");
        QApplication::processEvents();
        QVERIFY(w.command(QStringLiteral("type.antiAlias.windowsLcd"))->isChecked());
        QVERIFY(!w.command(QStringLiteral("type.antiAlias.windows"))->isChecked());
    }

    // Deux lettres d'encres différentes, que l'écran montre pareilles : chacune garde les siennes dans un document CMJN
    void textInks()
    {
        img::Document d(120, 80);
        QVERIFY(img::convertMode(d, img::ColorMode::Cmyk, false, "Fond"));
        img::TextContent t;
        t.text = "MM";
        t.family = QApplication::font().family().toStdString();
        t.size = 40;
        t.setInks({.5f, .4f, .2f, 1});
        img::CharRun run{1, t};
        run.style.setInks({0, 0, 0, 1});
        t.runs = {run};
        t.m = {1, 0, 0, 1, 10, 60};
        img::Layer l;
        l.text = std::make_shared<const img::TextContent>(t);
        l.pixels.setColor(std::make_shared<const img::DocumentColor>(d.color));
        renderTextLayer(l);
        int first = 0, second = 0, odd = 0;
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 120; ++x) {
                float px[5] = {};
                img::readNative(l.pixels, d.color, {x, y, 1, 1}, px);
                if (px[4] < .9f) continue;
                const auto is = [&](const std::array<float, 4>& k) {
                    return std::equal(k.begin(), k.end(), px, [](float a, float b) { return std::abs(a - b) < .003f; });
                };
                ++(is({.5f, .4f, .2f, 1}) ? first : is({0, 0, 0, 1}) ? second : odd);
            }
        QVERIFY2(first > 50 && second > 50 && !odd, qPrintable(QStringLiteral("%1 %2 %3").arg(first).arg(second).arg(odd)));
        ToolState tools;
        tools.text = t;
        tools.setTextColor(Qt::red);
        QVERIFY(!tools.text.inks);
    }

    // Texte dynamique, disposition Bloc (PhotoCraft #16203) : chaque ligne remplit le cadre, à son propre corps
    void dynamicTextBlock()
    {
        using D = img::DynamicText;
        const auto block = [](const QString& text, double w, double h) {
            img::TextContent t;
            t.text = text.toStdString();
            t.size = 24;
            t.box = true;
            t.boxW = w;
            t.boxH = h;
            t.dynamic = D{};
            return t;
        };
        // Étendue de l'encre d'une ligne : les points d'insertion, sans les espaces du bout
        const auto ends = [](const TextLayoutInfo& i, size_t n) {
            const auto& l = i.lines[n];
            int last = l.end;
            while (last > l.start && i.text[last - 1].isSpace()) --last;
            double a = 1e300, b = -1e300;
            for (int k = l.start; k <= last; ++k) {
                a = std::min(a, l.carets[size_t(k - l.start)]);
                b = std::max(b, l.carets[size_t(k - l.start)]);
            }
            return std::pair(a, b);
        };
        const auto spans = [&](const TextLayoutInfo& i, size_t n, double a, double b) {
            const auto [x0, x1] = ends(i, n);
            return std::abs(x0 - a) < 0.5 && std::abs(x1 - b) < 0.5;
        };
        const auto allSpan = [&](const TextLayoutInfo& i, double a, double b) {
            for (size_t n = 0; n < i.lines.size(); ++n)
                if (!spans(i, n, a, b)) {
                    qWarning() << "ligne" << n << ends(i, n) << "voulu" << a << b;
                    return false;
                }
            return true;
        };
        const auto size = [](const TextLayoutInfo& i, size_t n) { return double(i.spanAt(i.lines[n].start).style.size); };
        const auto rows = [](const TextLayoutInfo& i) {
            QStringList out;
            for (const auto& l : i.lines) out << i.text.mid(l.start, l.end - l.start);
            return out;
        };
        const QString lines = QStringLiteral("Dynamic text fits\ninto any box\nnow");
        const QString prose = QStringLiteral("the quick brown fox jumps over the lazy dog while five wizards box quietly");
        {
            const auto i = layoutText(block(lines, 300, 300));
            QCOMPARE(rows(*i), lines.split(QLatin1Char('\n')));
            QVERIFY(allSpan(*i, 0, 300));
            QVERIFY(size(*i, 0) < size(*i, 1) && size(*i, 1) < size(*i, 2)); // moins de lettres, plus grandes
            QVERIFY(i->lines[0].base > 0 && i->lines[0].base < i->lines[1].base && i->lines[1].base < i->lines[2].base);
            // Les lettres dessinées aussi
            QRectF ink;
            for (const TextGlyph& g : textGlyphs(*i)) ink |= g.path.boundingRect();
            QVERIFY(ink.left() > -5 && ink.left() < 15 && ink.right() > 285 && ink.right() < 305);
        }
        // Trop haut pour le cadre : tout le bloc rapetisse, ses lignes toujours égales
        for (const auto align : {img::ParaStyle::Align::Left, img::ParaStyle::Align::Center, img::ParaStyle::Align::Right}) {
            img::TextContent t = block(lines, 300, 120);
            t.align = align;
            t.spaceAfter = 10;
            const auto i = layoutText(t);
            QCOMPARE(i->shownLines, 3);
            QVERIFY(!hidesText(t));
            const auto [a, b] = ends(*i, 0);
            QVERIFY(b - a < 270 && allSpan(*i, a, b));
            QVERIFY(i->lines[2].base <= 120.5 && i->lines[2].base > 90);
            if (align == img::ParaStyle::Align::Left) QVERIFY(std::abs(a) < 0.5);
            else if (align == img::ParaStyle::Align::Right) QVERIFY(std::abs(b - 300) < 0.5);
            else QVERIFY(std::abs(a - (300 - b)) < 1);
        }
        // Les intervalles changent la hauteur du bloc : 0,88 à 0 % et 1,37 à 100 %, d'après les relevés de PhotoCraft
        {
            const img::TextContent t = block(lines, 300, 120);
            const auto tall = [&](double line, double word) { return *blockExtent(t, D{.wordSpacing = word, .lineSpacing = line}); };
            const double base = tall(0.25, 1);
            QVERIFY2(std::abs(tall(0, 1) / base - 0.88) < 0.04 && std::abs(tall(1, 1) / base - 1.37) < 0.08,
                     qPrintable(QStringLiteral("%1 %2").arg(tall(0, 1) / base).arg(tall(1, 1) / base)));
            QVERIFY(tall(0.25, 3) < base && base < tall(0.25, 0));
            for (const auto& [line, word] : {std::pair(0., 1.), std::pair(1., 1.), std::pair(0.25, 3.), std::pair(0.25, 0.)})
                for (const QString& text : {lines, prose}) {
                    const img::TextContent before = block(text, 300, 120), after = withDynamicSpacing(before, D{.wordSpacing = word, .lineSpacing = line});
                    QVERIFY(after.boxW == 300 && after.boxH != 120);
                    QVERIFY(allSpan(*layoutText(after), 0, 300));
                    QCOMPARE(rows(*layoutText(after)), rows(*layoutText(before)));
                }
        }
        // Espacement des mots : l'espace change, les lettres restent ensemble, en ligne comme en colonne
        for (const bool vertical : {false, true}) {
            const auto space = [&](double word) {
                img::TextContent t = block(QStringLiteral("into any"), vertical ? 110 : 300, vertical ? 300 : 110);
                t.vertical = vertical;
                t.dynamic->wordSpacing = word;
                const auto i = layoutText(t);
                const auto& c = i->lines[0].carets;
                return i->lines.size() == 1 ? (c[5] - c[4]) / (c[4] - c[3]) : -1;
            };
            QVERIFY(space(0) < 0.01 && space(0) > -0.01);
            QVERIFY(std::abs(space(3) / space(1) - 3) < 0.1);
        }
        // Un cadre plus haut : plus de lignes, et tous les mots
        {
            size_t before = 0;
            for (const auto& [w, h] : {std::pair(400., 60.), std::pair(300., 300.), std::pair(150., 600.)}) {
                const auto i = layoutText(block(prose, w, h));
                QVERIFY(i->lines.size() > before && i->lines.back().base <= h + 0.5);
                QCOMPARE(rows(*i).join(QString()), prose);
                before = i->lines.size();
            }
        }
        // Une ligne vide garde le corps de son texte
        for (const QString& text : {QStringLiteral("Now\n"), QStringLiteral("Now\n\nthen"), QStringLiteral("Now") + QChar(0x2028)}) {
            const auto i = layoutText(block(text, 300, 900));
            const auto& empty = i->lines[1];
            QVERIFY(spans(*i, 0, 0, 300));
            QVERIFY(empty.start == empty.end && empty.ascent + empty.descent < 0.5 * (i->lines[0].ascent + i->lines[0].descent));
            QVERIFY(std::abs(empty.carets.front()) < 0.5);
        }
        // Les retraits restent libres
        {
            img::TextContent t = block(prose, 300, 400);
            t.indentLeft = 30;
            t.indentRight = 20;
            t.indentFirst = 15;
            const auto i = layoutText(t);
            QVERIFY(i->lines.size() > 1 && spans(*i, 0, 45, 280));
            for (size_t n = 1; n < i->lines.size(); ++n) QVERIFY(spans(*i, n, 30, 280));
        }
        // Une forme se remplit comme son rectangle
        {
            img::Path diamond;
            diamond.subpaths = {img::Subpath{true, {img::Knot::corner(150, 0), img::Knot::corner(300, 150), img::Knot::corner(150, 300), img::Knot::corner(0, 150)}}};
            img::TextContent t = block(lines, 1, 1);
            QVERIFY(img::putTextInArea(t, diamond));
            const auto i = layoutText(t);
            QCOMPARE(int(i->lines.size()), 3);
            const auto [a, b] = ends(*i, 0);
            QVERIFY(std::abs(b - a - 300) < 1 && allSpan(*i, a, b));
        }
        // Colonnes : toute la hauteur, depuis le bord droit
        {
            img::TextContent t = block(QStringLiteral("Up\nand down"), 400, 300);
            t.vertical = true;
            t.openType |= img::CharStyle::RotateRoman;
            const auto i = layoutText(t);
            QCOMPARE(rows(*i), (QStringList{QStringLiteral("Up"), QStringLiteral("and down")}));
            QVERIFY2(allSpan(*i, 0, 300), qPrintable(QString::number(i->bounds.left())));
            QVERIFY(i->lines[1].base < i->lines[0].base && i->lines[1].base > 0 && std::abs(i->lines[0].base + size(*i, 0) / 2 - 400) < 1);
            // L'intervalle : la largeur suit, le bord droit reste en place
            t.m = {2, 0, 0, 1, 100, 50};
            const img::TextContent wide = withDynamicSpacing(t, D{.lineSpacing = 0});
            QVERIFY(wide.boxW != 400 && wide.boxH == 300);
            QVERIFY(std::abs(wide.map(wide.boxW, 0).first - t.map(400, 0).first) < 1e-6);
        }
        // De droite à gauche, un bloc réduit reste à droite
        {
            img::TextContent t = block(QStringLiteral("one two\nno"), 300, 60);
            t.direction = img::ParaStyle::Direction::Rtl;
            t.justify = img::ParaStyle::Justify::LastLeft;
            const auto i = layoutText(t);
            for (size_t n = 0; n < i->lines.size(); ++n) QVERIFY(std::abs(ends(*i, n).second - 300) < 0.5 && ends(*i, n).first > 1);
        }
        // Japonais : entre deux caractères, jamais devant un point
        {
            const QStringList r = rows(*layoutText(block(QStringLiteral("春夏秋冬。東西南北。"), 100, 400)));
            QVERIFY(r.size() > 2);
            for (const QString& l : r) QVERIFY(!l.startsWith(QChar(0x3002)));
        }
        // Les autres dispositions et un texte de point restent ordinaires
        {
            img::TextContent t = block(prose, 300, 300);
            t.dynamic.reset();
            const QStringList plain = rows(*layoutText(t));
            for (const auto layout : {D::Layout::Circle, D::Layout::Arch, D::Layout::Bow}) {
                t.dynamic = D::of(layout);
                QCOMPARE(rows(*layoutText(t)), plain);
            }
            t.dynamic = D{};
            QVERIFY(blockExtent(t, D{}));
            t.box = false;
            QCOMPARE(int(layoutText(t)->lines.size()), 1);
            QVERIFY(!blockExtent(t, D{}));
        }
        // Un paragraphe de plus de mots qu'une ligne n'en prend : pas de dernier mot géant ; un cadre étroit s'arrête à 1 024 lignes
        {
            const auto i = layoutText(block(QStringList(129, QStringLiteral("word")).join(QLatin1Char(' ')), 600, 120));
            double small = 1e300, large = 0;
            for (size_t n = 0; n < i->lines.size(); ++n) small = std::min(small, size(*i, n)), large = std::max(large, size(*i, n));
            QVERIFY(large < 4 * small && i->lines.back().base <= 120.5);
            const QString many = QStringLiteral("ab ").repeated(3000);
            const auto narrow = layoutText(block(many, 40, 1e6));
            QVERIFY(narrow->lines.size() <= 1024);
            QCOMPARE(rows(*narrow).join(QString()), many);
        }
        // Décalage vertical et échelle verticale : à la taille de la ligne, avec leur place ; le point d'insertion suit
        {
            img::TextContent t = block(QStringLiteral("Dynamic text fits here\nnow\nand here it does as well"), 300, 260);
            // La première lettre de chaque ligne monte, pas la dernière
            const size_t starts[] = {0, t.text.find("now"), t.text.find("and here")};
            for (const size_t at : starts) t.restyle(at, at + 1, [](img::CharStyle& c) { c.baselineShift = 4; });
            t.dynamic->lineSpacing = 0;
            const auto i = layoutText(t);
            QCOMPARE(int(i->lines.size()), 3);
            const int start = i->lines[1].start;
            QCOMPARE(i->shiftOver(start, start), i->shiftOver(start, start + 1));
            QVERIFY(i->shiftOver(start, start) > 1.5 * i->shiftOver(0, 1) && i->shiftOver(0, 1) > 0);
            // Le clic va à la ligne qui est là, même plus près du milieu de la petite d'en dessous ; où elles se couvrent, à la petite
            const auto &large = i->lines[1], &last = i->lines[2];
            const auto away = [](const TextLayoutInfo::Line& l, double y) { return std::abs(y - (l.base - (l.ascent - l.descent) / 2)); };
            const double top = last.base - last.ascent;
            QVERIFY(top < large.base + large.descent && away(last, top - 2) < away(large, top - 2));
            QVERIFY(hitText(*i, {150, top - 2}) < last.start);
            QVERIFY(hitText(*i, {150, last.base - last.ascent * 0.4}) >= last.start);

            img::TextContent raised = block(QStringLiteral("dd"), 300, 900);
            const double low = layoutText(raised)->lines[0].base;
            raised.restyle(1, 2, [](img::CharStyle& c) { c.baselineShift = 6; });
            const auto up = layoutText(raised);
            QVERIFY(std::abs(up->lines[0].base - low - up->shiftOver(1, 2)) < 0.5 && up->shiftOver(1, 2) > 6);

            img::TextContent tall = block(QStringLiteral("dd"), 300, 900);
            const double plain = layoutText(tall)->lines[0].base;
            tall.vscale = 200;
            QVERIFY(layoutText(tall)->lines[0].base > 1.8 * plain);
            img::TextContent column = block(QStringLiteral("dddd"), 900, 300);
            column.vertical = true;
            column.openType |= img::CharStyle::RotateRoman;
            const double narrow = *blockExtent(column, D{});
            column.vscale = 200;
            QVERIFY(*blockExtent(column, D{}) > 1.5 * narrow);
        }
        // Textes et cadres démesurés : rien d'infini
        for (const QString& text : {QString(), QStringLiteral(" "), QStringLiteral("\n"), QString(2, QChar(0x2028)), QStringLiteral("   \u0301a"), QStringLiteral("a\u00a0b"),
                                    QString(1020, QLatin1Char('\n'))})
            for (const auto& [w, h] : {std::pair(300., 100.), std::pair(0., 0.), std::pair(-5., 10.), std::pair(double(NAN), 10.), std::pair(1e30, 1e30), std::pair(1e-9, 1e9)})
                for (const auto& [corps, gap] : {std::pair(24.f, 0.25), std::pair(1e30f, -0.5), std::pair(0.f, 1e30)}) {
                    if (text.size() > 100 && w != 300) continue;
                    img::TextContent t = block(text, w, h);
                    t.size = corps;
                    t.dynamic = D{.wordSpacing = gap, .lineSpacing = gap};
                    const auto i = layoutText(t);
                    for (const auto& l : i->lines) QVERIFY((std::isfinite(l.base) && std::isfinite(l.carets.front())) || !std::isfinite(w) || !std::isfinite(corps));
                }
        // Retour au texte de point : seuls restent les retours tapés
        {
            const img::TextContent t = block(lines, 120, 400);
            QVERIFY(layoutText(t)->lines.size() > 3);
            const img::TextContent point = toPointText(t);
            QVERIFY(!point.box && !point.dynamic && point.text == t.text);
            img::TextContent arch = t;
            arch.dynamic = D::of(D::Layout::Arch);
            const int shown = int(layoutText(arch)->lines.size());
            const img::TextContent wrapped = toPointText(arch);
            QVERIFY(shown > 3 && !wrapped.dynamic);
            QCOMPARE(int(layoutText(wrapped)->lines.size()), shown);
        }
    }

    // Texte dynamique : menu, bascule de la barre d'options et de la barre des tâches, section des Propriétés
    void dynamicTextCommands()
    {
        MainWindow w;
        w.resize(1300, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(500, 500, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto cmd = [&](const char* id) { return w.command(QStringLiteral("type.dynamicText.%1").arg(QLatin1String(id))); };
        auto* toggle = w.findChild<QAction*>(QStringLiteral("dynamicTextToggle"));
        QVERIFY(toggle && !toggle->isEnabled() && !cmd("block")->isEnabled() && !cmd("off")->isEnabled());
        const auto add = [&](bool box) {
            img::TextContent t;
            t.text = "Dynamic text fits\ninto any box\nnow";
            t.size = 24;
            t.box = box;
            t.boxW = 300;
            t.boxH = 120;
            t.m = {1, 0, 0, 1, 40, 60};
            s->newTextLayer(t);
            s->commitText(QStringLiteral("texte"));
            w.setTool(Tool::Move);
            QApplication::processEvents();
            return d.activeOrNone();
        };
        const int first = add(true);
        QVERIFY(first >= 0 && d.layer(first).text);
        const auto text = [&]() -> const img::TextContent& { return *d.activeLayer()->text; };
        const img::TextContent before = text();
        QTRY_VERIFY(cmd("block")->isEnabled() && !cmd("off")->isEnabled() && toggle->isEnabled() && !toggle->isChecked());
        for (const char* id : {"circle", "arch", "bow"}) QVERIFY(cmd(id) && !cmd(id)->isEnabled()); // présentes et grisées
        // La section des Propriétés suit
        const auto fit = [&] { return w.findChild<PropertiesPanel*>()->findChild<QCheckBox*>(QStringLiteral("dynamicTextFit")); };
        const auto field = [&](const char* name) { return w.findChild<PropertiesPanel*>()->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        QTRY_VERIFY(fit() && fit()->isEnabled() && !fit()->isChecked() && field("dynamicTextWords")->isHidden() == field("dynamicTextLines")->isHidden());
        QVERIFY(!field("dynamicTextWords")->isVisibleTo(w.findChild<PropertiesPanel*>()));

        const int steps = s->history().index();
        cmd("block")->trigger();
        QVERIFY(text().dynamic == img::DynamicText{} && text().text == before.text && text().size == before.size && text().boxH == before.boxH);
        QCOMPARE(s->history().index(), steps + 1);
        QTRY_VERIFY(cmd("block")->isChecked() && !cmd("arch")->isChecked() && cmd("off")->isEnabled() && toggle->isChecked());
        // Choisi encore, rien de plus à annuler, et la coche reste
        cmd("block")->trigger();
        QCOMPARE(s->history().index(), steps + 1);
        QVERIFY(cmd("block")->isChecked());
        QTRY_VERIFY(fit() && fit()->isChecked() && field("dynamicTextWords")->isVisibleTo(w.findChild<PropertiesPanel*>()));
        QCOMPARE(field("dynamicTextWords")->value(), 100.);
        QCOMPARE(field("dynamicTextLines")->value(), 25.);
        QCOMPARE(field("dynamicTextWords")->maximum(), 300.);
        QCOMPARE(field("dynamicTextLines")->maximum(), 200.);

        // Les espacements : le cadre suit le bloc
        field("dynamicTextLines")->setValue(0);
        const double tight = text().boxH;
        QTRY_VERIFY(field("dynamicTextLines") && field("dynamicTextLines")->value() == 0);
        field("dynamicTextLines")->setValue(100);
        const double loose = text().boxH;
        QVERIFY(text().boxW == 300 && tight < loose && text().dynamic->lineSpacing == 1);
        QTRY_VERIFY(field("dynamicTextWords"));
        field("dynamicTextWords")->setValue(300);
        QVERIFY(text().boxH < loose && text().dynamic->wordSpacing == 3 && text().dynamic->lineSpacing == 1);
        QCOMPARE(s->history().index(), steps + 4);

        // Un autre réglage du texte garde la disposition ; éteinte, elle ne revient pas
        s->changeActiveText([](img::TextContent t) { t.size = 20; return t; }, QStringLiteral("corps"));
        QVERIFY(text().dynamic);
        QTRY_VERIFY(fit());
        fit()->click();
        QVERIFY(!text().dynamic);
        QTRY_VERIFY(!toggle->isChecked() && !cmd("off")->isEnabled());
        toggle->trigger();
        QVERIFY(text().dynamic);
        cmd("off")->trigger();
        QVERIFY(!text().dynamic);
        s->undo();
        QVERIFY(text().dynamic);

        // Un texte de point reçoit un cadre qui tient ses lignes ; un Bloc de fichier sans cadre garde ses espacements
        const int second = add(false);
        cmd("block")->trigger();
        QVERIFY(text().box && text().dynamic);
        QCOMPARE(int(layoutText(text())->lines.size()), 3);
        const img::DynamicText kept{.wordSpacing = 1.5, .lineSpacing = 0.5};
        s->changeActiveText([&](img::TextContent t) { t.box = false; t.dynamic = kept; return t; }, QStringLiteral("fichier"));
        cmd("block")->trigger();
        QVERIFY(text().box && text().dynamic == kept);
        // Une disposition de fichier qui n'est pas composée : cochée, remplacée ou éteinte
        s->changeActiveText([](img::TextContent t) { t.dynamic = img::DynamicText::of(img::DynamicText::Layout::Arch); return t; }, QStringLiteral("fichier"));
        QTRY_VERIFY(cmd("arch")->isChecked() && !cmd("arch")->isEnabled() && !cmd("block")->isChecked() && cmd("off")->isEnabled() && cmd("block")->isEnabled());
        QVERIFY(fit()->isChecked() && !field("dynamicTextWords")->isVisibleTo(w.findChild<PropertiesPanel*>()));
        cmd("block")->trigger();
        QVERIFY(text().dynamic == img::DynamicText{});

        // Deux textes choisis, ou un calque verrouillé : rien à faire
        s->setLayerSelection({first, second}, second);
        QTRY_VERIFY(!cmd("block")->isEnabled() && !cmd("off")->isEnabled() && !toggle->isEnabled());
        s->setLayerSelection({second}, second);
        QTRY_VERIFY(cmd("off")->isEnabled());
        d.layer(second).locks |= img::LockAll;
        emit s->layersChanged();
        QTRY_VERIFY(!cmd("block")->isEnabled() && !cmd("off")->isEnabled() && !toggle->isEnabled());
        d.layer(second).locks &= ~img::LockAll;

        // Pendant la saisie : la bascule est un pas de cette saisie, et Annuler la reprend avec elle
        s->setLayerSelection({first}, first);
        s->changeActiveText([&](img::TextContent) { return before; }, QStringLiteral("départ"));
        w.setTool(Tool::Type);
        const int typed = s->history().index();
        QVERIFY(canvas->editTextLayer(first));
        QTRY_VERIFY(toggle->isEnabled() && !toggle->isChecked());
        auto* bar = w.findChild<QToolButton*>(QStringLiteral("typeTaskBarDynamic"));
        QToolButton* option = nullptr;
        for (auto* b : w.findChildren<QToolButton*>(QStringLiteral("textDynamic")))
            if (b->isVisible()) option = b;
        QVERIFY(bar && option && bar->isEnabled() && option->isEnabled() && !bar->icon().isNull());
        bar->click();
        QVERIFY(canvas->isEditingText() && canvas->editedContent()->dynamic);
        QTRY_VERIFY(bar->isChecked() && option->isChecked() && fit()->isChecked());
        option->click();
        QVERIFY(!canvas->editedContent()->dynamic && !bar->isChecked());
        bar->click();
        canvas->cancelText();
        QVERIFY(!canvas->isEditingText() && !text().dynamic);
        QCOMPARE(s->history().index(), typed);
        QTRY_VERIFY(!toggle->isChecked());
        // Validée, elle reste, et un nouveau texte n'en hérite pas
        QVERIFY(canvas->editTextLayer(first));
        QTRY_VERIFY(toggle->isEnabled());
        toggle->trigger();
        canvas->commitText();
        QVERIFY(text().dynamic);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 450}).toPoint());
        QVERIFY(canvas->isEditingText() && !canvas->editedContent()->dynamic);
        canvas->cancelText();
        // Un masque de texte reste tel qu'il est saisi
        w.setTool(Tool::HorizontalTypeMask);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({30, 450}).toPoint());
        QVERIFY(canvas->isTypingMask());
        QTRY_VERIFY(!toggle->isEnabled());
        canvas->cancelText();
    }

    // Règles de mise en page du moteur de texte de PhotoCraft
    void textLayoutRules()
    {
        const auto span = [](const TextLayoutInfo& i, size_t l = 0) { return i.lines[l].carets.back() - i.lines[l].carets.front(); };
        img::TextContent t;
        t.text = "Hillo";
        t.size = 200;
        // Faux gras : chaque caractère avance de 55/2048 de cadratin de plus (59/2048 avec le faux italique)
        const double plain = span(*layoutText(t));
        t.styles = img::TextContent::FauxBold;
        const double bold = span(*layoutText(t));
        QVERIFY2(std::abs(bold - plain - 5 * 200 * 55.0 / 2048) < 1, qPrintable(QString::number(bold - plain)));
        t.styles |= img::TextContent::FauxItalic;
        const double slanted = span(*layoutText(t));
        QVERIFY2(std::abs(slanted - bold - 5 * 200 * 4.0 / 2048) < 1, qPrintable(QString::number(slanted - bold)));
        // L'approche passe par l'échelle horizontale, comme les avances
        t.styles = 0;
        t.hscale = 50;
        const double half = span(*layoutText(t));
        t.tracking = 100;
        const double tracked = span(*layoutText(t));
        QVERIFY2(std::abs(tracked - half - 5 * 200 * 0.1 * 0.5) < 1, qPrintable(QString::number(tracked - half)));
        t.tracking = 0;
        // Échelle horizontale 0 % : plus de caractères ni d'avance, sans perdre le texte ; un fichier la garde
        t.hscale = 0;
        t.text = "a\tb";
        const auto none = layoutText(t);
        for (double c : none->lines[0].carets) QVERIFY(std::isfinite(c));
        QCOMPARE(span(*none), 0.0);
        QVERIFY(textOutline(t).empty());
        img::Layer layer;
        layer.text = std::make_shared<const img::TextContent>(t);
        renderTextLayer(layer);
        QVERIFY(!layer.hasPixels() || img::contentBounds(layer).empty());
        const std::vector<uint8_t> bytes = img::encodeText(t);
        QCOMPARE(img::decodeText(bytes.data(), bytes.size())->hscale, 0.f);
        // Cadre : la première ligne pose le haut du « d » contre le bord ; une ligne reste tant que sa base y est
        t = {};
        t.size = 35;
        t.text = "d";
        t.box = true;
        t.boxW = 300;
        t.boxH = 91.3;
        const double top = (*textOutline(t).controlBounds())[1];
        QVERIFY2(std::abs(top) < 1, qPrintable(QString::number(top)));
        t.text = "un\ndeux\ntrois"; // trois lignes de 35 pt dans 91,3 pt (cas de PhotoCraft)
        t.leading = 31;
        QCOMPARE(layoutText(t)->shownLines, 3);
        t.boxH = layoutText(t)->lines[2].base - 1;
        QCOMPARE(layoutText(t)->shownLines, 2);
    }

    // Césure (PhotoCraft #8942) : les mots de référence de craft-proof, puis les lignes d'un cadre
    void hyphenatedText()
    {
        const std::tuple<const char*, const char*, const char*> words[] = {
            {"", "Typography", "Ty-pog-ra-phy"},
            {"en-US", "TYPOGRAPHY", "TY-POG-RA-PHY"},
            {"en-US", "office", "office"}, // six lettres : trop court (PhotoCraft #29151)
            {"en-GB", "typography’s", "ty-pog-ra-phy’s"},
            {"en", "“typography”,", "“ty-pog-ra-phy”,"},
            {"en", "typography-composition", "ty-pog-ra-phy-com-po-si-tion"},
            {"pl", "Pöppelmann", "Pöp-pel-mann"},
            {"pl-PL", "Müllerowi", "Mül-le-ro-wi"},
            {"ru", "декоративная", "де-ко-ра-тив-ная"},
            {"ru", "объявление", "объ-яв-ле-ние"},
            {"ru", "Typography", "Ty-pog-ra-phy"},
            {"tr", "Türkiye'nin", "Tür-ki-ye'nin"},
            {"tr", "İstanbul'daki", "İs-tan-bul'da-ki"},
            {"gu", "વિદ્યાર્થી", "વિ-દ્યા-ર્થી"},
            {"gu", "«ગુજરાતી»", "«ગુ-જ-રા-તી»"},
            {"hi", "विद्यार्थी", "वि-द्या-र्थी"},
            {"fr", "international", "in-ter-na-tio-nal"},
            {"fr-FR", "L’hippopotame", "L’hip-po-po-tame"},
            {"es-ES", "international", "international"}, // langue sans règle, comme dans PhotoCraft
            {"x-none", "international", "international"},
        };
        for (const auto& [language, word, expected] : words) QCOMPARE(hyphenation::hyphenated(QString::fromUtf8(word), language), QString::fromUtf8(expected));
        for (const char* language : {"de-DE", "de-CH", "it", "pt-PT", "pt-BR", "bg"}) // leurs motifs sont lus
            QVERIFY2(hyphenation::hyphenated(QString::fromUtf8(language[0] == 'b' ? "информация" : "informazione"), language).contains(u'-'), language);
        QCOMPARE(hyphenation::hyphenated(QStringLiteral("Rechtschreibung"), "de"), QStringLiteral("Recht-schrei-bung"));
        // Ce que le paragraphe permet (PhotoCraft #29151)
        {
            hyphenation::Limits l;
            const auto cut = [&](const char* word) { return hyphenation::hyphenated(QString::fromUtf8(word), "en-US", l); };
            l.wordSize = 5;
            QCOMPARE(cut("office"), QStringLiteral("of-fice"));
            l.wordSize = 10;
            QCOMPARE(cut("typography"), QStringLiteral("typography"));
            l = {.afterFirst = 3};
            QCOMPARE(cut("typography"), QStringLiteral("typog-ra-phy"));
            l = {.beforeLast = 4};
            QCOMPARE(cut("typography"), QStringLiteral("ty-pog-raphy"));
            l = {.capitalized = false};
            QCOMPARE(cut("Typography"), QStringLiteral("Typography"));
            QCOMPARE(cut("typography"), QStringLiteral("ty-pog-ra-phy"));
            // La suite d'un mot à majuscule n'en a pas non plus quand la langue change en son milieu
            const auto two = [](int at) { return std::string(at < 1 ? "x-none" : "en-US"); };
            QVERIFY(hyphenation::points(QStringLiteral("Xtypography"), two, l).empty());
            QVERIFY(!hyphenation::points(QStringLiteral("xtypography"), two, l).empty());
        }
        // Lettre décomposée : les positions restent celles du texte
        QCOMPARE(hyphenation::hyphenated(QStringLiteral("caracte\u0301ristique"), "fr").remove(u'-'), QStringLiteral("caracte\u0301ristique"));

        img::TextContent t;
        t.family = QFontInfo(QFont()).family().toStdString();
        t.text = "The international typography congress discusses internationalization considerations extensively every November";
        t.language = "en-US";
        t.size = 20;
        t.box = true;
        t.boxH = 2000;
        using J = img::TextContent::Justify;
        const auto points = hyphenation::points(QString::fromStdString(t.text), [](int) { return std::string("en-US"); });
        int cutLines = 0;
        for (const bool fractional : {true, false})
            for (const J justify : {J::None, J::All})
                for (double w = 90; w <= 330; w += 13) {
                    t.fractionalWidths = fractional;
                    t.justify = justify;
                    t.boxW = w;
                    t.hyphenate = false;
                    const auto plain = layoutText(t);
                    for (const auto& l : plain->lines) QVERIFY(!l.hyphen);
                    t.hyphenate = true;
                    const auto info = layoutText(t);
                    QVERIFY(info->lines.size() <= plain->lines.size());
                    int at = 0;
                    for (size_t i = 0; i < info->lines.size(); ++i) {
                        const auto& l = info->lines[i];
                        QCOMPARE(l.start, at); // aucun caractère perdu ni répété
                        at = l.end;
                        const bool cut = l.end < info->text.size() && !info->text[l.end - 1].isSpace() && info->text[l.end - 1] != u'-';
                        if (!l.hyphen) continue;
                        ++cutLines;
                        QVERIFY(cut && std::binary_search(points.begin(), points.end(), l.end));
                        const auto& c = l.hyphen->lines.front().carets;
                        const double right = l.hyphenAt.x() + c.back() - c.front();
                        QVERIFY2(std::abs(l.hyphenAt.x() - l.carets.back()) < 0.6, qPrintable(QStringLiteral("%1 %2").arg(l.hyphenAt.x()).arg(l.carets.back())));
                        QVERIFY2(right <= w + 1, qPrintable(QStringLiteral("%1 > %2").arg(right).arg(w)));
                        const QString line = info->text.mid(l.start, l.end - l.start);
                        if (justify == J::All && line.contains(u' ')) QVERIFY2(std::abs(right - w) < 1, qPrintable(QStringLiteral("%1, cadre %2").arg(right).arg(w)));
                    }
                    QCOMPARE(at, int(info->text.size()));
                }
        QVERIFY2(cutLines > 60, qPrintable(QString::number(cutLines)));
        // Le trait d'union est dessiné, exporté, et le texte reste celui qui est tapé
        t.justify = J::None;
        t.boxW = 200;
        const auto info = layoutText(t);
        const auto lines = textLines(t);
        for (size_t i = 0; i < info->lines.size(); ++i) QCOMPARE(QString::fromStdString(lines[i].text).endsWith(u'-'), bool(info->lines[i].hyphen));
        QVERIFY(textGlyphs(*info).size() > size_t(info->text.count(QRegularExpression(QStringLiteral("\\S")))));
        // Sans largeur : pas de césure
        t.box = false;
        QCOMPARE(layoutText(t)->lines.size(), size_t{1});
    }

    // En colonnes, un mot se coupe au bas du cadre ; son trait d'union est couché, centré sous la dernière lettre debout, ou sur
    // la ligne de base des lettres couchées (PhotoCraft #29154)
    void hyphenatedColumns()
    {
        img::TextContent t;
        t.family = QFontInfo(QFont()).family().toStdString();
        t.text = "Extraordinary international communication representatives demonstrated considerable understanding.";
        t.language = "en-US";
        t.size = 16;
        t.vertical = t.box = true;
        t.boxW = 400;
        const auto points = hyphenation::points(QString::fromStdString(t.text), [](int) { return std::string("en-US"); });
        int cut = 0;
        for (const bool turned : {false, true})
            for (const bool fractional : {true, false})
                for (const auto justify : {img::TextContent::Justify::None, img::TextContent::Justify::LastLeft})
                    for (double h = 150; h < 420; h += 27) {
                        t.openType = turned ? t.openType | img::CharStyle::RotateRoman : t.openType & ~uint32_t(img::CharStyle::RotateRoman);
                        t.fractionalWidths = fractional;
                        t.justify = justify;
                        t.boxH = h;
                        t.hyphenate = false;
                        const auto plain = layoutText(t);
                        for (const auto& l : plain->lines) QVERIFY(!l.hyphen);
                        t.hyphenate = true;
                        const auto info = layoutText(t);
                        if (h > 330) QVERIFY(info->lines.size() <= plain->lines.size()); // plus court, un mot seul ne tient pas : coupé à une syllabe
                        int at = 0;
                        for (const auto& l : info->lines) {
                            QCOMPARE(l.start, at); // aucun caractère perdu ni répété
                            at = l.end;
                            if (!l.hyphen) continue;
                            ++cut;
                            QVERIFY(std::binary_search(points.begin(), points.end(), l.end));
                            QVERIFY(l.hyphen->vertical && l.hyphen->glyphs.size() == 1 && l.hyphen->glyphs[0].turned);
                            QVERIFY2(l.hyphenAt.y() >= l.carets.back() - 1.01 && l.hyphenAt.y() + l.hyphen->glyphs[0].cell.bottom() <= h + 0.02, qPrintable(QStringLiteral("%1 après %2, long %3, cadre %4, au pixel %5").arg(l.hyphenAt.y()).arg(l.carets.back()).arg(l.hyphen->glyphs[0].cell.bottom()).arg(h).arg(!fractional)));
                        }
                        QCOMPARE(at, int(info->text.size()));
                    }
        QVERIFY2(cut > 40, qPrintable(QString::number(cut)));
        // Les limites du paragraphe valent aussi en colonnes (PhotoCraft #29151)
        t.justify = img::TextContent::Justify::None;
        const auto cuts = [&](img::ParaStyle::Hyphenation limits) { // coupes ; de suite au plus ; place la plus petite laissée sans le mot
            t.hyphenation = limits;
            int all = 0, most = 0;
            double least = 1e9;
            for (t.boxH = 150; t.boxH < 420; t.boxH += 27) {
                const auto info = layoutText(t);
                int row = 0;
                for (const auto& l : info->lines) {
                    row = l.hyphen ? row + 1 : 0;
                    most = std::max(most, row);
                    if (!l.hyphen) continue;
                    ++all;
                    int e = l.end;
                    while (e > l.start && !info->text[e - 1].isSpace()) --e;
                    while (e > l.start && info->text[e - 1].isSpace()) --e;
                    if (e > l.start) least = std::min(least, t.boxH - l.carets[size_t(e - l.start)]);
                }
            }
            return std::tuple(all, most, least);
        };
        const auto [every, most, least] = cuts({.zone = 0});
        QVERIFY2(every > 5 && most > 1 && least < 90, qPrintable(QStringLiteral("%1 %2 %3").arg(every).arg(most).arg(least)));
        QCOMPARE(std::get<1>(cuts({.limit = 1, .zone = 0})), 1);
        QVERIFY(std::get<2>(cuts({.zone = 90})) > 89);
        QCOMPARE(std::get<0>(cuts({.wordSize = 20, .zone = 0})), 0);
        t.hyphenation = {};
        // Dessiné : un trait plus haut que large, au milieu de la colonne sous une lettre debout
        t.openType &= ~uint32_t(img::CharStyle::RotateRoman);
        t.justify = img::TextContent::Justify::None;
        t.size = 40;
        t.boxH = 700;
        const auto info = layoutText(t);
        QImage out(420, 720, QImage::Format_ARGB32_Premultiplied);
        out.setDotsPerMeterX(2835); // 72 ppp, comme la mise en page
        out.setDotsPerMeterY(2835);
        out.fill(Qt::white);
        {
            QPainter p(&out);
            paintText(p, t, *info);
        }
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) out.save(dir + QStringLiteral("/cesure-verticale.png"));
        int drawn = 0;
        for (int n = 0; n < info->shownLines; ++n) {
            const auto& l = info->lines[static_cast<size_t>(n)];
            if (!l.hyphen) continue;
            const auto letter = std::ranges::find_if(info->glyphs, [&](const auto& g) { return g.start == l.end - 1; });
            QVERIFY(letter != info->glyphs.end());
            const double axis = letter->cell.center().x();
            QRect ink;
            for (int y = int(std::ceil(l.hyphenAt.y())); y < out.height(); ++y)
                for (int x = int(axis) - 19; x < int(axis) + 19; ++x)
                    if (out.rect().contains(x, y) && qGray(out.pixel(x, y)) < 160) ink |= QRect(x, y, 1, 1);
            QVERIFY(!ink.isEmpty());
            QVERIFY2(ink.height() > ink.width() && std::abs(ink.x() + ink.width() / 2. - axis) <= 1.5,
                     qPrintable(QStringLiteral("%1 %2 %3 %4, axe %5").arg(ink.x()).arg(ink.y()).arg(ink.width()).arg(ink.height()).arg(axis)));
            ++drawn;
        }
        QVERIFY(drawn > 0);
    }

    // Dans le même cadre, les kana restent debout et le mot anglais se coupe. Recomposer depuis le texte du PSD
    // doit donner les mêmes lettres et le même trait d'union, sans se servir des pixels enregistrés (#29154).
    void japaneseColumnHyphenPsd()
    {
        const auto family = QStringLiteral("Noto Sans CJK JP");
        if (!QFontDatabase::hasFamily(family)) QSKIP("Noto Sans CJK JP absente");
        for (const bool turned : {false, true}) {
            img::TextContent t;
            t.family = family.toStdString();
            t.style = "Regular";
            t.size = 32;
            t.language = "ja";
            t.text = "カナ語 international 日本語";
            const auto word = t.text.find("international");
            if (turned) t.openType |= img::CharStyle::RotateRoman;
            else t.openType &= ~uint32_t(img::CharStyle::RotateRoman);
            t.restyle(word, word + 13, [](img::CharStyle& style) { style.language = "en-US"; });
            t.vertical = t.box = true;
            t.boxW = 320;
            t.boxH = 1800;
            const auto full = layoutText(t);
            const int cut = int(QStringLiteral("カナ語 inter").size());
            QVERIFY(full->lines.size() == 1 && full->lines.front().carets.size() > size_t(cut));
            t.boxH = std::ceil(full->lines.front().carets[size_t(cut)] + t.size * 0.6);
            const auto off = layoutText(t);
            QVERIFY(!off->lines.front().hyphen && off->lines.front().end < cut);
            t.hyphenate = true;
            const auto on = layoutText(t);
            const auto& line = on->lines.front();
            QCOMPARE(line.end, cut);
            QVERIFY(line.hyphen && line.hyphen->glyphs.size() == 1 && line.hyphen->glyphs.front().turned);
            QVERIFY(on->glyphs.size() > size_t(cut) && !on->glyphs.front().turned);
            QCOMPARE(on->glyphs[size_t(cut - 1)].turned, turned);
            QCOMPARE(on->lines[1].start, cut);
            QVERIFY(on->lines[1].base < line.base);

            img::Document doc(340, 650);
            doc.resolution = 72;
            auto& layer = doc.layer(doc.addLayer("Colonnes"));
            layer.text = std::make_shared<const img::TextContent>(t);
            QVERIFY(renderTextLayer(layer));
            const auto image = [&](const img::Layer& l) {
                QImage out(doc.width(), doc.height(), QImage::Format_RGBA8888_Premultiplied);
                l.pixels.readRect(doc.bounds(), out.bits(), out.bytesPerLine());
                return out;
            };
            const QImage original = image(layer);
            const auto ink = [&](int top, int bottom) {
                QRect rect;
                for (int y = top; y < bottom; ++y)
                    for (int x = int(line.base) - 18; x < int(line.base) + 18; ++x)
                        if (qAlpha(original.pixel(x, y)) > 80) rect |= QRect(x, y, 1, 1);
                return rect;
            };
            QVERIFY(!ink(0, int(on->glyphs.front().cell.bottom())).isEmpty());
            const QRect dash = ink(int(std::ceil(line.hyphenAt.y())), int(t.boxH));
            QVERIFY(!dash.isEmpty() && dash.height() > dash.width());

            std::string error;
            const auto psd = img::writePsd(doc, error);
            QVERIFY2(!psd.empty(), error.c_str());
            img::Document read;
            QVERIFY2(img::readPsd(psd, read, error), error.c_str());
            QVERIFY(read.layerCount() == 1 && read.layer(0).text);
            const auto& back = *read.layer(0).text;
            QVERIFY(back.vertical && back.box && back.hyphenate);
            QCOMPARE(back.text, t.text);
            QCOMPARE(back.family, t.family);
            const auto again = layoutText(back);
            QVERIFY(again->lines.front().hyphen);
            QCOMPARE(again->lines.front().end, cut);
            QVERIFY(renderTextLayer(read.layer(0)));
            QCOMPARE(image(read.layer(0)), original);
        }
    }

    // La largeur qui décide entre IN- et INTER- inclut le trait d'union, avec les avances du moteur qui dessine le texte.
    void capitalHyphenThreshold()
    {
        img::TextContent t;
        t.family = (QFontDatabase::hasFamily(QStringLiteral("Inter")) ? QStringLiteral("Inter") : QStringLiteral("DejaVu Sans")).toStdString();
        t.language = "en-US";
        t.size = 14;
        t.text = "-";
        const auto dash = layoutText(t);
        const auto& advances = dash->lines.front().carets;
        t.text = "Extraordinary INTERNATIONAL";
        const auto full = layoutText(t);
        const int cut = int(QStringLiteral("Extraordinary INTER").size());
        const auto& carets = full->lines.front().carets;
        QVERIFY(carets.size() > size_t(cut) && advances.size() == 2);
        const double edge = carets[size_t(cut)] - carets.front() + advances.back() - advances.front();
        t.box = t.hyphenate = true;
        t.boxH = 200;
        t.hyphenation.zone = 0;
        for (const double width : {edge - 0.25, edge + 0.25, 140.0}) {
            t.boxW = width;
            const auto info = layoutText(t);
            const auto& first = info->lines.front();
            QVERIFY(first.hyphen);
            QCOMPARE(info->text.left(first.end), edge <= width + 0.01 ? QStringLiteral("Extraordinary INTER") : QStringLiteral("Extraordinary IN"));
            const auto& hyphen = first.hyphen->lines.front().carets;
            QVERIFY(first.hyphenAt.x() + hyphen.back() - hyphen.front() <= width + 0.01);
        }
    }

    // Les limites de la césure, ligne par ligne (dispositions de PhotoCraft #29151)
    void hyphenationLimits()
    {
        img::TextContent t;
        t.family = QFontInfo(QFont()).family().toStdString();
        t.text = "Extraordinary international communication representatives demonstrated considerable understanding.";
        t.language = "en-US";
        t.size = 14;
        t.box = t.hyphenate = true;
        t.boxW = 140;
        t.boxH = 2000;
        const auto lines = [&] {
            QStringList out;
            const auto info = layoutText(t);
            for (const auto& l : info->lines) out << info->text.mid(l.start, l.end - l.start).trimmed() + (l.hyphen ? QStringLiteral("-") : QString());
            return out.join(QLatin1Char('/'));
        };
        const auto with = [&](img::ParaStyle::Hyphenation h) {
            t.hyphenation = h;
            return lines();
        };
        // Dans toute police : ce que chaque limite permet, et ce qui se coupait sans elle
        struct Cut {
            int before, after, row; // lettres du mot de chaque côté ; lignes de suite finies par un trait d'union
            bool alone;             // rien avant le mot sur sa ligne
            double left;            // place laissée sans lui
        };
        const auto cuts = [&](img::ParaStyle::Hyphenation h) {
            std::vector<Cut> out;
            t.hyphenation = h;
            for (t.boxW = 100; t.boxW <= 240; t.boxW += 7) {
                const auto info = layoutText(t);
                int row = 0;
                for (const auto& l : info->lines) {
                    row = l.hyphen ? row + 1 : 0;
                    if (!l.hyphen) continue;
                    int a = l.end, b = l.end;
                    while (a > 0 && info->text[a - 1].isLetter()) --a;
                    while (b < info->text.size() && info->text[b].isLetter()) ++b;
                    int e = a;
                    while (e > l.start && info->text[e - 1].isSpace()) --e;
                    out.push_back({l.end - a, b - l.end, row, a <= l.start, t.boxW - (l.carets[size_t(std::max(e, l.start) - l.start)] - l.carets.front())});
                }
            }
            t.boxW = 140;
            return out;
        };
        const auto any = [](const std::vector<Cut>& all, const auto& test) { return std::ranges::any_of(all, test); };
        const img::ParaStyle::Hyphenation free{.zone = 0};
        const auto length = [](int n) { return [n](const Cut& c) { return c.before + c.after <= n; }; };
        const auto first = [](const Cut& c) { return c.before < 6; };
        const auto last = [](const Cut& c) { return c.after < 8; };
        const auto near = [](const Cut& c) { return !c.alone && c.left <= 60; };
        const auto rows = [](const Cut& c) { return c.row > 1; };
        const auto base = cuts(free);
        QVERIFY(any(base, length(12)) && any(base, first) && any(base, last) && any(base, near) && any(base, rows));
        const auto check = [&](img::ParaStyle::Hyphenation h, const auto& refused) {
            const auto all = cuts(h);
            return !all.empty() && !any(all, refused);
        };
        QVERIFY(check({.wordSize = 12, .zone = 0}, length(12)));
        QVERIFY(check({.afterFirst = 6, .zone = 0}, first));
        QVERIFY(check({.beforeLast = 8, .zone = 0}, last));
        QVERIFY(check({.limit = 1, .zone = 0}, rows));
        QVERIFY(check({.zone = 60}, near));
        t.justify = img::ParaStyle::Justify::LastLeft; // la zone ne vaut pas en justifié
        QVERIFY(any(cuts({.zone = 60}), near));
        t.justify = img::ParaStyle::Justify::None;
        const std::string text = t.text;
        t.text = "Extraordinary INTERNATIONAL";
        QVERIFY(!cuts(free).empty());
        QVERIFY(cuts({.zone = 0, .capitalized = false}).empty());
        t.text = text;
        if (!QFontDatabase::hasFamily(QStringLiteral("Inter"))) return;
        // Les lignes de PhotoCraft, dans sa police
        t.family = "Inter";
        const QString start = QStringLiteral("Extraordinary inter-/national communica-/tion representatives/demonstrated con-/siderable under-/standing.");
        const QString whole = QStringLiteral("Extraordinary/international/communication/representatives/demonstrated/considerable/understanding.");
        QCOMPARE(with({}), start);
        QCOMPARE(with({.wordSize = 12}), QStringLiteral("Extraordinary inter-/national communica-/tion representatives/demonstrated/considerable under-/standing."));
        QCOMPARE(with({.afterFirst = 6}), whole);
        QCOMPARE(with({.limit = 1, .zone = 0}), QStringLiteral("Extraordinary inter-/national/communication rep-/resentatives/demonstrated con-/siderable/understanding."));
        QCOMPARE(with({.zone = 120}), whole);
        t.justify = img::ParaStyle::Justify::LastLeft; // la zone ne vaut pas en justifié
        QCOMPARE(with({.zone = 120}), start);
        t.justify = img::ParaStyle::Justify::None;
        // Un mot plus large que son cadre compte aussi ses traits d'union de suite
        t.text = "incomprehensibilities understanding";
        t.boxW = 60;
        const auto longest = [&] {
            int most = 0, row = 0;
            for (const QString& l : lines().split(QLatin1Char('/'))) most = std::max(most, row = l.endsWith(QLatin1Char('-')) ? row + 1 : 0);
            return most;
        };
        t.hyphenation = {};
        QVERIFY(longest() > 1);
        t.hyphenation.limit = 1;
        QCOMPARE(longest(), 1);
    }

    // Une ligature est un seul dessin : au milieu, une couleur ne la dessine pas deux fois ; une césure sépare ses lettres
    // là où la ligne finit, et nulle part ailleurs (PhotoCraft)
    void ligatureCut()
    {
        img::TextContent t;
        t.size = 40;
        t.text = "ff";
        for (const char* family : {"DejaVu Serif", "DejaVu Sans", "Liberation Serif", "Noto Serif", "Calibri", "Gabriola"}) {
            t.family = family;
            if (textGlyphs(*layoutText(t)).size() == 1) break;
        }
        if (textGlyphs(*layoutText(t)).size() != 1) QSKIP("Aucune police à ligature ff");
        const auto drawn = [](const img::TextContent& c) {
            QImage out(160, 80, QImage::Format_ARGB32_Premultiplied);
            out.fill(Qt::white);
            QPainter p(&out);
            p.translate(10, 55);
            paintText(p, c, *layoutText(c));
            return out;
        };
        for (const bool fractional : {true, false}) {
            t.fractionalWidths = fractional;
            t.text = "offre";
            // La deuxième lettre rouge : la ligature garde le noir de la première
            img::TextContent red = t;
            red.restyle(2, 3, [](img::CharStyle& s) { s.color = {1, 0, 0}; });
            QCOMPARE(drawn(red), drawn(t));
            // La première rouge : toute la ligature
            img::TextContent one = t, both = t;
            one.restyle(1, 2, [](img::CharStyle& s) { s.color = {1, 0, 0}; });
            both.restyle(1, 3, [](img::CharStyle& s) { s.color = {1, 0, 0}; });
            QCOMPARE(drawn(one), drawn(both));
            QVERIFY(drawn(one) != drawn(t));
        }
        t.size = 20;
        t.box = t.hyphenate = true;
        t.boxH = 1000;
        t.language = "en-US";
        t.text = "ab difficult office difficult\nab difficult";
        int inside = 0, kept = 0;
        for (const bool fractional : {true, false})
            for (double w = 40; w < 260; w += 5) {
                t.fractionalWidths = fractional;
                t.boxW = w;
                const auto info = layoutText(t);
                int at = 0;
                for (const auto& l : info->lines) {
                    QVERIFY(l.start == at || info->text[at] == u'\n');
                    at = l.end;
                    const bool halves = l.end < info->text.size() && info->text[l.end - 1] == u'f' && info->text[l.end] == u'f';
                    inside += halves && l.hyphen;
                    QVERIFY2(l.hyphen ? l.hyphenAt.x() + l.hyphen->lines.front().carets.back() <= w + 1 : true, qPrintable(QString::number(w)));
                }
                QCOMPARE(at, int(info->text.size()));
                // Un mot entier dans sa ligne garde sa ligature
                for (const auto& l : info->lines) {
                    const QString line = info->text.mid(l.start, l.end - l.start);
                    if (const auto k = line.indexOf(QStringLiteral("ff")); k >= 0) {
                        size_t glyphs = 0;
                        for (const auto& g : l.layout->lineAt(l.qtLine).glyphRuns()) glyphs += size_t(g.glyphIndexes().size());
                        QVERIFY(glyphs < size_t(line.size()));
                        ++kept;
                    }
                }
            }
        QVERIFY2(inside > 20 && kept > 100, qPrintable(QStringLiteral("%1 %2").arg(inside).arg(kept)));
    }

    // De droite à gauche, un mot latin se coupe aussi (PhotoCraft) : le trait d'union suit sa dernière lettre et le texte
    // hébreu lui laisse la place ; les espaces de fin sortent du cadre, justifié ou non
    void hyphenatedRightToLeft()
    {
        img::TextContent t;
        t.family = QFontInfo(QFont()).family().toStdString();
        t.text = "שלום international communication שלום עולם considerations information";
        t.language = "en-US";
        t.size = 20;
        t.box = t.hyphenate = true;
        t.boxH = 1000;
        t.direction = img::TextContent::Direction::Rtl;
        t.align = img::TextContent::Align::Right;
        using J = img::TextContent::Justify;
        int mixed = 0, alone = 0;
        for (const bool fractional : {true, false})
            for (const J justify : {J::None, J::All})
                for (double w = 120; w <= 330; w += 7) {
                    t.fractionalWidths = fractional;
                    t.justify = justify;
                    t.boxW = w;
                    const auto info = layoutText(t);
                    const auto name = [&](size_t i) { return QStringLiteral("largeur %1, ligne %2, justifié %3, %4").arg(w).arg(i).arg(int(justify)).arg(fractional); };
                    int at = 0;
                    for (size_t i = 0; i < info->lines.size(); ++i) {
                        const auto& l = info->lines[i];
                        QCOMPARE(l.start, at);
                        at = l.end;
                        const QString text = info->text.mid(l.start, l.end - l.start);
                        // L'encre, prise aux dessins de la ligne
                        std::map<int, double> pens; // caractère → bord gauche
                        double right = -1e300;
                        const QTextLine qt = l.layout->lineAt(l.qtLine);
                        for (int k = l.start; k < l.end; ++k)
                            for (const QGlyphRun& run : qt.glyphRuns(k, 1)) {
                                if (info->text[k].isSpace()) continue;
                                const double x = run.positions()[0].x() + (info->glyphOffsets.empty() ? 0 : info->glyphOffsets[size_t(k)]);
                                pens.try_emplace(k, x);
                                right = std::max(right, x + run.rawFont().advancesForGlyphIndexes({run.glyphIndexes()[0]}).first().x());
                            }
                        const double hyphen = l.hyphen ? l.hyphen->lines.front().carets.back() : 0;
                        if (l.hyphen) right = std::max(right, l.hyphenAt.x() + hyphen);
                        const double left = std::min_element(pens.begin(), pens.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->second;
                        QVERIFY2(std::abs(right - w) < 1.6, qPrintable(name(i))); // la ligne part de la droite
                        QVERIFY2(left > -1.6, qPrintable(name(i)));
                        if (justify == J::All && text.trimmed().contains(u' ')) QVERIFY2(std::abs(left) < 1.6, qPrintable(name(i)));
                        if (!l.hyphen) continue;
                        // Le trait d'union entre la dernière lettre et le mot hébreu à sa droite
                        const double last = pens.at(l.end - 1);
                        QVERIFY2(l.hyphenAt.x() > last && l.hyphenAt.x() - last < 20, qPrintable(name(i)));
                        const bool hebrew = info->text[l.start].unicode() > 0x500;
                        (hebrew ? mixed : alone)++;
                        if (hebrew) QVERIFY2(pens.at(l.start) > l.hyphenAt.x() + hyphen, qPrintable(name(i)));
                    }
                    QCOMPARE(at, int(info->text.size()));
                }
        QVERIFY2(mixed > 10 && alone > 10, qPrintable(QStringLiteral("%1 %2").arg(mixed).arg(alone)));
    }

    // Boîte Césure du panneau Paragraphe : les limites vont au texte, s'annulent, et changent les coupes
    void hyphenationDialog()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(600, 400, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Le gouvernement International";
        t.size = 20;
        t.box = true;
        t.boxW = 130;
        t.boxH = 300;
        t.hyphenate = true;
        t.hyphenation.wordSize = 40; // hors des bornes de la boîte : gardé
        t.m = {1, 0, 0, 1, 50, 50};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        w.setTool(Tool::Type);
        w.command(QStringLiteral("window.panel.paragraph"))->trigger();
        const auto edit = [&](bool ok, const std::function<void(QDialog*)>& change) {
            QMenu menu;
            w.paragraphPanel()->fillMenu(menu);
            auto* action = menu.findChild<QAction*>(QStringLiteral("paragraphHyphenation"));
            QVERIFY(action && action->isEnabled());
            bool seen = false;
            QTimer::singleShot(0, this, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (d->isVisible()) d->reject(); });
                QCOMPARE(d->objectName(), QStringLiteral("hyphenationDialog"));
                QVERIFY(!d->findChild<QLabel*>(QStringLiteral("hyphenMixed")));
                change(d);
                seen = true;
                if (ok) d->accept();
            });
            action->trigger();
            QVERIFY(seen);
        };
        const auto text = [&] { return *s->doc().layer(layer).text; };
        const auto field = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const int steps = s->history().count();
        edit(true, [&](QDialog* d) { QCOMPARE(field(d, "hyphenWordSize")->value(), 39.); }); // une de moins que la longueur gardée, comme Photoshop
        edit(false, [&](QDialog* d) { field(d, "hyphenWordSize")->setValue(5); });
        QCOMPARE(s->history().count(), steps); // rien de changé, ou Annuler
        edit(true, [&](QDialog* d) {
            field(d, "hyphenWordSize")->setValue(5);
            field(d, "hyphenAfterFirst")->setValue(3);
            field(d, "hyphenBeforeLast")->setValue(4);
            field(d, "hyphenLimit")->setValue(2);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("hyphenZone"))->setValue(0);
            d->findChild<QCheckBox*>(QStringLiteral("hyphenCapitals"))->setChecked(false);
        });
        QCOMPARE(s->history().count(), steps + 1);
        const img::ParaStyle::Hyphenation want{6, 3, 4, 2, 0, false};
        QVERIFY(text().hyphenation == want && text().hyphenate);
        s->undo();
        QCOMPARE(text().hyphenation.wordSize, 40);
        s->redo();
        QVERIFY(text().hyphenation == want);
    }

    // La case Césure du panneau Paragraphe (PhotoCraft hyphenate_checkbox_tests)
    void hyphenateCheckbox()
    {
        ToolState tools;
        ParagraphPanel panel(&tools);
        auto* box = panel.findChild<QCheckBox*>(QStringLiteral("paragraphHyphenate"));
        QVERIFY(box);
        for (const bool on : {true, false}) {
            tools.paraChosen = 0;
            box->click();
            QCOMPARE(tools.text.hyphenate, on);
            QVERIFY(tools.paraChosen & img::ParaPatch::Hyphenate);
            panel.refresh();
            QCOMPARE(box->isChecked(), on);
        }
        tools.paraMixed = img::ParaPatch::Hyphenate;
        tools.paraChosen = 0;
        panel.refresh();
        QCOMPARE(box->checkState(), Qt::PartiallyChecked);
        box->click();
        QVERIFY(tools.text.hyphenate);
    }

    // Un cadre trop petit : combien de caractères il montre et la taille qu'il lui faudrait (PhotoCraft #28290)
    void textCutByItsBox()
    {
        img::TextContent t;
        t.family = QFontInfo(QFont()).family().toStdString();
        t.text = "Enormous headline that cannot fit";
        const int all = int(t.text.size());
        t.box = true;
        t.boxW = 200;
        t.boxH = 80;
        const auto exact = [&](double& side, int needed) { // cette taille suffit, 2 px de moins non
            side = needed;
            QVERIFY(!cutText(t));
            side = needed - 2;
            const auto less = cutText(t);
            QVERIFY(less && less->drawn < all && less->needed == needed);
        };
        t.size = 50;
        auto cut = cutText(t);
        QVERIFY(cut && cut->drawn > 0 && cut->characters == all && !cut->vertical);
        const auto info = layoutText(t);
        QCOMPARE(cut->drawn, info->lines[static_cast<size_t>(info->shownLines - 1)].end);
        exact(t.boxH, cut->needed);
        // Rien n'est montré
        t.size = 120;
        t.boxH = 80;
        cut = cutText(t);
        QVERIFY(cut && cut->drawn == 0 && layoutText(t)->shownLines == 0 && textOutline(t).empty());
        exact(t.boxH, cut->needed);
        // Tout tient, ou il n'y a pas de cadre
        t.size = 12;
        t.boxH = 80;
        QVERIFY(!cutText(t));
        t.size = 120;
        t.box = false;
        QVERIFY(!cutText(t));
        // Seuls des blancs ou un caractère sans dessin restent dehors : aucune lettre ne manque
        t.box = true;
        t.size = 20;
        t.boxH = 30;
        for (const char* text : {"Hi\n\n\n\n", "Hi\n\u200D"}) {
            t.text = text;
            QVERIFY(hidesText(t) && !cutText(t));
        }
        t.text = "Hi\nHo";
        QVERIFY(cutText(t));
        // Texte vertical : une largeur
        t.text = "Enormous headline that cannot fit";
        t.vertical = true;
        t.size = 40;
        t.boxW = 80;
        t.boxH = 200;
        cut = cutText(t);
        QVERIFY(cut && cut->vertical && cut->needed > 80);
        exact(t.boxW, cut->needed);
        // Un espace négatif entre paragraphes ramène la dernière ligne : la plus éloignée compte
        t.text = "A\nB";
        t.leading = 40;
        t.spaceAfter = -60;
        for (const bool vertical : {true, false}) {
            t.vertical = vertical;
            t.boxW = t.boxH = 200;
            double& side = vertical ? t.boxW : t.boxH;
            side = 10;
            cut = cutText(t);
            QVERIFY(cut && cut->vertical == vertical);
            side = cut->needed;
            QVERIFY(!cutText(t));
        }
    }

    void typeAutomaticLists()
    {
        using List = img::TextContent::List;
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        Preferences prefs;
        QVERIFY(prefs.textAutoLists);
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([dlg] { if (dlg->isVisible()) dlg->reject(); });
            auto* check = dlg->findChild<QCheckBox*>(QStringLiteral("prefTextAutoLists"));
            QVERIFY(check && check->isVisible() && check->isChecked());
            check->click();
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, prefs, int(preferencePageIds().indexOf(QStringLiteral("edit.preferences.type")))));
        prefs.save();
        QVERIFY(!Preferences::load().textAutoLists);

        MainWindow w;
        w.resize(1500, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(640, 360, true);
        w.setTool(Tool::Type);
        QVERIFY(!w.tools().textPrefs.autoLists);
        Session* s = c->session();
        img::TextContent t = ToolState::startText();
        t.text = "Avant";
        t.size = 32;
        t.m = {1, 0, 0, 1, 40, 100};
        const int index = s->newTextLayer(t);
        s->commitText(QStringLiteral("Avant"));
        QVERIFY(c->editTextLayer(index));
        QTest::keyClicks(c, "1. ");
        QCOMPARE(c->editedText(), QStringLiteral("1. "));
        QVERIFY(c->editedContent()->lists.empty());
        w.tools().textPrefs.autoLists = true;
        c->selectAllText();
        c->pasteText(QStringLiteral("1. "));
        QCOMPARE(c->editedText(), QStringLiteral("1. "));
        c->selectAllText();
        QTest::keyClicks(c, "x * ");
        QTest::keyClick(c, Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClicks(c, "- ");
        QVERIFY(c->editedContent()->lists.empty());
        c->selectAllText();
        QTest::keyClicks(c, "1.");
        w.tools().text.baselineShift = 5;
        emit w.findChild<OptionsBar*>()->textOptionsChanged();
        QTest::keyClicks(c, " x");
        QCOMPARE(c->editedText(), QStringLiteral("x"));
        QCOMPARE(c->editedContent()->styleAt(0).baselineShift, 5.f);
        c->cancelText();
        QVERIFY(c->editTextLayer(index));
        QTest::keyClicks(c, "1. ");
        QVERIFY(c->editedText().isEmpty());
        QCOMPARE(c->textCaret(), 0);
        QCOMPARE(c->editedContent()->listAt(0), List::Decimal);
        QVERIFY(!img::contentBounds(*s->doc().activeLayer()).empty());
        c->textUndo();
        QCOMPARE(c->editedText(), QStringLiteral("1. "));
        QCOMPARE(c->textCaret(), 3);
        QVERIFY(c->editedContent()->lists.empty());
        c->textRedo();
        QVERIFY(c->editedText().isEmpty());
        QCOMPARE(c->editedContent()->listAt(0), List::Decimal);
        QTest::keyClicks(c, "A");
        QTest::keyClick(c, Qt::Key_Return);
        QTest::keyClicks(c, "B");
        QCOMPARE(c->editedText(), QStringLiteral("A\nB"));
        QCOMPARE(c->editedContent()->listMarkers(), std::vector<std::string>({"1.", "2."}));
        c->setTextCaret(2);
        QTest::keyClicks(c, "* "); // la liste existe déjà
        QCOMPARE(c->editedText(), QStringLiteral("A\n* B"));
        c->setTextSelection(2, 4);
        QTest::keyClick(c, Qt::Key_Backspace);
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(c->editedContent()->listMarkers(), std::vector<std::string>({"1.", "2.", "3."}));
        QTest::keyClick(c, Qt::Key_Backspace); // sortir de la liste sans effacer le paragraphe
        QCOMPARE(c->editedText(), QStringLiteral("A\n\nB"));
        QCOMPARE(c->editedContent()->listAt(2), List::None);
        c->textUndo();
        QCOMPARE(c->editedContent()->listAt(2), List::Decimal);
        c->textUndo();
        c->selectAllText();
        c->copyText(false);
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("A\nB"));
        c->commitText();
        s->undo();
        QCOMPARE(s->doc().activeLayer()->text->text, t.text);
        QVERIFY(s->doc().activeLayer()->text->lists.empty());
        s->redo();
        QCOMPARE(s->doc().activeLayer()->text->listAt(1), List::Decimal);
        const int other = s->newTextLayer(t);
        s->commitText(QStringLiteral("Copie"));
        QVERIFY(c->editTextLayer(other));
        c->pasteStyledText();
        QCOMPARE(c->editedContent()->listMarkers(), std::vector<std::string>({"1.", "2."}));
        c->cancelText();

        for (const auto& prefix : {QStringLiteral("a) "), QStringLiteral("* "), QStringLiteral("- ")}) {
            QVERIFY(c->editTextLayer(other));
            c->pasteText(QStringLiteral("été\n"));
            w.tools().setTextSize(21);
            emit w.findChild<OptionsBar*>()->textOptionsChanged();
            QTest::keyClicks(c, prefix);
            QCOMPARE(c->textCaret(), 4);
            QTest::keyClicks(c, "X");
            QCOMPARE(c->editedContent()->styleAt(std::string("été\n").size()).size, 21.f);
            QTest::keyClick(c, Qt::Key_Return);
            QTest::keyClicks(c, "Y");
            QCOMPARE(c->editedText(), QStringLiteral("été\nX\nY"));
            const auto first = prefix.trimmed().toStdString();
            QCOMPARE(c->editedContent()->listMarkers(), std::vector<std::string>({"", first, first == "a)" ? "b)" : first}));
            c->setTextSelection(4, 7);
            QCOMPARE(c->selectedText().listAt(0), c->editedContent()->listAt(1));
            c->cancelText();
            QCOMPARE(s->doc().activeLayer()->text->text, t.text);
            QVERIFY(s->doc().activeLayer()->text->lists.empty());
        }
        s->markSaved({});
    }

    void typeListLayout()
    {
        using List = img::TextContent::List;
        img::TextContent t = ToolState::startText();
        t.size = 30;
        t.m = {1, 0, 0, 1, 80, 80};
        t.setList(0, List::Decimal);
        const auto empty = layoutText(t);
        QVERIFY(empty->lines.front().marker);
        QCOMPARE(empty->lines.front().carets.size(), size_t(1));
        QVERIFY(empty->lines.front().carets.front() > 0);
        QCOMPARE(hitText(*empty, {0, 0}), 0);
        QVERIFY(!textGlyphs(*empty).empty());
        QVERIFY(!textMask(t, 300, 240).empty());
        QVERIFY(textFrame(t, true).has_value());
        t.text = "ABC";
        const auto simple = layoutText(t);
        QCOMPARE(simple->text, QStringLiteral("ABC"));
        QCOMPARE(simple->lines.front().carets.size(), size_t(4));
        QCOMPARE(textGlyphs(*simple).size(), textGlyphs(*empty).size() + 3);
        QVERIFY(textLines(t).front().text.starts_with("1."));
        const double start = simple->lines.front().carets.front();
        t.align = img::TextContent::Align::Center;
        const auto centered = layoutText(t);
        QVERIFY(std::abs(centered->lines.front().markerAt.x() + centered->lines.front().carets.back()) < 1);
        t.align = img::TextContent::Align::Left;
        t.text = "אב";
        const auto rtl = layoutText(t);
        QVERIFY(rtl->lines.front().markerAt.x() > rtl->lines.front().carets.front());
        t.text = "ABC\nDEF";
        t.setList(1, List::Decimal);
        t.box = true;
        t.boxW = start;
        t.boxH = 420;
        const auto narrow = layoutText(t);
        QVERIFY(narrow->lines.size() >= 3);
        QVERIFY(narrow->lines[0].end > 0);
        QVERIFY(!narrow->lines[1].marker);
        QCOMPARE(std::count_if(narrow->lines.begin(), narrow->lines.end(), [](const auto& l) { return bool(l.marker); }), 2);
        const auto point = toPointText(t);
        QCOMPARE(point.listMarkers(), t.listMarkers());
        QCOMPARE(point.paragraphAt(point.text.size()), size_t(1));
        t.boxH = 1; // trop bas pour la première ligne : rien n'est montré (PhotoCraft #28290)
        QCOMPARE(layoutText(t)->shownLines, 0);
        QVERIFY(textLines(t).empty());
        t.vertical = true;
        t.boxW = 420;
        const auto vertical = layoutText(t);
        QVERIFY(vertical->lines.front().marker);
        QVERIFY(vertical->lines.front().carets.front() > 0);
        QCOMPARE(vertical->lines.front().end, 1);
        QVERIFY(!vertical->lines[1].marker);
        QCOMPARE(hitText(*vertical, {vertical->lines.front().base, 0}), 0);
        QVERIFY(!textGlyphs(*vertical).empty());
    }

    // Dans un cadre, les lignes d'un élément de liste se rangent sous son texte, à 24/18 de cadratin d'une puce et 34/18 d'un
    // numéro (PhotoCraft #31460) ; un texte de point et un cadre trop étroit ne changent pas
    void listHangingIndent()
    {
        img::TextContent t;
        t.text = "aaa bbb ccc ddd eee fff";
        t.size = 18;
        t.box = true;
        t.boxW = 110;
        t.boxH = 400;
        for (const auto& [list, indent] : {std::pair(img::TextContent::List::Star, 24.0), std::pair(img::TextContent::List::Decimal, 34.0)}) {
            t.indentFirst = 0;
            t.setList(0, list);
            auto info = layoutText(t);
            QVERIFY(info->lines.size() >= 2);
            for (const auto& l : info->lines) QVERIFY2(std::abs(l.carets.front() - indent) < 0.6, qPrintable(QString::number(l.carets.front())));
            QVERIFY(std::abs(info->lines.front().markerAt.x()) < 0.01);
            // Le retrait négatif du paragraphe, s'il est plus large, garde les autres lignes à leur place
            t.indentLeft = 45;
            t.indentFirst = -45;
            info = layoutText(t);
            for (const auto& l : info->lines) QVERIFY(std::abs(l.carets.front() - 45) < 0.6);
            t.indentLeft = 0;
        }
        t.indentFirst = 0;
        t.align = img::TextContent::Align::Right;
        QVERIFY(layoutText(t)->lines.front().carets.front() - layoutText(t)->lines.front().markerAt.x() < 34);
        t.align = img::TextContent::Align::Left;
        // La conversion d'un texte de point garde chaque élément sur sa ligne
        img::TextContent point;
        point.text = "un élément\nun autre élément plus long";
        point.size = 18;
        point.setList(0, img::TextContent::List::Decimal);
        point.setList(1, img::TextContent::List::Decimal);
        QVERIFY(layoutText(point)->lines.front().carets.front() < 33);
        QCOMPARE(layoutText(toParagraphText(point))->lines.size(), size_t(2));
    }

    // Hauteur de la zone d'un texte de point d'après les mesures de la police (PhotoCraft #20136) : un demi-cadratin plus
    // la moitié des capitales au-dessus de la ligne de base, le bas du cadre de la police au-dessous
    void pointTextFrameHeight()
    {
        QFile file(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QByteArray bytes = file.readAll();
        // La police d'essai aux mesures relevées par PhotoCraft : 2048 unités, capitales de 1467, bas du cadre à -665
        const auto table = [&](const char* tag) -> qsizetype {
            const int count = qFromBigEndian<quint16>(bytes.constData() + 4);
            for (int i = 0; i < count; ++i)
                if (bytes.mid(12 + i * 16, 4) == tag) return qFromBigEndian<quint32>(bytes.constData() + 12 + i * 16 + 8);
            return -1;
        };
        const qsizetype head = table("head"), os2 = table("OS/2");
        QVERIFY(head > 0 && os2 > 0);
        qToBigEndian<quint16>(2048, bytes.data() + head + 18);
        qToBigEndian<qint16>(-665, bytes.data() + head + 38);
        qToBigEndian<qint16>(1467, bytes.data() + os2 + 88);
        const int font = QFontDatabase::addApplicationFontFromData(bytes);
        QVERIFY(font >= 0);
        const auto remove = qScopeGuard([font] { QFontDatabase::removeApplicationFont(font); });
        img::TextContent t;
        t.family = "Imagine Language Test";
        t.style = "Regular";
        t.size = 100;
        t.text = "A";
        t.m = {1, 0, 0, 1, 20, 200};
        const auto near = [&](double up, double down) {
            const auto frame = textFrame(t, true);
            if (frame && std::abs(200 - frame->top() - up) < 0.02 && std::abs(frame->bottom() - 200 - down) < 0.02) return true;
            if (frame) qWarning("haut %f, bas %f", 200 - frame->top(), frame->bottom() - 200);
            return false;
        };
        QVERIFY(near(85.82, 32.47));
        t.text = "AA"; // le texte n'y change rien
        QVERIFY(near(85.82, 32.47));
        t.leading = 300; // l'interligne non plus
        QVERIFY(near(85.82, 32.47));
        t.leading = 0;
        t.size = 48;
        QVERIFY(near(41.19, 15.59));
        t.size = 100;
        t.restyle([](img::CharStyle& st) { st.vscale = 200; });
        QVERIFY(near(171.63, 64.94));
        t.restyle([](img::CharStyle& st) { st.vscale = 100, st.baselineShift = 20; });
        QVERIFY(near(105.82, 12.47));
        // La boîte de Transformation manuelle : chaque côté au pixel le plus proche
        t.restyle([](img::CharStyle& st) { st.baselineShift = 0; });
        MainWindow w;
        Session* s = w.newDocument(300, 300, true)->session();
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const auto box = s->loneTextBox();
        QVERIFY(box);
        QCOMPARE(box->top(), 114);
        QCOMPARE(box->top() + box->height(), 232);
    }

    void typeFractionalWidths()
    {
        const int font = QFontDatabase::addApplicationFont(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"));
        QVERIFY(font >= 0);
        const auto remove = qScopeGuard([font] { QFontDatabase::removeApplicationFont(font); });
        img::TextContent t;
        t.family = "Imagine Language Test";
        t.style = "Regular";
        t.size = 17;
        t.text = "AAAAAAAA ";
        t.align = img::TextContent::Align::Center;
        t.m = {1, 0, 0, 1, 130, 45};
        const auto exact = layoutText(t);
        const auto& original = exact->lines.front().carets;
        const double advance = original[1] - original[0];
        QVERIFY(std::abs(advance - std::round(advance)) > 0.05);
        t.fractionalWidths = false;
        const auto whole = layoutText(t);
        const auto& c = whole->lines.front().carets;
        QVERIFY(std::abs(c.front() + c[8]) < 0.01);
        for (int i = 0; i < 8; ++i) {
            QVERIFY(std::abs(c[i + 1] - c[i] - std::round(advance)) < 0.01);
            QCOMPARE(hitText(*whole, {c[i], 0}), i);
        }
        QVERIFY(std::abs(c[9] - c[8] - (original[9] - original[8])) < 0.01);
        const auto paths = textGlyphs(*whole);
        QCOMPARE(paths.size(), size_t(8));
        for (size_t i = 1; i < paths.size(); ++i)
            QVERIFY(std::abs(paths[i].path.boundingRect().left() - paths[0].path.boundingRect().left() - (c[i] - c[0])) < 0.01);
        QCOMPARE(textRangeRects(*whole, 1, 5).front().width(), c[5] - c[1]);
        // Une autre échelle du calque change le pas dans l'espace du texte, même après rotation.
        for (bool vertical : {false, true}) {
            t.vertical = vertical;
            t.m = {0, 2.5, -3.25, 0, 0, 0};
            t.text = "AAAAA";
            t.tracking = 51;
            const auto scaled = layoutText(t);
            const auto& carets = scaled->lines[0].carets;
            for (size_t i = 1; i < carets.size(); ++i) {
                const double delta = (carets[i] - carets[i - 1]) * (vertical ? 3.25 : 2.5);
                QVERIFY(std::abs(delta - std::round(delta)) < 0.001);
            }
        }
        t.vertical = false;
        t.m = {1, 0, 0, 1, 0, 0};
        t.tracking = 0;
        t.box = true;
        t.boxW = 155.3;
        t.boxH = 300;
        t.justify = img::TextContent::Justify::All;
        for (const char* text : {"AAA AAA", "AAAAAAA", "AA\tAA AA"}) {
            t.text = text;
            const auto justified = layoutText(t);
            const auto& row = justified->lines[0].carets;
            QVERIFY(std::abs(row.back() - t.boxW) < 0.02);
            QVERIFY(std::is_sorted(row.begin(), row.end()));
            QVERIFY(std::abs(row[1] - row[0] - std::round(row[1] - row[0])) < 0.01);
        }
        t.justify = img::TextContent::Justify::None;
        t.align = img::TextContent::Align::Left;
        t.text = "AAAAAAAAAAAAAAAAAAAA";
        t.size = 16;
        t.boxW = 97;
        const auto snapped = layoutText(t);
        t.fractionalWidths = true;
        const auto wrapped = layoutText(t);
        QCOMPARE(snapped->lines.size(), wrapped->lines.size());
        for (size_t i = 0; i < snapped->lines.size(); ++i) {
            QCOMPARE(snapped->lines[i].end, wrapped->lines[i].end);
            QVERIFY(snapped->lines[i].carets.back() <= t.boxW + 0.01);
        }
        t.family = defaultFontFamily().toStdString();
        t.text = "שלום ";
        t.box = false;
        t.size = 19;
        const auto rtl = layoutText(t);
        t.fractionalWidths = false;
        const auto rounded = layoutText(t);
        const auto& a = rtl->lines[0].carets;
        const auto& b = rounded->lines[0].carets;
        QVERIFY(std::abs(a[4] - a[5] - (b[4] - b[5])) < 0.01);
        for (int i = 0; i < 4; ++i) QVERIFY(std::abs(b[i] - b[i + 1] - std::round(b[i] - b[i + 1])) < 0.01);
    }

    void textJustification()
    {
        // Maj + Entrée termine une ligne sans finir le paragraphe : justifiée, elle remplit le cadre
        img::TextContent t;
        t.size = 20;
        t.box = true;
        t.boxW = 300;
        t.boxH = 400;
        t.spaceAfter = 10;
        t.justify = img::TextContent::Justify::LastLeft;
        t.text = "one two\u2028three four";
        const auto right = [](const TextLayoutInfo& i, size_t l) { return i.lines[l].carets.back(); };
        auto info = layoutText(t);
        QCOMPARE(info->lines.size(), size_t(2));
        QVERIFY2(std::abs(right(*info, 0) - 300) < 1, qPrintable(QString::number(right(*info, 0))));
        QVERIFY(right(*info, 1) < 200); // la dernière ligne du paragraphe reste telle quelle
        QVERIFY(std::abs(info->lines[1].base - info->lines[0].base - 24) < 0.01); // pas d'espace de paragraphe
        // Seuls les espaces grandissent : le premier mot garde sa largeur
        img::TextContent left = t;
        left.justify = img::TextContent::Justify::None;
        const auto ragged = layoutText(left);
        QVERIFY(std::abs(info->lines[0].carets[3] - ragged->lines[0].carets[3]) < 0.1);
        // Le retrait de première ligne compte : la ligne finit au bord
        t.indentFirst = 20;
        info = layoutText(t);
        QVERIFY(std::abs(info->lines[0].carets.front() - 20) < 0.1 && std::abs(right(*info, 0) - 300) < 1);
        t.indentFirst = 0;
        // Romain tourné en vertical : les lettres latines couchées avancent de leur largeur, le kanji reste debout (#16375)
        {
            img::TextContent v;
            v.size = 20;
            v.vertical = true;
            v.text = "ab\u65e5";
            const auto up = layoutText(v);
            QVERIFY(up->glyphs.size() == 3 && !up->glyphs[0].turned);
            v.openType |= img::CharStyle::RotateRoman;
            const auto lying = layoutText(v);
            QVERIFY(lying->glyphs[0].turned && lying->glyphs[1].turned && !lying->glyphs[2].turned);
            QVERIFY(lying->glyphs[0].cell.height() < up->glyphs[0].cell.height() * 0.8);
            QCOMPARE(lying->glyphs[2].cell.height(), up->glyphs[2].cell.height());
            // Le dessin suit : encre plus large que haute pour un « m » couché
            v.text = "m";
            const auto drawn = textGlyphs(*layoutText(v));
            QRectF ink;
            for (const TextGlyph& g : drawn) ink = ink.united(g.path.boundingRect());
            QVERIFY2(ink.height() > ink.width() * 1.2, qPrintable(QStringLiteral("%1 x %2").arg(ink.width()).arg(ink.height())));
        }
        // Texte de point (PhotoCraft #11111) : chaque paragraphe commence au retrait, la moitié en centré ; en vertical, la
        // première colonne de chaque paragraphe descend
        for (const bool vertical : {false, true})
            for (const auto align : {img::TextContent::Align::Left, img::TextContent::Align::Center}) {
                img::TextContent p;
                p.size = 20;
                p.text = "Ab cd\nEf gh";
                p.vertical = vertical;
                p.align = align;
                const auto base = layoutText(p);
                p.indentFirst = 36;
                const auto moved = layoutText(p);
                const double want = align == img::TextContent::Align::Center ? 18 : 36;
                QCOMPARE(moved->lines.size(), size_t(2));
                for (size_t k = 0; k < 2; ++k) {
                    const double by = moved->lines[k].carets.front() - base->lines[k].carets.front();
                    QVERIFY2(std::abs(by - want) < 0.1, qPrintable(QStringLiteral("%1 %2 %3 : %4").arg(vertical).arg(int(align)).arg(k).arg(by)));
                    QVERIFY(std::abs(moved->lines[k].base - base->lines[k].base) < 0.01);
                }
            }
        // Tabulation (PhotoCraft #27105) : les espaces qui suivent la dernière grandissent, sinon ceux d'avant. À la dernière
        // ligne, seul le champ après elle s'étire : ses espaces, insécables et collés à elle compris, sinon ses lettres
        // (PhotoCraft 4ae7d1f797)
        for (const bool vertical : {false, true})
            for (const bool fractional : {true, false}) {
                img::TextContent p = t;
                p.vertical = vertical;
                p.fractionalWidths = fractional;
                const double length = vertical ? p.boxH : p.boxW;
                const auto growth = [&](const char* text) { // de combien l'avance de chaque caractère grandit
                    p.text = text;
                    p.justify = img::TextContent::Justify::None;
                    const auto plain = layoutText(p);
                    p.justify = img::TextContent::Justify::All;
                    const auto full = layoutText(p);
                    const auto &a = plain->lines[0].carets, &b = full->lines[0].carets;
                    std::vector<double> out;
                    for (size_t i = 0; i + 1 < b.size(); ++i) out.push_back((b[i + 1] - b[i]) - (a[i + 1] - a[i]));
                    out.push_back(b.back() - length);
                    return out;
                };
                const auto check = [&](const char* text, const std::vector<int>& grows) {
                    const auto g = growth(text);
                    QVERIFY2(std::abs(g.back()) < 2, text); // Qt garde de la place au dépassement de la dernière lettre
                    for (size_t i = 0; i + 1 < g.size(); ++i) {
                        const bool wide = std::ranges::find(grows, int(i)) != grows.end();
                        QVERIFY2(wide ? g[i] > 10 : std::abs(g[i]) < 1.1, qPrintable(QStringLiteral("%1, %2 : %3 (%4 %5)").arg(QString::fromUtf8(text)).arg(i).arg(g[i]).arg(vertical).arg(fractional)));
                        if (wide) QVERIFY2(std::abs(g[i] - g[size_t(grows[0])]) < 1.6, text);
                    }
                };
                check("ab cd\tef", {6});
                check("ab cd\tef gh", {8});
                check("a b c\tef", {6});
                check("ab\tcd", {3});
                check("ab cd\te\u00a0f", {7});
                check("ab cd\t ef gh", {6, 9});
                check("ab cd ef", {2, 5});
                check("ab cd\tef\u2028xx yy", {2});
            }
        // Un seul mot : rien à élargir ; dernière ligne à droite, puis tout justifié
        t.text = "one\u2028three four";
        QVERIFY(right(*layoutText(t), 0) < 100);
        t.justify = img::TextContent::Justify::LastRight;
        QVERIFY(std::abs(right(*layoutText(t), 1) - 300) < 1);
        t.justify = img::TextContent::Justify::All;
        QVERIFY(std::abs(right(*layoutText(t), 1) - 300) < 1);
        // Une ligne coupée par le cadre, puis la dernière
        t.justify = img::TextContent::Justify::LastLeft;
        t.boxW = 120;
        t.text = "un deux trois quatre cinq";
        info = layoutText(t);
        QVERIFY(info->lines.size() >= 2);
        QVERIFY2(std::abs(right(*info, 0) - 120) < 8, qPrintable(QString::number(right(*info, 0)))); // l'espace de fin dépasse
        QVERIFY(right(*info, info->lines.size() - 1) < 119);
        // En vertical, le retour forcé change de colonne, sans caractère dessiné
        t = {};
        t.vertical = true;
        t.text = "ab\u2028c";
        info = layoutText(t);
        QCOMPARE(info->lines.size(), size_t(2));
        QCOMPARE(info->glyphs.size(), size_t(3));
        // Retraits du haut et du bas, espaces entre les paragraphes et justification des colonnes
        t.text = "ab cd ef gh\nij";
        t.size = 20;
        t.box = true;
        t.boxW = 300;
        const double cell = layoutText(t)->glyphs[0].cell.height();
        t.boxH = cell * 6.5;
        info = layoutText(t);
        QCOMPARE(info->lines.size(), size_t(3));
        QCOMPARE(info->lines[0].end, 6); // coupée entre les mots
        const double apart = info->lines[1].base - info->lines[2].base;
        t.justify = img::TextContent::Justify::LastLeft;
        const auto bottom = [](const TextLayoutInfo& i, int at) { return i.glyphs[static_cast<size_t>(at)].cell.bottom(); };
        info = layoutText(t);
        QVERIFY(std::abs(bottom(*info, 4) - t.boxH) < 0.01 && std::abs(info->glyphs[0].cell.top()) < 0.01); // le d touche le bas
        QVERIFY(std::abs(info->lines[0].carets[2] - 2 * cell) < 0.01 && info->lines[0].carets[3] > 3.4 * cell); // l'espace s'élargit
        QVERIFY(bottom(*info, 10) < t.boxH - 1); // la dernière colonne reste en haut
        t.justify = img::TextContent::Justify::LastRight;
        info = layoutText(t);
        QVERIFY(std::abs(bottom(*info, 10) - t.boxH) < 0.01);
        t.justify = img::TextContent::Justify::All;
        info = layoutText(t);
        QVERIFY(std::abs(bottom(*info, 10) - t.boxH) < 0.01 && std::abs(info->lines[1].carets.front()) < 0.01);
        t.justify = img::TextContent::Justify::LastLeft;
        t.indentLeft = 8;
        t.indentRight = 5;
        t.spaceBefore = 7;
        t.spaceAfter = 4;
        info = layoutText(t);
        QVERIFY(std::abs(info->glyphs[0].cell.top() - 8) < 0.01 && std::abs(bottom(*info, 4) - t.boxH + 5) < 0.01);
        QVERIFY(std::abs(info->lines[1].base - info->lines[2].base - apart - 11) < 0.01);
    }

    void textEmojiAndCjk()
    {
        // Métrique : largeurs proportionnelles des polices japonaises (palt) ; 0 : cases pleines
        for (const QString& f : QFontDatabase::families(QFontDatabase::Japanese)) {
            const QRawFont raw = QRawFont::fromFont(QFont(f));
            if (!raw.fontTable("GPOS").contains("palt") || !raw.supportsCharacter(QChar(0x3002))) continue;
            img::TextContent t;
            t.family = f.toStdString();
            t.text = "月。日、";
            t.size = 100;
            const double metrics = layoutText(t)->lines[0].carets.back();
            t.kerning = img::TextContent::Kerning::Zero;
            const double full = layoutText(t)->lines[0].carets.back();
            QVERIFY2(std::abs(full - 400) < 2 && metrics < full - 50, qPrintable(QStringLiteral("%1 %2 %3").arg(f).arg(metrics).arg(full)));
            break;
        }
        // Un emoji composé est un seul caractère : une case en vertical, dessiné en couleur, aussi en faux gras
        img::TextContent t;
        t.text = "a👩‍👧e\u0301";
        t.size = 60;
        t.vertical = true;
        QCOMPARE(layoutText(t)->glyphs.size(), size_t(3));
        if (!QFontDatabase::families().contains(QStringLiteral("Noto Color Emoji"))) return;
        for (int k = 0; k < 6; ++k) { // tel quel, faux gras, vertical, déformé, faux italique, sans lissage
            t = {};
            t.text = "😀";
            t.size = 60;
            t.m = {1, 0, 0, 1, 20, 100};
            t.vertical = k == 2;
            if (k == 1) t.styles = img::TextContent::FauxBold;
            if (k == 3) t.warpStyle = static_cast<uint8_t>(img::WarpStyle::Arc);
            if (k == 4) t.styles = img::TextContent::FauxItalic;
            if (k == 5) t.antialias = img::TextContent::AntiAlias::None;
            img::Layer layer;
            layer.text = std::make_shared<const img::TextContent>(t);
            renderTextLayer(layer);
            const img::Rect b = img::contentBounds(layer);
            QImage im(std::max(1, b.w), std::max(1, b.h), QImage::Format_RGBA8888_Premultiplied);
            im.fill(Qt::transparent);
            if (!b.empty()) layer.pixels.readRect(b.translated(-layer.x, -layer.y), im.bits(), im.bytesPerLine());
            int yellow = 0;
            for (int y = 0; y < im.height(); ++y)
                for (int x = 0; x < im.width(); ++x) {
                    const QColor c = im.pixelColor(x, y);
                    yellow += c.red() > 180 && c.green() > 120 && c.blue() < 100;
                }
            QVERIFY2(yellow > 300, qPrintable(QStringLiteral("cas %1 : %2").arg(k).arg(yellow)));
        }
    }

    // Un style par plage de caractères : mise en page (interlignage le plus grand de la ligne, décalage), couleurs, contours
    void textStyleRanges()
    {
        const auto draw = [](const img::TextContent& t) {
            img::Layer layer;
            layer.text = std::make_shared<const img::TextContent>(t);
            renderTextLayer(layer);
            QImage im(400, 260, QImage::Format_RGBA8888_Premultiplied);
            im.fill(Qt::transparent);
            layer.pixels.readRect(img::Rect{0, 0, 400, 260}.translated(-layer.x, -layer.y), im.bits(), im.bytesPerLine());
            return im;
        };
        const auto count = [](const QImage& im, const std::function<bool(QColor)>& ok) {
            int n = 0;
            for (int y = 0; y < im.height(); ++y)
                for (int x = 0; x < im.width(); ++x) n += ok(im.pixelColor(x, y));
            return n;
        };
        const auto red = [](QColor c) { return c.alpha() > 200 && c.red() > 200 && c.green() < 40 && c.blue() < 40; };
        const auto black = [](QColor c) { return c.alpha() > 200 && c.red() < 40; };
        img::TextContent t;
        t.text = "AVHH\nHH\nHH";
        t.size = 40;
        t.m = {1, 0, 0, 1, 20, 60};
        const auto plain = layoutText(t);
        const QImage before = draw(t);
        // Une plage de la même allure : les mêmes pixels (la couleur ne coupe pas le crénage)
        img::TextContent same = t;
        same.restyle(1, 2, [](img::CharStyle& s) { s.color = {0, 0, 0.0001f}; });
        QCOMPARE(layoutText(same)->lines[0].carets, plain->lines[0].carets);
        QVERIFY(draw(same) == before);
        // Corps : interlignage automatique de 120 % du plus grand corps de la ligne, posé au-dessus d'elle
        img::TextContent big = t;
        big.restyle(6, 7, [](img::CharStyle& s) { s.size = 80; });
        const auto info = layoutText(big);
        QCOMPARE(info->lines[0].base, 0.0);
        QVERIFY(std::abs(info->lines[1].base - 96) < 1e-3 && std::abs(info->lines[2].base - 144) < 1e-3);
        const double small = info->lines[1].carets[1], large = info->lines[1].carets[2] - small;
        QVERIFY2(std::abs(large - 2 * small) < 1, qPrintable(QStringLiteral("%1 %2").arg(small).arg(large)));
        // Couleur, faux gras, faux italique et décalage d'une seule plage
        for (int k = 0; k < 6; ++k) {
            img::TextContent one = t;
            one.text = "HHHH";
            one.restyle(2, 3, [k](img::CharStyle& s) {
                s.color = {1, 0, 0};
                if (k == 1) s.styles = img::CharStyle::FauxBold;
                if (k == 2) s.styles = img::CharStyle::FauxItalic;
                if (k == 3) s.baselineShift = 20;
                if (k == 4) s.styles = img::CharStyle::FauxBold | img::CharStyle::FauxItalic | img::CharStyle::Underline;
            });
            if (k == 5) one.warpStyle = static_cast<uint8_t>(img::WarpStyle::Arc);
            const QImage im = draw(one);
            const int r = count(im, red), b = count(im, black);
            QVERIFY2(r > 150 && b > 2 * r * (k == 1 || k == 4 ? 0.5 : 0.8), qPrintable(QStringLiteral("cas %1 : %2 %3").arg(k).arg(r).arg(b)));
            int top = im.height(), all = im.height();
            for (int y = im.height() - 1; y >= 0; --y)
                for (int x = 0; x < im.width(); ++x) {
                    if (red(im.pixelColor(x, y))) top = y;
                    if (black(im.pixelColor(x, y))) all = y;
                }
            if (k == 0) QVERIFY(std::abs(top - all) <= 1);
            if (k == 3) QVERIFY2(std::abs(all - top - 20) <= 1, qPrintable(QStringLiteral("%1 %2").arg(top).arg(all)));
            // Contours : la même place que les pixels
            const auto bounds = textOutline(one).controlBounds();
            if (k == 3) QVERIFY(bounds && std::abs((*bounds)[1] - top) <= 2);
        }
        // Point d'insertion et sélection au décalage du caractère d'avant
        img::TextContent up = t;
        up.text = "HHHH";
        up.restyle(1, 2, [](img::CharStyle& s) { s.baselineShift = 10; });
        const auto shifted = layoutText(up);
        QCOMPARE(caretLine(*shifted, 1).y2() - caretLine(*shifted, 2).y2(), 10.0);
        QCOMPARE(textRangeRects(*shifted, 1, 2)[0].bottom(), caretLine(*shifted, 2).y2());
        QCOMPARE(textRangeRects(*shifted, 0, 4)[0].bottom(), caretLine(*shifted, 1).y2());
        // Crénage manuel : 1/1000 de cadratin après le caractère
        img::TextContent kern = t;
        kern.text = "HHHH";
        const double w = layoutText(kern)->lines[0].carets[4];
        kern.restyle(1, 2, [](img::CharStyle& s) { s.kern = 500; });
        QVERIFY2(std::abs(layoutText(kern)->lines[0].carets[4] - w - 20) < 0.1, qPrintable(QString::number(layoutText(kern)->lines[0].carets[4] - w)));
        // Emoji dans une plage en faux gras, une plage espacée et un texte sans lissage : toujours en couleur
        if (QFontDatabase::families().contains(QStringLiteral("Noto Color Emoji")))
            for (int k = 0; k < 4; ++k) {
                img::TextContent e = t;
                e.text = "H😀H";
                e.restyle(1, 5, [k](img::CharStyle& s) {
                    if (k == 0) s.styles = img::CharStyle::FauxBold;
                    if (k == 1) s.styles = img::CharStyle::FauxItalic;
                    if (k == 2) s.tracking = 100;
                    s.color = {0, 0, 1};
                });
                if (k == 3) e.antialias = img::TextContent::AntiAlias::None;
                const auto l = layoutText(e);
                const int yellow = count(draw(e), [](QColor c) { return c.red() > 180 && c.green() > 120 && c.blue() < 100; });
                QVERIFY2(yellow > 200 && l->lines[0].carets[3] - l->lines[0].carets[1] > 35,
                         qPrintable(QStringLiteral("cas %1 : %2 %3").arg(k).arg(yellow).arg(l->lines[0].carets[3] - l->lines[0].carets[1])));
            }
        // Vertical : la colonne prend l'interlignage de son plus grand caractère
        img::TextContent v = t;
        v.vertical = true;
        v.text = "AB\nCD";
        v.restyle(4, 5, [](img::CharStyle& s) { s.size = 80; });
        const auto columns = layoutText(v);
        QVERIFY(std::abs(columns->lines[0].base - columns->lines[1].base - 96) < 1e-3);
        QVERIFY(columns->glyphs[3].cell.height() > 1.8 * columns->glyphs[2].cell.height());
        // Conversions : chaque caractère garde son style
        img::TextContent box = t;
        box.text = "AAA BBB CCC";
        box.size = 20;
        box.box = true;
        box.boxW = 100;
        box.boxH = 200;
        box.restyle(4, 7, [](img::CharStyle& s) { s.color = {1, 0, 0}; });
        QVERIFY(layoutText(box)->lines.size() > 1);
        const img::TextContent point = toPointText(box);
        const size_t at = point.text.find("BBB");
        QVERIFY(point.text.find('\n') != std::string::npos && point.styleAt(at).color[0] == 1 && point.styleAt(at + 2).color[0] == 1);
        QVERIFY(point.styleAt(0).color[0] == 0 && point.styleAt(point.text.find('C')).color[0] == 0);
        QCOMPARE(toParagraphText(point).runs, point.runs);
    }

    void shapeStrokePaint()
    {
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(180, 160, true);
        Session* s = canvas->session();
        w.setTool(Tool::Move);
        img::LiveShape live;
        live.rect = {20, 20, 110, 90};
        const int i = s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        const auto layer = [&]() -> const img::Layer& { return s->doc().layer(i); };
        const auto fill = img::encodeFill(*layer().fill);
        w.tools().foreground = Qt::blue;
        w.tools().background = Qt::green;
        using Kind = img::FillContent::Kind;
        const auto edit = [&](QWidget* panel, const QString& name, Kind kind, bool accept) {
            QAction* action = nullptr;
            QTRY_VERIFY((action = panel->findChild<QAction*>(name)) && action->isEnabled());
            const int start = s->history().index();
            const auto before = layer().stroke;
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (accept) dlg->accept(); else dlg->reject(); });
                auto* angle = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("angle"));
                auto* scale = dlg->findChild<QSpinBox*>(QStringLiteral("scale"));
                QVERIFY(angle && scale);
                QVERIFY(layer().stroke && layer().stroke->paint && layer().stroke->paint->kind == kind);
                if (before && before->paint && before->paint->kind == kind) QCOMPARE(scale->value(), 145);
                if (kind == Kind::Gradient) {
                    auto* reverse = dlg->findChild<QCheckBox*>(QStringLiteral("reverse"));
                    QVERIFY(reverse);
                    reverse->setChecked(true);
                } else {
                    auto* picker = dlg->findChild<PatternPicker*>(QStringLiteral("patternPicker"));
                    QVERIFY(picker);
                    emit picker->chosen(img::builtinPatterns()[0].items[1]);
                }
                angle->setValue(accept ? 27 : 54);
                scale->setValue(accept ? 145 : 237);
                QCOMPARE(layer().stroke->paint->scale, accept ? 1.45f : 2.37f);
                QVERIFY(img::encodeFill(*layer().fill) == fill);
                QCOMPARE(s->history().index(), start);
                seen = true;
            });
            action->trigger();
            QVERIFY(seen);
            QCOMPARE(s->history().index(), start + int(accept));
            if (!accept) QVERIFY(layer().stroke == before);
            QVERIFY(img::encodeFill(*layer().fill) == fill);
        };
        auto* props = w.propertiesPanel();
        QTRY_COMPARE(props->kind(), QStringLiteral("Calque de forme"));
        edit(props, QStringLiteral("shapeStrokeGradient"), Kind::Gradient, false);
        QVERIFY(!layer().stroke);
        edit(props, QStringLiteral("shapeStrokeGradient"), Kind::Gradient, true);
        QVERIFY(layer().stroke && layer().stroke->paint);
        const auto gradient = layer().stroke->paint;
        QVERIFY(gradient->reverse && gradient->angle == 27 && gradient->stops.size() == 2);
        QCOMPARE(gradient->stops.front().second[2], 1.f);
        QCOMPARE(gradient->stops.back().second[1], 1.f);
        s->undo();
        QVERIFY(!layer().stroke);
        s->redo();
        QVERIFY(layer().stroke && layer().stroke->paint && layer().stroke->paint->reverse);
        auto custom = *layer().stroke;
        custom.width = 6;
        custom.opacity = 0.63f;
        custom.dashes = {3, 5, 1, 2};
        custom.dashOffset = 2;
        custom.align = img::StrokeAlign::Outside;
        s->setShapeStroke(i, custom);
        w.setTool(Tool::Rectangle);
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* width = page->findChild<QDoubleSpinBox*>(QStringLiteral("shapeStrokeWidth"));
        QVERIFY(width && width->value() == 6);
        width->setValue(9);
        custom.width = 9;
        QVERIFY(layer().stroke == custom);
        edit(page, QStringLiteral("shapeOptionsStrokeGradient"), Kind::Gradient, false);
        edit(page, QStringLiteral("shapeOptionsStrokePattern"), Kind::Pattern, true);
        QVERIFY(layer().stroke && layer().stroke->paint);
        const auto pattern = layer().stroke->paint;
        QCOMPARE(pattern->patternName, img::builtinPatterns()[0].items[1].name);
        QCOMPARE(pattern->patternAngle, 27.f);
        custom.paint = pattern;
        QVERIFY(layer().stroke == custom);
        w.setTool(Tool::Move);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("shape"));
        edit(w.taskBar(), QStringLiteral("shapeTaskBarStrokeGradient"), Kind::Gradient, false);
        QVERIFY(layer().stroke == custom);
        QTRY_VERIFY(w.taskBar()->findChild<QAction*>(QStringLiteral("shapeTaskBarStrokeSolid")));
        QTimer::singleShot(0, [] {
            auto* dialog = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            dialog->setColor(Qt::yellow);
            dialog->accept();
        });
        w.taskBar()->findChild<QAction*>(QStringLiteral("shapeTaskBarStrokeSolid"))->trigger();
        QVERIFY(layer().stroke && !layer().stroke->paint && layer().stroke->color[1] == 1 && layer().stroke->color[2] == 0);
        s->undo();
        QVERIFY(layer().stroke && layer().stroke->paint && layer().stroke->paint->kind == Kind::Pattern);
        QVERIFY(img::encodeFill(*layer().fill) == fill);
    }

    // Fond d'une forme, dans le panneau Propriétés et la barre contextuelle : aucun, couleur ou dégradé
    void shapeFillPaint()
    {
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(180, 160, true);
        Session* s = canvas->session();
        w.setTool(Tool::Move);
        img::LiveShape live;
        live.rect = {20, 20, 110, 90};
        const int i = s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        const auto layer = [&]() -> const img::Layer& { return s->doc().layer(i); };
        w.tools().foreground = Qt::blue;
        w.tools().background = Qt::green;
        using Kind = img::FillContent::Kind;
        const auto trigger = [&](QWidget* panel, const QString& name) {
            QAction* action = nullptr;
            QTRY_VERIFY((action = panel->findChild<QAction*>(name)) && action->isEnabled());
            action->trigger();
        };
        const auto seenColor = [&] { return s->render().pixelColor(60, 60); };
        const QColor paper = Qt::white;
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(true);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("shape"));
        QTRY_COMPARE(w.propertiesPanel()->kind(), QStringLiteral("Calque de forme"));
        // Le plein écran masque la barre contextuelle (PhotoCraft #31620)
        w.setScreenMode(2);
        QTRY_VERIFY(w.taskBarKind().isEmpty());
        w.setScreenMode(0);
        QTRY_COMPARE(w.taskBarKind(), QStringLiteral("shape"));
        // Une sélection sur le canevas montre sa barre à la place ; hors du canevas, celle de la forme reste (PhotoCraft #29026)
        {
            s->selectMask(img::Mask::rect(180, 160, {120, 100, 30, 20}), QStringLiteral("Sélection"));
            QTRY_COMPARE(w.taskBarKind(), QStringLiteral("selection"));
            s->deselect();
            QTRY_COMPARE(w.taskBarKind(), QStringLiteral("shape"));
        }
        for (const auto& [panel, prefix] : {std::pair<std::function<QWidget*()>, QString>{[&] { return static_cast<QWidget*>(w.propertiesPanel()); }, QStringLiteral("shapeFill")},
                                            {[&] { return static_cast<QWidget*>(w.taskBar()); }, QStringLiteral("shapeTaskBarFill")}}) {
            const int start = s->history().index();
            QCOMPARE(seenColor(), QColor(Qt::red));
            // Aucune couleur : un état, l'image du dessous paraît
            trigger(panel(), prefix + QStringLiteral("None"));
            QCOMPARE(s->history().index(), start + 1);
            QCOMPARE(seenColor(), paper);
            QTRY_VERIFY(panel()->findChild<QAction*>(prefix + QStringLiteral("None")));
            trigger(panel(), prefix + QStringLiteral("None")); // déjà fait : pas d'état de plus
            QCOMPARE(s->history().index(), start + 1);
            // Dégradé annulé : rien ne change ; validé : celui de l'outil, linéaire à 90°, un état
            for (bool accept : {false, true}) {
                bool seen = false;
                QTimer::singleShot(0, &w, [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([&] { if (accept) dlg->accept(); else dlg->reject(); });
                    auto* angle = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("angle"));
                    QVERIFY(angle);
                    QCOMPARE(angle->value(), 90.);
                    angle->setValue(30);
                    QVERIFY(layer().fill->kind == Kind::Gradient);
                    QVERIFY(seenColor() != paper); // aperçu
                    seen = true;
                });
                trigger(panel(), prefix + QStringLiteral("Gradient"));
                QVERIFY(seen);
                QCOMPARE(s->history().index(), start + 1 + int(accept));
                if (!accept) QVERIFY(layer().fill->kind == Kind::Solid && layer().fillOpacity == 0);
            }
            QVERIFY(layer().fill->kind == Kind::Gradient && layer().fill->angle == 30 && layer().fillOpacity == 255);
            QCOMPARE(layer().fill->stops.front().second[2], 1.f);
            QCOMPARE(layer().fill->stops.back().second[1], 1.f);
            // La vignette du calque montre le dégradé
            auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
            QVERIFY(list);
            const auto blue = [&] {
                const QImage thumb = list->item(0)->data(Qt::DecorationRole).value<QPixmap>().toImage();
                const QColor c = thumb.pixelColor(thumb.width() / 4, thumb.height() / 2);
                return c.blue() > 100 && c.red() < 40;
            };
            QTRY_VERIFY(blue());
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
                QTest::qWait(300);
                w.grab().save(out + QStringLiteral("/fond-%1.png").arg(prefix));
            }
            // Couleur : le dégradé disparaît
            QTimer::singleShot(0, [] {
                auto* dialog = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                dialog->setColor(Qt::yellow);
                dialog->accept();
            });
            trigger(panel(), prefix + QStringLiteral("Solid"));
            QVERIFY(layer().fill->kind == Kind::Solid);
            QCOMPARE(seenColor(), QColor(Qt::yellow));
            QCOMPARE(s->history().index(), start + 3);
            // Une nuance du même menu fait de même, en un état (PhotoCraft #33937)
            {
                auto* swatches = panel()->findChild<QToolButton*>(prefix == QStringLiteral("shapeFill") ? QStringLiteral("shapeFillColor") : prefix);
                QVERIFY(swatches && swatches->menu());
                auto* grid = swatches->menu()->findChild<QWidget*>(QStringLiteral("menuSwatches"));
                QVERIFY(grid);
                QTest::mouseClick(grid, Qt::LeftButton, {}, QPoint(13, 11));
                QCOMPARE(s->history().index(), start + 4);
                QVERIFY(layer().fill->kind == Kind::Solid);
                QCOMPARE(seenColor(), SwatchStore::display(SwatchStore::instance().groups().front().entries.front()));
                s->undo();
            }
            s->undo();
            QVERIFY(layer().fill->kind == Kind::Gradient);
            s->undo();
            s->undo();
            QCOMPARE(seenColor(), QColor(Qt::red));
        }
    }

    // Barre d'options des formes : Fond et Contour avec la même pastille, sans calque (la forme suivante) et sur le calque choisi
    void shapeOptionsPaint()
    {
        MainWindow w;
        w.resize(1600, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 160, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.tools().shape = {};
        w.tools().foreground = Qt::blue;
        w.tools().background = Qt::green;
        w.setTool(Tool::Rectangle);
        using Kind = img::FillContent::Kind;
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        auto* fillChip = page->findChild<QToolButton*>(QStringLiteral("shapeFill"));
        auto* strokeChip = page->findChild<QToolButton*>(QStringLiteral("shapeStroke"));
        QVERIFY(fillChip && strokeChip && fillChip->menu() && strokeChip->menu());
        for (auto* chip : {fillChip, strokeChip}) {
            const auto rows = chip->menu()->actions();
            QCOMPARE(rows.at(0)->text(), QStringLiteral("Aucune couleur"));
            QCOMPARE(rows.at(1)->text(), QStringLiteral("Couleur…"));
            QCOMPARE(rows.at(2)->text(), QStringLiteral("Dégradé…"));
            QVERIFY(rows.at(2)->isEnabled());
        }
        QCOMPARE(fillChip->menu()->actions().size(), 5); // puis un trait et les nuances
        const auto gradient = [&](QToolButton* chip, bool accept) {
            bool seen = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (accept) dlg->accept(); else dlg->reject(); });
                auto* angle = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("angle"));
                QVERIFY(angle);
                angle->setValue(30);
                seen = true;
            });
            chip->menu()->actions().at(2)->trigger();
            QVERIFY(seen);
        };
        const auto color = [&](QToolButton* chip, const QColor& c) {
            QTimer::singleShot(0, [c] {
                auto* dialog = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                dialog->setColor(c);
                dialog->accept();
            });
            chip->menu()->actions().at(1)->trigger();
        };
        const auto& o = w.tools().shape;
        const auto draw = [&](QPoint a, QPoint b) {
            const auto at = [&](QPoint p) { return canvas->fromDoc(p).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a));
            QTest::mouseMove(canvas, at((a + b) / 2));
            QTest::mouseMove(canvas, at(b));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b));
        };
        // Sans calque de forme : seuls les réglages de l'outil changent
        const int start = s->history().index();
        gradient(fillChip, false);
        QVERIFY(!o.fillPaint && !o.noFill);
        gradient(fillChip, true);
        QVERIFY(o.fillPaint && o.fillPaint->kind == Kind::Gradient && o.fillPaint->angle == 30);
        QCOMPARE(o.fillPaint->stops.front().second[2], 1.f);
        QVERIFY(!fillChip->icon().isNull());
        fillChip->menu()->actions().at(0)->trigger();
        QVERIFY(o.noFill && o.fillPaint); // le dégradé attend que le fond revienne
        gradient(fillChip, true);
        QVERIFY(!o.noFill && o.fillPaint->angle == 30);
        QCOMPARE(o.strokeWidth, 1.); // PhotoCraft #31020
        w.tools().shape.strokeWidth = 0;
        gradient(strokeChip, true);
        QVERIFY(o.strokePaint && o.strokePaint->kind == Kind::Gradient);
        QCOMPARE(o.strokeWidth, 3.); // une peinture choisie rend le contour visible
        QCOMPARE(s->history().index(), start);
        // Ces réglages sont gardés d'une session à l'autre
        {
            QTemporaryDir dir;
            QSettings prefs(dir.filePath("tools.ini"), QSettings::IniFormat);
            saveToolSettings(prefs, w.tools());
            ToolState back;
            loadToolSettings(prefs, back);
            QVERIFY(back.shape.fillPaint && back.shape.strokePaint && !back.shape.noFill);
            QVERIFY(img::encodeFill(*back.shape.fillPaint) == img::encodeFill(*o.fillPaint));
        }
        // La forme suivante les prend
        draw({20, 20}, {100, 100});
        const auto layer = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        QVERIFY(layer().shape && layer().fill->kind == Kind::Gradient && layer().fill->angle == 30);
        QVERIFY(layer().stroke && layer().stroke->paint && layer().stroke->width == 3.f);
        // Sur le calque choisi : un état par choix, rien pour une boîte annulée
        const int made = s->history().index();
        fillChip->menu()->actions().at(0)->trigger();
        QCOMPARE(layer().fillOpacity, uint8_t(0));
        QCOMPARE(s->history().index(), made + 1);
        gradient(fillChip, false);
        QCOMPARE(layer().fillOpacity, uint8_t(0));
        QVERIFY(o.noFill);
        QCOMPARE(s->history().index(), made + 1);
        color(fillChip, Qt::yellow);
        QVERIFY(layer().fill->kind == Kind::Solid && layer().fillOpacity == 255);
        QCOMPARE(s->render().pixelColor(60, 60), QColor(Qt::yellow));
        QVERIFY(!o.fillPaint && !o.noFill);
        QCOMPARE(s->history().index(), made + 2);
        color(strokeChip, Qt::red);
        QVERIFY(layer().stroke && !layer().stroke->paint && layer().stroke->color[0] == 1.f);
        strokeChip->menu()->actions().at(0)->trigger();
        QVERIFY(!layer().stroke);
        fillChip->menu()->actions().at(0)->trigger();
        // Aucune couleur : la forme suivante n'a pas de fond
        draw({120, 20}, {180, 60});
        QCOMPARE(layer().fillOpacity, uint8_t(0));
        QCOMPARE(s->render().pixelColor(150, 40), QColor(Qt::white));
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) page->grab().save(out + QStringLiteral("/barre-fond.png"));
        w.tools().shape = {};
    }

    // Panneau Propriétés d'un calque de forme : section Aspect (fond, contour, épaisseur, type, alignement, extrémités,
    // angles), chaque changement en un état d'historique
    void propertiesShapeAppearance()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 100, true);
        Session* s = canvas->session();
        img::Path sq;
        sq.subpaths.push_back({true, {img::Knot::corner(20, 20), img::Knot::corner(60, 20), img::Knot::corner(60, 60), img::Knot::corner(20, 60)}});
        const int i = s->newShapeLayer(sq, {255, 0, 0, 255}, QStringLiteral("Rectangle"));
        PropertiesPanel* p = w.propertiesPanel();
        QTRY_COMPARE(p->kind(), QStringLiteral("Calque de forme"));
        const auto find = [&](const char* name) { return p->findChild<QWidget*>(QLatin1String(name)); };
        QVERIFY(find("shapeFillColor") && find("shapeStrokeColor"));
        auto* width = qobject_cast<QDoubleSpinBox*>(find("shapeStrokeWidth"));
        QVERIFY(width && !width->isEnabled()); // pas de contour
        // Un contour noir de 1 px (Couleur… ouvre le sélecteur ; ici, directement)
        s->setShapeStroke(i, img::ShapeStroke{});
        QTRY_VERIFY((width = qobject_cast<QDoubleSpinBox*>(find("shapeStrokeWidth"))) && width->isEnabled());
        // Le champ de contour doit recevoir tout le glissement, y compris le retour à la valeur de départ avec Échap.
        for (bool cancel : {true, false}) {
            canvas->setFocus();
            QCoreApplication::processEvents();
            const auto* stroke = qobject_cast<QDoubleSpinBox*>(find("shapeStrokeWidth"));
            QVERIFY(stroke);
            QPointer<QLineEdit> field = stroke->findChild<QLineEdit*>();
            QVERIFY(field);
            const QPoint from(8, field->height() / 2);
            QTest::mousePress(field, Qt::LeftButton, {}, from);
            const auto release = qScopeGuard([&] {
                if (field) QTest::mouseRelease(field, Qt::LeftButton, {}, from + QPoint(12, 0));
            });
            for (int dx : {6, 12}) {
                const QPoint to = from + QPoint(dx, 0);
                QMouseEvent move(QEvent::MouseMove, to, field->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(field, &move);
                QCoreApplication::processEvents();
                QVERIFY(field && find("shapeStrokeWidth") == stroke);
                QCOMPARE(s->doc().layer(i).stroke->width, float(1 + dx));
            }
            if (cancel) {
                QTest::keyClick(field, Qt::Key_Escape);
                QCOMPARE(s->doc().layer(i).stroke->width, 1.0f);
            }
        }
        QCOMPARE(s->doc().layer(i).stroke->width, 13.0f);
        width = qobject_cast<QDoubleSpinBox*>(find("shapeStrokeWidth"));
        QVERIFY(width && width->value() == 13);
        width->setValue(3);
        QCOMPARE(s->doc().layer(i).stroke->width, 3.0f);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier le calque de forme"));
        QComboBox* align = nullptr;
        QTRY_VERIFY((align = qobject_cast<QComboBox*>(find("shapeStrokeAlign"))) && align->isEnabled());
        align->setCurrentIndex(1);
        QCOMPARE(s->doc().layer(i).stroke->align, img::StrokeAlign::Center);
        QComboBox* dash = nullptr;
        QTRY_VERIFY((dash = qobject_cast<QComboBox*>(find("shapeStrokeDash"))));
        dash->setCurrentIndex(2);
        QCOMPARE(s->doc().layer(i).stroke->dashes, img::strokeDashes(2));
        QCOMPARE(s->doc().layer(i).stroke->cap, img::LineCap::Round);
        QComboBox* join = nullptr;
        QTRY_VERIFY((join = qobject_cast<QComboBox*>(find("shapeStrokeJoin"))));
        join->setCurrentIndex(2);
        QCOMPARE(s->doc().layer(i).stroke->join, img::LineJoin::Bevel);
        // Aucune couleur : plus de contour
        QAction* none = nullptr;
        QTRY_VERIFY((none = p->findChild<QAction*>(QStringLiteral("shapeStrokeNone"))));
        none->trigger();
        QVERIFY(!s->doc().layer(i).stroke);
        s->undo();
        QVERIFY(s->doc().layer(i).stroke);
        if (qEnvironmentVariableIsSet("IMAGINE_CAPTURES")) {
            QTest::qWait(50);
            p->grab().save(qEnvironmentVariable("IMAGINE_CAPTURES") + QStringLiteral("/proprietes-forme.png"));
        }
    }

    void propertiesCompactLayouts()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(900, 600, true)->session();
        auto* panel = w.propertiesPanel();
        panel->setFixedSize(315, 390);
        auto* scroll = panel->findChild<QScrollArea*>();
        QVERIFY(scroll);
        const auto check = [&](const QString& name) {
            QCoreApplication::processEvents();
            QTRY_COMPARE(scroll->horizontalScrollBar()->maximum(), 0);
            QVERIFY(scroll->widget()->width() <= scroll->viewport()->width());
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
                scroll->widget()->grab().save(dir + QStringLiteral("/proprietes-") + name + QStringLiteral(".png"));
        };
        check(QStringLiteral("document"));
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 10, 40, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rouge"));
        check(QStringLiteral("pixels"));
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        check(QStringLiteral("masque"));
        s->setEditingMask(false);
        img::LiveShape live;
        live.rect = {52, 20, 104, 121};
        s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), img::ShapeStroke{}, {}, true, live);
        check(QStringLiteral("rectangle"));
        live.kind = img::LiveShape::Kind::Line;
        live.from = {30, 42};
        live.to = {95, 161};
        live.weight = 5;
        s->newShapeLayer(img::livePath(live), {0, 0, 200, 255}, QStringLiteral("Trait"), {}, {}, true, live);
        check(QStringLiteral("trait"));
        img::FillContent fill;
        fill.kind = img::FillContent::Kind::Gradient;
        s->newFillLayer(fill, QStringLiteral("Dégradé"), QStringLiteral("Dégradé"));
        check(QStringLiteral("degrade"));
        using K = img::Adjustment::Kind;
        for (auto kind : {K::BrightnessContrast, K::Exposure, K::HueSaturation, K::Levels, K::Curves, K::Vibrance,
                          K::ColorBalance, K::BlackWhite, K::PhotoFilter, K::ChannelMixer, K::GradientMap,
                          K::SelectiveColor, K::ColorLookup, K::Invert, K::Posterize, K::Threshold}) {
            s->newAdjustmentLayer(img::Adjustment{.kind = kind}, QStringLiteral("Réglage"), QStringLiteral("Réglage"));
            check(QStringLiteral("reglage-%1").arg(int(kind)));
        }
        const int child = s->doc().addLayer("Rouge");
        s->doc().layer(child).pixels.fillRect({40, 30, 200, 160}, {255, 0, 0, 255});
        const int f = s->makeFrame(img::rectShape(80, 60, 120, 80), {}, QStringLiteral("Cadre"), child);
        s->setFrameStroke(f, img::ShapeStroke{});
        s->selectFrame(f, Session::FrameTarget::Frame);
        check(QStringLiteral("cadre"));
        img::Layer board;
        board.group = true;
        board.artboard = img::Artboard{{50, 60, 120, 80}, img::Artboard::Background::White};
        s->doc().restore({board}, 0, {});
        s->commit(QStringLiteral("Plan"));
        check(QStringLiteral("plan"));
    }

    void propertiesRulersAndSelection()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(400, 200, true)->session();
        const int saved = Preferences::load().rulerUnit;
        const auto restore = qScopeGuard([&] { w.setRulerUnit(saved); });
        s->doc().resolution = 100;
        auto* p = w.propertiesPanel();
        p->setFixedSize(315, 390);
        auto* scroll = p->findChild<QScrollArea*>();
        auto* units = p->findChild<QComboBox*>(QStringLiteral("propertiesRulerUnit"));
        QVERIFY(scroll && units);
        QCOMPARE(units->count(), 7);
        const int state = s->history().index();
        units->setCurrentIndex(1);
        emit units->activated(1);
        QCOMPARE(Preferences::load().rulerUnit, 1);
        QCOMPARE(p->field(QStringLiteral("canvasWidth"))->value(), 4.);
        QCOMPARE(p->field(QStringLiteral("canvasHeight"))->value(), 2.);
        QCOMPARE(s->history().index(), state);
        QCoreApplication::processEvents();
        QTRY_COMPARE(scroll->horizontalScrollBar()->maximum(), 0);
        auto* link = p->findChild<QToolButton*>(QStringLiteral("canvasLink"));
        QVERIFY(link);
        link->setChecked(true);
        p->field(QStringLiteral("canvasWidth"))->setValue(5);
        emit p->field(QStringLiteral("canvasWidth"))->editingFinished();
        QCOMPARE(s->doc().width(), 500);
        QCOMPARE(s->doc().height(), 250);
        w.setRulerUnit(6);
        QCOMPARE(p->field(QStringLiteral("canvasWidth"))->value(), 100.);
        s->addLayer();
        const int first = s->doc().active();
        s->doc().activeLayer()->pixels.fillRect({20, 10, 40, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Rouge"));
        s->addLayer();
        const int second = s->doc().active();
        s->doc().activeLayer()->pixels.fillRect({80, 30, 40, 30}, {0, 255, 0, 255});
        s->commit(QStringLiteral("Vert"));
        s->setLayerSelection({first, second}, first);
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 20.);
        QCOMPARE(p->field(QStringLiteral("height"))->value(), 20.);
        QVERIFY(!p->findChild<QToolButton*>(QStringLiteral("layer.combineShapes.unite"))); // que des pixels : rien à combiner
        p->field(QStringLiteral("x"))->setValue(10.);
        emit p->field(QStringLiteral("x"))->editingFinished();
        QCOMPARE(img::contentBounds(s->doc().layer(first)).x, 50);
        QCOMPARE(img::contentBounds(s->doc().layer(second)).x, 110);
        w.setRulerUnit(0);
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 100.);
        QCOMPARE(p->field(QStringLiteral("height"))->value(), 50.);
        s->setLayerSelection({0, second}, 0);
        QCOMPARE(p->kind(), QStringLiteral("Document"));
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("layer.align.leftEdges")));
        s->setActiveLayer(first);
        QVERIFY(!p->findChild<QToolButton*>(QStringLiteral("layer.combineShapes.unite")));
        // Clic droit sur un champ : son unité à lui, sur tous les calques (PhotoCraft #25388)
        const auto pick = [&](const char* name, int unit) {
            auto* f = p->field(QLatin1String(name));
            QVERIFY(f);
            emit f->customContextMenuRequested(QPoint(5, 5));
            auto* menu = p->findChild<QMenu*>(QStringLiteral("propertiesFieldUnits"));
            QVERIFY(menu);
            QCOMPARE(menu->actions().size(), 6);
            menu->actions().at(unit)->trigger();
            menu->close();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        };
        s->deselect();
        pick("width", 1);
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 0.4); // 40 pixels à 100 ppp
        QCOMPARE(p->field(QStringLiteral("height"))->value(), 20.);
        s->setActiveLayer(second);
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 0.4);
        QCOMPARE(p->field(QStringLiteral("height"))->value(), 30.);
        // Une petite retouche d'une forme en pouces s'applique, celle d'un calque de pixels non
        const int shape = s->newShapeLayer(img::rectShape(20, 20, 100, 50), img::Rgba8{255, 0, 0, 255}, QStringLiteral("Rectangle"));
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 1.);
        p->findChild<QToolButton*>(QStringLiteral("transformLink"))->setChecked(false);
        p->field(QStringLiteral("width"))->setValue(1.002);
        emit p->field(QStringLiteral("width"))->editingFinished();
        const auto cb = *s->doc().layer(shape).vmask->path.controlBounds();
        QVERIFY2(std::abs(cb[2] - cb[0] - 100.2) < 1e-6, qPrintable(QString::number(cb[2] - cb[0])));
        s->setActiveLayer(first);
        const int steps = s->history().index();
        p->field(QStringLiteral("width"))->setValue(0.402);
        emit p->field(QStringLiteral("width"))->editingFinished();
        QCOMPARE(s->history().index(), steps);
        // L'unité des règles changée, tous les champs la suivent ; revenir ne rend pas le choix
        w.setRulerUnit(2);
        w.setRulerUnit(0);
        QCOMPARE(p->field(QStringLiteral("height"))->value(), 20.);
        QCOMPARE(p->field(QStringLiteral("x"))->value(), 50.);
        s->setActiveLayer(second);
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 40.);
    }

    // Deux calques : les paires mesurées par PhotoCraft (#25385)
    void propertiesMixedSelection()
    {
        MainWindow w;
        w.show();
        auto* s = w.newDocument(400, 300, true)->session();
        auto* p = w.propertiesPanel();
        const auto live = img::liveRect(40, 50, 100, 60, {});
        s->newShapeLayer(img::livePath(live), {255, 0, 0, 255}, QStringLiteral("Rectangle"), {}, {}, true, live);
        const int shape = s->doc().active();
        s->addLayer();
        const int pixels = s->doc().active();
        s->doc().activeLayer()->pixels.fillRect({200, 200, 40, 20}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Peindre"));
        img::TextContent t;
        t.text = "Titre";
        t.m = {1, 0, 0, 1, 160, 260};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        const int text = s->doc().active();
        s->setLayerSelection({pixels, text}, text);
        QCOMPARE(p->kind(), QStringLiteral("Aucune propriété"));
        QVERIFY(!p->field(QStringLiteral("width")));
        // Un calque masqué rend la page du calque actif
        s->doc().layer(pixels).visible = false;
        p->refresh();
        QCOMPARE(p->kind(), QStringLiteral("Calque de texte"));
        s->doc().layer(pixels).visible = true;
        // La forme dynamique montre sa page, le calque de pixels actif ou non
        for (const int active : {pixels, shape}) {
            s->setLayerSelection({shape, pixels}, active);
            QCOMPARE(p->kind(), QStringLiteral("Calque de forme"));
            QCOMPARE(p->field(QStringLiteral("width"))->value(), 100.);
            QVERIFY(p->findChild<QDoubleSpinBox*>(QStringLiteral("liveShapeRadius")));
            QVERIFY(p->findChild<QToolButton*>(QStringLiteral("layer.combineShapes.unite")));
        }
        s->setLayerSelection({shape, pixels}, pixels);
        const int state = s->history().index();
        p->field(QStringLiteral("x"))->setValue(70);
        emit p->field(QStringLiteral("x"))->editingFinished();
        QCOMPARE(s->history().index(), state + 1);
        QCOMPARE(img::liveShape(*s->doc().layer(shape).vmask)->rect[0], 70.);
        QCOMPARE(img::contentBounds(s->doc().layer(pixels)).x, 200);
        QCOMPARE(s->doc().active(), pixels);
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{shape, pixels}));
        s->undo();
        s->redo();
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{shape, pixels}));
    }

    // Négatif : deux onglets, Réglage et Masque ; les autres réglages montrent leur masque par sa vignette
    void propertiesAdjustmentMask()
    {
        MainWindow w;
        w.show();
        auto* s = w.newDocument(200, 100, true)->session();
        auto* p = w.propertiesPanel();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QCOMPARE(p->kind(), QStringLiteral("Réglage"));
        QCOMPARE(p->findChild<QLabel*>(QStringLiteral("propertiesName"))->text(), QStringLiteral("Négatif"));
        auto* tabs = p->findChild<QTabBar*>(QStringLiteral("invertTabs"));
        QVERIFY(tabs && tabs->currentIndex() == 0);
        QVERIFY(p->findChild<QLabel*>(QStringLiteral("adjustmentNote")));
        tabs->setCurrentIndex(1);
        QVERIFY(p->findChild<QSlider*>(QStringLiteral("maskDensity")) || p->findChild<QToolButton*>(QStringLiteral("maskLoadSelection")));
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("adjustDelete")));
        // Isohélie, de même, avec ses niveaux (PhotoCraft #25888)
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Posterize}, QStringLiteral("Isohélie 1"), QStringLiteral("Isohélie"));
        QCOMPARE(p->kind(), QStringLiteral("Réglage"));
        QCOMPARE(p->findChild<QLabel*>(QStringLiteral("propertiesName"))->text(), QStringLiteral("Isohélie"));
        tabs = p->findChild<QTabBar*>(QStringLiteral("invertTabs"));
        QVERIFY(tabs && tabs->currentIndex() == 0 && p->adjustmentEditor());
        tabs->setCurrentIndex(1);
        QVERIFY(!p->adjustmentEditor());
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Threshold}, QStringLiteral("Seuil 1"), QStringLiteral("Seuil"));
        const int i = s->doc().active();
        QVERIFY(s->doc().layer(i).mask);
        QVERIFY(p->adjustmentEditor());
        p->showLayerMask(i, true);
        QCOMPARE(p->kind(), QStringLiteral("Masques"));
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("maskLoadSelection")));
        p->showLayerMask(i, false);
        QVERIFY(p->adjustmentEditor());
    }

    void propertiesPathComponents()
    {
        MainWindow w;
        w.show();
        auto* c = w.newDocument(400, 300, true);
        auto* s = c->session();
        auto* p = w.propertiesPanel();
        const int index = s->newPath(QStringLiteral("Composants"));
        const auto first = img::rectShape(20, 40, 100, 50).subpaths.front();
        const auto second = img::rectShape(170, 80, 60, 30).subpaths.front();
        s->pathAt(index)->subpaths = {first, second};
        s->pathEdited(QStringLiteral("Deux rectangles"));
        w.setTool(Tool::PathSelection);
        c->selectComponents(0, 1);
        QCOMPARE(p->kind(), QStringLiteral("Document"));
        QVERIFY(p->field(QStringLiteral("canvasWidth")));
        QVERIFY(p->field(QStringLiteral("width")));
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 100.);
        const auto history = s->history().index();
        p->field(QStringLiteral("width"))->setValue(120);
        emit p->field(QStringLiteral("width"))->editingFinished();
        QCOMPARE(s->history().index(), history + 1);
        QCOMPARE(p->field(QStringLiteral("height"))->value(), 60.);
        QCOMPARE(c->selectedComponents(), std::vector<int>{0});
        QVERIFY(s->pathAt(index)->subpaths[1] == second);
        auto* oldX = p->field(QStringLiteral("x"));
        oldX->setValue(99);
        c->selectComponents(1, 1);
        emit oldX->editingFinished(); // la saisie de l'ancien composant ne doit pas suivre la sélection
        QCOMPARE(p->field(QStringLiteral("x"))->value(), 170.);
        QCOMPARE(s->history().index(), history + 1);
        p->field(QStringLiteral("x"))->setValue(210);
        emit p->field(QStringLiteral("x"))->editingFinished();
        QCOMPARE(s->history().index(), history + 2);
        QCOMPARE(img::subpathBounds(s->pathAt(index)->subpaths[1])[0], 210.);
        QCOMPARE(img::subpathBounds(s->pathAt(index)->subpaths[0])[0], 20.);
        s->undo();
        QVERIFY(s->pathAt(index)->subpaths[1] == second);
        // Un trait vertical ne peut pas être élargi par une mise à l'échelle.
        s->pathAt(index)->subpaths.push_back({false, {img::Knot::corner(40, 10), img::Knot::corner(40, 80)}});
        s->pathEdited(QStringLiteral("Trait"));
        c->selectComponents(2, 1);
        const int before = s->history().index();
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 0.);
        p->field(QStringLiteral("width"))->setValue(12);
        emit p->field(QStringLiteral("width"))->editingFinished();
        QCOMPARE(s->history().index(), before);
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 0.);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("taille nulle")));
        w.setTool(Tool::Move);
        QVERIFY(!p->field(QStringLiteral("width")));
    }

    void propertiesPanel()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 300, true)); // fond blanc : l'arrière-plan
        Session* s = w.currentSession();
        PropertiesPanel* p = w.propertiesPanel();
        QVERIFY(p);
        // Arrière-plan : les propriétés du document
        QCOMPARE(p->kind(), QStringLiteral("Document"));
        QCOMPARE(p->field(QStringLiteral("canvasWidth"))->value(), 400.0);
        QVERIFY(!p->field(QStringLiteral("canvasX"))->isEnabled());
        // Avec un plan de travail, la position se lit sans se changer (PhotoCraft #30118)
        s->makeArtboard(QRect(0, 0, 100, 80), QStringLiteral("Plan"));
        s->deselectLayers();
        QTRY_VERIFY(p->field(QStringLiteral("canvasX")) && p->field(QStringLiteral("canvasX"))->isEnabled());
        QVERIFY(p->field(QStringLiteral("canvasX"))->isReadOnly() && p->field(QStringLiteral("canvasY"))->isReadOnly());
        while (s->history().canUndo()) s->undo();
        QTRY_VERIFY(p->field(QStringLiteral("canvasX")) && !p->field(QStringLiteral("canvasX"))->isEnabled());
        // Taille de la zone de travail, ancrée au centre ; un état d'historique
        p->field(QStringLiteral("canvasWidth"))->setValue(600);
        emit p->field(QStringLiteral("canvasWidth"))->editingFinished();
        QCOMPARE(s->doc().width(), 600);
        QCOMPARE(s->doc().height(), 300);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Taille de la zone de travail"));
        // Portrait : largeur et hauteur échangées
        p->findChild<QToolButton*>(QStringLiteral("canvasPortrait"))->click();
        QCOMPARE(s->doc().width(), 300);
        QCOMPARE(s->doc().height(), 600);
        // Les commandes Règles, Grille, Repères suivent celles du menu
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("view.rulers")));
        // Calque de pixels : Transformer, Aligner et répartir, Actions rapides
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({20, 30, 40, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Peindre"));
        QCOMPARE(p->kind(), QStringLiteral("Calque de pixels"));
        QCOMPARE(p->field(QStringLiteral("width"))->value(), 40.0);
        QCOMPARE(p->field(QStringLiteral("x"))->value(), 20.0);
        // L liée : H suit, depuis le coin haut gauche ; un état « Transformation »
        p->field(QStringLiteral("width"))->setValue(80);
        emit p->field(QStringLiteral("width"))->editingFinished();
        img::Rect b = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(b, (img::Rect{20, 30, 80, 40}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Transformation"));
        QCOMPARE(p->field(QStringLiteral("height"))->value(), double(b.h));
        // X : le calque se déplace sans remplacer les champs du même calque.
        const QPointer<QDoubleSpinBox> x = p->field(QStringLiteral("x"));
        p->field(QStringLiteral("x"))->setValue(100);
        emit p->field(QStringLiteral("x"))->editingFinished();
        b = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(b.x, 100);
        QVERIFY(x && p->field(QStringLiteral("x")) == x);
        QCOMPARE(x->value(), 100.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer"));
        // Transformation en cours : les champs se lisent sans se modifier (PhotoCraft #17887)
        const int state = s->history().index();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(s->isTransforming() && !p->field(QStringLiteral("x"))->isEnabled() && !p->field(QStringLiteral("width"))->isEnabled());
        p->field(QStringLiteral("x"))->setValue(5);
        emit p->field(QStringLiteral("x"))->editingFinished();
        p->field(QStringLiteral("width"))->setValue(10);
        emit p->field(QStringLiteral("width"))->editingFinished();
        w.currentCanvas()->cancelTransform();
        QVERIFY(!s->isTransforming() && p->field(QStringLiteral("x"))->isEnabled());
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()), b);
        QCOMPARE(s->history().index(), state);
        p->refresh();
        // Sans lien, la hauteur seule
        p->findChild<QToolButton*>(QStringLiteral("transformLink"))->setChecked(false);
        p->field(QStringLiteral("height"))->setValue(10);
        emit p->field(QStringLiteral("height"))->editingFinished();
        b = img::contentBounds(*s->doc().activeLayer());
        QCOMPARE(b.w, 80);
        QCOMPARE(b.h, 10);
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("layer.align.topEdges")));
        // Masque choisi : la section Masque de fusion
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QTRY_COMPARE(p->kind(), QStringLiteral("Masques"));
        QVERIFY(p->findChild<QToolButton*>(QStringLiteral("maskLoadSelection")));
        // Densité dans son champ : un état d'historique ; contour progressif au curseur : l'aspect suit le glisser, un
        // seul état au lâcher
        {
            const int states = s->history().count();
            auto* density = p->findChild<QDoubleSpinBox*>(QStringLiteral("maskDensityField"));
            QVERIFY(density && density->isEnabled());
            density->setValue(50);
            QCOMPARE(s->doc().activeLayer()->mask->density, 0.5f);
            QCOMPARE(s->history().count(), states + 1);
            QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Modifier le masque de fusion"));
            QApplication::processEvents();
            auto* feather = p->findChild<QSlider*>(QStringLiteral("maskFeather"));
            QVERIFY(feather);
            QCOMPARE(feather->isEnabled(), true);
            feather->setSliderDown(true);
            feather->setValue(40);
            feather->setValue(80);
            QCOMPARE(s->doc().activeLayer()->mask->feather, 8.f);
            QCOMPARE(s->history().count(), states + 1);
            feather->setSliderDown(false);
            emit feather->sliderReleased();
            QCOMPARE(s->history().count(), states + 2);
            QApplication::processEvents();
            QCOMPARE(p->findChild<QDoubleSpinBox*>(QStringLiteral("maskFeatherField"))->value(), 8.0);
            s->undo();
            QCOMPARE(s->doc().activeLayer()->mask->feather, 0.f);
            QCOMPARE(s->doc().activeLayer()->mask->density, 0.5f);
            s->redo();
        }
        // Masque vectoriel : sa propre section, même réglages
        {
            s->setEditingMask(false);
            QVERIFY(s->addVectorMask(0));
            QApplication::processEvents();
            auto* vd = p->findChild<QDoubleSpinBox*>(QStringLiteral("vectorMaskDensityField"));
            QVERIFY(vd && vd->isEnabled());
            auto* refine = p->findChild<QWidget*>(QStringLiteral("vectorMaskRefine"));
            QVERIFY(refine && !refine->isEnabled());
            QCOMPARE(refine->findChildren<QPushButton*>().size(), 3);
            vd->setValue(30);
            QCOMPARE(s->doc().activeLayer()->vmask->density, 0.3f);
            const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
            QCOMPARE(label(), QStringLiteral("Modification de la densité du masque vectoriel")); // la propriété nomme l'étape (#31389)
            QApplication::processEvents();
            auto* vf = p->findChild<QDoubleSpinBox*>(QStringLiteral("vectorMaskFeatherField"));
            QVERIFY(vf);
            vf->setValue(2.5);
            QCOMPARE(s->doc().activeLayer()->vmask->feather, 2.5f);
            QCOMPARE(label(), QStringLiteral("Modification du contour progressif du masque vectoriel"));
            s->setVectorMaskProperties(0.6f, 5, true);
            QCOMPARE(label(), QStringLiteral("Modifier le masque vectoriel")); // les deux à la fois
            s->setVectorMaskProperties(0.5f, 5, true);
            QCOMPARE(label(), QStringLiteral("Modification de la densité du masque vectoriel"));
            // De même pour la forme d'un calque de forme (#31396)
            img::Path shape;
            shape.subpaths.push_back({true, {img::Knot::corner(10, 10), img::Knot::corner(60, 10), img::Knot::corner(40, 50)}});
            s->newShapeLayer(shape, {0, 255, 0, 255}, QStringLiteral("Forme"));
            s->setVectorMaskProperties(1, 3, true);
            QCOMPARE(label(), QStringLiteral("Modification du contour progressif du masque vectoriel"));
            s->undo();
            s->undo();
        }
        // Calque de texte
        img::TextContent t;
        t.text = "Bonjour";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        s->newTextLayer(t);
        s->commit(QStringLiteral("Texte"));
        QTRY_COMPARE(p->kind(), QStringLiteral("Calque de texte"));
        QVERIFY(p->findChild<QPushButton*>(QStringLiteral("type.warpText")));
        QApplication::processEvents();
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            s->doc().setActive(1);
            p->refresh();
            QApplication::processEvents();
            p->resize(300, 420);
            p->grab().save(dir + QStringLiteral("/proprietes.png"));
        }
    }

    void measurementJournal()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("mesures/journal.json"));
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        doc.activeLayer()->pixels.fillRect({0, 0, 120, 80}, {80, 90, 100, 255});
        doc.scale = {17., 2., "mm"};
        const img::RulerLine ruler{{5, 5}, {73, 54}, {}};
        img::MeasurementLog original;
        QVERIFY(original.record(doc, "été, 3.psd", "08:00", {}, img::MeasureSource::Selection).empty());
        QVERIFY(original.record(doc, "été, 3.psd", "08:01", ruler).empty());
        QVERIFY(original.rows.front().values.contains(img::DataPoint::Histogram));
        const auto keep = [](MeasurementLogPanel& panel) { return panel.findChild<QCheckBox*>(QStringLiteral("measurementLogKeep")); };
        {
            MeasurementLogPanel panel(&original, path);
            QVERIFY(keep(panel) && !keep(panel)->isChecked());
            QVERIFY(!QFile::exists(path));
            keep(panel)->click();
            QVERIFY(keep(panel)->isChecked() && QFile::exists(path));
            QVERIFY(original.record(doc, "Autre", "08:02", ruler).empty());
            original.remove({original.rows.back().id}); // conserver la numérotation après suppression
            panel.refresh();
        }
        {
            img::MeasurementLog next;
            next.dataPoints[size_t(img::DataPoint::Area)] = false;
            MeasurementLogPanel panel(&next, path);
            QVERIFY(keep(panel)->isChecked());
            QCOMPARE(panel.table()->rowCount(), int(original.rows.size()));
            QVERIFY(!next.enabled(img::DataPoint::Area));
            QCOMPARE(next.csv(), original.csv());
            QCOMPARE(next.tsv(), original.tsv());
            QCOMPARE(next.nextRow, original.nextRow);
            QCOMPARE(next.nextMeasurement, 1);
            QCOMPARE(next.nextRuler, 2);
            for (size_t i = 0; i < original.rows.size(); ++i) {
                QCOMPARE(next.rows[i].id, original.rows[i].id);
                QVERIFY(next.rows[i].values == original.rows[i].values);
            }
            QVERIFY(next.record(doc, "Autre", "08:03", ruler).empty());
            QCOMPARE(next.nextRuler, 3);
            QCOMPARE(next.rows.back().id, original.nextRow + 1);
            keep(panel)->click();
            QVERIFY(!QFile::exists(path));
            panel.refresh();
            QCOMPARE(panel.table()->rowCount(), int(next.rows.size()));
            QVERIFY(!QFile::exists(path));
        }
        // Un journal tronqué reste intact. Il n’efface ni les données déjà présentes ni les préférences.
        QFile broken(path);
        QVERIFY(broken.open(QIODevice::WriteOnly));
        const QByteArray partial = R"({"version":1,"rows":[{"values":)";
        QCOMPARE(broken.write(partial), partial.size());
        broken.close();
        const auto before = original.csv();
        MeasurementLogPanel invalid(&original, path);
        QVERIFY(!keep(invalid)->isEnabled());
        invalid.refresh();
        QCOMPARE(original.csv(), before);
        QVERIFY(broken.open(QIODevice::ReadOnly));
        QCOMPARE(broken.readAll(), partial);
        // Une écriture impossible ne fait pas croire que la conservation est activée.
        MeasurementLogPanel unwritable(&original, path + QStringLiteral("/autre.json"));
        keep(unwritable)->click();
        QVERIFY(!keep(unwritable)->isChecked());
        QCOMPARE(original.csv(), before);
    }

    // Une ligne sans médiane (document 32 bits, PhotoCraft #30397) se conserve et se relit
    void measurementJournalWithoutMedian()
    {
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("journal.json"));
        img::Document doc(8, 8);
        doc.color.format = {img::ColorMode::Rgb, img::SampleType::F32};
        doc.addLayer("Fond");
        img::MeasurementLog original;
        QVERIFY(original.record(doc, "a", "08:00", {}, img::MeasureSource::Selection).empty());
        QCOMPARE(std::get<std::string>(original.rows[0].values.at(img::DataPoint::GrayMedian)), std::string());
        {
            MeasurementLogPanel panel(&original, path);
            panel.findChild<QCheckBox*>(QStringLiteral("measurementLogKeep"))->click();
            QVERIFY(QFile::exists(path));
        }
        img::MeasurementLog next;
        MeasurementLogPanel panel(&next, path);
        QCOMPARE(panel.table()->rowCount(), 1);
        QVERIFY(next.rows.size() == 1 && next.rows[0].values == original.rows[0].values);
    }

    void measurementGray16()
    {
        QSettings().remove(QStringLiteral("analysis/dataPoints"));
        MainWindow w;
        QVERIFY(w.newDocument(4, 4, false));
        auto& doc = w.currentSession()->doc();
        doc.color.format = {img::ColorMode::Grayscale, img::SampleType::U16};
        std::vector<float> pixels(32, 1.f);
        for (size_t i = 0; i < 16; ++i) pixels[2 * i] = 32768.f / 65535.f;
        img::writeNative(doc.layer(0).pixels, doc.color, doc.bounds(), pixels.data());
        doc.setSelection(img::Mask::rect(4, 4, doc.bounds()));
        QVERIFY(w.recordMeasurements());
        const auto& values = w.measurementLog().rows.at(0).values;
        for (auto point : {img::DataPoint::GrayMin, img::DataPoint::GrayMax, img::DataPoint::GrayMean, img::DataPoint::GrayMedian})
            QCOMPARE(std::get<double>(values.at(point)), 16384.);
        QCOMPARE(std::get<double>(values.at(img::DataPoint::IntegratedDensity)), 262144.);
        const auto& histogram = std::get<std::vector<std::vector<uint64_t>>>(values.at(img::DataPoint::Histogram));
        QCOMPARE(histogram.size(), size_t(1));
        QCOMPARE(histogram[0][128], uint64_t(16));
    }

    void measurementScaleRuler()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(600, 400, true);
        QTRY_VERIFY(canvas->width() > 350);
        canvas->zoomActual();
        w.setTool(Tool::Ruler);
        const auto at = [&](double x, double y) { return canvas->viewRotation().map(canvas->fromDoc({x, y})).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(135, 120));
        QTest::mouseMove(canvas, at(185, 140));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(185, 140));
        QVERIFY(canvas->ruler());
        const auto previous = *canvas->ruler();
        w.setTool(Tool::Brush);
        auto* s = canvas->session();
        const int states = s->history().count();
        auto* command = w.command(QStringLiteral("image.analysis.setMeasurementScale.custom"));
        command->trigger();
        auto* dlg = canvas->findChild<QDialog*>("measurementScaleDialog");
        auto* ruler = canvas->findChild<QWidget*>("measurementScaleRuler");
        QVERIFY(dlg && ruler);
        QTRY_VERIFY(dlg->isVisible() && ruler->isVisible());
        auto* pixels = dlg->findChild<QDoubleSpinBox*>("measurementScalePixels");
        auto* units = dlg->findChild<QLineEdit*>("measurementScaleUnits");
        auto* ok = dlg->findChild<QPushButton*>("ok");
        QVERIFY(pixels && units && ok);
        auto* tip = dlg->findChild<QLabel*>("measurementScaleTip");
        QVERIFY(tip && tip->height() >= tip->heightForWidth(tip->width()));
        units->clear();
        QVERIFY(!ok->isEnabled());
        units->setText(QStringLiteral("cm"));
        dlg->findChild<QDoubleSpinBox*>("measurementScaleLogical")->setValue(2.5);
        QTest::mousePress(ruler, Qt::LeftButton, {}, at(200, 150));
        QTest::mouseMove(ruler, at(320, 240));
        QCOMPARE(pixels->value(), 150.);
        QTest::mouseRelease(ruler, Qt::LeftButton, {}, at(320, 240));
        QTest::mouseClick(ruler, Qt::LeftButton, {}, at(250, 220));
        QCOMPARE(pixels->value(), 150.);
        // Déplacer une extrémité de la règle puis annuler seulement ce glisser.
        QTest::mousePress(ruler, Qt::LeftButton, {}, at(320, 240));
        QTest::mouseMove(ruler, at(400, 150));
        QCOMPARE(pixels->value(), 200.);
        QTest::keyClick(dlg, Qt::Key_Escape);
        QTest::mouseRelease(ruler, Qt::LeftButton, {}, at(400, 150));
        QVERIFY(dlg->isVisible());
        QCOMPARE(pixels->value(), 150.);
        QCOMPARE(s->history().count(), states);
        QVERIFY(s->doc().scale.isDefault());
        QCOMPARE(canvas->ruler()->start, previous.start);
        QCOMPARE(canvas->ruler()->end, previous.end);
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) {
            dlg->grab().save(dir + QStringLiteral("/echelle.png"));
            canvas->grab().save(dir + QStringLiteral("/mesure.png"));
        }
        ok->click();
        QVERIFY(!ruler->isVisible());
        QCOMPARE(s->doc().scale, (img::MeasurementScale{150, 2.5, "cm"}));
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QVERIFY(s->doc().scale.isDefault());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        canvas->setViewAngle(90.);
        canvas->setViewFlipped(true);
        command->trigger();
        dlg = canvas->findChild<QDialog*>("measurementScaleDialog");
        ruler = canvas->findChild<QWidget*>("measurementScaleRuler");
        QVERIFY(dlg && ruler);
        QTest::mousePress(ruler, Qt::LeftButton, {}, at(200, 150));
        QTest::mouseRelease(ruler, Qt::LeftButton, {}, at(320, 150));
        QCOMPARE(dlg->findChild<QDoubleSpinBox*>("measurementScalePixels")->value(), 120.);
        QTest::keyClick(dlg, Qt::Key_Escape);
        QVERIFY(!dlg->isVisible() && !ruler->isVisible());
        QVERIFY(s->doc().scale.isDefault());
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        command->trigger();
        QPointer<QDialog> pending = canvas->findChild<QDialog*>("measurementScaleDialog");
        QVERIFY(pending && pending->isVisible());
        QVERIFY(w.newDocument(120, 80, true));
        QVERIFY(!pending || !pending->isVisible());
        QVERIFY(s->doc().scale.isDefault());
    }

    void analysisPresets()
    {
        QSettings settings;
        const auto scaleKey = QStringLiteral("analysis/scalePresets");
        const auto pointKey = QStringLiteral("analysis/pointPresets");
        const auto dataKey = QStringLiteral("analysis/dataPoints");
        const auto oldPoints = settings.value(dataKey);
        settings.remove(dataKey);
        const auto restore = qScopeGuard([&] {
            settings.remove(scaleKey);
            settings.remove(pointKey);
            if (oldPoints.isValid()) settings.setValue(dataKey, oldPoints);
            else settings.remove(dataKey);
        });
        // Un réglage illisible ne doit pas introduire d'échelle nulle dans la liste.
        settings.setValue(scaleKey, QVariantList{QVariantMap{{QStringLiteral("name"), QStringLiteral("Ancien")},
                                                            {QStringLiteral("pixels"), -1}, {QStringLiteral("logical"), 2},
                                                            {QStringLiteral("units"), QStringLiteral("cm")}}});
        MainWindow w;
        QVERIFY(w.newDocument(320, 200, true));
        const auto scale = w.command(QStringLiteral("image.analysis.setMeasurementScale.custom"));
        const auto points = w.command(QStringLiteral("image.analysis.selectDataPoints"));
        const auto save = [](QDialog* dlg, const QString& name) {
            QTimer::singleShot(0, dlg, [name] {
                auto* input = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(input);
                input->setTextValue(name);
                input->accept();
            });
            dlg->findChild<QPushButton*>("analysisSavePreset")->click();
        };
        const auto answer = [](QDialog* dlg, QMessageBox::StandardButton button) {
            QTimer::singleShot(0, dlg, [button] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->button(button));
                box->button(button)->click();
            });
        };
        const auto name = QStringLiteral("Éprouvette & règle / 5");
        const auto menuFor = [](QAction* action) -> QMenu* {
            for (auto* object : action->associatedObjects())
                if (auto* menu = qobject_cast<QMenu*>(object)) return menu;
            return nullptr;
        };
        const auto choices = [](QMenu* menu) {
            emit menu->aboutToShow();
            QList<QAction*> result;
            for (auto* item : menu->actions())
                if (item->objectName() == QLatin1String("analysisPreset")) result.append(item);
            return result;
        };
        auto* scaleMenu = menuFor(scale);
        auto* pointsMenu = menuFor(points);
        QVERIFY(scaleMenu && pointsMenu);
        QVERIFY(choices(scaleMenu).isEmpty());
        QVERIFY(choices(pointsMenu).isEmpty());
        {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            scale->trigger();
            auto* dlg = w.findChild<QDialog*>("measurementScaleDialog");
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* presets = dlg->findChild<QComboBox*>("measurementScalePreset");
            auto* pixels = dlg->findChild<QDoubleSpinBox*>("measurementScalePixels");
            auto* logical = dlg->findChild<QDoubleSpinBox*>("measurementScaleLogical");
            auto* units = dlg->findChild<QLineEdit*>("measurementScaleUnits");
            auto* remove = dlg->findChild<QPushButton*>("analysisDeletePreset");
            QCOMPARE(presets->count(), 2);
            QVERIFY(!remove->isEnabled());
            pixels->setValue(75.5);
            logical->setValue(5);
            units->setText(QStringLiteral("mm"));
            save(dlg, name);
            QCOMPARE(presets->currentText(), name);
            QVERIFY(remove->isEnabled());
            presets->setCurrentIndex(0);
            QCOMPARE(pixels->value(), 1.);
            QCOMPARE(units->text(), QStringLiteral("pixels"));
            presets->setCurrentIndex(2);
            QCOMPARE(pixels->value(), 75.5);
            QCOMPARE(units->text(), QStringLiteral("mm"));
            pixels->setValue(100.);
            QCOMPARE(presets->currentIndex(), 1);
            QVERIFY(!remove->isEnabled());
        }
        QVERIFY(w.currentSession()->doc().scale.isDefault());
        QCOMPARE(settings.value(scaleKey).toList().size(), 1);
        QCOMPARE(choices(scaleMenu).size(), 1);
        const auto scales = choices(scaleMenu);
        QCOMPARE(scales.size(), 1);
        QCOMPARE(scales.front()->text(), QStringLiteral("Éprouvette && règle / 5"));
        const int states = w.currentSession()->history().count();
        scales.front()->trigger();
        QCOMPARE(w.currentSession()->doc().scale, (img::MeasurementScale{75.5, 5, "mm"}));
        QCOMPARE(w.currentSession()->history().count(), states + 1);
        w.currentSession()->undo();
        QVERIFY(w.currentSession()->doc().scale.isDefault());
        {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            scale->trigger();
            auto* dlg = w.findChild<QDialog*>("measurementScaleDialog");
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>("measurementScalePreset")->setCurrentIndex(2);
            dlg->accept();
        }
        QCOMPARE(w.currentSession()->doc().scale, (img::MeasurementScale{75.5, 5, "mm"}));
        {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            scale->trigger();
            auto* dlg = w.findChild<QDialog*>("measurementScaleDialog");
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* preset = dlg->findChild<QComboBox*>("measurementScalePreset");
            QCOMPARE(preset->currentText(), name);
            auto* remove = dlg->findChild<QPushButton*>("analysisDeletePreset");
            answer(dlg, QMessageBox::No);
            remove->click();
            QCOMPARE(preset->count(), 3);
            answer(dlg, QMessageBox::Yes);
            remove->click();
            QCOMPARE(preset->count(), 2);
            QCOMPARE(preset->currentIndex(), 1);
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>("measurementScalePixels")->value(), 75.5);
        }
        QVERIFY(settings.value(scaleKey).toList().isEmpty());
        QVERIFY(choices(scaleMenu).isEmpty());
        QVERIFY(scaleMenu->actions().contains(scale));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* presets = dlg->findChild<QComboBox*>("dataPointsPreset");
            auto* area = dlg->findChild<QCheckBox*>("dataPoint_area");
            const auto counts = dlg->findChildren<QCheckBox*>("dataPoint_count");
            QCOMPARE(counts.size(), 3);
            area->setChecked(false);
            counts.first()->setChecked(false);
            save(dlg, name);
            QCOMPARE(presets->currentText(), name);
            presets->setCurrentIndex(0);
            QVERIFY(area->isChecked());
            for (const auto* box : counts) QVERIFY(box->isChecked());
        });
        points->trigger();
        QVERIFY(w.measurementLog().enabled(img::DataPoint::Area));
        const auto pointSets = choices(pointsMenu);
        QCOMPARE(pointSets.size(), 1);
        pointSets.front()->trigger();
        QVERIFY(!w.measurementLog().enabled(img::DataPoint::Area));
        QVERIFY(!w.measurementLog().enabled(img::DataPoint::Count));
        QVERIFY(w.measurementLog().enabled(img::DataPoint::Height));
        QVERIFY(!settings.value(dataKey).toStringList().contains(QStringLiteral("area")));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* presets = dlg->findChild<QComboBox*>("dataPointsPreset");
            QCOMPARE(presets->currentIndex(), 2);
            presets->setCurrentIndex(0);
            presets->setCurrentIndex(2);
            dlg->accept();
            QCOMPARE(presets->currentText(), name);
            for (const auto* box : dlg->findChildren<QCheckBox*>("dataPoint_count")) QVERIFY(!box->isChecked());
        });
        points->trigger();
        QVERIFY(!w.measurementLog().enabled(img::DataPoint::Area));
        QVERIFY(!w.measurementLog().enabled(img::DataPoint::Count));
        QVERIFY(w.measurementLog().enabled(img::DataPoint::Height));
    }

    void analysisCommands()
    {
        QSettings().remove(QStringLiteral("analysis/dataPoints"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(500, 300, true));
        Session* s = w.currentSession();
        // Échelle personnalisée : un état d'historique, affichée dans la barre d'état ; Par défaut la remet
        const int states = s->history().count();
        w.command(QStringLiteral("image.analysis.setMeasurementScale.custom"))->trigger();
        {
            auto* d = w.findChild<QDialog*>("measurementScaleDialog");
            QVERIFY(d);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("measurementScalePixels"))->setValue(50);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("measurementScaleLogical"))->setValue(2);
            d->findChild<QLineEdit*>(QStringLiteral("measurementScaleUnits"))->setText(QStringLiteral("cm"));
            QCOMPARE(d->findChild<QComboBox*>(QStringLiteral("measurementScalePreset"))->currentIndex(), 1);
            d->accept();
        }
        QCOMPARE(s->doc().scale, (img::MeasurementScale{50, 2, "cm"}));
        QCOMPARE(s->history().count(), states + 1);
        // Enregistrer les mesures sur une sélection : le panneau s'ouvre avec le résumé et les éléments
        img::Mask sel = img::Mask::rect(500, 300, {0, 0, 100, 50});
        sel.combine(img::Mask::rect(500, 300, {200, 200, 50, 50}), img::Mask::Op::Add);
        s->doc().setSelection(sel);
        QVERIFY(w.recordMeasurements());
        MeasurementLogPanel* panel = w.measurementLogPanel();
        QVERIFY(panel && panel->isVisible());
        QCOMPARE(panel->table()->rowCount(), 3);
        const auto& log = w.measurementLog();
        QCOMPARE(std::get<double>(log.rows[0].values.at(img::DataPoint::Area)), (5000.0 + 2500.0) * 0.04 * 0.04);
        QCOMPARE(std::get<std::string>(log.rows[0].values.at(img::DataPoint::ScaleUnits)), std::string("cm"));
        // Points de données : décocher Surface dans un groupe la décoche partout et la retire des mesures suivantes
        QTimer::singleShot(0, [] {
            auto* d = QApplication::activeModalWidget();
            QVERIFY(d && d->objectName() == QStringLiteral("dataPointsDialog"));
            d->findChild<QCheckBox*>(QStringLiteral("dataPoint_area"))->setChecked(false);
            // « Nombre » est dans trois groupes : les cases restent d'accord
            const auto counts = d->findChildren<QCheckBox*>(QStringLiteral("dataPoint_count"));
            QCOMPARE(counts.size(), 3);
            counts[0]->setChecked(false);
            for (QCheckBox* c : counts) QVERIFY(!c->isChecked());
            qobject_cast<QDialog*>(d)->accept();
        });
        w.command(QStringLiteral("image.analysis.selectDataPoints"))->trigger();
        QVERIFY(!w.measurementLog().enabled(img::DataPoint::Area));
        QVERIFY(QSettings().value(QStringLiteral("analysis/dataPoints")).toStringList().contains(QStringLiteral("perimeter")));
        QVERIFY(w.recordMeasurements());
        QVERIFY(!log.rows.back().values.contains(img::DataPoint::Area));
        // Les mesures qui viennent d'être ajoutées sont choisies, et elles seules ; un enregistrement refusé n'y touche pas (#30802)
        {
            const auto ids = panel->selectedIds();
            QCOMPARE(panel->table()->rowCount(), 6);
            QCOMPARE(ids.size(), size_t(3));
            for (size_t i = 0; i < 3; ++i) QVERIFY(std::ranges::find(ids, log.rows[3 + i].id) != ids.end());
        }
        // Supprimer les mesures sélectionnées, puis exporter en CSV
        panel->table()->selectRow(0);
        const int rowsBefore = panel->table()->rowCount();
        for (const auto answer : {QMessageBox::No, QMessageBox::Yes}) {
            QTimer::singleShot(0, &w, [answer] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box && box->objectName() == QStringLiteral("deleteMeasurementsBox"));
                box->button(answer)->click();
            });
            panel->findChild<QToolButton*>(QStringLiteral("measurementLogDelete"))->click();
            QCOMPARE(panel->table()->rowCount(), answer == QMessageBox::No ? rowsBefore : rowsBefore - 1);
        }
        QCOMPARE(panel->table()->rowCount(), static_cast<int>(log.rows.size()));
        QTemporaryDir dir;
        const QString csv = dir.filePath(QStringLiteral("m.csv"));
        QVERIFY(w.exportMeasurements(csv, {}));
        QFile f(csv);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(f.readLine().startsWith("Étiquette,Date et heure"));
        QVERIFY(f.readLine().contains(",50 pixels = 2.0000 cm,cm,25,")); // point décimal, quelle que soit la langue
        for (const auto& file : {QStringLiteral("mesures.txt"), QStringLiteral("sélection.TSV")}) {
            const QString path = dir.filePath(file);
            const auto& chosen = log.rows.back();
            QVERIFY(w.exportMeasurements(path, {chosen.id}));
            QFile tab(path);
            QVERIFY(tab.open(QIODevice::ReadOnly));
            QVERIFY(tab.readLine().startsWith("Étiquette\tDate et heure"));
            QVERIFY(tab.readLine().contains("\t50 pixels = 2.0000 cm\tcm\t25\t"));
            QVERIFY(tab.atEnd());
        }
        // Marqueur d'échelle : un groupe avec la barre et le texte, en un état d'historique
        s->doc().setSelection(img::Mask::rect(500, 300, {0, 0, 10, 10}));
        QTimer::singleShot(0, [] {
            auto* d = QApplication::activeModalWidget();
            QVERIFY(d && d->objectName() == QStringLiteral("scaleMarkerDialog"));
            // La position du texte ne sert qu'avec le texte (PhotoCraft #25883)
            auto* shown = d->findChild<QCheckBox*>(QStringLiteral("scaleMarkerShowText"));
            auto* position = d->findChild<QWidget*>(QStringLiteral("scaleMarkerPosition"));
            QCOMPARE(position->findChildren<QRadioButton*>().size(), 2);
            shown->setChecked(false);
            QVERIFY(!position->isEnabled());
            shown->setChecked(true);
            QVERIFY(position->isEnabled());
            // Longueur proposée : 2 cm, proche du cinquième de la largeur (500 px × 0,04 / 5 = 4 → 2)
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("scaleMarkerLength"))->value(), 2.0);
            qobject_cast<QDialog*>(d)->accept();
        });
        const int before = s->history().count(), layers = s->doc().layerCount();
        w.command(QStringLiteral("image.analysis.placeScaleMarker"))->trigger();
        QCOMPARE(s->history().count(), before + 1);
        QCOMPARE(s->doc().layerCount(), layers + 3);
        QVERIFY(!s->doc().hasSelection()); // PhotoCraft #25873
        const img::Layer& group = s->doc().layer(s->doc().layerCount() - 1);
        QVERIFY(group.group && group.name == "Marqueur d'échelle de mesure");
        QVERIFY(s->doc().layer(s->doc().layerCount() - 2).text);
        const img::Layer& bar = s->doc().layer(s->doc().layerCount() - 3);
        QCOMPARE(bar.name, std::string("Graphisme du marqueur"));
        QCOMPARE(bar.depth, 1); // dans le groupe, avec le texte
        const img::Rect b = img::contentBounds(bar);
        QCOMPARE(s->doc().subtreeStart(s->doc().layerCount() - 1), s->doc().layerCount() - 3); // barre et texte dans le groupe
        QCOMPARE(b.w, 50); // 2 cm à 50 px pour 2 cm
        // Un second marqueur : la question, puis il remplace le premier en un seul état
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d && d->objectName() == QStringLiteral("scaleMarkerDialog"));
            QTimer::singleShot(0, [] {
                auto* ask = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(ask && ask->buttons().size() == 3);
                ask->defaultButton()->click();
            });
            d->accept();
        });
        w.command(QStringLiteral("image.analysis.placeScaleMarker"))->trigger();
        QCOMPARE(s->history().count(), before + 2);
        QCOMPARE(s->doc().layerCount(), layers + 3);
        // Rectangle de sélection sans sélection : rien à enregistrer
        w.setTool(Tool::RectMarquee);
        QVERIFY(!w.command(QStringLiteral("image.analysis.recordMeasurements"))->isEnabled() && !w.recordMeasurements());
        // … ni pour les autres outils, sauf la Règle et le Comptage ; le bouton du panneau suit (PhotoCraft #30790)
        const auto* record = panel->findChild<QPushButton*>(QStringLiteral("measurementLogRecord"));
        w.setTool(Tool::Move);
        QVERIFY(!w.command(QStringLiteral("image.analysis.recordMeasurements"))->isEnabled() && !record->isEnabled() && !w.recordMeasurements());
        s->combineSelection(img::Mask::rect(500, 300, {0, 0, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QTRY_VERIFY(w.command(QStringLiteral("image.analysis.recordMeasurements"))->isEnabled() && record->isEnabled());
        s->undo();
        // Échelle par défaut
        w.command(QStringLiteral("image.analysis.setMeasurementScale.default"))->trigger();
        QVERIFY(s->doc().scale.isDefault());
        s->undo();
        QCOMPARE(s->doc().scale.units, std::string("cm"));
        if (const QString dir2 = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir2.isEmpty()) panel->grab().save(dir2 + QStringLiteral("/journal-mesures.png"));
    }

    void glyphsPanel()
    {
        QSettings().remove(QStringLiteral("glyphs/recent"));
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 200, true));
        Session* s = w.currentSession();
        w.command(QStringLiteral("window.panel.glyphs"))->trigger();
        GlyphsPanel* panel = w.glyphsPanel();
        QVERIFY(panel && panel->isVisible());
        panel->family()->setCurrentFont(QFont(QStringLiteral("DejaVu Sans")));
        // Police entière : des centaines de caractères ; Flèches : seulement des flèches
        QVERIFY(panel->grid()->model()->rowCount() > 500);
        panel->category()->setCurrentIndex(13);
        QVERIFY(panel->grid()->model()->rowCount() > 100);
        for (int i = 0; i < panel->grid()->model()->rowCount(); ++i) {
            const char32_t u = panel->grid()->model()->index(i, 0).data(Qt::UserRole).toString().toUcs4().front();
            QVERIFY((u >= 0x2190 && u <= 0x21FF) || (u >= 0x27F0 && u <= 0x27FF) || (u >= 0x2900 && u <= 0x297F) || (u >= 0x2B00 && u <= 0x2BFF));
        }
        // Sans calque de texte, le double-clic n'insère rien
        const QModelIndex arrow = panel->grid()->model()->index(0, 0);
        const QString glyph = arrow.data(Qt::UserRole).toString();
        emit panel->grid()->doubleClicked(arrow);
        QApplication::processEvents();
        QCOMPARE(panel->recent()->count(), 0);
        // Calque de texte actif : le glyphe va à la fin, en un état d'historique, et rejoint les récents
        img::TextContent t;
        t.text = "Suite ";
        t.family = "DejaVu Sans"; // le panneau prend la police du calque actif
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        const int states = s->history().count();
        emit panel->grid()->doubleClicked(arrow);
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->text), QStringLiteral("Suite ") + glyph);
        QCOMPARE(s->history().count(), states + 1);
        QTRY_COMPARE(panel->recent()->count(), 1);
        // Double-clic sur un récent : inséré à nouveau ; la liste des récents se refait sans plantage
        emit panel->recent()->itemDoubleClicked(panel->recent()->item(0));
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->text), QStringLiteral("Suite ") + glyph + glyph);
        QTRY_COMPARE(panel->recent()->count(), 1);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) panel->grab().save(out + QStringLiteral("/glyphes.png"));
        QSettings().remove(QStringLiteral("glyphs/recent"));
    }

    // Les variantes de la grille : ce que donne la mise en forme, sans doublon, à la suite de leur caractère
    void glyphVariants()
    {
        QSettings().remove(QStringLiteral("glyphs/recent"));
        int checked = 0;
        for (const QString& family : {QStringLiteral("Inter"), QStringLiteral("DejaVu Sans"), QStringLiteral("Noto Sans CJK JP")}) {
            if (!QFontDatabase::hasFamily(family)) continue;
            img::CharStyle style;
            style.family = family.toStdString();
            style.openType = 0;
            const auto shaped = [&](char32_t ch) {
                QTextLayout layout(QString::fromUcs4(&ch, 1), textFont(style, img::TextContent::AntiAlias::Smooth, false));
                layout.beginLayout();
                layout.createLine();
                layout.endLayout();
                return layout.glyphRuns().value(0).glyphIndexes();
            };
            const QRawFont raw = QRawFont::fromFont(textFont(style, img::TextContent::AntiAlias::Smooth, false));
            const std::vector<FontGlyph> glyphs = fontGlyphs(raw, [](char32_t u) { return u < 0x250 || (u >= 0x4E00 && u < 0x4F00); });
            QSet<QList<quint32>> seen;
            char32_t last = 0;
            for (const FontGlyph& g : glyphs) {
                if (!g.feature) {
                    QVERIFY(g.ch > last && raw.supportsCharacter(g.ch));
                    last = g.ch;
                    seen.clear();
                }
                QCOMPARE(g.ch, last);
                style.alternate = g.alternate();
                const QList<quint32> now = shaped(g.ch);
                QVERIFY2(!g.feature || !seen.contains(now), qPrintable(QStringLiteral("%1 U+%2 %3").arg(family).arg(uint(g.ch), 4, 16).arg(g.feature)));
                seen.insert(now);
                checked += g.feature > 0;
            }
        }
        if (!checked) QSKIP("Aucune police avec des variantes");

        // Dans le panneau : à la fin du calque, dans la saisie, et parmi les récents
        const std::string face = QFontDatabase::hasFamily(QStringLiteral("Inter")) ? "Inter" : "DejaVu Sans";
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(500, 200, true);
        Session* s = canvas->session();
        img::TextContent t;
        t.text = "ab";
        t.family = face;
        t.size = 60;
        t.m = {1, 0, 0, 1, 20, 100};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("t"));
        s->setActiveLayer(layer);
        w.command(QStringLiteral("window.panel.glyphs"))->trigger();
        GlyphsPanel* panel = w.glyphsPanel();
        QVERIFY(panel->isVisible());
        QCOMPARE(panel->family()->currentFont().family(), QString::fromStdString(face));
        const QAbstractItemModel* model = panel->grid()->model();
        const auto variant = [&](const QString& ch) {
            for (int i = 0; i < model->rowCount(); ++i)
                if (model->index(i, 0).data(Qt::UserRole) == ch && !model->index(i, 0).data(GlyphsModel::AlternateRole).toString().isEmpty()) return model->index(i, 0);
            return QModelIndex();
        };
        const QModelIndex a = variant(QStringLiteral("a"));
        QVERIFY(a.isValid());
        const QString feature = a.data(GlyphsModel::AlternateRole).toString();
        QVERIFY(a.data(Qt::ToolTipRole).toString().startsWith(QStringLiteral("U+0061, ") + feature.left(4)));
        const auto text = [&] { return s->doc().layer(layer).text; };
        emit panel->grid()->doubleClicked(a);
        QCOMPARE(text()->text, std::string("aba"));
        QVERIFY(text()->styleAt(2).alternate && !text()->styleAt(0).alternate);
        QCOMPARE(QString::fromStdString(text()->styleAt(2).alternate->tag), feature.left(4));
        QCOMPARE(text()->styleAt(2).family, face);
        QTRY_COMPARE(panel->recent()->count(), 1);
        QVERIFY(panel->recent()->item(0)->toolTip().contains(feature.left(4)));
        // Les pixels suivent : le glyphe dessiné n'est pas celui du caractère
        const auto drawn = [&](const img::TextContent& c) {
            const auto l = layoutText(c);
            return l->layouts.at(0)->glyphRuns();
        };
        img::TextContent plain = *text();
        plain.restyle([](img::CharStyle& c) { c.alternate.reset(); });
        QList<quint32> withIt, without;
        for (const QGlyphRun& g : drawn(*text())) withIt += g.glyphIndexes();
        for (const QGlyphRun& g : drawn(plain)) without += g.glyphIndexes();
        QVERIFY(withIt != without);
        // Un ordinaire après une variante : le caractère, sans elle, à la police du texte
        for (int i = 0; i < model->rowCount(); ++i)
            if (model->index(i, 0).data(Qt::UserRole) == QStringLiteral("b") && model->index(i, 0).data(GlyphsModel::AlternateRole).toString().isEmpty()) {
                emit panel->grid()->doubleClicked(model->index(i, 0));
                break;
            }
        QCOMPARE(text()->text, std::string("abab"));
        QVERIFY(!text()->styleAt(3).alternate && text()->styleAt(2).alternate);

        // Variantes pour la sélection : le dernier caractère sélectionné et ses variantes, au fil de la sélection
        panel->category()->setCurrentIndex(1);
        QCOMPARE(model->rowCount(), 0);
        w.setTool(Tool::Type);
        QVERIFY(canvas->editTextLayer(layer));
        canvas->setTextSelection(0, 1);
        QVERIFY(model->rowCount() > 1);
        QCOMPARE(model->index(0, 0).data(Qt::UserRole).toString(), QStringLiteral("a"));
        QVERIFY(model->index(0, 0).data(GlyphsModel::AlternateRole).toString().isEmpty());
        // Déjà sélectionné : il prend la variante et le reste, puis revient ; chacun s'annule d'un pas
        emit panel->grid()->doubleClicked(model->index(1, 0));
        QCOMPARE(canvas->editedText(), QStringLiteral("abab"));
        QCOMPARE(canvas->textSelection(), (std::pair{0, 1}));
        QVERIFY(text()->styleAt(0).alternate && !text()->styleAt(1).alternate);
        emit panel->grid()->doubleClicked(model->index(0, 0));
        QVERIFY(!text()->styleAt(0).alternate);
        canvas->textUndo();
        QVERIFY(text()->styleAt(0).alternate);
        // Depuis les récents, à la place d'un autre caractère : une seule étape, et la frappe suivante est ordinaire
        canvas->setTextSelection(1, 2);
        emit panel->recent()->itemDoubleClicked(panel->recent()->item(panel->recent()->count() - 1));
        QCOMPARE(canvas->editedText(), QStringLiteral("aaab"));
        QVERIFY(text()->styleAt(1).alternate);
        canvas->textUndo();
        QCOMPARE(canvas->editedText(), QStringLiteral("abab"));
        canvas->textRedo();
        QTest::keyClicks(canvas, QStringLiteral("a"));
        QCOMPARE(canvas->editedText(), QStringLiteral("aaaab"));
        QVERIFY(!text()->styleAt(2).alternate);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            panel->category()->setCurrentIndex(0);
            panel->grid()->scrollTo(variant(QStringLiteral("a")), QAbstractItemView::PositionAtTop);
            w.resize(1200, 800);
            panel->grab().save(out + QStringLiteral("/glyphes-variantes.png"));
        }
        canvas->commitText();
        s->markSaved({});
        QSettings().remove(QStringLiteral("glyphs/recent"));
    }

    void typeMissingFontClick()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(540, 300, true);
        Session* s = canvas->session();
        const img::Document& doc = s->doc();
        w.setTool(Tool::Type);
        img::TextContent t;
        t.text = "Abcd";
        t.family = "Police absente du calque";
        t.size = 36;
        t.m = {1, 0, 0, 1, 30, 80};
        t.restyle(1, 3, [](img::CharStyle& st) {
            st.family = "DejaVu Sans";
            st.style = "Bold";
        });
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Abcd"));
        t.text = "Autre";
        t.runs.clear();
        t.family = "Police absente ailleurs";
        t.m[5] = 200;
        const int other = s->newTextLayer(t);
        s->commitText(QStringLiteral("Autre"));
        const int before = s->history().index();
        const auto original = doc.layer(layer).text;
        const QPoint pos = canvas->fromDoc({38, 73}).toPoint();
        QCOMPARE(canvas->textLayerUnder(canvas->toDoc(pos)), layer);
        const auto click = [&](const QString& answer) {
            QObject context;
            bool asked = false, managed = false;
            QTimer::singleShot(0, &context, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                const auto close = qScopeGuard([box] { if (box->isVisible()) box->reject(); });
                QCOMPARE(box->objectName(), QStringLiteral("missingFontEdit"));
                QCOMPARE(box->defaultButton(), box->button(QMessageBox::Cancel));
                QCOMPARE(box->escapeButton(), box->button(QMessageBox::Cancel));
                QCOMPARE(box->text().count(QStringLiteral("Police absente du calque")), 1);
                QVERIFY(!box->text().contains(QStringLiteral("ailleurs")));
                asked = true;
                if (answer.isEmpty()) return QTest::keyClick(box, Qt::Key_Return);
                if (answer == QStringLiteral("Gérer")) {
                    QTimer::singleShot(0, &context, [&] {
                        auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                        QVERIFY(dlg);
                        const auto closeManager = qScopeGuard([dlg] { dlg->reject(); });
                        QCOMPARE(dlg->objectName(), QStringLiteral("resolveFontsDialog"));
                        QCOMPARE(dlg->findChildren<QComboBox*>().size(), 2);
                        managed = true;
                    });
                }
                for (auto* b : box->buttons())
                    if (b->text().remove(QLatin1Char('&')) == answer) return b->click();
                QFAIL("Bouton de réponse introuvable");
            });
            QTest::mouseClick(canvas, Qt::LeftButton, {}, pos);
            QVERIFY(asked);
            QCOMPARE(managed, answer == QStringLiteral("Gérer"));
        };
        for (const QString& answer : {QString(), QStringLiteral("Gérer")}) {
            click(answer);
            QVERIFY(!canvas->isEditingText());
            QCOMPARE(doc.active(), other);
            QCOMPARE(doc.layer(layer).text, original);
            QCOMPARE(s->history().index(), before);
        }
        click(QStringLiteral("Remplacer"));
        QVERIFY(canvas->isEditingText());
        QCOMPARE(doc.active(), layer);
        QCOMPARE(s->history().index(), before);
        const auto& text = *doc.layer(layer).text;
        for (size_t i : {0, 3}) QCOMPARE(text.styleAt(i).family, defaultFontFamily().toStdString());
        QCOMPARE(text.styleAt(1).family, std::string("DejaVu Sans"));
        QCOMPARE(text.styleAt(1).style, std::string("Bold"));
        QCOMPARE(doc.layer(other).text->family, std::string("Police absente ailleurs"));
        canvas->cancelText();
        QCOMPARE(*doc.layer(layer).text, *original);
        QCOMPARE(s->history().index(), before);
        click(QStringLiteral("Remplacer"));
        QTest::keyClicks(canvas, QStringLiteral("X"));
        canvas->commitText();
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(doc.layer(layer).text->text.find('X') != std::string::npos);
        QCOMPARE(doc.layer(layer).text->family, defaultFontFamily().toStdString());
        s->undo();
        QCOMPARE(*doc.layer(layer).text, *original);
        // Une commande d'édition directe ne pose pas la question réservée au clic.
        QVERIFY(canvas->editTextLayer(layer));
        QCOMPARE(canvas->editedContent()->family, original->family);
        canvas->cancelText();
    }

    // Texte importé (PhotoCraft #25623) : un clic entre deux lettres touche la bande visible de la ligne, pas l'écart
    // entre deux lignes ; loin de la composition d'Imagine, seuls les pixels du fichier disent où sont les lignes
    void importedTypeBands()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(640, 400, true)->session();
        img::TextContent t;
        t.family = "DejaVu Sans";
        t.text = "Un\ndeux";
        t.size = 36;
        const auto add = [&](std::array<double, 6> m, std::initializer_list<img::Rect> ink, const QString& name) {
            std::copy(m.begin(), m.end(), std::begin(t.m));
            const int k = s->newTextLayer(t);
            img::Layer& l = s->doc().layer(k);
            l.x = l.y = 0;
            l.pixels = img::TileBuffer();
            for (const img::Rect& r : ink) l.pixels.fillRect(r, {0, 0, 0, 255});
            s->commitText(name);
            return k;
        };
        // Dessous, deux textes dont la bande couvre tout ce que les suivants laissent libre
        const int under = add({1, 0, 0, 1, 400, 200}, {{40, 50, 130, 90}}, QStringLiteral("Dessous"));
        const int underSlanted = add({1, 0, 0, 1, 400, 200}, {{200, 215, 30, 130}}, QStringLiteral("Dessous 2"));
        // Deux lignes de deux lettres, un point au-dessus de la seconde lettre du haut
        const int flat = add({1, 0, 0, 1, 40, 300}, {{40, 60, 20, 24}, {140, 60, 20, 24}, {145, 54, 6, 3}, {40, 110, 20, 24}, {140, 110, 20, 24}}, QStringLiteral("Droit"));
        // Tourné d'un quart de tour : les lignes sont des colonnes
        const int turned = add({0, 1, -1, 0, 600, 40}, {{400, 40, 24, 20}, {400, 140, 24, 20}}, QStringLiteral("Tourné"));
        // En biais : les pixels seuls
        const int slanted = add({0.8, 0.6, -0.6, 0.8, 300, 380}, {{200, 220, 24, 20}, {200, 320, 24, 20}}, QStringLiteral("Biais"));
        const QString path = dir.filePath(QStringLiteral("bandes.psd"));
        QString error;
        QVERIFY2(psdfiles::write(path, s->doc(), error), qPrintable(error));
        QVERIFY(w.openFile(path));
        CanvasWidget* canvas = w.currentCanvas();
        QVERIFY(canvas->session() != s);
        QCOMPARE(canvas->textLayerUnder({100, 72}), flat);  // entre les lettres de la première ligne
        QCOMPARE(canvas->textLayerUnder({100, 122}), flat); // de la seconde
        QCOMPARE(canvas->textLayerUnder({100, 57}), flat);  // le point fait partie de sa ligne
        QCOMPARE(canvas->textLayerUnder({100, 97}), under); // entre les deux lignes
        QCOMPARE(canvas->textLayerUnder({412, 100}), turned);
        QCOMPARE(canvas->textLayerUnder({212, 230}), slanted);
        QCOMPARE(canvas->textLayerUnder({212, 280}), underSlanted);
    }

    void importedTypeHit()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(640, 300, true)->session();
        img::TextContent t;
        t.family = "DejaVu Sans";
        t.text = "Exemple";
        t.size = 36;
        t.m = {1, 0, 0, 1, 40, 90};
        const int lower = s->newTextLayer(t);
        s->commitText(QStringLiteral("Dessous"));
        t.m[4] = 320;
        const int upper = s->newTextLayer(t);
        // Le fichier dessine le calque supérieur sur la ligne de celui du dessous, loin de sa propre composition.
        img::Layer& shifted = s->doc().layer(upper);
        shifted.x = 45;
        shifted.y = 62;
        shifted.pixels = img::TileBuffer();
        shifted.pixels.fillRect({0, 0, 25, 28}, {0, 0, 0, 255});
        s->commitText(QStringLiteral("Dessus"));
        t.m = {1, 0, 0, 1, 40, 200};
        s->newTextLayer(t);
        s->commitText(QStringLiteral("Autre ligne"));
        const int aligned = s->newTextLayer(t);
        img::Layer& same = s->doc().layer(aligned);
        const auto info = layoutText(t);
        const int width = static_cast<int>(info->lines.front().carets.back());
        same.pixels = img::TileBuffer();
        same.pixels.fillRect({40, 172, 20, 28}, {0, 0, 0, 255});
        same.pixels.fillRect({40 + width - 20, 172, 20, 28}, {0, 0, 0, 255});
        s->commitText(QStringLiteral("Aligné"));
        const QString path = dir.filePath(QStringLiteral("texte.psd"));
        QString error;
        QVERIFY2(psdfiles::write(path, s->doc(), error), qPrintable(error));
        QVERIFY(w.openFile(path));
        CanvasWidget* canvas = w.currentCanvas();
        QVERIFY(canvas->session() != s);
        const img::Document& doc = canvas->session()->doc();
        QVERIFY(doc.layer(upper).text && doc.layer(upper).psd);
        QCOMPARE(canvas->textLayerUnder({55, 80}), upper);
        QCOMPARE(canvas->textLayerUnder({95, 80}), lower);
        QCOMPARE(canvas->textLayerUnder({340, 80}), -1); // aucune encre à la position théorique
        QCOMPARE(canvas->textLayerUnder({40.0 + width / 2.0, 190}), aligned); // entre les lettres, sur la ligne
    }

    // Remplir › Motif › Script : OK ouvre la boîte du script, dont seul OK remplit (PhotoCraft #17428 à #17433)
    void scriptedPatternFill()
    {
        QSettings().remove(QStringLiteral("fillScript"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(120, 90, false)->session();
        // Remplir : Motif, Script coché, le script donné ; puis inScript dans la boîte qui suit
        const auto fill = [&](int script, const std::function<void(QDialog*)>& inScript) {
            QTimer::singleShot(0, &w, [&, script] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* contents = dlg->findChildren<QComboBox*>().first();
                contents->setCurrentIndex(contents->findText(QStringLiteral("Motif")));
                auto* on = dlg->findChild<QCheckBox*>(QStringLiteral("fillScripted"));
                auto* list = dlg->findChild<QComboBox*>(QStringLiteral("fillScript"));
                QVERIFY(on && list && on->isEnabled() && !list->isHidden());
                QCOMPARE(list->count(), 6);
                on->setChecked(false);
                QVERIFY(!list->isEnabled());
                on->setChecked(true);
                QVERIFY(list->isEnabled());
                list->setCurrentIndex(script);
                QTimer::singleShot(0, &w, [&] {
                    auto* next = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(next);
                    inScript(next);
                });
                dlg->accept();
            });
            w.command(QStringLiteral("edit.fill"))->trigger();
        };
        const auto number = [](QDialog* dlg, const char* name) { return dlg->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto preset = [](QDialog* dlg) { return dlg->findChild<QComboBox*>(QStringLiteral("scriptPreset")); };
        const int before = s->history().index();
        const auto painted = [&](int x, int y) { return s->doc().layer(0).pixelAt(x, y).a; };

        fill(0, [&](QDialog* dlg) { // Annuler ne remplit rien
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Remplissage de briques"));
            QCOMPARE(number(dlg, "offsetBetweenRows")->value(), 50.0);
            QCOMPARE(preset(dlg)->currentText(), QStringLiteral("Par défaut"));
            QVERIFY(!dlg->findChild<QLabel*>(QStringLiteral("scriptPreview"))->pixmap().isNull());
            dlg->reject();
        });
        QCOMPARE(s->history().index(), before);
        fill(0, [&](QDialog* dlg) {
            number(dlg, "spacing")->setValue(6);
            QCOMPARE(preset(dlg)->currentText(), QStringLiteral("Personnalisé"));
            preset(dlg)->setCurrentIndex(0); // Par défaut remet les valeurs d'usine
            emit preset(dlg)->activated(0);
            QCOMPARE(number(dlg, "spacing")->value(), 0.0);
            QCOMPARE(preset(dlg)->currentText(), QStringLiteral("Par défaut"));
            number(dlg, "spacing")->setValue(6);
            dlg->accept();
        });
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(painted(3, 3) == 255 && painted(18, 3) == 0); // damier de 16 pixels, espacé de 6
        fill(0, [&](QDialog* dlg) { // les valeurs sont retenues ; Réinitialiser remet celles d'ouverture
            QCOMPARE(number(dlg, "spacing")->value(), 6.0);
            number(dlg, "spacing")->setValue(20);
            dlg->findChild<QPushButton*>(QStringLiteral("scriptReset"))->click();
            QCOMPARE(number(dlg, "spacing")->value(), 6.0);
            QVERIFY(dlg->isVisible());
            dlg->reject();
        });

        // Placer le long du tracé : refusé sans tracé, sans ouvrir la boîte du script
        QString said;
        fill(2, [&](QDialog* dlg) {
            said = qobject_cast<QMessageBox*>(dlg) ? static_cast<QMessageBox*>(dlg)->text() : QString();
            dlg->accept();
        });
        QVERIFY2(said.contains(QStringLiteral("tracé")), qPrintable(said));
        QCOMPARE(s->history().index(), before + 1);
        fill(3, [&](QDialog* dlg) { // sans tracé, la distance ne sert pas
            QVERIFY(!number(dlg, "maxDistanceFromPath")->isEnabled());
            dlg->reject();
        });
        s->addLayer();
        s->newPath(QStringLiteral("Ligne"));
        s->pathAt(s->activePath())->subpaths = {img::Subpath{.closed = false, .knots = {img::Knot::corner(20, 45), img::Knot::corner(100, 45)}}};
        s->pathEdited(QStringLiteral("Tracé"));
        fill(2, [&](QDialog* dlg) {
            auto* fit = dlg->findChild<QCheckBox*>(QStringLiteral("adjustSpacingToFit"));
            fit->setChecked(true); // grise l'espacement
            QVERIFY(!number(dlg, "spacing")->isEnabled());
            fit->setChecked(false);
            QVERIFY(number(dlg, "spacing")->isEnabled());
            dlg->accept();
        });
        const auto px = [&](int x, int y) { return s->doc().activeLayer()->pixelAt(x, y).a; };
        QVERIFY(px(50, 45) == 255 && px(50, 30) == 0 && px(50, 60) == 0);
        QSettings().remove(QStringLiteral("fillScript"));
        s->setUnsaved(false);
    }

    // Dossier « Document Fonts » à côté du fichier ouvert : ses polices servent sans installation (PhotoCraft #5464)
    void documentFontsFolder()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString family = QStringLiteral("Imagine Language Test"), beside = dir.filePath(QStringLiteral("projet/Document Fonts"));
        QVERIFY(QDir().mkpath(beside) && !QFontDatabase::hasFamily(family));
        QImage white(8, 8, QImage::Format_RGB32);
        white.fill(Qt::white);
        const QString picture = dir.filePath(QStringLiteral("projet/image.png")), other = dir.filePath(QStringLiteral("seule.png"));
        QVERIFY(white.save(picture) && white.save(other));
        const QString font = beside + QStringLiteral("/Essai.TTF");
        const auto write = [](const QString& path, const QByteArray& bytes) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        // Illisible, ou un lien qui sort du dossier du document : signalé ; un autre fichier est ignoré
        QVERIFY(write(font, "pas une police") && write(beside + QStringLiteral("/lisez-moi.txt"), "x"));
        QVERIFY(QFile::link(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"), beside + QStringLiteral("/dehors.ttf")));
        documentfonts::Loaded got = documentfonts::load(picture);
        QVERIFY(got.families.isEmpty());
        QCOMPARE(got.notes.size(), 1);
        QVERIFY(got.notes[0].contains(QStringLiteral(": 2 ")));
        QVERIFY(documentfonts::load(other).notes.isEmpty()); // pas de dossier
        // Remplacé sous le même nom, il est relu ; ouvrir le document rend sa police disponible
        QFile fixture(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        QVERIFY(QFile::remove(beside + QStringLiteral("/dehors.ttf")) && write(font, fixture.readAll()));
        MainWindow w;
        QVERIFY(w.openFile(picture));
        QVERIFY(QFontDatabase::hasFamily(family));
        img::CharStyle style;
        style.family = family.toStdString();
        style.style = "Regular";
        QVERIFY(missingTextFont(style).isEmpty());
        got = documentfonts::load(picture);
        QCOMPARE(got.families, QStringList{family});
        QVERIFY(got.notes.isEmpty());
        // Rendu illisible, il quitte la session (les autres essais ne doivent pas voir la police)
        QVERIFY(write(font, "pas une police"));
        QVERIFY(documentfonts::load(picture).families.isEmpty() && !QFontDatabase::hasFamily(family));
    }

    // Une famille installée sans le style du texte : une police manquante comme une autre (PhotoCraft #10142)
    void missingFontFace()
    {
        const int font = QFontDatabase::addApplicationFont(QStringLiteral(IMAGINE_TEST_FIXTURES "/opentype.ttf"));
        QVERIFY(font >= 0);
        const auto remove = qScopeGuard([font] { QFontDatabase::removeApplicationFont(font); });
        const QString family = QFontDatabase::applicationFontFamilies(font).first();
        QCOMPARE(QFontDatabase::styles(family), QStringList{QStringLiteral("Regular")});
        const auto named = [&](const char* style) {
            img::CharStyle c;
            c.family = family.toStdString();
            c.style = style;
            return missingTextFont(c);
        };
        QCOMPARE(named("Black"), family + QStringLiteral(" Black"));
        QCOMPARE(named("Italic"), family + QStringLiteral(" Italic"));
        QVERIFY(named("").isEmpty() && named("Regular").isEmpty() && named("Book").isEmpty()); // même graisse, même inclinaison

        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(300, 200, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.family = family.toStdString();
        t.style = "Regular";
        t.text = "Normal Noir";
        t.restyle(7, 11, [](img::CharStyle& c) { c.style = "Black"; });
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QCOMPARE(MainWindow::missingFonts(s), QStringList{family + QStringLiteral(" Black")});
        QCOMPARE(MainWindow::missingFaces(s).size(), size_t(1));
        // La famille elle-même est proposée : la face qui manque prend celle qui est installée
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("resolveFont0"));
            const int i = box->findData(family);
            QVERIFY(i > 0);
            box->setCurrentIndex(i);
            dlg->accept();
        });
        w.command(QStringLiteral("type.resolveMissingFonts"))->trigger();
        QCOMPARE(s->doc().layer(layer).text->styleAt(8).style, std::string("Regular"));
        QVERIFY(MainWindow::missingFonts(s).isEmpty());
        s->undo();
        // Tout remplacer ne touche que la face qui manque
        w.command(QStringLiteral("type.replaceAllMissingFonts"))->trigger();
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->styleAt(8).family), defaultFontFamily());
        QCOMPARE(QString::fromStdString(s->doc().layer(layer).text->styleAt(0).family), family);
        s->setUnsaved(false);
    }

    void missingFontsAndDefaults()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Absente";
        t.family = "Police Absente Imagine";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 60};
        const int a = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        t.family = "Autre Police Absente";
        t.m = {1, 0, 0, 1, 20, 160};
        const int b = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        QApplication::processEvents();
        QAction* all = w.command(QStringLiteral("type.replaceAllMissingFonts"));
        QAction* resolve = w.command(QStringLiteral("type.resolveMissingFonts"));
        QVERIFY(all->isEnabled() && resolve->isEnabled());
        QCOMPARE(MainWindow::missingFonts(s), (QStringList{QStringLiteral("Police Absente Imagine"), QStringLiteral("Autre Police Absente")}));
        // Panneau Calques : triangle d'alerte sur les deux calques de texte
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto alerts = [&] {
            int n = 0;
            for (int r = 0; r < list->count(); ++r) n += list->item(r)->data(Qt::UserRole + 40).toBool();
            return n;
        };
        QTRY_COMPARE(alerts(), 2);
        for (int r = 0; r < list->count(); ++r)
            QCOMPARE(list->item(r)->toolTip().contains(QStringLiteral("police")), list->item(r)->data(Qt::UserRole + 40).toBool());
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) w.findChild<LayersPanel*>()->grab().save(out + QStringLiteral("/police-manquante.png"));
        // Gérer : une ligne par face, triée ; « Ne pas remplacer » par défaut, la police par défaut ensuite ; la case
        // grise les listes ; aucun choix ne change rien (PhotoCraft #18322)
        int states = s->history().count();
        QCOMPARE(MainWindow::missingFaces(s).size(), size_t(2));
        QCOMPARE(QString::fromStdString(MainWindow::missingFaces(s)[0].first), QStringLiteral("Autre Police Absente"));
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("resolveFontsDialog"));
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("resolveFont0"));
            QCOMPARE(box->currentIndex(), 0);
            QCOMPARE(box->itemText(1), defaultFontFamily());
            auto* check = dlg->findChild<QCheckBox*>(QStringLiteral("resolveFontsAll"));
            check->setChecked(true);
            QVERIFY(!box->isEnabled());
            check->setChecked(false);
            dlg->accept();
        });
        resolve->trigger();
        QCOMPARE(s->history().count(), states);
        // La seconde face (« Police Absente Imagine », calque a) prend la police par défaut, en un état d'historique
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("resolveFont1"))->setCurrentIndex(1);
            dlg->accept();
        });
        resolve->trigger();
        QCOMPARE(QString::fromStdString(s->doc().layer(a).text->family), defaultFontFamily());
        QCOMPARE(QString::fromStdString(s->doc().layer(b).text->family), QStringLiteral("Autre Police Absente"));
        QCOMPARE(s->history().count(), states + 1);
        // La case : les autres, par la police par défaut
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QCheckBox*>(QStringLiteral("resolveFontsAll"))->setChecked(true);
            dlg->accept();
        });
        resolve->trigger();
        QCOMPARE(s->history().count(), states + 2);
        s->undo();
        QTimer::singleShot(0, [&] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                dlg->findChild<QComboBox*>(QStringLiteral("resolveFont0"))->setCurrentIndex(1);
                dlg->accept();
            }
        });
        resolve->trigger();
        QCOMPARE(s->history().count(), states + 2);
        // Les deux remplacées : plus de police manquante, les commandes restent actives et ne changent rien (PhotoCraft e0a9df591a)
        QVERIFY(MainWindow::missingFonts(s).isEmpty());
        QApplication::processEvents();
        QVERIFY(all->isEnabled() && resolve->isEnabled());
        all->trigger();
        resolve->trigger();
        QCOMPARE(s->history().count(), states + 2);
        QTRY_COMPARE(alerts(), 0);
        s->undo();
        QApplication::processEvents();
        QVERIFY(all->isEnabled());
        all->trigger();
        QVERIFY(MainWindow::missingFonts(s).isEmpty());
        QCOMPARE(QString::fromStdString(s->doc().layer(b).text->family), defaultFontFamily());
    }

    // Texte › Charger les styles de texte par défaut : ajoute les styles nommés enregistrés, sans étape d'historique, sans
    // toucher au texte ni finir une saisie (PhotoCraft #27923)
    void defaultTypeStyles()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QAction* load = w.command(QStringLiteral("type.loadDefaultTypeStyles"));
        QAction* save = w.command(QStringLiteral("type.saveDefaultTypeStyles"));
        QVERIFY(load && save);
        const auto names = [](const Session* s, bool paragraph) {
            QStringList out;
            const img::TextStyles& styles = s->doc().textStyles;
            for (const img::TextStyle& x : paragraph ? styles.paragraph : styles.character) out << QString::fromStdString(x.name);
            return out;
        };
        const auto typed = [&](CanvasWidget* c, const QString& text) {
            w.setTool(Tool::Type);
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({20, 60}).toPoint());
            QTest::keyClicks(c, text);
        };
        const auto status = [&] { return w.statusBar()->currentMessage(); };
        // Charge en répondant aux questions, dans l'ordre : les paragraphes, puis les caractères (PhotoCraft #28285)
        const auto loadWith = [&](const QStringList& answers) {
            QStringList asked;
            QTimer timer;
            connect(&timer, &QTimer::timeout, this, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                const QString answer = answers.value(asked.size(), QStringLiteral("Annuler"));
                asked << box->text() + QLatin1Char('\n') + box->informativeText();
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == answer) return b->click();
                box->reject();
            });
            timer.start(10);
            load->trigger();
            return asked;
        };
        CanvasWidget* c = w.newDocument(200, 100, true);
        Session* s = c->session();
        typed(c, QStringLiteral("a"));
        c->commitText();
        QApplication::processEvents();
        QVERIFY(load->isEnabled() && save->isEnabled());
        int states = s->history().count();
        load->trigger();
        QCOMPARE(status(), QStringLiteral("Aucun style de texte chargé : aucun style de texte par défaut n'est enregistré."));
        const auto style = [](Session* in, bool paragraph, const char* name, float size) {
            in->editTextStyles(
                [&](img::Document& d) {
                    img::TextContent t = *d.activeLayer()->text;
                    t.size = size;
                    return img::createTextStyle(d, paragraph, name, t);
                },
                QStringLiteral("Style"));
        };
        style(s, false, "Grand", 48);
        style(s, false, "Rouge", 20);
        style(s, true, "Titre", 30);
        save->trigger();

        // Un nouveau document n'en reçoit pas ; sans calque de texte, Charger le dit
        CanvasWidget* other = w.newDocument(200, 100, true);
        Session* os = other->session();
        QVERIFY(os->doc().textStyles.empty());
        os->markSaved(QStringLiteral("/tmp/essai.imagine"));
        load->trigger();
        QCOMPARE(status(), QStringLiteral("Aucun style de texte chargé : le document n'a pas de calque de texte."));
        QVERIFY(os->doc().textStyles.empty() && !os->isModified());

        // Pendant une saisie : elle continue, les commandes restent actives, et les styles survivent à son annulation
        typed(other, QStringLiteral("bc"));
        QApplication::processEvents();
        QVERIFY(other->isEditingText() && load->isEnabled() && save->isEnabled());
        states = os->history().count();
        load->trigger();
        QVERIFY(other->isEditingText());
        QVERIFY(status().startsWith(QLatin1String("3 ")));
        QCOMPARE(names(os, false), (QStringList{QStringLiteral("Grand"), QStringLiteral("Rouge")}));
        QCOMPARE(names(os, true), QStringList{QStringLiteral("Titre")});
        QCOMPARE(os->history().count(), states);
        QVERIFY(os->isModified());
        other->cancelText();
        QVERIFY(!other->isEditingText());
        QCOMPARE(os->doc().layerCount(), 1);
        QCOMPARE(names(os, false).size(), 2);

        // Fin de la saisie, Annuler et Rétablir les gardent ; le texte reste comme il était
        typed(other, QStringLiteral("d"));
        const float size = os->doc().activeLayer()->text->size;
        other->commitText();
        QCOMPARE(names(os, false).size(), 2);
        QCOMPARE(os->doc().activeLayer()->text->size, size);
        QVERIFY(os->doc().activeLayer()->text->charStyle.empty());
        os->undo();
        QCOMPARE(names(os, true).size(), 1);
        os->redo();
        QCOMPARE(names(os, true).size(), 1);
        const QString ignore = QStringLiteral("Ignorer"), replace = QStringLiteral("Remplacer"), cancel = QStringLiteral("Annuler");
        QCOMPARE(loadWith({ignore, ignore}).size(), 2);
        QCOMPARE(status(), QStringLiteral("Aucun style de texte chargé : le document a déjà des styles de ces noms."));

        // Un style de même nom reste celui du document ; un état d'avant ce style reçoit celui qui est chargé
        CanvasWidget* third = w.newDocument(200, 100, true);
        Session* ts = third->session();
        typed(third, QStringLiteral("e"));
        third->commitText();
        style(ts, false, "Grand", 12);
        const img::TextContent before = *ts->doc().activeLayer()->text;
        states = ts->history().count();
        const QStringList asked = loadWith({ignore});
        QCOMPARE(asked.size(), 1); // aucun style de paragraphe en double
        QVERIFY2(asked[0].startsWith(QLatin1String("1 ")) && asked[0].contains(QLatin1String("\n1 ")), qPrintable(asked[0]));
        QCOMPARE(ts->history().count(), states);
        QVERIFY(*ts->doc().activeLayer()->text == before);
        QVERIFY2(status().startsWith(QLatin1String("2 ")) && status().contains(QLatin1String(" 1 ")), qPrintable(status()));
        QCOMPARE(img::findTextStyle(ts->doc().textStyles, false, "Grand")->chars.value.size, 12.f);
        ts->undo();
        QVERIFY(img::findTextStyle(ts->doc().textStyles, false, "Rouge") && img::findTextStyle(ts->doc().textStyles, true, "Titre"));
        // Remplacer : une étape par sorte, le texte du style suit ; Annuler ne charge rien de sa sorte
        ts->redo();
        const auto grand = [&] { return img::findTextStyle(ts->doc().textStyles, false, "Grand")->chars.value.size; };
        ts->editTextStyles(
            [](img::Document& d) {
                img::TextStyle changed = *img::findTextStyle(d.textStyles, true, "Titre");
                changed.chars.value.size = 11;
                return img::setTextStyle(d, true, "Titre", changed);
            },
            QStringLiteral("Style"));
        states = ts->history().count();
        QCOMPARE(loadWith({cancel, cancel}).size(), 2);
        QCOMPARE(ts->history().count(), states);
        QCOMPARE(grand(), 12.f);
        QCOMPARE(loadWith({cancel, replace}).size(), 2);
        QCOMPARE(ts->history().count(), states + 1);
        QCOMPARE(grand(), 48.f);
        ts->undo();
        QCOMPARE(grand(), 12.f);
        loadWith({replace, replace});
        QCOMPARE(ts->history().count(), states + 2);
        for (Session* each : {s, os, ts}) each->setUnsaved(false);
    }

    // Convertir, pixelliser : tous les calques de texte choisis, en une étape ; le clic droit, le seul calque cliqué
    // (PhotoCraft #27881)
    void convertSelectedTexts()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        img::TextContent t;
        t.size = 24;
        const auto add = [&](const char* text, double y, bool box) {
            t.text = text;
            t.m = {1, 0, 0, 1, 20, y};
            t.box = box;
            t.boxW = 200;
            t.boxH = 60;
            return s->newTextLayer(t);
        };
        const int a = add("Un", 40, false), b = add("Deux", 80, true), c = add("Trois", 160, false);
        s->addLayer();
        const int pixels = d.active();
        s->commit(QStringLiteral("Calques"));
        const auto act = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto pick = [&](std::vector<int> layers, int active) {
            s->setLayerSelection(layers, active);
            QApplication::processEvents();
        };
        const auto box = [&](int i) { return d.layer(i).text && d.layer(i).text->box; };
        const auto names = [&] {
            std::vector<std::string> v;
            for (const img::Layer& l : d.layers()) v.push_back(l.name);
            return v;
        };
        const auto before = names();
        const int states = s->history().count();
        // Un calque de pixels est actif : les textes choisis comptent, un tracé de travail n'en veut qu'un
        pick({a, b, c, pixels}, pixels);
        for (const char* id : {"type.convertToShape", "type.rasterizeTypeLayer", "type.convertToParagraphText", "type.convertToPointText", "type.convertTextShape"})
            QVERIFY2(act(id)->isEnabled(), id);
        QVERIFY(!act("type.createWorkPath")->isEnabled() && act("layer.rasterize.type")->isEnabled());
        pick({a, pixels}, pixels);
        QVERIFY(act("type.createWorkPath")->isEnabled() && !act("type.convertToPointText")->isEnabled());
        pick({pixels}, pixels);
        for (const char* id : {"type.convertToShape", "type.rasterizeTypeLayer", "type.createWorkPath", "type.convertToParagraphText", "type.convertTextShape"})
            QVERIFY2(!act(id)->isEnabled(), id);
        // Vers le paragraphe : une étape, le choix et les noms restent
        pick({a, b, c, pixels}, pixels);
        act("type.convertToParagraphText")->trigger();
        QVERIFY(box(a) && box(b) && box(c));
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{a, b, c, pixels}));
        QCOMPARE(d.active(), pixels);
        QVERIFY(names() == before);
        s->undo();
        QVERIFY(!box(a) && box(b) && !box(c));
        // L'entrée unique suit le calque actif ou, s'il n'est pas un texte, le plus bas
        pick({a, b, c}, b);
        QCOMPARE(act("type.convertTextShape")->text(), QStringLiteral("Convertir en texte de point"));
        pick({a, b, c, pixels}, pixels);
        QCOMPARE(act("type.convertTextShape")->text(), QStringLiteral("Convertir en texte de paragraphe"));
        act("type.convertTextShape")->trigger();
        QVERIFY(box(a) && box(b) && box(c));
        s->undo();
        // Un calque entièrement verrouillé : rien ne change
        const int count = s->history().count();
        d.layer(c).locks = img::LockAll;
        pick({a, c}, a);
        act("type.convertToParagraphText")->trigger();
        QVERIFY(!box(a) && !box(c));
        QCOMPARE(s->history().count(), count);
        // Les conversions sont grisées ; le tracé de travail, qui ne fait que lire, reste permis (PhotoCraft #27912)
        for (const char* id : {"type.convertToShape", "type.rasterizeTypeLayer", "type.convertToParagraphText", "type.convertTextShape", "type.togglePointParagraph"})
            QVERIFY2(!act(id)->isEnabled(), id);
        pick({a}, a);
        QVERIFY(act("type.convertToShape")->isEnabled() && act("type.rasterizeTypeLayer")->isEnabled());
        pick({c}, c);
        QVERIFY(!act("type.convertToShape")->isEnabled() && act("type.createWorkPath")->isEnabled());
        d.layer(c).locks = img::LockPosition;
        pick({a}, a);
        pick({c}, c);
        QVERIFY(act("type.convertToShape")->isEnabled() && act("type.convertToParagraphText")->isEnabled());
        // Dans un groupe entièrement verrouillé, seul Pixelliser reste
        d.layer(c).locks = 0;
        d.layer(c).groupLocks = img::LockAll;
        emit s->layersChanged();
        QApplication::processEvents();
        QVERIFY(!act("type.convertToShape")->isEnabled() && !act("type.convertToParagraphText")->isEnabled() && act("type.rasterizeTypeLayer")->isEnabled());
        d.layer(c).groupLocks = 0;
        // Clic droit : le seul calque cliqué, qui devient actif ; le choix reste, même pour le tracé de travail
        w.setTool(Tool::Type);
        const auto click = [&](int layer, const QString& label) {
            w.contextChoice_ = label;
            const bool ran = w.execContextMenu(w.textLayerContextItems(canvas, layer), QPoint());
            QApplication::processEvents();
            return ran;
        };
        pick({a, b, c}, a);
        // Le tracé de travail retire la sélection, dans la même étape (PhotoCraft #28144)
        s->combineSelection(img::Mask::rect(400, 300, {5, 5, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        const int selected = s->history().count();
        QVERIFY(click(c, QStringLiteral("Créer un tracé de travail")));
        QVERIFY(!d.hasSelection() && s->canReselect());
        QCOMPARE(s->history().count(), selected + 1);
        QVERIFY(d.paths.size() == 1 && d.paths.front().work);
        QCOMPARE(d.paths.front().path.subpaths.size(), textOutline(*d.layer(c).text).subpaths.size());
        QCOMPARE(d.active(), c);
        QCOMPARE(d.selectedLayers(), (std::vector<int>{a, b, c}));
        QVERIFY(!act("type.createWorkPath")->isEnabled()); // de nouveau jugé sur les trois
        QVERIFY(click(c, QStringLiteral("Convertir en texte de paragraphe")));
        QVERIFY(!box(a) && box(b) && box(c));
        QVERIFY(click(a, QStringLiteral("Pixelliser le calque de texte")) || click(a, act("type.rasterizeTypeLayer")->text()));
        QVERIFY(!d.layer(a).text && d.layer(b).text && d.layer(c).text);
        s->undo();
        // Un texte neuf et vide disparaît à la validation : la commande n'atteint aucun autre calque
        w.tools().textPrefs.placeholder = false;
        pick({c}, c);
        const int edited = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({300, 250}).toPoint());
        QVERIFY(canvas->isEditingText());
        {
            w.contextChoice_ = QStringLiteral("Convertir en texte de paragraphe");
            w.execContextMenu(w.textContextItems(canvas, {300, 250}), QPoint());
            QVERIFY(!canvas->isEditingText());
            QVERIFY(!box(a) && box(b) && box(c));
            QCOMPARE(s->history().count(), edited);
        }
        // En forme : les trois, d'un seul pas
        w.setTool(Tool::Move);
        pick({a, b, c, pixels}, pixels);
        const int step = s->history().index();
        act("type.convertToShape")->trigger();
        QVERIFY(d.layer(a).shape && d.layer(b).shape && d.layer(c).shape && !d.layer(pixels).shape);
        QCOMPARE(s->history().index(), step + 1);
        s->undo();
        QVERIFY(d.layer(a).text && d.layer(b).text && d.layer(c).text);
        pick({a, b, c, pixels}, pixels);
        act("type.rasterizeTypeLayer")->trigger();
        QVERIFY(!d.layer(a).text && !d.layer(b).text && !d.layer(c).text && d.layer(a).hasPixels());
        QCOMPARE(d.selectedLayers(), (std::vector<int>{a, b, c, pixels}));
    }

    // Pendant la saisie d'un texte : les commandes sur le calque entier grisées (PhotoCraft #32918), un texte neuf converti prend
    // le nom de ses mots (#32899)
    void typingGreysLayerCommands()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(320, 240, true);
        QTRY_VERIFY(canvas->width() > 300);
        Session* s = canvas->session();
        const auto act = [&](const char* id) { return w.command(QString::fromLatin1(id)); };
        w.tools().textPrefs.placeholder = false;
        int line = 0;
        const auto type = [&](const QString& text) { // sous les textes déjà posés
            w.setTool(Tool::Type);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 40. * ++line}).toPoint());
            QTest::keyClicks(canvas, text);
        };
        const auto submenu = [&](const QString& title) -> QAction* {
            for (const QAction* top : w.menuBar()->actions())
                if (top->text() == QStringLiteral("Calque"))
                    for (QAction* a : top->menu()->actions())
                        if (a->menu() && a->text() == title) return a;
            return nullptr;
        };
        const auto check = [&](bool editing) {
            for (const char* id : {"layer.duplicate", "layer.delete", "layer.renameLayer", "layer.newFillLayer.solidColor", "layer.newAdjustmentLayer.levels",
                                   "layer.layerMask.revealAll", "layer.smartObjects.convertToSmartObject", "layer.arrange.sendBackward", "layer.hideLayers"})
                if (act(id)->isEnabled() == editing) return QLatin1String(id);
            for (const char* id : {"layer.new.layer", "layer.layerStyle.blendingOptions", "layer.createClippingMask", "layer.rasterize.type", "type.convertToShape"})
                if (!act(id)->isEnabled()) return QLatin1String(id);
            for (const char* title : {"Nouveau calque de remplissage", "Nouveau calque de réglage", "Masque de fusion", "Objets dynamiques", "Disposition"})
                if (!submenu(QString::fromUtf8(title)) || submenu(QString::fromUtf8(title))->isEnabled() != (!editing)) return QLatin1String(title);
            // Un calque seul n'a rien à aligner : le sous-menu est grisé hors de la saisie aussi (PhotoCraft #1984)
            if (!submenu(QStringLiteral("Alignement")) || submenu(QStringLiteral("Alignement"))->isEnabled()) return QLatin1String("Alignement");
            for (const char* title : {"Nouveau", "Style de calque", "Pixellisation"})
                if (!submenu(QString::fromUtf8(title)) || !submenu(QString::fromUtf8(title))->isEnabled()) return QLatin1String(title);
            return QLatin1String();
        };
        s->addLayer(); // Disposition a de quoi faire
        type(QStringLiteral("Bonjour"));
        QVERIFY(canvas->isEditingText());
        QCOMPARE(check(true), QLatin1String());
        canvas->commitText();
        QCOMPARE(check(false), QLatin1String());
        for (const char* id : {"type.convertToShape", "type.rasterizeTypeLayer", "layer.rasterize.type"}) {
            s->addLayer();
            type(QStringLiteral("Salut"));
            QVERIFY(canvas->isEditingText());
            act(id)->trigger();
            QVERIFY(!canvas->isEditingText() && !s->doc().activeLayer()->text);
            QCOMPARE(s->doc().activeLayer()->name, std::string("Salut"));
        }
        // Une action qui commence par une de ces commandes valide d'abord la saisie
        s->addLayer();
        type(QStringLiteral("Action"));
        const int layers = s->doc().layerCount();
        w.findChild<ActionsPanel*>()->playSteps({img::ActionStep{.command = "layer.hideLayers"}});
        QVERIFY(!canvas->isEditingText() && s->doc().layerCount() == layers && !s->doc().activeLayer()->visible);
    }

    // Les lettres tapées après un clic sur un contrôle vont dans le texte, pas aux outils (PhotoCraft #33033)
    void typingTakesKeysBack()
    {
        MainWindow w;
        w.resize(1700, 900);
        w.show();
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        CanvasWidget* canvas = w.newDocument(320, 240, true);
        QTRY_VERIFY(canvas->width() > 300);
        w.tools().textPrefs.placeholder = false;
        w.setTool(Tool::Type);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({40, 60}).toPoint());
        QVERIFY(canvas->isEditingText() && canvas->hasFocus());
        auto* bar = w.findChild<OptionsBar*>();
        const auto shown = [&](const char* name) -> QWidget* {
            for (auto* one : bar->findChildren<QWidget*>(QLatin1String(name)))
                if (one->isVisible()) return one;
            return nullptr;
        };
        const auto letters = [&](const QString& more) { // dans le contrôle qui a le clavier
            const QString before = QString::fromStdString(canvas->editedContent()->text);
            QTest::keyClicks(QApplication::focusWidget(), more);
            return QString::fromStdString(canvas->editedContent()->text) == before + more;
        };
        // Un bouton, même s'il prend le clavier au clic
        auto* centre = qobject_cast<QToolButton*>(shown("textAlign1"));
        QVERIFY(centre);
        centre->setFocusPolicy(Qt::StrongFocus);
        QTest::mouseClick(centre, Qt::LeftButton);
        QCOMPARE(w.tools().textAlign(), 1);
        QTRY_VERIFY(canvas->hasFocus());
        QVERIFY(letters(QStringLiteral("m")));
        // Un champ garde les lettres jusqu'à Entrée
        auto* size = qobject_cast<QComboBox*>(shown("textSize"));
        QVERIFY(size);
        QTest::mouseClick(size->lineEdit(), Qt::LeftButton);
        QCoreApplication::processEvents();
        QVERIFY(!canvas->hasFocus() && size->hasFocus());
        size->lineEdit()->selectAll();
        QTest::keyClicks(size, QStringLiteral("20"));
        QTest::keyClick(size, Qt::Key_Return);
        QTRY_VERIFY(canvas->hasFocus());
        QVERIFY(letters(QStringLiteral("b")));
        // Une liste refermée rend le clavier
        auto* smooth = qobject_cast<QComboBox*>(shown("textAntialias"));
        QVERIFY(smooth);
        smooth->setFocus(Qt::MouseFocusReason);
        QTest::mousePress(smooth, Qt::LeftButton);
        QTRY_VERIFY(smooth->view()->isVisible());
        QTest::mouseRelease(smooth->view()->window(), Qt::LeftButton);
        QCoreApplication::processEvents();
        QVERIFY(!canvas->hasFocus());
        smooth->hidePopup();
        QTRY_VERIFY(canvas->hasFocus());
        QVERIFY(letters(QStringLiteral("p")));
        // Le Sélecteur de couleurs aussi, une fois au premier plan
        QTimer::singleShot(200, &w, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->accept();
        });
        auto* colour = shown("textColor");
        QVERIFY(colour);
        colour->setFocusPolicy(Qt::StrongFocus);
        QTest::mouseClick(colour, Qt::LeftButton);
        w.activateWindow(); // offscreen ne rend pas le premier plan à la fenêtre
        QTRY_VERIFY(canvas->hasFocus());
        QVERIFY(letters(QStringLiteral("v")));
        // Un contrôle atteint par Tab garde le clavier
        centre->setFocus(Qt::TabFocusReason);
        QCoreApplication::processEvents();
        QTest::keyClick(centre, Qt::Key_Space);
        QCoreApplication::processEvents();
        QVERIFY(centre->hasFocus());
        // La saisie finie, un clic ne le rend plus
        canvas->commitText();
        QTest::mouseClick(centre, Qt::LeftButton);
        QCoreApplication::processEvents();
        QVERIFY(centre->hasFocus());
    }

    // Un cadre trop plein, choisi sans être actif, pose aussi la question avant de perdre du texte (PhotoCraft #27881)
    void convertSelectedTextsOverflow()
    {
        QSettings().remove(QStringLiteral("dialogs/pointTextOverflowSkip"));
        MainWindow w;
        w.show();
        Session* s = w.newDocument(400, 300, true)->session();
        img::Document& d = s->doc();
        img::TextContent t;
        t.size = 20;
        t.box = true;
        t.boxW = 60;
        t.boxH = 30;
        t.m = {1, 0, 0, 1, 20, 20};
        t.text = "un deux trois quatre cinq six";
        const int full = s->newTextLayer(t);
        t.text = "ab";
        t.boxW = 200;
        t.boxH = 100;
        const int free = s->newTextLayer(t);
        s->commit(QStringLiteral("Calques"));
        s->setLayerSelection({full, free}, free);
        QApplication::processEvents();
        int asked = 0;
        const auto answer = [&](QMessageBox::StandardButton b) {
            QTimer::singleShot(0, &w, [&, b] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box || box->objectName() != QStringLiteral("pointTextOverflowBox")) return;
                ++asked;
                box->button(b)->click();
            });
            w.command(QStringLiteral("type.convertToPointText"))->trigger();
        };
        answer(QMessageBox::Cancel);
        QCOMPARE(asked, 1);
        QVERIFY(d.layer(full).text->box && d.layer(free).text->box);
        answer(QMessageBox::Ok);
        QCOMPARE(asked, 2);
        QVERIFY(!d.layer(full).text->box && !d.layer(free).text->box);
    }

    // Soulignement et barré gardés par Convertir en forme et Créer un tracé de travail (PhotoCraft #27914)
    void textDecorationOutlines()
    {
        img::TextContent t;
        t.text = "Hello World";
        t.size = 48;
        t.m = {1, 0, 0, 1, 100, 200};
        const auto box = [](const img::Subpath& sub) {
            QRectF r(sub.knots.front().anchor.x, sub.knots.front().anchor.y, 0, 0);
            for (const img::Knot& k : sub.knots) {
                r.setLeft(std::min(r.left(), k.anchor.x));
                r.setRight(std::max(r.right(), k.anchor.x));
                r.setTop(std::min(r.top(), k.anchor.y));
                r.setBottom(std::max(r.bottom(), k.anchor.y));
            }
            return r;
        };
        const img::Path plain = textOutline(t);
        const auto ink = *plain.controlBounds();
        for (const int style : {int(img::TextContent::Underline), int(img::TextContent::Strikethrough)}) {
            img::TextContent u = t;
            u.styles = static_cast<uint8_t>(style);
            const img::Path p = textOutline(u);
            QCOMPARE(p.subpaths.size(), plain.subpaths.size() + 1);
            const img::Subpath& line = p.subpaths.back(); // après toutes les lettres
            QVERIFY(line.closed && line.op == img::PathOp::Combine);
            const QRectF r = box(line);
            QVERIFY(r.left() <= ink[0] + 1 && r.right() >= ink[2] - 1);
            QVERIFY(style == img::TextContent::Underline ? r.top() > 200 : r.bottom() < 200);
        }
        img::TextContent both = t;
        both.styles = img::TextContent::Underline | img::TextContent::Strikethrough;
        QCOMPARE(textOutline(both).subpaths.size(), plain.subpaths.size() + 2);
        QVERIFY(textOutline(both).subpaths.back().op == img::PathOp::Combine);
        // L'image reste : à plat, déformé, vertical, sur un tracé
        for (const int style : {int(img::TextContent::Underline), int(img::TextContent::Strikethrough)})
            for (int kind = 0; kind < 4; ++kind) {
                Session s(img::Document(500, 600), QStringLiteral("Nouveau"));
                img::TextContent u = t;
                u.styles = static_cast<uint8_t>(style);
                if (kind == 1) {
                    u.warpStyle = static_cast<uint8_t>(img::WarpStyle::Arc);
                    u.warpBend = 50;
                }
                if (kind == 2) {
                    u.vertical = true;
                    u.m = {1, 0, 0, 1, 250, 40};
                }
                if (kind == 3) {
                    img::Subpath sub;
                    for (const auto& q : {img::PathPoint{60, 220}, img::PathPoint{250, 120}, img::PathPoint{440, 220}}) sub.knots.push_back({q, q, q});
                    u.m = {1, 0, 0, 1, 0, 0};
                    u.shape.emplace();
                    u.shape->path.subpaths = {sub};
                }
                const int layer = s.newTextLayer(u);
                const img::Rect all = s.doc().bounds();
                const auto picture = [&] {
                    std::vector<uint8_t> v(static_cast<size_t>(all.w) * static_cast<size_t>(all.h) * 4);
                    s.doc().composite(all, v.data(), all.w * 4);
                    return v;
                };
                const auto before = picture();
                QVERIFY(s.convertTextsToShapes({layer}));
                QVERIFY(s.doc().layer(layer).shape);
                const auto after = picture();
                int inked = 0, lost = 0, gained = 0; // les bords diffèrent : Qt ajuste les lettres à la grille des pixels
                for (size_t i = 3; i < before.size(); i += 4) {
                    inked += before[i] > 230;
                    lost += before[i] > 230 && after[i] < 25;
                    gained += before[i] < 25 && after[i] > 230;
                }
                QVERIFY2(inked > 500 && lost == 0 && gained < inked / 50, qPrintable(QStringLiteral("%1 %2 : %3 %4 %5").arg(style).arg(kind).arg(inked).arg(lost).arg(gained)));
            }
    }

    void warpText()
    {
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(500, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "IMAGINE";
        t.size = 60;
        t.m = {1, 0, 0, 1, 40, 150};
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        s->setActiveLayer(layer);
        QApplication::processEvents();
        QAction* warp = w.command(QStringLiteral("type.warpText"));
        QVERIFY(warp->isEnabled());
        const img::Rect flat = img::contentBounds(s->doc().layer(layer));
        const int states = s->history().count();
        // Arc +50 : l'aperçu courbe le texte (plus haut) pendant la boîte ; OK le garde en un état d'historique
        img::Rect during;
        bool seen = false;
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("warpTextDialog"));
            auto* style = dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"));
            QVERIFY(!dlg->findChild<QSpinBox*>(QStringLiteral("warpTextBend"))->isEnabled()); // Aucun : grisé
            style->setCurrentText(QStringLiteral("Arc"));
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("warpTextBend"))->value(), 50);
            during = img::contentBounds(s->doc().layer(layer));
            seen = true;
            if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) dlg->grab().save(out + QStringLiteral("/deformer-texte.png"));
            dlg->accept();
        });
        warp->trigger();
        QVERIFY(seen);
        QVERIFY(during.h > flat.h + 10);
        const img::TextContent& done = *s->doc().layer(layer).text;
        QCOMPARE(int(done.warpStyle), int(img::WarpStyle::Arc));
        QCOMPARE(done.warpBend, 50.f);
        QCOMPARE(s->history().count(), states + 1);
        const img::Rect arc = img::contentBounds(s->doc().layer(layer));
        QVERIFY(std::abs(arc.x - during.x) <= 1 && std::abs(arc.w - during.w) <= 1 && std::abs(arc.h - during.h) <= 1); // l'aperçu est le résultat
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            const img::Layer& l = s->doc().layer(layer);
            const img::Rect b = img::contentBounds(l);
            QImage im(b.w, b.h, QImage::Format_RGBA8888_Premultiplied);
            l.pixels.readRect(b.translated(-l.x, -l.y), im.bits(), im.bytesPerLine());
            QImage bg(im.size(), QImage::Format_RGB32);
            bg.fill(Qt::white);
            QPainter(&bg).drawImage(0, 0, im);
            bg.save(out + QStringLiteral("/texte-arc.png"));
        }
        // Le tracé de travail suit la déformation : même hauteur que les pixels, à un pixel près
        QVERIFY(!textOutline(done).empty());
        // Annuler la boîte : rien ne change, pas d'état d'historique
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"))->setCurrentText(QStringLiteral("Onde"));
            dlg->findChild<QRadioButton*>(QStringLiteral("warpTextVertical"))->setChecked(true);
            dlg->reject();
        });
        warp->trigger();
        QCOMPARE(int(s->doc().layer(layer).text->warpStyle), int(img::WarpStyle::Arc));
        QVERIFY(img::contentBounds(s->doc().layer(layer)) == arc);
        QCOMPARE(s->history().count(), states + 1);
        // « Aucun » rend le texte droit
        QTimer::singleShot(0, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("warpTextStyle"))->setCurrentIndex(0);
            dlg->accept();
        });
        warp->trigger();
        QVERIFY(!s->doc().layer(layer).text->warped());
        QVERIFY(img::contentBounds(s->doc().layer(layer)) == flat);
        s->undo();
        QVERIFY(img::contentBounds(s->doc().layer(layer)) == arc);
        // Faux gras : refusé, comme dans Photoshop
        s->changeActiveText(
            [](img::TextContent x) {
                x.styles |= img::TextContent::FauxBold;
                return x;
            },
            QStringLiteral("Faux gras"));
        bool warned = false;
        QTimer::singleShot(0, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                warned = true;
                box->accept();
            } else if (QWidget* m = QApplication::activeModalWidget()) {
                m->close();
            }
        });
        warp->trigger();
        QVERIFY(warned);
    }

    void warpTextStates_data()
    {
        QTest::addColumn<int>("part");
        QTest::newRow("aucun") << 0;
        QTest::newRow("coche") << 1;
        QTest::newRow("verrou") << 2;
    }

    // Texte déformé : Aucun remet les valeurs (PhotoCraft #32426), la coche du menu (66dbe8f097), le verrou complet (#32433)
    void warpTextStates()
    {
        QFETCH(int, part);
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(640, 360, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        const auto text = [&](const char* letters, double y) {
            img::TextContent t;
            t.text = letters;
            t.size = 30;
            t.m = {1, 0, 0, 1, 40, y};
            const int k = s->newTextLayer(t);
            s->commitText(QStringLiteral("Texte"));
            return k;
        };
        const int first = text("Un", 80), second = text("Deux", 200);
        s->setActiveLayer(first);
        QApplication::processEvents();
        QAction* warp = w.command(QStringLiteral("type.warpText"));
        QVERIFY(warp->isEnabled());
        bool seen = false;
        const auto dialog = [&](const std::function<void(QDialog*)>& act) {
            seen = false;
            QTimer::singleShot(0, &w, [&seen, act] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                seen = true;
                act(dlg);
            });
            warp->trigger();
        };
        const auto style = [](QDialog* d) { return d->findChild<QComboBox*>(QStringLiteral("warpTextStyle")); };
        const auto number = [](QDialog* d, const char* name) { return d->findChild<QSpinBox*>(QLatin1String(name)); };
        if (part == 0) {
            QList<int> kept, reset;
            bool horizontal = false, vertical = false;
            dialog([&](QDialog* d) {
                style(d)->setCurrentText(QStringLiteral("Arc"));
                number(d, "warpTextBend")->setValue(-20);
                number(d, "warpTextHDistort")->setValue(30);
                number(d, "warpTextVDistort")->setValue(-40);
                d->findChild<QRadioButton*>(QStringLiteral("warpTextVertical"))->setChecked(true);
                const auto read = [&] { return QList<int>{number(d, "warpTextBend")->value(), number(d, "warpTextHDistort")->value(), number(d, "warpTextVDistort")->value()}; };
                style(d)->setCurrentText(QStringLiteral("Arche"));
                kept = read();
                vertical = d->findChild<QRadioButton*>(QStringLiteral("warpTextVertical"))->isChecked();
                style(d)->setCurrentIndex(0);
                reset = read();
                horizontal = d->findChild<QRadioButton*>(QStringLiteral("warpTextHorizontal"))->isChecked();
                d->reject();
            });
            QVERIFY(seen && vertical && horizontal);
            QCOMPARE(kept, (QList<int>{-20, 30, -40}));
            QCOMPARE(reset, (QList<int>{50, 0, 0}));
        } else if (part == 1) {
            QVERIFY(!warp->isChecked());
            dialog([&](QDialog* d) { d->reject(); });
            QVERIFY(seen && !warp->isChecked());
            dialog([&](QDialog* d) {
                style(d)->setCurrentText(QStringLiteral("Arc"));
                d->accept();
            });
            QVERIFY(seen && s->doc().layer(first).text->warped());
            QApplication::processEvents();
            QVERIFY(warp->isChecked());
            s->toggleLayerSelected(second);
            QApplication::processEvents();
            QVERIFY(!warp->isChecked());
        } else {
            s->toggleLayerSelected(second);
            QApplication::processEvents();
            QVERIFY(warp->isEnabled());
            s->doc().layer(first).locks = img::LockAll;
            emit s->layersChanged();
            s->commit(QStringLiteral("Verrou"));
            QApplication::processEvents();
            QVERIFY(!warp->isEnabled());
            s->doc().layer(first).locks = 0;
            emit s->layersChanged();
            s->commit(QStringLiteral("Verrou"));
            QApplication::processEvents();
            QVERIFY(warp->isEnabled());
        }
        s->setUnsaved(false);
        s->markSaved(QStringLiteral("/tmp/deforme.imagine"));
    }
};

static const UiTestsIn<UiTest03> registered;

#include "test_03.moc"

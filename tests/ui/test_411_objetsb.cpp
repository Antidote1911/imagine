#include "common.h"

// Règles reprises de PhotoCraft : début d'un plan vidéo, segments avec la Conversion de point
class UiTest411ObjetsB : public UiTests {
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
    static void drag(CanvasWidget* c, const std::vector<QPointF>& points, Qt::KeyboardModifiers mods = Qt::NoModifier, Qt::KeyboardModifiers later = Qt::NoModifier)
    {
        send(c, QEvent::MouseMove, points.front(), mods);
        send(c, QEvent::MouseButtonPress, points.front(), mods);
        for (size_t i = 1; i < points.size(); ++i) send(c, QEvent::MouseMove, points[i], mods | later);
        send(c, QEvent::MouseButtonRelease, points.back(), mods | later);
    }

private slots:
    // Avant le début de son plan, un calque vidéo ne se peint ni ne se remplit, et la barre d'état le dit (PhotoCraft 5e7375a4d4)
    void beforeVideoClip()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(60, 60, true);
        Session* s = c->session();
        w.command(QStringLiteral("layer.videoLayers.newBlankVideoLayer"))->trigger();
        QVERIFY(img::isVideo(*s->doc().activeLayer()));
        auto later = std::make_shared<img::VideoData>(*s->doc().activeLayer()->video);
        later->start = 2;
        s->doc().activeLayer()->video = later;
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineProps(d, {.duration = 4}); }));
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 3); }));
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 1); }));
        auto* raster = w.command(QStringLiteral("layer.videoLayers.rasterize"));
        QTRY_VERIFY(!raster->isEnabled());
        QSignalSpy refused(s, &Session::refused);
        const int at = s->history().index();
        QVERIFY(!s->fill(img::ToolColor(img::Rgba8{200, 0, 0, 255}), {}, QStringLiteral("Remplir")));
        QCOMPARE(refused.count(), 1);
        QCOMPARE(refused.last().first().toString(), QString::fromStdString(img::beforeClipRefusal()));
        w.setTool(Tool::Brush);
        drag(c, {{20, 20}, {30, 30}});
        QCOMPARE(refused.count(), 2);
        QCOMPARE(s->history().index(), at);
        QCOMPARE(s->doc().activeLayer()->pixelAt(20, 20).a, 0);
        QVERIFY(s->changeTimeline([](img::Document& d) { return img::setTimelineFrame(d, 2); }));
        QTRY_VERIFY(raster->isEnabled());
        drag(c, {{20, 20}, {30, 30}});
        QCOMPARE(refused.count(), 2);
        QCOMPARE(s->history().index(), at + 1);
        QVERIFY(s->doc().activeLayer()->pixelAt(20, 20).a > 0);

        // Vidéo modifiée masquée : le calque ne montre plus ses images, la retouche se perdrait (PhotoCraft #30675)
        auto* altered = w.command(QStringLiteral("layer.videoLayers.showAlteredVideo"));
        altered->trigger();
        QCOMPARE(s->doc().activeLayer()->pixelAt(20, 20).a, 0);
        const int hidden = s->history().index();
        drag(c, {{40, 40}, {50, 50}});
        QCOMPARE(refused.count(), 3);
        QCOMPARE(s->history().index(), hidden);
        altered->trigger();
        QVERIFY(s->doc().activeLayer()->pixelAt(20, 20).a > 0);
        drag(c, {{40, 40}, {50, 50}});
        QCOMPARE(refused.count(), 3);
        QVERIFY(s->doc().activeLayer()->pixelAt(40, 40).a > 0);
    }

    // Conversion de point : un segment droit se tire seul quand rien n'est choisi, avec tout le tracé quand tout l'est
    // (PhotoCraft #12741) ; Alt prend le sous-tracé et en glisse une copie (#12742)
    void convertPointSegments()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        img::Path path;
        img::Subpath square, line, curve;
        for (const auto& [x, y] : {std::pair{50., 100.}, {150., 100.}, {150., 200.}, {50., 200.}}) square.knots.push_back(img::Knot::corner(x, y));
        square.closed = true;
        for (const auto& [x, y] : {std::pair{200., 60.}, {350., 60.}}) line.knots.push_back(img::Knot::corner(x, y));
        curve.knots = {img::Knot::corner(200, 200), img::Knot::corner(350, 200)};
        curve.knots[0].out = {230, 260};
        curve.knots[1].in = {320, 260};
        path.subpaths = {square, line, curve};
        s->newPath(QStringLiteral("T"));
        *s->pathAt(0) = path;
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(0);
        w.setTool(Tool::ConvertPoint);
        const auto now = [&]() -> const img::Path& { return s->paths()[0].path; };
        const auto step = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const auto moved = [](img::Path p, const std::set<std::pair<int, int>>& which, double dx, double dy) {
            for (const auto& [si, ki] : which)
                for (img::Knot& k = p.subpaths[size_t(si)].knots[size_t(ki)]; img::PathPoint* q : {&k.anchor, &k.in, &k.out}) q->x += dx, q->y += dy;
            return p;
        };
        const auto same = [](const img::Path& a, const img::Path& b) {
            if (a.subpaths.size() != b.subpaths.size()) return false;
            for (size_t i = 0; i < a.subpaths.size(); ++i) {
                if (a.subpaths[i].knots.size() != b.subpaths[i].knots.size()) return false;
                for (size_t k = 0; k < a.subpaths[i].knots.size(); ++k) {
                    const img::Knot &x = a.subpaths[i].knots[k], &y = b.subpaths[i].knots[k];
                    for (const auto& [p, q] : {std::pair{x.anchor, y.anchor}, {x.in, y.in}, {x.out, y.out}})
                        if (std::abs(p.x - q.x) > 1e-3 || std::abs(p.y - q.y) > 1e-3) return false;
                }
            }
            return true;
        };
        std::set<std::pair<int, int>> all;
        for (int si = 0; si < 3; ++si)
            for (int ki = 0; ki < (si ? 2 : 4); ++ki) all.insert({si, ki});
        const int start = s->history().index();

        drag(c, {{50, 150}, {40, 150}, {30, 150}}); // le segment de fermeture
        QVERIFY(same(now(), moved(path, {{0, 3}, {0, 0}}, -20, 0)));
        QCOMPARE(step(), QStringLiteral("Faire glisser le segment"));
        drag(c, {{100, 200}, {100, 215}, {100, 220}}); // un autre, le premier encore choisi
        QCOMPARE(s->history().index(), start + 2);
        s->undo();
        s->undo();
        QVERIFY(same(now(), path));

        // Un segment courbe ne bouge pas, Maj non plus
        const double mid = 200 + 0.75 * 60;
        drag(c, {{275, mid}, {275, mid + 15}, {275, mid + 20}});
        drag(c, {{100, 200}, {100, 215}, {100, 220}}, Qt::ShiftModifier);
        QVERIFY(same(now(), path));
        QCOMPARE(s->history().index(), start);

        // Tous les points choisis : tout le tracé ; une partie seulement : rien
        drag(c, {{10, 10}, {380, 280}, {390, 290}}, Qt::ControlModifier);
        if (c->pathSelection().size() != all.size()) {
            w.setTool(Tool::DirectSelection);
            drag(c, {{10, 10}, {380, 280}, {390, 290}});
            w.setTool(Tool::ConvertPoint);
        }
        QCOMPARE(c->pathSelection(), all);
        drag(c, {{100, 200}, {100, 215}, {100, 220}});
        QVERIFY(same(now(), moved(path, all, 0, 20)));
        QCOMPARE(step(), QStringLiteral("Faire glisser les tracés"));
        QCOMPARE(c->pathSelection(), all);
        s->undo();
        const std::set<std::pair<int, int>> first{{0, 0}, {0, 1}, {0, 2}, {0, 3}}, copy{{3, 0}, {3, 1}, {3, 2}, {3, 3}};

        // Alt : un clic choisit le sous-tracé, un glisser en déplace une copie
        drag(c, {{100, 200}}, Qt::AltModifier);
        QCOMPARE(c->pathSelection(), first);
        QVERIFY(same(now(), path));
        QCOMPARE(s->history().index(), start);
        drag(c, {{100, 200}, {100, 215}, {100, 220}}); // une partie du tracé choisie : rien
        QVERIFY(same(now(), path));
        drag(c, {{100, 200}, {100, 215}, {100, 220}}, Qt::AltModifier);
        img::Path twice = path;
        twice.subpaths.push_back(moved(path, all, 0, 20).subpaths[0]);
        QVERIFY(same(now(), twice));
        QCOMPARE(c->pathSelection(), copy);
        QCOMPARE(s->history().index(), start + 1);
        s->undo();
        QVERIFY(same(now(), path));

        // Revenu à son départ, avec Ctrl enfoncée depuis aussi : pas de copie, la source reste choisie
        for (const Qt::KeyboardModifiers later : {Qt::KeyboardModifiers(Qt::NoModifier), Qt::KeyboardModifiers(Qt::ControlModifier)}) {
            drag(c, {{100, 200}, {100, 220}, {100, 200}}, Qt::AltModifier, later);
            QVERIFY(same(now(), path));
            QCOMPARE(c->pathSelection(), first);
            QCOMPARE(s->history().index(), start);
        }

        // Alt avec la Plume sur un segment ne copie rien
        w.setTool(Tool::Pen);
        drag(c, {{100, 200}, {100, 215}, {100, 220}}, Qt::AltModifier);
        QVERIFY(same(now(), path));
    }

    // Aligner sur : Sélection ou Canevas, un réglage commun au Déplacement et à Propriétés (PhotoCraft #10337, #10358)
    void alignToCanvas()
    {
        MainWindow w;
        w.resize(1700, 900);
        QVERIFY(shown(w));
        Session* s = w.newDocument(200, 100, false)->session();
        img::Document& d = s->doc();
        const auto square = [&](int x, int y) {
            s->addLayer();
            d.activeLayer()->pixels.fillRect({x, y, 10, 10}, {200, 0, 0, 255});
            s->commit(QStringLiteral("Carré"));
            return d.active();
        };
        const int a = square(40, 30), b = square(90, 60);
        const auto left = [&](int i) { return img::contentBounds(d.layer(i)).x; };
        s->setActiveLayer(a);
        s->selectLayerRange(b, {a, b});
        w.setTool(Tool::Move);
        w.command(QStringLiteral("window.panel.properties"))->setChecked(true);
        auto* bar = w.findChild<QMenu*>(QStringLiteral("moveAlignTo"));
        QVERIFY(bar);
        const auto canvasChosen = [&] { return bar->actions().at(1)->isChecked() && !bar->actions().at(0)->isChecked(); };
        // La page tient dans une fenêtre de 1300 px : sinon la barre d'options se cache tout entière
        w.resize(1300, 850);
        QTest::qWait(50);
        QWidget* fourth = w.findChild<QToolButton*>(QStringLiteral("moveAlign3"));
        QVERIFY2(fourth->isVisible(), qPrintable(QStringLiteral("%1 px").arg(fourth->parentWidget()->minimumSizeHint().width())));
        w.resize(1700, 900);
        const auto panel = [&] { return w.findChild<QComboBox*>(QStringLiteral("propertiesAlignTo")); };
        const auto inBar = [&] { return w.findChild<QToolButton*>(QStringLiteral("moveAlign3")); };
        const auto inPanel = [&] { return w.findChild<QToolButton*>(QStringLiteral("layer.align.leftEdges")); };
        QTRY_VERIFY(panel() && inPanel() && inPanel()->isEnabled());
        QVERIFY(!canvasChosen());
        inBar()->click();
        QCOMPARE((std::pair{left(a), left(b)}), (std::pair{40, 40}));
        s->undo();
        bar->actions().at(1)->trigger();
        QTRY_COMPARE(panel()->currentIndex(), 1);
        inPanel()->click();
        QCOMPARE((std::pair{left(a), left(b)}), (std::pair{0, 0}));
        s->undo();
        inBar()->click();
        QCOMPARE((std::pair{left(a), left(b)}), (std::pair{0, 0}));
        s->undo();
        // Le menu Calque garde sa règle : les calques entre eux
        w.command(QStringLiteral("layer.align.leftEdges"))->trigger();
        QCOMPARE((std::pair{left(a), left(b)}), (std::pair{40, 40}));
        s->undo();
        // Un seul calque : le canevas suffit, sauf si sa position est verrouillée
        s->setActiveLayer(b);
        QTRY_VERIFY(!w.command(QStringLiteral("layer.align.leftEdges"))->isEnabled());
        QTRY_VERIFY(inBar()->isEnabled() && inPanel() && inPanel()->isEnabled());
        inBar()->click();
        QCOMPARE(left(b), 0);
        s->undo();
        d.layer(b).locks = img::LockPosition;
        QVERIFY(!s->canAlign(true));
        d.layer(b).locks = 0;
        panel()->setCurrentIndex(0);
        QTRY_VERIFY(!inBar()->isEnabled());
        QVERIFY(!canvasChosen());
        // Les actions : la commande du menu, ou l'étape « alignToCanvas » de Photoshop, qui se relit d'un .atn et se rejoue
        s->setActiveLayer(a);
        s->selectLayerRange(b, {a, b});
        QTRY_VERIFY(inBar()->isEnabled());
        auto* actions = w.actionsPanel();
        const auto saved = actions->sets();
        const auto restore = qScopeGuard([&] { actions->stop(); actions->setSets(saved); });
        actions->setSets({img::ActionSet{"Essai", {img::Action{.name = "Aligner"}}}});
        actions->select({0, 0, -1});
        actions->startRecording();
        inBar()->click();
        s->undo();
        panel()->setCurrentIndex(1);
        for (int i = 0; i < 6; ++i) {
            w.findChild<QToolButton*>(QStringLiteral("moveAlign%1").arg(i))->click();
            s->undo();
        }
        panel()->setCurrentIndex(0);
        actions->stop();
        img::atn::Report out, in;
        const auto back = img::atn::read(img::atn::write(actions->sets(), out), in);
        QVERIFY(out.own.empty() && back.size() == 1 && back[0].actions.size() == 1);
        const auto& steps = back[0].actions[0].steps;
        std::vector<img::ActionStep> aligned;
        for (const img::ActionStep& step : steps) {
            const auto o = img::atn::op(step.values);
            if (step.command.starts_with("layer.align.")) {
                QVERIFY(aligned.empty() && step.command == "layer.align.leftEdges");
                aligned.push_back(step);
            } else if (o && o->kind == img::atn::Op::Kind::AlignCanvas) {
                QCOMPARE(o->v[0], double(aligned.size()) - 1);
                aligned.push_back(step);
            }
        }
        QCOMPARE(aligned.size(), size_t(7));
        QVERIFY(actions->playSteps({aligned[4]})); // les bords gauches, sur le canevas
        QCOMPARE((std::pair{left(a), left(b)}), (std::pair{0, 0}));
        s->undo();
        QVERIFY(actions->playSteps({aligned[6]}));
        QCOMPARE((std::pair{left(a), left(b)}), (std::pair{190, 190}));
        s->undo();
        // Un plan de travail : Sélection, grisé
        bar->actions().at(1)->trigger();
        QVERIFY(s->makeArtboard({0, 0, 60, 60}, QStringLiteral("Plan")) >= 0);
        QTRY_VERIFY(!bar->isEnabled());
        QVERIFY(!canvasChosen());
    }

    // Transformation manuelle et Options de transf. : un côté se prend de 1 à 12 pixels d'écran hors de sa ligne, une poignée à
    // 11, la rotation commence à 13 ; une boîte tordue ou trop petite garde ses zones (PhotoCraft #28327)
    void transformZones()
    {
        MainWindow w;
        w.resize(1600, 900);
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        if (std::abs(c->devicePixelRatioF() - 1) > 1e-3) QSKIP("mesuré à 100 %");
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 80, 200, 150}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.transformControls = true;
        const int steps = s->history().index();
        enum Zone { Scaled, Turned, Moved, Nothing };
        const TransformState& t = w.tools().transform;
        // Le geste, de `out` pixels hors du côté droit et `along` depuis son milieu, ou depuis le coin du bas
        const auto pull = [&](bool session, double zoom, double out, double along, bool corner = false) {
            c->zoomTo(zoom, c->fromDoc({300, 155}));
            if (session) w.command(QStringLiteral("edit.freeTransform"))->trigger();
            const QPointF from = c->fromDoc({300, corner ? 230. : 155.}) + QPointF(out, along);
            const auto mouse = [&](QEvent::Type type, QPointF p) {
                QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(c, &e);
            };
            mouse(QEvent::MouseMove, from);
            mouse(QEvent::MouseButtonPress, from);
            for (const double k : {0.5, 1.0}) mouse(QEvent::MouseMove, from + QPointF(-20, 30) * k);
            Zone z = Nothing;
            double sx = 1, sy = 1;
            if (c->isTransforming()) {
                sx = t.scaleX;
                sy = t.scaleY;
                z = std::abs(t.angle) > 0.5 ? Turned : std::abs(sx - 1) > 1e-6 || std::abs(sy - 1) > 1e-6 ? Scaled : Moved;
            }
            mouse(QEvent::MouseButtonRelease, from + QPointF(-20, 30));
            if (c->isTransforming()) c->cancelTransform();
            while (s->history().index() > steps) s->undo();
            return std::tuple(z, sx, sy);
        };
        const auto zone = [&](auto... a) { return std::get<0>(pull(a...)); };
        for (const bool session : {true, false})
            for (const double zoom : {1., 2.}) {
                QCOMPARE(zone(session, zoom, 1, 32), Scaled);
                QCOMPARE(zone(session, zoom, 12, 32), Scaled);
                QCOMPARE(zone(session, zoom, 13, 32), Turned);
                QCOMPARE(zone(session, zoom, 24, 32), Turned);
                QCOMPARE(zone(session, zoom, -10.5, 0), Scaled); // le milieu du côté, dedans
                QCOMPARE(zone(session, zoom, -4, 8), Scaled);
                QCOMPARE(zone(session, zoom, 4, 8, true), Scaled);
                QCOMPARE(zone(session, zoom, 13, 13, true), Turned);
                // Près du coin, les deux dimensions ; plus loin sur le côté, une seule
                w.tools().transform.link = true;
                const auto [z, sx, sy] = pull(session, zoom, 4, -8, true);
                QVERIFY(z == Scaled && std::abs(sy - 1) > 1e-6);
                if (session) {
                    QCOMPARE(zone(true, zoom, 0, 32), Moved); // la ligne
                    QCOMPARE(zone(true, zoom, -13, 0), Moved);
                    QCOMPARE(zone(true, zoom, 30, 32), Turned);
                }
            }
        // La poignée prise à côté d'elle ne saute pas sous le pointeur : 20 pixels de moins sur 200
        QVERIFY(std::abs(std::get<1>(pull(true, 1, 10, 32)) - 0.9) < 0.01);

        // Une boîte tordue : rien au-delà de sa petite poignée
        c->zoomTo(1, c->fromDoc({200, 155}));
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        const QPointF side = c->fromDoc({300, 155});
        QCOMPARE(c->transformHandleAt(side + QPointF(10, 32)), 3);
        QCOMPARE(c->transformHandleAt(side + QPointF(10, 0)), 3);
        w.tools().transform.makeQuad();
        (*w.tools().transform.quad)[2] += QPointF(40, 0);
        QCOMPARE(c->transformHandleAt(side + QPointF(10, 32)), -1);
        c->cancelTransform();
    }

    // Comparer avec l'original : un document converti n'a que la vue seule, et la vue choisie reste pour les autres (PhotoCraft #28254)
    void compareConverted()
    {
        using View = CanvasWidget::CompareView;
        QSettings().remove(QStringLiteral("compare/view"));
        QSettings().remove(QStringLiteral("dialogs/compareConvertedSkip"));
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(80, 60, true);
        QAction* compare = w.command(QStringLiteral("view.compareWithOriginal"));
        auto* list = w.findChild<OptionsBar*>()->findChild<QComboBox*>(QStringLiteral("compareView"));
        const auto open = [&](int i) { return (list->model()->index(i, 0).flags() & Qt::ItemIsEnabled) != 0; };
        const auto box = [&] { return w.findChild<QMessageBox*>(QStringLiteral("compareConverted")); };
        compare->trigger();
        QVERIFY(c->compareShown() == View::LeftRight && open(0) && open(1) && !box());
        compare->trigger();

        c->session()->doc().color.format.mode = img::ColorMode::Lab;
        compare->trigger();
        QVERIFY(c->comparing() && c->compareShown() == View::Single);
        QVERIFY(list->currentIndex() == 2 && !open(0) && !open(1) && open(2));
        QVERIFY(box() && box()->isVisible());
        box()->done(QMessageBox::Ok);
        QTRY_VERIFY(!box());
        c->setCompareView(View::TopBottom); // sans choix : rien n'est retenu
        QVERIFY(c->compareShown() == View::Single && CanvasWidget::compareView() == View::LeftRight);
        compare->trigger();
        compare->trigger(); // le message ne revient pas dans la séance
        QVERIFY(c->comparing() && !box());
        compare->trigger();

        // Le nombre de bits compte aussi ; Couleurs indexées et Bitmap n'ont jamais de vue divisée
        c->session()->doc().color.format = {img::ColorMode::Rgb, img::SampleType::U16};
        QVERIFY(c->compareConverted() && !c->compareSplits());
        c->session()->doc().color.format = c->session()->opened().color.format;
        QVERIFY(c->compareSplits());
        compare->trigger();
        QVERIFY(c->compareShown() == View::LeftRight && open(0));
        compare->trigger();
    }

    // Comparer avec l'original : sa barre des tâches, la seule, dont la liste suit celle de la barre d'options (PhotoCraft #28255)
    void compareTaskBar()
    {
        QSettings().remove(QStringLiteral("compare/view"));
        MainWindow w;
        w.resize(1200, 800);
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 120, true);
        QAction* bars = w.command(QStringLiteral("window.panel.contextualTaskBar"));
        if (!bars->isChecked()) bars->trigger();
        w.setTool(Tool::Brush);
        const auto bar = [&] {
            ContextTaskBar* found = nullptr;
            for (auto* b : c->findChildren<ContextTaskBar*>())
                if (b->isVisible()) found = b;
            return found;
        };
        QTRY_VERIFY(bar());
        const QString before = bar()->findChild<QToolButton*>()->objectName();
        QAction* compare = w.command(QStringLiteral("view.compareWithOriginal"));
        compare->trigger();
        QTRY_VERIFY(bar() && bar()->findChild<QComboBox*>(QStringLiteral("compareTaskBarView")));
        auto* mine = bar()->findChild<QComboBox*>(QStringLiteral("compareTaskBarView"));
        auto* other = w.findChild<OptionsBar*>()->findChild<QComboBox*>(QStringLiteral("compareView"));
        const auto pick = [](QComboBox* list, int i) {
            list->setCurrentIndex(i);
            emit list->activated(i);
        };
        QCOMPARE(mine->count(), 3);
        pick(mine, 1);
        QVERIFY(c->compareShown() == CanvasWidget::CompareView::TopBottom && other->currentIndex() == 1);
        pick(other, 2);
        QVERIFY(c->compareShown() == CanvasWidget::CompareView::Single && mine->currentIndex() == 2);
        pick(mine, 0);
        QCOMPARE(other->currentIndex(), 0);
        // De gauche à droite : la liste, ⋯, Terminé
        auto* more = bar()->findChild<QToolButton*>(QStringLiteral("compareTaskBarMore"));
        auto* done = bar()->findChild<QToolButton*>(QStringLiteral("compareTaskBarDone"));
        QVERIFY(more && done && mine->x() < more->x() && more->x() < done->x());
        QCOMPARE(bar()->findChild<QMenu*>(QStringLiteral("compareTaskBarMenu"))->actions().front()->text(), QStringLiteral("Plus de propriétés"));
        QTest::mouseClick(done, Qt::LeftButton);
        QTRY_VERIFY(!c->comparing());
        QCOMPARE(w.tools().tool, Tool::Brush);
        QTRY_VERIFY(bar() && !bar()->findChild<QComboBox*>(QStringLiteral("compareTaskBarView")));
        QCOMPARE(bar()->findChild<QToolButton*>()->objectName(), before);
        // Masquée, elle le reste ; la comparaison continue
        compare->trigger();
        QTRY_VERIFY(bar());
        bars->trigger();
        QVERIFY(c->comparing() && !bar());
        bars->trigger();
        QTRY_VERIFY(bar());
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->comparing());
    }

    // Journal des mesures : une colonne par point choisi, même sans valeur ; un point ôté garde la sienne (PhotoCraft #30793)
    void measurementColumns()
    {
        img::MeasurementLog log;
        const img::Document doc(20, 20);
        QTemporaryDir dir;
        MeasurementLogPanel panel(&log, dir.filePath(QStringLiteral("m.json")));
        QCOMPARE(panel.table()->columnCount(), 0);
        QVERIFY(log.record(doc, "Image", "08:00", {}, img::MeasureSource::Selection).empty());
        panel.refresh();
        QCOMPARE(panel.table()->columnCount(), img::kDataPointCount);
        const auto at = [&](img::DataPoint p) {
            for (int i = 0; i < panel.table()->columnCount(); ++i)
                if (panel.table()->horizontalHeaderItem(i)->text() == QString::fromStdString(img::dataPointName(p))) return i;
            return -1;
        };
        QVERIFY(panel.table()->item(0, at(img::DataPoint::Length))->text().isEmpty());
        QCOMPARE(QString::fromStdString(log.csv()).section(u'\n', 0, 0).count(u','), img::kDataPointCount - 1);
        QCOMPARE(panel.table()->item(0, at(img::DataPoint::Histogram))->toolTip(), QStringLiteral("Contient un histogramme"));
        log.rows[0].values.erase(img::DataPoint::Histogram);
        panel.refresh();
        QVERIFY(panel.table()->item(0, at(img::DataPoint::Histogram))->toolTip().isEmpty());
        img::Document odd(20, 20); // une échelle non valable n'a pas de facteur
        odd.scale.logicalLength = 0;
        QVERIFY(log.record(odd, "Image", "08:00", {}, img::MeasureSource::Selection).empty());
        QVERIFY(log.rows[0].values.contains(img::DataPoint::ScaleFactor) && !log.rows[1].values.contains(img::DataPoint::ScaleFactor));
        log.dataPoints[size_t(img::DataPoint::Angle)] = log.dataPoints[size_t(img::DataPoint::Area)] = false;
        panel.refresh();
        QVERIFY(at(img::DataPoint::Angle) < 0 && at(img::DataPoint::Area) >= 0);
        log.rows.clear();
        QVERIFY(log.columns().empty());
    }

    // Une vignette montre un seul carreau, dans sa forme et centré ; un champ fermé reste rempli (PhotoCraft #31105)
    void patternThumbnailShape()
    {
        const auto make = [](int w, int h) {
            img::Pattern p;
            p.name = "Essai", p.width = w, p.height = h;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (uint8_t v : {uint8_t(x < w / 2 ? 255 : 0), uint8_t(0), uint8_t(x < w / 2 ? 0 : 255), uint8_t(255)}) p.rgba.push_back(v);
            return p;
        };
        const auto image = [&](int w, int h, bool tiled = false) { return patternIcon(make(w, h), QSize(64, 64), tiled).pixmap(QSize(64, 64), 1.0).toImage(); };
        const auto covered = [](const QImage& im) {
            QRect r;
            for (int y = 0; y < im.height(); ++y)
                for (int x = 0; x < im.width(); ++x)
                    if (im.pixelColor(x, y).alpha()) r |= QRect(x, y, 1, 1);
            return r;
        };
        QCOMPARE(covered(image(16, 1)), QRect(0, 30, 64, 4));
        QCOMPARE(covered(image(10, 40)), QRect(24, 0, 16, 64));
        QCOMPARE(covered(image(1000, 2)).height(), 1);
        for (int side : {20, 64, 300}) {
            const QImage im = image(side, side);
            QCOMPARE(covered(im), im.rect());
            QCOMPARE(im.pixelColor(31, 40), QColor(Qt::red));
            QCOMPARE(im.pixelColor(32, 40), QColor(Qt::blue)); // une seule fois, pas répété
            QCOMPARE(im.pixelColor(63, 63), QColor(Qt::blue));
        }
        QCOMPARE(covered(image(16, 2, true)), QRect(0, 0, 64, 64));
    }

    // Éditeur de contour : la courbe suit dans le style, Enregistrer… propose « Sans titre.shc » et n'écrit qu'elle ; Annuler rend
    // le contour d'avant (PhotoCraft #30621)
    void contourEditor()
    {
        ContourLibrary& library = ContourLibrary::instance();
        library.reset();
        LayerStyleDialog dlg(nullptr, LayerStyleDialog::State{}, img::FxKind::DropShadow, [](const LayerStyleDialog::State&) {});
        dlg.show();
        dlg.showEffect(img::FxKind::DropShadow, true);
        const auto visible = [&]<class T>(const char* name, T*) {
            T* found = nullptr;
            for (T* one : dlg.findChildren<T*>(QLatin1String(name)))
                if (one->isVisible()) found = one;
            return found;
        };
        QToolButton* modify = nullptr;
        QTRY_VERIFY((modify = visible("effectContourEdit", static_cast<QToolButton*>(nullptr))));
        auto* combo = visible("effectContour", static_cast<QComboBox*>(nullptr));
        const int standard = int(img::builtinContours().size());
        QCOMPARE(combo->currentIndex(), 0);
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.shc"));
        const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
        QString offered, failed;
        bool accept = false;
        const auto drive = [&] {
            QTimer::singleShot(0, &dlg, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d || d->objectName() != QLatin1String("contourEditor")) return void(failed = QStringLiteral("pas d'éditeur"));
                auto* curve = static_cast<CurveEditor*>(d->findChild<QWidget*>(QStringLiteral("contourCurve")));
                QTest::mouseClick(curve, Qt::LeftButton, {}, QPoint(100, 100)); // un point sur la courbe
                if (curve->points().size() != 3) failed = QStringLiteral("point");
                d->findChild<QDoubleSpinBox*>(QStringLiteral("contourInput"))->setValue(40);
                d->findChild<QDoubleSpinBox*>(QStringLiteral("contourOutput"))->setValue(80);
                d->findChild<QCheckBox*>(QStringLiteral("contourCorner"))->setChecked(true);
                if (dlg.current()->contour.points.size() != 3 || !dlg.current()->contour.corner(1)) failed = QStringLiteral("le style ne suit pas");
                if (!accept) {
                    QTimer::singleShot(0, d, [&] {
                        auto* files = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                        if (!files) return void(failed = QStringLiteral("pas de fichier"));
                        offered = QFileInfo(files->selectedFiles().value(0)).fileName();
                        files->selectFile(path);
                        files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(path);
                        static_cast<QDialog*>(files)->done(QDialog::Accepted);
                    });
                    d->findChild<QPushButton*>(QStringLiteral("contourSave"))->click();
                }
                accept ? d->accept() : d->reject();
            });
            modify->click();
        };
        drive();
        QCOMPARE(failed, QString());
        QCOMPARE(offered, QStringLiteral("Sans titre.shc"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray data = file.readAll();
        const auto read = img::psd::readShc({reinterpret_cast<const uint8_t*>(data.constData()), size_t(data.size())});
        QCOMPARE(int(read.contours.size()), 1);
        QCOMPARE(QString::fromStdString(read.contours[0].name), QStringLiteral("Personnalisé"));
        QVERIFY(read.contours[0].points.size() == 3 && read.contours[0].corner(1) && !read.contours[0].corner(0));
        QVERIFY(library.contours().empty()); // la bibliothèque n'en sait rien
        QVERIFY(dlg.current()->contour.linear() && combo->currentIndex() == 0 && combo->count() == standard);
        accept = true;
        drive();
        QCOMPARE(failed, QString());
        QCOMPARE(combo->currentIndex(), standard); // une ligne à elle
        QCOMPARE(combo->currentText(), QStringLiteral("Personnalisé"));
        // Dans la bibliothèque, elle s'y reconnaît
        QVERIFY(library.add(dlg.current()->contour));
        QCOMPARE(combo->count(), standard + 1);
        QCOMPARE(combo->currentIndex(), standard);
        library.reset();
    }
};
static const UiTestsIn<UiTest411ObjetsB> registered;
#include "test_411_objetsb.moc"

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
};
static const UiTestsIn<UiTest411ObjetsB> registered;
#include "test_411_objetsb.moc"

#include "common.h"

class UiTest02 : public UiTests {
    Q_OBJECT
private slots:
    // Copier sans sélection prend les calques entiers (PhotoCraft #29629, #29650, #29661, #29692)
    void copyWholeLayers()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto names = [](Session* s) {
            QStringList out;
            for (const img::Layer& l : s->doc().layers()) out << QString::fromStdString(l.name);
            return out;
        };
        const auto ink = [](Session* s) { return toQRect(img::contentBounds(*s->doc().activeLayer())); };
        const auto label = [](Session* s) { return s->history().label(s->history().index()); };
        auto* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        const std::string ground = s->doc().layer(0).name;
        const int blue = s->doc().addLayer("Bleu");
        {
            img::Layer& l = s->doc().layer(blue);
            l.pixels.fillRect({60, 30, 20, 20}, {0, 0, 255, 255});
            l.opacity = 128;
            l.blend = img::BlendMode::Multiply;
        }
        s->doc().setActive(blue);
        s->commit(QStringLiteral("Bleu"));
        c->fitToWindow();
        QVERIFY(w.command(QStringLiteral("edit.copy"))->isEnabled() && !w.command(QStringLiteral("edit.cut"))->isEnabled());
        run("edit.copy");
        run("edit.paste");
        QCOMPARE(names(s), QStringList({QString::fromStdString(ground), QStringLiteral("Bleu"), QStringLiteral("Bleu")}));
        QCOMPARE(s->doc().active(), 2);
        QCOMPARE(ink(s), QRect(40, 30, 20, 20)); // au milieu de la zone de travail
        QVERIFY(s->doc().activeLayer()->opacity == 128 && s->doc().activeLayer()->blend == img::BlendMode::Multiply);
        QCOMPARE(label(s), QStringLiteral("Dupliquer le calque"));
        // En place, il reste où il était
        run("edit.pasteSpecial.pasteInPlace");
        QCOMPARE(ink(s), QRect(60, 30, 20, 20));
        s->undo();
        s->undo();
        // Un calque verrouillé garde son verrou ; Coller dedans le refuse, un calque entier n'étant pas des pixels
        s->setLayerLocks(1, img::LockAll);
        run("edit.copy");
        run("edit.paste");
        QVERIFY(s->doc().activeLayer()->locks & img::LockAll);
        s->undo();
        s->setLayerLocks(1, 0);
        s->combineSelection(img::Mask::rect(100, 80, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        QVERIFY(!w.command(QStringLiteral("edit.pasteSpecial.pasteInto"))->isEnabled() && !w.command(QStringLiteral("edit.pasteSpecial.pasteOutside"))->isEnabled());
        s->undo();
        // L'arrière-plan devient un calque ordinaire de son nom
        s->setActiveLayer(0);
        run("edit.copy");
        run("edit.paste");
        QCOMPARE(names(s), QStringList({QString::fromStdString(ground), QString::fromStdString(ground), QStringLiteral("Bleu")}));
        QVERIFY(!s->doc().layer(1).background && s->doc().layer(1).locks == 0 && s->doc().layer(0).background);
        s->undo();
        // Plusieurs calques, dans leur ordre ; dans un autre document, le calque seul va au milieu de la sélection
        s->setLayerSelection({0, 1}, 1);
        run("edit.copy");
        run("edit.paste");
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(label(s), QStringLiteral("Coller"));
        s->undo();
        s->setLayerSelection({1}, 1);
        run("edit.copy");
        Session* other = w.newDocument(90, 60, false)->session();
        other->combineSelection(img::Mask::rect(90, 60, {0, 0, 40, 30}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        run("edit.paste");
        QCOMPARE(other->doc().layerCount(), 2);
        QCOMPARE(ink(other), QRect(10, 5, 20, 20));
        QVERIFY(!other->doc().hasSelection() && other->doc().activeLayer()->opacity == 128);
        other->undo();
        QVERIFY(other->doc().hasSelection());
        // Dans un masque ciblé et montré, ce sont ses pixels ; sans l'affichage du masque, le calque entier (PhotoCraft #22344)
        other->deselect();
        other->doc().addLayer("Masqué");
        other->commit(QStringLiteral("Masqué"));
        run("layer.layerMask.revealAll");
        QVERIFY(other->editingMask());
        run("edit.paste");
        QCOMPARE(other->doc().layerCount(), 3);
        other->undo();
        other->setMaskView(1);
        run("edit.paste");
        QCOMPARE(other->doc().layerCount(), 2);
        // Un texte copié entier reste un texte
        other->deselect(); // le collage dans un masque laisse sa sélection
        img::TextContent t;
        t.text = "abc";
        t.size = 20;
        t.m = {1, 0, 0, 1, 20, 40};
        other->newTextLayer(t);
        other->commitText(QStringLiteral("Texte"));
        run("edit.copy");
        run("edit.paste");
        QVERIFY(other->doc().layerCount() == 4 && other->doc().activeLayer()->text && other->doc().activeLayer()->text->text == "abc");
        // Des pixels sélectionnés se collent comme avant
        other->setActiveLayer(0);
        other->doc().layer(0).pixels.fillRect({0, 0, 90, 60}, {255, 0, 0, 255});
        other->commit(QStringLiteral("Rouge"));
        other->combineSelection(img::Mask::rect(90, 60, {5, 5, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        run("edit.copy");
        run("edit.paste");
        QCOMPARE(label(other), QStringLiteral("Coller"));
        QCOMPARE(ink(other).size(), QSize(10, 10));
    }

    // En mode Forme, un trait parti d'un bout de la forme ouverte la prolonge ; ailleurs, ou sur une forme verrouillée, il fait son
    // propre calque (PhotoCraft #33954)
    void freeformContinuesShape()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, true);
        auto* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::FreeformPen);
        w.tools().penShape = true;
        w.tools().shape.newLayer = true;
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc(a).toPoint());
            QTest::mouseMove(c, c->fromDoc((a + b) / 2).toPoint());
            QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc(b).toPoint());
        };
        drag({40, 100}, {180, 100});
        const int layers = s->doc().layerCount(), step = s->history().index();
        const auto path = [&] { return s->doc().activeLayer()->vmask->path; };
        QVERIFY(s->doc().activeLayer()->shape);
        const img::Path before = path();
        QCOMPARE(before.subpaths.size(), size_t(1));
        drag({180, 100}, {180, 30});
        QCOMPARE(s->doc().layerCount(), layers);
        QCOMPARE(s->history().index(), step + 1);
        QCOMPARE(path().subpaths.size(), size_t(1));
        QCOMPARE(path().subpaths[0].knots.size(), size_t(3));
        QVERIFY(!path().subpaths[0].closed);
        s->undo();
        QVERIFY(path() == before);
        s->setLayerLocks(s->doc().active(), img::LockAll);
        drag({180, 100}, {180, 30});
        QCOMPARE(s->doc().layerCount(), layers + 1);
    }

    void freeformContinuation()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, true);
        auto* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::FreeformPen);
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            QTest::mouseMove(c, (a + b) / 2);
            QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        };
        drag(at(40, 100), at(180, 100));
        QCOMPARE(s->paths().size(), size_t(1));
        const auto path = [&]() -> const img::Path& { return s->paths().front().path; };
        const auto original = path();
        QCOMPARE(original.subpaths.size(), size_t(1));
        QCOMPARE(original.subpaths.front().knots.size(), size_t(2));
        QCOMPARE(original.subpaths.front().knots.back().anchor, (img::PathPoint{180, 100}));
        const int before = s->history().index();
        // Le premier point se reprend aussi, et un bout non sélectionné ; le sous-tracé est alors retourné (PhotoCraft #33227)
        drag(at(40, 100), at(20, 40));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(path().subpaths.size(), size_t(1));
        {
            const auto& turned = path().subpaths.front().knots;
            QCOMPARE(turned.size(), size_t(3));
            QCOMPARE(turned[0].anchor, (img::PathPoint{180, 100}));
            QCOMPARE(turned[0].out, original.subpaths.front().knots[1].in);
            QCOMPARE(turned[1].anchor, (img::PathPoint{40, 100}));
            QCOMPARE(turned[2].anchor, (img::PathPoint{20, 40}));
        }
        s->undo();
        // Revenu tout près de son départ, le trait reste à part
        drag(at(180, 100), at(182, 101));
        QCOMPARE(path().subpaths.size(), size_t(2));
        s->undo();
        QVERIFY(path() == original);
        // Échap cache les points, un nouveau tracé les remontre ; deux Échap de suite quittent le tracé, sans étape (PhotoCraft #33955)
        {
            const auto shown = [&] { return c->grab(QRect(at(180, 100) - QPoint(6, 6), QSize(13, 13))).toImage(); };
            const int step = s->history().index();
            const QImage points = shown();
            QTest::keyClick(c, Qt::Key_Escape);
            QCOMPARE(s->activePath(), 0);
            const QImage bare = shown();
            QVERIFY(bare != points);
            QCOMPARE(s->history().index(), step);
            drag(at(40, 160), at(100, 190));
            QCOMPARE(s->history().index(), step + 1);
            QVERIFY(shown() != bare);
            QTest::keyClick(c, Qt::Key_Escape);
            QCOMPARE(s->activePath(), 0);
            QTest::keyClick(c, Qt::Key_Escape);
            QCOMPARE(s->activePath(), -1);
            QCOMPARE(s->history().index(), step + 1);
            s->undo();
            s->setActivePath(0);
            QVERIFY(path() == original);
        }
        QTest::mouseClick(c, Qt::LeftButton, Qt::ControlModifier, at(100, 100));
        QVERIFY(c->pathSelection().count({0, 1}));
        const QPoint end = at(180, 100);
        QEnterEvent enter(end, end, c->mapToGlobal(end));
        QApplication::sendEvent(c, &enter);
        QTest::keyRelease(c, Qt::Key_Control, Qt::NoModifier); // Ctrl du clic
        QTest::mouseMove(c, end - QPoint(30, 30));
        const auto nib = [&](bool resumes) { return paintcursors::iconAt(QLatin1String(toolInfo(Tool::FreeformPen).icon), {2.2, 21.8}, c->devicePixelRatioF(), resumes ? paintcursors::Mark::Continue : paintcursors::Mark::None); };
        QCOMPARE(c->cursor(), nib(false));
        QTest::mouseMove(c, end);
        QCOMPARE(c->cursor(), nib(true));
        drag(at(180, 100), at(270, 50));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(path().subpaths.size(), size_t(1));
        const auto& joined = path().subpaths.front().knots;
        QCOMPARE(joined.size(), size_t(3));
        QCOMPARE(joined[0], original.subpaths.front().knots[0]);
        QCOMPARE(joined[1].in, original.subpaths.front().knots[1].in);
        QCOMPARE(joined[1].out, joined[1].anchor);
        QCOMPARE(joined[2].anchor, (img::PathPoint{270, 50}));
        s->undo();
        QVERIFY(path() == original);
        drag(at(195, 110), at(270, 50));
        QCOMPARE(path().subpaths.size(), size_t(2));
        s->undo();
        QTest::mousePress(c, Qt::LeftButton, {}, at(50, 50));
        QTest::mouseMove(c, at(95, 50));
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(100, 70));
        QVERIFY(path() == original);
        QCOMPARE(s->history().index(), before);
        // Le seuil de fermeture est un carré de trois pixels écran, même à fort grossissement.
        for (const double zoom : {1., 2.}) {
            c->zoomTo(zoom, c->rect().center());
            c->centerOn({160, 110});
            const QPoint start = at(75, 50);
            for (const auto delta : {QPoint(3, 3), QPoint(4, 0), QPoint(0, -4)}) {
                QTest::mousePress(c, Qt::LeftButton, {}, start);
                QTest::mouseMove(c, start + QPoint(40, 0));
                QTest::mouseMove(c, start + QPoint(40, 40));
                QTest::mouseMove(c, start + QPoint(0, 40));
                QTest::mouseRelease(c, Qt::LeftButton, {}, start + delta);
                QCOMPARE(path().subpaths.size(), size_t(2));
                QCOMPARE(path().subpaths.back().closed, delta == QPoint(3, 3));
                s->undo();
            }
        }
    }

    void curvaturePen()
    {
        MainWindow w;
        w.resize(1430, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, true);
        auto* s = c->session();
        c->zoomActual();
        c->centerOn({160, 110});
        w.setTool(Tool::CurvaturePen);
        w.tools().penShape = false;
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y) { QTest::mouseClick(c, Qt::LeftButton, {}, at(x, y)); };
        const auto drag = [&](QPoint a, QPoint b) {
            QTest::mousePress(c, Qt::LeftButton, {}, a);
            QTest::mouseMove(c, b);
            QTest::mouseRelease(c, Qt::LeftButton, {}, b);
        };
        const auto path = [&]() -> const img::Path& { return s->paths().front().path; };
        click(20, 150);
        click(100, 40);
        click(180, 150);
        click(260, 60);
        QCOMPARE(s->paths().size(), size_t(1));
        const auto start = path().subpaths.front().knots;
        QCOMPARE(start.size(), size_t(4));
        const auto checkEnd = [](img::PathPoint p, img::PathPoint h, img::PathPoint aim, img::PathPoint next) {
            const double x = h.x - p.x, y = h.y - p.y;
            QVERIFY(std::abs(std::hypot(x, y) * 3 - std::hypot(next.x - p.x, next.y - p.y)) < 1e-8);
            QVERIFY(std::abs(x * (aim.y - p.y) - y * (aim.x - p.x)) < 1e-8);
            QVERIFY(x * (aim.x - p.x) + y * (aim.y - p.y) > 0);
        };
        checkEnd(start[0].anchor, start[0].out, start[1].in, start[1].anchor);
        checkEnd(start[3].anchor, start[3].in, start[2].out, start[2].anchor);
        QCOMPARE(start[0].in, start[0].anchor);
        QCOMPARE(start[3].out, start[3].anchor);
        drag(at(260, 60), at(250, 70));
        QCOMPARE(path().subpaths.front().knots.size(), size_t(4));
        QCOMPARE(path().subpaths.front().knots[3].anchor, (img::PathPoint{250, 70}));
        QVERIFY(path().subpaths.front().knots[2].in != start[2].in);
        click(20, 150);
        QVERIFY(path().subpaths.front().closed);
        const auto loop = path();
        const int before = s->history().index();
        drag(at(100, 40), at(90, 30));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(path().subpaths.size(), size_t(1));
        const auto& moved = path().subpaths.front().knots;
        QCOMPARE(moved[1].anchor, (img::PathPoint{90, 30}));
        QVERIFY(moved[0].out != loop.subpaths.front().knots[0].out);
        QVERIFY(moved[2].in != loop.subpaths.front().knots[2].in);
        s->undo();
        QVERIFY(path() == loop);
        // Ctrl active temporairement la Sélection directe. Les tangentes des voisins restent en place.
        QTest::mousePress(c, Qt::LeftButton, Qt::ControlModifier, at(100, 40));
        QTest::mouseMove(c, at(90, 30));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(90, 30));
        const auto& direct = path().subpaths.front().knots;
        QCOMPARE(direct[1].anchor, (img::PathPoint{90, 30}));
        QCOMPARE(direct[0].out, loop.subpaths.front().knots[0].out);
        QCOMPARE(direct[2].in, loop.subpaths.front().knots[2].in);
        s->undo();
        QVERIFY(path() == loop);
        QTest::mouseDClick(c, Qt::LeftButton, {}, at(100, 40));
        const auto& corner = path().subpaths.front().knots[1];
        QVERIFY(!corner.smooth && corner.in == corner.anchor && corner.out == corner.anchor);
        QTest::mouseDClick(c, Qt::LeftButton, {}, at(100, 40));
        QVERIFY(path() == loop);
        // Une arête droite d’un tracé terminé reçoit un seul point, déplaçable pendant le même geste.
        auto* square = s->pathAt(s->activePath());
        QVERIFY(square);
        *square = img::rectShape(40, 40, 120, 120);
        s->pathEdited(QStringLiteral("Carré"));
        const int add = s->history().index();
        drag(at(100, 40), at(100, 10));
        QCOMPARE(s->history().index(), add + 1);
        QCOMPARE(path().subpaths.size(), size_t(1));
        const auto& split = path().subpaths.front().knots;
        QCOMPARE(split.size(), size_t(5));
        QVERIFY(std::abs(split[1].anchor.x - 100) < 0.1);
        QVERIFY(std::abs(split[1].anchor.y - 10) < 0.1);
        QCOMPARE(split[2].anchor, (img::PathPoint{160, 40}));
        s->undo();
        QCOMPARE(path().subpaths.front().knots.size(), size_t(4));
    }

    void magneticPen()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(220, 200, true);
        auto* s = c->session();
        s->addLayer();
        auto& doc = s->doc();
        doc.layer(1).pixels.fillRect({50, 50, 100, 100}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Carré noir"));
        s->pixelsChanged(QRect(0, 0, 220, 200));
        c->zoomActual();
        c->centerOn({110, 100});
        w.setTool(Tool::FreeformPen);
        w.tools().penShape = false;
        auto* bar = w.findChild<QCheckBox*>(QStringLiteral("penMagnetic"));
        auto* menu = w.findChild<QCheckBox*>(QStringLiteral("penMagneticMenu"));
        auto* width = w.findChild<QSpinBox*>(QStringLiteral("penMagneticWidth"));
        auto* contrast = w.findChild<QSpinBox*>(QStringLiteral("penMagneticContrast"));
        auto* freq = w.findChild<QSpinBox*>(QStringLiteral("penMagneticFrequency"));
        auto* pressure = w.findChild<QCheckBox*>(QStringLiteral("penMagneticPressureWidth"));
        QVERIFY(bar && menu && width && contrast && freq && pressure);
        QVERIFY(bar->isEnabled() && !bar->isChecked() && !width->isEnabled());
        bar->click();
        QVERIFY(w.tools().usingMagneticPen() && menu->isChecked() && width->isEnabled());
        const int lassoWidth = w.tools().magnetic.width;
        width->setValue(12);
        QTest::keyClick(&w, Qt::Key_BracketRight);
        QCOMPARE(width->value(), 13);
        QCOMPARE(w.tools().magnetic.width, lassoWidth);
        contrast->setValue(18);
        freq->setValue(70);
        pressure->setChecked(true);
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QSettings prefs(tmp.filePath(QStringLiteral("pen.ini")), QSettings::IniFormat);
        saveToolSettings(prefs, w.tools());
        ToolState back;
        loadToolSettings(prefs, back);
        QVERIFY(back.penMagnetic && back.magneticPen.pressureWidth);
        QCOMPARE(back.magneticPen.width, 13);
        QCOMPARE(back.magneticPen.contrast, 18);
        QCOMPARE(back.magneticPen.frequency, 70);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) { QTest::mouseClick(c, Qt::LeftButton, mods, at(x, y)); };
        const int history = s->history().index();
        click(65, 46);
        for (int x = 70; x <= 135; x += 5) QTest::mouseMove(c, at(x, 46));
        const auto anchors = c->magneticAnchors();
        QVERIFY(anchors >= 2);
        QCOMPARE(s->history().index(), history);
        QTest::keyClick(c, Qt::Key_Backspace);
        QCOMPARE(c->magneticAnchors(), anchors - 1);
        QTest::mouseMove(c, at(139, 46));
        QTest::keyClick(c, Qt::Key_Return);
        QCOMPARE(c->magneticAnchors(), size_t(0));
        QCOMPARE(s->history().index(), history + 1);
        QVERIFY(!doc.hasSelection());
        QCOMPARE(s->paths().size(), size_t(1));
        const auto& open = s->paths().front().path.subpaths.front();
        QVERIFY(!open.closed && open.knots.size() >= anchors);
        for (const auto& k : open.knots) QVERIFY(std::abs(k.anchor.y - 50) <= 1);
        QVERIFY(open.knots.back().anchor.x > 135);
        click(65, 60);
        click(135, 80);
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(c->magneticAnchors(), size_t(0));
        QCOMPARE(s->history().index(), history + 1);
        QCOMPARE(s->paths().front().path.subpaths.size(), size_t(1));
        s->undo();
        QVERIFY(s->paths().empty());
        // L’option peut être désactivée en cours de tracé, sans créer de calque.
        click(60, 45);
        menu->click();
        QVERIFY(!bar->isChecked() && !width->isEnabled() && c->magneticOutline().empty());
        bar->click();
        w.tools().penShape = true;
        w.tools().shape.newLayer = true;
        const int layers = doc.layerCount();
        w.findChild<OptionsBar*>()->refresh();
        click(46, 46);
        click(154, 46);
        click(154, 154);
        click(46, 154);
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            w.grab().save(dir + QStringLiteral("/plume-magnetique.png"));
        click(46, 46);
        QCOMPARE(doc.layerCount(), layers + 1);
        QVERIFY(doc.activeLayer()->shape && doc.activeLayer()->vmask);
        const auto& shape = doc.activeLayer()->vmask->path.subpaths.front();
        QVERIFY(shape.closed && shape.knots.size() >= 4);
        QVERIFY(shape.knots.front().anchor != shape.knots.back().anchor);
        for (const auto& k : shape.knots) {
            const double dx = std::min(std::abs(k.anchor.x - 50), std::abs(k.anchor.x - 150));
            const double dy = std::min(std::abs(k.anchor.y - 50), std::abs(k.anchor.y - 150));
            QVERIFY(std::min(dx, dy) <= 1.5);
        }
        QVERIFY(!doc.hasSelection());
        s->undo();
        QCOMPARE(doc.layerCount(), layers);
        w.tools().penShape = false;
        click(15, 15);
        click(95, 15, Qt::AltModifier);
        click(95, 35, Qt::AltModifier);
        QTest::mouseDClick(c, Qt::LeftButton, Qt::AltModifier, at(95, 35));
        QCOMPARE(s->paths().size(), size_t(1));
        const auto& straight = s->paths().front().path.subpaths.front();
        QVERIFY(straight.closed);
        QCOMPARE(straight.knots.size(), size_t(3));
        QCOMPARE(straight.knots.front().in, straight.knots.front().anchor);
        QCOMPARE(straight.knots.back().out, straight.knots.back().anchor);
        bar->click();
    }

    void magneticLassoGestures()
    {
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 180, true);
        QTRY_VERIFY(canvas->width() > 260);
        canvas->zoomActual();
        w.setTool(Tool::MagneticLasso);
        auto* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        auto* pressure = w.findChild<QToolButton*>(QStringLiteral("magneticPressureWidth"));
        QVERIFY(pressure && pressure->isEnabled() && !pressure->isChecked());
        QTest::keyClick(&w, Qt::Key_BracketRight, Qt::ShiftModifier);
        QCOMPARE(w.tools().magnetic.width, 256);
        QTest::keyClick(&w, Qt::Key_BracketLeft, Qt::ShiftModifier);
        QCOMPARE(w.tools().magnetic.width, 1);
        w.findChild<QSpinBox*>(QStringLiteral("magneticWidth"))->setValue(10);
        pressure->click();
        QVERIFY(w.tools().magnetic.pressureWidth);
        s->doc().layer(0).pixels.fillRect({100, 40, 100, 100}, {0, 0, 0, 255});
        s->pixelsChanged(QRect(0, 0, 240, 180));
        const auto penStart = [&](double force) {
            const QPointF pos = at(94, 90);
            for (const bool press : {true, false}) {
                QTabletEvent event(press ? QEvent::TabletPress : QEvent::TabletRelease, QPointingDevice::primaryPointingDevice(),
                                   pos, canvas->mapToGlobal(pos), force, 0, 0, 0, 0, 0, {}, Qt::LeftButton, press ? Qt::LeftButton : Qt::NoButton);
                QApplication::sendEvent(canvas, &event);
            }
        };
        penStart(1.0);
        QVERIFY(!canvas->magneticOutline().empty());
        QVERIFY(std::abs(canvas->magneticOutline().front().x() - 94) <= 1);
        QTest::keyClick(canvas, Qt::Key_Escape);
        penStart(0.1);
        QVERIFY(!canvas->magneticOutline().empty());
        QVERIFY(std::abs(canvas->magneticOutline().front().x() - 100) <= 1);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(w.tools().magnetic.width, 10);
        const int before = s->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mousePress(canvas, Qt::LeftButton, Qt::AltModifier, at(80, 20));
        const auto drag = [&](QPoint pos) {
            QMouseEvent move(QEvent::MouseMove, pos, canvas->mapToGlobal(pos), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
            QApplication::sendEvent(canvas, &move);
        };
        drag(at(60, 40));
        drag(at(80, 70));
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::AltModifier, at(80, 70));
        QCOMPARE(canvas->magneticAnchors(), size_t(3));
        QTest::mouseMove(canvas, at(20, 70));
        const auto outline = canvas->magneticOutline();
        QCOMPARE(outline.size(), size_t(5));
        QVERIFY(QLineF(outline[2], QPointF(60, 40)).length() < 1);
        QTest::keyClick(canvas, Qt::Key_Return, Qt::AltModifier);
        QVERIFY(canvas->magneticOutline().empty());
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->doc().selection().at(40, 35), uint8_t(255));
        QCOMPARE(s->doc().selection().at(74, 40), uint8_t(0));
        s->undo();
        QVERIFY(!s->doc().hasSelection());
    }

    void magneticLasso()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        img::Document& d = s->doc();
        d.layer(1).pixels.fillRect({50, 50, 100, 100}, {0, 0, 0, 255}); // carré noir sur fond transparent
        s->pixelsChanged(QRect(0, 0, 200, 200));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::MagneticLasso);
        QCOMPARE(w.tools().tool, Tool::MagneticLasso);
        auto* width = w.findChild<QSpinBox*>(QStringLiteral("magneticWidth"));
        QVERIFY(width && width->isVisible() && width->value() == 10);
        QCOMPARE(w.findChild<QSpinBox*>(QStringLiteral("magneticFrequency"))->value(), 57);
        // ] et [ changent la largeur de détection d'un pixel
        QTest::keyClick(&w, Qt::Key_BracketRight);
        QCOMPARE(w.tools().magnetic.width, 11);
        QCOMPARE(width->value(), 11);
        QTest::keyClick(&w, Qt::Key_BracketLeft);
        QCOMPARE(w.tools().magnetic.width, 10);
        // Premier clic à 4 px du coin, puis le pointeur fait le tour du carré à 4 px de ses bords
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(46, 46));
        const std::vector<QPointF> corners{{46, 46}, {154, 46}, {154, 154}, {46, 154}, {46, 70}};
        for (size_t c = 1; c < corners.size(); ++c) {
            const QPointF a = corners[c - 1], b = corners[c];
            const int steps = static_cast<int>(QLineF(a, b).length() / 4);
            for (int k = 1; k <= steps; ++k) QTest::mouseMove(canvas, at(a.x() + (b.x() - a.x()) * k / steps, a.y() + (b.y() - a.y()) * k / steps));
        }
        // Le contour suit les bords du carré, avec des points d'ancrage posés d'eux-mêmes
        QVERIFY(canvas->magneticAnchors() > 3);
        std::vector<QPointF> outline = canvas->magneticOutline();
        outline.pop_back(); // le contour vivant finit sur le pointeur lui-même
        for (const QPointF& p : outline) {
            const double dx = std::min(std::abs(p.x() - 50), std::abs(p.x() - 150)), dy = std::min(std::abs(p.y() - 50), std::abs(p.y() - 150));
            QVERIFY2(std::min(dx, dy) <= 1.5, qPrintable(QStringLiteral("%1, %2").arg(p.x()).arg(p.y())));
        }
        // Retour arrière retire le dernier point d'ancrage
        const size_t anchors = canvas->magneticAnchors();
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(canvas->magneticAnchors(), anchors - 1);
        QTest::mouseMove(canvas, at(46, 72));
        // Entrée ferme le contour : la sélection est le carré
        QTest::keyClick(canvas, Qt::Key_Return);
        const img::Rect b = d.selection().bounds();
        QVERIFY2(std::abs(b.x - 50) <= 1 && std::abs(b.y - 50) <= 1 && std::abs(b.right() - 150) <= 1 && std::abs(b.bottom() - 150) <= 1,
                 qPrintable(QStringLiteral("%1 %2 %3 %4").arg(b.x).arg(b.y).arg(b.w).arg(b.h)));
        QVERIFY(d.selection().at(100, 100) == 255 && d.selection().at(30, 30) == 0);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Lasso magnétique"));
        // Échap abandonne un contour ouvert
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QVERIFY(!canvas->magneticOutline().empty());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(canvas->magneticOutline().empty());
    }

    void noteTool()
    {
        MainWindow w;
        w.confirmNotes_ = true;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Note);
        auto* toggle = w.findChild<QToolButton*>(QStringLiteral("notesPanelToggle"));
        QVERIFY(toggle && toggle->isCheckable() && !toggle->isChecked());
        w.tools().noteAuthor = QStringLiteral("Alice");
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Un clic pose une note jaune pâle, la choisit et ouvre le panneau Annotations
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 40));
        QCOMPARE(s->doc().notes.size(), size_t(1));
        QCOMPARE(s->doc().notes[0].color, (img::Rgba8{255, 255, 131, 255}));
        QCOMPARE(QString::fromStdString(s->doc().notes[0].author), QStringLiteral("Alice"));
        QCOMPARE(s->selectedNote(), 0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Nouvelle annotation"));
        auto* panel = qobject_cast<NotesPanel*>(w.panel(QStringLiteral("notes")));
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
        QTRY_VERIFY(toggle->isChecked());
        w.command(QStringLiteral("window.panel.notes"))->trigger();
        QTRY_VERIFY(!panel->isVisible() && !toggle->isChecked());
        toggle->click();
        QTRY_VERIFY(panel->isVisible() && toggle->isChecked());
        toggle->click();
        QTRY_VERIFY(!panel->isVisible() && !toggle->isChecked());
        w.command(QStringLiteral("window.panel.notes"))->trigger();
        QTRY_VERIFY(panel->isVisible() && toggle->isChecked());
        // Le texte tapé va à la note (un état d'historique)
        panel->editor()->setPlainText(QStringLiteral("Retoucher le ciel"));
        panel->flush();
        QCOMPARE(QString::fromStdString(s->doc().notes[0].text), QStringLiteral("Retoucher le ciel"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier l'annotation"));
        // Échap garde ce qui vient d'être tapé, en un état, et quitte le champ (PhotoCraft #33478)
        {
            const int before = s->history().index();
            panel->window()->activateWindow(); // le panneau peut flotter
            QVERIFY(QTest::qWaitForWindowActive(panel->window()));
            panel->editor()->setFocus();
            QTRY_VERIFY2(panel->editor()->hasFocus(), qPrintable(QStringLiteral("focus : %1").arg(QApplication::focusWidget() ? QApplication::focusWidget()->metaObject()->className() : "aucun")));
            panel->editor()->moveCursor(QTextCursor::End);
            QTest::keyClicks(panel->editor(), QStringLiteral(" bleu"));
            QTest::keyClick(panel->editor(), Qt::Key_Escape);
            QVERIFY(!panel->editor()->hasFocus());
            QCOMPARE(QString::fromStdString(s->doc().notes[0].text), QStringLiteral("Retoucher le ciel bleu"));
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
            QCOMPARE(panel->editor()->toPlainText(), QStringLiteral("Retoucher le ciel"));
        }
        // Deuxième note ; le panneau passe de l'une à l'autre
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 100));
        QCOMPARE(s->doc().notes.size(), size_t(2));
        QCOMPARE(panel->counter(), QStringLiteral("2 / 2"));
        QVERIFY(panel->editor()->toPlainText().isEmpty());
        // Un clic sur l'icône de la première la choisit ; un glisser la déplace
        const QPoint icon = at(40, 40) + QPoint(6, 8);
        QTest::mousePress(canvas, Qt::LeftButton, {}, icon);
        QCOMPARE(s->selectedNote(), 0);
        QCOMPARE(panel->editor()->toPlainText(), QStringLiteral("Retoucher le ciel"));
        const QPoint to = icon + QPoint(30, 20);
        QMouseEvent move(QEvent::MouseMove, QPointF(to), canvas->mapToGlobal(QPointF(to)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QVERIFY(s->doc().notes[0].position.x > 45);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer l'annotation"));
        // Annuler rend la position ; le fichier natif garde les notes
        s->undo();
        QVERIFY(std::abs(s->doc().notes[0].position.x - 40) < 1);
        img::Document back;
        std::string error;
        const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(back.notes.size(), size_t(2));
        QCOMPARE(QString::fromStdString(back.notes[0].text), QStringLiteral("Retoucher le ciel"));
        // Menu du clic droit sur une note : Ouvrir, Fermer, Supprimer l'annotation, Supprimer toutes les annotations
        {
            const auto items = w.canvasContextItems({45, 47});
            QStringList labels;
            for (const auto& it : items) labels << it.label;
            QCOMPARE(labels, (QStringList{QStringLiteral("Ouvrir l'annotation"), QStringLiteral("Fermer l'annotation"),
                                          QStringLiteral("Supprimer l'annotation"), QStringLiteral("Supprimer toutes les annotations")}));
            QVERIFY(items[0].enabled && items[2].enabled);
            // Hors d'une note : seulement « Supprimer toutes les annotations »
            const auto away = w.canvasContextItems({250, 20});
            QVERIFY(!away[0].enabled && !away[2].enabled && away[3].enabled);
        }
        // La note choisie montre son auteur et sa couleur ; les changer la change, sans toucher aux réglages de l'outil
        {
            auto* bar = w.findChild<OptionsBar*>();
            auto* author = w.findChild<QLineEdit*>(QStringLiteral("noteAuthor"));
            QVERIFY(bar && author);
            const size_t before = s->doc().notes.size();
            s->selectNote(1);
            s->selectNote(0);
            QCOMPARE(author->text(), QStringLiteral("Alice"));
            author->setFocus();
            author->selectAll();
            QTest::keyClicks(author, QStringLiteral("Bob"));
            QCOMPARE(QString::fromStdString(s->doc().notes[0].author), QStringLiteral("Alice"));
            QTest::keyClick(author, Qt::Key_Return);
            QCOMPARE(QString::fromStdString(s->doc().notes[0].author), QStringLiteral("Bob"));
            QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Auteur de l'annotation"));
            bar->pickNoteColor(QColor(10, 20, 30));
            QCOMPARE(s->doc().notes[0].color, (img::Rgba8{10, 20, 30, 255}));
            QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Couleur de l'annotation"));
            QCOMPARE(w.tools().noteAuthor, QStringLiteral("Alice"));
            QCOMPARE(w.tools().noteColor, QColor(255, 255, 131));
            // Une nouvelle note prend ce que montre la barre
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(250, 150));
            QCOMPARE(s->doc().notes.size(), before + 1);
            QCOMPARE(QString::fromStdString(s->doc().notes.back().author), QStringLiteral("Bob"));
            QCOMPARE(s->doc().notes.back().color, (img::Rgba8{10, 20, 30, 255}));
            // Sans note choisie : les réglages de l'outil
            s->selectNote(-1);
            QCOMPARE(author->text(), QStringLiteral("Alice"));
            bar->pickNoteColor(QColor(1, 2, 3));
            QCOMPARE(w.tools().noteColor, QColor(1, 2, 3));
            QCOMPARE(s->doc().notes.back().color, (img::Rgba8{10, 20, 30, 255}));
            while (s->doc().notes.size() > before) s->undo();
        }
        // Suppr sur la note choisie (outil Annotation) : la question de Photoshop, Non garde la note, Oui la supprime ;
        // les pixels ne bougent pas, même avec une sélection
        w.confirmNotes_ = false;
        QSettings().remove(QStringLiteral("dialogs/deleteNoteSkip"));
        s->selectAll();
        s->selectNote(1);
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->objectName() == QStringLiteral("deleteNoteBox"));
            box->button(QMessageBox::No)->click();
        });
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Backspace);
        QCOMPARE(s->doc().notes.size(), size_t(2));
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->checkBox()->setChecked(true); // Ne plus afficher
            box->button(QMessageBox::Yes)->click();
        });
        w.command(QStringLiteral("edit.clear"))->trigger(); // Suppr passe par Edition › Effacer
        QCOMPARE(s->doc().notes.size(), size_t(1));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Supprimer l'annotation"));
        QCOMPARE(s->selectedNote(), -1);
        QVERIFY(QSettings().value(QStringLiteral("dialogs/deleteNoteSkip")).toBool());
        s->undo();
        QCOMPARE(s->doc().notes.size(), size_t(2));
        QSettings().remove(QStringLiteral("dialogs/deleteNoteSkip"));
        w.confirmNotes_ = true;
        s->deselect();
        // Effacer tout (confirmé) ; Affichage › Afficher › Annotations et Fenêtre › Annotations sont actifs
        auto* clear = w.findChild<QPushButton*>(QStringLiteral("notesClearAll"));
        QVERIFY(clear && clear->isVisible());
        clear->click();
        QVERIFY(s->doc().notes.empty());
        QVERIFY(!w.command(QStringLiteral("view.show.notes"))->isEnabled()); // plus rien à montrer (PhotoCraft #18528)
        QVERIFY(w.command(QStringLiteral("window.panel.notes"))->isEnabled());
    }

    // Sans groupe de comptage, une taille ou la couleur crée le premier, en une étape (PhotoCraft #33358)
    void countFirstGroup()
    {
        MainWindow w;
        w.show();
        auto* canvas = w.newDocument(240, 160, true);
        auto* s = canvas->session();
        w.setTool(Tool::Count);
        QApplication::processEvents();
        auto* bar = w.findChild<OptionsBar*>();
        const auto& groups = s->doc().countGroups;
        const int start = s->history().index();
        const img::CountGroup fresh = Session::countDefaults();
        emit bar->countSizesEdited(fresh.markerSize, fresh.labelSize); // champ quitté sans rien changer
        QVERIFY(groups.empty() && s->history().index() == start);
        const int marker = fresh.markerSize == 7 ? 6 : 7;
        emit bar->countSizesEdited(marker, fresh.labelSize);
        QCOMPARE(groups.size(), size_t(1));
        QCOMPARE(groups[0].markerSize, marker);
        QCOMPARE(QString::fromStdString(groups[0].name), QStringLiteral("Groupe de comptage 1"));
        QVERIFY(groups[0].points.empty());
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(QString::fromStdString(s->history().label(start + 1)), QStringLiteral("Taille des marqueurs de comptage"));
        s->undo();
        QVERIFY(groups.empty());
        s->editCountGroup([](img::CountGroup& g) { g.visible = false; }, QStringLiteral("Visibilité")); // le reste n'en crée pas
        QVERIFY(groups.empty() && s->history().index() == start);
        s->markSaved({});
    }

    // Taille du texte de paragraphe : chaque saisie refusée alerte et laisse la boîte ouverte (PhotoCraft #29450)
    void paragraphSizeAlerts()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        auto* s = canvas->session();
        const int layers = s->doc().layerCount();
        QStringList problems;
        int seen = 0;
        const auto open = [&](const std::function<void(QDialog*, QDoubleSpinBox*)>& body) {
            QTimer::singleShot(0, &w, [&, body] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg || dlg->objectName() != QStringLiteral("paragraphSizeDialog")) return void(problems << QStringLiteral("boîte absente"));
                body(dlg, dlg->findChildren<QDoubleSpinBox*>()[0]);
            });
            emit canvas->paragraphSizeRequested(QRectF(20, 20, 120, 60));
        };
        open([&](QDialog* dlg, QDoubleSpinBox* width) {
            struct Case { const char* typed; double kept; const char* says; };
            for (const Case& c : {Case{"400000", 300000, "la plus proche"}, Case{"abc", 300000, "rétablie"}, Case{"-5", 0, "la plus proche"},
                                  Case{"50%", 50, "rétablie"}, Case{"", 50, "la plus proche"}}) {
                width->findChild<QLineEdit*>()->setText(QString::fromUtf8(c.typed));
                dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                QMessageBox* alert = nullptr;
                for (int i = 0; i < 50 && !alert; ++i) {
                    QTest::qWait(10);
                    alert = dlg->findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert"));
                }
                if (!alert || !dlg->isVisible()) return void(problems << QStringLiteral("sans alerte : ") + QString::fromUtf8(c.typed)), dlg->reject();
                if (!alert->text().contains(QString::fromUtf8(c.says)) || width->value() != c.kept)
                    problems << QStringLiteral("%1 : %2, %3").arg(QString::fromUtf8(c.typed), alert->text()).arg(width->value());
                ++seen;
                alert->accept();
                QTest::qWait(10);
            }
            width->findChild<QLineEdit*>()->setText(QStringLiteral("0")); // accepté, mais aucun cadre n'en sort
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            if (dlg->isVisible()) problems << QStringLiteral("0 refusé"), dlg->reject();
        });
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
        QCOMPARE(seen, 5);
        QVERIFY(!canvas->isEditingText() && s->doc().layerCount() == layers);
        s->markSaved({});
    }

    void countMarkerFeedback()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 160, true);
        QTRY_VERIFY(canvas->width() > 260);
        canvas->zoomActual();
        w.setTool(Tool::Count);
        auto* s = canvas->session();
        auto* show = w.command(QStringLiteral("view.show.count"));
        QVERIFY(show && show->isChecked());
        const auto& groups = s->doc().countGroups;
        const auto send = [&](QEvent::Type type, QPointF point, Qt::KeyboardModifiers mods = {}) {
            const QPointF pos = canvas->fromDoc(point);
            QMouseEvent event(type, pos, canvas->mapToGlobal(pos), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, mods);
            QApplication::sendEvent(canvas, &event);
        };
        const auto click = [&](QPointF at, Qt::KeyboardModifiers mods = {}) {
            send(QEvent::MouseButtonPress, at, mods);
            send(QEvent::MouseButtonRelease, at, mods);
        };
        show->setChecked(false); // la ligne est grisée sans comptage (PhotoCraft #18528)
        click({-4.1, 47.8});
        QVERIFY(show->isChecked());
        QCOMPARE(s->countTotal(), 1);
        QCOMPARE(groups[0].points[0], (img::PointF{-4.5f, 47.5f}));
        show->trigger();
        click({-4.1, 47.8}, Qt::AltModifier);
        QCOMPARE(s->countTotal(), 0);
        QVERIFY(!show->isChecked());
        click({80.2, 60.8});
        QVERIFY(show->isChecked());
        const int before = s->history().index();
        click({80.8, 60.1});
        QCOMPARE(s->history().index(), before);
        click({87.8, 60.2});
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->countTotal(), 1);
        QCOMPARE(groups[0].points[0], (img::PointF{87.5f, 60.5f}));
        // Pas d'événement de mouvement entre l'appui et le relâchement.
        send(QEvent::MouseButtonPress, {87.2, 60.5});
        send(QEvent::MouseButtonRelease, {100.8, 74.4});
        QCOMPARE(groups[0].points[0], (img::PointF{100.5f, 74.5f}));
        QCOMPARE(s->history().index(), before + 2);
        // Le repère le plus proche l'emporte, même si le second a été ajouté après lui.
        click({111.2, 74.7});
        QCOMPARE(s->countTotal(), 2);
        click({104.2, 74.6}, Qt::AltModifier);
        QCOMPARE(s->countTotal(), 1);
        QCOMPARE(groups[0].points[0], (img::PointF{111.5f, 74.5f}));
        // Un repère neuf se pose au relâchement, là où est le pointeur, en une étape ; Échap y renonce, comme à un
        // déplacement (PhotoCraft #33322)
        const int steps = s->history().index();
        send(QEvent::MouseButtonPress, {20.5, 20.5});
        QCOMPARE(s->countTotal(), 1);
        send(QEvent::MouseButtonRelease, {40.8, 30.2});
        QCOMPARE(s->countTotal(), 2);
        QCOMPARE(groups[0].points[1], (img::PointF{40.5f, 30.5f}));
        QCOMPARE(s->history().index(), steps + 1);
        for (const QPointF from : {QPointF(20.5, 60.5), QPointF(40.5, 30.5)}) {
            send(QEvent::MouseButtonPress, from);
            QTest::keyClick(canvas, Qt::Key_Escape);
            send(QEvent::MouseButtonRelease, {60.5, 80.5});
            QCOMPARE(s->history().index(), steps + 1);
        }
        s->undo();
        send(QEvent::MouseMove, {150.0, 74.5});
        const auto add = canvas->cursor().pixmap().cacheKey();
        send(QEvent::MouseMove, {111.5, 74.5});
        const auto move = canvas->cursor().pixmap().cacheKey();
        QVERIFY(move && add && move != add);
        QTest::keyPress(canvas, Qt::Key_Alt);
        QVERIFY(canvas->cursor().pixmap().cacheKey() != move);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QCOMPARE(canvas->cursor().pixmap().cacheKey(), move);
        // Seul le rendu est testé ici. Les valeurs par défaut de l'application doivent rester intactes.
        s->doc().countGroups[0].color = {255, 0, 0, 255};
        s->doc().countGroups[0].labelSize = 26;
        const auto render = [&] {
            QImage overlay(canvas->size(), QImage::Format_ARGB32_Premultiplied);
            overlay.fill(Qt::transparent);
            QPainter p(&overlay);
            canvas->paintOverlay(p, canvas->rect());
            p.end();
            return overlay;
        };
        const QPoint centre = canvas->fromDoc({111.5, 74.5}).toPoint();
        const auto image = render();
        QCOMPARE(image.pixelColor(centre), QColor(Qt::red));
        bool number = false;
        int other = 0;
        for (int y = -32; y < 0; ++y)
            for (int x = 5; x < 32; ++x) {
                const auto color = image.pixelColor(centre + QPoint(x, y));
                number |= color.alpha() > 200 && color.red() > 200;
                other += color.alpha() > 40 && (color.blue() > 8 || color.red() < 200);
            }
        QVERIFY(number); // de la couleur du groupe, sans ombre (PhotoCraft #33359)
        QCOMPARE(other, 0);
        show->trigger();
        QCOMPARE(render().pixelColor(centre).alpha(), 0);
        s->editCountGroup([](img::CountGroup& g) { g.visible = false; }, QStringLiteral("Masquer"));
        click({111.5, 74.5});
        QVERIFY(show->isChecked() && !groups[0].visible);
        QCOMPARE(s->countTotal(), 2);
        QCOMPARE(render().pixelColor(centre).alpha(), 0);
    }

    void countTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::Count);
        QCOMPARE(w.tools().tool, Tool::Count);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Deux clics : deux repères dans « Groupe de comptage 1 », chacun un état d'historique
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 20));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 40));
        QCOMPARE(s->countTotal(), 2);
        QCOMPARE(QString::fromStdString(s->doc().countGroups[0].name), QStringLiteral("Groupe de comptage 1"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Ajouter un objet de comptage"));
        auto* total = w.findChild<QLabel*>(QStringLiteral("countTotal"));
        QVERIFY(total && total->text() == QStringLiteral("Nombre : 2"));
        // Glisser un repère le déplace ; Alt + clic le supprime ; annuler le rend
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 40));
        QMouseEvent move(QEvent::MouseMove, QPointF(at(80, 50)), canvas->mapToGlobal(QPointF(at(80, 50))), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 50));
        QVERIFY(std::abs(s->doc().countGroups[0].points[1].x - 80) < 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Déplacer un objet de comptage"));
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 20));
        QCOMPARE(s->countTotal(), 1);
        s->undo();
        QCOMPARE(s->countTotal(), 2);
        // Nouveau groupe : couleur et tailles de la dernière modification d'un groupe ; Effacer ne vide que le groupe actif
        QCOMPARE(s->doc().countGroups[0].color, (img::Rgba8{151, 251, 253, 255}));
        QCOMPARE(s->doc().countGroups[0].markerSize, 2);
        s->editCountGroup([](img::CountGroup& g) { g.color = {10, 20, 30, 255}; g.markerSize = 5; g.labelSize = 14; }, QStringLiteral("Réglages"));
        s->newCountGroup(QStringLiteral("Arbres"));
        QCOMPARE(s->doc().activeCountGroup, 1);
        QCOMPARE(s->doc().countGroups[1].color, (img::Rgba8{10, 20, 30, 255}));
        QCOMPARE(s->doc().countGroups[1].markerSize, 5);
        QCOMPARE(s->doc().countGroups[1].labelSize, 14);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 60));
        QCOMPARE(s->countTotal(), 3);
        s->clearCount();
        QCOMPARE(s->countTotal(), 2);
        // Enregistré dans le fichier natif
        img::Document back;
        std::string error;
        const std::vector<uint8_t> bytes = img::encodeDocument(s->doc());
        QVERIFY(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        QCOMPARE(back.countGroups.size(), size_t(2));
        QCOMPARE(QString::fromStdString(back.countGroups[1].name), QStringLiteral("Arbres"));
        QCOMPARE(back.countGroups[0].points.size(), size_t(2));
        // « Renommer… » au bout de la liste des groupes : un état d'historique, la liste garde le groupe choisi
        auto* groups = w.findChild<QComboBox*>(QStringLiteral("countGroup"));
        QVERIFY(groups && groups->itemText(groups->count() - 1) == QStringLiteral("Renommer..."));
        QTimer::singleShot(0, [] {
            auto* d = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            d->setTextValue(QStringLiteral("Forêt"));
            d->accept();
        });
        emit groups->activated(groups->count() - 1);
        QCOMPARE(QString::fromStdString(s->doc().countGroups[1].name), QStringLiteral("Forêt"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Renommer le groupe de comptage"));
        QCOMPARE(groups->currentIndex(), 1);
        // Enregistrer les mesures sans sélection ni règle : le comptage
        QVERIFY(w.recordMeasurements());
        QCOMPARE(std::get<std::string>(w.measurementLog().rows.back().values.at(img::DataPoint::Label)).rfind("Comptage ", 0), size_t(0));
        QCOMPARE(std::get<double>(w.measurementLog().rows.back().values.at(img::DataPoint::Count)), 2.0);
        // Affichage › Afficher › Comptage est une commande à cocher, active
        QAction* show = w.command(QStringLiteral("view.show.count"));
        QVERIFY(show && show->isEnabled() && show->isCheckable() && show->isChecked());
        show->trigger();
        QVERIFY(!show->isChecked());
        show->trigger();
    }

    // Affichage › Symétrie axe horizontal : la vue en miroir, coché par document ; un clic peint au point vu sous le
    // pointeur ; les pixels ne bougent pas
    // Réglages des outils gardés d'un lancement à l'autre : formes (avec dynamiques et pointe échantillonnée),
    // couleurs, outil actif
    void toolSettingsKept()
    {
        ToolState t;
        QVERIFY(!t.crop.classic && t.crop.autoCenter);
        t.crop.classic = true;
        t.crop.autoCenter = false;
        t.tool = Tool::Eraser;
        t.foreground = QColor(12, 34, 56);
        t.background = QColor(200, 100, 50);
        t.brush.size = 77;
        t.brush.hardness = 0.25f;
        t.brush.mode = img::BlendMode::Multiply;
        t.brush.smoothing.amount = 0.4f;
        t.brush.shapeDynamics.enabled = true;
        t.brush.shapeDynamics.size.control = img::BrushControl::Fade;
        t.brush.shapeDynamics.size.fadeSteps = 40;
        const std::vector<std::pair<float, float>> bend{{0, .1f}, {.5f, .75f}, {1, 1}};
        t.brush.shapeDynamics.size.curve = img::ResponseCurve(bend);
        t.brush.transfer.wetness = {0.3f, img::BrushControl::PenTilt, 25, 0.2f};
        t.brush.transfer.mix = {0.6f, img::BrushControl::Rotation};
        t.brush.scattering.count = 3;
        std::vector<float> amount(9, 0.0f);
        amount[4] = 1;
        t.brush.tip = img::makeBrushTip(amount, 3, 3);
        t.pencil.size = 5;
        t.eraserMode = EraserMode::Block;
        t.clone.aligned = false;
        t.wand.tolerance = 77;
        t.quick.enhanceEdge = true;
        t.magnetic.pressureWidth = true;
        t.selectionBrush.overlayColor = 10;
        t.object.manualRefresh = t.object.showAll = true;
        t.object.hardEdge = false;
        t.object.overlayColor = 3;
        t.object.overlayOpacity = 84;
        t.object.overlayOutline = 5;
        t.object.overlayShow = 2;
        // Retouche, Retirer, Pièce, mélangeur… : PhotoCraft garde toutes les options des barres
        t.retouchSettings(Tool::Burn).brush.size = 33;
        t.retouchSettings(Tool::Burn).retouch.exposure = 0.25f;
        t.retouchSettings(Tool::Burn).retouch.range = img::ToneRange::Highlights;
        t.retouchSettings(Tool::BackgroundEraser).retouch.pressureTolerance = false;
        t.retouchSettings(Tool::ColorReplacement).retouch.pressureTolerance = true;
        t.remove.afterEach = false;
        t.remove.overlay = QColor(1, 2, 3);
        t.patch.diffusion = 2;
        t.patternScale = 250;
        t.mixer.wet = 0.3f;
        t.bucket.mode = img::BlendMode::Screen;
        t.selectionTools[Tool::Lasso].feather = 12;
        t.shape.stroke = QColor();
        t.otherStroke.strokeWidth = 7;
        QSettings settings;
        saveToolSettings(settings, t);
        ToolState back;
        loadToolSettings(settings, back);
        QCOMPARE(back.tool, Tool::Eraser);
        QVERIFY(back.crop.classic && !back.crop.autoCenter);
        QVERIFY(back.quick.enhanceEdge);
        QVERIFY(back.magnetic.pressureWidth);
        QCOMPARE(back.selectionBrush.overlayColor, 10);
        QVERIFY(back.object.manualRefresh && !back.object.hardEdge && !back.object.showAll);
        QCOMPARE(back.object.overlayColor, 3);
        QCOMPARE(back.object.overlayOpacity, 84);
        QCOMPARE(back.object.overlayOutline, 5);
        QCOMPARE(back.object.overlayShow, 2);
        QCOMPARE(back.foreground, QColor(12, 34, 56));
        QCOMPARE(back.background, QColor(200, 100, 50));
        QCOMPARE(back.brush.size, 77.0f);
        QCOMPARE(back.brush.hardness, 0.25f);
        QCOMPARE(back.brush.mode, img::BlendMode::Multiply);
        QCOMPARE(back.brush.smoothing.amount, 0.4f);
        QVERIFY(back.brush.shapeDynamics.enabled && back.brush.shapeDynamics.size.control == img::BrushControl::Fade &&
                back.brush.shapeDynamics.size.fadeSteps == 40);
        QCOMPARE(back.brush.shapeDynamics, t.brush.shapeDynamics); // courbe de réponse comprise
        QVERIFY(!back.brush.shapeDynamics.size.curve.linear());
        QVERIFY(back.brush.transfer == t.brush.transfer);
        QCOMPARE(back.brush.scattering.count, 3);
        QVERIFY(back.brush.tip && back.brush.tip->width == 1 && back.brush.tip->data == std::vector<uint16_t>{65535});
        QCOMPARE(back.pencil.size, 5.0f);
        QCOMPARE(back.eraserMode, EraserMode::Block);
        QVERIFY(!back.clone.aligned);
        QCOMPARE(back.wand.tolerance, 77);
        QCOMPARE(back.retouchSettings(Tool::Burn).brush.size, 33.0f);
        QCOMPARE(back.retouchSettings(Tool::Burn).retouch.exposure, 0.25f);
        QCOMPARE(back.retouchSettings(Tool::Burn).retouch.range, img::ToneRange::Highlights);
        QCOMPARE(back.retouchSettings(Tool::Burn).retouch.kind, defaultRetouch(Tool::Burn).retouch.kind);
        QVERIFY(defaultRetouch(Tool::BackgroundEraser).retouch.pressureTolerance); // « Pression du stylet » au départ
        QVERIFY(!back.retouchSettings(Tool::BackgroundEraser).retouch.pressureTolerance);
        QVERIFY(back.retouchSettings(Tool::ColorReplacement).retouch.pressureTolerance);
        QVERIFY(!back.remove.afterEach && back.remove.overlay == QColor(1, 2, 3));
        QCOMPARE(back.patch.diffusion, 2);
        QCOMPARE(back.patternScale, 250);
        QCOMPARE(back.mixer.wet, 0.3f);
        QCOMPARE(back.bucket.mode, img::BlendMode::Screen);
        QCOMPARE(back.selectionTools[Tool::Lasso].feather, 12);
        QVERIFY(!back.shape.stroke.isValid());
        QCOMPARE(back.otherStroke.strokeWidth, 7.0);
        // Les formes partent d'un contour noir de 1 px, les plumes d'aucun ; chacun garde le sien (PhotoCraft #31020)
        {
            ToolState fresh;
            QCOMPARE(fresh.shape.stroke, QColor(Qt::black));
            QCOMPARE(fresh.shape.strokeWidth, 1.0);
            const auto take = [&fresh](Tool tool) { fresh.tool = tool; fresh.syncShapeStroke(); };
            take(Tool::Star);
            QCOMPARE(fresh.shape.strokeWidth, 1.0);
            take(Tool::Pen);
            QCOMPARE(fresh.shape.strokeWidth, 0.0);
            fresh.shape.strokeWidth = 5;
            take(Tool::CurvaturePen);
            QCOMPARE(fresh.shape.strokeWidth, 5.0);
            take(Tool::Move); // les autres outils partagent celui des formes
            QCOMPARE(fresh.shape.strokeWidth, 1.0);
            fresh.shape.strokeWidth = 9;
            take(Tool::Pen);
            resetTool(fresh, Tool::Line);
            QCOMPARE(fresh.shape.strokeWidth, 5.0);
            take(Tool::Line);
            QCOMPARE(fresh.shape.strokeWidth, 1.0);
        }
        // Une valeur hors bornes est ramenée, une clé absente garde le départ
        settings.setValue(QStringLiteral("tools/patternScale"), 99999);
        // Réglages d'avant le mode image, sans les deux derniers champs.
        settings.setValue(QStringLiteral("tools/cropView"), QVariant::fromValue(QList<int>{1, 0, 0, 0, 1, 1, 65, 0}));
        settings.remove(QStringLiteral("tools/mixerWet"));
        ToolState bounded;
        loadToolSettings(settings, bounded);
        QCOMPARE(bounded.patternScale, 1000);
        QVERIFY(!bounded.crop.classic && bounded.crop.autoCenter && !bounded.crop.showCropped);
        QCOMPARE(bounded.crop.shieldOpacity, 65);
        QCOMPARE(bounded.mixer.wet, 0.8f);
        // Par la fenêtre : fermée avec un pinceau de 61 px, la suivante le retrouve
        MainWindow::keepToolSettings = true;
        {
            MainWindow w;
            w.tools().brush.size = 61;
            w.close();
        }
        {
            MainWindow w;
            QCOMPARE(w.tools().brush.size, 61.0f);
            w.close();
        }
        MainWindow::keepToolSettings = false;
        settings.remove(QStringLiteral("tools"));
    }

    // Outil prédéfini Texte : il garde la couleur du texte sans toucher au premier plan, et choisi avec un calque de texte
    // actif, il décrit le prochain texte (PhotoCraft #31825, #31404)
    void typePresetColorAndNextText()
    {
        QSettings().remove(QStringLiteral("toolPresets"));
        auto& lib = ToolPresetLibrary::instance();
        QString error;
        QVERIFY(lib.resetSet(ToolPresetLibrary::Mode::Replace, error));
        const auto restore = qScopeGuard([&] { lib.resetSet(ToolPresetLibrary::Mode::Replace, error); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(400, 300, true);
        auto* s = canvas->session();
        auto& t = w.tools();
        w.setTool(Tool::Type);
        const auto foreground = [&](const QColor& c) {
            t.foreground = c;
            emit canvas->toolColorsChanged();
        };
        foreground(Qt::red);
        t.setTextSize(33);
        emit canvas->toolColorsChanged();
        QCOMPARE(t.text.size, 33.f);
        ToolPreset p;
        p.name = QStringLiteral("Titre rouge");
        p.tool = Tool::Type;
        p.options = captureToolOptions(t, Tool::Type);
        QVERIFY(p.options.contains(QStringLiteral("textColor")));
        lib.add(p);
        const auto index = [&](const QString& name) {
            for (size_t i = 0; i < lib.presets().size(); ++i)
                if (lib.presets()[i].name == name) return static_cast<int>(i);
            return -1;
        };
        // Un calque de texte bleu, à 20 points
        foreground(Qt::blue);
        QCOMPARE(t.textColor(), QColor(Qt::blue));
        img::TextContent blue = t.text;
        blue.text = "Bleu";
        blue.size = 20;
        blue.m = {1, 0, 0, 1, 40, 60};
        const int at = s->newTextLayer(blue, false);
        s->setActiveLayer(at);
        emit canvas->toolColorsChanged();
        QCOMPARE(t.text.size, 20.f);
        const auto kept = *s->doc().layer(at).text;
        const auto step = s->history().index();
        w.chooseToolPreset(index(p.name));
        QCOMPARE(t.text.size, 33.f);
        QCOMPARE(t.textColor(), QColor(Qt::red));
        QCOMPARE(t.foreground, QColor(Qt::blue));
        QVERIFY(*s->doc().layer(at).text == kept);
        QCOMPARE(s->history().index(), step);
        // Le prochain texte prend l'outil prédéfini, pas le calque actif
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({200, 200}).toPoint());
        QTRY_VERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("Titre"));
        w.setTool(Tool::Move); // valide la saisie
        QTRY_VERIFY(!canvas->isEditingText());
        const auto* made = s->doc().activeLayer();
        QVERIFY(made && made->text && s->doc().active() != at);
        QCOMPARE(made->text->size, 33.f);
        QCOMPARE(codedColor(made->text->firstStyle().color), QColor(Qt::red));
        QCOMPARE(t.foreground, QColor(Qt::blue));
        // Choisir un calque montre de nouveau le sien
        s->setActiveLayer(at);
        QTRY_COMPARE(t.text.size, 20.f);
        // Une nouvelle couleur de premier plan finit celle de l'outil prédéfini, même si l'ancienne revient
        w.chooseToolPreset(index(p.name));
        QCOMPARE(t.textColor(), QColor(Qt::red));
        foreground(Qt::green);
        QCOMPARE(t.textColor(), QColor(Qt::green));
        foreground(Qt::blue);
        QCOMPARE(t.textColor(), QColor(Qt::blue));
        // Le fichier de PhotoCraft garde la couleur ; abîmée, elle est laissée de côté
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("Texte.pcpresets"));
        QVERIFY2(lib.saveSet(path, error), qPrintable(error));
        QVERIFY2(lib.loadSet(path, ToolPresetLibrary::Mode::Replace, error), qPrintable(error));
        QCOMPARE(lib.presets()[static_cast<size_t>(index(p.name))].options.value(QStringLiteral("textColor")).toList().size(), 4);
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto raw = file.readAll();
        file.close();
        const auto from = raw.indexOf("\"type_color\"");
        QVERIFY(from > 0);
        const auto end = raw.indexOf(']', from);
        raw.replace(from, end - from + 1, "\"type_color\":[0,1]");
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        file.write(raw);
        file.close();
        QVERIFY2(lib.loadSet(path, ToolPresetLibrary::Mode::Replace, error), qPrintable(error));
        QVERIFY(!lib.presets()[static_cast<size_t>(index(p.name))].options.contains(QStringLiteral("textColor")));
    }

    // Menu Outils prédéfinis : le Gestionnaire s'ouvre sur les outils, et un jeu refusé est nommé (PhotoCraft #26023, #28406)
    void toolPresetMenuManagerAndRefusal()
    {
        QSettings().remove(QStringLiteral("toolPresets"));
        auto& lib = ToolPresetLibrary::instance();
        QString error;
        QVERIFY(lib.resetSet(ToolPresetLibrary::Mode::Replace, error));
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("toolPresets")); });
        QTemporaryDir dir;
        const auto plain = dir.filePath(QStringLiteral("Croquis.pcpresets"));
        QVERIFY2(lib.saveSet(plain, error), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = qobject_cast<ToolPresetList*>(w.panel(QStringLiteral("toolPresets")));
        QVERIFY(panel);
        QMenu menu;
        panel->fillMenu(menu);
        auto* manager = menu.findChild<QAction*>(QStringLiteral("toolPresetManager"));
        QVERIFY(manager);
        int kind = -1;
        QTimer::singleShot(0, [&] {
            auto* d = qobject_cast<PresetManagerDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            kind = d->findChild<QComboBox*>(QStringLiteral("presetKind"))->currentIndex();
            d->reject();
        });
        manager->trigger();
        QCOMPARE(kind, int(PresetManagerDialog::Tools));
        // Un jeu enregistré du menu, abîmé puis effacé
        QAction* saved = nullptr;
        for (auto* a : menu.actions())
            if (a->text() == QStringLiteral("Croquis")) saved = a;
        QVERIFY(saved);
        const auto refusal = [&] {
            QString text;
            int seen = 0;
            QTimer timer;
            connect(&timer, &QTimer::timeout, &timer, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                if (++seen == 1) { // Ajouter
                    for (auto* b : box->buttons())
                        if (box->buttonRole(b) == QMessageBox::ActionRole) b->click();
                } else {
                    text = box->text();
                    box->accept();
                }
            });
            timer.start(20);
            saved->trigger();
            return text;
        };
        const auto count = lib.presets().size();
        {
            QFile file(plain);
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write("{}");
        }
        const auto damaged = refusal();
        QVERIFY2(damaged.contains(QStringLiteral("Croquis.pcpresets")) && damaged.contains(QStringLiteral("n'est pas un jeu")), qPrintable(damaged));
        QVERIFY(QFile::remove(plain));
        const auto gone = refusal();
        QVERIFY2(gone.contains(QStringLiteral("Croquis")) && gone.contains(QStringLiteral("introuvable")), qPrintable(gone));
        QCOMPARE(lib.presets().size(), count);
    }

    // Un champ vidé puis validé garde sa valeur et le dit une fois (PhotoCraft #28397)
    void emptiedOptionFieldsAlert()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.activateWindow();
        QVERIFY(w.newDocument(100, 100, true));
        w.tools().brush.smoothing.enabled = true; // sinon son champ est grisé
        auto* bar = w.findChild<OptionsBar*>();
        bar->refresh();
        const auto check = [&](Tool tool, const char* name, const char* low, const char* high, bool leave) -> QString {
            w.setTool(tool);
            w.activateWindow(); // l'alerte d'avant l'avait prise
            if (!QTest::qWaitForWindowActive(&w)) return QStringLiteral("inactive");
            QAbstractSpinBox* box = nullptr;
            for (auto* b : bar->findChildren<QAbstractSpinBox*>(QLatin1String(name)))
                if (b->isVisible()) box = b;
            if (!box) return QStringLiteral("absent");
            const QString before = box->text();
            box->setFocus();
            box->selectAll();
            QTest::keyClick(box, Qt::Key_Backspace);
            if (leave) w.currentCanvas()->setFocus();
            else QTest::keyClick(box, Qt::Key_Return);
            QCoreApplication::processEvents();
            const auto alerts = w.findChildren<QMessageBox*>(QStringLiteral("emptiedFieldAlert"));
            if (alerts.size() != 1) return QStringLiteral("%1 alertes").arg(alerts.size());
            const QString text = alerts[0]->text();
            alerts[0]->accept();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            w.currentCanvas()->setFocus();
            QCoreApplication::processEvents();
            if (!w.findChildren<QMessageBox*>(QStringLiteral("emptiedFieldAlert")).isEmpty()) return QStringLiteral("deux fois");
            if (box->text() != before) return box->text();
            return text.contains(QStringLiteral("entre %1 et %2").arg(QLatin1String(low), QLatin1String(high))) ? QString() : text;
        };
        for (const bool leave : {false, true}) {
            QCOMPARE(check(Tool::Brush, "smoothing", "0", "100", leave), QString());
            QCOMPARE(check(Tool::Rectangle, "shapeStrokeWidth", "0", "1000", leave), QString());
            QCOMPARE(check(Tool::Rectangle, "shapeRadius", "0", "150000", leave), QString());
            QCOMPARE(check(Tool::Line, "shapeWeight", "1", "1000", leave), QStringLiteral("0 alertes")); // il prend 1 px (#28401)
            QCOMPARE(check(Tool::Polygon, "shapeSides", "3", "100", leave), QString());
        }
    }

    // Source de duplication : X et Y prennent une longueur avec son unité, que le champ garde (PhotoCraft #27599)
    void cloneOffsetUnits()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(200, 100, true);
        canvas->session()->doc().resolution = 254; // 100 px par centimètre
        auto* panel = qobject_cast<CloneSourcePanel*>(w.panel(QStringLiteral("cloneSource")));
        QVERIFY(panel);
        auto& slot = w.tools().clone.slot();
        slot.source = QPointF(20, 16);
        slot.offset = QPointF(0, 0);
        panel->refresh();
        auto* x = panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneOffsetX"));
        const auto type = [&](const char* text) {
            x->selectAll();
            QTest::keyClicks(x, QLatin1String(text));
            QTest::keyClick(x, Qt::Key_Return);
        };
        const std::tuple<const char*, double, const char*> steps[] = {
            {"12.6", 13, "13 px"}, {"1 cm", 100, "1 cm"}, {"7", 700, "7 cm"}, {"0,5", 50, nullptr}, {"-2 mm", -20, "-2 mm"}, {"50 px", 50, "50 px"}, {"12", 12, "12 px"}};
        for (const auto& [typed, pixels, shown] : steps) {
            type(typed);
            QCOMPARE(x->value(), pixels);
            QCOMPARE(slot.offset->x(), -pixels);
            if (shown) QCOMPARE(x->text(), QLatin1String(shown));
        }
        type("abc"); // pas une longueur : la valeur reste
        QCOMPARE(x->value(), 12.0);
        // Une longueur qui ne tombe pas sur un pixel est gardée, même quand un autre réglage change
        canvas->session()->doc().resolution = 72;
        type("1 cm");
        QVERIFY(std::abs(x->value() - 72 / 2.54) < 1e-5);
        panel->findChild<QToolButton*>(QStringLiteral("cloneFlipH"))->click();
        QVERIFY(std::abs(slot.offset->x() + 72 / 2.54) < 1e-5);
    }

    void defaultToolPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(240, 180, true));
        auto& t = w.tools();
        const auto& presets = ToolPresetLibrary::instance().presets();
        QCOMPARE(presets.size(), size_t(21));
        QSet<QString> names;
        for (const auto& preset : presets) {
            QVERIFY(!preset.color && !preset.name.isEmpty() && !names.contains(preset.name));
            names.insert(preset.name);
            QVERIFY(preset.tool != Tool::Brush && preset.tool != Tool::Eraser && preset.tool != Tool::CloneStamp);
        }
        t.heal.brush.size = 10;
        t.heal.brush.hardness = 0.25f;
        t.heal.brush.opacity = 0.4f;
        const auto tip = img::makeBrushTip({1, 0, 0, 1}, 2, 2);
        t.heal.brush.tip = tip;
        w.chooseToolPreset(0);
        QCOMPARE(t.tool, Tool::Healing);
        QCOMPARE(t.heal.brush.size, 30.0f);
        {
            // L'outil prédéfini reste surligné tant que la forme de pinceau est la sienne (PhotoCraft #25428)
            auto* list = w.panel(QStringLiteral("toolPresets"))->findChild<QListWidget*>(QStringLiteral("toolPresetList"));
            QVERIFY(list && list->currentItem() && list->currentItem()->text() == presets[0].name);
            const auto kept = t.heal.brush;
            const auto known = t.brushPresets;
            t.heal.brush.size = 44; // un simple réglage le garde
            auto* bar = w.findChild<OptionsBar*>();
            QVERIFY(bar && BrushLibrary::instance().count() > 1);
            emit bar->changed();
            QVERIFY(list->currentItem());
            emit bar->brushPresetChosen(1);
            QVERIFY(!list->currentItem() && t.toolPreset.isEmpty());
            t.heal.brush = kept;
            t.brushPresets = known;
        }
        QCOMPARE(t.heal.brush.hardness, 1.0f);
        // Un outil prédéfini fourni remet d'abord l'outil à ses réglages de départ (PhotoCraft #31884)
        QCOMPARE(t.heal.brush.opacity, 1.0f);
        QVERIFY(tip && t.heal.brush.tip != tip);
        w.chooseToolPreset(1);
        QCOMPARE(t.tool, Tool::RectMarquee);
        const auto style = [&]() -> const auto& { return t.selectionSettings().style; };
        QCOMPARE(style().kind, int(RectStyle::FixedRatio));
        QCOMPARE(style().ratioW, 1.0);
        QCOMPARE(style().ratioH, 1.0);
        w.chooseToolPreset(2);
        QCOMPARE(style().kind, int(RectStyle::FixedSize));
        QCOMPARE(style().sizeW, 1920);
        QCOMPARE(style().sizeH, 1080);
        w.chooseToolPreset(3);
        QCOMPARE(t.tool, Tool::MagneticLasso);
        QCOMPARE(t.selectionSettings().feather, 2.0);
        QCOMPARE(t.selectionTools[Tool::RectMarquee].feather, 0.0);
        t.cropDelete = true;
        w.chooseToolPreset(4);
        QCOMPARE(t.tool, Tool::Crop);
        QVERIFY(!t.cropDelete);
        t.bucket.contiguous = true;
        w.chooseToolPreset(5);
        QCOMPARE(t.tool, Tool::PaintBucket);
        QVERIFY(!t.bucket.antialias && t.bucket.contiguous && t.bucket.tolerance == 0);
        t.bucket.tolerance = 19;
        w.chooseToolPreset(6);
        QVERIFY(!t.bucket.contiguous && t.bucket.tolerance == 32);
        w.chooseToolPreset(7);
        QVERIFY(t.tool == Tool::Pen && t.penShape);
        w.chooseToolPreset(8);
        QVERIFY(t.tool == Tool::Type && t.text.size == 12);
        w.chooseToolPreset(9);
        QCOMPARE(t.text.size, 36.0f);
        w.chooseToolPreset(10);
        QVERIFY(t.tool == Tool::VerticalType && t.text.size == 24);
        w.chooseToolPreset(11);
        QCOMPARE(t.tool, Tool::Rectangle);
        for (double r : t.shape.radii) QCOMPARE(r, 16.0);
        w.chooseToolPreset(12);
        QVERIFY(t.tool == Tool::EllipseShape && t.shape.mode == ToolState::ShapeMode::Path);
        w.chooseToolPreset(13);
        QVERIFY(t.tool == Tool::Polygon && t.shape.sides == 6);
        w.chooseToolPreset(14);
        QCOMPARE(t.shape.sides, 8);
        w.chooseToolPreset(15);
        QVERIFY(t.tool == Tool::Line && t.shape.weight == 3 && t.shape.arrowEnd);
        w.chooseToolPreset(16);
        QVERIFY(t.shape.weight == 8 && !t.shape.arrowEnd); // la flèche ne reste pas
        t.shape.mode = ToolState::ShapeMode::Shape;
        w.chooseToolPreset(17);
        QVERIFY(t.tool == Tool::CustomShape && t.shape.mode == ToolState::ShapeMode::Path);
        w.chooseToolPreset(18);
        QVERIFY(t.tool == Tool::Gradient && t.gradient.type == img::GradientType::Radial);
        w.chooseToolPreset(19);
        QCOMPARE(t.gradient.type, img::GradientType::Reflected);
        w.chooseToolPreset(20);
        QCOMPARE(t.tool, Tool::BackgroundEraser);
        const auto& eraser = t.retouchSettings(t.tool);
        QCOMPARE(eraser.retouch.sampling, img::ReplaceSampling::Once);
        QVERIFY(eraser.brush.size == 40 && eraser.brush.hardness == 1);
        // Les réglages correspondants font aussi l'aller-retour dans un outil créé par l'utilisateur.
        t.shape.radii = {3, 5, 7, 9};
        for (const auto& p : presets) {
            const auto options = captureToolOptions(t, p.tool);
            ToolState restored;
            applyToolOptions(restored, p.tool, options);
            QCOMPARE(captureToolOptions(restored, p.tool), options);
        }
    }

    void toolPresetFiles()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        using Mode = ToolPresetLibrary::Mode;
        auto& lib = ToolPresetLibrary::instance();
        const auto initial = lib.presets();
        const bool sorted = lib.sortByTool();
        const auto key = QStringLiteral("toolPresets/sets");
        const auto saved = QSettings().value(key);
        const auto clear = [&] { while (!lib.presets().empty()) lib.remove(0); };
        const auto restore = qScopeGuard([&] {
            clear();
            lib.setSortByTool(sorted);
            for (const auto& p : initial) lib.add(p);
            if (saved.isValid()) QSettings().setValue(key, saved);
            else QSettings().remove(key);
        });
        lib.setSortByTool(false);
        // Renommé sans tri : le paramètre se range parmi ses voisins du même outil, qui gardent leur ordre (PhotoCraft #26038)
        clear();
        for (const auto& [name, tool] : std::initializer_list<std::pair<const char*, Tool>>{
                 {"Z", Tool::Crop}, {"C", Tool::Brush}, {"A", Tool::Brush}, {"B", Tool::Brush}, {"D", Tool::Eraser}, {"E", Tool::Brush}})
            lib.add({.name = QString::fromLatin1(name), .tool = tool});
        const auto names = [&] {
            QString all;
            for (const auto& p : lib.presets()) all += p.name;
            return all;
        };
        lib.rename(2, QStringLiteral("A"));
        QCOMPARE(names(), QStringLiteral("ZCABDE"));
        lib.rename(3, QStringLiteral("H"));
        QCOMPARE(names(), QStringLiteral("ZCAHDE"));
        lib.rename(3, QStringLiteral("b"));
        QCOMPARE(names(), QStringLiteral("ZbCADE"));
        lib.rename(1, QStringLiteral("F"));
        QCOMPARE(names(), QStringLiteral("ZCAFDE"));
        lib.rename(4, QStringLiteral("a"));
        QCOMPARE(names(), QStringLiteral("ZCAFaE"));
        clear();
        QSettings().remove(key);
        {
            // Sans tri, un outil renommé se range parmi ses voisins du même outil seulement (PhotoCraft #26038)
            clear();
            for (const auto& [name, tool] : {std::pair{"Z", Tool::Crop}, std::pair{"B", Tool::Brush}, std::pair{"C", Tool::Brush}, std::pair{"D", Tool::Eraser}, std::pair{"A", Tool::Brush}}) {
                ToolPreset p;
                p.name = QLatin1String(name);
                p.tool = tool;
                lib.add(p);
            }
            const auto names = [&] {
                QString out;
                for (const auto& p : lib.presets()) out += p.name;
                return out;
            };
            lib.rename(1, QStringLiteral("E"));
            QCOMPARE(names(), QStringLiteral("ZCEDA"));
            lib.rename(2, QStringLiteral("b"));
            QCOMPARE(names(), QStringLiteral("ZbCDA"));
            lib.rename(3, QStringLiteral("F"));
            QCOMPARE(names(), QStringLiteral("ZbCFA"));
        }
        QString error;
        QVERIFY(lib.resetSet(Mode::Replace, error));
        const auto base = dir.filePath(QStringLiteral("Origine.pcpresets"));
        QVERIFY2(lib.saveSet(base, error), qPrintable(error));
        const auto read = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
        };
        const auto file = read(base);
        QCOMPARE(file.value("format").toString(), QStringLiteral("photocraft-presets"));
        QCOMPARE(file.value("version").toInt(), 1);
        const auto rows = file.value("toolPresets").toArray();
        QCOMPARE(rows.size(), 21);
        QCOMPARE(rows[0].toObject().value("tool").toString(), QStringLiteral("healing"));
        QCOMPARE(rows[1].toObject().value("options").toObject().value("toolOptions").toObject().value("marquee_style").toString(),
                 QStringLiteral("fixedRatio"));
        QVERIFY2(lib.loadSet(base, Mode::Append, error), qPrintable(error));
        QCOMPARE(lib.presets().size(), size_t(42));
        for (size_t i = 0; i < 21; ++i) {
            QCOMPARE(lib.presets()[i].name, lib.presets()[i + 21].name); // un jeu ajouté garde ses noms (PhotoCraft #28405)
            QCOMPARE(lib.presets()[i].tool, lib.presets()[i + 21].tool);
            QCOMPARE(lib.presets()[i].options, lib.presets()[i + 21].options);
        }
        {
            // Le nom d'origine d'un outil que PhotoCraft enregistre sous un autre, pour ses anciennes versions
            const auto marked = dir.filePath(QStringLiteral("Marque.pcpresets"));
            QFile f(marked);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(R"({"format":"photocraft-presets","version":1,"toolPresets":[{"name":"Encre","tool":"brush","options":{}},)"
                    R"({"name":"Encre 2","tool":"brush","options":{"sameNamePreset":{"name":"Encre","as":"Encre 2"}}},)"
                    R"({"name":"Autre","tool":"brush","options":{"sameNamePreset":{"name":"Encre","as":"Encre 3"}}}]})");
            f.close();
            QVERIFY2(lib.loadSet(marked, Mode::Replace, error), qPrintable(error));
            QCOMPARE(lib.presets().size(), size_t(3));
            QCOMPARE(lib.presets()[1].name, QStringLiteral("Encre"));
            QVERIFY(!lib.presets()[1].sourceOptions.contains("sameNamePreset"));
            QCOMPARE(lib.presets()[2].name, QStringLiteral("Autre")); // renommé depuis : il garde son nouveau nom
        }
        {
            // Deux outils prédéfinis du même nom : le choisi, et lui seul, est surligné, renommé, puis supprimé
            clear();
            ToolState t;
            t.tool = Tool::Brush;
            ToolPresetList panel(&t, false);
            for (int size : {10, 80, 30}) lib.add({QStringLiteral("Encre"), Tool::Brush, {{"brush", QVariantMap{{"size", size}}}}, {}});
            const auto sizes = [&] {
                QList<int> all;
                for (const auto& p : lib.presets()) all << p.options.value("brush").toMap().value("size").toInt();
                return all;
            };
            t.toolPreset = QStringLiteral("Encre");
            t.toolPresetId = lib.presets()[1].id;
            panel.mark();
            QCOMPARE(panel.list()->currentRow(), 1);
            lib.add({QStringLiteral("Autre"), Tool::Eraser, {}, {}}); // la liste est refaite
            QCOMPARE(panel.list()->currentRow(), 1);
            lib.remove(0);
            QCOMPARE(panel.list()->currentRow(), 0);
            const auto saved = lib.savedSets();
            const auto twin = dir.filePath(QStringLiteral("Jumeaux.pcpresets"));
            QVERIFY2(lib.saveSet(twin, error), qPrintable(error));
            QVERIFY2(lib.loadSet(twin, Mode::Append, error), qPrintable(error));
            QSettings().setValue(QStringLiteral("toolPresets/sets"), saved); // la liste des jeux enregistrés est contrôlée plus bas
            QCOMPARE(panel.list()->count(), 6);
            QCOMPARE(panel.list()->currentRow(), 0);
            QCOMPARE(lib.presets()[3].name, QStringLiteral("Encre"));
            for (int i = 0; i < 3; ++i) lib.remove(3);
            panel.findChild<QToolButton*>(QStringLiteral("toolPresetDelete"))->click();
            QCOMPARE(sizes(), QList<int>({30, 0}));
            QCOMPARE(panel.list()->currentRow(), -1); // l'autre « Encre » n'a pas été choisi
        }
        clear();
        ToolState t;
        t.brush.tip = img::makeBrushTip({1, 0, 0.6f, 0.8f}, 2, 2);
        const std::vector<std::pair<float, float>> bend{{0, 0}, {.25f, .5f}, {1, 1}};
        t.brush.shapeDynamics.size = {.control = img::BrushControl::PenTilt, .curve = img::ResponseCurve(bend)};
        t.brush.transfer.wetness.jitter = 0.3f;
        t.brush.transfer.mix.control = img::BrushControl::PenPressure;
        t.brush.angle = -27;
        t.brush.shapeDynamics.tiltScale = 0.5f;
        t.brush.texture = {.enabled = true, .invert = true, .scale = 2, .mode = img::MaskMode::HardMix};
        t.brush.texture.pattern = {img::BrushPatternStyle::Wash, 64, 5};
        t.brush.dualBrush = {.enabled = true, .mode = img::MaskMode::ColorDodge, .tip = t.brush.tip, .size = 12, .count = 3, .flip = true};
        t.brush.pose = {.enabled = true, .tiltX = 45, .rotation = 90, .overrideTiltX = true};
        t.pencil.texture.pattern = {.tile = t.brush.tip, .id = "motif"};
        t.retouchSettings(Tool::Smudge).retouch.strength = .37f;
        t.brush.mode = img::BlendMode::Multiply;
        t.shape.radii = {2, 6, 8, 10};
        t.gradient.type = img::GradientType::Reflected;
        t.bucket.mode = img::BlendMode::Behind;
        t.bucket.allLayers = true;
        t.selectionTools[Tool::RectMarquee].style.kind = RectStyle::FixedSize;
        for (int i = 0; i <= static_cast<int>(Tool::OutlineFill); ++i) {
            const auto tool = static_cast<Tool>(i);
            lib.add({QStringLiteral("Essai %1").arg(i), tool, captureToolOptions(t, tool), QColor(75, 96, 123, 241)});
        }
        const auto all = dir.filePath(QStringLiteral("Atelier.pcpresets"));
        QVERIFY2(lib.saveSet(all, error), qPrintable(error));
        QVERIFY2(lib.saveSet(all, error), qPrintable(error));
        QCOMPARE(lib.savedSets(), QStringList({all, base}));
        const auto before = lib.presets();
        QVERIFY2(lib.loadSet(all, Mode::Replace, error), qPrintable(error));
        QCOMPARE(lib.presets().size(), before.size());
        for (size_t i = 0; i < before.size(); ++i) {
            const ToolPreset& p = lib.presets()[i];
            QCOMPARE(p.tool, before[i].tool);
            QCOMPARE(p.name, before[i].name);
            QVERIFY(p.color == before[i].color);
            ToolState restored;
            applyToolOptions(restored, p.tool, p.options);
            QCOMPARE(captureToolOptions(restored, p.tool), before[i].options);
        }
        const auto external = dir.filePath(QStringLiteral("Externe.pcpresets"));
        const auto write = [&](const QByteArray& data) {
            QFile f(external);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        const QByteArray first = R"({"name":"Encre","tool":"brush","options":{"brush":{"size":45,"tip":{"sampled":{"width":2,"height":1,"data":[0.0,1.0]}}},"foreground":[0.5,0.2,0.1],"extra":{"x":7}}})";
        const QByteArray head = R"({"format":"photocraft-presets","version":1,"toolPresets":[)";
        QVERIFY(write(head + first + "]}"));
        QVERIFY2(lib.loadSet(external, Mode::Replace, error), qPrintable(error));
        QCOMPARE(lib.presets().size(), size_t(1));
        QCOMPARE(lib.presets()[0].color.value(), QColor(128, 51, 26));
        ToolState imported;
        applyToolOptions(imported, Tool::Brush, lib.presets()[0].options);
        QVERIFY(imported.brush.tip && imported.brush.tip->data == std::vector<uint16_t>({0, 65535}));
        lib.rename(0, QStringLiteral("Encre bleue"));
        QVERIFY2(lib.saveSet(all, error), qPrintable(error));
        const auto exported = read(all).value("toolPresets").toArray().at(0).toObject();
        QCOMPARE(exported.value("options"), QJsonDocument::fromJson(first).object().value("options"));
        QCOMPARE(exported.value("name").toString(), QStringLiteral("Encre bleue"));
        // Une seule entrée invalide, une pointe tronquée ou un fichier démesuré rejettent tout le jeu.
        const QSignalSpy changed(&lib, &ToolPresetLibrary::changed);
        const auto stored = QSettings().value(QStringLiteral("toolPresets/list"));
        for (const auto& data : std::initializer_list<QByteArray>{
                 "{}", head + "]}", head + first + R"(,{"name":"Sans outil","options":{}}]})",
                 head + first + R"(,{"name":"Vide","tool":"brush","options":{"brush":{"tip":{"sampled":{"width":5000,"height":5000,"data":"AA=="}}}}}]})",
                 head + R"({"name":"Inconnu","tool":"noSuchTool","options":{}}]})", head + first + R"(,{"name":"Blanc","tool":" ","options":{}}]})",
                 head + (first + ",").repeated(1000) + first + "]}", QByteArray(16 * 1024 * 1024 + 1, ' ')}) {
            QVERIFY(write(data));
            QVERIFY(!lib.loadSet(external, Mode::Replace, error));
            QVERIFY(!error.isEmpty());
            QCOMPARE(lib.presets().size(), size_t(1));
            QCOMPARE(QSettings().value(QStringLiteral("toolPresets/list")), stored);
        }
        QCOMPARE(changed.count(), 0);
        // Un outil qu'Imagine ne connaît pas : lui seul est laissé de côté, et nommé ; l'identifiant se lit comme dans PhotoCraft
        QVERIFY(write(head + first + R"(,{"name":"Inconnu","tool":"noSuchTool","options":{}},{"name":"Gomme","tool":"Eraser_Tool","options":{}}]})"));
        QStringList skipped;
        QVERIFY2(lib.loadSet(external, Mode::Replace, error, &skipped), qPrintable(error));
        QCOMPARE(skipped, QStringList(QStringLiteral("Inconnu")));
        QCOMPARE(lib.presets().size(), size_t(2));
        QCOMPARE(lib.presets()[1].tool, Tool::Eraser);
        lib.remove(1);
        QVERIFY(!lib.saveSet(dir.path(), error));
        QCOMPARE(lib.savedSets(), QStringList({all, base}));
        lib.setSortByTool(true);
        QVERIFY(lib.resetSet(Mode::Append, error));
        QCOMPARE(lib.presets().size(), size_t(22));
        QCOMPARE(lib.presets()[0].tool, Tool::Healing);
        QVERIFY(lib.sortByTool());
    }

    void toolPresetSetMenu()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto& lib = ToolPresetLibrary::instance();
        const auto initial = lib.presets();
        const auto key = QStringLiteral("toolPresets/sets");
        const auto saved = QSettings().value(key);
        const auto clear = [&] { while (!lib.presets().empty()) lib.remove(0); };
        const auto restore = qScopeGuard([&] {
            clear();
            for (const auto& p : initial) lib.add(p);
            if (saved.isValid()) QSettings().setValue(key, saved);
            else QSettings().remove(key);
        });
        QSettings().remove(key);
        clear();
        ToolState t;
        t.tool = Tool::Brush;
        lib.add({QStringLiteral("Encre"), Tool::Brush, {}, {}});
        lib.add({QStringLiteral("Titre"), Tool::Type, {}, {}});
        ToolPresetList panel(&t, false);
        panel.currentOnly()->setChecked(true);
        QCOMPARE(panel.list()->count(), 1);
        QString error;
        const auto path = dir.filePath(QStringLiteral("Plume & encre.pcpresets"));
        QVERIFY2(lib.saveSet(path, error), qPrintable(error));
        QMenu menu;
        panel.fillMenu(menu);
        auto* reset = menu.findChild<QAction*>(QStringLiteral("resetToolPresets"));
        auto* entry = menu.actions().back();
        QVERIFY(reset && entry && entry->data().toString() == path);
        QCOMPARE(entry->text(), QStringLiteral("Plume && encre"));
        // Première question : ajouter ou remplacer. En cas de remplacement, la deuxième propose d'enregistrer.
        const auto run = [&](QAction* action, QMessageBox::StandardButton first, QMessageBox::StandardButton second = QMessageBox::NoButton) {
            QTimer reply;
            int count = 0;
            connect(&reply, &QTimer::timeout, &panel, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                const auto choice = ++count == 1 ? first : second;
                if (choice == QMessageBox::NoButton) {
                    for (auto* b : box->buttons())
                        if (b->text() == QStringLiteral("Ajouter")) { b->click(); return; }
                } else if (auto* b = box->button(choice)) {
                    b->click();
                    return;
                }
                box->reject();
                QFAIL("Réponse absente de la boîte de dialogue");
            });
            reply.start(5);
            action->trigger();
            reply.stop();
            QCOMPARE(count, second == QMessageBox::NoButton ? 1 : 2);
        };
        run(reset, QMessageBox::Cancel);
        run(reset, QMessageBox::Ok, QMessageBox::Cancel);
        QCOMPARE(lib.presets().size(), size_t(2));
        run(reset, QMessageBox::NoButton);
        QCOMPARE(lib.presets().size(), size_t(23));
        run(reset, QMessageBox::Ok, QMessageBox::No);
        QCOMPARE(lib.presets().size(), size_t(21));
        QCOMPARE(panel.list()->count(), 0);
        run(entry, QMessageBox::NoButton);
        QCOMPARE(lib.presets().size(), size_t(23));
        QCOMPARE(panel.list()->count(), 1);
        run(entry, QMessageBox::Ok, QMessageBox::No);
        QCOMPARE(lib.presets().size(), size_t(2));
        panel.currentOnly()->setChecked(false);
        QCOMPARE(panel.list()->count(), 2);
        QCOMPARE(panel.list()->item(1)->text(), QStringLiteral("Titre"));
    }

    void bundledToolPresetSets()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        using Mode = ToolPresetLibrary::Mode;
        using Set = ToolPresetLibrary::Set;
        auto& lib = ToolPresetLibrary::instance();
        const auto initial = lib.presets();
        const auto key = QStringLiteral("toolPresets/sets");
        const auto saved = QSettings().value(key);
        const bool sorted = lib.sortByTool();
        const auto restore = qScopeGuard([&] {
            while (!lib.presets().empty()) lib.remove(0);
            lib.setSortByTool(sorted);
            for (const auto& p : initial) lib.add(p);
            if (saved.isValid()) QSettings().setValue(key, saved);
            else QSettings().remove(key);
        });
        lib.setSortByTool(false);
        MainWindow w;
        w.resize(1540, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(320, 250, true);
        QTRY_VERIFY(canvas->width() > 100);
        auto& t = w.tools();
        auto& doc = canvas->session()->doc();
        doc.resolution = 300;
        ToolPresetList panel(&t, false);
        QMenu menu;
        panel.fillMenu(menu);
        auto* print = menu.findChild<QAction*>(QStringLiteral("printSizeSet"));
        auto* type = menu.findChild<QAction*>(QStringLiteral("typeSizeSet"));
        QVERIFY(print && type);
        QCOMPARE(print->text(), QStringLiteral("Formats d'impression"));
        QCOMPARE(type->text(), QStringLiteral("Tailles de texte"));
        QString error;
        QVERIFY2(lib.resetSet(Mode::Replace, error, Set::PrintSize), qPrintable(error));
        QCOMPARE(lib.presets().size(), size_t(10));
        QCOMPARE(lib.presets()[4].name, QStringLiteral("Sélection A4 210 x 297 mm"));
        w.chooseToolPreset(0);
        auto* width = w.findChild<QDoubleSpinBox*>(QStringLiteral("marqueeStyleWidth"));
        auto* height = w.findChild<QDoubleSpinBox*>(QStringLiteral("marqueeStyleHeight"));
        QVERIFY(width && height);
        QCOMPARE(t.tool, Tool::RectMarquee);
        QCOMPARE(t.selectionSettings().style.sizeW, 1200.);
        QCOMPARE(width->suffix(), QStringLiteral(" in"));
        QCOMPARE(width->value(), 4.);
        QCOMPARE(height->value(), 6.);
        w.chooseToolPreset(4);
        QCOMPARE(width->suffix(), QStringLiteral(" mm"));
        QCOMPARE(width->value(), 210.);
        QCOMPARE(height->value(), 297.);
        const auto pixels = t.selectionSettings().style.sizeH;
        width->setValue(100);
        QCOMPARE(t.selectionSettings().style.sizeW, 100 * 300. / 25.4);
        QCOMPARE(t.selectionSettings().style.sizeH, pixels);
        doc.resolution = 150;
        w.chooseToolPreset(0);
        QCOMPARE(width->value(), 8.); // 1 200 px à 150 ppp
        QCOMPARE(height->value(), 12.);
        w.chooseToolPreset(2);
        QCOMPARE(t.selectionSettings().style.sizeW, 2400.);
        w.chooseToolPreset(4);
        QCOMPARE(width->value(), 420.);
        QCOMPARE(width->actions().size(), 7);
        auto* editor = width->findChild<QLineEdit*>();
        QVERIFY(editor && editor->isVisible());
        bool unitsShown = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
                unitsShown = popup->actions() == width->actions();
                popup->close();
            }
        });
        const QPoint pos = editor->rect().center();
        QContextMenuEvent rightClick(QContextMenuEvent::Mouse, pos, editor->mapToGlobal(pos));
        QApplication::sendEvent(editor, &rightClick);
        QCoreApplication::processEvents();
        QVERIFY(unitsShown);
        width->actions().at(6)->trigger();
        width->setValue(50);
        height->actions().at(0)->trigger();
        height->setValue(80);
        QCOMPARE(width->suffix(), QStringLiteral(" %"));
        QCOMPARE(t.selectionSettings().style.sizeW, 160.);
        QCOMPARE(t.selectionSettings().style.sizeH, 80.);
        const auto mixed = captureToolOptions(t, Tool::RectMarquee);
        QCOMPARE(mixed.value("unitW").toInt(), 6);
        QCOMPARE(mixed.value("unitH").toInt(), 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({20, 20}).toPoint());
        QCOMPARE(doc.selection().bounds(), (img::Rect{20, 20, 160, 80}));
        t.cropDelete = false;
        t.crop.resolution = 72;
        w.chooseToolPreset(5);
        QVERIFY(t.tool == Tool::Crop && t.cropDelete); // le reste de l'outil reprend ses réglages de départ (PhotoCraft #31884)
        QCOMPARE(t.crop.ratio, CropSettings::Size);
        QCOMPARE(t.crop.resolution, 0.);
        auto target = t.crop.target(doc.resolution);
        QVERIFY(target && target->width == 600 && target->height == 900);
        w.chooseToolPreset(9);
        QCOMPARE(t.crop.width, (CropLength{210, 3}));
        QCOMPARE(t.crop.height, (CropLength{297, 3}));
        QCOMPARE(w.findChild<QLineEdit*>(QStringLiteral("cropWidth"))->text(), QStringLiteral("210 mm"));
        QVERIFY2(lib.resetSet(Mode::Append, error, Set::TypeSize), qPrintable(error));
        QCOMPARE(lib.presets().size(), size_t(26));
        const auto path = dir.filePath(QStringLiteral("Formats.pcpresets"));
        QVERIFY2(lib.saveSet(path, error), qPrintable(error));
        const auto before = lib.presets();
        QVERIFY2(lib.loadSet(path, Mode::Replace, error), qPrintable(error));
        for (size_t i = 0; i < before.size(); ++i) QCOMPARE(lib.presets()[i].options, before[i].options);
        const std::array<std::string, 4> styles{"Regular", "Medium", "SemiBold", "Regular"};
        int index = 10;
        for (size_t i = 0; i < styles.size(); ++i)
            for (const int size : {9, 12, 24, 48}) {
                w.chooseToolPreset(index++);
                QCOMPARE(t.tool, Tool::Type);
                QCOMPARE(t.text.family, i == 3 ? std::string("JetBrains Mono") : std::string("Inter"));
                QCOMPARE(t.text.style, styles[i]);
                QCOMPARE(t.text.size, float(size));
            }
    }

    void convertToolPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(240, 180, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto& t = w.tools();
        auto& tools = ToolPresetLibrary::instance();
        auto& brushes = BrushLibrary::instance();
        const int before = brushes.count();
        const auto initial = tools.presets();
        const auto restore = qScopeGuard([&] {
            while (brushes.count() > before) brushes.remove(brushes.count() - 1);
            while (!tools.presets().empty()) tools.remove(0);
            for (const auto& p : initial) tools.add(p);
        });
        while (!tools.presets().empty()) tools.remove(0);
        w.setTool(Tool::Brush);
        t.foreground = Qt::blue;
        t.brush.size = 35;
        t.brush.hardness = 0.4f;
        t.brush.opacity = 0.73f;
        t.brush.tip = img::makeBrushTip({1, 0, 0, 1}, 2, 2);
        const QColor color(18, 30, 200, 125);
        const QString name = QStringLiteral("Croquis");
        tools.add({name, Tool::Brush, captureToolOptions(t, Tool::Brush), color});
        tools.add({QStringLiteral("Soin"), Tool::Healing, {}, {}});
        tools.add({QStringLiteral("Gomme de fond"), Tool::BackgroundEraser, {}, {}});
        tools.add({QStringLiteral("Doux"), Tool::Pencil, {{"brush", QVariantMap{{"hardness", 0.2}}}}, {}});
        t.brush.size = 51;
        t.brush.opacity = 0.8f;
        ToolPresetList panel(&t, false);
        panel.currentOnly()->setChecked(false);
        panel.list()->setCurrentRow(1);
        QMenu unsupported;
        panel.fillMenu(unsupported);
        auto* unavailable = unsupported.findChild<QAction*>(QStringLiteral("convertToolPreset"));
        QVERIFY(unavailable && !unavailable->isEnabled());
        QCOMPARE(tools.convertToBrushes(t.brush, 2), 0);
        QCOMPARE(brushes.count(), before);
        panel.list()->setCurrentRow(0);
        QMenu menu;
        panel.fillMenu(menu);
        auto* one = menu.findChild<QAction*>(QStringLiteral("convertToolPreset"));
        auto* all = menu.findChild<QAction*>(QStringLiteral("convertAllToolPresets"));
        QVERIFY(one && one->isEnabled() && all && all->isEnabled());
        one->trigger();
        QCOMPARE(brushes.count(), before + 1);
        QCOMPARE(tools.presets().size(), size_t(4));
        QCOMPARE(t.foreground, QColor(Qt::blue));
        QCOMPARE(t.brush.size, 51.0f);
        brushes.reload();
        const auto* single = brushes.at(before);
        QVERIFY(single && single->group.empty() && single->name == name.toStdString());
        QVERIFY(single->capturesSize && single->capturesToolSettings && single->foreground == toRgba8(color));
        QVERIFY(single->brush.tip && single->brush.tip->data == t.brush.tip->data);
        auto* brushPanel = w.findChild<BrushesPanel*>();
        QVERIFY(brushPanel && brushPanel->choose(name));
        QCOMPARE(t.foreground, color);
        QCOMPARE(t.brush.size, 35.0f);
        QCOMPARE(t.brush.opacity, 0.73f);
        // Annuler ne convertit rien et ne change pas la case de la prochaine question.
        const auto answer = [&](bool checked, bool remove, bool ok) {
            bool shown = false;
            QTimer::singleShot(0, &panel, [&] {
                auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(box);
                const auto close = qScopeGuard([&] { if (box->isVisible()) box->reject(); });
                QCOMPARE(box->objectName(), QStringLiteral("convertToolPresets"));
                auto* option = box->findChild<QCheckBox*>();
                QVERIFY(option && option->isChecked() == checked);
                option->setChecked(remove);
                shown = true;
                if (ok) box->accept();
            });
            all->trigger();
            QVERIFY(shown);
        };
        answer(false, true, false);
        QCOMPARE(brushes.count(), before + 1);
        const QSignalSpy changed(&brushes, &BrushLibrary::changed);
        answer(false, false, true);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(brushes.count(), before + 3);
        QCOMPARE(brushes.at(before + 1)->name, std::string("Croquis")); // le nom déjà pris reste (PhotoCraft #20690)
        QCOMPARE(brushes.at(before + 1)->group, std::string("Outils prédéfinis convertis"));
        const auto* partial = brushes.at(before + 2);
        QVERIFY(!partial->capturesSize && !partial->capturesToolSettings && !partial->foreground);
        QCOMPARE(partial->brush.hardness, 0.2f);
        QVERIFY(partial->brush.tip && partial->brush.tip->data == t.brush.tip->data);
        t.brush.size = 22;
        t.brush.opacity = 0.6f;
        t.foreground = Qt::green;
        emit w.findChild<OptionsBar*>()->brushPresetChosen(before + 2);
        QCOMPARE(t.brush.size, 22.0f);
        QCOMPARE(t.brush.opacity, 0.6f);
        QCOMPARE(t.foreground, QColor(Qt::green));
        QCOMPARE(t.brush.hardness, 0.2f);
        answer(false, true, true);
        QCOMPARE(brushes.count(), before + 5);
        QCOMPARE(brushes.at(before + 3)->group, std::string("Outils prédéfinis convertis 2"));
        QCOMPARE(tools.presets().size(), size_t(2));
        QCOMPARE(tools.presets()[0].tool, Tool::Healing);
        QCOMPARE(tools.presets()[1].tool, Tool::BackgroundEraser);
        QCOMPARE(tools.convertToBrushes(t.brush, std::nullopt, true), 0);
        for (Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::MixerBrush, Tool::CloneStamp, Tool::HistoryBrush, Tool::Blur, Tool::Dodge})
            tools.add({toolName(tool), tool, {}, {}});
        answer(true, false, true);
        QCOMPARE(brushes.count(), before + 13);
        QCOMPARE(tools.presets().size(), size_t(10));
        brushes.reload();
        QCOMPARE(brushes.at(before + 3)->group, std::string("Outils prédéfinis convertis 2"));
    }

    // Des formes de même nom (PhotoCraft #20690) : chacune se choisit, se renomme et se supprime seule, et chaque outil garde
    // la sienne quand la liste change
    void brushPresetsSharingAName()
    {
        BrushLibrary& lib = BrushLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        const int base = lib.count();
        img::BrushPreset twin;
        twin.name = "Jumelle";
        twin.capturesSize = true;
        for (float size : {31.0f, 32.0f, 33.0f}) {
            twin.brush.size = size;
            lib.addConverted({twin}, QStringLiteral("Convertis"));
        }
        QCOMPARE(lib.at(base + 2)->name, std::string("Jumelle"));
        QCOMPARE(lib.at(base + 2)->group, std::string("Convertis 3"));
        QCOMPARE(lib.indexOf("jumelle", 1), base + 1);
        QCOMPARE(lib.indexOf("Jumelle", 3), -1);
        QCOMPARE(lib.rankOf(base + 2), 2);
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        canvas->setFocus();
        w.setTool(Tool::Brush);
        ToolState& t = w.tools();
        auto* panel = w.findChild<BrushesPanel*>();
        QVERIFY(panel);
        const auto marked = [&] {
            const auto* item = panel->list()->currentItem();
            return item ? item->data(0, Qt::UserRole).toInt() : -1;
        };
        emit w.findChild<OptionsBar*>()->brushPresetChosen(base + 2);
        QCOMPARE(t.brush.size, 33.0f);
        QCOMPARE(marked(), base + 2);
        // Les raccourcis passent par chacune
        QTest::keyClick(canvas, Qt::Key_Comma);
        QCOMPARE(t.brush.size, 32.0f);
        QTest::keyClick(canvas, Qt::Key_Comma);
        QCOMPARE(t.brush.size, 31.0f);
        QTest::keyClick(canvas, Qt::Key_Period);
        QCOMPARE(marked(), base + 1);
        t.brushPresets[Tool::Eraser] = "Jumelle";
        t.brushRanks[Tool::Eraser] = 2;
        QSettings settings;
        saveToolSettings(settings, t);
        ToolState back;
        loadToolSettings(settings, back);
        QCOMPARE(back.brushPresetRank(Tool::Eraser), 2);
        // La première s'en va sous un autre nom : les deux autres outils restent sur leur forme
        QVERIFY(!lib.rename(base, lib.at(0)->name.c_str()));
        QVERIFY(lib.rename(base, QStringLiteral("JUMELLE"))); // la casse d'un nom partagé peut changer
        QVERIFY(lib.rename(base, QStringLiteral("Seule")));
        QVERIFY(!lib.rename(base, QStringLiteral("jumelle")));
        QCOMPARE(t.brushPresetRank(Tool::Brush), 0);
        QCOMPARE(t.brushPresetRank(Tool::Eraser), 1);
        QCOMPARE(marked(), base + 1);
        lib.move(base + 2, base + 1);
        QCOMPARE(marked(), base + 2);
        QCOMPARE(t.brushPresetRank(Tool::Eraser), 0);
        // Sa forme supprimée, un outil n'en prend pas une autre du même nom
        lib.remove(base + 2);
        QVERIFY(!t.brushPresets.contains(Tool::Brush));
        QCOMPARE(marked(), -1);
        QCOMPARE(t.brushPresets.at(Tool::Eraser), std::string("Jumelle"));
        // La ligne d'une forme de même nom se renomme aussi dans la liste
        lib.addConverted({twin}, QStringLiteral("Convertis"));
        QTreeWidget list;
        fillBrushPresetList(&list, 30, 30, true);
        int editable = 0;
        for (QTreeWidgetItemIterator it(&list); *it; ++it)
            if ((*it)->text(0) == QLatin1String("Jumelle")) editable += (*it)->flags().testFlag(Qt::ItemIsEditable);
        QCOMPARE(editable, 2);
    }

    void brushPresetIncludeColor()
    {
        MainWindow w;
        auto& lib = ToolPresetLibrary::instance();
        while (!lib.presets().empty()) lib.remove(0);
        const auto open = [&](Tool tool, bool expected, bool check, bool accept) {
            w.setTool(tool);
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                auto* color = dlg->findChild<QCheckBox*>();
                QVERIFY(color);
                QCOMPARE(color->isChecked(), expected);
                color->setChecked(check);
                auto* name = dlg->findChild<QLineEdit*>();
                auto* ok = dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
                if (!lib.presets().empty()) {
                    const QString proposed = name->text();
                    name->setText(lib.presets().front().name.toUpper());
                    QVERIFY(!ok->isEnabled());
                    name->setText(proposed);
                }
                QVERIFY(ok->isEnabled());
                shown = true;
                if (accept) ok->click();
            });
            w.createToolPreset();
            QVERIFY(shown);
        };
        QSettings().setValue(QStringLiteral("toolPresets/skipBrushQuestion"), true); // sans la question du Pinceau (PhotoCraft #19842)
        const auto asked = qScopeGuard([] { QSettings().remove(QStringLiteral("toolPresets/skipBrushQuestion")); });
        open(Tool::Brush, true, false, true);
        QVERIFY(!lib.presets().front().color);
        open(Tool::Brush, false, true, false);
        QCOMPARE(lib.presets().size(), size_t(1));
        open(Tool::Pencil, true, true, true);
        open(Tool::Brush, false, true, true);
        open(Tool::Brush, true, false, false);
        QCOMPARE(lib.presets().size(), size_t(3));
        while (!lib.presets().empty()) lib.remove(0);
    }

    // Outils prédéfinis : créer (nom, « Inclure la couleur »), choisir depuis un autre outil (outil, forme et couleur
    // reviennent), « Outil actif seulement », renommer, supprimer ; le sélecteur de la barre d'options
    void toolPresets()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto& lib = ToolPresetLibrary::instance();
        while (!lib.presets().empty()) lib.remove(0);
        w.setTool(Tool::Brush);
        w.tools().brush.size = 33;
        w.tools().brush.hardness = 0.2f;
        w.tools().foreground = QColor(10, 200, 30);
        w.toolPresetName_ = QStringLiteral("Vert doux");
        w.toolPresetColor_ = true;
        w.createToolPreset();
        QCOMPARE(lib.presets().size(), size_t(1));
        QCOMPARE(lib.presets()[0].tool, Tool::Brush);
        QVERIFY(lib.presets()[0].color && *lib.presets()[0].color == QColor(10, 200, 30));
        // Un outil prédéfini de la baguette, sans couleur (la baguette ne peint pas)
        w.setTool(Tool::MagicWand);
        w.tools().wand.tolerance = 90;
        w.toolPresetName_ = QStringLiteral("Baguette large");
        w.createToolPreset();
        QVERIFY(!lib.presets()[1].color);
        // Changer les réglages puis choisir « Vert doux » : outil, forme et couleur reviennent
        w.tools().brush.size = 5;
        w.tools().foreground = Qt::black;
        w.chooseToolPreset(0);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QCOMPARE(w.tools().brush.size, 33.0f);
        QCOMPARE(w.tools().brush.hardness, 0.2f);
        QCOMPARE(w.tools().foreground, QColor(10, 200, 30));
        w.tools().wand.tolerance = 10;
        w.chooseToolPreset(1);
        QCOMPARE(w.tools().tool, Tool::MagicWand);
        QCOMPARE(w.tools().wand.tolerance, 90);
        // Le panneau : tous les outils prédéfinis ; « Outil actif seulement » ne garde que ceux de la baguette
        ToolPresetList* panel = nullptr;
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* l = qobject_cast<ToolPresetList*>(widget); l && widget->objectName() == QStringLiteral("toolPresetsPanel")) panel = l;
        QVERIFY(panel);
        QCOMPARE(panel->list()->count(), 2);
        panel->currentOnly()->setChecked(true);
        QCOMPARE(panel->list()->count(), 1);
        QCOMPARE(panel->list()->item(0)->text(), QStringLiteral("Baguette large"));
        panel->currentOnly()->setChecked(false);
        // Renommer dans la liste
        panel->list()->item(1)->setText(QStringLiteral("Baguette 90"));
        QCOMPARE(lib.presets()[1].name, QStringLiteral("Baguette 90"));
        // Un clic dans le panneau choisit l'outil prédéfini
        QListWidgetItem* first = panel->list()->item(0);
        emit panel->list()->itemClicked(first);
        QCOMPARE(w.tools().tool, Tool::Brush);
        // Le sélecteur de la barre d'options : actif, avec sa liste
        auto* picker = w.findChild<QToolButton*>(QStringLiteral("toolPresetPicker"));
        QVERIFY(picker && picker->isEnabled() && picker->menu());
        // Son bouton Supprimer, caché, a un parent (sans quoi il n'était jamais détruit)
        auto* pickerList = qobject_cast<QWidgetAction*>(picker->menu()->actions().value(0));
        QVERIFY(pickerList && pickerList->defaultWidget());
        auto* hiddenDelete = pickerList->defaultWidget()->findChild<QToolButton*>(QStringLiteral("toolPresetDelete"));
        QVERIFY(hiddenDelete && hiddenDelete->isHidden());
        // Gardés d'une séance à l'autre
        QCOMPARE(QSettings().value(QStringLiteral("toolPresets/list")).toList().size(), 2);
        // Trier par outil : l'ordre de Photoshop puis les noms ; un ajout prend sa place (PhotoCraft 12f7c21dbc)
        lib.add({QStringLiteral("Recadrage"), Tool::Crop, {}, std::nullopt});
        lib.add({QStringLiteral("acier"), Tool::Brush, {}, std::nullopt});
        lib.setSortByTool(true);
        lib.add({QStringLiteral("Soin"), Tool::Healing, {}, std::nullopt});
        QStringList order;
        for (const ToolPreset& p : lib.presets()) order << p.name;
        QCOMPARE(order, QStringList({QStringLiteral("Soin"), QStringLiteral("Recadrage"), QStringLiteral("acier"), QStringLiteral("Vert doux"), QStringLiteral("Baguette 90")}));
        {
            QMenu menu;
            panel->fillMenu(menu);
            const auto action = [&menu](const QString& name) -> QAction* {
                for (auto* a : menu.actions())
                    if (a->text() == name) return a;
                return nullptr;
            };
            const auto* sort = action(QStringLiteral("Trier par outil"));
            auto* active = action(QStringLiteral("Afficher les outils prédéfinis de l'outil actif"));
            auto* all = action(QStringLiteral("Afficher tous les outils prédéfinis"));
            QVERIFY(sort && sort->isChecked() && active && all);
            active->trigger();
            QVERIFY(panel->currentOnly()->isChecked());
            all->trigger();
            QVERIFY(!panel->currentOnly()->isChecked());
        }
        lib.setSortByTool(false);
        lib.remove(1);
        lib.remove(1);
        lib.remove(0);
        // Le coin du sélecteur change sa taille, gardée
        {
            QWidget* list = pickerList->defaultWidget();
            picker->menu()->popup(w.mapToGlobal(QPoint(20, 60)));
            QWidget* grip = list->findChild<QWidget*>(QStringLiteral("toolPresetGrip"));
            const QSize before = list->size();
            {
                // La poignée se voit : un trait net sur le fond (contraste d'au moins 3), hors de la liste et de la case (PhotoCraft #31320)
                const QImage face = list->grab().toImage().convertToFormat(QImage::Format_RGB32);
                const auto light = [](QColor c) {
                    const auto f = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
                    return 0.2126 * f(c.redF()) + 0.7152 * f(c.greenF()) + 0.0722 * f(c.blueF());
                };
                const QRect corner(grip->mapTo(list, QPoint()), grip->size());
                const double ground = light(face.pixelColor(corner.left(), corner.top()));
                double best = 1;
                for (int y = corner.top(); y <= corner.bottom(); ++y)
                    for (int x = corner.left(); x <= corner.right(); ++x) {
                        const double l = light(face.pixelColor(x, y));
                        best = std::max(best, (std::max(l, ground) + 0.05) / (std::min(l, ground) + 0.05));
                    }
                QVERIFY2(best >= 3, qPrintable(QString::number(best)));
                for (const char* name : {"toolPresetList", "toolPresetCurrentOnly"}) {
                    const auto* other = list->findChild<QWidget*>(QLatin1String(name));
                    QVERIFY(!QRect(other->mapTo(list, QPoint()), other->size()).intersects(corner));
                }
            }
            QTest::mousePress(grip, Qt::LeftButton, {}, QPoint(5, 5));
            QTest::mouseMove(grip, QPoint(45, 35));
            QMouseEvent move(QEvent::MouseMove, QPointF(45, 35), grip->mapToGlobal(QPointF(45, 35)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(grip, &move);
            QTest::mouseRelease(grip, Qt::LeftButton);
            QVERIFY(list->width() > before.width() && list->height() > before.height());
            QVERIFY(picker->menu()->width() >= list->width());
            QCOMPARE(QSettings().value(QStringLiteral("toolPresets/pickerSize")).toSize(), list->size());
            picker->menu()->close();
            QSettings().remove(QStringLiteral("toolPresets/pickerSize"));
        }
        // Supprimer
        panel->list()->setCurrentRow(0);
        panel->findChild<QToolButton*>(QStringLiteral("toolPresetDelete"))->click();
        QCOMPARE(lib.presets().size(), size_t(1));
        QCOMPARE(panel->list()->count(), 1);
        while (!lib.presets().empty()) lib.remove(0);
        w.close();
    }

    // Panneau Touches de modification : Alt coché, un clic du Tampon de duplication pose le point source
    void modifierKeysPanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        QAction* open = w.command(QStringLiteral("window.panel.modifierKeys"));
        QVERIFY(open && open->isEnabled());
        open->trigger();
        ModifierKeysPanel* panel = nullptr;
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* p = qobject_cast<ModifierKeysPanel*>(widget)) panel = p;
        QVERIFY(panel);
        QTRY_VERIFY(panel->isVisible());
        w.setTool(Tool::CloneStamp);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        panel->findChild<QToolButton*>(QStringLiteral("modifierAlt"))->click();
        QCOMPARE(panel->latched(), Qt::KeyboardModifiers(Qt::AltModifier));
        const int states = canvas->session()->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QVERIFY(w.tools().clone.slot().source && std::abs(w.tools().clone.slot().source->x() - 20) < 1);
        QCOMPARE(canvas->session()->history().count(), states); // rien n'est peint
        // Relâché : le clic suivant duplique
        panel->findChild<QToolButton*>(QStringLiteral("modifierAlt"))->click();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30));
        QCOMPARE(canvas->session()->history().count(), states + 1);
        canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Barre d'options : « Toujours utiliser la pression pour l'opacité » est actif et règle la forme de l'outil
    void pressureOpacityButton()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::CloneStamp}) {
            w.setTool(tool);
            QToolButton* b = nullptr;
            for (auto* x : w.findChildren<QToolButton*>(QStringLiteral("pressureOpacity")))
                if (x->isVisible()) b = x;
            QVERIFY(b && b->isEnabled() && b->isCheckable() && !b->isChecked());
            b->click();
            QVERIFY(w.tools().activeBrush().pressureOpacity);
            b->click();
            QVERIFY(!w.tools().activeBrush().pressureOpacity);
        }
        w.close();
    }

    void flipView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 100}, {200, 0, 0, 255}); // rouge à gauche
        s->notifyPixels(QRect(0, 0, 200, 100));
        QAction* flip = w.command(QStringLiteral("view.flipHorizontal"));
        QVERIFY(flip && flip->isEnabled() && flip->isCheckable() && !flip->isChecked());
        // Avant : le rouge est à gauche de l'écran ; après : à droite
        const auto shown = [&](double x) { return canvas->grab().toImage().pixelColor(canvas->fromDoc({x, 50}).toPoint()); };
        QCOMPARE(shown(10).red(), 200);
        flip->trigger();
        QVERIFY(flip->isChecked() && canvas->viewFlipped());
        const QPointF left = canvas->fromDoc({10, 50}); // sans la symétrie
        const QPointF mirrored(canvas->width() - left.x(), left.y());
        QCOMPARE(canvas->grab().toImage().pixelColor(mirrored.toPoint()).red(), 200);
        QCOMPARE(d.layer(0).pixels.pixel(10, 50), (img::Rgba8{200, 0, 0, 255})); // les pixels ne changent pas
        // Un clic à l'écran à l'endroit miroir peint le point (190, 50) du document
        s->addLayer();
        w.setTool(Tool::Brush);
        w.tools().brush.smoothing.amount = 0;
        w.tools().brush.size = 4;
        w.tools().brush.hardness = 1;
        w.tools().foreground = QColor(0, 0, 255);
        const QPointF right = canvas->fromDoc({190, 50});
        QTest::mouseClick(canvas, Qt::LeftButton, {}, QPoint(int(canvas->width() - right.x()), int(right.y())));
        QVERIFY(d.layer(1).pixels.pixel(190, 50).a > 200);
        QCOMPARE(d.layer(1).pixels.pixel(10, 50).a, 0);
        // Une vue par document : un autre document n'est pas en miroir
        CanvasWidget* other = w.newDocument(50, 50, true);
        QVERIFY(!other->viewFlipped() && !flip->isChecked());
        for (CanvasWidget* c : {canvas, other}) c->session()->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Une pointe plate garde son angle à l'écran dans une vue tournée ; le Crayon garde celui du document (PhotoCraft #28481)
    void brushTipInRotatedView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(200, 200, true);
        Session* s = canvas->session();
        const auto dab = [&](Tool tool, double angle, bool flipped = false) {
            canvas->setViewAngle(angle);
            canvas->setViewFlipped(flipped);
            w.setTool(tool);
            img::BrushSettings& b = tool == Tool::Pencil ? w.tools().pencil : w.tools().brush;
            b = img::BrushSettings{};
            b.size = 60;
            b.hardness = 1;
            b.roundness = 0.2f;
            b.pressureSize = false;
            const int layer = s->doc().addLayer("Essai");
            s->setActiveLayer(layer);
            const QPoint at = canvas->viewRotation().map(canvas->fromDoc({100, 100})).toPoint();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at);
            const img::Rect r = img::contentBounds(s->doc().layer(layer));
            return QSize(r.w, r.h);
        };
        const auto wide = [](QSize d) { return d.width() > 50 && d.height() < 20 && d.height() > 5; };
        QVERIFY(wide(dab(Tool::Brush, 0)));
        QVERIFY(wide(dab(Tool::Brush, 90).transposed()));
        QVERIFY(wide(dab(Tool::Brush, 90, true))); // en miroir : non mesuré, l'angle du document
        QVERIFY(wide(dab(Tool::Pencil, 90)));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void springToolKeys()
    {
        const auto prefs = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(prefs); });
        auto brief = prefs;
        brief.springTimingMs = Preferences{}.springTimingMs; // le délai par défaut, allongé pour les autres essais
        brief.save();
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(300, 180, true);
        canvas->setFocus();
        QTRY_VERIFY(canvas->hasFocus());
        w.setTool(Tool::Brush);
        const auto history = canvas->session()->history().count();
        QTest::keyClick(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::RotateView); // frappe brève
        w.setTool(Tool::Brush);
        QTest::keyPress(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::RotateView);
        QTest::qWait(220);
        QTest::keyRelease(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::Brush);
        // Une rotation, même plus courte que le délai, rend l’outil à la fin du geste.
        const auto c = canvas->rect().center();
        QTest::keyPress(canvas, Qt::Key_R);
        QTest::mousePress(canvas, Qt::LeftButton, {}, c + QPoint(80, 0));
        QTest::keyRelease(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::RotateView);
        QTest::mouseMove(canvas, c + QPoint(0, 80));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, c + QPoint(0, 80));
        QCOMPARE(w.tools().tool, Tool::Brush);
        QVERIFY(std::abs(canvas->viewAngle() - 90.) < 2.);
        QCOMPARE(canvas->session()->history().count(), history);
        QTest::keyPress(canvas, Qt::Key_H);
        QTest::keyPress(canvas, Qt::Key_Z);
        QCOMPARE(w.tools().tool, Tool::Zoom);
        QTest::keyRelease(canvas, Qt::Key_Z);
        QCOMPARE(w.tools().tool, Tool::Zoom);
        QTest::keyRelease(canvas, Qt::Key_H);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QTest::keyPress(canvas, Qt::Key_R);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        w.setTool(Tool::Pencil);
        QTest::keyRelease(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::Pencil); // un changement explicite l’emporte
        QTest::keyPress(canvas, Qt::Key_H, Qt::ShiftModifier);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        QTest::keyRelease(canvas, Qt::Key_H, Qt::ShiftModifier);
        QCOMPARE(w.tools().tool, Tool::Hand);

        // L'outil prédéfini choisi reste surligné pendant qu'une touche est tenue ; un autre outil choisi l'efface (PhotoCraft #27037)
        {
            auto& lib = ToolPresetLibrary::instance();
            const QString name = QStringLiteral("Pinceau surligné");
            lib.add({name, Tool::Brush, {}, std::nullopt});
            const auto index = [&] {
                return static_cast<int>(std::ranges::find(lib.presets(), name, &ToolPreset::name) - lib.presets().begin());
            };
            const auto forget = qScopeGuard([&] { lib.remove(index()); });
            const auto pick = [&] { w.chooseToolPreset(index()); return w.tools().tool == Tool::Brush && w.tools().toolPreset == name; };
            QVERIFY(pick());
            QTest::keyPress(canvas, Qt::Key_R);
            QCOMPARE(w.tools().tool, Tool::RotateView);
            QCOMPARE(w.tools().toolPreset, name);
            QTest::qWait(220);
            QTest::keyRelease(canvas, Qt::Key_R);
            QCOMPARE(w.tools().tool, Tool::Brush);
            QCOMPARE(w.tools().toolPreset, name);
            QTest::keyClick(canvas, Qt::Key_R); // frappe brève : l'outil est choisi
            QCOMPARE(w.tools().tool, Tool::RotateView);
            QVERIFY(w.tools().toolPreset.isEmpty());
            w.setTool(Tool::Brush);
            QVERIFY(w.tools().toolPreset.isEmpty()); // y revenir ne la rend pas
            QVERIFY(pick());
            w.setTool(Tool::Gradient);
            QVERIFY(w.tools().toolPreset.isEmpty());
            QVERIFY(pick());
            QTest::keyPress(canvas, Qt::Key_R);
            w.setTool(Tool::Pencil); // choisi pendant que la touche est tenue
            QTest::keyRelease(canvas, Qt::Key_R);
            QVERIFY(w.tools().toolPreset.isEmpty());
            w.setTool(Tool::Hand);
        }

        // Vue d'ensemble (PhotoCraft #18847) : H tenue, appuyer montre l'image entière ; le relâchement rend le zoom, centré
        // sur l'endroit où le pointeur a mené le cadre
        canvas->setViewAngle(0);
        canvas->fitToWindow(true); // la vue d'ensemble agrandit aussi une petite image
        const double fit = canvas->zoom();
        const auto overview = [&](double zoom, QPoint from, QPoint by) {
            canvas->zoomTo(zoom, canvas->rect().center());
            const double was = canvas->zoom();
            const auto centre = [&] { return (QRectF(canvas->rect()).center() - canvas->fromDoc({0, 0})) / canvas->zoom(); };
            const QPointF middle = centre();
            QTest::keyPress(canvas, Qt::Key_H);
            QTest::mousePress(canvas, Qt::LeftButton, {}, from);
            const double shown = canvas->zoom();
            QTest::mouseMove(canvas, from + by);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, from + by);
            QTest::keyRelease(canvas, Qt::Key_H);
            const QPointF moved = centre() - middle;
            return std::tuple(was, shown, canvas->zoom(), moved);
        };
        for (const double zoom : {fit * 4, fit / 2}) { // au-dessus et au-dessous du zoom ajusté
            const int changes = canvas->session()->history().count();
            QSignalSpy told(canvas, &CanvasWidget::zoomChanged);
            const auto [was, shown, after, moved] = overview(zoom, canvas->rect().center() + QPoint(20, 10), {30, -20});
            QCOMPARE(shown, fit);
            QCOMPARE(after, was);
            QCOMPARE(told.count(), 1); // zoomTo seul : le zoom annoncé ne change pas pendant la vue d'ensemble
            // Le pointeur garde sa place dans le cadre : au-dessus du zoom ajusté, le cadre part du point cliqué
            // Au-dessous, l'image entière tient dans la vue et reste au milieu
            const QPointF want = was > fit ? QPointF(30, -20) / fit + QPointF(20, 10) * (1 / fit - 1 / was) : QPointF();
            QVERIFY2(QLineF(moved, want).length() < 1.5 / was + 1, qPrintable(QStringLiteral("%1 %2 %3 %4 à %5").arg(moved.x()).arg(moved.y()).arg(want.x()).arg(want.y()).arg(was)));
            QCOMPARE(canvas->session()->history().count(), changes);
        }
        {
            // Au zoom ajusté, ou sans la touche : la main déplace la vue
            const auto [was, shown, after, moved] = overview(fit, c, {30, -20});
            QVERIFY(shown == was && after == was && moved.isNull());
            canvas->zoomTo(fit * 4, c);
            const double plain = canvas->zoom();
            QTest::mousePress(canvas, Qt::LeftButton, {}, c);
            QCOMPARE(canvas->zoom(), plain);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, c);
            // Échap garde la vue d'ensemble
            QTest::keyPress(canvas, Qt::Key_H);
            QTest::mousePress(canvas, Qt::LeftButton, {}, c);
            QTest::keyClick(canvas, Qt::Key_Escape);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, c);
            QTest::keyRelease(canvas, Qt::Key_H);
            QCOMPARE(canvas->zoom(), fit);
        }

        QTimer::singleShot(0, &w, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([d] { d->accept(); });
            auto* spring = d->findChild<QCheckBox*>("springTools");
            auto* timing = d->findChild<QSpinBox*>("springTimingMs");
            QVERIFY(spring && spring->isChecked() && timing && timing->isVisible());
            QCOMPARE(timing->minimum(), 200);
            QCOMPARE(timing->maximum(), 2000);
            timing->setValue(550);
            spring->click();
            QVERIFY(!timing->isVisible());
        });
        w.command(QStringLiteral("edit.preferences.tools"))->trigger();
        QCOMPARE(Preferences::load().springTimingMs, 550);
        QVERIFY(!Preferences::load().springTools);
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        canvas->setFocus();
        QTRY_VERIFY(canvas->hasFocus());
        QTest::keyPress(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::RotateView);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, c);
        QTest::keyRelease(canvas, Qt::Key_R);
        QCOMPARE(w.tools().tool, Tool::RotateView);
    }

    void rotatedFitAndGestures()
    {
        const auto prefs = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(prefs); });
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(1350, 420, true);
        QTRY_VERIFY(canvas->width() > 200 && canvas->height() > 200);
        const int history = canvas->session()->history().count();
        w.setTool(Tool::Pencil);
        const QRectF screen(canvas->rect()), open = canvas->openArea();
        canvas->setPixelAspect(1.5, true);
        for (const double angle : {90., 32., -125.}) {
            canvas->setViewAngle(angle);
            canvas->setViewFlipped(angle < 0);
            w.command(QStringLiteral("view.fitOnScreen"))->trigger();
            const auto extent = canvas->displayedDocumentSize();
            QVERIFY(extent.width() <= open.width() - 21 && extent.height() <= open.height() - 21);
            QVERIFY(extent.width() >= open.width() - 23 || extent.height() >= open.height() - 23);
            const auto display = [&](QPointF p) { return canvas->viewRotation().map(canvas->fromDoc(p)); };
            QVERIFY(QLineF(display({675, 210}), open.center()).length() < 1e-5);
            for (const auto& p : {QPointF(0, 0), QPointF(0, 420), QPointF(1350, 420), QPointF(1350, 0)})
                QVERIFY(open.adjusted(10.9, 10.9, -10.9, -10.9).contains(display(p)));
            canvas->fillScreen();
            for (const auto& p : {open.topLeft(), open.topRight(), open.bottomRight(), open.bottomLeft()})
                QVERIFY(QRectF(-.01, -.01, 1350.02, 420.02).contains(canvas->toDoc(canvas->unrotate(p))));
        }
        canvas->setViewFlipped(false);
        canvas->setViewAngle(23);
        canvas->fitToWindow();
        const QPointF at = screen.center() + QPointF(25, 30);
        const auto gesture = [&](Qt::NativeGestureType type, double value) {
            QNativeGestureEvent g(type, QPointingDevice::primaryPointingDevice(), 2, at, at, canvas->mapToGlobal(at), value, QPointF());
            QApplication::sendEvent(canvas, &g);
        };
        gesture(Qt::RotateNativeGesture, 5);
        QCOMPARE(canvas->viewAngle(), 23.); // désactivé au départ
        const auto pixel = canvas->toDoc(canvas->unrotate(at));
        const double initial = canvas->zoom();
        gesture(Qt::ZoomNativeGesture, .25);
        QCOMPARE(canvas->zoom(), initial * 1.25);
        QVERIFY(QLineF(pixel, canvas->toDoc(canvas->unrotate(at))).length() < 1e-6);
        QTimer::singleShot(0, &w, [] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto close = qScopeGuard([d] { d->accept(); });
            auto* all = d->findChild<QCheckBox*>("enhancedGestures");
            auto* rotate = d->findChild<QCheckBox*>("trackpadRotate");
            auto* pinch = d->findChild<QCheckBox*>("trackpadPinch");
            QVERIFY(all && all->isVisible() && rotate && pinch && pinch->isChecked());
            all->click();
            QVERIFY(!rotate->isEnabled() && !pinch->isEnabled());
            QVERIFY(!d->findChild<QCheckBox*>("touchGestures")->isChecked());
            all->click();
            rotate->click();
            pinch->click();
        });
        w.command(QStringLiteral("edit.preferences.enhancedControls"))->trigger();
        QVERIFY(Preferences::load().trackpadRotate && !Preferences::load().trackpadPinch);
        gesture(Qt::ZoomNativeGesture, .25);
        QCOMPARE(canvas->zoom(), initial * 1.25);
        gesture(Qt::RotateNativeGesture, -35);
        QCOMPARE(canvas->viewAngle(), -12.);
        gesture(Qt::RotateNativeGesture, 205);
        QCOMPARE(canvas->viewAngle(), -167.);
        canvas->setViewFlipped(true);
        gesture(Qt::RotateNativeGesture, 5);
        QCOMPARE(canvas->viewAngle(), -172.);
        QCOMPARE(canvas->session()->history().count(), history);
    }

    void rotateView()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        w.setTool(Tool::RotateView);
        // Glisser d'un quart de tour autour du centre (sens horaire)
        const QPointF c = QRectF(canvas->rect()).center();
        QTest::mousePress(canvas, Qt::LeftButton, {}, (c + QPointF(100, 0)).toPoint());
        QTest::mouseMove(canvas, (c + QPointF(70, 70)).toPoint());
        QTest::mouseMove(canvas, (c + QPointF(0, 100)).toPoint());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, (c + QPointF(0, 100)).toPoint());
        QVERIFY(std::abs(canvas->viewAngle() - 90) < 1.5);
        // Maj : par pas de 15°
        QTest::mousePress(canvas, Qt::LeftButton, {}, (c + QPointF(100, 0)).toPoint());
        {
            // QTest::mouseMove ne transmet pas les touches de modification
            const QPointF at = c + QPointF(100, 18);
            QMouseEvent move(QEvent::MouseMove, at, canvas->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::ShiftModifier);
            QApplication::sendEvent(canvas, &move);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::ShiftModifier, (c + QPointF(100, 18)).toPoint());
        QCOMPARE(canvas->viewAngle(), 105.0);
        // Le champ de la barre d'options suit, et le règle
        auto* angle = w.findChild<QDoubleSpinBox*>(QStringLiteral("viewAngle"));
        QVERIFY(angle);
        QCOMPARE(angle->value(), 105.0);
        angle->setValue(90);
        QCOMPARE(canvas->viewAngle(), 90.0);
        // Un clic à l'écran touche le bon pixel du document malgré la rotation
        w.setTool(Tool::Pencil);
        w.tools().foreground = Qt::red;

        const QPoint screen = canvas->viewRotation().map(canvas->fromDoc({30.5, 20.5})).toPoint();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, screen);
        // (la position de l'écran est arrondie au pixel : à un pixel près)
        const QImage painted = s->render();
        bool near = false;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) near = near || painted.pixelColor(30 + dx, 20 + dy) == QColor(Qt::red);
        QVERIFY(near);
        QCOMPARE(painted.pixelColor(170, 80), QColor(Qt::white));
        // Échap avec l'outil : retour à l'affichage droit
        w.setTool(Tool::RotateView);
        canvas->setFocus();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->viewAngle(), 0.0);
    }

    void contentAwareFill()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 100}, {60, 90, 200, 255});
        d.layer(0).pixels.fillRect({70, 40, 10, 10}, {255, 255, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 100));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(160, 100, {68, 38, 14, 14}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        // Remplir › Contenu pris en compte
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* contents = dlg->findChild<QComboBox*>();
            contents->setCurrentIndex(contents->findText(QStringLiteral("Contenu pris en compte")));
            dlg->accept();
        });
        w.command(QStringLiteral("edit.fill"))->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Remplir"));
        const img::Rgba8 p = d.layer(0).pixels.pixel(75, 45);
        QVERIFY(std::abs(p.r - 60) <= 4 && std::abs(p.b - 200) <= 4);
    }

    // Retirer a sa propre taille. Un ancien pilotage de la taille ne doit pas contredire le bouton de pression (#21916).
    void removeSizeField()
    {
        MainWindow w;
        w.resize(1700, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(200, 140, true);
        w.setTool(Tool::Remove);
        auto* bar = w.findChild<OptionsBar*>();
        auto* page = bar->findChild<QStackedWidget*>()->currentWidget();
        QVERIFY(!page->findChild<QToolButton*>(QStringLiteral("brushPresetButton")));
        QVERIFY(!bar->popupBrushPreset(QPoint(50, 50)));
        auto* size = page->findChild<QSpinBox*>(QStringLiteral("removeSize"));
        auto* pressure = page->findChild<QToolButton*>(QStringLiteral("removePressure"));
        auto* subtract = page->findChild<QToolButton*>(QStringLiteral("removeSubtract"));
        QVERIFY(size && pressure && subtract);
        QVERIFY(subtract->geometry().right() < size->x() && size->geometry().right() < pressure->x());
        auto& b = w.tools().remove.brush;
        QCOMPARE(size->value(), 19);
        QVERIFY(!b.pressureSize && !pressure->isChecked());
        pressure->click();
        QVERIFY(b.pressureSize);
        const auto enter = [size](const char* text) {
            size->setFocus();
            size->selectAll();
            QTest::keyClicks(size, QLatin1String(text));
            QTest::keyClick(size, Qt::Key_Return);
            QCoreApplication::processEvents();
        };
        enter("120");
        QCOMPARE(b.size, 120.f);
        QVERIFY(!QApplication::activeModalWidget());
        for (const auto& [text, limit] : {std::pair{"9999", 5000}, std::pair{"0", 1}}) {
            enter(text);
            QCOMPARE(size->value(), limit);
            QTRY_VERIFY(QApplication::activeModalWidget());
            auto* alert = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(alert && alert->text().contains(QStringLiteral("5000")));
            alert->accept();
        }
        auto* arrow = size->findChild<QToolButton*>();
        QVERIFY(arrow && arrow->isVisible());
        QTest::mouseClick(arrow, Qt::LeftButton);
        auto* menu = QApplication::activePopupWidget();
        QVERIFY(menu);
        const auto sliders = menu->findChildren<QSlider*>();
        QCOMPARE(sliders.size(), 1);
        sliders.front()->setValue(37);
        QCOMPARE(b.size, 37.f);
        QCOMPARE(size->value(), 37);
        menu->close();
        w.setTool(Tool::SpotHealing);
        QVERIFY(bar->popupBrushPreset(QPoint(50, 50)));
        QApplication::activePopupWidget()->close();
        w.setTool(Tool::Remove);
        QCOMPARE(size->value(), 37);
        QVERIFY(pressure->isChecked());
        // Un ancien réglage peut venir d'un outil prédéfini ou des préférences.
        b.shapeDynamics.enabled = true;
        b.shapeDynamics.size.control = img::BrushControl::PenPressure;
        const auto saved = captureToolOptions(w.tools(), Tool::Remove);
        QTemporaryDir directory;
        QSettings prefs(directory.filePath(QStringLiteral("tools.ini")), QSettings::IniFormat);
        saveToolSettings(prefs, w.tools());
        ToolState back;
        loadToolSettings(prefs, back);
        QCOMPARE(back.remove.brush.size, 37.f);
        QVERIFY(back.remove.brush.pressureSize);
        QCOMPARE(back.remove.brush.shapeDynamics.size.control, img::BrushControl::Off);
        QCOMPARE(back.brush.shapeDynamics.size.control, img::BrushControl::PenPressure);
        bar->resetTools(false);
        QVERIFY(!b.pressureSize && !pressure->isChecked());
        QCOMPARE(size->value(), 19);
        applyToolOptions(w.tools(), Tool::Remove, saved);
        QCOMPARE(b.size, 37.f);
        QVERIFY(b.pressureSize);
        QCOMPARE(b.shapeDynamics.size.control, img::BrushControl::Off);
    }

    void removeTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 140, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 140}, {200, 180, 120, 255});
        d.layer(0).pixels.fillRect({96, 40, 6, 60}, {20, 20, 20, 255}); // un poteau
        s->notifyPixels(QRect(0, 0, 200, 140));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Remove);
        w.tools().remove.brush.size = 14;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(99, 38));
        for (int y = 45; y <= 102; y += 5) QTest::mouseMove(canvas, at(99, y));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(99, 102));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Outil Retirer"));
        const img::Rgba8 p = d.layer(0).pixels.pixel(99, 70);
        QVERIFY(std::abs(p.r - 200) <= 6 && std::abs(p.b - 120) <= 6);
        // Hors du trait, rien n'a changé
        QVERIFY(d.layer(0).pixels.pixel(10, 10) == (img::Rgba8{200, 180, 120, 255}));
    }

    // Retirer remplit les pixels du calque dont le masque est choisi, et laisse ce masque (PhotoCraft #32972)
    void removeUnderTheMask()
    {
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        QTRY_VERIFY(canvas->width() > 200);
        Session* s = canvas->session();
        s->addLayer();
        img::Layer& l = *s->doc().activeLayer();
        l.pixels.fillRect({0, 0, 80, 60}, {200, 180, 120, 255});
        l.pixels.fillRect({38, 20, 4, 20}, {20, 20, 20, 255});
        l.mask.emplace(255);
        l.mask->pixels.fillRect({36, 18, 8, 24}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Calque"));
        s->setEditingMask(true);
        w.setTool(Tool::Remove);
        w.tools().remove.brush.size = 12;
        const auto stroke = [&] {
            const auto at = [&](double y) { return canvas->fromDoc({40, y}).toPoint(); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(16));
            QTest::mouseMove(canvas, at(30));
            QTest::mouseMove(canvas, at(44));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(44));
        };
        const auto filled = [&] {
            const img::Layer& now = *s->doc().activeLayer();
            const img::Rgba8 p = now.pixels.pixel(40, 30);
            return std::abs(p.r - 200) <= 6 && now.mask->value(40, 30) == 0 && now.mask->value(5, 5) == 255;
        };
        stroke();
        QVERIFY(filled() && s->editingMask());
        s->undo();
        s->setEditingMask(true);
        w.tools().remove.afterEach = false; // les traits qui attendent Entrée aussi
        stroke();
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(filled());
        w.tools().remove.afterEach = true;
        // Le masque montré seul reste la cible
        s->undo();
        s->setEditingMask(true);
        s->setMaskView(1);
        stroke();
        QCOMPARE(int(s->doc().activeLayer()->pixels.pixel(40, 30).r), 20);
    }

    // « Supprimer après chaque trait » décoché : les traits attendent Entrée ; Alt ou « Soustraire » en retire, Annuler
    // reprend le dernier, Échap les abandonne ; « Créer un nouveau calque » (PhotoCraft #12543 à #12546, #12549)
    void removeWaitingStrokes()
    {
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 140, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 140}, {200, 180, 120, 255});
        for (int x : {40, 100, 160}) d.layer(0).pixels.fillRect({x, 60, 10, 10}, {20, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 200, 140));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Remove);
        const auto button = [&](const char* name) { return w.findChild<QAbstractButton*>(QLatin1String(name)); };
        QVERIFY(button("removeEach")->isChecked() && !button("removeNewLayer")->isChecked() && !button("removeApply")->isEnabled());
        QCOMPARE(w.findChild<QSpinBox*>(QStringLiteral("removeOverlayOpacity"))->value(), 50);
        QCOMPARE(w.tools().remove.overlay, QColor(0xEC, 0x5A, 0xAA));
        w.tools().remove.brush.size = 20;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto dark = [&](int layer, int x) { return d.layer(layer).pixels.pixel(x, 65).r < 60; };
        const int states = s->history().index();
        button("removeSubtract")->click();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(45, 65)); // rien à soustraire
        QCOMPARE(canvas->removeWaiting(), 0);
        button("removeAdd")->click();
        button("removeEach")->click();
        for (int x : {45, 105, 165}) QTest::mouseClick(canvas, Qt::LeftButton, {}, at(x, 65));
        QVERIFY(canvas->removeWaiting() == 3 && dark(0, 45) && s->history().index() == states);
        QVERIFY(button("removeApply")->isEnabled() && !button("removeEach")->isEnabled());
        // L'incrustation teinte la zone peinte, pas l'image
        const QImage view = canvasView(canvas);
        QVERIFY(view.pixelColor(at(45, 73) * view.devicePixelRatio()) != view.pixelColor(at(45, 100) * view.devicePixelRatio()));
        w.command(QStringLiteral("edit.undo"))->trigger(); // le dernier trait
        QVERIFY(canvas->removeWaiting() == 2 && s->history().index() == states);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(105, 65)); // Alt : soustrait
        QCOMPARE(canvas->removeWaiting(), 3);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(canvas->removeWaiting() == 0 && s->history().index() == states + 1);
        QVERIFY(!dark(0, 45) && dark(0, 105) && dark(0, 165)); // un seul état ; le soustrait est resté
        // Échap, puis un changement d'outil, abandonnent les traits
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(105, 65));
        QTest::keyClick(canvas, Qt::Key_Escape);
        QCOMPARE(canvas->removeWaiting(), 0);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(105, 65));
        w.setTool(Tool::Brush);
        QVERIFY(canvas->removeWaiting() == 0 && dark(0, 105));
        // Sur un nouveau calque : celui du dessous ne change pas
        w.setTool(Tool::Remove);
        button("removeEach")->click();
        button("removeNewLayer")->click();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(105, 65));
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(QString::fromStdString(d.layer(1).name), QStringLiteral("Modifications de l'outil Retirer"));
        QVERIFY(dark(0, 105) && d.layer(1).pixels.pixel(105, 65).a == 255 && !dark(1, 105) && d.layer(1).pixels.pixel(10, 10).a == 0);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    // Retirer sur un nouveau calque, le résultat d'avant actif : le trait suivant se remplit d'après l'image visible, sans le
    // réglage du dessus, et rien autour ne donne pas de calque (PhotoCraft #32979)
    void removeOnTheResultLayer()
    {
        img::Document doc(200, 64);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 200, 64}, {192, 192, 192, 255});
        for (int x : {40, 180}) doc.layer(0).pixels.fillRect({x, 28, 6, 6}, {16, 16, 16, 255});
        const auto stroke = [](Session& s, int x, bool all = false) {
            img::RemoveArea a;
            a.mask.pixels.fillRect({x - 6, 25, 18, 12}, {255, 255, 255, 255});
            RemoveSettings r;
            r.newLayer = true;
            r.allLayers = all;
            return s.removeStrokes({a}, r);
        };
        for (const bool invert : {false, true}) {
            Session s(img::Document(doc), QStringLiteral("Essai"));
            s.doc().setActive(0);
            QVERIFY(stroke(s, 40));
            QCOMPARE(s.doc().active(), 1);
            if (invert) {
                const int at = s.doc().addLayer("Négatif");
                s.doc().layer(at).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
                s.doc().setActive(1);
            }
            QVERIFY(stroke(s, 180));
            QCOMPARE(s.doc().active(), 2);
            const img::Rgba8 filled = s.doc().activeLayer()->pixels.pixel(183, 31);
            QVERIFY(filled.a == 255 && std::abs(filled.r - 192) <= 4);
        }
        // Une image transparente autour des objets : ni calque ni état
        img::Document clear(200, 64);
        clear.addLayer("Objets");
        for (int x : {40, 180}) clear.layer(0).pixels.fillRect({x, 28, 6, 6}, {16, 16, 16, 255});
        Session s(std::move(clear), QStringLiteral("Essai"));
        s.doc().setActive(0);
        const int states = s.history().index();
        for (const bool all : {false, true}) QVERIFY(!stroke(s, 40, all));
        QCOMPARE(s.doc().layerCount(), 1);
        QCOMPARE(s.history().index(), states);
    }

    // Tant que des traits de l'outil Retirer attendent, rien ne change l'image dessous ni ne les abandonne (PhotoCraft #33029)
    void removeWaitingHoldsTheMenus()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.resize(1500, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 140, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 140}, {200, 180, 120, 255});
        for (int x : {40, 100}) d.layer(0).pixels.fillRect({x, 60, 10, 10}, {20, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 200, 140));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Remove);
        w.findChild<QAbstractButton*>(QStringLiteral("removeEach"))->setChecked(false);
        w.tools().remove.afterEach = false;
        w.tools().remove.brush.size = 20;
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        const char* held[] = {"image.adjustments.invert", "layer.new.layer", "select.all", "filter.blur.gaussianBlur", "edit.fill", "file.new", "view.newGuide",
                              "history.stepBackward", "window.panel.adjustments"};
        const char* kept[] = {"edit.undo", "file.close", "view.zoomIn", "window.panel.layers"};
        for (const char* id : held) QVERIFY2(on(id), id);
        const auto stroke = [&](int x) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({double(x), 65}).toPoint()); };
        stroke(45);
        stroke(105);
        QCOMPARE(canvas->removeWaiting(), 2);
        const int states = s->history().index();
        for (const char* id : held) QVERIFY2(!on(id), id);
        for (const char* id : kept) QVERIFY2(on(id), id);
        // Les lettres d'outil, l'échange des couleurs et le mode Masque
        const QColor front = w.tools().foreground;
        for (const Qt::Key k : {Qt::Key_V, Qt::Key_X, Qt::Key_Q}) QTest::keyClick(&w, k);
        QCOMPARE(w.tools().tool, Tool::Remove);
        QCOMPARE(w.tools().foreground, front);
        QVERIFY(!s->inQuickMask());
        w.findChild<ToolBox*>()->quickMaskButton()->click();
        QVERIFY(!s->inQuickMask() && !w.findChild<ToolBox*>()->quickMaskButton()->isChecked());
        // Une ligne du panneau Historique
        auto* history = w.findChild<HistoryPanel*>();
        auto* list = history->findChild<QListWidget*>(QStringLiteral("historyList"));
        emit list->itemClicked(list->item(history->stateRow(0)));
        QCOMPARE(s->history().index(), states);
        // Une action
        img::ActionSet set;
        set.name = "Essai";
        img::Action action;
        action.name = "Inverser";
        img::ActionStep step;
        step.command = "image.adjustments.invert";
        action.steps.push_back(step);
        set.actions.push_back(action);
        ActionsPanel* panel = w.actionsPanel();
        panel->askContinue = [](const QString&) { return false; };
        panel->setSets({set});
        QVERIFY(!panel->playAction(0, 0));
        QCOMPARE(canvas->removeWaiting(), 2);
        QCOMPARE(s->history().index(), states);
        // Le port de contrôle donne la raison
        auto* app = new remote::AppControl(w);
        remote::Access access;
        QString announce, error;
        access.readRoots = QStringList{dir.path()};
        access.token = remote::newToken();
        QVERIFY(app->start(0, access, announce, error));
        ControlLink link(app->port());
        QVERIFY(link.ask("auth", {{QStringLiteral("token"), access.token}}).value(QLatin1String("ok")).toBool());
        const QString why = MainWindow::tr("Appliquez ou réinitialisez d'abord les traits de l'outil Retirer.");
        QJsonObject r = link.ask("engine.execute", {{QStringLiteral("command"), QStringLiteral("image.adjustments.invert")}});
        QCOMPARE(r.value(QLatin1String("errorCode")).toString(), QStringLiteral("command_disabled"));
        QCOMPARE(r.value(QLatin1String("error")).toString(), why);
        r = link.ask("ui.menu.invoke", {{QStringLiteral("id"), QStringLiteral("select.all")}});
        QCOMPARE(r.value(QLatin1String("error")).toString(), why);
        QCOMPARE(canvas->removeWaiting(), 2);
        // Annuler, par le port puis au clavier : un trait à la fois, sans toucher à l'historique
        QVERIFY(link.ask("engine.execute", {{QStringLiteral("command"), QStringLiteral("edit.undo")}}).value(QLatin1String("ok")).toBool());
        QCOMPARE(canvas->removeWaiting(), 1);
        QCOMPARE(s->history().index(), states);
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(canvas->removeWaiting(), 0);
        QCOMPARE(s->history().index(), states + 1);
        for (const char* id : held) QVERIFY2(on(id), id);
        // Des traits abandonnés par un changement de calque rendent aussi les menus
        stroke(45);
        QVERIFY(!on("select.all"));
        s->addLayer();
        QTRY_VERIFY(on("select.all"));
        QCOMPARE(canvas->removeWaiting(), 0);
        QTest::keyClick(&w, Qt::Key_V);
        QCOMPARE(w.tools().tool, Tool::Move);
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void largePatchPreview()
    {
        MainWindow w;
        w.resize(1400, 820);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(560, 220, true);
        QTRY_VERIFY(canvas->width() > 200);
        Session* s = canvas->session();
        auto& doc = s->doc();
        doc.layer(0).pixels.fillRect(doc.bounds(), {100, 100, 100, 255});
        doc.layer(0).pixels.fillRect({108, 80, 30, 60}, {230, 25, 30, 255});
        s->notifyPixels(QRect(0, 0, 560, 220));
        s->commit(QStringLiteral("Pinceau"));
        s->selectMask(img::Mask::rect(560, 220, {20, 20, 240, 180}), QStringLiteral("Lasso"));
        w.setTool(Tool::Patch);
        w.tools().patch.contentAware = false;
        w.tools().patch.destination = true;
        canvas->fitToWindow();
        const int before = s->history().index();
        const auto at = [&](int x) { return canvas->fromDoc({double(x), 100.}).toPoint(); };
        const auto red = [&](int x) { return doc.layer(0).pixelAt(x, 100).r; };
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(120));
        QTest::mouseMove(canvas, at(340));
        QTRY_COMPARE(red(340), 230);
        QCOMPARE(s->history().index(), before);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(340));
        QCOMPARE(red(340), 100);
        QCOMPARE(s->history().index(), before);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(120));
        QTest::mouseMove(canvas, at(340));
        QTRY_COMPARE(red(340), 230);
        QTest::mouseMove(canvas, at(400));
        QTRY_COMPARE(red(400), 230);
        QCOMPARE(red(340), 100);
        QCOMPARE(red(120), 230);
        QCOMPARE(s->history().index(), before);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(400));
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(red(400), 230);
        s->undo();
        QCOMPARE(red(400), 100);
        QCOMPARE(red(120), 230);
        s->redo();
        QCOMPARE(red(400), 230);
    }

    void contentAwareMove()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 200, 120}, {90, 140, 90, 255});
        d.layer(0).pixels.fillRect({40, 50, 10, 10}, {250, 20, 20, 255});
        s->notifyPixels(QRect(0, 0, 200, 120));
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(200, 120, {36, 46, 18, 18}), img::Mask::Op::Replace, QStringLiteral("Lasso"));
        w.setTool(Tool::ContentAwareMove);
        w.tools().patch.transformOnDrop = false; // le dépôt déplace tout de suite (la boîte : contentMoveTransform)
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        canvas->fitToWindow();
        const auto displayedRed = [&](int x) { return canvas->grab().toImage().pixelColor(at(x, 55)).red(); };
        const int before = s->history().index();
        QVERIFY(displayedRed(95) < 120);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
        QTest::mouseMove(canvas, at(95, 55));
        QTRY_VERIFY(displayedRed(95) > 200);
        QCOMPARE(d.layer(0).pixelAt(95, 55).r, 90);
        QCOMPARE(s->history().index(), before);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(95, 55));
        QTRY_VERIFY(displayedRed(95) < 120);
        QCOMPARE(s->history().index(), before);
        QVERIFY(d.selection().at(45, 55) > 0);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
        QTest::mouseMove(canvas, at(95, 55));
        QTest::mouseMove(canvas, at(145, 55));
        QTRY_VERIFY(displayedRed(145) > 200);
        QVERIFY(displayedRed(95) < 120);
        QCOMPARE(d.layer(0).pixelAt(145, 55).r, 90);
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            canvas->grab().save(dir + QStringLiteral("/deplacement-contenu.png"));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 55));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection déplacée selon le contenu")); // (PhotoCraft #12184)
        // La tache est partie de sa place, elle est à l'endroit visé, la sélection l'a suivie
        QVERIFY(std::abs(d.layer(0).pixels.pixel(45, 55).r - 90) <= 6);
        QVERIFY(d.layer(0).pixels.pixel(145, 55).r > 200);
        QVERIFY(d.selection().at(145, 55) > 0 && d.selection().at(45, 55) == 0);
        s->undo();
        // Flèches : le contour d'un pixel, de dix avec Maj, sans les pixels ; pas quand la boîte de dépôt est posée (#33336)
        QTest::keyClick(canvas, Qt::Key_Right);
        QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
        QVERIFY(d.selection().at(36, 60) == 0 && d.selection().at(37, 56) > 0 && d.selection().at(37, 55) == 0 && d.selection().at(54, 73) > 0);
        QCOMPARE(d.layer(0).pixels.pixel(45, 55).r, 250);
        s->undo();
        w.tools().patch.transformOnDrop = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
        QTest::mouseMove(canvas, at(80, 55));
        // Maj pendant le glisser : l'axe le plus long seul (#33331)
        QTest::mouseMove(canvas, at(145, 75), 0);
        QTest::keyPress(canvas, Qt::Key_Shift, Qt::ShiftModifier);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::ShiftModifier, at(145, 75));
        QTest::keyRelease(canvas, Qt::Key_Shift);
        QVERIFY(canvas->contentMoveBoxUp());
        QTest::keyClick(canvas, Qt::Key_Right);
        QVERIFY(canvas->contentMoveBoxUp());
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(d.layer(0).pixels.pixel(145, 55).r > 200 && d.layer(0).pixels.pixel(145, 75).r < 200);
        QVERIFY(d.selection().at(145, 55) > 0 && d.selection().at(145, 75) == 0);
        s->undo();
        w.tools().patch.transformOnDrop = false;
        // Etendre : la tache reste aussi à sa place
        w.tools().patch.extend = true;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(45, 55));
        QTest::mouseMove(canvas, at(145, 55));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(145, 55));
        QVERIFY(d.layer(0).pixels.pixel(45, 55).r > 200 && d.layer(0).pixels.pixel(145, 55).r > 200);
    }

    // Déplacement basé sur le contenu lâché sur un objet dynamique ou un texte : la question avant la boîte ; un groupe ou un
    // calque masqué : l'alerte ; un déplacement qui serait refusé ne pixellise rien (PhotoCraft #33348)
    void contentMoveAsksToRasterize()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 120, true);
        QTRY_VERIFY(canvas->width() > 50);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        s->addLayer();
        d.activeLayer()->pixels.fillRect({40, 50, 10, 10}, {250, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(d.activeLayer()->smart);
        const int layer = d.active();
        const auto select = [&](img::Rect r) { s->combineSelection(img::Mask::rect(200, 120, r), img::Mask::Op::Replace, QStringLiteral("Lasso")); };
        select({36, 46, 18, 18});
        w.setTool(Tool::ContentAwareMove);
        w.tools().patch.moveAllLayers = false;
        QString asked;
        const auto drop = [&](QPointF from, QPointF to, bool yes) {
            asked.clear();
            QTimer::singleShot(0, &w, [&asked, yes] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                asked = box->text();
                box->button(yes ? QMessageBox::Ok : QMessageBox::Cancel) ? box->button(yes ? QMessageBox::Ok : QMessageBox::Cancel)->click() : box->accept();
            });
            QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc(from).toPoint());
            if (!QApplication::activeModalWidget()) QTest::mouseMove(canvas, canvas->fromDoc(to).toPoint());
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc(to).toPoint());
            QApplication::processEvents();
        };
        const auto before = s->render();
        for (const bool box : {true, false}) {
            w.tools().patch.transformOnDrop = box;
            const int step = s->history().index();
            drop({45, 55}, {95, 55}, false);
            QVERIFY2(asked.contains(QStringLiteral("pixellis")), qPrintable(asked));
            QVERIFY(d.layer(layer).smart && !canvas->contentMoveBoxUp() && s->history().index() == step && s->render() == before);
            drop({45, 55}, {95, 55}, true);
            QVERIFY(!d.layer(layer).smart);
            QCOMPARE(canvas->contentMoveBoxUp(), box);
            QCOMPARE(s->history().index(), step + (box ? 1 : 2));
            if (box) QTest::keyClick(canvas, Qt::Key_Escape);
            else QCOMPARE(d.layer(layer).pixelAt(95, 55).r, uint8_t(250));
            while (s->history().index() > step) s->undo();
            QVERIFY(d.layer(layer).smart);
        }
        // Rien à déplacer dans la sélection : dit sans question, l'objet reste
        select({120, 80, 20, 20});
        const int step = s->history().index();
        drop({130, 90}, {110, 80}, true);
        QVERIFY2(asked.contains(QStringLiteral("vide")), qPrintable(asked));
        QVERIFY(d.layer(layer).smart && s->history().index() == step);
        select({36, 46, 18, 18});
        const auto refused = [&](const QString& why) {
            const int state = s->history().index();
            drop({45, 55}, {95, 55}, true);
            return asked.contains(why) && s->history().index() == state && !canvas->contentMoveBoxUp();
        };
        s->setLayerVisible(layer, false);
        QVERIFY2(refused(QStringLiteral("masqué")) && d.layer(layer).smart, qPrintable(asked));
        s->setLayerVisible(layer, true);
        s->setLayerLocks(layer, img::LockAll);
        QVERIFY2(refused(QStringLiteral("verrouillé")) && d.layer(layer).smart, qPrintable(asked));
        s->setLayerLocks(layer, 0);
        w.tools().patch.moveAllLayers = true;
        QVERIFY2(refused(QStringLiteral("modifiable")) && d.layer(layer).smart, qPrintable(asked));
        w.tools().patch.moveAllLayers = false;
        s->groupSelected(QStringLiteral("Groupe"));
        QVERIFY2(refused(QStringLiteral("groupe")), qPrintable(asked));
        s->setUnsaved(false);
    }

    void contentMoveAndPatchOptions()
    {
        // Champs, plages et valeurs de départ de PhotoCraft (retouch_ui/bar/heal.rs)
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        const auto box = [&](const char* name) { return w.findChild<QSpinBox*>(QLatin1String(name)); };
        const auto is = [](const QSpinBox* b, int low, int high, int value) {
            return b && b->isEnabled() && b->minimum() == low && b->maximum() == high && b->value() == value;
        };
        w.setTool(Tool::ContentAwareMove);
        QVERIFY(is(box("moveStructure"), 1, 7, 4) && is(box("moveColor"), 0, 10, 0));
        box("moveStructure")->setValue(2);
        box("moveColor")->setValue(8);
        QVERIFY(w.tools().patch.structure == 2 && w.tools().patch.color == 8);
        w.setTool(Tool::Patch);
        QVERIFY(is(box("patchDiffusion"), 1, 7, 5) && is(box("patchStructure"), 1, 7, 4) && is(box("patchColor"), 0, 10, 0));
        QVERIFY(box("patchDiffusion")->isVisible() && !box("patchStructure")->isVisible());
        box("patchDiffusion")->setValue(3);
        w.findChild<QCheckBox*>(QStringLiteral("patchTransparent"))->setChecked(true);
        QVERIFY(w.tools().patch.diffusion == 3 && w.tools().patch.transparent);
        // Selon le contenu : Structure et Couleur remplacent les réglages de la pièce normale
        w.tools().patch.contentAware = true;
        w.setTool(Tool::ContentAwareMove);
        w.setTool(Tool::Patch);
        QVERIFY(!box("patchDiffusion")->isVisible() && box("patchStructure")->isVisible());
        box("patchColor")->setValue(6);
        QVERIFY(w.tools().patch.patchColor == 6 && w.tools().patch.color == 8);
    }

    void patchTool()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 160, 100}, {90, 140, 90, 255});
        d.layer(0).pixels.fillRect({30, 40, 8, 8}, {250, 20, 20, 255});
        d.layer(0).pixels.fillRect({90, 57, 8, 7}, {20, 20, 250, 255}); // la réparation l'y prendrait sans Maj
        s->notifyPixels(QRect(0, 0, 160, 100));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::Patch);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Hors sélection : un tracé au lasso
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(24, 34));
        QTest::mouseMove(canvas, at(44, 34));
        QTest::mouseMove(canvas, at(44, 54));
        QTest::mouseMove(canvas, at(24, 54));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(24, 54));
        QVERIFY(d.hasSelection() && d.selection().at(34, 44) > 0);
        // Glisser la sélection vers le fond : la tache disparaît, déjà pendant le glisser (aperçu sans état d'historique,
        // PhotoCraft patch_preview)
        const int states = s->history().count();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(34, 44));
        QTest::mouseMove(canvas, at(64, 44));
        QTest::mouseMove(canvas, at(94, 44));
        QTRY_VERIFY(std::abs(d.layer(0).pixels.pixel(34, 44).r - 90) <= 6);
        QCOMPARE(s->history().count(), states);
        // Revenu au départ, l'aperçu rend les pixels
        QTest::mouseMove(canvas, at(34, 44));
        QTRY_VERIFY(d.layer(0).pixels.pixel(34, 44).r == 250);
        QTest::mouseMove(canvas, at(94, 60));
        QTest::keyPress(canvas, Qt::Key_Shift, Qt::ShiftModifier); // Maj : horizontal ou vertical (#12129)
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::ShiftModifier, at(94, 60));
        QTest::keyRelease(canvas, Qt::Key_Shift);
        QCOMPARE(s->history().count(), states + 1);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Sélection de la pièce"));
        QVERIFY(std::abs(d.layer(0).pixels.pixel(34, 44).r - 90) <= 6);
    }

    // Panneau Source de duplication : cinq sources, décalage montré, largeur, symétrie, incrustation, et « Ignorer
    // les calques de réglage »
    void cloneSourcePanel()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        // Bandes : rouge (0-20), bleu (20-30), vert (30-40), blanc ensuite
        d.layer(0).pixels.fillRect({0, 0, 20, 60}, {200, 0, 0, 255});
        d.layer(0).pixels.fillRect({20, 0, 10, 60}, {0, 0, 200, 255});
        d.layer(0).pixels.fillRect({30, 0, 10, 60}, {0, 200, 0, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::CloneStamp);
        CloneSettings& c = w.tools().clone;
        c.brush.size = 4;
        c.brush.hardness = 1;
        c.brush.smoothing.amount = 0;
        c.aligned = false;
        // Le panneau s'ouvre par le bouton de la barre d'options
        CloneSourcePanel* panel = nullptr; // panneau flottant : hors des enfants de la fenêtre
        for (QWidget* widget : QApplication::allWidgets())
            if (auto* p = qobject_cast<CloneSourcePanel*>(widget)) panel = p;
        QVERIFY(panel);
        QToolButton* toggle = nullptr;
        for (auto* b : w.findChildren<QToolButton*>(QStringLiteral("cloneSourceToggle")))
            if (b->isVisible()) toggle = b;
        QVERIFY(toggle);
        // Le bouton est enfoncé tant que le panneau est montré (PhotoCraft d8975b944f)
        QVERIFY(!toggle->isChecked());
        toggle->click();
        QTRY_VERIFY(panel->isVisible());
        QTRY_VERIFY(toggle->isChecked());
        toggle->click();
        QTRY_VERIFY(!panel->isVisible() && !toggle->isChecked());
        toggle->click();
        QTRY_VERIFY(panel->isVisible() && toggle->isChecked());
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto px = [&](int x) { return d.layer(0).pixels.pixel(x, 30); };
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) panel->window()->grab().save(shots + QStringLiteral("/source-duplication.png"));
        // Source 1 au bord rouge-bleu ; le panneau montre le document et le calque
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 30));
        auto* name = panel->findChild<QLabel*>(QStringLiteral("cloneSourceName"));
        QCOMPARE(name->text(), c.slot().document); // un seul calque : le document suffit (PhotoCraft #27621)
        // Sans transformation : un trait de 70 à 84 lit la source 14 pixels plus loin, en 34 (vert)
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 30));
        QTest::mouseMove(canvas, at(84, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(84, 30));
        QCOMPARE(px(84), (img::Rgba8{0, 200, 0, 255}));
        // Le décalage montré est source − destination
        QCOMPARE(panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneOffsetX"))->value(), -50.0);
        s->undo();
        // L à 200 % : la source est lue deux fois moins loin ; en +14, on lit 27 (bleu)
        auto* width = panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneWidth"));
        auto* height = panel->findChild<QDoubleSpinBox*>(QStringLiteral("cloneHeight"));
        auto* link = panel->findChild<QToolButton*>(QStringLiteral("cloneLink"));
        QVERIFY(height && link && link->isChecked()); // liées au départ, et égales (PhotoCraft #27606)
        link->click();
        width->setValue(70);
        height->setValue(120);
        QCOMPARE(c.slot().width, 70.0);
        QCOMPARE(c.slot().height, 120.0);
        link->click(); // lier donne à la hauteur la valeur de la largeur
        QCOMPARE(c.slot().height, 70.0);
        height->setValue(60);
        QCOMPARE(c.slot().width, 60.0);
        width->setValue(200);
        QCOMPARE(c.slot().width, 200.0);
        QCOMPARE(c.slot().height, 200.0);
        // L et H vont de 1 à 400 % : une valeur tapée au-delà prend le bout le plus proche (PhotoCraft #27601)
        link->click();
        for (QDoubleSpinBox* f : {width, height})
            for (const auto& [typed, kept] : {std::pair("5000", 400.0), std::pair("0", 1.0), std::pair("-50", 1.0), std::pair("0,5", 1.0), std::pair("33.33", 33.3), std::pair("", 33.3)}) {
                f->setFocus();
                f->selectAll();
                QTest::keyClick(f, Qt::Key_Delete);
                QTest::keyClicks(f, QLatin1String(typed));
                QTest::keyClick(f, Qt::Key_Return);
                QCOMPARE(f == width ? c.slot().width : c.slot().height, kept);
            }
        link->click();
        width->setValue(200);
        c.slot().source = QPointF(20, 30);
        img::Rgba8 got{};
        {
            // Le trait part de 70 et va jusqu'à 84 : le pixel 84 est lu en 20 + (84,5 − 70) / 2
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 30));
            QTest::mouseMove(canvas, at(84, 30));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(84, 30));
            got = px(84);
        }
        QCOMPARE(got, (img::Rgba8{0, 0, 200, 255}));
        s->undo();
        // Réinitialiser la transformation, puis Retourner horizontalement : à gauche du départ, on lit à droite de la source
        panel->findChild<QToolButton*>(QStringLiteral("cloneReset"))->click();
        QCOMPARE(c.slot().width, 100.0);
        panel->findChild<QToolButton*>(QStringLiteral("cloneFlipH"))->click();
        QVERIFY(c.slot().flipH);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(70, 30));
        QTest::mouseMove(canvas, at(64, 30));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(64, 30));
        QCOMPARE(px(64), (img::Rgba8{0, 0, 200, 255})); // 20 + (70 − 63,5) = 26,5 : bleu
        s->undo();
        panel->findChild<QToolButton*>(QStringLiteral("cloneReset"))->click();
        // Source 2 : pas de point source, le trait est refusé ; retour à la source 1
        panel->findChild<QToolButton*>(QStringLiteral("cloneSource2"))->click();
        QCOMPARE(c.active, 1);
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(84, 30));
        QCOMPARE(s->history().count(), states);
        panel->findChild<QToolButton*>(QStringLiteral("cloneSource1"))->click();
        QCOMPARE(c.active, 0);
        // Incrustation sur toute la vue (non écrêtée) : la vue change sous le pointeur
        c.overlay.clipped = false;
        QTest::mouseMove(canvas, at(84, 30));
        QEnterEvent enter(QPointF(at(84, 30)), QPointF(at(84, 30)), QPointF(canvas->mapToGlobal(at(84, 30))));
        QApplication::sendEvent(canvas, &enter);
        const QImage withOverlay = canvasView(canvas);
        c.overlay.show = false;
        canvas->update();
        const QImage without = canvasView(canvas);
        QVERIFY(withOverlay != without);
        c.overlay.show = true;
        c.overlay.clipped = true;
        {
            // Ecrêtée : à travers la pointe, pleine au centre malgré l'opacité de l'outil, douce au bord
            const img::BrushSettings kept = c.brush;
            c.brush.size = 30;
            c.brush.hardness = 0;
            c.brush.opacity = 0.1f;
            c.overlay.opacity = 100;
            const auto seen = [&](double x) { return canvasView(canvas).pixelColor(at(x, 30) * canvas->devicePixelRatioF()); };
            c.overlay.show = false;
            const QColor middle = seen(84.5), edge = seen(95.5);
            c.overlay.show = true;
            const double full = std::abs(seen(82.5).redF() - middle.redF()) + std::abs(seen(82.5).greenF() - middle.greenF());
            const double soft = std::abs(seen(95.5).redF() - edge.redF()) + std::abs(seen(95.5).greenF() - edge.greenF());
            QVERIFY2(full > 0.5 && soft > 0.01 && soft < full * 0.9, qPrintable(QStringLiteral("%1 %2").arg(full).arg(soft)));
            c.brush = kept;
        }
        // Ignorer les calques de réglage : sous un Négatif, avec « Tous les calques », le rouge reste rouge
        {
            auto* timer = new QTimer;
            QObject::connect(timer, &QTimer::timeout, [timer] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                timer->stop();
                timer->deleteLater();
                dlg->accept();
            });
            timer->start(10);
        }
        w.command(QStringLiteral("layer.newAdjustmentLayer.invert"))->trigger();
        QCOMPARE(d.layerCount(), 2);
        s->setActiveLayer(0);
        c.sample = CloneSample::All;
        c.ignoreAdjustments = true;
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(10, 30));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(90, 30));
        QCOMPARE(px(90), (img::Rgba8{200, 0, 0, 255}));
        c.ignoreAdjustments = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(90, 50));
        QCOMPARE(d.layer(0).pixels.pixel(90, 50), (img::Rgba8{55, 255, 255, 255}));
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void cloneLiveOverlay()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(120, 60, true);
        QTRY_VERIFY(c->width() > 100);
        auto* s = c->session();
        const img::Rgba8 red{220, 0, 0, 255}, white{255, 255, 255, 255};
        auto& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 120, 60}, white);
        d.layer(0).pixels.fillRect({0, 0, 35, 60}, red);
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Pinceau"));
        const int steps = s->history().index();
        w.setTool(Tool::CloneStamp);
        auto& clone = w.tools().clone;
        clone.brush.size = 14;
        clone.brush.hardness = 1;
        clone.brush.smoothing.amount = 0;
        clone.overlay.clipped = false;
        clone.overlay.autoHide = false;
        clone.overlay.opacity = 100;
        const auto at = [&](int x) { return c->fromDoc({double(x), 30}).toPoint(); };
        const auto seen = [&](int x) { return canvasView(c).pixelColor(at(x) * c->devicePixelRatioF()); };
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, at(20));
        QTest::mouseMove(c, at(50));
        QEnterEvent enter(QPointF(at(50)), QPointF(at(50)), QPointF(c->mapToGlobal(at(50))));
        QApplication::sendEvent(c, &enter);
        for (auto sample : {CloneSample::Current, CloneSample::CurrentAndBelow, CloneSample::All}) {
            clone.sample = sample;
            QVERIFY(seen(80).green() > 200);
            QTest::mousePress(c, Qt::LeftButton, {}, at(50));
            QCOMPARE(d.layer(0).pixels.pixel(50, 30), red);
            QCOMPARE(d.layer(0).pixels.pixel(80, 30), white);
            // Le rouge posé en 50 est déjà visible dans l’incrustation en 80.
            QVERIFY(seen(80).green() < 30);
            QCOMPARE(s->history().index(), steps);
            clone.overlay.autoHide = true;
            c->update();
            QVERIFY(seen(80).green() > 200);
            QTest::mouseMove(c, at(80));
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(80));
            // L’échantillon du trait reste figé au départ, sans recopier la peinture fraîche.
            QCOMPARE(d.layer(0).pixels.pixel(80, 30), white);
            s->undo();
            clone.overlay.autoHide = false;
            QTest::mouseMove(c, at(50));
        }
    }

    void cloneStamp()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 20, 60}, {200, 40, 40, 255}); // bande rouge à gauche
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        w.setTool(Tool::CloneStamp);
        w.tools().clone.brush.size = 10;
        w.tools().clone.brush.hardness = 1;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        // Sans point source : refusé
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30));
        QCOMPARE(s->history().count(), states);
        // Alt + clic dans le rouge, puis un trait dans le blanc : le rouge y est dupliqué
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(10, 30));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Tampon de duplication"));
        QVERIFY(d.layer(0).pixels.pixel(60, 30) == (img::Rgba8{200, 40, 40, 255}));
        // Aligné : le décalage est gardé ; à 70, la source est en 20 (blanc)
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70, 30));
        QVERIFY(d.layer(0).pixels.pixel(70, 30) == (img::Rgba8{255, 255, 255, 255}));
        s->undo();
        // Non aligné : chaque trait repart du point source
        w.tools().clone.aligned = false;
        w.tools().clone.slot().offset.reset();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(80, 30));
        QVERIFY(d.layer(0).pixels.pixel(80, 30) == (img::Rgba8{200, 40, 40, 255}));
        // Tous les calques : un calque vide au-dessus duplique l'image fusionnée
        s->addLayer();
        w.tools().clone.sample = CloneSample::All;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 10));
        QVERIFY(d.layer(1).pixels.pixel(50, 10) == (img::Rgba8{200, 40, 40, 255}));
        // Calque actif : rien à dupliquer depuis le calque vide
        w.tools().clone.sample = CloneSample::Current;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 50));
        QCOMPARE(d.layer(1).pixels.pixel(50, 50).a, uint8_t(0));
    }

    void cloneSourceWithoutPixels()
    {
        img::Document doc(100, 60);
        doc.addLayer("Photo");
        const img::Rgba8 red{200, 40, 40, 255};
        doc.layer(0).pixels.fillRect({0, 0, 20, 60}, red);
        doc.addGroup("Groupe");
        Session src(std::move(doc), QStringLiteral("Ouvrir"));
        ToolState tools;
        tools.tool = Tool::CloneStamp;
        tools.clone.overlay.clipped = false;
        tools.clone.brush.hardness = 1;
        CanvasWidget canvas(&src, &tools);
        canvas.resize(400, 240);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        const QPoint from = canvas.fromDoc({10, 30}).toPoint(), to = canvas.fromDoc({60, 30}).toPoint();
        const auto preview = [&] {
            QEnterEvent enter(to, to, canvas.mapToGlobal(to));
            QApplication::sendEvent(&canvas, &enter);
            return canvasView(&canvas);
        };
        QSignalSpy status(&canvas, &CanvasWidget::message);
        QSignalSpy refused(&canvas, &CanvasWidget::refused);
        const auto pick = [&] { QTest::mouseClick(&canvas, Qt::LeftButton, Qt::AltModifier, from); };
        auto& slot = tools.clone.slot();
        // Groupe actif : Alt + clic, incrustation sous le pointeur puis clic, sans toucher à l'image.
        QVERIFY(src.doc().activeLayer()->group);
        const int before = src.history().count();
        pick();
        QVERIFY(!status.isEmpty() && status.last().first().toString().contains(QStringLiteral("Tous les calques")));
        QVERIFY(!slot.source);
        const QImage without = preview();
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, to);
        QCOMPARE(refused.size(), 1);
        QCOMPARE(src.history().count(), before);
        // Une source valide peut devenir illisible après le prélèvement, y compris avec l'aperçu en cache.
        src.setActiveLayer(0);
        pick();
        QVERIFY(slot.source);
        QVERIFY(preview() != without);
        src.deselectLayers();
        // Le curseur « interdit » d'un groupe cache l'anneau, pas celui sans calque : comparer à la même vue sans source
        const auto bare = [&] {
            const auto kept = std::exchange(slot.source, std::nullopt);
            const QImage image = preview();
            slot.source = kept;
            return image;
        };
        QCOMPARE(preview(), bare());
        src.setActiveLayer(1);
        QCOMPARE(preview(), without);

        // Si la destination est un autre document, le trait doit aussi contrôler la source, même sans incrustation.
        img::Document other(100, 60);
        other.addLayer("Retouche");
        Session dst(std::move(other), QStringLiteral("Nouveau"));
        CanvasWidget target(&dst, &tools);
        QSignalSpy warning(&target, &CanvasWidget::message);
        const auto stamp = [&] { QTest::mouseClick(&target, Qt::LeftButton, {}, target.fromDoc({60, 30}).toPoint()); };
        const int states = dst.history().count();
        tools.clone.overlay.show = false;
        for (const Tool tool : {Tool::CloneStamp, Tool::Healing}) {
            tools.tool = tool;
            warning.clear();
            stamp();
            QVERIFY(!warning.isEmpty() && warning.last().first().toString().contains(QStringLiteral("Tous les calques")));
            QVERIFY(!slot.offset && !tools.heal.offset);
            QCOMPARE(dst.history().count(), states);
            QCOMPARE(dst.doc().layer(0).pixels.pixel(60, 30).a, uint8_t(0));
        }
        // Le groupe ne bloque ni l'échantillonnage de l'image fusionnée, ni celui de son masque.
        tools.tool = Tool::CloneStamp;
        tools.clone.sample = CloneSample::All;
        pick();
        stamp();
        QCOMPARE(dst.doc().layer(0).pixels.pixel(60, 30), red);
        QVERIFY(src.addMask(Session::MaskKind::RevealAll));
        src.setEditingMask(true);
        tools.clone.sample = CloneSample::Current;
        pick();
        QVERIFY(!slot.offset);
        stamp();
        QCOMPARE(dst.doc().layer(0).pixels.pixel(60, 30), (img::Rgba8{255, 255, 255, 255}));
    }

    // Dégradé classique sur un calque aux pixels verrouillés : une alerte ; la transparence verrouillée se peint (PhotoCraft #32954)
    void classicGradientLockedPixels()
    {
        Session s(img::Document(80, 60), QStringLiteral("Ouvrir"));
        s.addLayer();
        s.doc().layer(0).pixels.fillRect({0, 0, 80, 60}, {210, 80, 30, 255});
        s.commit(QStringLiteral("Calque"));
        ToolState tools;
        tools.tool = Tool::Gradient;
        tools.gradient.classic = true;
        CanvasWidget canvas(&s, &tools);
        canvas.resize(400, 300);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        QSignalSpy status(&canvas, &CanvasWidget::message), refused(&canvas, &CanvasWidget::refused);
        const auto drag = [&] {
            const auto at = [&](double x) { return canvas.fromDoc({x, 20}).toPoint(); };
            QTest::mousePress(&canvas, Qt::LeftButton, {}, at(20));
            QTest::mouseMove(&canvas, at(60));
            QTest::mouseRelease(&canvas, Qt::LeftButton, {}, at(60));
        };
        const int states = s.history().count();
        s.doc().layer(0).locks = img::LockPixels;
        drag();
        QCOMPARE(refused.count(), 1);
        QVERIFY(refused[0][0].toString().contains(QStringLiteral("verrouillé")));
        QCOMPARE(s.history().count(), states);
        s.doc().layer(0).locks = img::LockTransparency;
        drag();
        QCOMPARE(refused.count(), 1);
        QCOMPARE(s.history().count(), states + 1);
    }

    // Densité − et + sur les encres d'un document Multicouche : + en met, − en retire (PhotoCraft #33245)
    void toneToolsOnInks()
    {
        for (const img::SampleType depth : {img::SampleType::U8, img::SampleType::U16})
            for (const Tool tool : {Tool::Burn, Tool::Dodge}) {
                img::Document doc(80, 60);
                doc.addLayer("Calque");
                doc.layer(0).pixels.fillRect({0, 0, 80, 60}, {200, 150, 120, 255});
                if (depth != img::SampleType::U8) QVERIFY(img::convertDepth(doc, depth, false, "", ""));
                img::convertToMultichannel(doc, {"C", "M", "J", "N", "Alpha"}, "Arrière-plan");
                Session s(std::move(doc), QStringLiteral("Ouvrir"));
                s.selectChannel(img::alphaBase(s.doc()) + 1, false);
                QVERIFY(s.spotTarget());
                ToolState tools;
                tools.tool = tool;
                tools.retouchSettings(tool).brush.size = 20;
                CanvasWidget canvas(&s, &tools);
                canvas.resize(400, 300);
                canvas.show();
                QVERIFY(QTest::qWaitForWindowExposed(&canvas));
                const auto ink = [&](int x) { return int(s.doc().channels[1].plane.value(x, 20)); };
                const int before = ink(40);
                QVERIFY(before > 20 && before < 235);
                QTest::mouseClick(&canvas, Qt::LeftButton, {}, canvas.fromDoc({40, 20}).toPoint());
                QVERIFY2(tool == Tool::Burn ? ink(40) > before : ink(40) < before, qPrintable(QStringLiteral("%1 -> %2").arg(before).arg(ink(40))));
                QCOMPARE(ink(75), before);
            }
    }

    void toolsWithoutPixelTarget()
    {
        img::Document doc(80, 60);
        doc.addLayer("Photo");
        doc.layer(0).pixels.fillRect(doc.bounds(), {210, 80, 30, 255});
        doc.addGroup("Groupe");
        doc.setSelection(img::Mask::rect(80, 60, {10, 10, 20, 20}));
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        ToolState tools;
        tools.gradient.classic = true;
        tools.patch.contentAware = true;
        tools.pattern = img::builtinPatterns()[0].items[1];
        CanvasWidget canvas(&s, &tools);
        canvas.resize(400, 300);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        const auto at = [&](double x) { return canvas.fromDoc({x, 20}).toPoint(); };
        QSignalSpy status(&canvas, &CanvasWidget::message), refused(&canvas, &CanvasWidget::refused), asked(&canvas, &CanvasWidget::brushRasterizationRequested);
        constexpr Tool paintTools[] = {Tool::Brush, Tool::Pencil, Tool::MixerBrush, Tool::Eraser, Tool::BackgroundEraser, Tool::MagicEraser,
                                       Tool::HistoryBrush, Tool::ArtHistoryBrush, Tool::PatternStamp, Tool::CloneStamp, Tool::Healing,
                                       Tool::SpotHealing, Tool::Remove, Tool::RedEye, Tool::Patch, Tool::ContentAwareMove, Tool::ColorReplacement,
                                       Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::Gradient, Tool::PaintBucket};
        const auto drag = [&] {
            QTest::mousePress(&canvas, Qt::LeftButton, {}, at(20));
            QTest::mouseMove(&canvas, at(48));
            QTest::mouseRelease(&canvas, Qt::LeftButton, {}, at(48));
        };
        const auto check = [&] {
            const int states = s.history().count();
            QVERIFY(!s.paintTarget());
            for (Tool tool : paintTools) {
                tools.tool = tool;
                status.clear();
                refused.clear();
                asked.clear();
                drag();
                QVERIFY2(!refused.isEmpty() || !status.isEmpty() || !asked.isEmpty(), qPrintable(toolName(tool))); // un remplissage : la question de la pixellisation
                QVERIFY2(!canvas.isStroking() && !canvas.contentMoveBoxUp() && !s.previewing(), qPrintable(toolName(tool)));
                QCOMPARE(s.history().count(), states);
            }
            // Les commandes et les validations différées doivent aussi se protéger sans passer par le clic.
            QVERIFY(!s.patch({28, 0}, {}));
            QVERIFY(!s.patch({28, 0}, tools.patch));
            QVERIFY(!s.patchWithPattern(tools.pattern));
            QVERIFY(!s.clearSelected(QStringLiteral("Effacer"), {255, 255, 255, 255}));
            QVERIFY(!s.fill({255, 255, 255, 255}, {}, QStringLiteral("Remplir")));
            QVERIFY(!s.contentAwareMove({28, 0}, tools.patch));
            QVERIFY(!s.contentAwareFill(img::BlendMode::Normal, 1, false, QStringLiteral("Remplir")));
            QVERIFY(!s.redEye({20, 20}, 50, 50));
            QVERIFY(!s.canAdjust());
            QVERIFY(!s.autoAdjust(img::AutoLevels::Contrast));
            QVERIFY(!s.equalize(true));
            const img::Adjustment invert{.kind = img::Adjustment::Kind::Invert};
            QVERIFY(!s.adjust(invert, QStringLiteral("Négatif")));
            s.previewAdjustment(invert);
            QVERIFY(!s.previewing());
            bool called = false;
            const Session::Filter filter = [&](img::Plane&, const img::Rect& area, const img::Mask&) {
                called = true;
                return area;
            };
            s.previewFilter(filter);
            QVERIFY(!s.applyFilterNow(filter, QStringLiteral("Filtre")));
            QVERIFY(!s.applyFilterNow(filter, QStringLiteral("Copie"), true));
            QVERIFY(!called && !s.previewing());
            QCOMPARE(s.history().count(), states);
            QCOMPARE(s.doc().layer(0).pixels.pixel(20, 20), (img::Rgba8{210, 80, 30, 255}));
        };
        check(); // groupe
        s.deselectLayers();
        check();
        // Sur un remplissage ou un réglage, le masque est automatiquement ciblé tant qu'il existe.
        for (bool fill : {true, false}) {
            if (fill) s.newFillLayer(img::FillContent{}, QStringLiteral("Couleur"), QStringLiteral("Couleur"));
            else s.newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
            QVERIFY(s.editingMask() && s.paintTarget() && s.canAdjust());
            tools.tool = Tool::Brush;
            tools.foreground = Qt::black;
            QTest::mouseClick(&canvas, Qt::LeftButton, {}, at(20));
            QVERIFY(s.doc().activeLayer()->mask->value(20, 20) < 255);
            s.deleteMask();
            s.doc().setSelection(img::Mask::rect(80, 60, {10, 10, 20, 20}));
            check();
        }
        // Une surface entièrement transparente reste une cible. Chaque geste part d'un calque neuf.
        tools.patch.transformOnDrop = false;
        for (Tool tool : paintTools) {
            s.addLayer();
            s.doc().setSelection(img::Mask::rect(80, 60, {10, 10, 20, 20}));
            QVERIFY(s.paintTarget() && s.paintTarget()->pixels.bounds().empty());
            tools.tool = tool;
            if (tool == Tool::CloneStamp || tool == Tool::Healing)
                QTest::mouseClick(&canvas, Qt::LeftButton, Qt::AltModifier, at(48));
            drag();
            QVERIFY2(!canvas.isStroking() && !canvas.contentMoveBoxUp() && !s.previewing(), qPrintable(toolName(tool)));
            if (tool == Tool::Brush || tool == Tool::Pencil || tool == Tool::PaintBucket)
                QVERIFY2(s.paintTarget()->pixels.pixel(20, 20).a > 0, qPrintable(toolName(tool)));
            QCOMPARE(s.doc().layer(0).pixels.pixel(20, 20), (img::Rgba8{210, 80, 30, 255}));
        }
        s.addLayer();
        const int before = s.history().count();
        s.previewAdjustment(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
        s.hidePreview();
        QVERIFY(!s.endPreview(false, {}));
        QCOMPARE(s.history().count(), before);
        QVERIFY(s.paintTarget()->pixels.bounds().empty());
    }

    void changePaintTargetDuringPreview()
    {
        img::Document doc(80, 60);
        doc.addLayer("Photo");
        const img::Rgba8 red{200, 30, 10, 255};
        doc.layer(0).pixels.fillRect(doc.bounds(), red);
        doc.addGroup("Groupe");
        Session s(std::move(doc), QStringLiteral("Ouvrir"));
        ToolState tools;
        CanvasWidget canvas(&s, &tools);
        canvas.resize(400, 300);
        canvas.show();
        QVERIFY(QTest::qWaitForWindowExposed(&canvas));
        const auto at = [&](double x) { return canvas.fromDoc({x, 20}).toPoint(); };
        const img::Adjustment invert{.kind = img::Adjustment::Kind::Invert};
        const int states = s.history().count();
        s.setActiveLayer(0);
        s.previewAdjustment(invert);
        QVERIFY(s.previewing() && s.doc().layer(0).pixels.pixel(20, 20) != red);
        s.setActiveLayer(1);
        QVERIFY(!s.previewing());
        s.hidePreview();
        QVERIFY(!s.endPreview(true, QStringLiteral("Négatif")));
        QCOMPARE(s.doc().layer(0).pixels.pixel(20, 20), red);
        QCOMPARE(s.history().count(), states);
        // Le masque d'un groupe reste une cible valide. Quitter son aperçu restaure le masque.
        QVERIFY(s.addMask(Session::MaskKind::RevealAll));
        QVERIFY(s.canAdjust());
        s.previewAdjustment(invert);
        QVERIFY(s.previewing());
        s.setEditingMask(false);
        QVERIFY(!s.previewing() && !s.paintTarget());
        QCOMPARE(s.doc().layer(1).mask->value(20, 20), 255);
        s.setEditingMask(true);
        tools.tool = Tool::Brush;
        tools.foreground = Qt::black;
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, at(20));
        QVERIFY(s.doc().layer(1).mask->value(20, 20) < 255);
        // Une pièce en cours ou son calcul différé ne doit pas viser le prochain calque.
        s.setActiveLayer(0);
        s.doc().setSelection(img::Mask::rect(80, 60, {10, 10, 20, 20}));
        tools.tool = Tool::Patch;
        QTest::mousePress(&canvas, Qt::LeftButton, {}, at(20));
        QTest::mouseMove(&canvas, at(48));
        QTRY_VERIFY(s.previewing());
        s.deselectLayers();
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, at(48));
        QVERIFY(!s.previewing());
        s.setActiveLayer(0);
        tools.tool = Tool::ContentAwareMove;
        QVERIFY(canvas.beginContentMoveBox({28, 0}));
        s.setActiveLayer(1);
        QVERIFY(!canvas.contentMoveBoxUp() && !s.previewing());
        QCOMPARE(s.doc().layer(0).pixels.pixel(20, 20), red);
        // Un calque transparent accepte le pinceau et un changement de calque en plein trait.
        s.addLayer();
        const int empty = s.doc().active();
        QCOMPARE(s.doc().layer(empty).pixels.pixel(20, 20).a, uint8_t(0));
        tools.tool = Tool::Brush;
        QTest::mousePress(&canvas, Qt::LeftButton, {}, at(20));
        QVERIFY(canvas.isStroking());
        s.deselectLayers();
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, at(20));
        QVERIFY(!canvas.isStroking());
        QVERIFY(s.doc().layer(empty).pixels.pixel(20, 20).a > 0);
        // Le pot sans lissage et les traits en attente de Retirer peuvent viser une couche alpha seule.
        QVERIFY(s.newChannel(QStringLiteral("Alpha")));
        QVERIFY(!s.doc().hasActive() && s.alphaTarget() >= 0);
        QVERIFY(s.bucketFill({20, 20}, {255, 255, 255, 255}, 10, true, false, true, {}));
        tools.tool = Tool::Remove;
        tools.remove.afterEach = false;
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, at(20));
        QCOMPARE(canvas.removeWaiting(), 1);
        QVERIFY(canvas.cancelRemove());
        const auto alpha = s.paintTarget()->pixels;
        s.previewAdjustment(invert);
        QVERIFY(s.previewing());
        s.selectChannel(-1, false);
        QVERIFY(!s.previewing() && !s.paintTarget());
        QVERIFY(s.doc().channels[0].plane.pixels.sameTiles(alpha));
    }

    // Un autre mode de couleur remplace les couches : la composite redevient la cible et tout se montre ; Annuler rend la vue
    // d'avant et Rétablir revient à la composite (PhotoCraft #29067)
    void modeChangeChannels()
    {
        QSettings().setValue(QStringLiteral("color/skipDiscard"), true);
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("color/skipDiscard")); });
        { // Niveaux de gris ne garde que la couche active, après une question (PhotoCraft #29064)
            MainWindow w;
            Session* s = w.newDocument(40, 20, true)->session();
            QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
            for (const bool alpha : {false, true})
                for (const bool agree : {false, true}) {
                    s->selectChannel(alpha ? img::alphaBase(s->doc()) : 1, false);
                    QString asked;
                    QTimer::singleShot(60, &w, [&] {
                        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                        QVERIFY(box);
                        asked = box->objectName();
                        if (!agree) return box->reject();
                        for (QAbstractButton* b : box->buttons())
                            if (box->buttonRole(b) == QMessageBox::AcceptRole) return b->click();
                    });
                    w.command(QStringLiteral("image.mode.grayscale"))->trigger();
                    QCOMPARE(asked, QStringLiteral("grayDiscardChannels"));
                    QCOMPARE(s->doc().color.format.mode, agree ? img::ColorMode::Grayscale : img::ColorMode::Rgb);
                    if (!agree) {
                        QCOMPARE(s->alphaTarget(), alpha ? 0 : -1);
                        continue;
                    }
                    QVERIFY(s->doc().channels.empty() && s->alphaTarget() < 0);
                    s->undo();
                    QVERIFY(s->doc().channels.size() == 1 && s->alphaTarget() < 0 && s->allColorsTargeted()); // le composite est actif
                }
        }
        for (const char* mode : {"image.mode.cmyk", "image.mode.lab"}) {
            MainWindow w;
            Session* s = w.newDocument(40, 20, true)->session();
            QVERIFY(s->newChannel(QStringLiteral("Alpha 1")));
            const auto shown = [&] { return img::colorsShown(s->doc()); };
            const auto whole = [&] { return s->alphaTarget() < 0 && s->allColorsTargeted() && shown() == img::alphaBase(s->doc()); };
            for (const int channel : {0, 1, 2}) {
                s->selectChannel(channel, false);
                w.command(QLatin1String(mode))->trigger();
                QVERIFY(s->doc().color.format.mode != img::ColorMode::Rgb);
                QVERIFY(whole());
                s->undo();
                QCOMPARE(int(s->colorTarget()), 1 << channel);
                QVERIFY(shown() == 1 && s->doc().colorShown[size_t(channel)]);
                s->selectChannel(2 - channel, false);
                s->redo();
                QVERIFY(whole());
                s->undo();
            }
            // Une couche alpha seule sur le canevas le reste, sans l'encre noire en plus
            s->selectChannel(img::alphaBase(s->doc()), false);
            w.command(QLatin1String(mode))->trigger();
            QCOMPARE(s->alphaTarget(), 0);
            QVERIFY(shown() == 0 && s->doc().channels[0].visible);
            s->undo();
            QVERIFY(s->alphaTarget() == 0 && shown() == 0);
        }
        // Le même mode garde ses couches, et la cible
        MainWindow w;
        Session* s = w.newDocument(40, 20, true)->session();
        s->selectChannel(1, false);
        w.command(QStringLiteral("image.mode.bits16"))->trigger();
        QCOMPARE(int(s->colorTarget()), 2);
        QCOMPARE(img::colorsShown(s->doc()), 1);
        QVERIFY(s->doc().layer(0).pixelAt(5, 5) == (img::Rgba8{255, 255, 255, 255}));
    }

    void paintColorChannelPreview()
    {
        for (auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* canvas = w.newDocument(100, 60, true);
            QTRY_VERIFY(canvas->width() > 50);
            auto* s = canvas->session();
            if (depth != img::SampleType::U8)
                w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            w.setTool(Tool::Brush);
            w.tools().foreground = Qt::black;
            w.tools().brush.size = 18;
            w.tools().brush.hardness = 1;
            w.tools().brush.smoothing.amount = 0;
            const auto at = [&](int x, int y) { return canvas->fromDoc(QPointF(x, y)).toPoint(); };
            const auto seen = [&](int x) { return canvasView(canvas).pixelColor(at(x, 32) * canvas->devicePixelRatioF()); };
            for (bool two : {false, true}) {
                s->selectChannel(0, false);
                if (two) s->selectChannel(2, true);
                s->setChannelVisible(-1, true); // afficher le composite sans modifier les cibles
                QCOMPARE(s->colorTarget(), two ? 5 : 1);
                const int before = s->history().index();
                QCOMPARE(seen(40), QColor(Qt::white));
                QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 30));
                const auto pressed = seen(40);
                // Le pinceau interpole l'arc entre deux positions une fois la suivante connue.
                for (int x : {60, 80}) {
                    const QPointF end = at(x, 30);
                    QMouseEvent move(QEvent::MouseMove, end, canvas->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, {});
                    QApplication::sendEvent(canvas, &move);
                }
                const auto moved = seen(55);
                const int during = s->history().index();
                QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(80, 30));
                const auto expected = two ? QColor(Qt::green) : QColor(Qt::cyan);
                QCOMPARE(seen(40), expected);
                QCOMPARE(seen(55), expected);
                QCOMPARE(pressed, expected);
                QCOMPARE(moved, expected);
                QCOMPARE(during, before);
                QCOMPARE(s->history().index(), before + 1);
                s->undo();
                QCOMPARE(seen(40), QColor(Qt::white));
            }
        }
    }

    void eraserMaskSafety()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        const auto check = [&](bool magic, bool background, bool replace) {
            for (auto tool : {Tool::MagicEraser, Tool::BackgroundEraser, Tool::ColorReplacement}) {
                w.setTool(tool);
                const int before = s->history().index();
                const auto gray = [&] {
                    if (s->alphaTarget() >= 0) return s->doc().channels.at(static_cast<size_t>(s->alphaTarget())).plane.value(50, 30);
                    return s->doc().activeLayer()->mask->value(50, 30);
                };
                const auto image = s->doc().layer(1).pixelAt(50, 30);
                const bool blocked = tool == Tool::MagicEraser ? magic : tool == Tool::BackgroundEraser ? background : replace;
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, blocked);
                const auto pixel = gray();
                w.tools().background = pixel > 127 ? Qt::black : Qt::white;
                QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({50, 30}).toPoint());
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
                QCOMPARE(gray(), pixel);
                QCOMPARE(s->history().index(), before);
                QCOMPARE(s->doc().layer(1).pixelAt(50, 30), image);
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, blocked);
            }
            w.setTool(Tool::Brush);
            QVERIFY(canvas->cursor().shape() != Qt::ForbiddenCursor);
        };
        s->addLayer();
        s->doc().layer(1).pixels.fillRect(s->doc().bounds(), {42, 168, 71, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(!s->magicEraser({50, 30}, 32, true, true, false, 100, {0, 0, 0, 255}));
        check(true, true, true);
        s->setMaskEnabled(false);
        check(true, true, false);
        s->setMaskEnabled(true);
        s->setEditingMask(false);
        w.setTool(Tool::MagicEraser);
        QVERIFY(canvas->cursor().shape() != Qt::ForbiddenCursor);
        s->setEditingMask(true);
        QCOMPARE(canvas->cursor().shape(), Qt::ForbiddenCursor);
        s->setEditingMask(false);
        QVERIFY(canvas->cursor().shape() != Qt::ForbiddenCursor);
        QVERIFY(s->newChannel(QStringLiteral("Alpha")));
        check(true, true, true);
        s->selectChannel(-1, false);
        s->toggleQuickMask();
        check(true, true, true);
        s->toggleQuickMask();
        s->newGroup(QStringLiteral("Dossier"));
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        check(false, true, false);
        s->newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        QVERIFY(s->editingMask());
        check(true, true, true);
        s->newFillLayer(img::FillContent{}, QStringLiteral("Couleur"), QStringLiteral("Couleur"));
        s->setEditingMask(true);
        QVERIFY(s->editingMask());
        check(true, true, true);
    }

    void eraserChannelCursors()
    {
        for (auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* canvas = w.newDocument(100, 60, true);
            auto* s = canvas->session();
            if (depth != img::SampleType::U8)
                w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            const auto check = [&](bool magic, bool background, bool replace) {
                w.setTool(Tool::MagicEraser);
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, magic);
                w.setTool(Tool::BackgroundEraser);
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, background);
                w.setTool(Tool::ColorReplacement);
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, replace);
            };
            const bool rgb8 = depth == img::SampleType::U8;
            check(false, depth == img::SampleType::F32, false);
            s->selectChannel(0, false);
            check(false, false, true);
            s->selectChannel(2, true);
            check(false, false, false);
            s->selectChannel(-1, false);
            QVERIFY(s->newChannel(QStringLiteral("Alpha")));
            check(rgb8, rgb8, true);
            s->selectChannel(-1, false);
            s->toggleQuickMask();
            check(rgb8, rgb8, true);
            s->toggleQuickMask();
            s->addLayer();
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            check(rgb8, true, true);
            s->newAdjustmentLayer(img::Adjustment{}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
            check(rgb8, rgb8, true);
            s->newFillLayer(img::FillContent{}, QStringLiteral("Couleur"), QStringLiteral("Couleur"));
            s->setEditingMask(true);
            check(rgb8, true, rgb8);
        }
    }

    void historyBrushMaskSource()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        auto* s = canvas->session();
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 10;
        w.tools().historyBrush.hardness = 1;
        for (bool group : {false, true}) {
            if (group) s->newGroup(QStringLiteral("Dossier"));
            QVERIFY(s->addMask(Session::MaskKind::RevealAll));
            QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, !group);
            QVERIFY(s->setHistorySource(s->history().index()));
            QVERIFY(canvas->cursor().shape() != Qt::ForbiddenCursor);
            QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Noir")));
            const int before = s->history().index();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({50, 30}).toPoint());
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(s->doc().activeLayer()->mask->value(50, 30), 255);
            QCOMPARE(s->doc().activeLayer()->mask->value(10, 30), 0);
            QVERIFY(s->setHistorySourceSnapshot(0));
            QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, !group);
        }
    }

    void historyBrushChannels()
    {
        for (auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            w.resize(1200, 800);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* canvas = w.newDocument(100, 60, true);
            QTRY_VERIFY(canvas->width() > 50);
            auto* s = canvas->session();
            auto& d = s->doc();
            if (depth != img::SampleType::U8)
                w.command(depth == img::SampleType::U16 ? QStringLiteral("image.mode.bits16") : QStringLiteral("image.mode.bits32"))->trigger();
            QVERIFY(s->setHistorySource(s->history().index()));
            w.setTool(Tool::HistoryBrush);
            w.tools().historyBrush.size = 10;
            w.tools().historyBrush.hardness = 1;
            const auto click = [&] { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({50, 30}).toPoint()); };
            const auto at = [&](int x) {
                float v;
                img::readMaskRow(d.channels.at(static_cast<size_t>(s->alphaTarget())).plane, x, 30, 1, &v);
                return v;
            };
            const auto checkCursor = [&](bool missing) {
                QCOMPARE(canvas->cursor().shape() == Qt::ForbiddenCursor, missing && depth == img::SampleType::U8);
            };
            QVERIFY(s->newChannel(QStringLiteral("Première")));
            checkCursor(true);
            const int empty = s->history().index();
            click();
            QCOMPARE(s->history().index(), empty);
            QVERIFY(s->setHistorySource(empty));
            checkCursor(false);
            QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Blanc")));
            const int before = s->history().index();
            click();
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(at(50), 0.f);
            QCOMPARE(at(10), 1.f);
            s->undo();
            QCOMPARE(at(50), 1.f);
            s->redo();
            QCOMPARE(at(50), 0.f);
            // La position dans la liste de la source compte, même après un changement de nom ou d'ordre.
            QVERIFY(s->newChannel(QStringLiteral("Deuxième")));
            checkCursor(true);
            QVERIFY(s->moveChannel(1, 0));
            s->selectChannel(3, false);
            checkCursor(false);
            QVERIFY(s->fill({255, 255, 255, 255}, {}, QStringLiteral("Blanc")));
            click();
            QCOMPARE(at(50), 0.f);
            QCOMPARE(at(10), 1.f);
            s->selectChannel(4, false);
            checkCursor(true);
            s->selectChannel(-1, false);
            s->toggleQuickMask();
            checkCursor(true);
            QVERIFY(s->setHistorySource(s->history().index()));
            checkCursor(false);
            // La couche Masque a sa propre source, même si on intercale une couche alpha devant elle.
            QVERIFY(s->newChannel(QStringLiteral("Troisième")));
            checkCursor(true);
            s->selectChannel(6, false);
            checkCursor(false);
            QVERIFY(s->fill({0, 0, 0, 255}, {}, QStringLiteral("Noir")));
            click();
            QCOMPARE(at(50), 1.f);
            QCOMPARE(at(10), 0.f);
            QCOMPARE(d.channels[2].plane.value(50, 30), 0);
            QCOMPARE(d.activeLayer()->pixelAt(50, 30), (img::Rgba8{255, 255, 255, 255}));
        }
    }

    void historyBrushIndexed()
    {
        const Preferences saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        Preferences prefs = saved;
        prefs.quickFormat = 0;
        prefs.quickSmaller = true;
        prefs.save();
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 60}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        o.forced = img::ForcedColors::None;
        QVERIFY(img::convertToIndexed(d, o, "Index", "Fond"));
        QCOMPARE(d.color.table->colors.size(), size_t(2));
        s->commit(QStringLiteral("Couleurs indexées"));
        QVERIFY(s->setHistorySource(s->history().index()));
        const int black = d.color.indices->at(20, 30), white = d.color.indices->at(70, 30);
        QVERIFY(black != white);
        // Tout en rouge, puis RVB et une nouvelle table d'une seule entrée : l'arrière-plan n'est plus le même calque
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {255, 0, 0, 255});
        QVERIFY(img::convertMode(d, img::ColorMode::Rgb, false, "Fond"));
        QVERIFY(img::convertToIndexed(d, o, "Index", "Fond"));
        QCOMPARE(d.color.table->colors.size(), size_t(1));
        s->commit(QStringLiteral("Couleurs indexées"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 10;
        w.tools().historyBrush.hardness = 0; // au seuil : un disque net malgré tout
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70, 30));
        const double first = black == 0 ? 20 : 70, past = 90 - first;
        QVERIFY(d.layer(0).pixels.pixel(int(first), 30) == (img::Rgba8{255, 0, 0, 255})); // l'entrée 0 de la nouvelle table
        QVERIFY(d.layer(0).pixels.pixel(int(past), 30) == (img::Rgba8{0, 0, 0, 255}));    // l'entrée 1 est au-delà
        QCOMPARE(int(d.color.indices->at(int(past), 30)), 1);
        // La table agrandie montre l'entrée d'origine ; annuler et rétablir rendent les entrées de chaque état
        s->undo();
        QCOMPARE(int(d.color.indices->at(70, 30)), 0);
        s->redo();
        QVERIFY(img::setColorTable(d, {{{255, 0, 0}, {0, 255, 0}}, -1}));
        QVERIFY(d.layer(0).pixels.pixel(int(past), 30) == (img::Rgba8{0, 255, 0, 255}));
        QVERIFY(d.layer(0).pixels.pixel(5, 5) == (img::Rgba8{255, 0, 0, 255}));
        // Sous 50 % d'opacité, rien ne change
        s->commit(QStringLiteral("Table des couleurs"));
        w.tools().historyBrush.opacity = 0.4f;
        const img::Rgba8 was = d.layer(0).pixels.pixel(int(past), 12);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(past, 12));
        QVERIFY(d.layer(0).pixels.pixel(int(past), 12) == was);

        // Un flux réduit est ignoré, au clic comme dans un trait (PhotoCraft #27100)
        w.tools().historyBrush.opacity = 1;
        w.tools().historyBrush.flow = 0.1f;
        w.tools().historyBrush.smoothing.amount = 0;
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(past, 12));
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(d.layer(0).pixels.pixel(int(past), 12) != was);
        QCOMPARE(int(d.color.indices->at(int(past), 12)), 1);
        s->undo();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(past, 12));
        QTest::mouseMove(canvas, at(past + 6, 12));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(past + 6, 12));
        QCOMPARE(int(d.color.indices->at(int(past), 12)), 1);
        QCOMPARE(int(d.color.indices->at(int(past) + 6, 12)), 1);
        s->undo();

        // Deux entrées de la même couleur restent distinctes : panneau Informations, PNG et GIF
        QVERIFY(img::setColorTable(d, {{{255, 0, 0}, {255, 0, 0}}, -1}));
        s->commit(QStringLiteral("Table des couleurs"));
        QCOMPARE(img::entryAt(d, 5, 5), std::optional<int>(0));
        QCOMPARE(img::entryAt(d, int(past), 30), std::optional<int>(1));
        QCOMPARE(img::entryAt(d, -1, 5), std::nullopt);
        QTemporaryDir dir;
        for (const char* name : {"a.png", "a.gif"}) {
            const QString path = dir.filePath(QLatin1String(name));
            QString error;
            QFile file(path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(imageio::write(d, path.right(3), {}, error));
            file.close();
            QVERIFY2(error.isEmpty(), qPrintable(error));
            if (path.endsWith(QStringLiteral("gif"))) { // Qt rend un GIF en RVB
                QVERIFY(file.open(QIODevice::ReadOnly));
                const QByteArray bytes = file.readAll();
                int width = 0, height = 0, clear = 0;
                std::vector<uint8_t> entries;
                std::vector<img::Rgba8> palette;
                QVERIFY(img::decodeGif({bytes.begin(), bytes.end()}, width, height, entries, palette, clear));
                QCOMPARE(int(entries[size_t(5 * width + 5)]), 0);
                QCOMPARE(int(entries[size_t(30 * width) + size_t(past)]), 1);
                continue;
            }
            const QImage back(path);
            QCOMPARE(back.format(), QImage::Format_Indexed8);
            QCOMPARE(back.pixelIndex(5, 5), 0);
            QCOMPARE(back.pixelIndex(int(past), 30), 1);
        }
        // PNG-8 de l'exportation rapide, d'Exporter sous et de Compositions de calques vers fichiers : la même table et les mêmes entrées
        const auto kept = [&](const QImage& back, int scale) {
            QCOMPARE(back.colorCount(), 2); // deux entrées : un bit par pixel, que Qt rend en Format_Mono
            QCOMPARE(back.pixelIndex(5 * scale, 5 * scale), 0);
            QCOMPARE(back.pixelIndex(int(past) * scale, 30 * scale), scale == 1 ? 1 : 0); // agrandi, la couleur seule désigne l'entrée
            QCOMPARE(back.color(0), qRgb(255, 0, 0));
        };
        QVERIFY(w.quickExportPng(canvas, dir.filePath(QStringLiteral("rapide.png"))));
        kept(QImage(dir.filePath(QStringLiteral("rapide.png"))), 1);
        QString why;
        imageio::WriteOptions options;
        QVERIFY2(fileexport::write(d, s->render(), dir.filePath(QStringLiteral("compo.png")), QStringLiteral("png8"), options, {}, &why), qPrintable(why));
        kept(QImage(dir.filePath(QStringLiteral("compo.png"))), 1);
        {
            ExportAsDialog dlg(&w, s);
            auto* format = dlg.findChild<QComboBox*>(QStringLiteral("exportFormat"));
            format->setCurrentIndex(format->findData(QStringLiteral("png")));
            dlg.findChild<QCheckBox*>(QStringLiteral("exportSmaller"))->setChecked(true);
            QImage back;
            back.loadFromData(dlg.encoded(1));
            kept(back, 1);
            dlg.findChild<QCheckBox*>(QStringLiteral("exportSrgb"))->setChecked(false);
            back.loadFromData(dlg.encoded(2));
            kept(back, 2);
        }
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info);
        emit canvas->hoverChanged(std::nullopt);
        QVERIFY2(info->text().contains(QStringLiteral("Idx : –")), qPrintable(info->text()));
        emit canvas->hoverChanged(QPointF(past + 0.5, 30.5));
        QVERIFY2(info->text().contains(QStringLiteral("Idx : 1")), qPrintable(info->text()));
        emit canvas->hoverChanged(QPointF(5.5, 5.5));
        QVERIFY(info->text().contains(QStringLiteral("Idx : 0")));
    }

    void historyBrush()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, true); // arrière-plan blanc : l'instantané d'ouverture
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {0, 0, 255, 255});
        s->notifyPixels(QRect(0, 0, 100, 60));
        s->commit(QStringLiteral("Pinceau"));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 10;
        w.tools().historyBrush.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Forme d'historique"));
        QVERIFY(d.layer(0).pixels.pixel(50, 30) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(d.layer(0).pixels.pixel(10, 30) == (img::Rgba8{0, 0, 255, 255}));
        // Un calque ajouté depuis n'existe pas dans l'instantané, qui n'a qu'un calque : il est peint avec lui (PhotoCraft #12620)
        s->addLayer();
        const int states = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().count(), states + 1);
        QVERIFY(d.layer(1).pixels.pixel(20, 30) == (img::Rgba8{255, 255, 255, 255}) && d.layer(1).pixels.pixel(60, 30).a == 0);
        s->undo();
        s->undo();
        // Une source de deux calques n'a rien pour un calque plus récent : refusé
        s->addLayer();
        QVERIFY(s->setHistorySource(s->history().index())); // cet état a deux calques
        s->addLayer();
        const int states2 = s->history().count();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().count(), states2);
        s->undo();
        s->undo();
        QVERIFY(s->setHistorySourceSnapshot(0));
        // Gomme avec « Effacer de l'historique »
        w.setTool(Tool::Eraser);
        w.tools().eraser.size = 10;
        w.tools().eraser.hardness = 1;
        w.tools().eraseToHistory = true;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(20, 30));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Gomme"));
        QVERIFY(d.layer(0).pixels.pixel(20, 30) == (img::Rgba8{255, 255, 255, 255}));
        {
            // Sur un calque qu'une source de deux calques ou plus n'a pas, la case est grisée et garde sa coche ; un trait
            // efface, Alt reçoit l'alerte (PhotoCraft #17692). Une source d'un seul calque la laisse (#12620)
            QCheckBox* box = nullptr;
            for (QCheckBox* c : w.findChildren<QCheckBox*>())
                if (c->text() == QStringLiteral("Effacer de l'historique")) box = c;
            QVERIFY(box);
            s->addLayer();
            QCoreApplication::processEvents();
            QVERIFY(box->isEnabled()); // l'instantané d'ouverture n'a qu'un calque
            s->undo();
            QVERIFY(s->setHistorySource(s->history().index())); // l'arrière-plan seul : un calque
            s->addLayer();
            QVERIFY(s->setHistorySource(s->history().index())); // l'arrière-plan et le calque 1
            s->addLayer();
            d.layer(1).pixels.fillRect({0, 0, 100, 60}, {255, 0, 0, 255});
            d.layer(2).pixels.fillRect({0, 0, 100, 60}, {255, 0, 0, 255});
            s->notifyPixels(QRect(0, 0, 100, 60));
            s->commit(QStringLiteral("Pinceau"));
            QCoreApplication::processEvents();
            QVERIFY(!box->isEnabled());
            QVERIFY(w.tools().eraseToHistory); // la coche reste
            QSignalSpy said(canvas, &CanvasWidget::refused); // une alerte (PhotoCraft #28514)
            int states = s->history().count();
            w.tools().eraseToHistory = false;
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(70, 30));
            QCOMPARE(s->history().count(), states);
            QCOMPARE(said.count(), 1);
            w.tools().eraseToHistory = true;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(70, 30));
            QCOMPARE(d.layer(2).pixels.pixel(70, 30).a, uint8_t(0));
            s->undo();
            s->undo();
            s->undo();
            s->undo();
            QVERIFY(s->setHistorySourceSnapshot(0));
            QCoreApplication::processEvents();
            QVERIFY(box->isEnabled());
        }
        // Aérographe, pointeur immobile : l'état revient de plus en plus, et la pointe lissée rattrape le pointeur sous
        // « Rattrapage du trait » seulement (PhotoCraft #17807 et 6075d9d2a7) ; sans aérographe, rien
        const auto held = [&](Tool tool, bool air, bool catchUp) {
            d.layer(0).pixels.fillRect({0, 0, 100, 60}, {0, 0, 255, 255});
            s->notifyPixels(QRect(0, 0, 100, 60));
            w.setTool(tool);
            img::BrushSettings& b = w.tools().activeBrush();
            b.size = 20;
            b.hardness = 1;
            b.flow = 0.1f;
            b.buildUp = air;
            b.smoothing.enabled = true;
            b.smoothing.amount = 0.5f;
            b.smoothing.catchUp = catchUp;
            b.smoothing.pulledString = false;
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(10, 30));
            QTest::mouseMove(canvas, at(50, 30));
            const int before = d.layer(0).pixels.pixel(50, 30).r;
            QTest::qWait(1200);
            const int first = d.layer(0).pixels.pixel(50, 30).r;
            QTest::qWait(500);
            const int second = d.layer(0).pixels.pixel(50, 30).r;
            b.smoothing.catchUpOnEnd = false;
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(50, 30));
            return std::array<int, 3>{before, first, second};
        };
        for (const Tool tool : {Tool::HistoryBrush, Tool::Eraser}) {
            const auto r = held(tool, true, true);
            QCOMPARE(r[0], 0);
            QVERIFY2(r[1] > 0 && r[2] > r[1], qPrintable(QStringLiteral("%1 %2").arg(r[1]).arg(r[2])));
            QCOMPARE(held(tool, true, false)[2], 0);
        }
        w.tools().eraseToHistory = false;
    }

    // Lissage : la corde vers le pointeur est cachée au départ, une préférence la montre dans sa couleur ; le pinceau est en
    // retard dans les deux cas. En Corde tendue, le cercle se voit toujours (PhotoCraft #16828 et #21276)
    // Un seul pointeur pour la pointe : l'anneau, donné au système, qui le déplace sans attendre l'image suivante
    // Pendant un trait, les touches de commande ne font rien (PhotoCraft #31184) ; la main reste ouverte (#27168)
    void commandKeysDuringStroke()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->setFocus();
        const QPoint mid = canvas->fromDoc({200, 100}).toPoint();
        w.setTool(Tool::Brush);
        QTest::mousePress(canvas, Qt::LeftButton, {}, mid);
        QVERIFY(canvas->isStroking());
        QTest::keyClick(canvas, Qt::Key_V);
        QCOMPARE(w.tools().tool, Tool::Brush);
        QTest::keyClick(canvas, Qt::Key_N, Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(canvas->session()->doc().layerCount(), 1);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, mid);
        QVERIFY(!canvas->isStroking());
        QTest::keyClick(canvas, Qt::Key_V);
        QCOMPARE(w.tools().tool, Tool::Move);
        w.setTool(Tool::Hand);
        QTest::mousePress(canvas, Qt::LeftButton, {}, mid);
        QTest::mouseMove(canvas, mid + QPoint(9, 4));
        QCOMPARE(canvas->cursor().shape(), Qt::OpenHandCursor);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, mid + QPoint(9, 4));
        // Masque d'après la transparence : grisé quand les pixels ou la transparence sont verrouillés, sauf l'arrière-plan (#30514)
        Session* s = canvas->session();
        QAction* mask = w.command(QStringLiteral("layer.layerMask.fromTransparency"));
        s->addLayer(); // la commande ouvre une boîte
        for (const auto& [lock, on] : {std::pair{0u, true}, {unsigned(img::LockPixels), false}, {unsigned(img::LockTransparency), false}, {unsigned(img::LockPosition), true}}) {
            s->setLayerLocks(s->doc().active(), static_cast<uint8_t>(lock));
            QApplication::processEvents();
            QCOMPARE(mask->isEnabled(), on);
        }
        // Le vide de la barre d'onglets : sans les lignes d'un seul onglet (#27776)
        const auto rows = w.emptyTabBarItems();
        QCOMPARE(rows.size(), w.tabContextItems().size() - 2);
        QVERIFY(std::ranges::none_of(rows, [](const auto& r) { return r.id == QLatin1String("window.arrange.floatInWindow"); }));
    }

    // L'anneau s'allonge du côté où penche le stylet, dès le survol ; une souris le rend rond (PhotoCraft #28480)
    void brushRingFollowsThePenLean()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        const QPointF mid = canvas->fromDoc({200, 100}).toPoint();
        static const QPointingDevice stylus(QStringLiteral("stylet"), 4242, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                                            QInputDevice::Capability::Position | QInputDevice::Capability::XTilt | QInputDevice::Capability::YTilt, 1, 3);
        const auto mouse = [&](const QPointingDevice* device) {
            QMouseEvent e(QEvent::MouseMove, mid, canvas->mapToGlobal(mid), Qt::NoButton, Qt::NoButton, Qt::NoModifier, device);
            QCoreApplication::sendEvent(canvas, &e);
        };
        const auto hover = [&](float tiltX, float tiltY) { // Qt fait suivre le survol refusé par la souris équivalente
            QTabletEvent e(QEvent::TabletMove, &stylus, mid, canvas->mapToGlobal(mid), 0, tiltX, tiltY, 0, 0, 0, Qt::NoModifier, Qt::NoButton, Qt::NoButton);
            QCoreApplication::sendEvent(canvas, &e);
            mouse(&stylus);
        };
        const auto drawn = [&] { // largeur et hauteur de ce que montre le pointeur
            const QImage image = canvas->brushPointer().toImage().convertToFormat(QImage::Format_ARGB32);
            QRect box;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (qAlpha(image.pixel(x, y)) > 60) box |= QRect(x, y, 1, 1);
            return QSizeF(box.size()) / image.devicePixelRatio();
        };
        QEnterEvent enter(mid, mid, canvas->mapToGlobal(mid));
        QCoreApplication::sendEvent(canvas, &enter);
        for (const Tool tool : {Tool::Brush, Tool::Pencil}) {
            w.setTool(tool);
            img::BrushSettings& b = w.tools().activeBrush();
            b.size = static_cast<float>(80 / canvas->zoom());
            b.hardness = 1;
            b.shapeDynamics.enabled = b.shapeDynamics.brushProjection = true;
            hover(45, 0);
            QVERIFY2(std::abs(drawn().width() / drawn().height() - 1.25) < 0.06, qPrintable(QStringLiteral("%1 x %2").arg(drawn().width()).arg(drawn().height())));
            hover(0, 45);
            QVERIFY(std::abs(drawn().height() / drawn().width() - 1.25) < 0.06);
            const QSizeF leaning = drawn();
            mouse(QPointingDevice::primaryPointingDevice());
            QVERIFY(drawn() != leaning && std::abs(drawn().width() - drawn().height()) <= 1);
        }
    }

    void brushPointerFollowsTheMouse()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        const QPoint mid = canvas->fromDoc({200, 100}).toPoint();
        const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButtons held) {
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &e);
        };
        QEnterEvent enter(mid, mid, canvas->mapToGlobal(mid));
        QCoreApplication::sendEvent(canvas, &enter);
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser}) {
            w.setTool(tool);
            w.tools().activeBrush().size = static_cast<float>(40 / canvas->zoom());
            send(QEvent::MouseMove, mid, Qt::NoButton);
            const auto center = [&] {
                QPoint at;
                return canvas->brushPointer(&at).isNull() ? QPoint(-1, -1) : at + canvas->cursor().hotSpot();
            };
            QCOMPARE(center(), mid);
            QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor); // pas de croix
            // Et rien dans la vue elle-même
            const QImage shown = canvas->grab().toImage();
            w.setTool(Tool::Hand);
            if (tool == Tool::Pencil) QVERIFY(shown != canvas->grab().toImage()); // sauf les pixels que remplirait le Crayon (#27044)
            else QCOMPARE(shown, canvas->grab().toImage());
            w.setTool(tool);
            send(QEvent::MouseButtonPress, mid, Qt::LeftButton);
            send(QEvent::MouseMove, mid + QPoint(30, 0), Qt::LeftButton);
            QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
            QCOMPARE(center(), mid + QPoint(30, 0));
            send(QEvent::MouseButtonRelease, mid + QPoint(30, 0), Qt::NoButton);
            canvas->session()->undo();
        }
        // Trop grand pour un curseur : peint dans la vue, sans curseur du système
        w.setTool(Tool::Brush);
        w.tools().activeBrush().size = static_cast<float>(400 / canvas->zoom());
        send(QEvent::MouseMove, mid + QPoint(1, 0), Qt::NoButton);
        QCOMPARE(canvas->cursor().shape(), Qt::BlankCursor);
        QVERIFY(canvas->brushPointer().isNull());
        // Un autre outil retrouve son curseur
        w.setTool(Tool::RectMarquee);
        QCOMPARE(canvas->cursor().shape(), Qt::CrossCursor);
    }

    // Le Crayon entoure dans la vue les pixels qu'un clic remplit ; son pointeur n'est qu'une croix (PhotoCraft #27044)
    void pencilOutlinesFilledPixels()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 30, true);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomTo(16, QPointF(canvas->width() / 2.0, canvas->height() / 2.0));
        canvas->centerOn({20, 15});
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}); };
        const auto move = [&](QPointF p) {
            QMouseEvent e(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &e);
        };
        w.setTool(Tool::Hand);
        const QPointF start = at(20.5, 15.5);
        QEnterEvent enter(start, start, canvas->mapToGlobal(start));
        QCoreApplication::sendEvent(canvas, &enter);
        const QImage bare = canvas->grab().toImage();
        const qreal ratio = bare.devicePixelRatio();
        // Un côté de pixel est marqué quand la vue y diffère de l'image nue
        const auto marked = [&](const QImage& im, double x, double y) {
            const QPoint c = (at(x, y) * ratio).toPoint();
            return im.pixel(c) != bare.pixel(c);
        };
        for (const bool eraser : {false, true}) {
            w.setTool(eraser ? Tool::Eraser : Tool::Pencil);
            w.tools().eraserMode = EraserMode::Pencil;
            img::BrushSettings& b = eraser ? w.tools().eraser : w.tools().pencil;
            b = img::BrushSettings{};
            b.size = 5; // un disque : les quatre coins de son carré restent vides
            move(at(20.2, 15.8));
            QImage shown = canvas->grab().toImage();
            QVERIFY(marked(shown, 20.5, 13) && marked(shown, 18, 15.5) && marked(shown, 23, 15.5) && marked(shown, 20.5, 18));
            QVERIFY(marked(shown, 18.5, 14) && marked(shown, 19, 13.5) && !marked(shown, 18.5, 13));
            // Dans le même pixel, le contour ne bouge pas ; au suivant, il avance d'un pixel entier
            move(at(20.9, 15.1));
            QCOMPARE(canvas->grab().toImage(), shown);
            move(at(21.1, 15.1));
            shown = canvas->grab().toImage();
            QVERIFY(marked(shown, 24, 15.5) && marked(shown, 19, 15.5) && !marked(shown, 18, 15.5));
            // Le pointeur : une croix, à sa place exacte
            QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
            QVERIFY(canvas->cursor().pixmap().width() <= 24 * ratio);
            QPoint corner;
            QVERIFY(!canvas->brushPointer(&corner).isNull());
        }
        // Un autre curseur, ou la sortie de la vue, retire le contour
        w.setTool(Tool::Brush);
        move(at(20.2, 15.8));
        w.setTool(Tool::Hand);
        QCOMPARE(canvas->grab().toImage(), bare);
        w.setTool(Tool::Pencil);
        move(at(20.2, 15.8));
        QVERIFY(canvas->grab().toImage() != bare);
        ViewExtras e = canvas->extras();
        e.prefs.paintingCursor = static_cast<int>(img::PaintingCursor::Precise);
        canvas->setExtras(e);
        move(at(20.2, 15.8));
        QCOMPARE(canvas->grab().toImage(), bare);
    }

    // Préférences › Curseurs : ce que montre le pointeur des outils de peinture et des autres outils, Verr. maj comprise
    // (PhotoCraft, brush_cursor.rs, cursor_policy.rs et le dessin de craft-libs)
    void paintingCursors()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        const QPoint mid = canvas->fromDoc({200, 100}).toPoint();
        const auto send = [&](QEvent::Type type, QPointF at, Qt::MouseButtons held, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton, held, mods);
            QCoreApplication::sendEvent(canvas, &e);
        };
        QEnterEvent enter(mid, mid, canvas->mapToGlobal(mid));
        QCoreApplication::sendEvent(canvas, &enter);
        const auto prefs = [&](const std::function<void(Preferences&)>& change) {
            ViewExtras e = canvas->extras();
            change(e.prefs);
            canvas->setExtras(e);
            send(QEvent::MouseMove, mid, Qt::NoButton);
        };
        const auto cursor = [&](int painting) { prefs([painting](Preferences& p) { p.paintingCursor = painting; }); };
        using B = img::BrushPointer;
        const double zoom = canvas->zoom();
        const qreal ratio = canvas->devicePixelRatioF();
        // Image du curseur du système, son point actif, et la largeur de ce qui s'y voit sur la ligne du point actif
        const auto image = [&] { return canvas->cursor().pixmap().toImage().convertToFormat(QImage::Format_ARGB32); };
        const auto spot = [&] { return canvas->cursor().hotSpot() * ratio; };
        const auto alphaAt = [&](int dx, int dy = 0) {
            const QImage im = image();
            const QPoint at = spot() + QPoint(dx, dy) * ratio;
            return im.rect().contains(at) ? qAlpha(im.pixel(at)) : -1;
        };
        const auto width = [&](int least) {
            const QImage im = image();
            const int y = spot().y();
            int x0 = im.width(), x1 = -1;
            for (int x = 0; x < im.width(); ++x)
                if (qAlpha(im.pixel(x, y)) >= least) x0 = std::min(x0, x), x1 = std::max(x1, x);
            return x1 < x0 ? 0.0 : (x1 - x0 + 1) / ratio;
        };
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        const auto shot = [&](const char* name) {
            if (shots.isEmpty()) return;
            // Agrandi quatre fois sur gris moyen : le noir, le blanc et les halos se voient
            const QImage im = image();
            QImage out(im.size() * 4, QImage::Format_RGB32);
            out.fill(QColor(128, 128, 128));
            QPainter p(&out);
            p.drawImage(out.rect(), im);
            p.end();
            out.save(shots + QStringLiteral("/curseur-%1.png").arg(QLatin1String(name)));
        };
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().activeBrush();
        b.size = static_cast<float>(40 / zoom);
        b.hardness = 0;
        send(QEvent::MouseMove, mid, Qt::NoButton);

        // Au départ : Pointe normale, contour Gras, sans croix
        QCOMPARE(canvas->extras().prefs.paintingCursor, 2);
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
        // Le trait est centré sur le rayon de la règle, élargi de (3 − halo) / 2 pour que le bord extérieur ne dépende pas
        // de l'épaisseur : le diamètre vu dépasse celui de la règle de 3 − halo + halo / 3
        const double rim = 3 - img::brushOutlineWidth(2) * 2 / 3;
        const double normal = width(100);
        QVERIFY2(std::abs(normal - 2 * img::brushRingRadius(b.size, 0, true) * zoom - rim) < 2, qPrintable(QString::number(normal)));
        QCOMPARE(alphaAt(0), 0);
        shot("pointe-normale");
        // Pointe pleine taille : presque tout le dégradé de la pointe douce, le bord nominal de la pointe nette
        cursor(3);
        QCOMPARE(canvas->brushPointerKind(), B::FullRing);
        const double full = width(100);
        QVERIFY2(std::abs(full - 2 * img::brushFullRingRadius(b.size, 0, true) * zoom - rim) < 2, qPrintable(QString::number(full)));
        QVERIFY(full > normal + 15);
        shot("pointe-pleine-taille");
        b.hardness = 1;
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QVERIFY(std::abs(width(100) - 40 - rim) < 2);
        // Contour de la pointe : de Fin à Très gras, le trait s'épaissit vers le dedans, le bord extérieur ne bouge pas
        cursor(2);
        std::array<int, 4> ink{};
        std::array<double, 4> outer{};
        for (int weight = 0; weight < 4; ++weight) {
            prefs([weight](Preferences& p) { p.brushTipOutline = weight; });
            const QImage im = image();
            for (int y = 0; y < im.height(); ++y)
                for (int x = 0; x < im.width(); ++x) ink[static_cast<size_t>(weight)] += qAlpha(im.pixel(x, y));
            outer[static_cast<size_t>(weight)] = width(20);
            shot(qPrintable(QStringLiteral("contour-%1").arg(weight)));
        }
        QVERIFY2(ink[0] < ink[1] && ink[1] < ink[2] && ink[2] < ink[3], qPrintable(QStringLiteral("%1 %2 %3 %4").arg(ink[0]).arg(ink[1]).arg(ink[2]).arg(ink[3])));
        for (int weight = 0; weight < 3; ++weight) QVERIFY2(std::abs(outer[static_cast<size_t>(weight)] - outer[3]) <= 1, qPrintable(QString::number(outer[static_cast<size_t>(weight)])));
        prefs([](Preferences& p) { p.brushTipOutline = 2; });
        // Afficher la croix dans la pointe : trois points de chaque côté du centre
        prefs([](Preferences& p) { p.showCrosshairInBrushTip = true; });
        QVERIFY(alphaAt(0) > 200 && alphaAt(2) > 200 && alphaAt(0, 2) > 200);
        QCOMPARE(alphaAt(6), 0);
        shot("croix-dans-la-pointe");
        // Au-delà de 256 points le curseur du système n'y suffit plus : la vue peint le même anneau et la même croix
        {
            const float size = b.size;
            b.size = static_cast<float>(400 / zoom);
            send(QEvent::MouseMove, mid, Qt::NoButton);
            QCOMPARE(canvas->cursor().shape(), Qt::BlankCursor);
            QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
            const QImage crossed = canvas->grab().toImage();
            prefs([](Preferences& p) { p.showCrosshairInBrushTip = false; });
            const QImage plain = canvas->grab().toImage();
            if (!shots.isEmpty()) crossed.save(shots + QStringLiteral("/curseur-grande-pointe.png"));
            const QPoint c = mid * ratio;
            QVERIFY(crossed.pixel(c) != plain.pixel(c) && crossed.pixel(c + QPoint(int(2 * ratio), 0)) != plain.pixel(c + QPoint(int(2 * ratio), 0)));
            QCOMPARE(crossed.pixel(c + QPoint(int(8 * ratio), 0)), plain.pixel(c + QPoint(int(8 * ratio), 0)));
            // L'anneau : à 200 points du centre, à l'épaisseur près
            cursor(0);
            const QImage bare = canvas->grab().toImage(); // Standard : la vue ne peint rien
            cursor(2);
            int ring = 0;
            for (int x = int(190 * ratio); x <= int(210 * ratio); ++x) ring += plain.pixel(c + QPoint(x, 0)) != bare.pixel(c + QPoint(x, 0));
            QVERIFY2(ring >= 1 && ring <= int(6 * ratio), qPrintable(QString::number(ring)));
            QCOMPARE(plain.pixel(c + QPoint(int(150 * ratio), 0)), bare.pixel(c + QPoint(int(150 * ratio), 0)));
            b.size = size;
            b.hardness = 1;
            send(QEvent::MouseMove, mid, Qt::NoButton);
        }
        QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
        QCOMPARE(alphaAt(0), 0);
        // La Gomme d'arrière-plan la montre toujours ; le Tampon de duplication, avec Alt, montre sa cible à la place
        w.setTool(Tool::BackgroundEraser);
        w.tools().activeBrush().size = static_cast<float>(40 / zoom);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QVERIFY(alphaAt(0) > 200);
        w.setTool(Tool::CloneStamp);
        w.tools().activeBrush().size = static_cast<float>(40 / zoom);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QCOMPARE(alphaAt(0), 0);
        const int ringSide = image().width();
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        QVERIFY2(image().width() < ringSide && alphaAt(0) > 200 && alphaAt(5) > 200, qPrintable(QString::number(image().width())));
        shot("cible-de-prelevement");
        QTest::keyRelease(canvas, Qt::Key_Alt, Qt::NoModifier);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QCOMPARE(image().width(), ringSide);

        // Standard : l'icône de l'outil, noire sur halo blanc, le point actif en son centre
        w.setTool(Tool::Brush);
        cursor(0);
        QCOMPARE(canvas->brushPointerKind(), B::Icon);
        QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
        QCOMPARE(canvas->cursor().hotSpot(), QPoint(13, 13));
        const QImage brushIcon = image();
        int black = 0, white = 0;
        for (int y = 0; y < brushIcon.height(); ++y)
            for (int x = 0; x < brushIcon.width(); ++x) {
                const QColor c = brushIcon.pixelColor(x, y);
                if (c.alpha() > 200 && c.lightness() < 40) ++black;
                if (c.alpha() > 200 && c.lightness() > 215) ++white;
            }
        QVERIFY2(black > 30 && white > black, qPrintable(QStringLiteral("%1 %2").arg(black).arg(white)));
        shot("standard");
        w.setTool(Tool::Eraser);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QCOMPARE(canvas->brushPointerKind(), B::Icon);
        QVERIFY(image() != brushIcon); // l'icône de la Gomme
        // Précis : un point sur le pixel visé, un vide, puis quatre bras de 3,5 à 8,5 points, noirs sur halo blanc
        w.setTool(Tool::Brush);
        cursor(1);
        QCOMPARE(canvas->brushPointerKind(), B::Precise);
        {
            const QImage im = image();
            const QPoint c = spot();
            const auto at = [&](int dx, int dy) { return im.pixelColor(c + QPoint(dx, dy) * ratio); };
            QCOMPARE(at(0, 0), QColor(Qt::black));
            QCOMPARE(at(1, 0), QColor(Qt::white));
            QCOMPARE(at(2, 0).alpha(), 0);
            QCOMPARE(at(3, 0), QColor(Qt::white));
            for (const QPoint d : {QPoint(1, 0), QPoint(-1, 0), QPoint(0, 1), QPoint(0, -1)}) {
                for (int k = 4; k <= 8; ++k) QCOMPARE(at(d.x() * k, d.y() * k), QColor(Qt::black));
                QCOMPARE(at(d.x() * 9, d.y() * 9), QColor(Qt::white));
                QCOMPARE(at(d.x() * 6 + d.y(), d.y() * 6 + d.x()), QColor(Qt::white));
            }
        }
        shot("precis");

        // Verr. maj : Précis devient Pointe normale ; les autres réglages, la croix précise
        CapsLock::instance().force(true);
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        QVERIFY(std::abs(width(100) - 40) < 2.5); // le curseur a suivi sans mouvement de la souris
        for (const int painting : {0, 2, 3}) {
            cursor(painting);
            QCOMPARE(canvas->brushPointerKind(), B::Precise);
        }
        // Le Crayon et la Gomme en mode Crayon gardent la croix sous Précis ; le Carré de la Gomme reste un carré (#17697)
        cursor(1);
        w.setTool(Tool::Pencil);
        QCOMPARE(canvas->brushPointerKind(), B::Precise);
        w.setTool(Tool::Eraser);
        w.tools().eraserMode = EraserMode::Pencil;
        QCOMPARE(canvas->brushPointerKind(), B::Precise);
        w.tools().eraserMode = EraserMode::Block;
        QCOMPARE(canvas->brushPointerKind(), B::Precise);
        cursor(2);
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        // Un carré de 16 points : ses coins sont tracés, ceux d'un cercle ne le seraient pas
        QVERIFY2(alphaAt(7, 7) > 100 || alphaAt(8, 8) > 100, qPrintable(QStringLiteral("%1 %2").arg(alphaAt(7, 7)).arg(alphaAt(8, 8))));
        shot("carre-de-la-gomme");
        w.tools().eraserMode = EraserMode::Brush;
        CapsLock::instance().force(false);
        w.setTool(Tool::Brush);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);

        // Pendant la peinture : seulement la croix, ou pas de curseur ; la pointe revient au relâchement
        const auto whilePainting = [&] {
            send(QEvent::MouseButtonPress, mid, Qt::LeftButton);
            send(QEvent::MouseMove, mid + QPoint(20, 0), Qt::LeftButton);
            const std::pair<B, Qt::CursorShape> seen{canvas->brushPointerKind(), canvas->cursor().shape()};
            send(QEvent::MouseButtonRelease, mid + QPoint(20, 0), Qt::NoButton);
            send(QEvent::MouseMove, mid, Qt::NoButton);
            canvas->session()->undo();
            return seen;
        };
        QCOMPARE(whilePainting().first, B::NormalRing);
        prefs([](Preferences& p) { p.showOnlyCrosshairWhilePainting = true; });
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        QCOMPARE(whilePainting(), (std::pair{B::Precise, Qt::BitmapCursor}));
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        prefs([](Preferences& p) {
            p.showOnlyCrosshairWhilePainting = false;
            p.noCursorWhilePainting = true;
        });
        QCOMPARE(whilePainting(), (std::pair{B::Hidden, Qt::BlankCursor}));
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        QCOMPARE(canvas->cursor().shape(), Qt::BitmapCursor);
        prefs([](Preferences& p) { p.noCursorWhilePainting = false; });

        // Pointe trop petite pour se voir : un point d'au moins un demi-point de rayon, et quatre bras qui laissent cinq
        // points de vide autour de lui (#13602)
        b.size = static_cast<float>(1 / zoom);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QVERIFY(alphaAt(3) < 40 && alphaAt(7) > 200 && alphaAt(-7) > 200 && alphaAt(0, 7) > 200 && alphaAt(0, -7) > 200);
        QVERIFY(alphaAt(12) < 40);
        shot("petite-pointe");
        // La limite, en points d'écran : en Pointe normale, une pointe ronde, douce ou nette, passe aux bras sous 5 points de
        // taille (PhotoCraft #28576) ; aplatie, sous 3. En Pointe pleine taille, une douce y passe à 3 points d'anneau tracé
        // (2 px à 100 %) et une nette de 3 points garde son anneau (#25432)
        {
            const double before = canvas->zoom();
            const auto arms = [&](int painting, double size, float hardness, double at) {
                canvas->zoomTo(at, mid);
                b.size = static_cast<float>(size);
                b.hardness = hardness;
                cursor(painting);
                return alphaAt(9) > 200 && alphaAt(-9) > 200 && alphaAt(0, 9) > 200;
            };
            QVERIFY(arms(2, 3, 0, 1));
            QVERIFY(arms(2, 4, 0, 1) && !arms(2, 5, 0, 1));
            QVERIFY(arms(2, 6, 1, 0.5) && arms(2, 8, 1, 0.5) && !arms(2, 10, 1, 0.5) && arms(2, 1, 1, 3) && !arms(2, 2, 1, 3));
            b.roundness = 0.5f;
            QVERIFY(!arms(2, 4, 1, 1));
            b.roundness = 1;
            QVERIFY(arms(3, 2, 0, 1));
            QVERIFY(!arms(3, 3, 0, 1));
            QVERIFY(!arms(2, 3, 0, 2) && !arms(3, 2, 0, 2));
            QVERIFY(arms(2, 6, 0, 0.5) && arms(3, 4, 0, 0.5));
            QVERIFY(arms(2, 3, 1, 1) && arms(2, 4, 1, 1) && !arms(2, 5, 1, 1) && !arms(3, 3, 1, 1));
            QVERIFY(arms(2, 2, 1, 1));
            canvas->zoomTo(before, mid);
            b.hardness = 1;
            cursor(2);
        }
        // Le Crayon : une croix, ses pixels sont peints dans la vue (#27044) ; trop petits pour l'écran, l'anneau et la croix
        w.setTool(Tool::Pencil);
        w.tools().activeBrush().size = 8;
        canvas->zoomTo(4, mid);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QVERIFY(alphaAt(0) > 200 && alphaAt(2) > 200 && alphaAt(16) <= 0);
        w.tools().activeBrush().size = 64;
        canvas->zoomTo(0.5 / ratio, mid);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QVERIFY(alphaAt(0) > 200 && alphaAt(int(16 / ratio)) > 100);
        canvas->zoomTo(4, mid);
        w.tools().activeBrush().size = 8;
        send(QEvent::MouseMove, mid, Qt::NoButton);
        // La croix dans la pointe est demandée : seul le Carré de la Gomme la montre à la place de son contour
        prefs([](Preferences& p) { p.showCrosshairInBrushTip = true; });
        QCOMPARE(canvas->brushPointerKind(), B::NormalRing);
        w.setTool(Tool::Eraser);
        w.tools().eraserMode = EraserMode::Block;
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QCOMPARE(canvas->brushPointerKind(), B::Cross);
        QCOMPARE(canvas->cursor(), paintcursors::cross(ratio));
        w.tools().eraserMode = EraserMode::Brush;
        prefs([](Preferences& p) { p.showCrosshairInBrushTip = false; });

        // Maj après un trait : sans pointe au pointeur (Standard), l'aperçu de la ligne montre aussi l'empreinte de la forme
        w.setTool(Tool::Brush);
        b.size = 12;
        b.hardness = 1;
        send(QEvent::MouseButtonPress, mid - QPoint(60, 0), Qt::LeftButton);
        send(QEvent::MouseButtonRelease, mid - QPoint(60, 0), Qt::NoButton);
        send(QEvent::MouseMove, mid, Qt::NoButton);
        QTest::keyPress(canvas, Qt::Key_Shift, Qt::ShiftModifier);
        const QImage lineOnly = canvas->grab().toImage();
        cursor(0);
        const QImage withFootprint = canvas->grab().toImage();
        int changed = 0;
        for (int y = 0; y < lineOnly.height(); ++y)
            for (int x = 0; x < lineOnly.width(); ++x)
                if (lineOnly.pixel(x, y) != withFootprint.pixel(x, y)) ++changed;
        QVERIFY2(changed > 40, qPrintable(QString::number(changed)));
        QTest::keyRelease(canvas, Qt::Key_Shift, Qt::NoModifier);
        cursor(2);
        canvas->session()->undo();

        // Autres curseurs : Précis donne la croix aux outils qui montrent leur icône, la cible à la Pipette ; Verr. maj
        // inverse le réglage ; l'outil Déplacement garde le sien
        for (const Tool tool : {Tool::Eyedropper, Tool::PaintBucket, Tool::MagicWand}) {
            w.setTool(tool);
            const QCursor sharp = tool == Tool::Eyedropper ? paintcursors::sampleTarget(ratio) : paintcursors::cross(ratio);
            const auto plain = [&] { return canvas->cursor().shape() == Qt::BitmapCursor && canvas->cursor() != sharp; };
            QVERIFY(plain());
            prefs([](Preferences& p) { p.otherCursors = 1; });
            QCOMPARE(canvas->cursor(), sharp);
            CapsLock::instance().force(true);
            if (tool == Tool::Eyedropper) QCOMPARE(canvas->cursor(), sharp); // la cible Précise reste (PhotoCraft #28262)
            else QVERIFY(plain());
            prefs([](Preferences& p) { p.otherCursors = 0; });
            QCOMPARE(canvas->cursor(), sharp);
            CapsLock::instance().force(false);
            QVERIFY(plain());
        }
        w.setTool(Tool::Move);
        const QImage move = image();
        CapsLock::instance().force(true);
        QCOMPARE(image(), move);
        CapsLock::instance().force(false);

        // Couleur de l'aperçu de la forme, pendant son redimensionnement par Alt + glisser droit
        w.setTool(Tool::Brush);
        b.size = static_cast<float>(60 / zoom);
        b.hardness = 1;
        const auto resizeTint = [&] {
            const auto right = [&](QEvent::Type type, QPointF at) {
                QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::RightButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::RightButton, Qt::AltModifier);
                QApplication::sendEvent(canvas, &e);
            };
            right(QEvent::MouseButtonPress, mid);
            right(QEvent::MouseMove, mid + QPoint(2, 0));
            const QColor c = canvas->grab().toImage().pixelColor(mid * ratio);
            right(QEvent::MouseButtonRelease, mid + QPoint(2, 0));
            return c;
        };
        const QColor red = resizeTint();
        QVERIFY2(red.red() > 200 && red.green() < 60 && red.blue() < 60, qPrintable(red.name()));
        prefs([](Preferences& p) { p.brushPreviewColor = QColor(0, 0, 255); });
        const QColor blue = resizeTint();
        QVERIFY2(blue.blue() > 200 && blue.red() < 60 && blue.green() < 60, qPrintable(blue.name()));
        canvas->session()->markSaved(QStringLiteral("/tmp/essai.png"));
    }

    // Autres curseurs, Standard et Précis, pour les outils sans pointe (PhotoCraft, cursor_policy.rs et pointer_art.rs) ;
    // le Pinceau pendant son redimensionnement (#25363), « Choisir un objet » (#17619), Alt du Pinceau mélangeur
    void otherToolCursors()
    {
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        const qreal ratio = canvas->devicePixelRatioF();
        const auto hover = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = canvas->fromDoc({x, y});
            QEnterEvent enter(p, p, canvas->mapToGlobal(p));
            QApplication::sendEvent(canvas, &enter);
            QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(canvas, &move);
            return canvas->cursor();
        };
        const auto precise = [&](bool on) {
            ViewExtras e = canvas->extras();
            e.prefs.otherCursors = on;
            canvas->setExtras(e);
        };
        const auto icon = [](Tool t) { return QString(QLatin1String(toolInfo(t).icon)); };
        const QCursor cross = paintcursors::cross(ratio), system(Qt::CrossCursor);
        // La croix ouverte : rien sur le pixel visé, des bras de 2 à 9 points, noirs sur halo blanc
        {
            const QImage im = cross.pixmap().toImage().convertToFormat(QImage::Format_ARGB32);
            const auto at = [&](int x, int y) { return im.pixelColor((cross.hotSpot() + QPoint(x, y)) * ratio); };
            QCOMPARE(at(0, 0).alpha(), 0);
            for (const QPoint d : {QPoint(5, 0), QPoint(-5, 0), QPoint(0, 5), QPoint(0, -5)}) QVERIFY(at(d.x(), d.y()).alpha() > 200 && at(d.x(), d.y()).lightness() < 40);
            QVERIFY(at(5, 1).lightness() > 200 && at(5, 3).alpha() == 0);
        }
        struct Row { Tool tool; QCursor standard, sharp; };
        const std::vector<Row> rows{
            {Tool::Lasso, paintcursors::arrowWithIcon(icon(Tool::Lasso), ratio), system},
            {Tool::PolygonLasso, paintcursors::arrowWithIcon(icon(Tool::PolygonLasso), ratio), system},
            {Tool::Ruler, paintcursors::arrowWithIcon(icon(Tool::Ruler), ratio), system},
            {Tool::Patch, paintcursors::arrowWithIcon(icon(Tool::Patch), ratio), cross},
            {Tool::ContentAwareMove, paintcursors::arrowWithIcon(icon(Tool::ContentAwareMove), ratio), cross},
            {Tool::OutlineFill, paintcursors::arrowWithIcon(icon(Tool::OutlineFill), ratio), cross},
            {Tool::PaintBucket, paintcursors::arrowWithIcon(icon(Tool::PaintBucket), ratio), cross},
            {Tool::MagicWand, paintcursors::iconAt(icon(Tool::MagicWand), {15, 9}, ratio), cross},
            {Tool::Pen, paintcursors::iconAt(icon(Tool::Pen), {2.3, 2.3}, ratio), cross},
            {Tool::CurvaturePen, paintcursors::iconAt(icon(Tool::CurvaturePen), {5, 19}, ratio), cross},
            {Tool::FreeformPen, paintcursors::iconAt(icon(Tool::FreeformPen), {2.2, 21.8}, ratio), cross},
            {Tool::ConvertPoint, paintcursors::iconAt(icon(Tool::ConvertPoint), {12, 9}, ratio), cross},
            {Tool::AddAnchorPoint, paintcursors::arrow(false, ratio), cross},
            {Tool::DeleteAnchorPoint, paintcursors::arrow(true, ratio), cross},
            {Tool::PathSelection, paintcursors::arrow(true, ratio), cross},
            {Tool::DirectSelection, paintcursors::arrow(true, ratio), cross},
            {Tool::MagicEraser, paintcursors::iconAt(icon(Tool::MagicEraser), {4.6, 18.4}, ratio), cross},
            {Tool::Note, paintcursors::noteSheet(ratio), cross},
            {Tool::Slice, paintcursors::iconAt(QStringLiteral("slice-knife"), {3, 21}, ratio), cross}, // PhotoCraft #26608
            {Tool::ObjectSelection, paintcursors::objectSelection(ratio), cross},
            {Tool::Artboard, paintcursors::crossWithIcon(icon(Tool::Artboard), ratio), cross},
            {Tool::RectMarquee, system, system}, // les cadres de sélection et les formes ne changent pas
            {Tool::Rectangle, system, system},
        };
        const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES");
        for (const Row& row : rows) {
            w.setTool(row.tool);
            QVERIFY2(hover(200, 100) == row.standard, toolInfo(row.tool).name);
            precise(true);
            QVERIFY2(hover(200, 100) == row.sharp, toolInfo(row.tool).name);
            precise(false);
            CapsLock::instance().force(true); // Verr. maj échange les deux
            QVERIFY2(hover(200, 100) == row.sharp, toolInfo(row.tool).name);
            CapsLock::instance().force(false);
            QVERIFY2(canvas->cursor() == row.standard, toolInfo(row.tool).name);
            if (shots.isEmpty() || row.standard == system) continue;
            const QImage im = row.standard.pixmap().toImage();
            QImage out(im.size() * 6, QImage::Format_RGB32);
            out.fill(QColor(128, 128, 128));
            QPainter p(&out);
            p.drawImage(out.rect(), im);
            // Le point actif, en rouge
            p.fillRect(QRect(row.standard.hotSpot() * ratio * 6 + QPoint(2, 2), QSize(2, 2)), Qt::red);
            p.end();
            out.save(shots + QStringLiteral("/outil-%1.png").arg(int(row.tool)));
        }
        // Lasso magnétique, Précis : sa largeur à l'écran, quatre points pour une largeur de 1, la croix quand le cercle ne
        // tient pas dans un curseur du système
        w.setTool(Tool::MagneticLasso);
        QCOMPARE(hover(200, 100), paintcursors::arrowWithIcon(icon(Tool::MagneticLasso), ratio));
        precise(true);
        canvas->zoomTo(2, canvas->fromDoc({200, 100}));
        w.tools().magnetic.width = 10;
        QCOMPARE(hover(200, 100), paintcursors::circle(20, ratio));
        w.tools().magnetic.width = 1;
        QCOMPARE(hover(200, 100), paintcursors::fourDots(ratio));
        w.tools().magnetic.width = 256;
        QCOMPARE(hover(200, 100), cross);
        precise(false);
        // Pièce : sur la sélection, qu'un appui déplace, la croix ouverte ; Maj trace un contour
        canvas->session()->combineSelection(img::Mask::rect(400, 200, {180, 80, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        w.setTool(Tool::Patch);
        QCOMPARE(hover(200, 100), paintcursors::crossWithMark(paintcursors::Mark::Arrow, ratio));
        QCOMPARE(hover(240, 100), paintcursors::arrowWithIcon(icon(Tool::Patch), ratio));
        canvas->session()->deselect();

        // Pinceau de réglage : « Choisir un objet » prend le curseur de Sélection d'objet, puis rend la pointe
        w.setTool(Tool::AdjustmentBrush);
        w.tools().activeBrush().size = 30;
        hover(200, 100);
        const auto ring = [&] { return !canvas->brushPointer().isNull() && canvas->cursor() != paintcursors::objectSelection(ratio); };
        QVERIFY(ring());
        w.tools().adjustmentBrush.chooseObject = true;
        QCOMPARE(hover(200, 101), paintcursors::objectSelection(ratio));
        precise(true);
        QCOMPARE(hover(200, 100), cross);
        precise(false);
        w.tools().adjustmentBrush.chooseObject = false;
        hover(200, 101);
        QVERIFY(ring());

        // Alt du Pinceau mélangeur charge la forme : la cible, ou la croix en Précis ; Ctrl + Alt redimensionne
        w.setTool(Tool::MixerBrush);
        w.tools().activeBrush().size = 30;
        hover(200, 100);
        QVERIFY(ring());
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        QCOMPARE(canvas->cursor(), paintcursors::sampleTarget(ratio));
        precise(true);
        QCOMPARE(canvas->cursor(), cross);
        precise(false);
        QTest::keyRelease(canvas, Qt::Key_Alt, Qt::NoModifier);
        QVERIFY(ring());

        // Pendant le redimensionnement : la flèche du système pour le Pinceau, rien pour les autres outils
        for (const Tool tool : {Tool::Brush, Tool::Eraser}) {
            w.setTool(tool);
            w.tools().activeBrush().size = 30;
            hover(200, 100);
            const QPointF at = canvas->fromDoc({200, 100});
            const auto right = [&](QEvent::Type type, QPointF p) {
                QMouseEvent e(type, p, canvas->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::RightButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::RightButton, Qt::AltModifier);
                QApplication::sendEvent(canvas, &e);
            };
            right(QEvent::MouseButtonPress, at);
            right(QEvent::MouseMove, at + QPointF(5, 0));
            canvas->grab();
            QCOMPARE(canvas->cursor().shape(), tool == Tool::Brush ? Qt::ArrowCursor : Qt::BlankCursor);
            right(QEvent::MouseButtonRelease, at + QPointF(5, 0));
            hover(200, 100);
            QVERIFY(ring());
        }
        canvas->session()->setUnsaved(false);
    }

    // Signes des outils de sélection : l'opération qu'aura la forme, rien sans sélection, fermeture d'un tracé
    void selectionCursorMarks()
    {
        using paintcursors::Mark;
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 200, false);
        QTRY_VERIFY(c->width() > 100);
        const qreal ratio = c->devicePixelRatioF();
        const auto send = [&](QEvent::Type type, double x, double y, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc({x, y});
            const bool move = type == QEvent::MouseMove;
            QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        const auto hover = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc({x, y});
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QApplication::sendEvent(c, &move);
            return c->cursor();
        };
        const auto icon = [](Tool t) { return QString(QLatin1String(toolInfo(t).icon)); };
        const auto marked = [&](Tool tool, Mark mark) {
            if (tool == Tool::RectMarquee || tool == Tool::SingleRowMarquee) return mark == Mark::None ? QCursor(Qt::CrossCursor) : paintcursors::crossWithMark(mark, ratio);
            if (tool == Tool::MagicWand) return paintcursors::iconAt(icon(tool), {15, 9}, ratio, mark);
            return paintcursors::arrowWithIcon(icon(tool), ratio, mark);
        };
        const Qt::KeyboardModifiers shift = Qt::ShiftModifier, alt = Qt::AltModifier;
        const auto select = [&] { c->session()->combineSelection(img::Mask::rect(400, 200, {300, 20, 50, 50}), img::Mask::Op::Replace, QStringLiteral("Rectangle")); };
        // Le signe est blanc sur la flèche, noir sur l'icône et la croix, à son coin
        {
            const QCursor plus = marked(Tool::Lasso, Mark::Add), minus = marked(Tool::Lasso, Mark::Subtract);
            const auto at = [&](const QCursor& cur, int x, int y) { return cur.pixmap().toImage().convertToFormat(QImage::Format_ARGB32).pixelColor((cur.hotSpot() + QPoint(x, y)) * ratio); };
            QVERIFY(at(plus, 28, 32).lightness() > 200 && at(plus, 30, 30).lightness() > 200);
            QVERIFY(at(minus, 28, 32).alpha() == 0 && at(minus, 30, 30).lightness() > 200);
            QVERIFY(at(marked(Tool::RectMarquee, Mark::Add), 12, 14).lightness() < 60);
        }
        for (const Tool tool : {Tool::RectMarquee, Tool::SingleRowMarquee, Tool::Lasso, Tool::PolygonLasso, Tool::MagneticLasso, Tool::MagicWand}) {
            w.setTool(tool);
            for (const auto& [bar, own] : {std::pair(img::Mask::Op::Replace, Mark::None), std::pair(img::Mask::Op::Add, Mark::Add),
                                           std::pair(img::Mask::Op::Subtract, Mark::Subtract), std::pair(img::Mask::Op::Intersect, Mark::Intersect)}) {
                w.tools().selectionOp = bar;
                c->session()->deselect();
                for (const Qt::KeyboardModifiers mods : {Qt::KeyboardModifiers(), shift, alt}) QVERIFY2(hover(100, 150, mods) == marked(tool, Mark::None), toolInfo(tool).name);
                select();
                QVERIFY2(hover(100, 150) == marked(tool, tool == Tool::MagicWand ? Mark::None : own), toolInfo(tool).name); // la Baguette ne montre que les touches
                QVERIFY2(hover(100, 150, shift) == marked(tool, Mark::Add), toolInfo(tool).name);
                QVERIFY2(hover(100, 150, alt) == marked(tool, Mark::Subtract), toolInfo(tool).name);
                QVERIFY2(hover(100, 150, shift | alt) == marked(tool, Mark::Intersect), toolInfo(tool).name);
            }
            w.tools().selectionOp = img::Mask::Op::Replace;
            // La touche seule, sans bouger la souris
            hover(100, 150);
            QTest::keyPress(c, Qt::Key_Shift, Qt::ShiftModifier);
            QVERIFY2(c->cursor() == marked(tool, Mark::Add), toolInfo(tool).name);
            QTest::keyRelease(c, Qt::Key_Shift, Qt::NoModifier);
            QVERIFY2(c->cursor() == marked(tool, Mark::None), toolInfo(tool).name);
        }
        // Précis : la croix et le signe ; le × du Lasso et du Rectangle y est une étoile
        CapsLock::instance().force(true);
        for (const auto& [tool, mark] : {std::pair(Tool::Lasso, Mark::Star), std::pair(Tool::RectMarquee, Mark::Star), std::pair(Tool::PolygonLasso, Mark::Intersect)}) {
            w.setTool(tool);
            QCOMPARE(hover(100, 150, shift | alt), paintcursors::crossWithMark(mark, ratio));
            QCOMPARE(hover(100, 150), QCursor(Qt::CrossCursor));
        }
        CapsLock::instance().force(false);
        // Un tracé commencé garde le signe de son appui, quelles que soient les touches ensuite
        w.setTool(Tool::Lasso);
        hover(60, 100, shift);
        send(QEvent::MouseButtonPress, 60, 100, shift);
        send(QEvent::MouseMove, 90, 100);
        QCOMPARE(c->cursor(), marked(Tool::Lasso, Mark::Add));
        send(QEvent::MouseMove, 90, 130);
        send(QEvent::MouseButtonRelease, 60, 130);
        QCOMPARE(c->cursor(), marked(Tool::Lasso, Mark::None));
        // Lasso polygonal : le rond là où un clic fermerait, et partout avec Ctrl ; même en Précis
        c->session()->deselect();
        w.setTool(Tool::PolygonLasso);
        for (const QPoint p : {QPoint(60, 40), QPoint(160, 40), QPoint(160, 140)}) {
            hover(p.x(), p.y());
            send(QEvent::MouseButtonPress, p.x(), p.y());
            send(QEvent::MouseButtonRelease, p.x(), p.y());
        }
        for (const bool caps : {false, true}) {
            CapsLock::instance().force(caps);
            QCOMPARE(hover(60, 40), marked(Tool::PolygonLasso, Mark::Close));
            QCOMPARE(hover(100, 100), caps ? QCursor(Qt::CrossCursor) : marked(Tool::PolygonLasso, Mark::None));
            QTest::keyPress(c, Qt::Key_Control, Qt::ControlModifier);
            QCOMPARE(c->cursor(), marked(Tool::PolygonLasso, Mark::Close));
            QTest::keyRelease(c, Qt::Key_Control, Qt::NoModifier);
            QCOMPARE(c->cursor(), caps ? QCursor(Qt::CrossCursor) : marked(Tool::PolygonLasso, Mark::None));
        }
        CapsLock::instance().force(false);
        QTest::keyClick(c, Qt::Key_Escape);
        // Sélection d'objet : le signe du bouton seulement
        w.setTool(Tool::ObjectSelection);
        select();
        QCOMPARE(hover(100, 150, shift), paintcursors::objectSelection(ratio));
        w.tools().selectionOp = img::Mask::Op::Subtract;
        QCOMPARE(hover(100, 150), paintcursors::crossWithMark(Mark::Subtract, ratio));
        w.tools().selectionOp = img::Mask::Op::Replace;
        c->session()->setUnsaved(false);
    }

    // Lasso : une sélection dont aucun pixel ne passe 50 % le dit, même sans contour progressif (PhotoCraft #34064)
    void lassoWarnsOfHiddenOutline()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 100, true);
        QTRY_VERIFY(c->width() > 50);
        c->zoomTo(16, {c->width() / 2., c->height() / 2.});
        c->centerOn({50, 50});
        w.setTool(Tool::Lasso);
        w.tools().selectionSettings() = {};
        Session* s = c->session();
        for (const double high : {0.25, 4.}) {
            QString said;
            QTimer probe;
            QObject::connect(&probe, &QTimer::timeout, &w, [&said] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    said = box->text();
                    box->accept();
                }
            });
            probe.start(20);
            const std::vector<QPointF> points{{46, 50}, {52, 50}, {52, 50 + high}, {46, 50 + high}};
            const auto send = [&](QEvent::Type type, QPointF doc) {
                const QPointF p = c->fromDoc(doc);
                QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                              type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(c, &e);
            };
            send(QEvent::MouseButtonPress, points[0]);
            for (const QPointF& p : points) send(QEvent::MouseMove, p);
            send(QEvent::MouseButtonRelease, points.back());
            QVERIFY(s->doc().hasSelection());
            QCOMPARE(said.contains(QStringLiteral("50 %")), high < 1);
            s->deselect();
        }
        s->setUnsaved(false);
    }

    // Ctrl avec un outil qui cède l'appui au Déplacement : ciseaux sur la sélection, copie avec Alt, flèche et croix ailleurs ;
    // et la flèche simple du Déplacement en mode Masque sans sélection (PhotoCraft #19882, #20372, #18121, #19629)
    void moveStandInCursors()
    {
        using paintcursors::Mark;
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 200, false);
        QTRY_VERIFY(c->width() > 100);
        Session* s = c->session();
        const qreal ratio = c->devicePixelRatioF();
        const auto hover = [&](double x, double y) {
            const QPointF p = c->fromDoc({x, y});
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QMouseEvent move(QEvent::MouseMove, p, c->mapToGlobal(p), Qt::NoButton, Qt::NoButton, QGuiApplication::keyboardModifiers());
            QApplication::sendEvent(c, &move);
            return c->cursor();
        };
        const auto held = [&](bool shift, bool alt, double x, double y) {
            Qt::KeyboardModifiers m = Qt::ControlModifier;
            QTest::keyPress(c, Qt::Key_Control, m);
            if (shift) QTest::keyPress(c, Qt::Key_Shift, m |= Qt::ShiftModifier);
            if (alt) QTest::keyPress(c, Qt::Key_Alt, m |= Qt::AltModifier);
            const QCursor seen = hover(x, y);
            if (alt) QTest::keyRelease(c, Qt::Key_Alt, m &= ~Qt::AltModifier);
            if (shift) QTest::keyRelease(c, Qt::Key_Shift, m &= ~Qt::ShiftModifier);
            QTest::keyRelease(c, Qt::Key_Control, Qt::NoModifier);
            return seen;
        };
        const QCursor mover = paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), ratio);
        const QCursor copy = paintcursors::arrowWithMark(Mark::Copy, ratio), scissors = paintcursors::arrowWithMark(Mark::Scissors, ratio);
        QVERIFY(copy != scissors && copy != mover);
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 400, 200}, {200, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        const auto select = [&] { s->combineSelection(img::Mask::rect(400, 200, {50, 50, 100, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle")); };
        for (const Tool tool : {Tool::Lasso, Tool::PolygonLasso, Tool::MagneticLasso, Tool::RectMarquee, Tool::EllipseMarquee}) {
            w.setTool(tool);
            s->deselect();
            const QCursor own = hover(300, 150);
            QCOMPARE(held(false, false, 300, 150), mover);
            QCOMPARE(held(true, false, 300, 150), mover);
            QCOMPARE(held(false, true, 300, 150), copy);
            QCOMPARE(hover(300, 150), own);
            select();
            QCOMPARE(held(false, false, 100, 100), scissors);
            QCOMPARE(held(true, false, 100, 100), scissors);
            QCOMPARE(held(false, true, 100, 100), copy);
            QCOMPARE(held(false, false, 300, 150), mover);
        }
        // Les autres outils ne connaissent pas les ciseaux ; le Pinceau garde Ctrl + Alt pour sa taille
        w.setTool(Tool::Eyedropper);
        QCOMPARE(held(false, false, 100, 100), mover);
        QCOMPARE(held(false, true, 100, 100), copy);
        w.setTool(Tool::Brush);
        QCOMPARE(held(false, false, 100, 100), mover);
        QVERIFY(held(false, true, 100, 100) != copy);
        // Ctrl + Alt + glisser copie bien le calque
        w.setTool(Tool::RectMarquee);
        s->deselect();
        const int layers = s->doc().layerCount();
        const auto send = [&](QEvent::Type type, double x, double y) {
            const QPointF p = c->fromDoc({x, y});
            QMouseEvent e(type, p, c->mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::ControlModifier | Qt::AltModifier);
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, 100, 100);
        send(QEvent::MouseMove, 120, 110);
        send(QEvent::MouseMove, 140, 120);
        send(QEvent::MouseButtonRelease, 140, 120);
        QCOMPARE(s->doc().layerCount(), layers + 1);
        // Un calque de texte n'a rien à couper : la flèche du Déplacement sur la sélection
        img::TextContent letter;
        letter.text = "A";
        letter.m = {1, 0, 0, 1, 20, 40};
        s->newTextLayer(letter);
        s->commitText(QStringLiteral("Texte"));
        QVERIFY(s->doc().activeLayer()->text);
        select();
        QCOMPARE(held(false, false, 100, 100), mover);
        // Mode Masque
        s->deselect();
        w.setTool(Tool::Move);
        QCOMPARE(hover(300, 150), mover);
        s->toggleQuickMask();
        QCOMPARE(hover(300, 150).shape(), Qt::ArrowCursor);
        QCOMPARE(held(false, false, 300, 150).shape(), Qt::ArrowCursor);
        s->toggleQuickMask();
        QCOMPARE(hover(300, 150), mover);
        select();
        s->toggleQuickMask(); // entré avec une sélection : la croix reste
        QCOMPARE(hover(100, 100), mover);
        s->toggleQuickMask();
        s->setUnsaved(false);
    }

    // Signes des plumes, et ce que fait l'appui qu'ils annoncent : fermer, reprendre par un bout, ajouter, supprimer
    void penCursorMarks()
    {
        using paintcursors::Mark;
        const auto capsOff = qScopeGuard([] { CapsLock::instance().force(std::nullopt); });
        CapsLock::instance().force(false);
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 200, false);
        QTRY_VERIFY(c->width() > 100);
        const qreal ratio = c->devicePixelRatioF();
        auto* s = c->session();
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        const auto hover = [&](double x, double y) {
            const QPointF p = c->fromDoc({x, y});
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QTest::mouseMove(c, p.toPoint() + QPoint(40, 40));
            QTest::mouseMove(c, p.toPoint());
            return c->cursor();
        };
        const auto click = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            if (mods & Qt::AltModifier) QTest::keyPress(c, Qt::Key_Alt, Qt::AltModifier);
            QTest::mouseClick(c, Qt::LeftButton, mods, at(x, y));
            if (mods & Qt::AltModifier) QTest::keyRelease(c, Qt::Key_Alt, Qt::NoModifier);
        };
        const auto withAlt = [&](double x, double y) {
            hover(x, y);
            QTest::keyPress(c, Qt::Key_Alt, Qt::AltModifier);
            const QCursor made = c->cursor();
            QTest::keyRelease(c, Qt::Key_Alt, Qt::NoModifier);
            return made;
        };
        const auto pen = [&](Mark mark) { return paintcursors::iconAt(QLatin1String(toolInfo(Tool::Pen).icon), {2.3, 2.3}, ratio, mark); };
        w.setTool(Tool::Pen);
        w.tools().penShape = false;
        w.tools().autoAddDelete = true;
        for (const QPoint p : {QPoint(60, 40), QPoint(160, 40), QPoint(160, 140)}) click(p.x(), p.y());
        const auto path = [&]() -> const img::Path& { return s->paths().front().path; };
        QCOMPARE(path().subpaths.front().knots.size(), size_t(3));
        QCOMPARE(hover(60, 40), pen(Mark::Close));
        QCOMPARE(hover(110, 90), pen(Mark::None));
        QTest::keyClick(c, Qt::Key_Escape); // fini, ouvert
        QCOMPARE(hover(110, 90), pen(Mark::None));
        QCOMPARE(hover(160, 140), pen(Mark::Continue));
        QCOMPARE(hover(60, 40), pen(Mark::Continue));
        // Par le premier point : le sous-tracé change de sens et le point suivant s'y attache
        const int before = s->history().index();
        click(60, 40);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(path().subpaths.front().knots.size(), size_t(3));
        QCOMPARE(path().subpaths.front().knots.back().anchor.x, 60.0);
        click(60, 140);
        QCOMPARE(path().subpaths.size(), size_t(1));
        QCOMPARE(path().subpaths.front().knots.size(), size_t(4));
        QCOMPARE(hover(160, 140), pen(Mark::Close));
        click(160, 140);
        QVERIFY(path().subpaths.front().closed);
        QCOMPARE(hover(160, 140), pen(Mark::None));
        // Alt saisit la tangente du point qu'on vient de tirer
        QTest::mousePress(c, Qt::LeftButton, {}, at(250, 60));
        QTest::mouseMove(c, at(270, 60));
        QTest::mouseMove(c, at(290, 60));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(290, 60));
        QCOMPARE(withAlt(290, 60), paintcursors::iconAt(QLatin1String(toolInfo(Tool::ConvertPoint).icon), {12, 9}, ratio));
        QTest::mousePress(c, Qt::LeftButton, Qt::AltModifier, at(290, 60));
        for (const double y : {80.0, 100.0}) {
            QMouseEvent held(QEvent::MouseMove, c->fromDoc({290, y}), c->mapToGlobal(c->fromDoc({290, y})), Qt::NoButton, Qt::LeftButton, Qt::AltModifier);
            QApplication::sendEvent(c, &held);
        }
        QTest::mouseRelease(c, Qt::LeftButton, Qt::AltModifier, at(290, 100));
        QTest::keyRelease(c, Qt::Key_Alt, Qt::NoModifier);
        QCOMPARE(path().subpaths.size(), size_t(2));
        QCOMPARE(path().subpaths.back().knots.size(), size_t(1));
        QVERIFY(std::abs(path().subpaths.back().knots.front().out.y - 100) < 1 && std::abs(path().subpaths.back().knots.front().in.y - 60) < 1);
        s->undo();
        s->undo();
        QTest::keyClick(c, Qt::Key_Escape);
        QCOMPARE(path().subpaths.size(), size_t(1));

        // Ajout et Suppression de point : la plume et + sur un segment, − sur un point ; Alt prend le sous-tracé ou ajoute
        w.setTool(Tool::AddAnchorPoint);
        QCOMPARE(hover(110, 40), pen(Mark::Add));
        QCOMPARE(hover(60, 40), paintcursors::arrow(false, ratio));
        QCOMPARE(withAlt(110, 40), paintcursors::arrowWithMark(Mark::Add, ratio));
        const int steps = s->history().index();
        click(110, 40, Qt::AltModifier);
        QCOMPARE(s->history().index(), steps);
        QCOMPARE(c->pathSelection().size(), size_t(4));
        w.setTool(Tool::DeleteAnchorPoint);
        QCOMPARE(hover(60, 40), pen(Mark::Subtract));
        QCOMPARE(hover(110, 40), paintcursors::arrow(false, ratio));
        QCOMPARE(withAlt(110, 40), pen(Mark::Add));
        QCOMPARE(withAlt(60, 40), paintcursors::arrow(true, ratio));
        QCOMPARE(withAlt(300, 100), paintcursors::arrowWithMark(Mark::Add, ratio));
        click(60, 40, Qt::AltModifier);
        QCOMPARE(path().subpaths.front().knots.size(), size_t(4));
        click(110, 40, Qt::AltModifier);
        QCOMPARE(path().subpaths.front().knots.size(), size_t(5));
        click(110, 40);
        QCOMPARE(path().subpaths.front().knots.size(), size_t(4));
        s->setUnsaved(false);
    }

    // Déplacement : la pointe de flèche pendant le glisser, creuse ou pleine selon le calque pris ; la copie avec Alt
    void moveDragCursors()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 200, true);
        QTRY_VERIFY(c->width() > 100);
        const qreal ratio = c->devicePixelRatioF();
        auto* s = c->session();
        img::Layer low, top;
        low.pixels.fillRect({20, 20, 40, 40}, {255, 0, 0, 255});
        top.pixels.fillRect({100, 100, 40, 40}, {0, 0, 255, 255});
        s->doc().restore({low, top}, 1, {});
        s->commit(QStringLiteral("Calques"));
        emit s->layersChanged();
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.autoSelect = true;
        const auto send = [&](QEvent::Type type, double x, double y, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc({x, y});
            const bool move = type == QEvent::MouseMove;
            QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(c, &e);
        };
        const auto hover = [&](double x, double y) {
            const QPointF p = c->fromDoc({x, y});
            QEnterEvent enter(p, p, c->mapToGlobal(p));
            QApplication::sendEvent(c, &enter);
            QTest::mouseMove(c, p.toPoint() + QPoint(3, 3));
            QTest::mouseMove(c, p.toPoint());
            return c->cursor();
        };
        const auto drag = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            send(QEvent::MouseButtonPress, x, y, mods);
            send(QEvent::MouseMove, x + 8, y + 5, mods);
            const QCursor seen = c->cursor();
            send(QEvent::MouseButtonRelease, x + 8, y + 5, mods);
            s->undo();
            s->setActiveLayer(1);
            return seen;
        };
        const QCursor cross = paintcursors::arrowWithIcon(QLatin1String(toolInfo(Tool::Move).icon), ratio);
        const QCursor hollow = paintcursors::arrow(true, ratio), solid = paintcursors::arrow(false, ratio);
        QCOMPARE(hover(120, 120), cross);
        for (const Qt::KeyboardModifiers mods : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::ShiftModifier), Qt::KeyboardModifiers(Qt::AltModifier)}) {
            w.tools().move.autoSelect = !(mods & Qt::ShiftModifier); // avec elle, Maj + clic retirerait le calque du choix
            QCOMPARE(drag(120, 120, mods), hollow);
        }
        w.tools().move.autoSelect = true;
        QCOMPARE(drag(40, 40), solid);
        QCOMPARE(hover(120, 120), cross);
        QTest::keyPress(c, Qt::Key_Alt, Qt::AltModifier);
        QCOMPARE(c->cursor().shape(), Qt::DragCopyCursor);
        QTest::keyRelease(c, Qt::Key_Alt, Qt::NoModifier);
        QCOMPARE(c->cursor(), cross);
        // Ctrl dans l'image : la pointe pleine (#25465) ; la croix à côté de l'image
        QTest::keyPress(c, Qt::Key_Control, Qt::ControlModifier);
        QCOMPARE(c->cursor(), solid);
        QTest::keyRelease(c, Qt::Key_Control, Qt::NoModifier);
        // Pixels sélectionnés : la flèche simple au-dessus d'eux, la pointe creuse pendant le glisser
        s->combineSelection(img::Mask::rect(400, 200, {100, 100, 40, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QCOMPARE(hover(120, 120).shape(), Qt::ArrowCursor);
        QCOMPARE(hover(200, 60), cross);
        QCOMPARE(drag(120, 120), hollow);
        s->setUnsaved(false);
    }

    // La page Curseurs : valeurs de départ de PhotoCraft, cases grisées ou forcées sans toucher aux valeurs gardées,
    // aperçus, et enregistrement
    void cursorPreferences()
    {
        const QStringList keys{QStringLiteral("paintingCursor"), QStringLiteral("brushTipOutline"), QStringLiteral("showCrosshairInBrushTip"),
                               QStringLiteral("showOnlyCrosshairWhilePainting"), QStringLiteral("noCursorWhilePainting"), QStringLiteral("otherCursors"),
                               QStringLiteral("brushPreviewColor"), QStringLiteral("brushResultPreview")};
        const auto forgetAll = [keys] {
            for (const QString& key : keys) QSettings().remove(QStringLiteral("prefs/") + key);
        };
        forgetAll();
        const auto forget = qScopeGuard(forgetAll);
        const Preferences start = Preferences::load();
        QCOMPARE(start.paintingCursor, 2);
        QCOMPARE(start.brushTipOutline, 2);
        QVERIFY(!start.showCrosshairInBrushTip && !start.showOnlyCrosshairWhilePainting && !start.noCursorWhilePainting);
        QCOMPARE(start.otherCursors, 0);
        QCOMPARE(start.brushPreviewColor, QColor(0xff, 0, 0));
        QVERIFY(!start.showBrushLeash && start.brushResultPreview);
        QCOMPARE(start.brushLeashColor, QColor(0xff, 0x4a, 0xff));
        bool seen = false;
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            const auto radio = [&](const char* name, int i) { return dlg->findChild<QRadioButton*>(QStringLiteral("%1%2").arg(QLatin1String(name)).arg(i)); };
            auto* outline = dlg->findChild<QComboBox*>(QStringLiteral("brushTipOutline"));
            auto* cross = dlg->findChild<QCheckBox*>(QStringLiteral("showCrosshairInBrushTip"));
            auto* only = dlg->findChild<QCheckBox*>(QStringLiteral("showOnlyCrosshairWhilePainting"));
            auto* hide = dlg->findChild<QCheckBox*>(QStringLiteral("noCursorWhilePainting"));
            auto* leash = dlg->findChild<QCheckBox*>(QStringLiteral("showBrushLeash"));
            auto* painted = dlg->findChild<QLabel*>(QStringLiteral("paintingCursorPreview"));
            auto* other = dlg->findChild<QLabel*>(QStringLiteral("otherCursorPreview"));
            auto* result = dlg->findChild<QCheckBox*>(QStringLiteral("brushResultPreview"));
            QVERIFY(outline && cross && only && hide && leash && painted && other && result);
            QVERIFY(result->isChecked());
            result->click();
            QVERIFY(dlg->findChild<QWidget*>(QStringLiteral("brushPreviewColor")) && dlg->findChild<QWidget*>(QStringLiteral("brushLeashColor")));
            for (int i = 0; i < 4; ++i) QVERIFY(radio("paintingCursor", i) && radio("paintingCursor", i)->isVisible());
            // Libellés et ordre de la page
            const QStringList names{QStringLiteral("Standard"), QStringLiteral("Précis"), QStringLiteral("Pointe normale"), QStringLiteral("Pointe pleine taille")};
            for (int i = 0; i < 4; ++i) QCOMPARE(radio("paintingCursor", i)->text(), names[i]);
            QCOMPARE(radio("otherCursor", 0)->text(), QStringLiteral("Standard"));
            QCOMPARE(radio("otherCursor", 1)->text(), QStringLiteral("Précis"));
            QStringList weights;
            for (int i = 0; i < outline->count(); ++i) weights << outline->itemText(i);
            QCOMPARE(weights, (QStringList{QStringLiteral("Fin"), QStringLiteral("Normal"), QStringLiteral("Gras"), QStringLiteral("Très gras")}));
            QStringList groups;
            for (QGroupBox* g : radio("paintingCursor", 0)->window()->findChildren<QGroupBox*>())
                if (g->isVisible()) groups << g->title();
            QCOMPARE(groups, (QStringList{QStringLiteral("Curseurs de peinture"), QStringLiteral("Autres curseurs"), QStringLiteral("Aperçu de la forme")}));
            // Départ : Pointe normale, Gras, rien de coché, Standard
            QVERIFY(radio("paintingCursor", 2)->isChecked() && radio("otherCursor", 0)->isChecked());
            QCOMPARE(outline->currentIndex(), 2);
            QVERIFY(outline->isEnabled() && cross->isEnabled() && only->isEnabled() && hide->isEnabled());
            QVERIFY(!cross->isChecked() && !only->isChecked() && !hide->isChecked());
            const QImage normalTip = painted->pixmap().toImage();
            QCOMPARE(normalTip.size() / normalTip.devicePixelRatio(), QSize(65, 38));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/preferences-curseurs.png"));
            // Précis : la croix dans la pointe est montrée cochée et grisée, sans que la valeur gardée change ; le contour
            // reste réglable, « Pas de curseur » aussi
            radio("paintingCursor", 1)->click();
            QVERIFY(cross->isChecked() && !cross->isEnabled() && !only->isEnabled() && hide->isEnabled() && outline->isEnabled());
            QVERIFY(painted->pixmap().toImage() != normalTip);
            const QImage preciseShown = painted->pixmap().toImage();
            radio("paintingCursor", 0)->click();
            QVERIFY(!cross->isChecked() && !cross->isEnabled());
            QVERIFY(painted->pixmap().toImage() != preciseShown);
            radio("paintingCursor", 3)->click();
            QVERIFY(!cross->isChecked() && cross->isEnabled() && only->isEnabled());
            const QImage fullTip = painted->pixmap().toImage();
            QVERIFY(fullTip != normalTip);
            // L'aperçu suit la croix et le contour
            cross->click();
            QVERIFY(painted->pixmap().toImage() != fullTip);
            cross->click();
            QCOMPARE(painted->pixmap().toImage(), fullTip);
            outline->setCurrentIndex(0);
            QVERIFY(painted->pixmap().toImage() != fullTip);
            outline->setCurrentIndex(3);
            // « Seulement la croix » et « Pas de curseur » se grisent l'une l'autre
            only->click();
            QVERIFY(only->isChecked() && !hide->isEnabled() && !hide->isChecked());
            only->click();
            QVERIFY(hide->isEnabled());
            hide->click();
            QVERIFY(hide->isChecked() && !only->isEnabled());
            // Autres curseurs
            const QImage standard = other->pixmap().toImage();
            radio("otherCursor", 1)->click();
            QVERIFY(other->pixmap().toImage() != standard);
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) dlg->grab().save(shots + QStringLiteral("/preferences-curseurs-2.png"));
            seen = true;
        });
        w.command(QStringLiteral("edit.preferences.cursors"))->trigger();
        QVERIFY(seen);
        w.close();
        const Preferences saved = Preferences::load();
        QCOMPARE(saved.paintingCursor, 3);
        QCOMPARE(saved.brushTipOutline, 3);
        QVERIFY(!saved.showCrosshairInBrushTip && !saved.showOnlyCrosshairWhilePainting && saved.noCursorWhilePainting);
        QCOMPARE(saved.otherCursors, 1);
        QVERIFY(!saved.brushResultPreview);
        // Un fichier de réglages modifié à la main peut garder les deux cases : « Seulement la croix » l'emporte dans la
        // page, et la décocher retire aussi « Pas de curseur »
        QSettings().setValue(QStringLiteral("prefs/showOnlyCrosshairWhilePainting"), true);
        seen = false;
        // La fenêtre lit ses réglages enregistrés à sa création : une autre, pour le fichier modifié
        MainWindow again;
        again.resize(1240, 800);
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        QTimer::singleShot(0, &again, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            auto* only = dlg->findChild<QCheckBox*>(QStringLiteral("showOnlyCrosshairWhilePainting"));
            auto* hide = dlg->findChild<QCheckBox*>(QStringLiteral("noCursorWhilePainting"));
            QVERIFY(only && hide);
            QVERIFY(only->isChecked() && only->isEnabled() && !hide->isChecked() && !hide->isEnabled());
            only->click();
            QVERIFY(!only->isChecked() && hide->isEnabled() && !hide->isChecked());
            seen = true;
        });
        again.command(QStringLiteral("edit.preferences.cursors"))->trigger();
        QVERIFY(seen);
        const Preferences cleaned = Preferences::load();
        QVERIFY(!cleaned.showOnlyCrosshairWhilePainting && !cleaned.noCursorWhilePainting);
    }

    // Pendant le geste, le trait lissé est montré comme si on relâchait maintenant ; son vrai calcul n'en garde rien
    // Une zone de panneaux dont les onglets tiennent sans le bouton « liste des onglets » mais pas avec lui : ADS
    // montrait et cachait ce bouton sans fin (cmake/patch-qtads.cmake, cinquième correctif).
    void panelTabsSettle()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* layers = w.findChild<ads::CDockWidget*>(QStringLiteral("layers"));
        QVERIFY(layers);
        QVERIFY(layers->dockAreaWidget()->dockWidgetsCount() >= 2);
        // Le groupe entier dans une fenêtre flottante, dont la largeur se règle au pixel
        auto* menuButton = layers->dockAreaWidget()->titleBar()->findChild<QToolButton*>(QStringLiteral("panelMenuButton"));
        QVERIFY(menuButton && menuButton->menu());
        emit menuButton->menu()->aboutToShow();
        QAction* floatGroup = nullptr;
        for (QAction* a : menuButton->menu()->actions())
            if (a->text() == QLatin1String("Faire flotter le groupe d'onglets")) floatGroup = a;
        QVERIFY(floatGroup);
        floatGroup->trigger();
        QTRY_VERIFY(layers->isInFloatingContainer());
        ads::CDockAreaWidget* area = layers->dockAreaWidget();
        QVERIFY(area->dockWidgetsCount() >= 2);
        // Assez d'onglets pour qu'ils débordent au-dessus de la largeur minimale de la fenêtre
        for (const char* name : {"color", "swatches", "gradients", "patterns", "history", "properties"})
            if (auto* dock = layers->dockManager()->findDockWidget(QLatin1String(name)); dock && dock->dockAreaWidget() != area)
                layers->dockManager()->addDockWidgetTabToArea(dock, area);
        QVERIFY(area->dockWidgetsCount() >= 6);
        QWidget* window = area->window();
        QVERIFY(window != &w);
        auto* button = area->titleBar()->findChild<QWidget*>(QStringLiteral("tabsMenuButton"));
        QVERIFY(button);
        struct Counter : QObject {
            int flips = 0;
            bool eventFilter(QObject*, QEvent* e) override
            {
                if (e->type() == QEvent::Show || e->type() == QEvent::Hide) ++flips;
                return false;
            }
        } counter;
        button->installEventFilter(&counter);
        for (QWidget* p = area; p; p = p->parentWidget()) p->setMinimumWidth(0);
        bool shown = false, hidden = false;
        int total = 0;
        for (int width = 1000; width >= 240; --width) {
            window->resize(width, 300);
            QTest::qWait(12);
            (button->isVisibleTo(area) ? shown : hidden) = true;
        }
        total = counter.flips;
        // La fenêtre ne fait que rétrécir : le bouton apparaît une fois, et ne clignote pas autour de la largeur critique
        QVERIFY2(total <= 4, qPrintable(QStringLiteral("%1 apparitions et disparitions").arg(total)));
        QVERIFY(shown && hidden); // les deux états ont été traversés : la largeur critique aussi
    }

    // Aperçu du prochain clic : ce qui se voit sous la pointe est, au pixel près, ce que le clic laisse
    void brushResultPreview_data()
    {
        QTest::addColumn<int>("depth");
        for (int depth : {8, 16, 32}) QTest::newRow(qPrintable(QStringLiteral("%1 bits").arg(depth))) << depth;
    }
    void brushResultPreview()
    {
        QFETCH(int, depth);
        MainWindow w;
        w.resize(1240, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = resultPreviewDocument(w, depth);
        QTRY_VERIFY(canvas->width() > 100);
        ResultPreview t{w, canvas};
        Session* s = t.s;
        ToolState& tools = w.tools();
        tools.foreground = QColor(230, 40, 90);
        tools.background = QColor(20, 160, 220);
        const auto same = [&](const char* what, QPointF at = {341.3, 262.7}, bool paints = true, Qt::KeyboardModifiers mods = {}) {
            const QString why = t.check(at, paints, mods);
            if (!why.isEmpty()) qWarning().noquote() << what << ':' << why;
            return why.isEmpty();
        };
        const auto brush = [&](Tool tool, float size, float hardness = 0.6f) -> img::BrushSettings& {
            w.setTool(tool);
            img::BrushSettings& b = tools.activeBrush();
            b.size = size;
            b.hardness = hardness;
            return b;
        };
        // Pinceau, Crayon, Gomme, à plusieurs zooms
        for (const double zoom : {1.0, 0.5, 0.3, 2.0}) {
            canvas->zoomTo(zoom, QPointF(canvas->width() / 2., canvas->height() / 2.));
            brush(Tool::Brush, 60).opacity = 0.7f;
            QVERIFY2(same("Pinceau"), qPrintable(QString::number(zoom)));
        }
        canvas->zoomTo(1.0, QPointF(canvas->width() / 2., canvas->height() / 2.));
        brush(Tool::Brush, 40).mode = img::BlendMode::Multiply;
        QVERIFY(same("Produit"));
        // Variations : la même graine pour l'aperçu et le clic qui suit
        {
            img::BrushSettings& b = brush(Tool::Brush, 30);
            const img::BrushSettings kept = b;
            b.mode = img::BlendMode::Normal;
            b.scattering.enabled = b.shapeDynamics.enabled = b.colorDynamics.enabled = true;
            b.scattering.scatter.jitter = 2;
            b.scattering.count = 5;
            b.shapeDynamics.size.jitter = 0.8f;
            b.colorDynamics.fgBg.jitter = 1;
            b.colorDynamics.hueJitter = 0.5f;
            for (int i = 0; i < 3; ++i) QVERIFY(same("Variations"));
            b = kept;
        }
        brush(Tool::Pencil, 9);
        QVERIFY(same("Crayon"));
        for (const EraserMode mode : {EraserMode::Brush, EraserMode::Pencil, EraserMode::Block}) {
            brush(Tool::Eraser, 50);
            tools.eraserMode = mode;
            QVERIFY2(same("Gomme"), qPrintable(QString::number(int(mode))));
        }
        tools.eraserMode = EraserMode::Brush;
        // Pixels transparents verrouillés, puis l'arrière-plan : la gomme peint
        s->setSelectedLock(img::LockTransparency, true);
        QVERIFY(same("Gomme, transparence verrouillée"));
        s->setSelectedLock(img::LockTransparency, false);
        s->setActiveLayer(0);
        QVERIFY(same("Gomme, arrière-plan"));
        s->setActiveLayer(1);
        // Sélection adoucie
        s->combineSelection(img::Mask::ellipse(700, 500, 280, 200, 320, 260, true), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        brush(Tool::Brush, 90);
        QVERIFY(same("Sélection"));
        s->deselect();
        // Symétrie
        brush(Tool::Brush, 40);
        QVERIFY(s->newSymmetryPath(img::Symmetry::forDocument(img::SymmetryMode::Dual, 700, 500)));
        QVERIFY(same("Symétrie"));
        QVERIFY(s->disableSymmetry());
        // Une seule couche de couleur ciblée
        s->selectChannel(0, false);
        QVERIFY(same("Couche rouge"));
        s->selectChannel(-1, false);
        // Masque de fusion, couche alpha, mode Masque
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        QVERIFY(s->editingMask());
        tools.foreground = QColor(230, 40, 90); // les masques ont leurs couleurs
        tools.background = QColor(20, 160, 220);
        QVERIFY(same("Masque"));
        brush(Tool::Pencil, 20);
        QVERIFY(same("Crayon sur le masque"));
        // Masques composés : l'aperçu suit le masque choisi, pas le premier
        brush(Tool::Brush, 40);
        QVERIFY(s->addExtraMask());
        QCOMPARE(s->doc().chosenMaskIndex(), 1);
        const uint64_t firstPixels = s->doc().activeLayer()->mask->pixels.revision();
        QVERIFY(same("Second masque"));
        QCOMPARE(s->doc().activeLayer()->mask->pixels.revision(), firstPixels);
        s->chooseMask(0);
        QVERIFY(same("Retour au premier masque"));
        s->chooseMask(1);
        QVERIFY(s->setMaskInverted(true) && s->setMaskOp(img::MaskOp::Exclude));
        QVERIFY(same("Second masque inversé, exclu"));
        s->setEditingMask(false);
        brush(Tool::Brush, 40);
        s->toggleQuickMask();
        tools.foreground = QColor(230, 40, 90); // le mode Masque aussi
        QVERIFY(same("Mode Masque"));
        s->toggleQuickMask();
        // Vue tournée
        canvas->setViewAngle(30);
        QVERIFY(same("Vue tournée"));
        canvas->setViewAngle(0);
        // Styles : l'ombre suit
        {
            auto style = std::make_shared<img::LayerStyle>();
            style->items = {img::defaultEffect(img::FxKind::DropShadow)};
            s->doc().layer(1).style = style;
            s->notifyPixels(s->docRect());
            s->commit(QStringLiteral("Ombre"));
            QVERIFY(same("Ombre portée"));
            s->undo();
        }
        s->setUnsaved(false);
    }

    // Le même, pour les outils qui recopient ou retouchent les pixels
    void brushResultPreviewRetouch_data() { brushResultPreview_data(); }
    void brushResultPreviewRetouch()
    {
        QFETCH(int, depth);
        MainWindow w;
        w.resize(1240, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = resultPreviewDocument(w, depth);
        QTRY_VERIFY(canvas->width() > 100);
        ResultPreview t{w, canvas};
        Session* s = t.s;
        ToolState& tools = w.tools();
        tools.foreground = QColor(230, 40, 90);
        canvas->zoomTo(1.0, QPointF(canvas->width() / 2., canvas->height() / 2.));
        const auto same = [&](const QString& what, bool paints = true, Qt::KeyboardModifiers mods = {}) {
            const QString why = t.check({341.3, 262.7}, paints, mods);
            if (!why.isEmpty()) qWarning().noquote() << what << ':' << why;
            return why.isEmpty();
        };
        const auto brush = [&](Tool tool, float size) -> img::BrushSettings& {
            w.setTool(tool);
            img::BrushSettings& b = tools.activeBrush();
            b.size = size;
            b.hardness = 0.5f;
            return b;
        };
        for (const Tool tool : {Tool::Dodge, Tool::Burn, Tool::Sponge, Tool::Blur, Tool::Sharpen, Tool::ColorReplacement}) {
            if (tool == Tool::ColorReplacement && depth == 32) continue; // refusé
            brush(tool, 70);
            QVERIFY(same(toolShortName(tool)));
        }
        brush(Tool::Dodge, 70);
        QVERIFY(same(QStringLiteral("Alt + Densité"), true, Qt::AltModifier));
        for (const Tool tool : {Tool::Blur, Tool::Sharpen}) { // tous les calques
            brush(tool, 60);
            tools.retouchSettings(tool).allLayers = true;
            QVERIFY(same(toolShortName(tool) + QStringLiteral(", tous les calques")));
            tools.retouchSettings(tool).allLayers = false;
        }
        // Le Doigt ne change rien au premier point ; la peinture au doigt, si
        brush(Tool::Smudge, 50);
        tools.retouchSettings(Tool::Smudge).retouch.fingerPainting = true;
        QVERIFY(same(QStringLiteral("Doigt")));
        tools.retouchSettings(Tool::Smudge).retouch.fingerPainting = false;
        // Tampon et Correcteur : calque actif, tous les calques, source tournée, non aligné
        CloneSlot& slot = tools.clone.slot();
        slot.source = QPointF(120.4, 90.2);
        slot.owner = s;
        for (const Tool tool : {Tool::CloneStamp, Tool::Healing}) {
            for (const CloneSample sample : {CloneSample::Current, CloneSample::CurrentAndBelow, CloneSample::All}) {
                brush(tool, 60);
                tools.clone.sample = tools.heal.sample = sample;
                tools.clone.aligned = tools.heal.aligned = false;
                QVERIFY(same(toolShortName(tool) + QString::number(int(sample))));
            }
            slot.rotation = 25;
            slot.width = 60;
            QVERIFY(same(toolShortName(tool) + QStringLiteral(" transformé")));
            slot.rotation = 0;
            slot.width = 100;
            tools.clone.sample = tools.heal.sample = CloneSample::Current;
            // Le clic garde le décalage, l'aperçu non
            tools.clone.aligned = tools.heal.aligned = true;
            QVERIFY(same(toolShortName(tool) + QStringLiteral(" aligné")));
        }
        tools.heal.usePattern = true;
        QVERIFY(same(QStringLiteral("Correcteur, motif")));
        tools.heal.usePattern = false;
        // Tampon de motif
        for (const bool aligned : {true, false})
            for (const bool impression : {false, true}) {
                brush(Tool::PatternStamp, 60);
                tools.patternAligned = aligned;
                tools.patternImpressionist = impression;
                tools.patternScale = aligned ? 100 : 70;
                QVERIFY(same(QStringLiteral("Tampon de motif %1 %2").arg(aligned).arg(impression)));
            }
        // Forme d'historique et gomme vers l'historique : l'état « Fond », puis un changement
        QVERIFY(s->setHistorySource(s->history().index()));
        s->doc().layer(1).pixels.fillRect({200, 150, 200, 150}, {0, 128, 0, 128});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Aplat"));
        brush(Tool::HistoryBrush, 60);
        QVERIFY(same(QStringLiteral("Forme d'historique")));
        brush(Tool::Eraser, 60);
        tools.eraseToHistory = true;
        QVERIFY(same(QStringLiteral("Gomme vers l'historique")));
        tools.eraseToHistory = false;
        s->setUnsaved(false);
    }

    // Les outils dont le résultat vient d'un calcul plus long, ou d'un calque que l'appui crée, et la ligne de Maj + clic
    void brushResultPreviewMore_data() { brushResultPreview_data(); }
    void brushResultPreviewMore()
    {
        QFETCH(int, depth);
        MainWindow w;
        w.resize(1240, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = resultPreviewDocument(w, depth);
        QTRY_VERIFY(canvas->width() > 100);
        ResultPreview t{w, canvas};
        Session* s = t.s;
        ToolState& tools = w.tools();
        tools.foreground = QColor(230, 40, 90);
        tools.background = QColor(20, 160, 220);
        canvas->zoomTo(1.0, QPointF(canvas->width() / 2., canvas->height() / 2.));
        const auto same = [&](const QString& what, bool paints = true, Qt::KeyboardModifiers mods = {}) {
            const QString why = t.check({341.3, 262.7}, paints, mods);
            if (!why.isEmpty()) qWarning().noquote() << what << ':' << why;
            return why.isEmpty();
        };
        const auto brush = [&](Tool tool, float size) -> img::BrushSettings& {
            w.setTool(tool);
            img::BrushSettings& b = tools.activeBrush();
            b.size = size;
            b.hardness = 0.5f;
            return b;
        };
        // Correcteur localisé : les trois types, tous les calques, Remplacer
        for (const img::SpotType type : {img::SpotType::ContentAware, img::SpotType::CreateTexture, img::SpotType::ProximityMatch})
            for (const bool all : {false, true}) {
                brush(Tool::SpotHealing, 24);
                tools.spotHeal.type = type;
                tools.spotHeal.allLayers = all;
                tools.spotHeal.replace = all && type == img::SpotType::ProximityMatch;
                QVERIFY(same(QStringLiteral("Correcteur localisé %1 %2").arg(int(type)).arg(all)));
            }
        tools.spotHeal = {};
        // Un trou trop grand : rien, plutôt qu'une attente. Le calcul est abandonné à temps
        brush(Tool::SpotHealing, 900);
        t.enter(t.view({300, 200}));
        t.send(QEvent::MouseMove, t.view({302, 201}));
        QVERIFY(QTest::qWaitFor([&] { return canvas->brushResultShown(); }, 3000));
        {
            const ResultPreview::Picture shown = t.picture();
            t.leave();
            QVERIFY(shown == t.picture());
        }
        // Pinceau mélangeur : la charge ne bouge pas avant le clic
        for (const bool all : {false, true}) {
            brush(Tool::MixerBrush, 50);
            tools.mixerSampleAll = all;
            tools.mixer.cleanAfterStroke = !all;
            QVERIFY(same(QStringLiteral("Mélangeur %1").arg(all)));
        }
        tools.mixerSampleAll = false;
        // Gomme d'arrière-plan, sur un calque puis sur l'arrière-plan, qui n'en devient un qu'au clic
        s->doc().layer(0).background = true;
        s->commit(QStringLiteral("Arrière-plan"));
        for (const int layer : {1, 0}) {
            if (depth == 32) break; // refusée
            s->setActiveLayer(layer);
            brush(Tool::BackgroundEraser, 60);
            QVERIFY(same(QStringLiteral("Gomme d'arrière-plan %1").arg(layer)));
            QCOMPARE(s->doc().layer(0).background, true);
        }
        s->setActiveLayer(1);
        // Forme d'historique artistique, refusée en 16 et 32 bits
        if (depth == 8) {
            QVERIFY(s->setHistorySource(s->history().index()));
            s->doc().layer(1).pixels.fillRect({200, 150, 300, 200}, {0, 128, 0, 128});
            s->notifyPixels(s->docRect());
            s->commit(QStringLiteral("Aplat"));
            for (const img::ArtStyle style : {img::ArtStyle::TightShort, img::ArtStyle::LooseCurlLong}) {
                brush(Tool::ArtHistoryBrush, 14);
                tools.artStyle = style;
                QVERIFY(same(QStringLiteral("Historique artistique %1").arg(int(style))));
            }
            QVERIFY(same(QStringLiteral("Historique artistique, Maj"), true, Qt::ShiftModifier));
        }
        // Maj : une ligne depuis la fin du trait précédent
        const auto line = [&](Tool tool, const QString& what) {
            brush(tool, 30);
            const QPointF from = t.view({190.2, 180.6});
            t.enter(from);
            t.send(QEvent::MouseMove, from);
            t.send(QEvent::MouseButtonPress, from);
            t.send(QEvent::MouseButtonRelease, from);
            QCoreApplication::processEvents();
            return same(what + QStringLiteral(", ligne"), true, Qt::ShiftModifier);
        };
        tools.clone.slot().source = QPointF(120.4, 90.2);
        tools.clone.slot().owner = s;
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::Dodge, Tool::Blur, Tool::CloneStamp, Tool::Healing, Tool::SpotHealing, Tool::MixerBrush, Tool::BackgroundEraser})
            if (CanvasWidget::formatRefusal(tool, s->doc().color.format).isEmpty()) QVERIFY(line(tool, toolShortName(tool)));
        // Pinceau de réglage : le calque que l'appui crée, avec et sans sélection, puis le masque d'un calque du même réglage
        const auto entry = [&](img::Adjustment::Kind kind) { tools.adjustmentBrush.entry = adjustmentBrushEntryOf(kind); };
        const int layers = s->doc().layerCount();
        for (const auto kind : {img::Adjustment::Kind::HueSaturation, img::Adjustment::Kind::Levels, img::Adjustment::Kind::Grain}) {
            if (depth == 32 && kind == img::Adjustment::Kind::Grain) continue;
            brush(Tool::AdjustmentBrush, 80);
            entry(kind);
            QVERIFY2(same(QStringLiteral("Réglage")), qPrintable(QString::number(int(kind))));
            QCOMPARE(s->doc().layerCount(), layers);
        }
        entry(img::Adjustment::Kind::Levels);
        s->combineSelection(img::Mask::ellipse(700, 500, 280, 200, 320, 260, true), img::Mask::Op::Replace, QStringLiteral("Sélection"));
        QVERIFY(same(QStringLiteral("Réglage, sélection")));
        s->deselect();
        // La couleur ne change qu'à l'appui
        tools.foreground = QColor(230, 40, 90);
        t.enter(t.view({300, 200}));
        t.send(QEvent::MouseMove, t.view({302, 201}));
        QTRY_VERIFY(canvas->brushResultShown());
        QCOMPARE(tools.foreground, QColor(230, 40, 90));
        t.send(QEvent::MouseButtonPress, t.view({150, 150}));
        t.send(QEvent::MouseButtonRelease, t.view({150, 150}));
        QCOMPARE(s->doc().layerCount(), layers + 1);
        entry(img::Adjustment::Kind::Levels);
        QVERIFY(same(QStringLiteral("Réglage, même calque")));
        tools.adjustmentBrush.subtract = true;
        s->doc().layer(s->doc().active()).mask = img::LayerMask(255);
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Masque"));
        QVERIFY(same(QStringLiteral("Réglage, soustraire")));
        QVERIFY(line(Tool::AdjustmentBrush, QStringLiteral("Réglage")));
        s->setUnsaved(false);
    }

    // Le masque filtrant d'un objet dynamique : le clic ne change que le dosage de ses filtres
    void brushResultPreviewFilterMask_data()
    {
        QTest::addColumn<int>("depth");
        QTest::addColumn<QSize>("size");
        for (int depth : {8, 16, 32})
            for (const QSize size : {QSize(500, 400), QSize(900, 700)}) // de part et d'autre du calcul dans un autre fil
                QTest::newRow(qPrintable(QStringLiteral("%1 bits, %2").arg(depth).arg(size.width()))) << depth << size;
    }
    void brushResultPreviewFilterMask()
    {
        QFETCH(int, depth);
        QFETCH(QSize, size);
        MainWindow w;
        w.resize(1240, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = resultPreviewDocument(w, depth, size);
        QTRY_VERIFY(canvas->width() > 100);
        ResultPreview t{w, canvas};
        Session* s = t.s;
        ToolState& tools = w.tools();
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        w.command(QStringLiteral("filter.blur.average"))->trigger();
        QTRY_VERIFY(!s->isLate());
        QVERIFY(s->doc().activeLayer()->smart && s->doc().activeLayer()->smart->filterMask);
        s->setEditingFilterMask(true);
        QVERIFY(s->editingFilterMask());
        tools.foreground = QColor(40, 40, 40);
        img::FillOptions half;
        half.opacity = 0.5f;
        QVERIFY(s->fill({0, 0, 0, 255}, half, QStringLiteral("Remplir")));
        canvas->zoomTo(1.0, QPointF(canvas->width() / 2., canvas->height() / 2.));
        for (const Tool tool : {Tool::Brush, Tool::Eraser, Tool::Dodge}) {
            w.setTool(tool);
            tools.activeBrush().size = 60;
            tools.background = QColor(90, 90, 90);
            QString why;
            // Les filtres d'un grand document se calculent d'abord dans leur fil : pas d'aperçu avant
            for (int i = 0; i < 20 && (why = t.check({241.3, 162.7})) == QLatin1String("pas d'aperçu"); ++i) QTest::qWait(100);
            QVERIFY2(why.isEmpty(), qPrintable(toolShortName(tool) + QStringLiteral(" : ") + why));
            QVERIFY(s->editingFilterMask());
        }
        s->setUnsaved(false);
    }

    // Le titre de l'onglet : le masque filtrant ciblé, et aucun nom quand plusieurs calques sont choisis (PhotoCraft #28512)
    void tabTitleFilterMask()
    {
        for (const auto sample : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            MainWindow w;
            w.show();
            Session* s = w.newDocument(60, 40, false)->session();
            QVERIFY(s->fill({200, 40, 40, 255}, {}, QStringLiteral("Remplir")));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            w.command(QStringLiteral("filter.blur.average"))->trigger();
            QTRY_VERIFY(!s->isLate());
            QVERIFY(s->doc().activeLayer()->smart && s->doc().activeLayer()->smart->filterMask);
            s->doc().color.format.sample = sample;
            QTabWidget* tabs = w.findChild<QTabWidget*>();
            const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
            const QString depth = QString::number(img::sampleBytes(sample) * 8);
            s->setEditingFilterMask(true);
            const QString named = title();
            QCOMPARE(named.contains(QStringLiteral(", Masque filtrant/") + depth + QLatin1Char(')')), sample != img::SampleType::F32);
            QVERIFY(!named.contains(QStringLiteral("Masque de fusion")));
            s->setEditingFilterMask(false);
            QVERIFY(title().contains(QStringLiteral(", RVB/") + depth));
            s->addLayer();
            const int top = s->doc().active();
            s->setLayerSelection({top - 1, top}, top);
            QVERIFY(title().contains(QStringLiteral("(RVB/") + depth));
            s->setLayerSelection({top}, top);
            QVERIFY(title().contains(QStringLiteral(", RVB/") + depth));
            s->setUnsaved(false);
        }
    }

    // L'arrière-plan n'est nommé que parmi d'autres calques, sans couche ciblée (PhotoCraft #27816)
    void tabTitleBackground()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        Session* s = w.newDocument(60, 40, true)->session();
        QTabWidget* tabs = w.findChild<QTabWidget*>();
        const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
        const QString name = QString::fromStdString(s->doc().layer(0).name);
        QVERIFY(s->doc().layer(0).background);
        QVERIFY2(title().contains(QStringLiteral("% (RVB/8)")), qPrintable(title()));
        s->addLayer();
        QVERIFY2(title().contains(QStringLiteral("(Calque 1, RVB/8)")), qPrintable(title()));
        s->setActiveLayer(0);
        QVERIFY2(title().contains(QStringLiteral("(%1, RVB/8)").arg(name)), qPrintable(title()));
        QTest::keyClick(w.currentCanvas(), Qt::Key_3, Qt::ControlModifier);
        QTRY_COMPARE(int(s->colorTarget()), 1);
        QVERIFY2(title().contains(QStringLiteral("% (Rouge/8)")), qPrintable(title()));
        s->setUnsaved(false);
    }

    // Hors du RVB : les pixels prennent leurs valeurs exactes, ou une entrée de la table, au clic
    void brushResultPreviewModes_data()
    {
        QTest::addColumn<QString>("mode");
        for (const char* mode : {"grayscale", "cmyk", "lab", "indexedColor", "bitmap"}) QTest::newRow(mode) << QString::fromLatin1(mode);
    }
    void brushResultPreviewModes()
    {
        QFETCH(QString, mode);
        MainWindow w;
        w.resize(1240, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = resultPreviewDocument(w, 8);
        QTRY_VERIFY(canvas->width() > 100);
        ResultPreview t{w, canvas};
        Session* s = t.s;
        ToolState& tools = w.tools();
        // En Bitmap, la couleur est noire ou blanche au seuil de 50 % (PhotoCraft #17601) : claire, elle se voit sur l'aplat noir
        tools.foreground = mode == QLatin1String("bitmap") ? QColor(250, 235, 240) : QColor(230, 40, 90);
        QTimer boxes; // les questions des conversions
        boxes.callOnTimeout(&w, [] {
            if (auto* ask = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) ask->defaultButton() ? ask->defaultButton()->click() : ask->buttons().first()->click();
            else if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->accept();
        });
        boxes.start(30);
        w.command(QStringLiteral("layer.flattenImage"))->trigger();
        if (mode == QLatin1String("bitmap")) w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        w.command(QStringLiteral("image.mode.") + mode)->trigger();
        // Le minuteur reste en marche : la question peut venir après un calcul, et la conversion finir après sa boîte
        QTRY_VERIFY_WITH_TIMEOUT(!QApplication::activeModalWidget() && s->doc().color.format.mode != img::ColorMode::Rgb, 10000 * kPatience);
        boxes.stop();
        s->finishLate();
        QVERIFY(s->setHistorySource(s->history().index()));
        const bool table = mode == QLatin1String("indexedColor") || mode == QLatin1String("bitmap");
        s->doc().layer(0).pixels.fillRect({200, 150, 200, 150}, table ? img::Rgba8{0, 0, 0, 255} : img::Rgba8{90, 90, 90, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Aplat"));
        canvas->zoomTo(1.0, QPointF(canvas->width() / 2., canvas->height() / 2.));
        int shown = 0;
        for (const Tool tool : {Tool::Brush, Tool::Pencil, Tool::Eraser, Tool::HistoryBrush, Tool::PatternStamp, Tool::Dodge, Tool::CloneStamp, Tool::SpotHealing, Tool::MixerBrush, Tool::BackgroundEraser,
                                Tool::ArtHistoryBrush, Tool::AdjustmentBrush}) {
            if ((tool == Tool::AdjustmentBrush || tool == Tool::ArtHistoryBrush) && mode == QLatin1String("indexedColor")) continue; // refusés
            if (tool == Tool::AdjustmentBrush && mode == QLatin1String("bitmap")) continue; // Lumière n'y change ni le noir ni le blanc
            if (!CanvasWidget::formatRefusal(tool, s->doc().color.format).isEmpty()) continue;
            w.setTool(tool);
            tools.clone.slot().source = QPointF(90, 60);
            tools.clone.slot().owner = s;
            img::BrushSettings& b = tools.activeBrush();
            b.size = 40;
            b.hardness = 0.5f;
            if (tool == Tool::HistoryBrush) b.flow = 0.6f; // en Couleurs indexées et en Bitmap, un clic simple ignore le flux
            if (tool == Tool::Eraser) tools.background = QColor(250, 250, 250);
            // Le Correcteur localisé ne change rien au milieu d'un aplat
            const QString why = t.check(tool == Tool::SpotHealing ? QPointF(120.3, 90.7) : QPointF(341.3, 262.7));
            QVERIFY2(why.isEmpty(), qPrintable(toolShortName(tool) + QStringLiteral(" : ") + why));
            ++shown;
        }
        QVERIFY(shown >= 3);
        s->setUnsaved(false);
    }

    // Quand il se montre, quand il s'en va, et ce qu'il ne refait pas
    void brushResultPreviewLeaves()
    {
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("prefs/brushResultPreview")); });
        MainWindow w;
        w.resize(1240, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = resultPreviewDocument(w, 8);
        QTRY_VERIFY(canvas->width() > 100);
        ResultPreview t{w, canvas};
        Session* s = t.s;
        w.tools().foreground = QColor(230, 40, 90);
        w.setTool(Tool::Brush);
        w.tools().activeBrush().size = 60;
        canvas->zoomTo(1.0, QPointF(canvas->width() / 2., canvas->height() / 2.));
        const QPointF at = t.view({300, 220});
        QCoreApplication::processEvents();
        t.enter(at);
        t.send(QEvent::MouseMove, at + QPointF(1, 0));
        const ResultPreview::Picture plain = [&] {
            t.leave();
            return t.picture();
        }();
        const auto shows = [&] {
            t.enter(at);
            t.send(QEvent::MouseMove, at + QPointF(2, 1));
            t.send(QEvent::MouseMove, at);
            return QTest::qWaitFor([&] { return canvas->brushResultShown(); }, 5000) && t.picture() != plain;
        };
        const auto stays = [&](int ms = 150) { // sans aperçu
            QTest::qWait(ms);
            return !canvas->brushResultShown() && t.picture() == plain;
        };
        QVERIFY(shows());
        // Le pointeur sort
        t.leave();
        QVERIFY(!canvas->brushResultShown() && t.picture() == plain);
        QVERIFY(stays());
        // Un panoramique, puis un clic : rien avant que le pointeur bouge
        QVERIFY(shows());
        QMouseEvent pan(QEvent::MouseButtonPress, at, canvas->mapToGlobal(at), Qt::MiddleButton, Qt::MiddleButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &pan);
        QVERIFY(!canvas->brushResultShown() && t.picture() == plain);
        QMouseEvent panned(QEvent::MouseButtonRelease, at, canvas->mapToGlobal(at), Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &panned);
        QVERIFY(stays());
        // Alt prélève une couleur, Ctrl déplace
        for (const auto& [key, mod] : {std::pair(Qt::Key_Alt, Qt::AltModifier), std::pair(Qt::Key_Control, Qt::ControlModifier)}) {
            QVERIFY(shows());
            QTest::keyPress(canvas, key, mod);
            QVERIFY(stays());
            QTest::keyRelease(canvas, key);
            QTRY_VERIFY(canvas->brushResultShown());
        }
        // La couleur change au clavier : l'aperçu suit sans que le pointeur bouge
        const ResultPreview::Picture pink = t.picture();
        QTest::keyClick(canvas, Qt::Key_X);
        QTRY_VERIFY(canvas->brushResultShown() && t.picture() != pink && t.picture() != plain);
        QTest::keyClick(canvas, Qt::Key_X);
        QTRY_VERIFY(t.picture() == pink);
        // Une boîte ouverte
        {
            QDialog box(&w);
            box.setModal(true);
            box.show();
            QVERIFY(stays());
        }
        // Cibles refusées
        QVERIFY(shows());
        s->setSelectedLock(img::LockPixels, true);
        QCoreApplication::processEvents();
        t.send(QEvent::MouseMove, at + QPointF(3, 0));
        QVERIFY(stays());
        s->setSelectedLock(img::LockPixels, false);
        QCoreApplication::processEvents();
        QVERIFY(shows());
        s->toggleLayerSelected(0); // plusieurs calques choisis : le Pinceau refuse
        QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
        QCoreApplication::processEvents();
        t.send(QEvent::MouseMove, at + QPointF(3, 0));
        QVERIFY(stays());
        s->setActiveLayer(1);
        QCoreApplication::processEvents();
        QVERIFY(shows());
        s->setLayerVisible(1, false);
        QCoreApplication::processEvents();
        t.send(QEvent::MouseMove, at + QPointF(3, 0));
        QTest::qWait(150);
        QVERIFY(!canvas->brushResultShown());
        s->setLayerVisible(1, true);
        QCoreApplication::processEvents();
        QVERIFY(shows());
        // Un autre outil
        w.setTool(Tool::Move);
        t.send(QEvent::MouseMove, at + QPointF(3, 0));
        QVERIFY(stays());
        w.setTool(Tool::Brush);
        QVERIFY(shows());
        // Rien ne se recalcule si rien n'a changé
        const int runs = canvas->brushResultRuns();
        for (int i = 0; i < 5; ++i) {
            canvas->update();
            QTest::qWait(20);
        }
        QCOMPARE(canvas->brushResultRuns(), runs);
        // Les mouvements d'une rafale ne font pas un calcul chacun
        for (int i = 0; i < 200; ++i) t.send(QEvent::MouseMove, at + QPointF(i % 40, i % 7));
        QTRY_VERIFY(canvas->brushResultShown());
        QVERIFY2(canvas->brushResultRuns() - runs < 20, qPrintable(QString::number(canvas->brushResultRuns() - runs)));
        // Réglage coupé
        QTRY_VERIFY(shows());
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false);
        ViewExtras extras = canvas->extras();
        extras.prefs = Preferences::load();
        QVERIFY(!extras.prefs.brushResultPreview);
        canvas->setExtras(extras);
        t.send(QEvent::MouseMove, at + QPointF(3, 0));
        QVERIFY(stays());
        s->setUnsaved(false);
    }


    void smoothedStrokeTail()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().activeBrush();
        b.size = 8;
        const auto alpha = [&](int x) { return int(canvas->session()->doc().activeLayer()->pixels.pixel(x, 100).a); };
        const auto at = [&](double x) { return canvas->fromDoc({x, 100}).toPoint(); };
        const auto stroke = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(40));
            for (int x = 80; x <= 360; x += 40) {
                QTest::qWait(20);
                QTest::mouseMove(canvas, at(x));
            }
        };
        // Sans lissage, l'arrondi seul attendait un point de plus : le trait touche maintenant le pointeur
        b.smoothing = {.enabled = true, .amount = 0};
        stroke();
        QVERIFY(alpha(358) > 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        QVERIFY(alpha(358) > 0);
        canvas->session()->undo();
        QCOMPARE(alpha(200), 0);
        // Après une pause, l'arc en attente est tracé : le premier mouvement qui suit se voit tout de suite lui aussi
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40));
        QTest::qWait(20);
        QTest::mouseMove(canvas, at(200));
        QTest::qWait(120);
        QTest::mouseMove(canvas, at(360));
        QVERIFY(alpha(358) > 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        canvas->session()->undo();
        QCOMPARE(alpha(200), 0);
        // « Rattraper en fin de trait » : la fin va jusqu'au pointeur
        b.smoothing = {.enabled = true, .amount = 0.5f, .catchUpOnEnd = true};
        stroke();
        QTRY_VERIFY(alpha(358) > 0); // 8 ms plus tard au plus, si la fin vient d'être refaite
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        QVERIFY(alpha(358) > 0);
        canvas->session()->undo();
        // Le pointeur s'arrête juste après une mise à jour, sans rattrapage : la fin le rejoint quand même
        b.smoothing = {.enabled = true, .amount = 0.5f, .catchUp = false, .catchUpOnEnd = true};
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(40));
        QTest::qWait(20);
        QTest::mouseMove(canvas, at(200));
        QTest::mouseMove(canvas, at(280));
        QTest::mouseMove(canvas, at(360));
        QTRY_VERIFY(alpha(358) > 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        canvas->session()->undo();
        // Sinon le pinceau reste en retard, et relâcher n'ajoute rien
        b.smoothing = {.enabled = true, .amount = 0.5f, .catchUp = false};
        stroke();
        QCOMPARE(alpha(358), 0);
        const auto row = [&] {
            std::vector<int> v;
            for (int x = 0; x < 400; ++x) v.push_back(alpha(x));
            return v;
        };
        const std::vector<int> held = row();
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        QVERIFY(row() == held);
        canvas->session()->undo();
        QCOMPARE(alpha(60), 0);
    }

    // Pinceau mélangeur : la fin provisoire du trait lissé se voit pendant le geste, et rien d'elle n'entre dans la suite
    void mixerStrokeTail()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, true);
        QTRY_VERIFY(canvas->width() > 100);
        auto* session = canvas->session();
        for (int x = 0; x < 400; x += 40) session->doc().layer(0).pixels.fillRect({x, 0, 40, 200}, x / 40 % 2 ? img::Rgba8{255, 0, 0, 255} : img::Rgba8{0, 0, 255, 255});
        session->notifyPixels(session->docRect());
        session->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::MixerBrush);
        w.tools().foreground = QColor(80, 160, 40);
        img::BrushSettings& b = w.tools().mixerBrush;
        b.size = 12;
        b.hardness = 1;
        w.tools().mixer = {.wet = 0.5f, .load = 0.5f, .mix = 0.5f, .flow = 1.0f};
        const auto row = [&] {
            std::vector<std::array<int, 3>> v;
            for (int x = 0; x < 400; ++x) {
                const auto c = session->doc().layer(0).pixels.pixel(x, 100);
                v.push_back({c.r, c.g, c.b});
            }
            return v;
        };
        const std::vector<std::array<int, 3>> bare = row();
        const auto at = [&](double x) { return canvas->fromDoc({x, 100}).toPoint(); };
        const auto stroke = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(40));
            for (int x = 80; x <= 360; x += 40) {
                QTest::qWait(20);
                QTest::mouseMove(canvas, at(x));
            }
        };
        // Sans rattrapage le pinceau reste en retard, et relâcher n'ajoute rien à ce qui se voyait
        b.smoothing = {.enabled = true, .amount = 0.5f, .catchUp = false};
        stroke();
        QTest::qWait(120); // le pointeur arrêté : l'arc en attente est tracé, la fin est à jour du dernier point
        QVERIFY(row()[356] == bare[356]);
        QVERIFY(row()[100] != bare[100]);
        const std::vector<std::array<int, 3>> late = row();
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        QVERIFY(row() == late);
        session->undo();
        QVERIFY(row() == bare);
        int reached = 399; // où le pinceau en retard s'est arrêté
        while (reached > 0 && late[reached] == bare[reached]) --reached;
        QVERIFY(reached > 200 && reached < 340);
        // « Rattraper en fin de trait » : la fin va jusqu'au pointeur pendant le geste
        b.smoothing = {.enabled = true, .amount = 0.5f, .catchUp = false, .catchUpOnEnd = true};
        stroke();
        QTRY_VERIFY(row()[356] != bare[356]);
        // Le pointeur arrêté, l'arc en attente est tracé pour de bon : la fin reste montrée jusqu'au pointeur
        const std::vector<std::array<int, 3>> moving = row();
        QTest::qWait(120);
        QVERIFY(row()[356] != bare[356]);
        QVERIFY(row() == moving);
        // Relâcher peint pour de bon ce que la fin montrait
        const std::vector<std::array<int, 3>> held = row();
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
        QVERIFY(row() == held);
        // Les fins montrées à chaque mouvement n'ont ni usé la charge de la forme ni changé ce qu'elle ramasse : avant
        // l'endroit où le pinceau en retard s'était arrêté, le trait est le même que sans rattrapage
        for (int x = 0; x < reached - 2 * int(b.size); ++x) QVERIFY2(held[x] == late[x], qPrintable(QString::number(x)));
        session->undo();
        QVERIFY(row() == bare);
    }

    // Pinceau mélangeur au-delà de 1 024 px : un tampon prend trop de temps pour suivre la souris, le trait se peint au
    // relâchement, le même que s'il s'était peint pendant le geste ; un calque verrouillé refuse dès l'appui (PhotoCraft)
    void mixerLargeTipWaitsForRelease()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 100, true);
        QTRY_VERIFY(canvas->width() > 100);
        auto* s = canvas->session();
        img::Document& d = s->doc();
        for (int x = 0; x < 300; x += 50) d.layer(0).pixels.fillRect({x, 0, 50, 100}, x / 50 % 2 ? img::Rgba8{255, 0, 0, 255} : img::Rgba8{0, 0, 255, 255});
        s->notifyPixels(s->docRect());
        s->commit(QStringLiteral("Remplir"));
        w.setTool(Tool::MixerBrush);
        w.tools().foreground = QColor(80, 160, 40);
        w.tools().mixer = {.wet = 0.5f, .load = 0.5f, .mix = 0.5f, .flow = 0.5f};
        img::BrushSettings& b = w.tools().mixerBrush;
        b.hardness = 1;
        b.smoothing = {.enabled = false};
        const auto row = [&] {
            std::vector<uint32_t> v;
            for (int x = 0; x < 300; ++x) {
                const auto c = d.layer(0).pixels.pixel(x, 50);
                v.push_back(uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b);
            }
            return v;
        };
        const auto at = [&](double x) { return canvas->fromDoc({x, 50}).toPoint(); };
        const std::vector<uint32_t> bare = row();
        const int steps = s->history().index();
        for (const float size : {1024.0f, 1100.0f}) {
            b.size = size;
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(20));
            QTest::mouseMove(canvas, at(150));
            QTest::mouseMove(canvas, at(280));
            QCOMPARE(row() == bare, size > 1024);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(280));
            QVERIFY(row() != bare);
            QCOMPARE(s->history().index(), steps + 1);
            // Le même trait, posé d'un coup par le moteur
            const std::vector<uint32_t> painted = row();
            img::Plane alone;
            for (int x = 0; x < 300; x += 50) alone.pixels.fillRect({x, 0, 50, 100}, x / 50 % 2 ? img::Rgba8{255, 0, 0, 255} : img::Rgba8{0, 0, 255, 255});
            const img::Mask none;
            img::MixerState load;
            load.beginStroke({80 / 255.0f, 160 / 255.0f, 40 / 255.0f, 1});
            img::MixerStroke stroke(alone, nullptr, b, w.tools().mixer, load, {0, 0, 300, 100}, none, false);
            const auto doc = [&](double x) { return canvas->toDoc(at(x)); };
            stroke.begin(float(doc(20).x()), float(doc(20).y()));
            for (const double x : {150.0, 280.0}) stroke.lineTo(float(doc(x).x()), float(doc(x).y()));
            for (int x = 0; x < 300; ++x) {
                const auto c = alone.pixels.pixel(x, 50);
                QCOMPARE(painted[size_t(x)], uint32_t(c.r) << 16 | uint32_t(c.g) << 8 | c.b);
            }
            s->undo();
            QVERIFY(row() == bare);
        }
        // Alt + clic : l'image sous la pointe jusqu'à 1 024 px ; au-delà, seulement une couleur unie (PhotoCraft)
        const auto load = [&](double x) {
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(x));
            QTest::keyRelease(canvas, Qt::Key_Alt, Qt::NoModifier);
        };
        img::MixerState& state = w.tools().mixerState;
        w.tools().mixerSolidOnly = false;
        b.size = 1025;
        const auto same = [before = state](const img::MixerState& now) { return now.reservoir == before.reservoir && now.tip == before.tip && now.sampledOver == before.sampledOver; };
        QSignalSpy said(canvas, &CanvasWidget::message);
        load(75);
        QVERIFY(same(state) && s->history().index() == steps && said.count() == 1);
        w.tools().mixerSolidOnly = true;
        load(75);
        QVERIFY(state.reservoir && s->history().index() == steps + 1);
        w.tools().mixerSolidOnly = false;
        b.size = 1024;
        load(125);
        QVERIFY(!state.tip.empty() && s->history().index() == steps + 2);
        s->undo();
        s->undo();
        // Verrouillé : refusé à l'appui, sans état d'historique
        d.layer(0).locks |= img::LockAll;
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(20));
        QVERIFY(!canvas->isStroking());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(20));
        QVERIFY(row() == bare && s->history().index() == steps);
        s->setUnsaved(false);
    }

    void brushLeash()
    {
        QSettings().remove(QStringLiteral("prefs/showBrushLeash"));
        QSettings().remove(QStringLiteral("prefs/brushLeashColor"));
        const auto forget = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/showBrushLeash"));
            QSettings().remove(QStringLiteral("prefs/brushLeashColor"));
        });
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 200, false);
        QTRY_VERIFY(canvas->width() > 100);
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().activeBrush();
        b.size = 8;
        b.smoothing = {.enabled = true, .amount = 0.8f};
        const auto at = [&](double x) { return canvas->fromDoc({x, 100}).toPoint(); };
        // Points roses (la corde, adoucie, sur l'image) pendant un trait tenu, puis part peinte juste avant le pointeur
        const auto seen = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(40));
            for (int x = 80; x <= 360; x += 40) QTest::mouseMove(canvas, at(x));
            const QImage view = canvasView(canvas);
            const int painted = canvas->session()->doc().activeLayer()->pixels.pixel(350, 100).a;
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(360));
            canvas->session()->undo();
            int n = 0;
            for (int y = 0; y < view.height(); ++y)
                for (int x = 0; x < view.width(); ++x)
                    if (const QColor c = view.pixelColor(x, y); c.red() > c.green() + 50 && c.blue() > c.green() + 50) ++n;
            return std::pair{n, painted};
        };
        const auto [hidden, ahead] = seen();
        QCOMPARE(hidden, 0);
        QCOMPARE(ahead, 0); // en retard, corde ou pas
        b.smoothing.pulledString = true;
        QVERIFY(seen().first > 20);
        b.smoothing.pulledString = false;
        // Préférences › Curseurs
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* box = dlg->findChild<QCheckBox*>(QStringLiteral("showBrushLeash"));
            if (box && !box->isChecked()) box->setChecked(true);
            dlg->accept();
        });
        w.command(QStringLiteral("edit.preferences.cursors"))->trigger();
        QVERIFY(Preferences::load().showBrushLeash);
        QVERIFY(seen().first > 20);
    }

    // Mode « Derrière » du Tampon de duplication et de la Forme d'historique : seuls les pixels transparents sont peints
    void behindCloneAndHistory()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(100, 60, false);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const img::Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255};
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        d.layer(0).pixels.fillRect({0, 0, 30, 60}, red);
        d.layer(0).pixels.fillRect({60, 0, 10, 60}, blue);
        s->notifyPixels(QRect(0, 0, 100, 60));
        // La liste du Tampon propose « Derrière », pas « Effacer »
        w.setTool(Tool::CloneStamp);
        w.tools().clone.brush.size = 16;
        w.tools().clone.brush.hardness = 1;
        w.tools().clone.brush.mode = img::BlendMode::Behind;
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(14, 30));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(60, 30)); // à cheval sur le bleu et le vide
        QVERIFY(d.layer(0).pixelAt(56, 30) == red);
        QVERIFY(d.layer(0).pixelAt(63, 30) == blue);
        w.tools().clone.brush.mode = img::BlendMode::Normal;
        // Forme d'historique : l'instantané (transparent) ne passe sous rien ; repris d'un état peint, il remplit le vide
        w.setTool(Tool::HistoryBrush);
        w.tools().historyBrush.size = 16;
        w.tools().historyBrush.hardness = 1;
        w.tools().historyBrush.mode = img::BlendMode::Behind;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 30));
        QVERIFY(d.layer(0).pixelAt(10, 30) == red); // en mode Normal, il aurait effacé
        w.tools().historyBrush.mode = img::BlendMode::Normal;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 30));
        QCOMPARE(int(d.layer(0).pixelAt(10, 30).a), 0);
        // Pièce : une zone vide est refusée, une zone qui touche un pixel visible ne l'est pas
        s->combineSelection(img::Mask::rect(100, 60, {80, 10, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->patchAreaEmpty({}));
        QVERIFY(!s->patchAreaEmpty({-15, 0}));
    }

    // Outil Déplacement (PhotoCraft 3509b855ee, f1a96f1c74, 2baad43412, 99cb341cbf) : rectangle de choix de calques, Ctrl
    // depuis un autre outil, arrière-plan tiré
    // Survol et limites de l'outil Déplacement (PhotoCraft #11381, #18432, #18433)
    void moveHoverBounds()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(64, 64, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto hover = [&](double x, double y, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = canvas->fromDoc({x, y});
            QMouseEvent move(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::NoButton, mods);
            QEnterEvent enter(p, p, canvas->mapToGlobal(p));
            QApplication::sendEvent(canvas, &enter);
            QApplication::sendEvent(canvas, &move);
        };
        const auto square = [&](const img::Rect& r) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
            return s->doc().active();
        };
        const int a = square({8, 8, 16, 16}), b = square({0, 0, 32, 32}), top = square({4, 4, 20, 20});
        w.setTool(Tool::Move);
        w.tools().move = {};
        // Le calque actif (en haut) n'est jamais entouré, ni l'arrière-plan
        hover(10.5, 12);
        QCOMPARE(canvas->hoverOutline(), QRect());
        s->setActiveLayer(a);
        hover(10.6, 12);
        QCOMPARE(canvas->hoverOutline(), QRect(4, 4, 20, 20));
        {
            // #18994 : la ligne du calque survolé est teintée dans le panneau Calques ; le trait de 1 px, bleu clair, est
            // posé sur les pixels du bord du calque et ne déborde pas
            auto* panel = w.findChild<LayersPanel*>();
            QApplication::processEvents();
            int tinted = 0;
            for (int r = 0; r < panel->rowCount(); ++r) tinted += panel->rolloverTinted(r);
            QCOMPARE(tinted, 1);
            canvas->zoomTo(4, QPointF(canvas->rect().center()));
            hover(10.6, 12);
            const QImage g = canvasView(canvas);
            const qreal dpr = g.devicePixelRatio();
            const auto at = [&](double x, double y) { return g.pixelColor((canvas->fromDoc({x, y}) * dpr).toPoint()); };
            const QPointF edge = canvas->fromDoc({4, 4});
            const QColor line = g.pixelColor(QPoint(int(std::round(edge.x() * dpr)), int(std::round((edge.y() + 6) * dpr))));
            QCOMPARE(line, QColor(0x4a, 0x84, 0xff));
            QCOMPARE(g.pixelColor(QPoint(int(std::round(edge.x() * dpr)) - 1, int(std::round((edge.y() + 6) * dpr)))), QColor(255, 0, 0)); // rien hors du calque
            QCOMPARE(at(4.6, 6), QColor(255, 0, 0)); // ni à l'intérieur, hors du bord
            canvas->zoomTo(1, QPointF(canvas->rect().center()));
        }
        hover(50, 50);
        QCOMPARE(canvas->hoverOutline(), QRect());
        {
            auto* panel = w.findChild<LayersPanel*>();
            for (int r = 0; r < panel->rowCount(); ++r) QVERIFY(!panel->rolloverTinted(r));
        }
        // Un calque à la position verrouillée est traversé
        s->doc().layer(top).locks = img::LockPosition;
        hover(10.5, 12);
        QCOMPARE(canvas->hoverOutline(), QRect(0, 0, 32, 32));
        s->doc().layer(top).locks = 0;
        hover(10.6, 12);
        // [ : le calque d'en dessous, qu'un clic prend ; parvenu au calque actif, plus rien
        QTest::keyClick(&w, Qt::Key_BracketLeft);
        QCOMPARE(canvas->hoverOutline(), QRect(0, 0, 32, 32));
        QTest::keyClick(&w, Qt::Key_BracketLeft);
        QCOMPARE(canvas->hoverOutline(), QRect());
        hover(16, 16);
        QCOMPARE(canvas->hoverOutline(), QRect(4, 4, 20, 20));
        QTest::keyClick(&w, Qt::Key_BracketLeft);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({16, 16}).toPoint());
        QCOMPARE(s->doc().active(), b);
        // Sans Sélection auto : seulement avec Ctrl, ou avec les contrôles de transformation
        w.tools().move.autoSelect = false;
        hover(12, 12);
        QCOMPARE(canvas->hoverOutline(), QRect());
        hover(12, 12, Qt::ControlModifier);
        QCOMPARE(canvas->hoverOutline(), QRect(4, 4, 20, 20));
        w.tools().move.transformControls = true;
        hover(12, 12);
        QCOMPARE(canvas->hoverOutline(), QRect(4, 4, 20, 20));
        w.tools().move.hoverBounds = false;
        hover(13, 12);
        QCOMPARE(canvas->hoverOutline(), QRect());
        // La ligne survolée du panneau Calques, avec le seul outil Déplacement
        canvas->setPanelHover(a);
        QCOMPARE(canvas->hoverOutline(), QRect(8, 8, 16, 16));
        w.setTool(Tool::Brush);
        hover(14, 12);
        QCOMPARE(canvas->hoverOutline(), QRect());
        canvas->setPanelHover(-1);
        // Un calque pris dans un groupe fermé l'ouvre, sauf si la roue dentée dit non
        w.setTool(Tool::Move);
        w.tools().move = {};
        s->setActiveLayer(top);
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        const int group = s->doc().parentOf(top);
        QVERIFY(group >= 0);
        s->setActiveLayer(a);
        s->setGroupExpanded(group, false);
        w.tools().move.expandGroup = false;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({10, 10}).toPoint());
        QCOMPARE(s->doc().active(), top);
        QVERIFY(!s->doc().layer(group).expanded);
        s->setActiveLayer(a);
        w.tools().move.expandGroup = true;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({10, 10}).toPoint());
        QCOMPARE(s->doc().active(), top);
        QVERIFY(s->doc().layer(group).expanded);
    }

    // Détruite sans avoir été fermée, la fenêtre cache ses vues tant qu'elle existe encore : leurs signaux arrivent chez elle
    void windowDestroyedWhileShown()
    {
        auto* w = new MainWindow;
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w));
        CanvasWidget* c = w->newDocument(100, 60, true);
        QTRY_VERIFY(c->isVisible());
        struct Watch : QObject {
            QObject* window = nullptr;
            QByteArray seen;
            bool eventFilter(QObject*, QEvent* e) override
            {
                if (e->type() == QEvent::Hide && seen.isEmpty()) seen = window->metaObject()->className();
                return false;
            }
        } watch;
        watch.window = w;
        c->installEventFilter(&watch);
        c->session()->setUnsaved(false);
        delete w;
        QCOMPARE(watch.seen, QByteArray("MainWindow"));
    }

    // Une boîte de transformation ouverte grise tout le menu Calque, jusqu'à sa validation ou son annulation (PhotoCraft #27896)
    void layerMenuDuringTransform()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(120, 100, true);
        Session* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({20, 20, 60, 50}, {0, 255, 0, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto live = [&] {
            // Toutes les lignes actives du menu Calque et de ses sous-menus
            QStringList v;
            const std::function<void(const QMenu*)> walk = [&](const QMenu* m) {
                for (const QAction* a : m->actions())
                    if (a->menu()) walk(a->menu());
                    else if (!a->isSeparator() && a->isEnabled()) v << a->text();
            };
            for (const QAction* a : w.menuBar()->actions())
                if (a->menu() && a->text().remove(QLatin1Char('&')) == QStringLiteral("Calque")) walk(a->menu());
            return v;
        };
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        s->setActiveLayer(1);
        QVERIFY(on("layer.duplicate") && on("layer.new.layer") && live().size() > 10);
        for (const bool commit : {false, true}) {
            QVERIFY(c->beginTransform());
            const int states = s->history().count();
            QVERIFY2(live().isEmpty(), qPrintable(live().join(QLatin1String(", "))));
            w.command(QStringLiteral("layer.duplicate"))->trigger();
            QVERIFY(c->isTransforming());
            QCOMPARE(s->history().count(), states);
            if (commit) c->commitTransform();
            else c->cancelTransform();
            QVERIFY(on("layer.duplicate") && on("layer.groupLayers"));
        }
    }

    // Avec une sélection, la boîte et les contrôles de Déplacement sont la sélection, pas les pixels qu'elle contient ; une étape
    // d'action s'y rapporte aussi (PhotoCraft #5297, #21860, #11101, #25466)
    void transformBoxIsTheSelection()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 50);
        Session* s = c->session();
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.transformControls = true;
        const auto frame = [&] {
            const auto r = c->moveControlsRect();
            return r ? QRectF(c->toDoc(r->topLeft()), c->toDoc(r->bottomRight())).toRect() : QRect();
        };
        const auto select = [&](img::Rect r) { s->selectMask(img::Mask::rect(400, 300, r), QStringLiteral("Sélection")); };
        QCOMPARE(frame(), QRect()); // l'Arrière-plan seul
        select({60, 80, 100, 120});
        QCOMPARE(frame(), QRect(60, 80, 100, 120)); // sa partie choisie
        s->deselect();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({100, 100, 100, 60}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        const int layer = s->doc().active();
        QCOMPARE(frame(), QRect(100, 100, 100, 60));
        s->doc().layer(layer).locks = img::LockPosition;
        QCOMPARE(frame(), QRect());
        s->doc().layer(layer).locks = 0;
        s->doc().layer(layer).visible = false;
        QCOMPARE(frame(), QRect());
        s->doc().layer(layer).visible = true;
        select({300, 200, 40, 40}); // rien du calque
        QCOMPARE(frame(), QRect());
        const auto open = [&] {
            select({60, 80, 100, 120});
            QCOMPARE(frame(), QRect(60, 80, 100, 120));
            QVERIFY(c->beginTransform());
            QCOMPARE(w.tools().transform.box, QRectF(60, 80, 100, 120));
        };
        open();
        // Un demi-tour tourne autour du centre de la sélection (110, 140) : 100..160 × 100..160 devient 60..120 × 120..180
        w.tools().transform.angle = 180;
        QVERIFY(c->applyTransform());
        QCOMPARE(s->doc().selection().bounds(), (img::Rect{60, 80, 100, 120}));
        QCOMPARE(s->doc().layer(layer).pixelAt(61, 121).a, uint8_t(255));
        QCOMPARE(s->doc().layer(layer).pixelAt(61, 119).a, uint8_t(0));
        QCOMPARE(s->doc().layer(layer).pixelAt(125, 130).a, uint8_t(0));
        QCOMPARE(s->doc().layer(layer).pixelAt(170, 130).a, uint8_t(255)); // hors de la sélection
        s->undo();
        // Le même demi-tour, rejoué par une étape d'action
        auto* panel = w.findChild<ActionsPanel*>();
        using Op = img::atn::Op;
        img::ActionStep step;
        step.command = "edit.freeTransform";
        step.values = {img::atn::value(Op{.kind = Op::Kind::Transform, .v = {100, 100, 180, 0, 0, 0}})};
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {step}}}}});
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(s->doc().layer(layer).pixelAt(61, 121).a, uint8_t(255));
        QCOMPARE(s->doc().layer(layer).pixelAt(61, 119).a, uint8_t(0));
        s->undo();
        panel->setSets(ActionsPanel::defaultSets());
        // L'échelle basée sur le contenu garde le cadre des pixels choisis
        QVERIFY(c->beginContentAwareScale());
        QCOMPARE(w.tools().transform.box, QRectF(100, 100, 60, 60));
        c->cancelTransform();
        // Une forme, qui bouge entière : pas de contrôles avec une sélection
        s->deselect();
        img::Path shape;
        shape.subpaths.push_back(img::Subpath{});
        for (const auto& [x, y] : {std::pair{20., 20.}, {80., 20.}, {80., 60.}, {20., 60.}}) shape.subpaths[0].knots.push_back(img::Knot::corner(x, y));
        shape.subpaths[0].closed = true;
        s->newShapeLayer(shape, img::Rgba8{0, 0, 255, 255}, QStringLiteral("Forme"));
        QCOMPARE(frame(), QRect(20, 20, 60, 40));
        select({30, 30, 100, 100});
        QCOMPARE(frame(), QRect());
        w.tools().move = {};
        s->setUnsaved(false);
    }

    // Une boîte de pixels seulement déplacée arrive sur des pixels entiers, les moitiés vers le haut, à toute profondeur ; un
    // objet dynamique garde son décalage. Arrondi à zéro : pas d'état (PhotoCraft #28955)
    void transformMovesLandOnPixels()
    {
        MainWindow w;
        const auto moved = [&](img::SampleType depth, double dx, double dy, bool smart) {
            CanvasWidget* c = w.newDocument(120, 100, false);
            Session* s = c->session();
            if (depth != img::SampleType::U8) img::convertDepth(s->doc(), depth, false, "", "");
            s->doc().activeLayer()->pixels.fillRect({40, 40, 20, 20}, {200, 10, 30, 255});
            s->commit(QStringLiteral("Carré"));
            if (smart) w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            const int steps = s->history().count();
            if (!s->beginTransform()) return std::tuple(-1, -1, -1);
            const img::Affine m = img::Affine::translation(dx, dy);
            s->endTransform(&m, img::Resample::Bicubic);
            const img::Layer& l = *s->doc().activeLayer();
            const img::Rect b = img::contentBounds(l);
            int soft = 0;
            for (int y = b.y; y < b.bottom(); ++y)
                for (int x = b.x; x < b.right(); ++x) soft += l.pixelAt(x, y).a != 255;
            const int added = s->history().count() - steps;
            s->setUnsaved(false);
            if (smart) return std::tuple(b.x, b.y, soft > 0 ? 1 : 0);
            return std::tuple(b.x, b.y, soft ? -1 : added);
        };
        for (const auto depth : {img::SampleType::U8, img::SampleType::U16, img::SampleType::F32}) {
            QCOMPARE(moved(depth, 10.4, 0, false), std::tuple(50, 40, 1));
            QCOMPARE(moved(depth, 10.5, 0, false), std::tuple(51, 40, 1));
            QCOMPARE(moved(depth, -10.6, 3.3, false), std::tuple(29, 43, 1));
            QCOMPARE(moved(depth, 0.4, -0.4, false), std::tuple(40, 40, 0));
        }
        QCOMPARE(std::get<2>(moved(img::SampleType::U8, 0.37, 0, true)), 1);
    }

    // Un calque lié à un calque verrouillé en position : la boîte le refuse et le dit (PhotoCraft #28317) ; un plan de travail
    // visé seul grise la Transformation manuelle
    void transformRefusesLinkedLocks()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(100, 100, false);
        Session* s = c->session();
        img::Document& d = s->doc();
        d.activeLayer()->pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Un"));
        s->addLayer();
        d.activeLayer()->pixels.fillRect({50, 50, 20, 20}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Deux"));
        s->setLayerSelection({0, 1}, 1);
        s->toggleLinkLayers();
        s->setLayerSelection({1}, 1);
        s->setLayerLocks(0, img::LockPosition);
        QVERIFY(s->linkedHeld(false) && !s->linkedHeld(true));
        QString said;
        QTimer closer;
        closer.setInterval(10);
        connect(&closer, &QTimer::timeout, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                said = box->text();
                box->accept();
            }
        });
        closer.start();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(!c->isTransforming());
        QCOMPARE(said, QStringLiteral("Impossible d'exécuter la commande Transformation manuelle : des calques liés sont verrouillés."));
        s->setLayerLocks(0, 0);
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming());
        // Couper et Copier attendent la fin de la boîte (PhotoCraft #12876, #27059)
        QVERIFY(!w.command(QStringLiteral("edit.copy"))->isEnabled() && !w.command(QStringLiteral("edit.cut"))->isEnabled());
        c->cancelTransform();
        s->setUnsaved(false);
    }

    // Tranches : ordre entre tranches utilisateur, combinaison de deux, division sans rien choisir (PhotoCraft #26575, #26579, #28147)
    void sliceOrderAndCombine()
    {
        MainWindow w;
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        img::Document& d = s->doc();
        const auto user = [&](uint32_t id, img::Rect r, const char* name, img::Slice::Origin origin = img::Slice::Origin::User) {
            img::Slice x;
            x.id = id;
            x.rect = r;
            x.name = name;
            x.origin = origin;
            d.slices.push_back(x);
        };
        user(1, {10, 10, 40, 40}, "un");
        user(2, {60, 60, 20, 20}, "calque", img::Slice::Origin::Layer);
        user(3, {100, 20, 50, 60}, "trois");
        user(4, {0, 150, 30, 30}, "quatre");
        s->commit(QStringLiteral("Tranches"));
        const auto order = [&] {
            std::vector<uint32_t> ids;
            for (const auto& x : d.slices) ids.push_back(x.id);
            return ids;
        };
        QVERIFY(s->reorderSlice(1, Session::SliceOrder::Forward)); // passe la tranche du calque d'un coup
        QCOMPARE(order(), (std::vector<uint32_t>{2, 3, 1, 4}));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Avancer la tranche"));
        s->undo();
        s->selectSlices({3, 1});
        QVERIFY(s->canCombineSlices() && s->combineSlices());
        QCOMPARE(d.slices.size(), size_t(3));
        QCOMPARE(s->slice(1)->rect, (img::Rect{10, 10, 140, 70}));
        QCOMPARE(s->slice(1)->name, std::string("un"));
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Combiner les tranches"));
        s->selectSlices({1, 2});
        QVERIFY(!s->canCombineSlices());
        s->setUnsaved(false);
    }

    // Une couche sans nom prend « Alpha N », un de plus que le plus haut (PhotoCraft #31187)
    void alphaChannelNames()
    {
        const auto next = [](const QStringList& names) {
            img::Document d(8, 8);
            d.addLayer("Fond");
            for (const QString& n : names) d.channels.emplace_back().name = n.toStdString();
            Session s(std::move(d), QStringLiteral("Essai"));
            return s.nextChannelName();
        };
        const auto list = [](std::initializer_list<const char*> names) {
            QStringList out;
            for (const char* n : names) out << QString::fromUtf8(n);
            return out;
        };
        QCOMPARE(next({}), QStringLiteral("Alpha 1"));
        QCOMPARE(next(list({"Alpha 2", "Alpha 3"})), QStringLiteral("Alpha 4"));
        QCOMPARE(next(list({"Alpha 20"})), QStringLiteral("Alpha 21"));
        QCOMPARE(next(list({"Alpha 09"})), QStringLiteral("Alpha 10"));
        QCOMPARE(next(list({"alpha 5", "Alpha  6", "Alpha +7", "Alpha 8 copie", "Alpha ", "Alpha"})), QStringLiteral("Alpha 1"));
        QCOMPARE(next(list({"Alpha 99999999999999999999999", "Alpha 2"})), QStringLiteral("Alpha 3"));
        QCOMPARE(next(list({"Alpha 18446744073709551614"})), QStringLiteral("Alpha 18446744073709551615"));
        QCOMPARE(next(list({"Alpha 18446744073709551615", "Alpha 1"})), QStringLiteral("Alpha 2")); // au bout des nombres : le plus petit libre
    }

    // Un nouveau ton direct prend le numéro qui suit le plus haut (PhotoCraft #32124)
    void spotChannelNames()
    {
        const auto next = [](const QStringList& spots, const QString& alpha = {}) {
            img::Document d(8, 8);
            d.addLayer("Fond");
            for (const QString& n : spots) {
                d.channels.emplace_back().name = n.toStdString();
                d.channels.back().spot = true;
            }
            if (!alpha.isEmpty()) d.channels.emplace_back().name = alpha.toStdString();
            return Session(std::move(d), QStringLiteral("Essai")).nextSpotName();
        };
        const auto spot = [](const char* n) { return QStringLiteral("Ton direct ") + QString::fromUtf8(n); };
        QCOMPARE(next({}), spot("1"));
        QCOMPARE(next({spot("1"), spot("9"), spot("99x"), QStringLiteral("Encre")}), spot("10"));
        QCOMPARE(next({spot("2"), spot("07")}), spot("3"));
        QCOMPARE(next({}, spot("4")), spot("1")); // une couche alpha ne compte pas
        QCOMPARE(next({spot("3")}, spot("4")), spot("1")); // mais garde son nom
        QCOMPARE(next({spot("18446744073709551615")}), spot("1"));
    }

    // Le sélecteur de l'encre d'un ton direct porte son nom (PhotoCraft #32133)
    void spotColorPickerTitle()
    {
        const auto title = [](auto ask, bool spot, bool choose) {
            QString out;
            QTimer::singleShot(0, qApp, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (choose) dlg->findChild<QRadioButton*>(QStringLiteral("spotColor"))->click();
                QTimer::singleShot(0, qApp, [&] {
                    if (auto* picker = qobject_cast<QDialog*>(QApplication::activeModalWidget()); picker != dlg) {
                        out = picker->windowTitle();
                        picker->reject();
                    }
                });
                dlg->findChild<QToolButton*>(QStringLiteral("channelColor"))->click();
                dlg->reject();
            });
            img::AlphaChannel c;
            c.spot = spot;
            ask(nullptr, c);
            return out;
        };
        const QString ink = QStringLiteral("Sélecteur de couleurs (ton direct)"), plain = QStringLiteral("Sélecteur de couleurs");
        QCOMPARE(title(askNewSpotChannel, false, false), ink);
        QCOMPARE(title(askChannelOptions, true, false), ink);
        QCOMPARE(title(askNewChannel, false, false), plain);
        QCOMPARE(title(askChannelOptions, false, true), plain); // Ton direct choisi, pas encore validé
    }

    // Un « Alpha N » tapé, ou un nom effacé, donne le nom automatique ; un autre nom reste (PhotoCraft #31187)
    void alphaNamesFromTheDialog()
    {
        QSettings().remove(QStringLiteral("channels/newChannel"));
        const auto forget = qScopeGuard([] { QSettings().remove(QStringLiteral("channels/newChannel")); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(16, 16, true)->session();
        ChannelsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QStringLiteral("channelsPanel")) panel = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(panel);
        if (!panel->isVisible()) w.command(QStringLiteral("window.panel.channels"))->trigger();
        if (!panel->isVisible())
            if (auto* dock = qobject_cast<ads::CDockWidget*>(panel->parentWidget())) dock->toggleView(true);
        QTRY_VERIFY(panel->isVisible());
        auto* add = panel->findChild<QToolButton*>(QStringLiteral("newChannel"));
        QVERIFY(add);
        bool asked = false;
        const auto type = [&](const QString& text) {
            asked = false;
            QTimer::singleShot(0, &w, [&asked, text] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                auto* name = dlg ? dlg->findChild<QLineEdit*>(QStringLiteral("channelName")) : nullptr;
                asked = name;
                if (name) name->setText(text);
                if (dlg) dlg->accept();
            });
        };
        for (const auto& [typed, kept] : {std::pair{"Alpha 7", "Alpha 1"}, {"Ciel", "Ciel"}, {"", "Alpha 2"}}) {
            type(QString::fromUtf8(typed));
            QTest::mouseClick(add, Qt::LeftButton, Qt::AltModifier);
            QVERIFY(asked);
            QCOMPARE(QString::fromStdString(s->doc().channels.back().name), QString::fromUtf8(kept));
        }
        type(QString()); // Options de couche : effacé là aussi
        w.channelOptions(1);
        QVERIFY(asked);
        QCOMPARE(QString::fromStdString(s->doc().channels[1].name), QStringLiteral("Alpha 3"));
        s->setUnsaved(false);
    }

    // Lier à un calque déjà lié rejoint son lien ; Sélectionner les calques liés est une étape qui ne modifie pas le document
    void linkedLayersJoinAndSelect()
    {
        Session s(img::Document(40, 40), QStringLiteral("Essai"));
        for (int i = 0; i < 4; ++i) s.addLayer();
        img::Document& d = s.doc();
        const int top = d.layerCount() - 1;
        s.setLayerSelection({top - 1, top}, top);
        s.toggleLinkLayers();
        const uint32_t link = d.layer(top).link;
        QVERIFY(link != 0);
        s.setLayerSelection({top - 2, top}, top);
        s.toggleLinkLayers();
        for (int i = top - 2; i <= top; ++i) QCOMPARE(d.layer(i).link, link);
        QCOMPARE(d.layer(top - 3).link, 0u);
        s.setLayerSelection({top}, top);
        s.setUnsaved(false);
        s.markSaved(QStringLiteral("/tmp/essai.imagine"));
        QVERIFY(!s.isModified());
        const int step = s.history().index();
        s.selectLinkedLayers(); // PhotoCraft #30580
        QCOMPARE(d.selectedLayers().size(), size_t(3));
        QCOMPARE(s.history().index(), step + 1);
        QCOMPARE(s.history().label(step + 1), QStringLiteral("Sélectionner les calques liés"));
        QVERIFY(!s.isModified());
        s.selectLinkedLayers(); // déjà choisis : rien de plus
        QCOMPARE(s.history().index(), step + 1);
        s.undo();
        QCOMPARE(d.selectedLayers(), std::vector<int>{top});
    }

    // Supprimer un plan de travail le dit (PhotoCraft #30866)
    void artboardDeletionStep()
    {
        Session s(img::Document(40, 40), QStringLiteral("Essai"));
        s.addLayer();
        img::Document& d = s.doc();
        d.addGroup("Plan");
        d.addLayer("Dedans");
        const int board = d.parentOf(d.active());
        d.layer(board).artboard = img::Artboard{{0, 0, 40, 40}, img::Artboard::Background::White};
        d.setActive(board);
        s.commit(QStringLiteral("Plan"));
        s.removeLayer(true);
        QCOMPARE(s.history().label(s.history().index()), QStringLiteral("Supprimer le plan de travail"));
    }

    // Pixelliser le style d'un texte entièrement verrouillé le déverrouille, sauf dans un groupe verrouillé (PhotoCraft #30589)
    void rasterizeStyleUnlocksAText()
    {
        for (const bool held : {false, true}) {
            Session s(img::Document(60, 40), QStringLiteral("Essai"));
            s.addLayer();
            img::Document& d = s.doc();
            d.addGroup("Groupe");
            d.addLayer("Texte");
            const int text = d.active();
            img::Layer& l = d.layer(text);
            l.pixels.fillRect({10, 10, 40, 20}, {0, 0, 255, 255});
            l.text = std::make_shared<img::TextContent>();
            auto style = std::make_shared<img::LayerStyle>();
            style->items = {img::defaultEffect(img::FxKind::ColorOverlay)};
            l.style = style;
            s.commit(QStringLiteral("Style"));
            if (held) s.setLayerLocks(d.parentOf(text), img::LockAll);
            s.setActiveLayer(text);
            s.setLayerLocks(text, img::LockAll);
            QVERIFY(s.rasterizeStyle());
            QVERIFY(!d.layer(text).text);
            QCOMPARE(d.layer(text).locks != 0, held);
        }
    }

    // Pixelliser le style de calque de tous les calques choisis, en un état (PhotoCraft #30588)
    void rasterizeStyleOfEverySelectedLayer()
    {
        Session s(img::Document(100, 100), QStringLiteral("Essai"));
        for (int i = 0; i < 2; ++i) {
            s.addLayer();
            img::Layer& l = *s.doc().activeLayer();
            l.pixels.fillRect({10 + 40 * i, 10, 20, 20}, {255, 0, 0, 255});
            auto style = std::make_shared<img::LayerStyle>();
            style->items = {img::defaultEffect(img::FxKind::ColorOverlay)};
            l.style = style;
            s.commit(QStringLiteral("Style"));
        }
        const int top = s.doc().active(), steps = s.history().count();
        s.setLayerSelection({top - 1, top}, top);
        QVERIFY(s.rasterizeStyle());
        QVERIFY(!s.doc().layer(top).style && !s.doc().layer(top - 1).style);
        QCOMPARE(s.history().count(), steps + 1);
    }

    // Pixelliser le style laisse un calque Normal à 100 %, masques compris, même pour un texte (PhotoCraft #30587)
    void rasterizeStyleLeavesAPlainLayer()
    {
        Session s(img::Document(60, 40), QStringLiteral("Essai"));
        s.addLayer();
        const auto styled = [&](bool text) {
            img::Layer& l = *s.doc().activeLayer();
            l.pixels.fillRect({10, 10, 40, 20}, {0, 0, 255, 255});
            if (text) l.text = std::make_shared<img::TextContent>();
            auto style = std::make_shared<img::LayerStyle>();
            style->items = {img::defaultEffect(img::FxKind::ColorOverlay)};
            style->items[0].color = {1, 0, 0};
            style->items[0].blend = img::BlendMode::Normal;
            style->items[0].opacity = 1;
            l.style = style;
            l.blend = img::BlendMode::Multiply;
            l.opacity = 128;
            l.fillOpacity = 0;
            l.advanced.knockout = 1;
            l.mask.emplace(255);
            l.mask->pixels.fillRect({10, 10, 20, 20}, {0, 0, 0, 255});
            s.commit(QStringLiteral("Style"));
        };
        for (const bool text : {false, true}) {
            styled(text);
            QVERIFY(s.canBakeStyle(s.doc().active()));
            QVERIFY(s.rasterizeStyle());
            const img::Layer& l = *s.doc().activeLayer();
            QVERIFY(!l.style && !l.text && !l.mask && l.advanced.knockout == 0);
            QVERIFY(l.blend == img::BlendMode::Normal && l.opacity == 255 && l.fillOpacity == 255);
            const img::Rgba8 in = l.pixels.pixel(40, 20);
            QCOMPARE((std::vector<int>{in.r, in.g, in.b, in.a}), (std::vector<int>{128, 0, 0, 128}));
            QCOMPARE(int(l.pixels.pixel(15, 20).a), 0); // masqué
            s.addLayer();
        }
    }

    // Aplatir tous les effets laisse une base d'écrêtage que des calques visibles prennent pour forme (PhotoCraft #30004)
    void flattenAllEffectsKeepsClippingBases()
    {
        Session s(img::Document(40, 40), QStringLiteral("Essai"));
        for (int i = 0; i < 3; ++i) {
            s.addLayer();
            img::Layer& l = *s.doc().activeLayer();
            l.pixels.fillRect({10, 10, 10, 10}, {255, 0, 0, 255});
            if (i == 1) l.clipped = true;
            else {
                auto style = std::make_shared<img::LayerStyle>();
                style->items = {img::defaultEffect(img::FxKind::Stroke)};
                l.style = style;
            }
        }
        s.commit(QStringLiteral("Calques"));
        const int base = s.doc().active() - 2;
        int kept = 0;
        QCOMPARE(s.flattenAllEffects(&kept), 1);
        QCOMPARE(kept, 1);
        QVERIFY(s.doc().layer(base).style && !s.doc().layer(base + 2).style);
        s.doc().layer(base + 1).visible = false;
        QCOMPARE(s.flattenAllEffects(&kept), 1);
        QCOMPARE(kept, 0);
        QVERIFY(!s.doc().layer(base).style);
    }

    // Remplir dans le mode Masque : la grille de 0 à 32768 en 16 bits, les valeurs négatives en 32 bits (PhotoCraft #28220, #28221)
    void quickMaskFillPrecision()
    {
        const auto open = [](img::SampleType depth) {
            img::Document d(8, 8);
            d.addLayer("Calque");
            if (depth != img::SampleType::U8) img::convertDepth(d, depth, false, "", "");
            return d;
        };
        const auto picked = [&](img::SampleType depth, img::Rgba8 color) {
            Session s(open(depth), QStringLiteral("Essai"));
            s.toggleQuickMask();
            s.fill(color, {}, QStringLiteral("Remplir"));
            s.toggleQuickMask();
            return int(s.doc().selection().at(4, 4));
        };
        QCOMPARE(picked(img::SampleType::U8, {255, 0, 0, 255}), 77);
        QCOMPARE(picked(img::SampleType::U16, {255, 0, 0, 255}), 76);
        QCOMPARE(picked(img::SampleType::U16, {200, 30, 30, 255}), 81);
        QCOMPARE(picked(img::SampleType::U16, {30, 30, 200, 255}), 49);
        QCOMPARE(picked(img::SampleType::U16, {0, 255, 0, 255}), 150);
        QCOMPARE(picked(img::SampleType::U16, {191, 191, 191, 255}), 191);
        Session alpha(open(img::SampleType::U8), QStringLiteral("Essai")); // sur une couche alpha, le gris de la couleur, pas son rouge
        QVERIFY(alpha.newChannel(QStringLiteral("Alpha 1")));
        alpha.fill(img::Rgba8{255, 0, 0, 255}, {}, QStringLiteral("Remplir"));
        QCOMPARE(int(alpha.doc().channels.back().plane.value(4, 4)), 76);
        for (const img::SampleType depth : {img::SampleType::F32, img::SampleType::U16}) {
            Session s(open(depth), QStringLiteral("Essai"));
            s.selectAll();
            s.toggleQuickMask();
            const auto value = [&] {
                float v[2] = {};
                const img::TileBuffer& b = s.doc().channels.back().plane.pixels;
                img::readNative(b, *b.color(), {4, 4, 1, 1}, v);
                return v[0];
            };
            img::FillOptions less;
            less.mode = img::BlendMode::Subtract;
            for (int k = 0; k < 2; ++k) s.fill({191, 191, 191, 255}, less, QStringLiteral("Remplir"));
            QVERIFY(std::abs(value() - (depth == img::SampleType::F32 ? 1 - 2 * 191 / 255.f : 0.f)) < 1e-4f);
            QSignalSpy emptied(&s, &Session::quickMaskEmptied);
            s.toggleQuickMask();
            QCOMPARE(emptied.count(), 1);
            QVERIFY(!s.doc().hasSelection());
        }
    }

    // Rangée et Colonne : les repères et la grille attirent, pas les calques (PhotoCraft #28579). Un repère du plan de travail
    // actif ne court que sur lui ; celui d'un autre plan ne se montre qu'avec la préférence (#26787, #27081)
    void artboardGuidesAndSingleRowSnap()
    {
        MainWindow w;
        w.resize(1500, 1100);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(800, 700, true);
        QTRY_VERIFY(c->width() > 500);
        c->zoomTo(1., QRectF(c->rect()).center());
        Session* s = c->session();
        QImage image(200, 100, QImage::Format_RGBA8888_Premultiplied);
        image.fill(Qt::red);
        s->pasteImage(image, QPoint(100, 100));
        s->setGuides({{false, 500, {}}}, QStringLiteral("Repère"));
        w.setTool(Tool::SingleRowMarquee);
        const auto row = [&](int y) {
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({400.25, y + 0.25}).toPoint());
            return s->doc().selection().bounds().y;
        };
        QCOMPARE(row(98), 98);
        QCOMPARE(row(496), 500);
        QCOMPARE(row(504), 500);
        QCOMPARE(row(520), 520);
        // Plans de travail
        s->deselect();
        s->makeArtboard(QRect(0, 0, 300, 300), QStringLiteral("A"), {});
        s->makeArtboard(QRect(400, 0, 300, 300), QStringLiteral("B"), {});
        const auto& active = *s->doc().activeLayer();
        QVERIFY(active.artboard);
        const img::Rect b = active.artboard->rect;
        const img::Guide inside{true, double(b.x + 50), {}}, other{true, double(b.x > 300 ? 50 : 450), {}}, outside{true, double(b.x + b.w + 40), {}};
        const auto place = c->guidePlace(inside);
        QVERIFY(place && place->span && place->span->lo == b.y && place->span->hi == b.y + b.h);
        QCOMPARE(place->color, QColor(74, 132, 255));
        QVERIFY(!c->guidePlace(other));
        const auto free = c->guidePlace(outside);
        QVERIFY(free && !free->span);
        ViewExtras e = c->extras();
        e.prefs.inactiveArtboardGuides = true;
        c->setExtras(e);
        QVERIFY(c->guidePlace(other));
        s->setUnsaved(false);
    }

    // Un calque que cache le masque de son groupe, ou la base de son écrêtage, ne se choisit pas en cliquant (PhotoCraft #27052)
    void pickSkipsWhatGroupsHide()
    {
        img::Document d(100, 100);
        d.addLayer("Base");
        d.layer(0).pixels.fillRect({0, 0, 50, 100}, {255, 0, 0, 255});
        d.addLayer("Écrêté");
        d.layer(1).pixels.fillRect({0, 0, 100, 100}, {0, 255, 0, 255});
        d.layer(1).clipped = true;
        Session s(std::move(d), QStringLiteral("Essai"));
        QCOMPARE(s.layersAt({20, 20}), (std::vector<int>{1, 0}));
        QVERIFY(s.layersAt({80, 20}).empty());
        s.setLayerSelection({0, 1}, 1);
        QVERIFY(s.groupSelected(QStringLiteral("Groupe")));
        const int group = s.doc().active();
        QVERIFY(s.doc().layer(group).group);
        img::LayerMask mask(0);
        mask.pixels.fillRect({0, 50, 100, 50}, {255, 255, 255, 255});
        s.doc().layer(group).mask = mask;
        s.commit(QStringLiteral("Masque"));
        const auto hit = [&](QPoint p) {
            for (const int i : s.layersAt(p)) if (!s.doc().layer(i).group) return true;
            return false;
        };
        QVERIFY(hit({20, 80}) && !hit({20, 20}));
    }

    // Ctrl + Maj + B et I prennent le vrai style de la famille (PhotoCraft #28584), et une police sans « d » pose sa première
    // ligne d'après sa hauteur de capitale (#27108)
    void realBoldAndItalicStyles()
    {
        const QStringList all{QStringLiteral("Light"), QStringLiteral("Light Italic"), QStringLiteral("Regular"), QStringLiteral("Italic"), QStringLiteral("Medium"),
                              QStringLiteral("Bold"), QStringLiteral("Bold Italic")};
        using std::string;
        for (const auto& [from, bold, to] : {std::tuple{"Regular", true, "Bold"}, {"Light", true, "Bold"}, {"Bold", true, "Regular"}, {"Bold Italic", true, "Italic"}, {"", true, "Bold"},
                                             {"Medium", true, ""}, {"Regular", false, "Italic"}, {"Italic", false, "Regular"}, {"Bold", false, "Bold Italic"}, {"Light Italic", false, "Light"},
                                             {"Medium", false, ""}})
            QCOMPARE(toggledFontStyle(all, from, bold), string(to));
        QCOMPARE(firstLineWithoutD(100, 70), 85.0);
        QCOMPARE(firstLineWithoutD(100, 0), 88.0);
    }

    // Recadrage de perspective : l'angle du bord du haut et la taille du résultat au panneau Informations (PhotoCraft #27203)
    void infoPanelOfPerspectiveCrop()
    {
        MainWindow w;
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        QTRY_VERIFY(c->width() > 300);
        w.setTool(Tool::PerspectiveCrop);
        const auto at = [&](double x, double y) { return c->fromDoc({x, y}).toPoint(); };
        QVERIFY(!c->infoHint().isEmpty());
        // La Main annonce le zoom sous Ctrl ou Alt et garde son indication pendant le déplacement (#28541)
        w.setTool(Tool::Hand);
        QTest::mouseMove(c, at(90, 90));
        const QString hand = c->infoHint();
        QVERIFY(hand.contains(QStringLiteral("déplacer la vue")));
        QTest::keyPress(c, Qt::Key_Control);
        QVERIFY(c->infoHint().contains(QStringLiteral("agrandir")));
        QTest::keyRelease(c, Qt::Key_Control);
        QTest::keyPress(c, Qt::Key_Alt);
        QCOMPARE(c->infoHint(), QStringLiteral("Zoom arrière"));
        QTest::keyRelease(c, Qt::Key_Alt);
        QTest::mousePress(c, Qt::LeftButton, {}, at(90, 90));
        QTest::keyPress(c, Qt::Key_Alt);
        QCOMPARE(c->infoHint(), hand);
        QTest::keyRelease(c, Qt::Key_Alt);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(90, 90));
        // Le Pinceau mélangeur a sa propre aide (PhotoCraft)
        w.setTool(Tool::Brush);
        const QString brush = c->infoHint();
        w.setTool(Tool::MixerBrush);
        QVERIFY(c->infoHint().contains(QStringLiteral("couleurs chargées")) && c->infoHint() != brush);
        w.setTool(Tool::PerspectiveCrop);
        QTest::mousePress(c, Qt::LeftButton, {}, at(50, 60));
        QTest::mouseMove(c, at(150, 120));
        QTest::mouseMove(c, at(250, 160));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(250, 160));
        QVERIFY(c->perspectiveQuad());
        auto* info = w.findChild<InfoPanel*>();
        QVERIFY(info);
        const QSize size = c->perspectiveSize();
        QCOMPARE(info->findChild<QLabel*>(QStringLiteral("infoAngle"))->text(), QLocale().toString(0.0, 'f', 1) + QStringLiteral("°"));
        QVERIFY(info->text().contains(QStringLiteral("L : %1").arg(size.width())));
        // Le coin du haut à droite descend : la pente, dans le sens horaire
        const img::Quad q = *c->perspectiveQuad();
        QTest::mousePress(c, Qt::LeftButton, {}, at(q[1][0], q[1][1]));
        QTest::mouseMove(c, at(q[1][0], q[1][1] + 20));
        QTest::mouseMove(c, at(q[1][0], q[1][1] + 40));
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(q[1][0], q[1][1] + 40));
        const img::Quad t = *c->perspectiveQuad();
        const double angle = std::atan2(t[1][1] - t[0][1], t[1][0] - t[0][0]) * 180 / M_PI;
        QVERIFY(angle > 5);
        QCOMPARE(info->findChild<QLabel*>(QStringLiteral("infoAngle"))->text(), QLocale().toString(angle, 'f', 1) + QStringLiteral("°"));
        c->cancelCrop();
        w.currentSession()->setUnsaved(false);
    }

    // Options de transf. : un simple clic sur une poignée, un côté ou la bande de rotation ouvre la boîte telle quelle, à tout
    // zoom ; dedans et au loin, non (PhotoCraft #25468, #28324, #28325, #26897)
    void moveControlsClick()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({60, 50, 100, 80}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Carré"));
        canvas->zoomActual();
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.transformControls = true;
        const int steps = s->history().count();
        const auto click = [&](double x, double y) { QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({x, y}).toPoint()); };
        for (const QPointF corner : {QPointF(60, 50), QPointF(160, 50), QPointF(160, 130), QPointF(60, 130)}) {
            click(corner.x(), corner.y());
            QVERIFY(canvas->isTransforming());
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isTransforming());
        }
        click(60, 50);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isTransforming());
        QCOMPARE(s->history().count(), steps); // rien n'a changé : pas d'étape
        const auto opens = [&](QPointF p) {
            QTest::mouseClick(canvas, Qt::LeftButton, {}, p.toPoint());
            const bool open = canvas->isTransforming();
            if (open) QTest::keyClick(canvas, Qt::Key_Escape);
            return open;
        };
        for (const double zoom : {1., 2.}) {
            canvas->zoomTo(zoom, canvas->fromDoc({110, 90}));
            const QPointF top = canvas->fromDoc({110, 50}), corner = canvas->fromDoc({60, 50}), side = canvas->fromDoc({60, 75});
            QVERIFY(opens(top) && opens(corner));
            QVERIFY(opens(side + QPointF(-6, 0)) && opens(side + QPointF(-16, 0))); // la bande du côté, puis celle de la rotation
            QVERIFY(!opens(side + QPointF(-30, 0)) && !opens(side + QPointF(15, 0)));
        }
        QCOMPARE(s->history().count(), steps);
        canvas->zoomActual();
        // Un glisser prend la poignée, à tout zoom
        canvas->zoomTo(2, canvas->fromDoc({110, 90}));
        QTest::mousePress(canvas, Qt::LeftButton, {}, canvas->fromDoc({160, 90}).toPoint());
        QVERIFY(!canvas->isTransforming());
        QTest::mouseMove(canvas, canvas->fromDoc({180, 90}).toPoint());
        QVERIFY(canvas->isTransforming());
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->fromDoc({180, 90}).toPoint());
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(s->history().count(), steps + 1);
        const img::Rect wide = img::contentBounds(*s->doc().activeLayer());
        QVERIFY(std::abs(wide.x + wide.w - 180) <= 1 && std::abs(wide.y - 42) <= 1 && std::abs(wide.h - 96) <= 1);
        // L'arrière-plan verrouillé parmi les calques choisis : une seule alerte
        canvas->zoomActual();
        s->doc().layer(0).locks = img::LockAll;
        s->selectAllLayers();
        s->toggleLayerSelected(0);
        if (!s->doc().isSelected(0)) s->toggleLayerSelected(0);
        int alerts = 0;
        const auto r = canvas->moveControlsRect();
        QVERIFY(r);
        QTimer dismiss;
        connect(&dismiss, &QTimer::timeout, &dismiss, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                ++alerts;
                box->accept();
            }
        });
        dismiss.start(0);
        w.statusBar()->clearMessage();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, r->topLeft().toPoint());
        QTest::qWait(20);
        QCOMPARE(alerts, 1);
        QVERIFY(!canvas->isTransforming() && w.statusBar()->currentMessage().isEmpty());
        s->markSaved(QStringLiteral("/tmp/essai.png"));
        w.close();
    }

    void moveLayerMarquee()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (const double t : {0.5, 1.0}) {
                const QPoint p = at(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t);
                QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto square = [&](int x) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({x, 20, 30, 30}, {255, 0, 0, 255});
            return s->doc().active();
        };
        const int a = square(20), b = square(80), c = square(140);
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = true;
        w.tools().move.transformControls = false;
        // De l'arrière-plan (verrouillé) : le rectangle choisit les calques qu'il touche, sans rien déplacer ; Maj ajoute
        const int steps = s->history().index();
        drag({5, 5}, {90, 30});
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{a, b}));
        QCOMPARE(s->doc().active(), b);
        QCOMPARE(s->history().index(), steps);
        drag({150, 100}, {145, 45}, Qt::ShiftModifier);
        QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{a, b, c}));
        // Les calques touchés sont choisis pendant le tracé ; le cadre rétréci en rend, et Échap garde les derniers
        // (PhotoCraft #28543)
        {
            s->setActiveLayer(c);
            const auto send = [&](QPointF p) {
                const QPointF v = at(p.x(), p.y());
                QMouseEvent move(QEvent::MouseMove, v, canvas->mapToGlobal(v), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
                return s->doc().selectedLayers();
            };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(5, 5));
            QCOMPARE(send({30, 30}), std::vector<int>{a});
            QCOMPARE(send({90, 30}), (std::vector<int>{a, b}));
            QCOMPARE(send({30, 30}), std::vector<int>{a});
            QVERIFY(send({30, 10}).empty()); // parti d'un calque verrouillé, sans rien toucher
            QCOMPARE(send({90, 30}), (std::vector<int>{a, b}));
            QTest::keyClick(canvas, Qt::Key_Escape);
            QCOMPARE(send({160, 30}), (std::vector<int>{a, b}));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, 30));
            QCOMPARE(s->doc().selectedLayers(), (std::vector<int>{a, b}));
            QCOMPARE(s->history().index(), steps);
            // Barre d'espace : le cadre se déplace à sa taille et les calques suivent ; pas avec Maj (PhotoCraft #28545). L et H
            // du panneau Informations sont les siennes le temps du tracé (#28548)
            const auto size = [&] { return canvas->layerMarqueeSize().value_or(QSizeF()).toSize(); };
            const auto area = [&] { return w.findChild<InfoPanel*>()->text(); };
            const QString idle = area();
            QVERIFY(idle.contains(QStringLiteral("L : –")) && !canvas->layerMarqueeSize());
            s->setActiveLayer(c);
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(5, 5));
            QCOMPARE(send({30, 30}), std::vector<int>{a});
            QVERIFY(area() != idle && !area().contains(QStringLiteral("L : –")));
            const QSize held = size();
            QTest::keyPress(canvas, Qt::Key_Space);
            QCOMPARE(send({90, 30}), std::vector<int>{b}); // le cadre va de 65 à 90
            QCOMPARE(size(), held);
            QTest::keyRelease(canvas, Qt::Key_Space);
            QCOMPARE(send({160, 30}), (std::vector<int>{b, c}));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(160, 30));
            QCOMPARE(area(), idle);
            // Revenu au point d'appui avec un cadre déplacé hors de l'image : ce n'est pas un clic, la sélection reste
            s->setActiveLayer(a);
            s->setActiveLayer(c);
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(-20, 100));
            send({-15, 105});
            QTest::keyPress(canvas, Qt::Key_Space);
            send({-20, 100});
            QTest::keyRelease(canvas, Qt::Key_Space);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(-20, 100));
            QCOMPARE(s->doc().selectedLayers(), std::vector<int>{c});
            // À 100 et 200 %, le cadre prend un pixel de plus de chaque côté ; pas à un autre zoom (PhotoCraft #28544)
            const double zoom = canvas->zoom();
            for (const double z : {1.0, 2.0, 3.0}) {
                canvas->zoomTo(z, QPointF(canvas->rect().center()));
                s->setActiveLayer(c);
                QTest::mousePress(canvas, Qt::LeftButton, {}, at(60, 5));
                QCOMPARE(send({79.5, 30}), z == 3 ? std::vector<int>{} : std::vector<int>{b}); // le calque commence à 80
                QCOMPARE(send({79.5, 5}), std::vector<int>{}); // sans hauteur, rien
                QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(79.5, 5));
            }
            canvas->zoomTo(zoom, QPointF(canvas->rect().center()));
        }
        s->setActiveLayer(a);
        s->setActiveLayer(c);
        // Parti de l'arrière-plan (un calque que la sélection automatique ne prend pas) sans rien toucher : plus aucun
        // calque n'est sélectionné (PhotoCraft)
        drag({5, 190}, {30, 180});
        QVERIFY(s->doc().selectedLayers().empty() && !s->doc().hasActive());
        // Depuis le plan de travail (vide), la sélection reste ; un clic sans glisser hors de l'image désélectionne
        s->setActiveLayer(c);
        drag({-20, 190}, {-5, 180});
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{c});
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(-10, 100));
        QVERIFY(!s->doc().hasActive());
        s->setActiveLayer(c);
        // Un calque verrouillé ne se prend pas
        s->doc().layer(a).locks = img::LockPosition;
        drag({25, 25}, {90, 30});
        QCOMPARE(s->doc().selectedLayers(), std::vector<int>{b});
        s->doc().layer(a).locks = 0;
        // Ctrl depuis la Règle, le Comptage, l'Annotation et le Pinceau : l'outil Déplacement, avec la Sélection automatique
        // telle qu'elle est
        for (const Tool t : {Tool::Ruler, Tool::Count, Tool::Note, Tool::Brush}) {
            w.setTool(t);
            s->setActiveLayer(c);
            w.tools().move.autoSelect = true;
            const int x = img::contentBounds(s->doc().layer(a)).x;
            drag({30, 30}, {34, 30}, Qt::ControlModifier);
            QCOMPARE(s->doc().active(), a);
            QCOMPARE(img::contentBounds(s->doc().layer(a)).x, x + 4);
            QVERIFY(!canvas->ruler() && s->doc().notes.empty() && s->doc().countGroups.empty());
            w.tools().move.autoSelect = false;
            s->setActiveLayer(c);
            drag({40, 30}, {36, 30}, Qt::ControlModifier);
            QCOMPARE(s->doc().active(), c);
            drag({36, 30}, {40, 30}, Qt::ControlModifier);
            s->setActiveLayer(a);
            drag({40, 30}, {36, 30}, Qt::ControlModifier);
        }
        // L'arrière-plan tiré parmi d'autres calques : il reste en place, un message le dit (PhotoCraft #19855)
        w.setTool(Tool::Move);
        s->setActiveLayer(0);
        QSignalSpy said(canvas, &CanvasWidget::message);
        drag({100, 150}, {110, 150});
        QCOMPARE(said.size(), 1);
        QVERIFY(s->doc().layer(0).background);
        // Seul : on propose de le convertir
        s->setLayerSelection({a, b, c}, c);
        s->removeLayer();
        QCOMPARE(s->doc().layerCount(), 1);
        s->setActiveLayer(0);
        QTimer::singleShot(0, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box);
            box->defaultButton()->click();
        });
        drag({100, 150}, {110, 150});
        QVERIFY(!s->doc().layer(0).background);
        QCOMPARE(QString::fromStdString(s->doc().layer(0).name), QStringLiteral("Calque 0"));
    }

    // Transformation libre : un calque écrêté le reste pendant la transformation (PhotoCraft 0de5b6f5b9)
    // #4560 : le masque délié découpe les pixels qui passent dessous, pendant le geste aussi.
    void transformMovingMask()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(240, 160, true);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Move);
        w.command(QStringLiteral("window.panel.contextualTaskBar"))->setChecked(false); // ne pas recouvrir les points mesurés après sélection
        c->zoomTo(1, c->rect().center());
        s->addLayer();
        d.activeLayer()->pixels.fillRect({20, 20, 180, 110}, {255, 0, 0, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        d.activeLayer()->mask->pixels.fillRect({40, 35, 40, 70}, {0, 0, 0, 255});
        s->setMaskLinked(false);
        s->setEditingMask(true);
        s->commit(QStringLiteral("Masque délié"));
        const int before = s->history().index();
        const auto seen = [&](int x, int y = 55) {
            const QImage view = canvasView(c);
            return view.pixelColor((c->fromDoc(QPointF(x, y)) * view.devicePixelRatio()).toPoint());
        };
        const auto shift = [&] {
            w.tools().transform.x += 60;
            c->update();
        };
        QVERIFY(c->beginTransform());
        QCOMPARE(seen(55), QColor(Qt::white));
        QCOMPARE(seen(109, 45), QColor(Qt::red));
        shift();
        QCOMPARE(seen(55), QColor(Qt::red));
        QCOMPARE(seen(109, 45), QColor(Qt::white));
        QCOMPARE(s->history().index(), before);
        c->cancelTransform();
        QCOMPARE(seen(55), QColor(Qt::white));
        QCOMPARE(seen(109, 45), QColor(Qt::red));
        QCOMPARE(s->history().index(), before);
        // Alt + clic demande explicitement de voir le masque en gris, y compris dans l'aperçu.
        s->setMaskView(1);
        QVERIFY(c->beginTransform());
        shift();
        QCOMPARE(seen(55), QColor(Qt::white));
        QCOMPARE(seen(109, 45), QColor(Qt::black));
        c->cancelTransform();
        s->setMaskView(0);
        // Une sélection déplace seulement la moitié supérieure du masque.
        s->combineSelection(img::Mask::rect(240, 160, {30, 25, 55, 45}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(c->beginTransform());
        shift();
        QCOMPARE(seen(55), QColor(Qt::red));
        QCOMPARE(seen(109, 45), QColor(Qt::white));
        QCOMPARE(seen(55, 85), QColor(Qt::white));
        QCOMPARE(seen(115, 85), QColor(Qt::red));
        c->commitTransform();
        QCOMPARE(seen(109, 45), QColor(Qt::white));
        QCOMPARE(seen(55, 85), QColor(Qt::white));
        QCOMPARE(img::contentBounds(*d.activeLayer()), (img::Rect{20, 20, 180, 110}));
        s->undo();
        s->deselect();
        s->setEditingMask(true);
        QVERIFY(c->beginTransform(CanvasWidget::TransformMode::Distort));
        for (auto& corner : *w.tools().transform.quad) corner.rx() += 60;
        c->update();
        QCOMPARE(seen(55), QColor(Qt::red));
        QCOMPARE(seen(109, 45), QColor(Qt::white));
        c->commitTransform();
        QCOMPARE(seen(109, 45), QColor(Qt::white));
        s->undo();
        QCOMPARE(seen(109, 45), QColor(Qt::red));
    }

    void transformGroupMask()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(240, 160, true);
        auto* s = c->session();
        auto& d = s->doc();
        w.setTool(Tool::Move);
        c->zoomTo(1, c->rect().center());
        const int red = s->newShapeLayer(img::rectShape(20, 20, 180, 110), {255, 0, 0, 255}, QStringLiteral("Rouge"));
        const auto shape = d.layer(red).vmask->path;
        const auto targetMask = [&] {
            QVERIFY(s->addMask(Session::MaskKind::HideAll));
            d.activeLayer()->mask->pixels.fillRect({40, 35, 40, 70}, {255, 255, 255, 255});
            s->setMaskLinked(false);
            s->setEditingMask(true);
            s->commit(QStringLiteral("Masque délié"));
        };
        const auto seen = [&](int x) {
            const QImage view = canvasView(c);
            return view.pixelColor((c->fromDoc(QPointF(x, 55)) * view.devicePixelRatio()).toPoint());
        };
        const auto check = [&] {
            const int before = s->history().index();
            const auto uid = d.activeLayer()->uid;
            QVERIFY(c->beginTransform());
            QCOMPARE(w.tools().transform.box, QRectF(40, 35, 40, 70));
            w.tools().transform.x += 60;
            c->update();
            QCOMPARE(seen(55), QColor(Qt::white));
            QCOMPARE(seen(115), QColor(Qt::red));
            c->commitTransform();
            QCOMPARE(d.activeLayer()->uid, uid);
            QVERIFY(d.activeLayer()->mask && d.activeLayer()->mask->value(115, 55) == 255);
            QCOMPARE(d.layer(red).vmask->path, shape);
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
            QCOMPARE(seen(55), QColor(Qt::red));
            QCOMPARE(seen(115), QColor(Qt::white));
        };
        targetMask();
        check();
        if (c->isTransforming()) c->cancelTransform();
        s->deleteMask();
        QVERIFY(s->groupSelected(QStringLiteral("Dossier")));
        QVERIFY(d.activeLayer()->group);
        targetMask();
        check();
        QVERIFY(d.activeLayer()->group);
        QCOMPARE(d.layerCount(), 3);
        s->setEditingMask(true);
        s->turnLayer(img::Turn::Rotate90Cw);
        QCOMPARE(d.layer(red).vmask->path, shape);
        QVERIFY(d.activeLayer()->mask->value(30, 60) > 250);
        QVERIFY(d.activeLayer()->mask->value(55, 40) < 5);
        s->undo();
        QVERIFY(d.activeLayer()->mask->value(30, 60) < 5);
        QVERIFY(d.activeLayer()->mask->value(55, 40) > 250);
    }

    void transformThroughMask()
    {
        MainWindow w;
        w.resize(1400, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(240, 160, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        auto& doc = s->doc();
        w.setTool(Tool::Move);
        s->addLayer();
        const int red = doc.active();
        doc.activeLayer()->pixels.fillRect({20, 20, 100, 100}, {255, 0, 0, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        doc.activeLayer()->mask->pixels.fillRect({80, 0, 30, 160}, {0, 0, 0, 255});
        s->setMaskLinked(false);
        s->setEditingMask(false);
        s->commit(QStringLiteral("Masque fixe"));
        const auto seen = [&](int x) {
            const QImage view = canvasView(canvas);
            return view.pixelColor((canvas->fromDoc({double(x), 55}) * view.devicePixelRatio()).toPoint());
        };
        const auto move = [&](int dx) {
            w.tools().transform.x += dx;
            canvas->update();
        };
        const auto begin = [&] { return canvas->beginTransform(CanvasWidget::TransformMode::Free); };
        const int base = s->history().index();
        QVERIFY(begin());
        QCOMPARE(seen(90), QColor(Qt::white));
        move(40);
        QCOMPARE(seen(90), QColor(Qt::white));
        QCOMPARE(seen(130), QColor(Qt::red)); // la bande autrefois cachée se révèle
        QCOMPARE(seen(45), QColor(Qt::white));
        QCOMPARE(s->history().index(), base);
        move(10);
        QCOMPARE(seen(100), QColor(Qt::white));
        QCOMPARE(seen(140), QColor(Qt::red));
        canvas->cancelTransform();
        QCOMPARE(seen(45), QColor(Qt::red));
        QCOMPARE(seen(140), QColor(Qt::white));
        QCOMPARE(s->history().index(), base);
        // Les pixels sélectionnés passent sous le masque, les autres restent à leur place.
        s->combineSelection(img::Mask::rect(240, 160, {40, 20, 40, 100}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        QVERIFY(begin());
        move(60);
        QCOMPARE(seen(30), QColor(Qt::red));
        QCOMPARE(seen(55), QColor(Qt::white));
        QCOMPARE(seen(105), QColor(Qt::white));
        QCOMPARE(seen(125), QColor(Qt::red));
        canvas->cancelTransform();
        s->deselect();
        // Une torsion doit conserver le même masque aux coordonnées du document.
        QVERIFY(begin());
        move(40);
        w.tools().transform.makeQuad();
        (*w.tools().transform.quad)[1] += QPointF(10, -5);
        canvas->update();
        QCOMPARE(seen(90), QColor(Qt::white));
        QCOMPARE(seen(130), QColor(Qt::red));
        canvas->commitTransform();
        QCOMPARE(s->render().pixelColor(90, 55), QColor(Qt::white));
        QCOMPARE(s->render().pixelColor(130, 55), QColor(Qt::red));
        s->undo();
        // L'opacité du calque ne s'applique qu'une fois, même dans un groupe.
        doc.layer(red).opacity = 128;
        s->groupSelected(QStringLiteral("Dossier"));
        const int group = doc.active();
        QVERIFY(doc.layer(group).group);
        QVERIFY(begin());
        move(40);
        const QColor pink = seen(130);
        QCOMPARE(seen(90), QColor(Qt::white));
        QCOMPARE(pink, QColor(255, 127, 127));
        canvas->commitTransform();
        QCOMPARE(s->render().pixelColor(130, 55), pink);
        QCOMPARE(s->render().pixelColor(90, 55), QColor(Qt::white));
        s->undo();
        // Le masque propre du groupe découpe tous ses enfants, sans les entraîner.
        doc.layer(red).opacity = 255;
        doc.layer(red).mask->enabled = false;
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        doc.layer(group).mask->pixels.fillRect({80, 0, 30, 160}, {0, 0, 0, 255});
        s->setMaskLinked(false);
        s->setEditingMask(false);
        QVERIFY(begin());
        move(40);
        QCOMPARE(seen(90), QColor(Qt::white));
        QCOMPARE(seen(130), QColor(Qt::red));
        canvas->cancelTransform();
        doc.layer(group).mask->enabled = false;
        QVERIFY(begin());
        move(40);
        QCOMPARE(seen(90), QColor(Qt::red));
        canvas->cancelTransform();
    }

    void transformClippedPreview()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto square = [&](img::Rect r, img::Rgba8 color) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect(r, color);
            return s->doc().active();
        };
        const int base = square({40, 40, 60, 60}, {255, 0, 0, 255});
        const int top = square({80, 40, 60, 60}, {0, 0, 255, 255});
        s->doc().layer(top).clipped = true;
        const auto seen = [&](double x, double y) { return canvasView(canvas).pixelColor(canvas->fromDoc({x, y}).toPoint() * canvas->devicePixelRatioF()); };
        const auto thumbnail = [&] {
            QImage below, above;
            return canvas->navigatorThumbnail(256, below, above);
        };
        w.setTool(Tool::Move);
        // Le calque écrêté ne se montre qu'à travers sa base
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Free));
        QCOMPARE(seen(90, 70), QColor(Qt::blue));
        QCOMPARE(seen(120, 90), QColor(Qt::white));
        QCOMPARE(thumbnail().pixelColor(120, 90), QColor(Qt::white));
        canvas->cancelTransform();
        // La base emporte le calque écrêté, qui reste en place
        s->setActiveLayer(base);
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Free));
        QCOMPARE(seen(60, 90), QColor(Qt::red));
        QCOMPARE(seen(90, 70), QColor(Qt::blue));
        w.tools().transform.x += 30;
        canvas->update();
        QCOMPARE(seen(120, 90), QColor(Qt::blue));
        QCOMPARE(seen(50, 90), QColor(Qt::white));
        const QImage moved = thumbnail();
        QCOMPARE(moved.pixelColor(120, 90), QColor(Qt::blue));
        QCOMPARE(moved.pixelColor(50, 90), QColor(Qt::white));
        QCOMPARE(moved.pixelColor(135, 90), QColor(Qt::white));
        canvas->cancelTransform();
        // Le masque fixe de la base cache également ce qui est écrêté dessus.
        auto& d = s->doc();
        d.layer(base).mask.emplace();
        d.layer(base).mask->linked = false;
        d.layer(base).mask->pixels.fillRect({85, 40, 15, 60}, {0, 0, 0, 255});
        QVERIFY(canvas->beginTransform());
        w.tools().transform.x += 30;
        canvas->update();
        QCOMPARE(seen(90, 85), QColor(Qt::white));
        QCOMPARE(seen(120, 85), QColor(Qt::blue));
        const QImage masked = thumbnail();
        QCOMPARE(masked.pixelColor(90, 85), QColor(Qt::white));
        QCOMPARE(masked.pixelColor(120, 85), QColor(Qt::blue));
        canvas->cancelTransform();
        // Sur le calque écrêté, c'est la base qui se révèle dans l'ouverture.
        d.layer(base).mask.reset();
        d.layer(top).mask.emplace();
        d.layer(top).mask->linked = false;
        d.layer(top).mask->pixels.fillRect({66, 40, 10, 60}, {0, 0, 0, 255});
        s->setActiveLayer(top);
        QVERIFY(canvas->beginTransform());
        w.tools().transform.x -= 30;
        canvas->update();
        QCOMPARE(seen(70, 85), QColor(Qt::red));
        QCOMPARE(seen(90, 85), QColor(Qt::blue));
        QCOMPARE(seen(105, 85), QColor(Qt::white));
        canvas->cancelTransform();
    }

    // Ce que la boîte de transformation transforme se montre à sa place dans la pile (PhotoCraft #17296), et la flèche du point
    // de référence est noire, bordée de blanc (#12587)
    void transformBlendsInPlace()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(200, 160, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        auto& t = w.tools().transform;
        const auto fill = [&](QRect r, img::Rgba8 color) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({r.x(), r.y(), r.width(), r.height()}, color);
            return s->doc().active();
        };
        const auto seen = [&](QPoint p) { return canvasView(canvas).pixelColor(canvas->fromDoc(QPointF(p) + QPointF(0.5, 0.5)).toPoint() * canvas->devicePixelRatioF()); };
        const auto thumbnail = [&] {
            QImage below, above;
            return canvas->navigatorThumbnail(200, below, above);
        };
        const auto apart = [](QColor a, QColor b) { return std::max({std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())}); };
        // L'aperçu, le Navigateur puis l'image validée, aux mêmes points
        const auto same = [&](const QList<QPoint>& points) {
            canvas->update();
            QList<QColor> view, small;
            const QImage navigator = thumbnail();
            for (const QPoint p : points) view << seen(p), small << navigator.pixelColor(p);
            canvas->commitTransform();
            const QImage done = s->render();
            s->undo();
            for (int i = 0; i < points.size(); ++i) {
                const QColor want = done.pixelColor(points[i]);
                if (apart(view[i], want) <= 3 && apart(small[i], want) <= 3) continue;
                qWarning() << points[i] << "vu" << view[i] << "navigateur" << small[i] << "voulu" << want;
                return false;
            }
            return true;
        };
        w.setTool(Tool::Move);
        fill({40, 40, 80, 80}, {255, 140, 0, 255});
        const int blue = fill({20, 20, 40, 40}, {60, 120, 255, 255});
        fill({70, 0, 10, 160}, {0, 90, 0, 255});
        // Un calque au-dessus, en Produit, le reste pendant la transformation (PhotoCraft #27067)
        const uint64_t above = s->doc().layer(s->doc().active()).uid;
        const auto show = [&](bool on) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).uid == above) s->setLayerVisible(i, on);
        };
        s->doc().activeLayer()->blend = img::BlendMode::Multiply;
        s->commit(QStringLiteral("Produit"));
        s->setActiveLayer(blue);
        QVERIFY(canvas->beginTransform() && s->needsMaskedTransformPreview());
        t.x += 20, t.y += 10;
        QVERIFY(same({{30, 30}, {64, 64}, {75, 60}, {74, 40}, {110, 50}}));
        s->setActiveLayer(blue);
        s->groupSelected(QStringLiteral("Groupe"));
        const int group = s->doc().active();
        QVERIFY(s->doc().layer(group).group && s->doc().layer(group).blend == img::BlendMode::PassThrough);
        s->commit(QStringLiteral("Pile"));
        const QList<QPoint> points{{10, 10}, {30, 30}, {48, 48}, {56, 46}, {64, 64}, {75, 60}, {110, 50}};
        const auto moved = [&](bool inPlace) {
            s->setActiveLayer(group);
            if (!canvas->beginTransform() || s->needsMaskedTransformPreview() != inPlace) return false;
            t.x += 20, t.y += 10;
            return same(points);
        };
        s->setActiveLayer(group);
        show(false);
        QVERIFY(canvas->beginTransform());
        QVERIFY(!s->needsMaskedTransformPreview()); // des calques en mode Normal : l'image flottante suffit
        canvas->cancelTransform();
        show(true);
        img::Layer& child = s->doc().layer(blue);
        child.blend = img::BlendMode::Multiply;
        s->commit(QStringLiteral("Produit"));
        QVERIFY(moved(true));
        s->setActiveLayer(group);
        QVERIFY(canvas->beginTransform());
        t.angle = 90;
        QVERIFY(same(points));
        // Hors du mode Transfert, le groupe garde le mode de ses calques pour lui
        s->doc().layer(group).blend = img::BlendMode::Normal;
        s->commit(QStringLiteral("Normal"));
        show(false);
        QVERIFY(canvas->beginTransform() && !s->needsMaskedTransformPreview());
        canvas->cancelTransform();
        show(true);
        s->doc().layer(group).blend = img::BlendMode::PassThrough;
        s->doc().layer(group).opacity = 128;
        s->doc().layer(blue).blend = img::BlendMode::Normal;
        auto style = std::make_shared<img::LayerStyle>();
        style->items = {img::defaultEffect(img::FxKind::ColorOverlay)};
        style->items[0].blend = img::BlendMode::Normal;
        s->doc().layer(blue).style = style;
        s->commit(QStringLiteral("Incrustation"));
        show(false);
        QVERIFY(canvas->beginTransform() && !s->needsMaskedTransformPreview());
        canvas->cancelTransform();
        show(true);
        style = std::make_shared<img::LayerStyle>(*style);
        style->items[0].blend = img::BlendMode::Multiply;
        s->doc().layer(blue).style = style;
        s->commit(QStringLiteral("Incrustation en Produit"));
        QVERIFY(moved(true));

        // Alt : la flèche du point de référence
        s->setActiveLayer(group);
        QVERIFY(canvas->beginTransform());
        const QPointF inside = canvas->fromDoc({40, 40});
        QTest::mouseMove(canvas, inside.toPoint());
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::AltModifier);
        const QImage arrow = canvas->cursor().pixmap().toImage();
        QVERIFY(!arrow.isNull() && canvas->cursor().hotSpot() == QPoint(1, 1));
        for (int y = 0; y < arrow.height(); ++y)
            for (int x = 0; x < arrow.width(); ++x)
                if (const QColor c = arrow.pixelColor(x, y); c.alpha() > 60) QVERIFY(std::abs(c.red() - c.green()) < 8 && std::abs(c.green() - c.blue()) < 8);
        QVERIFY(arrow.pixelColor(4, 8).lightness() < 20 && arrow.pixelColor(4, 8).alpha() == 255);
        QVERIFY(arrow.pixelColor(1, 9).lightness() > 200);
        QTest::keyRelease(canvas, Qt::Key_Alt);
        canvas->cancelTransform();

        // Echelle basée sur le contenu : le mode, l'opacité, le masque et le calque du dessus agissent pendant le geste
        s->setActiveLayer(group + 1);
        const int plain = fill({100, 20, 60, 40}, {200, 60, 160, 255});
        s->commit(QStringLiteral("Bande"));
        QTRY_VERIFY(w.command(QStringLiteral("edit.contentAwareScale"))->isEnabled());
        const auto scaled = [&](bool inPlace, const QList<QPoint>& at) {
            w.command(QStringLiteral("edit.contentAwareScale"))->trigger();
            if (!canvas->isTransforming() || !t.contentAware || s->contentAwareInPlace() != inPlace) return false;
            t.scaleX = 2;
            t.x -= 30; // de 40 à 160
            return same(at);
        };
        const QList<QPoint> band{{30, 40}, {50, 50}, {60, 30}, {75, 40}, {100, 50}, {150, 40}, {150, 55}, {180, 40}};
        QVERIFY(scaled(false, band));
        s->doc().layer(plain).blend = img::BlendMode::Multiply;
        s->doc().layer(plain).opacity = 160;
        s->doc().layer(plain).mask.emplace();
        s->doc().layer(plain).mask->pixels.fillRect({120, 0, 80, 45}, {0, 0, 0, 255});
        s->setEditingMask(false);
        s->commit(QStringLiteral("Fusion"));
        QVERIFY(scaled(true, band));
        fill({140, 0, 20, 160}, {0, 90, 0, 255});
        s->setActiveLayer(plain);
        s->commit(QStringLiteral("Dessus"));
        QVERIFY(scaled(true, band));
        // En 16 bits, les pixels de l'aperçu prennent la profondeur du document
        QVERIFY(img::convertDepth(s->doc(), img::SampleType::U16, false, "Arrière-plan", "Calque 1"));
        s->commit(QStringLiteral("16 bits"));
        QVERIFY(scaled(true, band));
    }

    // Le tracé de travail non choisi (celui d'un PSD, ou le panneau cliqué dans le vide) se montre avec les outils de tracé, et
    // avec Ctrl d'un outil de forme ; il s'y modifie. Entrée ou une sélection faite de lui le cache (PhotoCraft #25464, #6079)
    void shownWorkPath()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        w.tools().penShape = false;
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &e);
        };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods) {
            send(QEvent::MouseButtonPress, from, mods);
            send(QEvent::MouseMove, (from + to) / 2, mods);
            send(QEvent::MouseMove, to, mods);
            send(QEvent::MouseButtonRelease, to, mods);
        };
        const auto click = [&](QPointF at) {
            send(QEvent::MouseButtonPress, at, {});
            send(QEvent::MouseButtonRelease, at, {});
        };
        const auto work = [&]() -> img::Subpath& { return s->pathAt(0)->subpaths.front(); };
        const auto shown = [&] { // du bleu du tracé au milieu de son côté du haut
            const QImage view = canvas->grab().toImage();
            const QPoint at = (canvas->fromDoc({150, 50}) * view.devicePixelRatio()).toPoint();
            for (int dy = -2; dy <= 2; ++dy)
                if (const QColor c = view.pixelColor(at.x(), at.y() + dy); c.blue() > c.red() + 60) return true;
            return false;
        };
        const auto reset = [&](bool closed = true) {
            s->setActivePath(-1);
            s->drawingPath();
            img::Subpath sp;
            sp.closed = closed;
            sp.knots = {img::Knot::corner(100, 50), img::Knot::corner(200, 50), img::Knot::corner(200, 150), img::Knot::corner(100, 150)};
            s->pathAt(0)->subpaths = {sp};
            s->pathEdited(QStringLiteral("essai"));
            s->setActivePath(-1);
        };
        reset();
        // Montré par les outils de tracé, et le temps de Ctrl par un outil de forme
        w.setTool(Tool::Brush);
        QVERIFY(!shown());
        for (const Tool t : {Tool::Pen, Tool::PathSelection, Tool::DirectSelection, Tool::AddAnchorPoint}) {
            w.setTool(t);
            QVERIFY(shown());
        }
        w.setTool(Tool::Rectangle);
        QVERIFY(!shown());
        QTest::keyPress(canvas, Qt::Key_Control);
        QVERIFY(shown());
        QTest::keyRelease(canvas, Qt::Key_Control);
        QVERIFY(!shown());
        // Ctrl + glisser le déplace, en un état ; l'intérieur suffit, à côté il ne se passe rien
        int before = s->history().index();
        const int layers = s->doc().layerCount();
        drag({300, 220}, {320, 240}, Qt::ControlModifier);
        QVERIFY(s->history().index() == before && s->activePath() == -1);
        drag({150, 100}, {165, 120}, Qt::ControlModifier);
        QVERIFY(std::abs(work().knots[0].anchor.x - 115) < 0.01 && std::abs(work().knots[0].anchor.y - 70) < 0.01);
        QVERIFY(s->history().index() == before + 1 && s->doc().layerCount() == layers && w.tools().tool == Tool::Rectangle);
        // Sélection de tracé, Sélection directe, Ajout de point
        for (const Tool t : {Tool::PathSelection, Tool::DirectSelection}) {
            reset();
            w.setTool(t);
            drag({100, 50}, {90, 45}, {});
            QVERIFY(std::abs(work().knots[0].anchor.x - 90) < 0.01);
            QVERIFY(std::abs(work().knots[1].anchor.x - (t == Tool::PathSelection ? 190 : 200)) < 0.01);
        }
        reset();
        w.setTool(Tool::AddAnchorPoint);
        click({150, 50});
        QCOMPARE(work().knots.size(), size_t(5));
        // La Plume reprend un bout du tracé ouvert ; ailleurs, un nouveau tracé de travail remplace l'ancien
        reset(false);
        w.setTool(Tool::Pen);
        click({100, 150});
        click({60, 200});
        QVERIFY(s->paths().size() == 1 && work().knots.size() == 5);
        QTest::keyClick(canvas, Qt::Key_Escape);
        reset(false);
        click({300, 200});
        QVERIFY(s->paths().size() == 1 && work().knots.size() == 1);
        QTest::keyClick(canvas, Qt::Key_Escape);
        // Suppr : le tracé montré s'en va
        reset();
        w.setTool(Tool::PathSelection);
        QTest::keyClick(canvas, Qt::Key_Delete);
        QVERIFY(s->paths().empty() && s->doc().layerCount() == layers);
        // Ctrl + Entrée : la sélection vient de lui, et il n'est plus ni choisi, ni montré, ni saisi par Ctrl
        reset();
        QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        QVERIFY(s->doc().hasSelection() && s->activePath() == -1 && s->paths().size() == 1);
        s->deselect();
        QVERIFY(!shown() && s->shownWorkPath() == -1);
        QVERIFY(!canvas->deletableTargetPath());
        w.setTool(Tool::Rectangle);
        before = s->history().index();
        drag({150, 100}, {165, 120}, Qt::ControlModifier);
        QVERIFY(s->history().index() == before);
        // Choisi dans le panneau, il redevient montré, et le reste une fois quitté ; Entrée le cache aussi
        w.setTool(Tool::PathSelection);
        s->setActivePath(0);
        s->setActivePath(-1);
        QVERIFY(shown());
        s->setActivePath(0);
        w.setTool(Tool::Pen);
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(s->activePath() == -1 && !shown());
        // Le bouton « Forme » de la barre d'options le prend quand il est montré
        s->setActivePath(0);
        s->setActivePath(-1);
        w.setTool(Tool::Pen);
        auto* shape = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget()->findChild<QPushButton*>(QStringLiteral("pathMakeShape"));
        QVERIFY(shape);
        shape->click();
        QVERIFY(s->doc().layerCount() == layers + 1 && s->doc().activeLayer()->shape);
        s->undo();
        // Une forme active devant lui : il n'est pas saisi
        s->setActivePath(0);
        s->setActivePath(-1);
        w.setTool(Tool::Rectangle);
        s->newShapeLayer({{*img::Path{{work()}}.subpaths.begin()}}, {255, 0, 0, 255}, QStringLiteral("F"));
        s->setActivePath(-1);
        const auto kept = *s->pathAt(0);
        drag({150, 100}, {165, 120}, Qt::ControlModifier);
        QVERIFY(*s->pathAt(0) == kept);
    }

    // Rien de choisi dans le panneau Tracés : les commandes visent le tracé de travail montré, même devant une forme active,
    // sinon le tracé du calque ; la Sélection de tracé et Suppr, la forme d'abord (PhotoCraft active_path_name, target_path)
    void commandsWithoutChosenPath()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        w.tools().penShape = false;
        const auto square = [](double x, double y, double side) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)};
            return sp;
        };
        const auto loaded = [&](int x, int y) { return s->doc().hasSelection() && s->doc().selection().at(x, y) == 255; };
        const auto load = [&] {
            s->deselect();
            QTest::keyClick(canvas, Qt::Key_Return, Qt::ControlModifier);
        };
        s->drawingPath();
        s->pathAt(0)->subpaths = {square(20, 20, 60)};
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(-1);
        w.setTool(Tool::Pen);
        // Une forme qui devient active se montre et se modifie sans être choisie : les commandes gardent le tracé de travail
        s->newShapeLayer({{square(200, 100, 80)}}, {255, 0, 0, 255}, QStringLiteral("F"));
        QCOMPARE(s->activePath(), Session::kLayerPath);
        QVERIFY(s->chosenPath() == -1 && s->targetPath() == 0 && s->toolPath() == Session::kLayerPath);
        load();
        QVERIFY(loaded(50, 50) && !loaded(240, 140));
        // Le tracé de travail caché, puis la forme choisie : tout la vise
        QVERIFY(s->shownWorkPath() == -1 && s->targetPath() == Session::kLayerPath);
        s->setActivePath(0);
        s->setActivePath(Session::kLayerPath);
        QVERIFY(s->chosenPath() == Session::kLayerPath && s->targetPath() == Session::kLayerPath && s->toolPath() == Session::kLayerPath);
        load();
        QVERIFY(loaded(240, 140) && !loaded(50, 50));
        // Plus rien de choisi : les commandes prennent le tracé de travail, qui se cache, puis la forme
        s->setActivePath(-1);
        QVERIFY(s->targetPath() == 0 && s->toolPath() == -1 && !canvas->deletableTargetPath());
        const auto items = w.canvasContextItems({50, 50});
        const auto row = [&](const QString& label) { return std::ranges::find_if(items, [&](const auto& one) { return one.label == label; }); };
        QVERIFY(row(QStringLiteral("Supprimer le tracé"))->enabled && row(QStringLiteral("Créer une sélection…"))->enabled);
        load();
        QVERIFY(loaded(50, 50) && !loaded(240, 140) && s->shownWorkPath() == -1);
        QCOMPARE(s->targetPath(), Session::kLayerPath);
        load();
        QVERIFY(loaded(240, 140) && !loaded(50, 50) && s->chosenPath() == -1);
        s->deselect();
        // Un masque vectoriel non choisi, sans tracé de travail montré
        s->setActiveLayer(0);
        s->addLayer();
        QCOMPARE(s->targetPath(), -1);
        s->doc().activeLayer()->vmask = img::VectorMask{};
        s->doc().activeLayer()->vmask->path.subpaths = {square(300, 200, 40)};
        s->commit(QStringLiteral("essai"));
        QVERIFY(s->activePath() == -1 && s->targetPath() == Session::kLayerPath && s->toolPath() == -1);
        load();
        QVERIFY(loaded(320, 220) && !loaded(50, 50));
        // « Créer : Forme » n'en fait pas une copie
        QVERIFY(s->shapeFromPath(s->targetPath(), {255, 0, 0, 255}, {}) < 0);
        s->setUnsaved(false);
    }

    // Un calque de forme actif : son tracé n'est pas choisi dans le panneau Tracés. En mode Tracé, la Plume et les outils de forme
    // commencent donc un tracé de travail au lieu de s'ajouter à la forme ; choisi, il reçoit le dessin (PhotoCraft selected_path)
    void activeShapeStaysUnchosen()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        auto* rows = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(rows);
        const auto send = [&](QEvent::Type type, QPointF doc) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &e);
        };
        const auto click = [&](QPointF at) {
            send(QEvent::MouseButtonPress, at);
            send(QEvent::MouseButtonRelease, at);
        };
        const auto triangle = [&](QPointF at) {
            click(at);
            click(at + QPointF(60, 0));
            click(at + QPointF(30, 40));
            click(at);
        };
        const auto shapeSubs = [&] { return s->doc().activeLayer()->vmask->path.subpaths.size(); };
        img::Subpath square;
        square.closed = true;
        square.knots = {img::Knot::corner(200, 100), img::Knot::corner(280, 100), img::Knot::corner(280, 180), img::Knot::corner(200, 180)};
        s->newShapeLayer({{square}}, {255, 0, 0, 255}, QStringLiteral("F"));
        const int shape = s->doc().activeOrNone();
        const auto unchosen = [&] { return s->chosenPath() == -1 && s->toolPath() == Session::kLayerPath && !rows->list()->currentItem(); };
        QVERIFY(unchosen() && s->paths().empty() && s->hasLayerPath());
        // Quitter le calque et y revenir ne la choisit pas non plus, ni un clic de la Sélection de tracé
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(unchosen());
        w.setTool(Tool::PathSelection);
        click({240, 140});
        QVERIFY(unchosen() && !canvas->pathSelection().empty());
        // La liste qui reçoit le clavier non plus
        s->newPath(QStringLiteral("Tracé 1"));
        s->setActivePath(-1); // choisi, un tracé enregistré le resterait (savedPathStaysChosen)
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        rows->show();
        QFocusEvent in(QEvent::FocusIn);
        QApplication::sendEvent(rows->list(), &in);
        QVERIFY(unchosen());
        rows->list()->setCurrentRow(0); // la ligne se choisit ensuite
        QCOMPARE(s->activePath(), 0);
        s->deletePath(0);
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(unchosen() && s->paths().empty());
        // Plume en mode Tracé : un nouveau tracé de travail, choisi à la fin du dessin
        w.tools().penShape = false;
        w.setTool(Tool::Pen);
        triangle({40, 40});
        QCOMPARE(s->paths().size(), size_t(1));
        QVERIFY(s->paths()[0].work && s->paths()[0].path.subpaths.size() == 1 && s->activePath() == 0 && rows->list()->currentRow() == 0);
        QCOMPARE(shapeSubs(), size_t(1));
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(s->chosenPath() == 0 && s->activePath() == 0 && rows->list()->currentRow() == 0); // le tracé de travail le reste
        s->setActivePath(-1);
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(unchosen() && s->targetPath() == 0);
        // Outil de forme en mode Tracé : le dessin remplace le tracé de travail non choisi
        w.tools().shape.mode = ToolState::ShapeMode::Path;
        w.setTool(Tool::Rectangle);
        send(QEvent::MouseButtonPress, {20, 200});
        send(QEvent::MouseMove, {60, 220});
        send(QEvent::MouseMove, {90, 250});
        send(QEvent::MouseButtonRelease, {90, 250});
        QVERIFY(s->paths().size() == 1 && s->paths()[0].path.subpaths.size() == 1 && s->activePath() == 0);
        QCOMPARE(shapeSubs(), size_t(1));
        // Ctrl + Entrée cache le tracé de travail choisi : la forme se montre à nouveau, sans être choisie
        s->forgetPath();
        QVERIFY(unchosen() && s->shownWorkPath() == -1);
        // La ligne de la forme cliquée dans le panneau : la Plume s'y ajoute
        rows->list()->setCurrentRow(1);
        QVERIFY(s->chosenPath() == Session::kLayerPath);
        w.setTool(Tool::Pen);
        triangle({40, 40});
        QCOMPARE(shapeSubs(), size_t(2));
        QVERIFY(s->paths()[0].path.subpaths.size() == 1 && rows->list()->currentRow() == 1);
        // En mode Forme, ajoutée au calque de forme, elle y va sans que la forme soit choisie d'abord, puis la choisit
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(unchosen());
        w.tools().penShape = true;
        w.tools().shape.newLayer = false;
        triangle({300, 200});
        QCOMPARE(shapeSubs(), size_t(3));
        QVERIFY(s->doc().activeOrNone() == shape && s->chosenPath() == Session::kLayerPath);
        w.tools().shape.newLayer = true;
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        s->setUnsaved(false);
    }

    // Un tracé enregistré choisi le reste quand un calque de forme devient actif ou se crée : les outils et les commandes le
    // visent d'abord, la Sélection directe atteint quand même la forme, et un clic dessus avec la Sélection de tracé la prend
    // (PhotoCraft selected_path, target_path, direct_select::active_paths, untarget_saved_path_off)
    void savedPathStaysChosen()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        auto* rows = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(rows);
        const auto square = [](double x, double y, double side) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)};
            return sp;
        };
        const auto send = [&](QEvent::Type type, QPointF doc) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &e);
        };
        const auto drag = [&](QPointF from, QPointF to) {
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, (from + to) / 2);
            send(QEvent::MouseMove, to);
            send(QEvent::MouseButtonRelease, to);
        };
        const int saved = s->newPath(QStringLiteral("Tracé 1"));
        s->setActivePath(saved);
        s->pathAt(saved)->subpaths = {square(20, 20, 60)};
        s->pathEdited(QStringLiteral("essai"));
        const auto chosen = [&] { return s->chosenPath() == saved && s->activePath() == saved && s->targetPath() == saved && s->toolPath() == saved && rows->list()->currentRow() == saved; };
        // Une forme créée, puis quittée et reprise
        s->newShapeLayer({{square(200, 100, 80)}}, {255, 0, 0, 255}, QStringLiteral("F"));
        const int shape = s->doc().activeOrNone();
        QVERIFY(chosen() && s->hasLayerPath());
        s->setActiveLayer(0);
        QVERIFY(chosen());
        s->setActiveLayer(shape);
        QVERIFY(chosen());
        const auto shapeAt = [&] { return s->doc().layer(shape).vmask->path.subpaths[0].knots[0].anchor; };
        const auto savedAt = [&] { return s->pathAt(saved)->subpaths[0].knots[0].anchor; };
        // Sélection directe : un point du tracé choisi, puis un point de la forme, sans la choisir
        w.setTool(Tool::DirectSelection);
        drag({20, 20}, {30, 25});
        QVERIFY(chosen() && std::abs(savedAt().x - 30) < 1 && shapeAt().x == 200);
        drag({200, 100}, {210, 110});
        QVERIFY(chosen() && s->editedPath() == Session::kLayerPath);
        QVERIFY(std::abs(shapeAt().x - 210) < 1 && std::abs(shapeAt().y - 110) < 1 && std::abs(savedAt().x - 30) < 1);
        // Le calque quitté, ses points choisis ne passent pas au tracé
        QVERIFY(!canvas->pathSelection().empty());
        s->setActiveLayer(0);
        QVERIFY(chosen() && s->editedPath() == saved && canvas->pathSelection().empty());
        s->setActiveLayer(shape);
        // La Plume en mode Tracé dessine dans le tracé choisi
        w.tools().penShape = false;
        w.setTool(Tool::Pen);
        for (const QPointF at : {QPointF(100, 200), QPointF(150, 200), QPointF(125, 240), QPointF(100, 200)}) {
            send(QEvent::MouseButtonPress, at);
            send(QEvent::MouseButtonRelease, at);
        }
        QVERIFY(chosen() && s->pathAt(saved)->subpaths.size() == 2 && s->doc().layer(shape).vmask->path.subpaths.size() == 1);
        // En mode Forme, elle crée sa forme et la choisit
        w.tools().penShape = true;
        for (const QPointF at : {QPointF(300, 200), QPointF(350, 200), QPointF(325, 240), QPointF(300, 200)}) {
            send(QEvent::MouseButtonPress, at);
            send(QEvent::MouseButtonRelease, at);
        }
        QVERIFY(s->doc().activeOrNone() != shape && s->doc().activeLayer()->shape);
        QCOMPARE(s->doc().activeLayer()->vmask->path.subpaths[0].knots.size(), size_t(3));
        QVERIFY(s->chosenPath() == Session::kLayerPath && s->pathAt(saved)->subpaths.size() == 2);
        w.tools().penShape = false;
        // Sélection de tracé : hors des composants du tracé choisi, le clic prend la forme et abandonne le tracé
        s->setActivePath(saved);
        s->setActiveLayer(shape);
        QVERIFY(chosen());
        w.setTool(Tool::PathSelection);
        send(QEvent::MouseButtonPress, {50, 50});
        send(QEvent::MouseButtonRelease, {50, 50});
        QVERIFY(chosen());
        send(QEvent::MouseButtonPress, {250, 150});
        send(QEvent::MouseButtonRelease, {250, 150});
        QVERIFY(s->chosenPath() == -1 && s->activePath() == Session::kLayerPath && !canvas->pathSelection().empty());
        // « Créer : Forme » d'après un tracé de travail placé avant lui : le tracé choisi garde sa ligne
        s->setActivePath(-1);
        const int work = s->drawingPath();
        s->pathAt(work)->subpaths = {square(100, 20, 40)};
        s->pathEdited(QStringLiteral("essai"));
        s->setActivePath(saved);
        const std::string name = s->paths()[static_cast<size_t>(s->activePath())].name;
        QVERIFY(s->shapeFromPath(work, {255, 0, 0, 255}, {}) >= 0);
        QVERIFY(s->activePath() >= 0 && s->paths()[static_cast<size_t>(s->activePath())].name == name);
        s->setUnsaved(false);
    }

    // Annuler et rétablir un trait ne refont que les tuiles peintes ; la vue est la même qu'entièrement recomposée
    void undoRefreshesPaintedTilesOnly()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(1500, 1200, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        s->addLayer();
        auto style = std::make_shared<img::LayerStyle>();
        style->items = {img::defaultEffect(img::FxKind::DropShadow)};
        s->doc().layer(1).style = style;
        s->commit(QStringLiteral("Style"));
        canvas->fitToWindow();
        const auto send = [&](QEvent::Type type, QPointF doc) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &e);
        };
        w.setTool(Tool::Brush);
        w.tools().brush.size = 60;
        canvas->grab();
        const int states = s->history().count();
        send(QEvent::MouseButtonPress, {600, 600});
        send(QEvent::MouseMove, {700, 650});
        send(QEvent::MouseButtonRelease, {700, 650});
        QCOMPARE(s->history().count(), states + 1);
        const auto same = [&] {
            const QImage shown = canvas->grab().toImage();
            emit s->pixelsChanged(s->docRect());
            const QImage again = canvas->grab().toImage();
            return shown == again;
        };
        for (const bool back : {true, false, true}) {
            QSignalSpy pixels(s, &Session::pixelsChanged);
            back ? s->undo() : s->redo();
            QCOMPARE(pixels.count(), 1);
            const QRect r = pixels.first().first().toRect();
            QVERIFY(r.contains(QRect(600, 600, 100, 50)) && r.width() <= 512 && r.height() <= 512);
            QVERIFY(same());
        }
        // Un réglage du calque, lui, change toute l'image
        s->undo();
        QSignalSpy pixels(s, &Session::pixelsChanged);
        s->redo();
        QCOMPARE(pixels.last().first().toRect(), s->docRect());
        QVERIFY(same());
    }

    // Un dégradé aligné sur le calque s'étire sur ses pixels : un trait qui en agrandit le cadre le change partout, à l'aller
    // comme à l'annulation
    void strokeStretchesGradientOverlay()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(1500, 1200, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        s->addLayer();
        auto style = std::make_shared<img::LayerStyle>();
        style->items = {img::defaultEffect(img::FxKind::GradientOverlay)};
        QVERIFY(style->items[0].gradient.align);
        s->doc().layer(1).style = style;
        s->commit(QStringLiteral("Style"));
        canvas->fitToWindow();
        const auto dab = [&](QPointF doc) {
            const QPointF at = canvas->fromDoc(doc);
            for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                QMouseEvent e(type, at, canvas->mapToGlobal(at), Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(canvas, &e);
            }
        };
        w.setTool(Tool::Brush);
        w.tools().brush.size = 200;
        dab({200, 200});
        canvas->grab();
        const auto same = [&] {
            const QImage shown = canvas->grab().toImage();
            emit s->pixelsChanged(s->docRect());
            return shown == canvas->grab().toImage();
        };
        dab({1300, 1000});
        QVERIFY2(same(), "trait");
        s->undo();
        QVERIFY2(same(), "annuler");
        s->redo();
        QVERIFY2(same(), "rétablir");
    }

    // De même pour le tracé de travail (PhotoCraft selected_document_geometry, active_paths) ; la Sélection de tracé rend alors le
    // calque de forme actif sans lui prendre sa place (untarget_saved_path_off ne vaut que pour un tracé enregistré)
    void workPathStaysChosen()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        auto* rows = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(rows);
        const auto square = [](double x, double y, double side) {
            img::Subpath sp;
            sp.closed = true;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)};
            return sp;
        };
        const auto send = [&](QEvent::Type type, QPointF doc) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &e);
        };
        const auto drag = [&](QPointF from, QPointF to) {
            send(QEvent::MouseButtonPress, from);
            send(QEvent::MouseMove, (from + to) / 2);
            send(QEvent::MouseMove, to);
            send(QEvent::MouseButtonRelease, to);
        };
        const int work = s->drawingPath();
        s->pathAt(work)->subpaths = {square(20, 20, 60)};
        s->pathEdited(QStringLiteral("essai"));
        const auto chosen = [&] {
            return s->chosenPath() == work && s->activePath() == work && s->targetPath() == work && s->toolPath() == work && rows->list()->currentRow() == work;
        };
        s->newShapeLayer({{square(200, 100, 80)}}, {255, 0, 0, 255}, QStringLiteral("F"));
        const int shape = s->doc().activeOrNone();
        QVERIFY(chosen() && s->paths().size() == 1);
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(chosen());
        const auto shapeAt = [&] { return s->doc().layer(shape).vmask->path.subpaths[0].knots[0].anchor; };
        const auto workAt = [&] { return s->pathAt(work)->subpaths[0].knots[0].anchor; };
        // Sélection directe : le tracé d'abord, la forme derrière lui sans la choisir
        w.setTool(Tool::DirectSelection);
        drag({20, 20}, {30, 25});
        QVERIFY(chosen() && std::abs(workAt().x - 30) < 1 && shapeAt().x == 200);
        drag({200, 100}, {210, 110});
        QVERIFY(chosen() && s->editedPath() == Session::kLayerPath && std::abs(shapeAt().x - 210) < 1 && std::abs(workAt().x - 30) < 1);
        // Un clic de la Sélection de tracé sur la forme rend son calque actif et garde le tracé
        s->setActiveLayer(0);
        w.setTool(Tool::PathSelection);
        send(QEvent::MouseButtonPress, {250, 150});
        send(QEvent::MouseButtonRelease, {250, 150});
        QVERIFY(s->doc().activeOrNone() == shape && chosen() && canvas->pathSelection().empty());
        drag({50, 50}, {60, 50});
        QVERIFY(chosen() && !canvas->pathSelection().empty() && std::abs(workAt().x - 40) < 1 && std::abs(shapeAt().x - 210) < 1);
        // Annuler et Rétablir gardent le choix
        s->undo();
        QVERIFY(chosen() && std::abs(workAt().x - 30) < 1);
        s->redo();
        QVERIFY(chosen());
        // Rien de choisi : la forme se montre de nouveau
        s->setActivePath(-1);
        s->setActiveLayer(0);
        s->setActiveLayer(shape);
        QVERIFY(s->chosenPath() == -1 && s->activePath() == Session::kLayerPath);
        s->setUnsaved(false);
    }

    // Modifier le tracé de travail non choisi ne le choisit pas : le panneau Tracés garde son choix, et les commandes le visent
    // quand même (PhotoCraft : direct_selection.target, à part de selected_path)
    void workPathStaysUnchosen()
    {
        MainWindow w;
        w.resize(1240, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(400, 300, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        w.tools().penShape = false;
        w.tools().autoAddDelete = true;
        auto* rows = qobject_cast<PathsPanel*>(w.panel(QStringLiteral("paths")));
        QVERIFY(rows);
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods) {
            const QPointF at = canvas->fromDoc(doc);
            QMouseEvent e(type, at, canvas->mapToGlobal(at), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
            QApplication::sendEvent(canvas, &e);
        };
        const auto drag = [&](QPointF from, QPointF to, Qt::KeyboardModifiers mods = {}) {
            send(QEvent::MouseButtonPress, from, mods);
            send(QEvent::MouseMove, (from + to) / 2, mods);
            send(QEvent::MouseMove, to, mods);
            send(QEvent::MouseButtonRelease, to, mods);
        };
        const auto click = [&](QPointF at) {
            send(QEvent::MouseButtonPress, at, {});
            send(QEvent::MouseButtonRelease, at, {});
        };
        const auto square = [](double x, double y, double side, bool closed = true) {
            img::Subpath sp;
            sp.closed = closed;
            sp.knots = {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)};
            return sp;
        };
        const auto workIndex = [&] {
            for (size_t i = 0; i < s->paths().size(); ++i)
                if (s->paths()[i].work) return static_cast<int>(i);
            return -1;
        };
        const auto work = [&]() -> img::Subpath& { return s->pathAt(workIndex())->subpaths.front(); };
        const auto steps = [&] { return s->history().index(); };
        const auto reset = [&](bool closed = true) {
            s->setActivePath(-1);
            s->drawingPath();
            s->pathAt(workIndex())->subpaths = {square(100, 50, 100, closed)};
            s->pathEdited(QStringLiteral("essai"));
            s->setActivePath(-1);
        };
        const auto unchosen = [&] { return s->activePath() == -1 && !rows->list()->currentItem() && s->shownWorkPath() == workIndex(); };
        // Chaque outil le modifie en un état, sans le choisir
        reset();
        w.setTool(Tool::PathSelection);
        int before = steps();
        drag({150, 100}, {165, 120});
        QVERIFY(std::abs(work().knots[0].anchor.x - 115) < 0.01 && steps() == before + 1);
        QVERIFY(unchosen());
        QCOMPARE(canvas->selectedComponents(), std::vector<int>{0});
        QTest::keyClick(canvas, Qt::Key_Right); // les flèches suivent les composants choisis
        QVERIFY(std::abs(work().knots[0].anchor.x - 116) < 0.01 && unchosen());
        reset();
        w.setTool(Tool::DirectSelection);
        before = steps();
        drag({100, 50}, {90, 45});
        QVERIFY(std::abs(work().knots[0].anchor.x - 90) < 0.01 && std::abs(work().knots[1].anchor.x - 200) < 0.01);
        QVERIFY(steps() == before + 1 && unchosen());
        drag({180, 30}, {220, 170}); // rectangle : les deux points de droite
        QCOMPARE(canvas->pathSelection(), (std::set<std::pair<int, int>>{{0, 1}, {0, 2}}));
        QVERIFY(unchosen());
        QTest::keyClick(canvas, Qt::Key_Delete);
        QVERIFY(workIndex() >= 0 && work().knots.size() == 2 && unchosen());
        for (const Tool t : {Tool::AddAnchorPoint, Tool::Pen}) {
            reset();
            w.setTool(t);
            click({150, 50});
            QCOMPARE(work().knots.size(), size_t(5));
            QVERIFY(unchosen());
        }
        reset();
        w.setTool(Tool::Rectangle);
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
        drag({150, 100}, {165, 120}, Qt::ControlModifier);
        QVERIFY(std::abs(work().knots[0].anchor.x - 115) < 0.01 && unchosen());
        // Un bout repris par la Plume : il n'est choisi qu'à la fin du dessin (PhotoCraft commit_path_current)
        const auto resume = [&] {
            reset(false);
            w.setTool(Tool::Pen);
            click({100, 150});
            QVERIFY(canvas->penSubpath() == 0 && unchosen());
            click({60, 200});
            QVERIFY(work().knots.size() == 5 && unchosen());
        };
        const auto chosen = [&] { return canvas->penSubpath() == -1 && workIndex() >= 0 && s->activePath() == workIndex() && rows->list()->currentItem(); };
        resume();
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(chosen());
        s->undo(); // fini, il reste choisi ; le tracé choisi n'est pas dans l'historique
        QVERIFY(work().knots.size() == 4 && s->activePath() == workIndex());
        resume();
        w.setTool(Tool::Brush); // un autre outil le finit
        QVERIFY(chosen());
        resume();
        click({100, 50}); // fermé sur le premier point
        QVERIFY(work().closed && chosen());
        resume();
        s->setActivePath(-1); // un clic dans le vide du panneau : le dessin continue
        QTest::keyClick(canvas, Qt::Key_Return); // Entrée le finit et le cache
        QVERIFY(canvas->penSubpath() == -1 && s->activePath() == -1 && s->shownWorkPath() == -1 && s->shownWorkPath(true) == workIndex());
        s->setActivePath(workIndex()); // le montrer à nouveau
        // Annuler les points ajoutés, puis la reprise : le dessin est abandonné, rien n'est choisi
        resume();
        s->undo();
        QVERIFY(work().knots.size() == 4 && canvas->penSubpath() == 0 && unchosen());
        s->undo();
        QVERIFY(work().knots.size() == 4 && canvas->penSubpath() == -1 && unchosen());
        w.setTool(Tool::Brush);
        QVERIFY(unchosen());
        // Repris par le premier point aussi ; les commandes le visent pendant le dessin
        reset(false);
        w.setTool(Tool::Pen);
        click({100, 50});
        QVERIFY(canvas->penSubpath() == 0 && unchosen() && s->targetPath() == workIndex());
        QCOMPARE(work().knots.back().anchor, (img::PathPoint{100, 50}));
        s->undo();
        QVERIFY(canvas->penSubpath() == -1 && unchosen() && work().knots.front().anchor == (img::PathPoint{100, 50}));
        // Un nouveau tracé de travail : choisi à la fin, lui aussi ; annulé, l'ancien revient, non choisi
        reset();
        click({300, 200});
        click({340, 200});
        QVERIFY(work().knots.size() == 2 && canvas->penSubpath() == 0 && unchosen());
        s->undo();
        s->undo();
        QVERIFY(work().knots.size() == 4 && work().closed && canvas->penSubpath() == -1 && unchosen());
        click({300, 200});
        click({340, 200});
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(work().knots.size() == 2 && chosen());
        // La Plume de courbure continue le bout choisi, qui n'est choisi dans le panneau qu'à la fin, par Échap
        reset(false);
        w.setTool(Tool::CurvaturePen);
        click({100, 150});
        QVERIFY(work().knots.size() == 4 && unchosen());
        click({60, 200});
        QVERIFY(work().knots.size() == 5 && canvas->penSubpath() == 0 && unchosen());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(chosen());
        // … et qu'Entrée oublie, comme avec la Plume (PhotoCraft #33412)
        reset(false);
        w.setTool(Tool::CurvaturePen);
        click({100, 150});
        click({60, 200});
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(work().knots.size() == 5 && canvas->penSubpath() == -1 && s->activePath() < 0 && s->shownWorkPath() < 0);
        // Modifié puis quitté pour le vide : la Plume le remplace, comme tout tracé de travail non choisi
        reset();
        w.setTool(Tool::PathSelection);
        drag({150, 100}, {165, 120});
        w.setTool(Tool::Pen);
        click({300, 200});
        QVERIFY(s->paths().size() == 1 && work().knots.size() == 1);
        QTest::keyClick(canvas, Qt::Key_Escape);
        // Les commandes le visent : sélection, fond, masque vectoriel, transformation ; pas la forme personnalisée ni le
        // masque d'un nouveau calque de remplissage, qui demandent un tracé choisi
        reset();
        w.setTool(Tool::PathSelection);
        drag({150, 100}, {165, 120});
        QVERIFY(unchosen());
        QCOMPARE(s->targetPath(), workIndex());
        QVERIFY(!w.command(QStringLiteral("edit.defineCustomShape"))->isEnabled());
        const auto items = w.canvasContextItems({165, 120});
        for (const QString& label : {QStringLiteral("Créer une sélection…"), QStringLiteral("Supprimer le tracé"), QStringLiteral("Remplir le sous-tracé…")}) {
            const auto it = std::ranges::find_if(items, [&](const auto& one) { return one.label == label; });
            QVERIFY2(it != items.end() && it->enabled, qPrintable(label));
        }
        QVERIFY(unchosen());
        QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Free));
        QVERIFY(s->transformingPath());
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!s->isTransforming() && unchosen());
        s->addLayer();
        QAction* mask = w.command(QStringLiteral("layer.vectorMask.currentPath"));
        QVERIFY(mask->isEnabled());
        mask->trigger();
        QVERIFY(s->doc().activeLayer()->vmask && s->doc().activeLayer()->vmask->path == *s->pathAt(workIndex()));
        s->undo();
        s->undo();
        // Un tracé enregistré choisi le reste quand la Sélection directe modifie celui de travail
        reset();
        s->newPath(QStringLiteral("T"));
        const int saved = s->activePath();
        s->pathAt(saved)->subpaths = {square(250, 200, 40)};
        s->pathEdited(QStringLiteral("essai"));
        const img::Path kept = *s->pathAt(saved);
        w.setTool(Tool::DirectSelection);
        drag({100, 50}, {90, 45});
        QVERIFY(std::abs(work().knots[0].anchor.x - 90) < 0.01);
        QVERIFY(s->activePath() == saved && *s->pathAt(saved) == kept);
        drag({250, 200}, {240, 190}); // puis le sien
        QVERIFY(std::abs(s->pathAt(saved)->subpaths[0].knots[0].anchor.x - 240) < 0.01 && std::abs(work().knots[0].anchor.x - 90) < 0.01);
        drag({90, 45}, {100, 50}); // le tracé de travail modifié en dernier : la Plume dessine dans le tracé choisi
        w.setTool(Tool::Pen);
        click({320, 60});
        click({360, 60});
        QVERIFY(s->activePath() == saved && s->pathAt(saved)->subpaths.size() == 2 && s->pathAt(saved)->subpaths[1].knots.size() == 2);
        QVERIFY(s->pathAt(workIndex())->subpaths.size() == 1);
        QTest::keyClick(canvas, Qt::Key_Escape);
        s->deletePath(saved, QStringLiteral("essai"));
        // Une action enregistrée le modifie sans le choisir non plus, à la lecture
        reset();
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Tracé"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        w.setTool(Tool::PathSelection);
        drag({150, 100}, {165, 120});
        panel->stop();
        QVERIFY(!panel->sets()[0].actions[0].steps.empty() && unchosen());
        reset();
        QVERIFY(std::abs(work().knots[0].anchor.x - 100) < 0.01);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(std::abs(work().knots[0].anchor.x - 115) < 0.01 && unchosen());
        // Une reprise de la Plume, enregistrée : une étape par point, et le tracé choisi à la fin
        reset(false);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Plume"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        w.setTool(Tool::Pen);
        click({100, 150});
        click({60, 200});
        QTest::keyClick(canvas, Qt::Key_Escape);
        panel->stop();
        const size_t kept2 = panel->sets()[0].actions[0].steps.size();
        reset(false);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(work().knots.size() == 5 && s->activePath() == workIndex());
        QCOMPARE(kept2, size_t(2));
        reset();
        w.setTool(Tool::PathSelection);
        // Et une commande du menu, sans tracé choisi : l'action le vise à la lecture
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Commande"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        const auto menu = w.canvasContextItems({165, 120});
        std::ranges::find_if(menu, [](const auto& one) { return one.label == QStringLiteral("Supprimer le tracé"); })->run();
        panel->stop();
        QVERIFY(s->paths().empty());
        reset();
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(s->paths().empty() && s->activePath() == -1);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest02> registered;

#include "test_02.moc"

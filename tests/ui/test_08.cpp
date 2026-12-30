#include "common.h"

#include <QStyledItemDelegate>

class UiTest08 : public UiTests {
    Q_OBJECT
private slots:
    // Marionnette et perspective : le masque vectoriel suit le calque quand il lui est lié ; annuler rend tout à l'identique
    void warpsMoveLinkedVectorMask()
    {
        QSettings().remove(QStringLiteral("puppet"));
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto fill = [&](bool linked) {
            s->editLayers(
                [linked](img::Document& d) {
                    const int i = d.addLayer("Barre");
                    d.layer(i).pixels.fillRect({50, 80, 200, 40}, {200, 60, 30, 255});
                    // Le masque cache les dix pixels de chaque bout, le haut et le bas ne coupent rien
                    img::VectorMask m;
                    m.path = img::rectShape(60, 60, 180, 80);
                    m.linked = linked;
                    d.layer(i).vmask = m;
                    d.layer(i).mask.emplace();
                    d.layer(i).mask->pixels.fillRect({100, 80, 10, 40}, {0, 0, 0, 255});
                    d.layer(i).mask->pixels.fillRect({200, 80, 10, 40}, {0, 0, 0, 255});
                    return true;
                },
                QStringLiteral("Test"));
        };
        const auto layer = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const auto shown = [&](int x, int y) { return s->render().pixelColor(x, y).green() < 120; };
        const img::PuppetWarp down{.pins = {{.src = {70, 100}, .dst = {70, 130}}, {.src = {230, 100}, .dst = {230, 130}}}};
        const std::vector<img::PerspectivePlane> planes{{{{{50, 80}, {250, 80}, {250, 120}, {50, 120}}}, {{{50, 80}, {290, 80}, {290, 120}, {50, 120}}}}};

        for (const bool linked : {true, false}) {
            fill(linked);
            const img::VectorMask path = *layer().vmask;
            const QImage before = s->render();
            QVERIFY(shown(65, 100) && !shown(55, 100) && !shown(245, 100));

            // Une translation de 30 pixels : tracé et masque de fusion descendent d'autant
            QVERIFY(canvas->beginPuppetWarp());
            // L'aperçu montre le calque à travers son masque vectoriel lié
            QCOMPARE(s->floatingImage().pixelColor(5, 20).alpha(), linked ? 0 : 255);
            canvas->puppetSetPins(down.pins, {});
            canvas->commitTransform();
            if (linked) {
                const auto b = *layer().vmask->path.controlBounds();
                QVERIFY(std::abs(b[0] - 60) < 0.5 && std::abs(b[1] - 90) < 0.5 && std::abs(b[2] - 240) < 0.5 && std::abs(b[3] - 170) < 0.5);
                QVERIFY(shown(65, 145) && !shown(55, 145) && !shown(245, 145) && !shown(105, 145));
            } else QCOMPARE(*layer().vmask, path);
            s->undo();
            QCOMPARE(*layer().vmask, path);
            QCOMPARE(s->render(), before);

            // Perspective : le plan s'étire d'un cinquième vers la droite, le tracé aussi
            QVERIFY(s->beginTransform(false, true));
            s->endTransformPerspective(planes, img::Resample::Bilinear);
            if (linked) {
                const auto b = *layer().vmask->path.controlBounds();
                QVERIFY(std::abs(b[0] - 62) < 0.5 && std::abs(b[1] - 60) < 0.5 && std::abs(b[2] - 278) < 0.5 && std::abs(b[3] - 140) < 0.5);
                QVERIFY(shown(270, 100) && !shown(284, 100));
            } else QCOMPARE(*layer().vmask, path);
            s->undo();
            QCOMPARE(*layer().vmask, path);
            QCOMPARE(s->render(), before);
        }

        // Une partie choisie : le masque de fusion la suit, l'autre rayure et le tracé restent
        const img::VectorMask path = *layer().vmask;
        s->combineSelection(img::Mask::rect(300, 200, {50, 80, 100, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->beginTransform(false));
        s->endTransformPuppet({.pins = {{.src = {70, 100}, .dst = {70, 130}}, {.src = {130, 100}, .dst = {130, 130}}}}, img::Resample::Bilinear);
        QCOMPARE(int(layer().mask->value(105, 140)), 0);
        QCOMPARE(int(layer().mask->value(105, 90)), 255);
        QCOMPARE(int(layer().mask->value(205, 100)), 0);
        QCOMPARE(*layer().vmask, path);
        QSettings().remove(QStringLiteral("puppet"));
    }

    void perspectiveWarp()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        // Grisée sur l'arrière-plan, comme la marionnette ; active sur un calque de pixels
        QVERIFY(!cmd("edit.perspectiveWarp")->isEnabled());
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Bloc");
                d.layer(i).pixels.fillRect({0, 0, 200, 100}, {40, 90, 200, 255});
                return true;
            },
            QStringLiteral("Test"));
        const int layer = s->doc().active();
        QVERIFY(cmd("edit.perspectiveWarp")->isEnabled());
        // Une sélection ne coupe pas la déformation : tout le calque est pris, la sélection reste (PhotoCraft #25055)
        s->combineSelection(img::Mask::rect(300, 200, {10, 10, 30, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(canvas->beginPerspectiveWarp());
        QCOMPARE(s->floatingRect(), QRect(0, 0, 200, 100));
        canvas->cancelTransform();
        QVERIFY(s->doc().hasSelection());
        cmd("edit.undo")->trigger(); // la sélection est reprise, l'historique revient à « Test »
        QVERIFY(!s->doc().hasSelection());
        const QImage before = s->render();

        // Disposition : la barre d'options montre Disposition enfoncé, Déformation grisé tant qu'il n'y a pas de plan
        cmd("edit.perspectiveWarp")->trigger();
        QVERIFY(canvas->isPerspectiveWarping());
        auto* layout = w.findChild<QToolButton*>(QStringLiteral("perspectiveLayout"));
        auto* warp = w.findChild<QToolButton*>(QStringLiteral("perspectiveWarp"));
        auto* straightV = w.findChild<QToolButton*>(QStringLiteral("perspectiveStraighten0"));
        auto* reset = w.findChild<QToolButton*>(QStringLiteral("perspectiveReset"));
        QVERIFY(layout && warp && straightV && reset);
        QTRY_VERIFY(layout->isVisible());
        QVERIFY(layout->isChecked() && !warp->isChecked() && !warp->isEnabled() && !straightV->isVisible());
        const auto& planes = [&]() -> const std::vector<img::PerspectivePlane>& { return w.tools().transform.perspective->planes; };

        // Deux plans : le second tracé contre le premier, son coin s'aimante ; un simple clic ne trace rien
        drag({0, 0}, {100, 100});
        QCOMPARE(planes().size(), size_t(1));
        drag({130, 0}, {200, 100});
        QCOMPARE(planes().size(), size_t(2));
        QCOMPARE(img::linkedCorners(planes()).size(), size_t(8));
        // Ses coins de gauche glissés près de ceux du premier plan s'y aimantent : les plans sont liés
        drag({130, 0}, {102, 1});
        drag({130, 100}, {101, 102});
        QCOMPARE(planes()[1].src[0], (std::array<double, 2>{100, 0}));
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{100, 100}));
        QCOMPARE(img::linkedCorners(planes()).size(), size_t(6));
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(250, 150));
        QCOMPARE(planes().size(), size_t(2));
        // Ctrl+Z reprend les plans, Ctrl+Maj+Z les rend, sans toucher à l'historique du document
        QVERIFY(cmd("edit.undo")->isEnabled());
        cmd("edit.undo")->trigger();
        QVERIFY(canvas->isPerspectiveWarping());
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{130, 100}));
        cmd("edit.redo")->trigger();
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{100, 100}));
        QCOMPARE(label(), QStringLiteral("Test"));
        // Un clic dans un plan le choisit ; Suppr le retire, Ctrl+Z le rend
        QCOMPARE(w.tools().transform.perspective->selected, -1); // le clic hors des plans a vidé le choix
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(150, 50));
        QCOMPARE(w.tools().transform.perspective->selected, 1);
        QTest::keyClick(canvas, Qt::Key_Delete);
        QCOMPARE(planes().size(), size_t(1));
        cmd("edit.undo")->trigger();
        QCOMPARE(planes().size(), size_t(2));

        // Page suivante parcourt les coins dans l'ordre des plans. Le coin commun entraîne son voisin.
        auto& pw = *w.tools().transform.perspective;
        const auto initial = planes();
        QTest::keyClick(canvas, Qt::Key_PageDown);
        QCOMPARE(pw.selected, 0);
        QTest::keyClick(canvas, Qt::Key_PageDown);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(planes()[0].src[1], (std::array<double, 2>{101, 0}));
        QCOMPARE(planes()[1].src[0], planes()[0].src[1]);
        QCOMPARE(planes()[1].dst[0], planes()[0].src[1]);
        QTest::keyClick(canvas, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(planes()[1].src[0], (std::array<double, 2>{101, 10}));
        QVERIFY(canvas->perspectiveUndo());
        QVERIFY(canvas->perspectiveUndo());
        QCOMPARE(planes(), initial);
        canvas->setViewFlipped(true);
        QTest::keyClick(canvas, Qt::Key_Right);
        QCOMPARE(planes()[0].src[1], (std::array<double, 2>{99, 0})); // sens de l'écran
        QVERIFY(canvas->perspectiveUndo());
        canvas->setViewFlipped(false);
        QTest::keyClick(canvas, Qt::Key_PageUp);
        QTest::keyClick(canvas, Qt::Key_PageUp);
        QCOMPARE(pw.selected, 1); // retour au dernier coin du dernier plan
        QTest::keyClick(canvas, Qt::Key_PageDown);
        QCOMPARE(pw.selected, 0);

        // La poignée du milieu déplace les deux extrémités, y compris celles du plan voisin.
        drag({100, 50}, {115, 55});
        QCOMPARE(planes()[0].src[1], (std::array<double, 2>{115, 5}));
        QCOMPARE(planes()[0].src[2], (std::array<double, 2>{115, 105}));
        QCOMPARE(planes()[1].src[0], planes()[0].src[1]);
        QCOMPARE(planes()[1].src[3], planes()[0].src[2]);
        QCOMPARE(planes()[1].src[2], initial[1].src[2]);
        QTest::keyClick(canvas, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(planes()[1].src[3], (std::array<double, 2>{115, 95}));
        QVERIFY(canvas->perspectiveUndo());
        QVERIFY(canvas->perspectiveUndo());
        QCOMPARE(planes(), initial);
        if (const QString dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty())
            canvas->grab().save(dir + QStringLiteral("/perspective-aretes.png"));

        // Échap annule le geste seul, sans créer d'état ni oublier le choix précédent.
        const auto undoCount = pw.undo.size();
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(0, 0));
        const QPoint to = at(27, 16);
        QMouseEvent motion(QEvent::MouseMove, QPointF(to), canvas->mapToGlobal(QPointF(to)), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(canvas, &motion);
        QVERIFY(planes() != initial);
        QTest::keyClick(canvas, Qt::Key_Escape);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QVERIFY(canvas->isPerspectiveWarping());
        QCOMPARE(planes(), initial);
        QCOMPARE(pw.undo.size(), undoCount);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(250, 150));
        QApplication::sendEvent(canvas, &motion);
        QCOMPARE(planes().size(), size_t(3));
        cmd("edit.undo")->trigger();
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, to);
        QCOMPARE(planes(), initial);
        QCOMPARE(pw.undo.size(), undoCount);
        QTest::keyClick(canvas, Qt::Key_Left);
        QCOMPARE(planes()[0].src[1], (std::array<double, 2>{99, 0}));
        QCOMPARE(planes()[0].src[2], (std::array<double, 2>{99, 100}));
        QVERIFY(canvas->perspectiveUndo());
        QCOMPARE(planes(), initial);
        QCOMPARE(label(), QStringLiteral("Test"));

        // Déformation : le coin commun descend, les deux plans le suivent ; l'aperçu suit
        warp->click();
        QVERIFY(w.tools().transform.perspective->warping && warp->isChecked() && straightV->isVisible());
        QVERIFY(!reset->isEnabled());
        drag({100, 100}, {120, 140});
        QCOMPARE(planes()[0].dst[2], (std::array<double, 2>{120, 140}));
        QCOMPARE(planes()[1].dst[3], (std::array<double, 2>{120, 140}));
        QCOMPARE(planes()[0].src[2], (std::array<double, 2>{100, 100})); // la disposition ne bouge pas
        QVERIFY(reset->isEnabled());
        QTest::keyClick(canvas, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(planes()[0].dst[2], (std::array<double, 2>{130, 140}));
        QCOMPARE(planes()[1].dst[3], planes()[0].dst[2]);
        QCOMPARE(planes()[0].src[2], (std::array<double, 2>{100, 100}));
        QVERIFY(canvas->perspectiveUndo());
        // Modifier la disposition conserve la déformation appliquée aux deux coins liés.
        layout->click();
        drag({100, 50}, {115, 55});
        QCOMPARE(planes()[0].dst[2], (std::array<double, 2>{135, 145}));
        QCOMPARE(planes()[1].dst[3], planes()[0].dst[2]);
        QVERIFY(canvas->perspectiveUndo());
        warp->click();
        QTest::keyClick(canvas, Qt::Key_Left); // une poignée d'arête ne reste pas active ici
        QCOMPARE(planes()[0].dst[2], (std::array<double, 2>{120, 140}));
        // Redresser les verticales : l'arête commune redevient verticale
        straightV->click();
        QCOMPARE(planes()[0].dst[1][0], planes()[0].dst[2][0]);
        // Maj + clic sur l'arête du bas du premier plan : elle devient horizontale
        const auto bottom = [&] { return QPointF((planes()[0].dst[2][0] + planes()[0].dst[3][0]) / 2, (planes()[0].dst[2][1] + planes()[0].dst[3][1]) / 2); };
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::ShiftModifier, at(bottom().x(), bottom().y()));
        QCOMPARE(planes()[0].dst[2][1], planes()[0].dst[3][1]);
        // Supprimer la déformation : les plans reprennent leur disposition ; Ctrl+Z revient
        reset->click();
        QVERIFY(img::perspectiveIdentity(planes()));
        cmd("edit.undo")->trigger();
        QVERIFY(!img::perspectiveIdentity(planes()));
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty()) w.grab().save(dirPath + QStringLiteral("/perspective.png"));

        // Entrée : un seul état « Déformation de perspective » ; le bas du bloc est descendu
        QTest::keyClick(canvas, Qt::Key_Return);
        QVERIFY(!canvas->isPerspectiveWarping());
        QCOMPARE(label(), QStringLiteral("Déformation de perspective"));
        // Le bas du premier plan est passé de y = 100 à y = 120 (coin commun descendu, puis arête redressée)
        QCOMPARE(s->doc().layer(layer).pixelAt(50, 115).a, uint8_t(255));
        QCOMPARE(s->doc().layer(layer).pixelAt(50, 125).a, uint8_t(0));
        QVERIFY(s->render() != before);
        cmd("edit.undo")->trigger();
        QCOMPARE(s->render(), before);

        // Echap : rien ne change ; un plan sans déformation ne crée pas d'état
        cmd("edit.perspectiveWarp")->trigger();
        drag({0, 0}, {200, 100});
        QTest::keyClick(canvas, Qt::Key_Escape);
        QVERIFY(!canvas->isPerspectiveWarping());
        QCOMPARE(label(), QStringLiteral("Test"));
        cmd("edit.perspectiveWarp")->trigger();
        drag({0, 0}, {200, 100});
        QTest::keyClick(canvas, Qt::Key_Return);
        QCOMPARE(label(), QStringLiteral("Test"));
        QCOMPARE(s->render(), before);
    }

    // Cadres : aimantation, verrou, panneau Propriétés, image importée (PhotoCraft fcd2df3089, c12633d9d3, 2de3d3610d)
    void frameFit()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (const double t : {0.5, 1.0}) {
                const QPoint p = at(a.x() + (b.x() - a.x()) * t, a.y() + (b.y() - a.y()) * t);
                QMouseEvent move(QEvent::MouseMove, QPointF(p), canvas->mapToGlobal(QPointF(p)), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        const auto left = [&](int i) { return (*s->doc().layer(i).vmask->path.controlBounds())[0]; };
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({120, 100, 40, 40}, {0, 0, 255, 255});
        s->setActiveLayer(0);
        const int f = s->makeFrame(img::rectShape(20, 20, 40, 20), std::nullopt, QStringLiteral("Cadre 1"), -1);
        w.setTool(Tool::Frame);
        // Le bord droit s'aimante au bord gauche du calque (120) ; un clic ne déplace rien
        const int steps = s->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 30));
        QCOMPARE(s->history().index(), steps);
        drag({40, 30}, {40 + 60 - 2 / canvas->zoom(), 30});
        QCOMPARE(left(f), 80.0);
        // Verrouillé : il ne bouge pas
        s->doc().layer(f).locks = img::LockPosition;
        drag({100, 30}, {80, 30});
        QCOMPARE(left(f), 80.0);
        s->doc().layer(f).locks = 0;
        // Panneau Propriétés : largeur, et image importée dans le cadre, qu'elle remplit
        auto* props = qobject_cast<PropertiesPanel*>(w.panel(QStringLiteral("properties")));
        QVERIFY(props);
        props->refresh();
        QCOMPARE(props->kind(), QStringLiteral("Cadre"));
        for (const char* id : {"frameWidth", "frameHeight", "frameX", "frameY"})
            QVERIFY(props->field(QLatin1String(id))->toolTip().contains(QStringLiteral("cadre")));
        props->field(QStringLiteral("frameWidth"))->setValue(60);
        QCOMPARE((*s->doc().layer(f).vmask->path.controlBounds())[2], 140.0);
        QTemporaryDir dir;
        QImage red(30, 30, QImage::Format_ARGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(dir.filePath(QStringLiteral("rouge.png"))));
        w.placeFile(false, dir.filePath(QStringLiteral("rouge.png")));
        const int c = img::frameContent(s->doc(), f + 1);
        QCOMPARE(c, f);
        QCOMPARE(s->doc().active(), c);
        QVERIFY(!s->isTransforming());
        QCOMPARE(img::contentBounds(s->doc().layer(c)).w, 60);
        QCOMPARE(QString::fromStdString(s->doc().layer(f + 1).name), QStringLiteral("Cadre rouge"));
        props->refresh();
        QTest::mouseClick(props->findChild<QPushButton*>(QStringLiteral("frameFit1")), Qt::LeftButton);
        const auto b = *s->doc().layer(f + 1).vmask->path.controlBounds();
        QCOMPARE(b[3] - b[1], 60.0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Adapter le cadre au contenu"));
        // L'image choisie se glisse sans boîte de transformation ; un clic ne change rien (PhotoCraft #33936)
        s->selectFrame(f + 1, Session::FrameTarget::Content);
        const img::Rect was = img::contentBounds(s->doc().layer(c));
        const QPointF mid(was.x + was.w / 2, was.y + was.h / 2);
        const int step = s->history().index();
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(mid.x(), mid.y()));
        QCOMPARE(s->history().index(), step);
        {
            const QPoint half = at(mid.x() + 8, mid.y());
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(mid.x(), mid.y()));
            QMouseEvent move(QEvent::MouseMove, QPointF(half), canvas->mapToGlobal(QPointF(half)), Qt::NoButton, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
            QVERIFY(!s->isTransforming());
            QTest::keyClick(canvas, Qt::Key_Escape);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, half);
            QCOMPARE(s->history().index(), step);
        }
        drag(mid, mid + QPointF(17, 0));
        QVERIFY(!s->isTransforming());
        QCOMPARE(img::contentBounds(s->doc().layer(c)).x, was.x + 17);
        QCOMPARE(s->history().index(), step + 1);
    }

    // Outil Cadre : un calque à la position verrouillée entre dans le cadre ; des pixels y perdent leurs verrous, un objet
    // dynamique les garde (PhotoCraft #33938). Le contour revient dans sa couleur (#33951)
    void frameToolLocksAndStroke()
    {
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto frame = [&] {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(40, 40));
            for (const double p : {90., 140.}) {
                const QPointF to(at(p, p));
                QMouseEvent move(QEvent::MouseMove, to, canvas->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(140, 140));
        };
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({50, 50, 60, 60}, {0, 0, 255, 255});
        s->commit(QStringLiteral("essai"));
        const int layer = s->doc().active(), layers = s->doc().layerCount();
        w.setTool(Tool::Frame);
        for (const bool object : {false, true}) {
            if (object) QVERIFY(s->editLayers([](img::Document& d) { return img::convertToSmartObject(d); }, QStringLiteral("objet")));
            for (const auto& [locks, taken] : {std::pair{int(img::LockPosition), true}, {int(img::LockPixels), true}, {int(img::LockAll), false}}) {
                s->doc().layer(layer).locks = static_cast<uint8_t>(locks);
                frame();
                QCOMPARE(s->doc().layerCount(), layers + 1);
                const int inside = img::frameContent(s->doc(), s->doc().active());
                QCOMPARE(inside >= 0, taken);
                if (taken) QCOMPARE(int(s->doc().layer(inside).locks), object ? locks : 0);
                s->undo();
                s->setActiveLayer(layer);
            }
            s->doc().layer(layer).locks = 0;
        }
        const auto menu = w.findChild<QToolButton*>(QStringLiteral("frameStroke"))->menu();
        w.tools().frame.s.stroke = QColor(10, 200, 30);
        menu->actions().at(0)->trigger();
        QVERIFY(!w.tools().frame.s.stroke.isValid());
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        menu->actions().at(1)->trigger();
        QCOMPARE(w.tools().frame.s.stroke, QColor(10, 200, 30));
        // Les nuances du Nuancier sous « Aucune couleur » : la première, puis la dernière (PhotoCraft #33937)
        menu->actions().at(0)->trigger();
        const auto pick = [](QMenu* m, int i) {
            auto* swatches = m->findChild<QWidget*>(QStringLiteral("menuSwatches"));
            if (!swatches) return false;
            m->popup(QPoint(50, 50));
            QTest::mouseClick(swatches, Qt::LeftButton, {}, QPoint(6 + i % 16 * 14 + 7, 4 + i / 16 * 14 + 7));
            return !m->isVisible();
        };
        std::vector<QColor> colors;
        for (const img::SwatchGroup& g : SwatchStore::instance().groups())
            for (const img::SwatchEntry& e : g.entries) colors.push_back(SwatchStore::display(e));
        QVERIFY(colors.size() > 20);
        for (const int i : {0, static_cast<int>(colors.size()) - 1}) {
            QVERIFY(pick(menu, i));
            QCOMPARE(w.tools().frame.s.stroke, colors[static_cast<size_t>(i)]);
        }
        // Une nuance ajoutée ensuite y est
        const auto kept = SwatchStore::instance().groups();
        SwatchStore::instance().add(QColor(1, 2, 3), QStringLiteral("Essai"), static_cast<int>(kept.size()) - 1);
        QVERIFY(pick(menu, static_cast<int>(colors.size())));
        QCOMPARE(w.tools().frame.s.stroke, QColor(1, 2, 3));
        SwatchStore::instance().setGroups(kept);
        // De même pour le fond et le contour des formes
        w.setTool(Tool::Rectangle);
        auto* page = w.findChild<OptionsBar*>()->findChild<QStackedWidget*>()->currentWidget();
        QVERIFY(pick(page->findChild<QToolButton*>(QStringLiteral("shapeFill"))->menu(), 1));
        QCOMPARE(w.tools().shape.fill, colors[1]);
        QVERIFY(pick(page->findChild<QToolButton*>(QStringLiteral("shapeStroke"))->menu(), 2));
        QCOMPARE(w.tools().shape.stroke, colors[2]);
        w.tools().frame.s.stroke = QColor();
        s->setUnsaved(false);
    }

    // Un calque lâché sur la ligne d'un cadre en devient l'image ; le cadre n'en a jamais deux
    void frameFilledFromLayersPanel()
    {
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        const int f = img::makeFrame(doc, img::rectShape(30, 20, 60, 40), {}, "Cadre");
        const int red = doc.addLayer("Rouge");
        doc.layer(red).pixels.fillRect({20, 10, 40, 30}, {255, 0, 0, 255});
        const int blue = doc.addLayer("Bleu");
        doc.layer(blue).pixels.fillRect({10, 10, 40, 30}, {0, 0, 255, 255});
        const auto frame = doc.layer(f).uid, redUid = doc.layer(red).uid, blueUid = doc.layer(blue).uid;
        Session s(std::move(doc), QStringLiteral("Nouveau"));
        const auto& d = s.doc();
        const auto indexOf = [&](uint64_t uid) {
            for (int i = 0; i < d.layerCount(); ++i)
                if (d.layer(i).uid == uid) return i;
            return -1;
        };
        LayersPanel panel;
        panel.setSession(&s);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        const auto onFrame = [&] {
            for (int row = 0; row < list->count(); ++row)
                if (list->item(row)->text() == QStringLiteral("Cadre")) return list->visualItemRect(list->item(row)).center();
            return QPoint(-4, -4);
        };
        const auto rowOf = [&](const QString& name) {
            for (int row = 0; row < list->count(); ++row)
                if (list->item(row)->text() == name) return row;
            return -1;
        };
        const auto children = [&] {
            int n = 0;
            for (int i = 0; i < d.layerCount(); ++i) n += d.parentOf(i) == indexOf(frame);
            return n;
        };
        QTRY_COMPARE(list->count(), 4);
        const int steps = s.history().index();
        // Un cadre vide prend des pixels, devenus objet dynamique, sans les déplacer
        QVERIFY(panel.dropLayers(rowOf(QStringLiteral("Rouge")), onFrame(), false));
        QCOMPARE(children(), 1);
        QCOMPARE(d.layerCount(), 4);
        const int content = img::frameContent(d, indexOf(frame));
        QCOMPARE(d.layer(content).uid, redUid);
        QVERIFY(d.layer(content).smart);
        QCOMPARE(img::contentBounds(d.layer(content)), (img::Rect{20, 10, 40, 30}));
        QCOMPARE(d.activeOrNone(), indexOf(frame));
        QCOMPARE(s.history().index(), steps + 1);
        QCOMPARE(s.history().label(steps + 1), QStringLiteral("Remplacer le contenu du cadre"));
        // Un cadre plein refuse d'autres pixels
        QCoreApplication::processEvents();
        QVERIFY(!panel.dropLayers(rowOf(QStringLiteral("Bleu")), onFrame(), false));
        QCOMPARE(s.history().index(), steps + 1);
        QCOMPARE(d.layerCount(), 4);
        // mais un objet dynamique y remplace l'image ; Alt garde l'original
        s.setActiveLayer(indexOf(blueUid));
        QVERIFY(s.fillFrame(frame, blueUid, true));
        QCOMPARE(d.layerCount(), 4);
        QCOMPARE(children(), 1);
        QVERIFY(indexOf(blueUid) >= 0 && indexOf(redUid) < 0 && !d.layer(indexOf(blueUid)).smart);
        QCOMPARE(QString::fromStdString(d.layer(img::frameContent(d, indexOf(frame))).name), QStringLiteral("Bleu"));
        // Rien ne passe par le déplacement ordinaire
        s.setActiveLayer(indexOf(blueUid));
        QVERIFY(!s.moveSelectedBlocks(indexOf(frame), true, d.depth(indexOf(frame)) + 1, false));
        QCOMPARE(children(), 1);
        QString why;
        QVERIFY(!s.fillFrame(frame, frame, false, &why) && !why.isEmpty()); // un cadre n'est pas une image
        s.undo();
        QVERIFY(indexOf(redUid) >= 0);
        s.undo();
        QCOMPARE(children(), 0);
        QVERIFY(!d.layer(indexOf(redUid)).smart);
    }

    void frameThumbnails()
    {
        using Target = Session::FrameTarget;
        img::Document doc(120, 80);
        doc.addLayer("Fond");
        const int child = doc.addLayer("Image");
        doc.layer(child).pixels.fillRect({20, 10, 80, 60}, {255, 0, 0, 255});
        const int f = img::makeFrame(doc, img::ellipseShape(30, 20, 60, 40), {}, "Cadre", child);
        doc.setActive(0);
        Session session(std::move(doc), QStringLiteral("Nouveau"));
        const auto& d = session.doc();
        const auto childUid = d.layer(child).uid;
        LayersPanel panel;
        panel.setSession(&session);
        panel.resize(420, 480);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* list = panel.findChild<QListWidget*>();
        auto* trash = panel.findChild<QToolButton*>(QStringLiteral("deleteLayerButton"));
        QVERIFY(list && trash);
        QCOMPARE(list->count(), 2);
        QCOMPARE(list->currentRow(), 1);
        const auto click = [&](int row, int x) {
            const QRect rect = list->visualItemRect(list->item(row));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(x, rect.center().y()));
            QApplication::processEvents();
        };
        // La sélection de la ligne ne doit pas écraser la cible choisie sur la vignette.
        click(0, 109);
        QCOMPARE(d.activeOrNone(), child);
        QCOMPARE(session.frameTarget(f), Target::Content);
        QCOMPARE(list->currentRow(), 0);
        QCOMPARE(list->count(), 2);
        QVERIFY(!d.layer(f).expanded);
        const auto pixel = [&](int x) {
            const auto view = list->viewport()->grab().toImage();
            const auto rect = list->visualItemRect(list->item(0));
            return view.pixelColor((QPointF(x, rect.center().y()) * view.devicePixelRatio()).toPoint());
        };
        QCOMPARE(pixel(109), QColor(Qt::red));
        QCOMPARE(pixel(58), QColor(Qt::white));
        // Isoler le contenu montre la ligne du cadre et garde la vignette du contenu ciblée.
        panel.toggleIsolate();
        panel.deselectHidden();
        QCOMPARE(list->count(), 1);
        QCOMPARE(list->item(0)->text(), QStringLiteral("Cadre"));
        QCOMPARE(session.frameTarget(f), Target::Content);
        QCOMPARE(d.activeOrNone(), child);
        panel.toggleIsolate();
        QCOMPARE(list->count(), 2);
        click(0, 58);
        QCOMPARE(session.frameTarget(f), Target::Frame);
        QCOMPARE(d.activeOrNone(), f);
        click(0, 212);
        QCOMPARE(session.frameTarget(f), Target::Both);
        click(1, 152);
        QCOMPARE(d.activeOrNone(), 0);
        click(0, 58);
        QCOMPARE(session.frameTarget(f), Target::Frame);
        QCOMPARE(d.activeOrNone(), f);
        QVERIFY(session.addMask(Session::MaskKind::HideAll));
        QApplication::processEvents();
        click(0, 109);
        QCOMPARE(session.frameTarget(f), Target::Content);
        QVERIFY(!session.editingMask());
        click(0, 164);
        QCOMPARE(d.activeOrNone(), f);
        QVERIFY(session.editingMask());
        const int before = session.history().index();
        trash->click();
        QCOMPARE(session.history().index(), before + 1);
        QCOMPARE(d.layerCount(), 3);
        QVERIFY(d.layer(f).frame && d.layer(f).vmask && !d.layer(f).mask);
        QCOMPARE(d.layer(img::frameContent(d, f)).uid, childUid);
        session.undo();
        QVERIFY(d.layer(f).mask);
        QApplication::processEvents();
        click(0, 109);
        click(0, 226);
        QCOMPARE(session.frameTarget(f), Target::Both);
        QVERIFY(!session.editingMask());
        // Un cadre vide ne peut cibler que sa forme.
        const int empty = session.makeFrame(img::rectShape(70, 50, 20, 20), {}, QStringLiteral("Vide"), -1);
        QApplication::processEvents();
        QCOMPARE(list->count(), 3);
        click(0, 109);
        QCOMPARE(d.activeOrNone(), empty);
        QCOMPARE(session.frameTarget(empty), Target::Frame);
        QCOMPARE(pixel(109), QColor(Qt::white));
    }

    void frameHandles()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, true);
        auto* s = c->session();
        auto& d = s->doc();
        const int child = d.addLayer("Rouge");
        d.layer(child).pixels.fillRect({40, 30, 200, 160}, {255, 0, 0, 255});
        const int f = s->makeFrame(img::rectShape(80, 60, 120, 80), {}, QStringLiteral("Cadre"), child);
        QVERIFY(d.layer(child).smart);
        w.setTool(Tool::Frame);
        c->zoomTo(1, c->rect().center());
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto box = [&] {
            const auto b = *d.layer(f).vmask->path.controlBounds();
            return QRectF(QPointF(b[0], b[1]), QPointF(b[2], b[3]));
        };
        const auto drag = [&](QPoint a, QPoint b, Qt::KeyboardModifiers mods = {}, bool cancel = false) {
            QTest::mousePress(c, Qt::LeftButton, mods, a);
            QMouseEvent move(QEvent::MouseMove, QPointF(b), c->mapToGlobal(QPointF(b)), Qt::NoButton, Qt::LeftButton, mods);
            QApplication::sendEvent(c, &move);
            if (cancel) QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseRelease(c, Qt::LeftButton, mods, b);
        };
        using Target = Session::FrameTarget;
        const int before = s->history().index();
        const auto image = img::contentBounds(d.layer(child));
        const auto frame = box();
        QCOMPARE(s->frameTarget(f), Target::Frame);
        // L'aperçu révèle l'image au-delà de l'ancien bord, sans encore changer le document.
        const auto colorAt = [&](int x, int y) {
            QApplication::processEvents();
            const auto view = canvasView(c);
            return view.pixelColor((c->fromDoc(QPointF(x, y)) * view.devicePixelRatio()).toPoint());
        };
        QCOMPARE(colorAt(210, 80), QColor(Qt::white));
        QTest::mousePress(c, Qt::LeftButton, {}, at(200, 100));
        QTest::mouseMove(c, at(225, 100));
        QCOMPARE(colorAt(210, 80), QColor(Qt::red));
        QCOMPARE(box(), frame);
        QTest::keyClick(c, Qt::Key_Escape);
        QTest::mouseRelease(c, Qt::LeftButton, {}, at(225, 100));
        QCOMPARE(colorAt(210, 80), QColor(Qt::white));
        QCOMPARE(s->history().index(), before);
        // Les quatre coins et les milieux des côtés appartiennent au cadre seul.
        for (const QPoint dir : {QPoint(-1, -1), QPoint(0, -1), QPoint(1, -1), QPoint(1, 0),
                                 QPoint(1, 1), QPoint(0, 1), QPoint(-1, 1), QPoint(-1, 0)}) {
            const QPoint handle = at(140 + 60 * dir.x(), 100 + 40 * dir.y());
            drag(handle, handle + dir * 12);
            QCOMPARE(box(), frame.adjusted(std::min(0, dir.x()) * 12, std::min(0, dir.y()) * 12,
                                           std::max(0, dir.x()) * 12, std::max(0, dir.y()) * 12));
            QCOMPARE(img::contentBounds(d.layer(child)), image);
            QCOMPARE(s->history().index(), before + 1);
            s->undo();
            QCOMPARE(box(), frame);
        }
        drag(at(200, 140), at(230, 150), Qt::ShiftModifier);
        QCOMPARE(box(), QRectF(80, 60, 150, 100));
        s->undo();
        drag(at(200, 100), at(220, 100), Qt::AltModifier);
        QCOMPARE(box(), QRectF(60, 60, 160, 80));
        s->undo();
        drag(at(200, 100), at(220, 100), {}, true);
        QCOMPARE(box(), frame);
        QCOMPARE(s->history().index(), before);
        // Un bord se saisit même de l'extérieur. La forme se déplace sans les pixels.
        drag(at(78, 80), at(98, 91));
        QCOMPARE(box(), frame.translated(20, 11));
        QCOMPARE(img::contentBounds(d.layer(child)), image);
        s->undo();
        // L'intérieur choisit les deux. Double-clic : l'image seule, puis les deux.
        QTest::mouseClick(c, Qt::LeftButton, {}, at(135, 95));
        QCOMPARE(s->frameTarget(f), Target::Both);
        QTest::mouseDClick(c, Qt::LeftButton, {}, at(135, 95));
        QCOMPARE(s->frameTarget(f), Target::Content);
        QCOMPARE(d.active(), child);
        QVERIFY(!d.layer(f).expanded);
        QTest::mouseDClick(c, Qt::LeftButton, {}, at(135, 95));
        QCOMPARE(s->frameTarget(f), Target::Both);
        QCOMPARE(s->history().index(), before);
        drag(at(140, 100), at(160, 110), {}, true);
        QCOMPARE(s->frameTarget(f), Target::Both);
        QCOMPARE(img::contentBounds(d.layer(child)), image);
        QCOMPARE(s->history().index(), before);
        drag(at(140, 100), at(160, 110));
        QCOMPARE(s->frameTarget(f), Target::Content);
        QCOMPARE(box(), frame);
        QCOMPARE(img::contentBounds(d.layer(child)), image.translated(20, 10));
        QCOMPARE(s->history().index(), before + 1);
        // Poignée droite de l'image hors du cadre, y compris au-delà de son contour. La hauteur suit la largeur (PhotoCraft #1873).
        drag(at(260, 120), at(280, 120), {}, true);
        QVERIFY(!c->isTransforming());
        QCOMPARE(img::contentBounds(d.layer(child)), image.translated(20, 10));
        QCOMPARE(s->history().index(), before + 1);
        drag(at(260, 120), at(280, 120));
        QVERIFY(!c->isTransforming());
        QCOMPARE(d.layerCount(), 3);
        QCOMPARE(box(), frame);
        QCOMPARE(img::contentBounds(d.layer(child)), (img::Rect{60, 32, 220, 176}));
        QCOMPARE(s->history().index(), before + 2);
        s->undo();
        QCOMPARE(img::contentBounds(d.layer(child)), image.translated(20, 10));
        s->undo();
        s->selectFrame(f, Target::Frame);
        s->setLayerLocks(f, img::LockPosition);
        const int locked = s->history().index();
        drag(at(80, 80), at(60, 80));
        drag(at(140, 100), at(160, 110));
        QCOMPARE(box(), frame);
        QCOMPARE(img::contentBounds(d.layer(child)), image);
        QCOMPARE(s->history().index(), locked);
    }

    void frameTargets()
    {
        MainWindow w;
        w.resize(1480, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* c = w.newDocument(320, 220, true);
        auto* s = c->session();
        auto& d = s->doc();
        const int child = d.addLayer("Rouge");
        d.layer(child).pixels.fillRect({40, 30, 200, 160}, {255, 0, 0, 255});
        const int f = s->makeFrame(img::rectShape(80, 60, 120, 80), {}, QStringLiteral("Cadre"), child);
        w.setTool(Tool::Frame);
        w.tools().bundleNudges = true;
        auto* props = w.findChild<PropertiesPanel*>();
        QVERIFY(props);
        auto* stroke = props->findChild<QCheckBox*>(QStringLiteral("frameStrokeEnabled"));
        QVERIFY(stroke && !stroke->isChecked());
        stroke->click();
        QVERIFY(d.layer(f).stroke);
        auto* strokeWidth = props->field(QStringLiteral("frameStrokeWidth"));
        QVERIFY(strokeWidth);
        strokeWidth->setValue(3.5);
        QCOMPARE(d.layer(f).stroke->width, 3.5f);
        auto* align = props->findChild<QComboBox*>(QStringLiteral("frameStrokeAlign"));
        QVERIFY(align);
        align->setCurrentIndex(2);
        emit align->activated(2);
        QCOMPARE(d.layer(f).stroke->align, img::StrokeAlign::Outside);
        props->findChild<QCheckBox*>(QStringLiteral("frameStrokeEnabled"))->click();
        QVERIFY(!d.layer(f).stroke);
        using Target = Session::FrameTarget;
        const auto choose = [&](Target t) {
            props->refresh();
            auto* target = props->findChild<QComboBox*>(QStringLiteral("frameTarget"));
            QVERIFY(target && target->isEnabled());
            QCOMPARE(target->currentIndex(), int(s->frameTarget(f)));
            QCOMPARE(target->count(), 3);
            target->setCurrentIndex(int(t));
            emit target->activated(int(t));
            QCOMPARE(s->frameTarget(f), t);
        };
        const auto x = [&] { return (*d.layer(f).vmask->path.controlBounds())[0]; };
        const auto image = img::contentBounds(d.layer(child));
        const int before = s->history().index();
        choose(Target::Frame);
        QTest::keyClick(c, Qt::Key_Right);
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(x(), 91.0);
        QCOMPARE(img::contentBounds(d.layer(child)), image);
        choose(Target::Content);
        QTest::keyClick(c, Qt::Key_Left);
        QCOMPARE(x(), 91.0);
        QCOMPARE(img::contentBounds(d.layer(child)), image.translated(-1, 0));
        QCOMPARE(s->history().index(), before + 2);
        choose(Target::Both);
        QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
        QCOMPARE(img::contentBounds(d.layer(child)), image.translated(9, 0));
        QCOMPARE(x(), 101.0);
        QCOMPARE(s->history().index(), before + 3);
        s->undo();
        QCOMPARE(x(), 91.0);
        QCOMPARE(img::contentBounds(d.layer(child)), image.translated(-1, 0));
        const int empty = s->makeFrame(img::ellipseShape(220, 80, 50, 50), {}, QStringLiteral("Vide"), -1);
        s->selectFrame(empty, Target::Content);
        QCOMPARE(s->frameTarget(empty), Target::Frame);
        props->refresh();
        auto* target = props->findChild<QComboBox*>(QStringLiteral("frameTarget"));
        QVERIFY(target && !target->isEnabled());
        QCOMPARE(target->count(), 1);
    }

    void frameTool()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(160, 80, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, mods);
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(b.x(), b.y()));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };

        QVERIFY(toolInfo(Tool::Frame).done);
        w.setTool(Tool::Frame);
        // Barre d'options : Rectangle choisi ; côtés et rapport d'étoile pour le seul Polygone
        auto* rect = w.findChild<QToolButton*>(QStringLiteral("frameShape0"));
        auto* poly = w.findChild<QToolButton*>(QStringLiteral("frameShape3"));
        auto* sides = w.findChild<QSpinBox*>(QStringLiteral("frameSides"));
        auto* radius = w.findChild<QDoubleSpinBox*>(QStringLiteral("frameRadius"));
        QVERIFY(rect && poly && sides && radius && rect->isVisible() && rect->isChecked());
        QVERIFY(!sides->isVisible() && radius->isVisible());
        poly->click();
        QCOMPARE(w.tools().frame.shape, 3);
        QVERIFY(sides->isVisible());
        {
            // Lisser les indentations en étoile : les creux de l'étoile deviennent des courbes (PhotoCraft #33935)
            auto* smooth = w.findChild<QCheckBox*>(QStringLiteral("frameSmoothIndents"));
            auto* star = w.findChild<QSpinBox*>(QStringLiteral("frameStarRatio"));
            QVERIFY(smooth && star && smooth->isVisible() && !smooth->isChecked());
            const auto knots = [&] {
                return ToolState::shapePath(Tool::Polygon, w.tools().frameShapeSettings(), 0, 0, 100, 100).subpaths[0].knots.size();
            };
            star->setValue(50);
            QCOMPARE(knots(), size_t(2 * sides->value()));
            {
                // La proportion se compte sur l'apothème du polygone (PhotoCraft #13876)
                const double n = sides->value(), k = 0.5 * std::cos(std::numbers::pi / n);
                const auto a = ToolState::shapePath(Tool::Polygon, w.tools().frameShapeSettings(), 0, 0, 100, 100).subpaths[0].knots[1].anchor;
                const auto b = img::polygonInBox(0, 0, 100, 100, sides->value(), k).subpaths[0].knots[1].anchor;
                QVERIFY(std::abs(a.x - b.x) < 1e-6 && std::abs(a.y - b.y) < 1e-6);
            }
            smooth->click();
            QVERIFY(w.tools().frame.s.smoothIndents);
            QCOMPARE(knots(), size_t(sides->value()));
            star->setValue(100); // un polygone : rien à lisser
            QCOMPARE(knots(), size_t(sides->value()));
            smooth->click();
            w.findChild<QToolButton*>(QStringLiteral("frameShape1"))->click();
            QVERIFY(!smooth->isVisible());
        }
        w.findChild<QToolButton*>(QStringLiteral("frameShape1"))->click();
        QVERIFY(!radius->isVisible());
        rect->click();

        // Sur l'Arrière-plan : un cadre vide « Cadre 1 », au-dessus
        drag({10, 10}, {50, 40});
        QCOMPARE(d.layerCount(), 2);
        QVERIFY(d.layer(1).frame && d.layer(1).group);
        QCOMPARE(d.layer(1).name, std::string("Cadre 1"));
        QCOMPARE(img::frameContent(d, 1), -1);
        QCOMPARE(label(), QStringLiteral("Nouveau cadre"));
        // Glisser dans un cadre vide : le cadre se déplace
        drag({30, 25}, {40, 25});
        QCOMPARE(label(), QStringLiteral("Déplacement"));
        QVERIFY(img::frameAt(d, 55, 25) == 1 && img::frameAt(d, 15, 25) == -1);

        // Sur un calque de pixels : il devient l'image du cadre, découpée par sa forme
        s->setActiveLayer(0);
        const int px = d.addLayer("Rouge");
        // Un cadre plus petit que le tiers du calque ne le prend pas (PhotoCraft fa5ec2182b)
        d.layer(px).pixels.fillRect({0, 0, 160, 80}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 80));
        s->commit(QStringLiteral("Calque"));
        s->setActiveLayer(px);
        drag({100, 20}, {140, 60});
        QCOMPARE(img::frameContent(d, d.active()), -1);
        // Une forme au-dessus de ce cadre vide : c'est elle qui se déplace (PhotoCraft f296693955)
        const int square = s->newShapeLayer(img::rectShape(110, 30, 10, 10), {0, 0, 255, 255}, QStringLiteral("Rectangle"));
        drag({115, 35}, {120, 35});
        QCOMPARE((*d.layer(square).vmask->path.controlBounds())[0], 115.0);
        QVERIFY(img::frameAt(d, 101, 40) >= 0 && img::frameAt(d, 142, 40) < 0);
        s->undo();
        s->undo();
        s->undo();
        s->setActiveLayer(px);
        d.layer(px).pixels.clear();
        d.layer(px).pixels.fillRect({40, 0, 120, 80}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 160, 80));
        s->commit(QStringLiteral("Calque"));
        drag({100, 20}, {140, 60});
        const int f = d.active();
        QVERIFY(d.layer(f).frame);
        QCOMPARE(d.layer(f).name, std::string("Cadre Rouge"));
        QCOMPARE(img::frameContent(d, f), px);
        std::vector<uint8_t> c(4);
        d.composite({120, 40, 1, 1}, c.data(), 4);
        QCOMPARE(c[1], uint8_t(0)); // l'image rouge dans le cadre
        d.composite({80, 70, 1, 1}, c.data(), 4);
        QCOMPARE(c[1], uint8_t(255)); // hors du cadre : le blanc du fond
        // Glisser dans un cadre plein : l'image seule se déplace et devient active
        const int x0 = d.layer(px).x;
        drag({120, 40}, {130, 40});
        QCOMPARE(d.layer(px).x, x0 + 10);
        QCOMPARE(d.active(), px);
        QVERIFY(img::frameAt(d, 120, 40) == f);
        // L'image sélectionnée le reste au clic. Le double-clic revient aux deux cibles.
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(110, 30));
        QCOMPARE(d.active(), px);
        QTest::mouseDClick(canvas, Qt::LeftButton, {}, at(110, 30));
        QCOMPARE(d.active(), f);
        QCOMPARE(s->frameTarget(f), Session::FrameTarget::Both);
        // Le contour de la barre d'options va aux nouveaux cadres
        w.tools().frame.s.stroke = Qt::blue;
        w.tools().frame.s.strokeWidth = 4;
        s->setActiveLayer(0);
        drag({60, 50}, {90, 75});
        QVERIFY(d.activeLayer()->frame && d.activeLayer()->stroke);
        QCOMPARE(d.activeLayer()->stroke->width, 4.0f);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/outil-image.png"));
        }
        // Annuler retire le cadre
        const int n = d.layerCount();
        s->undo();
        QCOMPARE(d.layerCount(), n - 1);
    }

    void artboardTool()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 100, true);
        QTRY_VERIFY(canvas->width() > 50);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        canvas->zoomTo(1.0, QPointF(canvas->rect().center()));
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPointF a, QPointF b) {
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
            for (int k = 1; k <= 4; ++k) {
                const QPointF p = a + (b - a) * (k / 4.0);
                QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, {});
                QApplication::sendEvent(canvas, &move);
            }
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
        };
        const auto label = [&] { return s->history().label(s->history().index()); };

        QVERIFY(toolInfo(Tool::Artboard).done);
        w.setTool(Tool::Artboard);
        auto* preset = w.findChild<QComboBox*>(QStringLiteral("artboardPreset"));
        auto* width = w.findChild<QSpinBox*>(QStringLiteral("artboardWidth"));
        auto* height = w.findChild<QSpinBox*>(QStringLiteral("artboardHeight"));
        auto* add = w.findChild<QToolButton*>(QStringLiteral("artboardAdd"));
        QVERIFY(preset && width && height && add && preset->isVisible());
        QCOMPARE(preset->currentText(), QStringLiteral("iPhone 8/7/6")); // la taille du prochain plan
        QCOMPARE(width->value(), 750);

        // Tracer un plan : il prend l'Arrière-plan, devenu « Calque 0 »
        auto* bg = w.findChild<QComboBox*>(QStringLiteral("artboardBackground"));
        QVERIFY(bg);
        emit bg->activated(int(img::Artboard::Background::Transparent));
        drag({20, 10}, {120, 70});
        QCOMPARE(d.activeLayer()->artboard->background, img::Artboard::Background::Transparent);
        QCOMPARE(d.layerCount(), 2);
        const int b = d.active();
        QVERIFY(d.layer(b).artboard);
        QCOMPARE(d.layer(b).name, std::string("Plan de travail 1"));
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 100, 60}));
        QVERIFY(!d.layer(0).background && img::artboardOf(d, 0) == b);
        QCOMPARE(label(), QStringLiteral("Nouveau plan de travail"));
        // La barre montre la taille du plan choisi ; la changer le redimensionne
        QCOMPARE(width->value(), 100);
        QCOMPARE(preset->currentText(), QStringLiteral("Personnalisé"));
        height->setValue(80);
        emit height->editingFinished();
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 100, 80}));
        QCOMPARE(label(), QStringLiteral("Modifier le plan de travail"));
        w.findChild<QToolButton*>(QStringLiteral("artboardLandscape"))->click();
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 100, 80})); // déjà en paysage
        w.findChild<QToolButton*>(QStringLiteral("artboardPortrait"))->click();
        QCOMPARE(d.layer(b).artboard->rect, (img::Rect{20, 10, 80, 100}));
        // Plus haut que le canevas : le canevas s'agrandit
        QCOMPARE(d.height(), 110);

        // Glisser un plan par son nom le déplace avec son contenu ; au-delà du bord, le canevas suit
        const int x0 = d.layer(0).x;
        drag({26, 3}, {126, 3});
        QCOMPARE(d.layer(b).artboard->rect.x, 120);
        QCOMPARE(d.layer(0).x, x0 + 100);
        QCOMPARE(d.width(), 200);
        QCOMPARE(label(), QStringLiteral("Déplacement"));
        drag({126, 3}, {166, 3});
        QCOMPARE(d.width(), 240);

        // « Ajouter un nouveau plan de travail » : un clic pose un plan de la taille de la barre (sans plan choisi)
        s->undo();
        s->undo();
        s->undo();
        s->undo();
        s->undo();
        s->undo();
        QCOMPARE(d.layerCount(), 1); // tout annulé
        QVERIFY(d.layer(0).background);
        preset->setCurrentIndex(preset->findText(QStringLiteral("Android 1080p")));
        QCOMPARE(w.tools().artboard.width, 360);
        emit bg->activated(int(img::Artboard::Background::Black));
        add->click();
        QVERIFY(w.tools().artboard.adding);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(10, 10));
        const int p = d.active();
        QVERIFY(d.layer(p).artboard);
        QCOMPARE(d.layer(p).artboard->rect, (img::Rect{10, 10, 360, 640}));
        QCOMPARE(d.layer(p).artboard->background, img::Artboard::Background::Black);
        QCOMPARE(d.width(), 370);
        QCOMPARE(d.height(), 650);
        QVERIFY(!w.tools().artboard.adding && !add->isChecked()); // un seul plan par appui sur le bouton (PhotoCraft #33160)
        auto* gear = w.findChild<QToolButton*>(QStringLiteral("artboardOptions"));
        QVERIFY(gear && gear->menu() && gear->menu()->actions().size() == 4);
        for (int k = 0; k < 4; ++k) {
            QVERIFY(gear->menu()->actions().at(k)->isChecked());
            QCOMPARE(gear->menu()->actions().at(k)->isEnabled(), k == 0);
        }
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            canvas->fitToWindow();
            QApplication::processEvents();
            w.grab().save(out + QStringLiteral("/outil-plan-de-travail.png"));
        }
    }

    // Police entière : les identifiants sans caractère restent visibles, sans pouvoir insérer un caractère nul (#30302).
    void unencodedGlyphs()
    {
        GlyphsPanel panel;
        panel.resize(500, 400);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.setFontFamily(QStringLiteral("DejaVu Sans"), QStringLiteral("Book"));
        // Par identifiant au départ ; par Unicode, les glyphes sans caractère viennent à la fin (PhotoCraft #30300)
        QMenu menu;
        panel.fillMenu(menu);
        QVERIFY(menu.actions().at(0)->isChecked() && !menu.actions().at(1)->isChecked());
        menu.actions().at(1)->trigger();
        auto* model = panel.grid()->model();
        quint32 previous = 0;
        QModelIndex bare, em;
        for (int i = 0; i < model->rowCount(); ++i) {
            const auto cell = model->index(i, 0);
            const auto id = cell.data(GlyphsModel::GlyphIdRole).toUInt();
            if (!id) {
                QCOMPARE(previous, 0u);
                QVERIFY(!cell.data(Qt::UserRole).toString().isEmpty());
                if (cell.data(Qt::UserRole).toString() == QStringLiteral("\u2003")) em = cell;
                continue;
            }
            QVERIFY(id > previous);
            previous = id;
            QVERIFY(!cell.data(Qt::UserRole).isValid());
            QVERIFY(cell.data(Qt::ToolTipRole).toString().contains(QString::number(id)));
            if (!bare.isValid() && !QRawFont::fromFont(cell.data(Qt::FontRole).value<QFont>()).boundingRect(id).isEmpty()) bare = cell;
        }
        QVERIFY(bare.isValid() && em.isValid());
        // La case porte bien le dessin du glyphe, en plus du fond fourni par Qt.
        const auto paint = [&](QAbstractItemDelegate* delegate) {
            QImage image(panel.grid()->gridSize(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            QStyleOptionViewItem option;
            option.initFrom(panel.grid());
            option.rect = image.rect();
            QPainter painter(&image);
            delegate->paint(&painter, option, bare);
            painter.end();
            return image;
        };
        QStyledItemDelegate empty;
        QVERIFY(paint(panel.grid()->itemDelegate()) != paint(&empty));
        QSignalSpy refusal(&panel, &GlyphsPanel::refused);
        int chosen = 0;
        connect(&panel, &GlyphsPanel::glyphChosen, &panel, [&] { ++chosen; });
        emit panel.grid()->doubleClicked(bare);
        QCOMPARE(chosen, 0);
        QCOMPARE(refusal.count(), 1);
        QVERIFY(refusal.front().front().toString().contains(QStringLiteral("caractère")));
        panel.grid()->setCurrentIndex(bare);
        panel.grid()->setFocus();
        QTest::keyClick(panel.grid(), Qt::Key_Return);
        QCOMPARE(refusal.count(), 2);
        QCOMPARE(chosen, 0);
        emit panel.grid()->doubleClicked(em);
        QCOMPARE(chosen, 1);
        panel.category()->setCurrentIndex(2);
        QVERIFY(model->rowCount() > 0);
        for (int i = 0; i < model->rowCount(); ++i) QVERIFY(!model->index(i, 0).data(GlyphsModel::GlyphIdRole).isValid());
    }

    void textStylesPanels()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        img::TextContent t;
        t.text = "Titre";
        t.size = 40;
        t.styles = img::TextContent::Underline;
        t.m = {1, 0, 0, 1, 20, 60};
        const int a = s->newTextLayer(t);
        t.text = "Corps";
        t.size = 12;
        t.styles = 0;
        t.m = {1, 0, 0, 1, 20, 160};
        const int b = s->newTextLayer(t);
        // Texte › Panneaux › Panneau Styles de caractères : ouvert
        w.command(QStringLiteral("type.panels.characterStyles"))->trigger();
        QTRY_VERIFY(w.command(QStringLiteral("window.panel.characterStyles"))->isChecked());
        QTRY_VERIFY(w.command(QStringLiteral("type.panels.characterStyles"))->isChecked() && !w.command(QStringLiteral("type.panels.glyphs"))->isChecked()); // PhotoCraft #30296
        TextStylesPanel* chars = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("characterStylesList")) chars = p;
        QVERIFY(chars);
        QCOMPARE(chars->list()->count(), 1); // Aucun
        // Créer un style d'après le titre
        s->setActiveLayer(a);
        s->commit(QStringLiteral("Textes")); // la saisie de plus bas revient à cet état
        const int listed = s->history().index();
        // Le calque choisi sans que son texte soit en saisie : un style vide, que le calque ne prend pas (PhotoCraft #27572)
        chars->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        QCOMPARE(s->doc().textStyles.character.size(), size_t(1));
        QVERIFY(s->doc().textStyles.character[0].chars.empty());
        QVERIFY(s->doc().layer(a).text->charStyle.empty());
        chars->closeOptions();
        s->editTextStyleList([](img::Document& d) { return img::deleteTextStyle(d, false, "Style de caractère 1"); });
        QVERIFY(s->doc().textStyles.character.empty());
        // En saisie : les réglages du texte
        QVERIFY(w.currentCanvas()->editTextLayer(a));
        chars->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        QVERIFY(w.currentCanvas()->isEditingText());
        w.currentCanvas()->cancelText();
        chars->closeOptions();
        QCOMPARE(s->doc().textStyles.character.size(), size_t(1));
        QCOMPARE(s->history().index(), listed); // la liste change sans étape (PhotoCraft #27593)
        QCOMPARE(chars->list()->count(), 2);
        QCOMPARE(chars->list()->item(1)->text(), QStringLiteral("Style de caractère 1"));
        {
            // Menu du panneau › Dupliquer le style : la copie suit sa source ; on la supprime
            QMenu menu;
            chars->list()->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
            chars->fillMenu(menu);
            QAction* dup = nullptr;
            for (QAction* x : menu.actions())
                if (x->text() == QStringLiteral("Dupliquer le style")) dup = x;
            QVERIFY(dup && dup->isEnabled());
            dup->trigger();
            QCOMPARE(s->doc().textStyles.character.size(), size_t(2));
            QCOMPARE(s->doc().textStyles.character[1].name, std::string("Style de caractère 1 copie"));
            // Il demande d'abord ; « Ne plus afficher » ne compte qu'avec Oui (PhotoCraft #27579)
            const QString skipKey = QStringLiteral("dialogs/characterStyleDeleteSkip");
            QSettings().remove(skipKey);
            for (const bool yes : {false, true}) {
                QString asked;
                QTimer::singleShot(0, &w, [&] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    if (!box) return;
                    asked = box->text();
                    box->checkBox()->setChecked(true);
                    box->button(yes ? QMessageBox::Yes : QMessageBox::No)->click();
                });
                chars->findChild<QToolButton*>(QStringLiteral("styleDelete"))->click();
                QCOMPARE(asked, QStringLiteral("Supprimer le style de caractère « Style de caractère 1 copie » ?"));
                QCOMPARE(s->doc().textStyles.character.size(), size_t(yes ? 1 : 2));
                QCOMPARE(QSettings().value(skipKey).toBool(), yes);
            }
            QCOMPARE(s->history().index(), listed);
        }
        const auto askAgain = qScopeGuard([] { QSettings().remove(QStringLiteral("dialogs/characterStyleDeleteSkip")); });
        // Un clic l'applique au calque de texte actif : le corps prend la taille et le soulignement
        s->setActiveLayer(b);
        QApplication::processEvents();
        emit chars->list()->itemClicked(chars->list()->item(1));
        QCOMPARE(s->doc().layer(b).text->size, 40.f);
        QVERIFY(s->doc().layer(b).text->has(img::TextContent::Underline));
        QCOMPARE(s->doc().layer(b).text->charStyle, std::string("Style de caractère 1"));
        QCOMPARE(s->doc().layer(b).text->text, std::string("Corps"));
        // Un remplacement : « + », puis Effacer le remplacement
        s->changeActiveText(
            [](img::TextContent x) {
                x.size = 20;
                return x;
            },
            QStringLiteral("Taille"));
        QApplication::processEvents();
        QCOMPARE(chars->list()->currentItem()->text(), QStringLiteral("Style de caractère 1+"));
        chars->findChild<QToolButton*>(QStringLiteral("styleClearOverride"))->click();
        QCOMPARE(s->doc().layer(b).text->size, 40.f);
        QCOMPARE(chars->list()->currentItem()->text(), QStringLiteral("Style de caractère 1"));
        // Options du style (double clic), dans une boîte à trois pages : une copie, montrée par Aperçu, validée en une étape
        // par OK, oubliée par Annuler (PhotoCraft #28050, #28051)
        const int optionsStart = s->history().index();
        emit chars->list()->itemDoubleClicked(chars->list()->item(1));
        QVERIFY(chars->options()->isVisibleTo(chars));
        const auto option = [](TextStylesPanel* p, const char* name) { return p->options()->findChild<QWidget*>(QLatin1String(name)); };
        const auto include = [&](TextStylesPanel* p, const char* name) { return qobject_cast<QCheckBox*>(option(p, name)); };
        // Le style ne fixe que ce qui différait du texte ordinaire : le corps et le soulignement
        QVERIFY(include(chars, "includeSize")->isChecked() && include(chars, "includeUnderline")->isChecked());
        QVERIFY(!include(chars, "includeTracking")->isChecked() && !option(chars, "styleTracking")->isEnabled() && !option(chars, "styleAlign"));
        QVERIFY(QApplication::activeModalWidget() == chars->options());
        const auto press = [&](QDialogButtonBox::StandardButton which) { chars->options()->findChild<QDialogButtonBox*>()->button(which)->click(); };
        const auto* pages = chars->options()->findChild<QListWidget*>(QStringLiteral("stylePages"));
        QVERIFY(pages && pages->count() == 3 && pages->currentRow() == 0);
        auto* shown = qobject_cast<QCheckBox*>(option(chars, "stylePreview"));
        QVERIFY(shown && shown->isChecked());
        qobject_cast<QDoubleSpinBox*>(option(chars, "styleSize"))->setValue(50);
        QCOMPARE(s->doc().layer(b).text->size, 50.f);
        shown->click();
        QCOMPARE(s->doc().layer(b).text->size, 40.f);
        shown->click();
        QCOMPARE(s->doc().layer(b).text->size, 50.f);
        QCOMPARE(s->history().index(), optionsStart);
        press(QDialogButtonBox::Cancel);
        QVERIFY(!chars->options()->isVisible());
        QCOMPARE(s->doc().layer(b).text->size, 40.f);
        QCOMPARE(s->history().index(), optionsStart);
        emit chars->list()->itemDoubleClicked(chars->list()->item(1));
        QCOMPARE(qobject_cast<QDoubleSpinBox*>(option(chars, "styleSize"))->value(), 40.);
        qobject_cast<QDoubleSpinBox*>(option(chars, "styleSize"))->setValue(50);
        qobject_cast<QLineEdit*>(option(chars, "styleName"))->setText(QStringLiteral("Grand"));
        press(QDialogButtonBox::Ok);
        QVERIFY(!chars->options()->isVisible());
        QCOMPARE(s->history().index(), optionsStart + 1);
        QCOMPARE(s->doc().layer(b).text->charStyle, std::string("Grand"));
        QCOMPARE(s->doc().layer(b).text->size, 50.f);
        QCOMPARE(s->doc().layer(a).text->size, 40.f); // le titre n'utilisait pas le style
        emit chars->list()->itemDoubleClicked(chars->list()->item(1));
        // Une case décochée rend le réglage hérité, recochée elle fixe cette valeur
        include(chars, "includeUnderline")->click();
        QVERIFY(!s->doc().layer(b).text->has(img::TextContent::Underline) && !option(chars, "styleUnderline")->isEnabled());
        include(chars, "includeTracking")->click();
        QVERIFY(option(chars, "styleTracking")->isEnabled());
        qobject_cast<QDoubleSpinBox*>(option(chars, "styleTracking"))->setValue(75);
        QCOMPARE(s->doc().layer(b).text->tracking, 75);
        if (const QString out = qEnvironmentVariable("IMAGINE_CAPTURES"); !out.isEmpty()) {
            chars->options()->grab().save(out + QStringLiteral("/styles-options.png"));
        }
        press(QDialogButtonBox::Ok);
        QCOMPARE(s->history().index(), optionsStart + 2);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier le style de caractère nommé"));
        QCOMPARE(s->doc().layer(b).text->tracking, 75);
        s->undo();
        // Annuler : le nom et la taille reviennent
        s->undo();
        QCOMPARE(s->doc().layer(b).text->charStyle, std::string("Style de caractère 1"));
        // Styles de paragraphes : le style de base en tête, un nouveau style centré
        TextStylesPanel* paras = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->list()->objectName() == QStringLiteral("paragraphStylesList")) paras = p;
        QVERIFY(paras);
        paras->setSession(s);
        QCOMPARE(paras->list()->item(0)->text(), QStringLiteral("Style de paragraphe de base"));
        s->changeActiveText(
            [](img::TextContent x) {
                x.align = img::TextContent::Align::Center;
                return x;
            },
            QStringLiteral("Centrer"));
        QApplication::processEvents();
        QCOMPARE(paras->list()->currentItem()->text(), QStringLiteral("Style de paragraphe de base+"));
        paras->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        // Sans saisie, le nouveau style ne fixe rien (PhotoCraft #31487) ; pendant la saisie, il suit le texte
        s->setActiveLayer(a);
        QApplication::processEvents();
        emit paras->list()->itemClicked(paras->list()->item(1));
        QVERIFY(s->doc().layer(a).text->align != img::TextContent::Align::Center);
        s->undo();
        // Créé sans étape, il se retire de même (PhotoCraft #31560)
        QVERIFY(s->editTextStyleList([](img::Document& doc) { return img::deleteTextStyle(doc, true, "Style de paragraphe 1"); }));
        s->setActiveLayer(b);
        QVERIFY(w.currentCanvas()->editTextLayer(b));
        QApplication::processEvents();
        paras->findChild<QToolButton*>(QStringLiteral("styleNew"))->click();
        w.currentCanvas()->commitText();
        s->setActiveLayer(a);
        QApplication::processEvents();
        emit paras->list()->itemClicked(paras->list()->item(1));
        QVERIFY(s->doc().layer(a).text->align == img::TextContent::Align::Center);
        // Un style de paragraphe porte aussi des formats de caractères ; Alt + clic applique sans les remplacements
        emit paras->list()->itemDoubleClicked(paras->list()->item(1));
        QVERIFY(include(paras, "includeAlign")->isChecked() && option(paras, "styleAlign")->isEnabled());
        if (!include(paras, "includeBold")->isChecked()) include(paras, "includeBold")->click();
        auto* bold = qobject_cast<QCheckBox*>(option(paras, "styleBold"));
        if (!bold->isChecked()) bold->click();
        QVERIFY(s->doc().layer(a).text->has(img::TextContent::FauxBold));
        paras->applyStyle("Style de paragraphe 1", true);
        QVERIFY(!img::textStyleOverridden(s->doc().textStyles, *s->doc().layer(a).text, false));
        // Pendant la saisie : à un point d'insertion un style de caractère n'a rien à changer ; à une sélection, à elle seule ;
        // et le texte en cours suit un changement de style
        {
            CanvasWidget* c = w.currentCanvas();
            QVERIFY(c->editTextLayer(b));
            const std::string style = s->doc().textStyles.character[0].name;
            c->applyTextStyle(false, "", true);
            QTest::keyClick(c, Qt::Key_Home);
            chars->applyStyle(style);
            QCOMPARE(w.statusBar()->currentMessage(), QStringLiteral("Sélectionnez du texte pour appliquer un style de caractère"));
            QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
            QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
            QTest::keyRelease(c, Qt::Key_Shift);
            chars->applyStyle(style, true);
            QCOMPARE(c->selectedText().charStyle, style);
            chars->editOptions(style);
            qobject_cast<QDoubleSpinBox*>(option(chars, "styleSize"))->setValue(33);
            press(QDialogButtonBox::Ok);
            QCOMPARE(c->selectedText().size, 33.f);
            c->commitText();
            QCOMPARE(s->doc().layer(b).text->styleAt(0).size, 33.f);
            QVERIFY(s->doc().layer(b).text->styleAt(3).size != 33.f);
        }
        // Noms de l'historique (PhotoCraft #27592) et liste changée sans étape (#27593)
        {
            const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
            const auto style = [&]() -> const img::TextStyle& { return s->doc().textStyles.character[0]; };
            const std::string name = style().name;
            const auto text = [&](int i) -> const img::TextContent& { return *s->doc().layer(i).text; };
            s->setActiveLayer(a);
            chars->applyStyle(name, true);
            QCOMPARE(label(), QStringLiteral("Appliquer le style de caractère nommé"));
            s->toggleLayerSelected(b);
            chars->applyStyle(name, true);
            s->setActiveLayer(a);
            chars->applyStyle("");
            QCOMPARE(label(), QStringLiteral("Appliquer le style de caractère"));
            chars->applyStyle(name, true);
            const auto track = [](int n) {
                return [n](img::TextContent x) {
                    x.tracking = n;
                    return x;
                };
            };
            s->changeActiveText(track(120), QStringLiteral("Approche"));
            // Redéfinir : le texte lâche ses remplacements, puis le style les prend ; l'aspect ne change pas
            const int before = s->history().index();
            const img::TextContent written = text(a);
            const img::TextStyle was = style();
            chars->redefine();
            QCOMPARE(s->history().index(), before + 2);
            QCOMPARE(s->history().label(before + 1), std::string("Effacer les remplacements de caractères"));
            QCOMPARE(label(), QStringLiteral("Modifier le style de caractère nommé"));
            QVERIFY(text(a) == written && style().chars.value.tracking == 120);
            QCOMPARE(text(b).tracking, 120);
            s->undo();
            QVERIFY(text(a).tracking != 120 && text(a).charStyle == name && style() == was);
            s->undo();
            QVERIFY(text(a) == written && style() == was);
            chars->clearOverride();
            QCOMPARE(label(), QStringLiteral("Effacer les remplacements de caractères"));
            s->undo();
            // Renommer, supprimer : pas d'étape, Rétablir reste possible, le document est à enregistrer
            const int kept = s->history().index(), states = s->history().count();
            const QImage shown = s->render();
            s->setUnsaved(false);
            s->markSaved(QStringLiteral("/tmp/styles.imagine"));
            QVERIFY(!s->isModified());
            chars->editOptions(name);
            auto* field = qobject_cast<QLineEdit*>(option(chars, "styleName"));
            field->setText(QStringLiteral("Autre nom"));
            press(QDialogButtonBox::Ok);
            QCOMPARE(text(a).charStyle, std::string("Autre nom"));
            QVERIFY(s->isModified() && s->history().index() == kept && s->history().count() == states);
            // Annuler puis Rétablir : chaque état nomme un style de sa propre liste
            const auto whole = [&] {
                for (const int i : {a, b})
                    if (const std::string& n = text(i).charStyle; !n.empty() && !img::findTextStyle(s->doc().textStyles, false, n)) return false;
                return true;
            };
            s->undo();
            QVERIFY(whole());
            s->redo();
            QCOMPARE(text(a).charStyle, std::string("Autre nom"));
            QVERIFY(whole());
            // Pendant une saisie, la suppression n'emporte pas le texte en cours, qu'Annuler la saisie retire
            CanvasWidget* c = w.currentCanvas();
            QVERIFY(c->editTextLayer(a));
            QTest::keyClick(c, Qt::Key_End);
            QTest::keyClicks(c, QStringLiteral("x"));
            chars->list()->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
            chars->findChild<QToolButton*>(QStringLiteral("styleDelete"))->click();
            QVERIFY(s->doc().textStyles.character.empty());
            QTest::keyClicks(c, QStringLiteral("y"));
            c->cancelText();
            QVERIFY(s->doc().textStyles.character.empty() && text(a).charStyle.empty() && text(b).charStyle.empty());
            QCOMPARE(text(a).text, written.text);
            QCOMPARE(text(a).tracking, 120);
            QCOMPARE(s->history().index(), kept);
            QCOMPARE(s->render(), shown);
            // Un style qu'aucun texte n'utilise change sans étape
            chars->createStyle();
            chars->closeOptions();
            const std::string loose = style().name;
            s->setActiveLayer(0);
            chars->editOptions(loose);
            if (!include(chars, "includeSize")->isChecked()) include(chars, "includeSize")->click();
            qobject_cast<QDoubleSpinBox*>(option(chars, "styleSize"))->setValue(61);
            press(QDialogButtonBox::Ok);
            QCOMPARE(style().chars.value.size, 61.f);
            QCOMPARE(s->history().index(), kept);
            // Utilisé par un calque qui n'est pas actif, l'étape garde son nom
            s->setActiveLayer(b);
            chars->applyStyle(loose, true);
            s->setActiveLayer(0);
            chars->editOptions(loose);
            qobject_cast<QDoubleSpinBox*>(option(chars, "styleSize"))->setValue(62);
            press(QDialogButtonBox::Ok);
            QCOMPARE(label(), QStringLiteral("Options de style"));
            s->setActiveLayer(a);
            s->setUnsaved(false);
        }
        // Supprimer le style : le calque garde ses réglages
        paras->list()->setCurrentRow(1, QItemSelectionModel::ClearAndSelect);
        paras->findChild<QToolButton*>(QStringLiteral("styleDelete"))->click();
        QVERIFY(s->doc().textStyles.paragraph.empty());
        QVERIFY(s->doc().layer(a).text->align == img::TextContent::Align::Center && s->doc().layer(a).text->paraStyle.empty());
    }

    // Menu du panneau Styles de caractères › Charger : les styles d'un PSD ou d'un PSB (PhotoCraft #27577)
    void characterStylesLoad()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("styles.psd")), empty = dir.filePath(QStringLiteral("vide.psd"));
        MainWindow w;
        w.show();
        img::TextContent t;
        t.text = "Titre";
        t.size = 40;
        t.m = {1, 0, 0, 1, 20, 60};
        QString error;
        {
            Session* source = w.newDocument(300, 200, true)->session();
            QVERIFY(psdfiles::write(empty, source->doc(), error));
            const int k = source->newTextLayer(t);
            for (const auto& [name, size] : {std::pair{"Commun", 30.f}, std::pair{"Nouveau", 50.f}}) {
                img::TextStyle style;
                style.name = name;
                style.chars.fields = img::CharPatch::Size;
                style.chars.value.size = size;
                source->doc().textStyles.character.push_back(style);
            }
            QVERIFY(img::applyTextStyle(source->doc(), false, "Nouveau", {k}));
            QVERIFY(psdfiles::write(path, source->doc(), error));
            img::Document back(1, 1);
            QVERIFY(psdfiles::read(path, back, error));
            QCOMPARE(back.textStyles.character.size(), size_t(2));
        }
        Session* s = w.newDocument(300, 200, true)->session();
        const int k = s->newTextLayer(t);
        TextStylesPanel panel(&w.tools(), false);
        panel.setSession(s);
        img::TextStyle own;
        own.name = "Commun";
        own.chars.fields = img::CharPatch::Size;
        own.chars.value.size = 12.f;
        QVERIFY(s->editTextStyles([&](img::Document& d) {
            d.textStyles.character.push_back(own);
            return img::applyTextStyle(d, false, "Commun", {k}, true);
        }, QStringLiteral("Style")));
        QCOMPARE(s->doc().layer(k).text->size, 12.f);
        QString text;
        const auto load = [&](const QString& file, const char* button) {
            text.clear();
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                text = box->text();
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == QString::fromUtf8(button)) return b->click();
                box->reject();
            });
            panel.loadStylesFrom(file);
            QApplication::processEvents();
        };
        const int steps = s->history().index();
        load(empty, "OK");
        QVERIFY(text.contains(QStringLiteral("n'en contient pas")));
        load(path, "Annuler");
        QVERIFY(text.startsWith(QLatin1Char('1')));
        QCOMPARE(s->doc().textStyles.character.size(), size_t(1));
        // Ignorer : le nouveau s'ajoute, sans étape ; il reste après une annulation
        load(path, "Ignorer");
        QCOMPARE(s->history().index(), steps);
        QCOMPARE(s->doc().textStyles.character.size(), size_t(2));
        QCOMPARE(s->doc().layer(k).text->size, 12.f);
        s->undo();
        QCOMPARE(s->doc().textStyles.character.size(), size_t(1));
        QCOMPARE(QString::fromStdString(s->doc().textStyles.character[0].name), QStringLiteral("Nouveau"));
        s->redo();
        // Remplacer : une étape, le texte suit ; rien à changer la fois d'après
        load(path, "Remplacer");
        QCOMPARE(s->history().index(), steps + 1);
        QCOMPARE(QString::fromStdString(s->history().label(steps + 1)), QStringLiteral("Charger les styles de caractères"));
        QCOMPARE(s->doc().layer(k).text->size, 30.f);
        load(path, "Remplacer");
        QCOMPARE(s->history().index(), steps + 1);
        // La ligne n'est que dans ce panneau
        QMenu menu;
        panel.fillMenu(menu);
        const auto has = [](const QMenu& m, const char* text) {
            return std::ranges::any_of(m.actions(), [&](const QAction* a) { return a->isEnabled() && a->text() == QString::fromUtf8(text); });
        };
        QVERIFY(has(menu, "Charger les styles de caractères…"));
        TextStylesPanel paragraphs(&w.tools(), true);
        QMenu other;
        paragraphs.fillMenu(other);
        QVERIFY(!has(other, "Charger les styles de caractères…"));

        // Le panneau Styles de paragraphe charge les siens (PhotoCraft #31490)
        const QString file = dir.filePath(QStringLiteral("paragraphes.psd"));
        {
            Session* source = w.newDocument(300, 200, true)->session();
            const int m = source->newTextLayer(t);
            for (const char* name : {"Chapeau", "Légende", "Note"}) {
                img::TextStyle style;
                style.name = name;
                style.chars.fields = img::CharPatch::Size;
                style.chars.value.size = 22.f;
                source->doc().textStyles.paragraph.push_back(style);
            }
            QVERIFY(img::applyTextStyle(source->doc(), true, "Chapeau", {m}));
            QVERIFY(psdfiles::write(file, source->doc(), error));
            source->setUnsaved(false);
        }
        const size_t characters = s->doc().textStyles.character.size();
        paragraphs.setSession(s);
        paragraphs.loadStylesFrom(file);
        QCOMPARE(s->doc().textStyles.paragraph.size(), size_t(3));
        QCOMPARE(s->doc().textStyles.character.size(), characters);
        // Ctrl + clic en choisit plusieurs : seul Supprimer reste, et une seule étape les retire (PhotoCraft #31492)
        QListWidget* list = paragraphs.list();
        paragraphs.show();
        const auto click = [&](int row, Qt::KeyboardModifiers mods) {
            QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, list->visualItemRect(list->item(row)).center());
        };
        const auto button = [&](const char* name) { return paragraphs.findChild<QToolButton*>(QLatin1String(name)); };
        list->clearSelection();
        click(1, Qt::ControlModifier);
        click(3, Qt::ControlModifier);
        QCOMPARE(list->selectedItems().size(), 2);
        QVERIFY(button("styleDelete")->isEnabled() && !button("styleNew")->isEnabled() && !button("styleRedefine")->isEnabled());
        paragraphs.refresh();
        QCOMPARE(list->selectedItems().size(), 2);
        const int count = s->history().index();
        paragraphs.deleteSelected();
        QCOMPARE(s->history().index(), count + 1);
        QCOMPARE(s->doc().textStyles.paragraph.size(), size_t(1));
        QCOMPARE(QString::fromStdString(s->doc().textStyles.paragraph[0].name), QStringLiteral("Légende"));
        paragraphs.deleteSelected(); // rien de choisi : le voisin reste
        QCOMPARE(s->doc().textStyles.paragraph.size(), size_t(1));
        s->setUnsaved(false);
    }

    // Styles : Nouveau pendant une saisie (PhotoCraft #27573), marque des paragraphes (#31484), menu (#31500), étapes (#31558)
    void paragraphStyleStates_data()
    {
        QTest::addColumn<int>("part");
        QTest::newRow("nouveau") << 0;
        QTest::newRow("marque") << 1;
        QTest::newRow("étapes") << 2;
        QTest::newRow("menu") << 3;
    }

    void paragraphStyleStates()
    {
        QFETCH(int, part);
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(400, 300, true));
        Session* s = w.currentSession();
        CanvasWidget* c = w.currentCanvas();
        img::TextContent t;
        t.text = "Un\nDeux";
        t.size = 30;
        t.m = {1, 0, 0, 1, 20, 60};
        const int a = s->newTextLayer(t);
        s->setActiveLayer(a);
        s->commit(QStringLiteral("Texte"));
        TextStylesPanel *chars = nullptr, *paras = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<TextStylesPanel*>(x); p && p->window()->isAncestorOf(p))
                (p->list()->objectName() == QStringLiteral("paragraphStylesList") ? paras : chars) = p;
        QVERIFY(chars && paras);
        chars->setSession(s);
        paras->setSession(s);
        const auto text = [&]() -> const img::TextContent& { return *s->doc().layer(a).text; };
        const auto label = [&](int back = 0) { return QString::fromStdString(s->history().label(s->history().index() - back)); };
        const auto restyle = [&](const std::function<void(img::TextContent&)>& f) {
            s->changeActiveText([&](img::TextContent x) { return f(x), x; }, QStringLiteral("Réglage"));
            QApplication::processEvents();
        };

        if (part == 0) {
            // Les caractères sélectionnés, d'un seul aspect, prennent le style créé ; pas ceux d'aspects mêlés
            restyle([](img::TextContent& x) { x.restyle(0, 1, [](img::CharStyle& r) { r.tracking = 90; }); });
            QVERIFY(c->editTextLayer(a));
            c->selectAllText();
            chars->createStyle();
            QVERIFY(c->selectedText().charStyle.empty());
            c->setTextCaret(1);
            chars->createStyle();
            QCOMPARE(s->doc().textStyles.character.size(), size_t(2));
            QVERIFY(c->selectedText().charStyle.empty());
            QTest::keyClick(c, Qt::Key_Home);
            QTest::keyClick(c, Qt::Key_Right, Qt::ShiftModifier);
            QTest::keyRelease(c, Qt::Key_Shift);
            chars->createStyle();
            QCOMPARE(c->selectedText().charStyle, std::string("Style de caractère 3"));
            QCOMPARE(c->selectedText().styleAt(0).tracking, 90);
            QCOMPARE(chars->list()->currentItem()->text(), QStringLiteral("Style de caractère 3"));
            chars->closeOptions();
            c->cancelText();
        }

        // Un réglage propre aux caractères marque aussi le style de paragraphe, sauf à un point d'insertion
        restyle([](img::TextContent& x) { x.restyle([](img::CharStyle& r) { r = {}; }); });
        paras->createStyle();
        paras->closeOptions();
        paras->applyStyle("Style de paragraphe 1", true);
        if (part == 2) QCOMPARE(label(), QStringLiteral("Appliquer le style de paragraphe nommé"));
        QCOMPARE(paras->list()->currentItem()->text(), QStringLiteral("Style de paragraphe 1"));
        restyle([](img::TextContent& x) { x.restyle([](img::CharStyle& r) { r.tracking = 40; }); });
        if (part == 1) {
            QCOMPARE(paras->list()->currentItem()->text(), QStringLiteral("Style de paragraphe 1+"));
            QVERIFY(c->editTextLayer(a));
            c->setTextCaret(1);
            paras->refresh();
            QCOMPARE(paras->list()->currentItem()->text(), QStringLiteral("Style de paragraphe 1"));
            c->cancelText();
        }

        if (part == 2) {
            // Effacer, puis Redéfinir en deux étapes
            const img::TextContent written = text();
            paras->clearOverride();
            QCOMPARE(label(), QStringLiteral("Effacer les remplacements de paragraphe"));
            QVERIFY(text().tracking == 0);
            s->undo();
            const int before = s->history().index();
            const img::TextStyle was = s->doc().textStyles.paragraph[0];
            paras->redefine();
            QCOMPARE(s->history().index(), before + 2);
            QCOMPARE(label(1), QStringLiteral("Effacer les remplacements de paragraphe"));
            QCOMPARE(label(), QStringLiteral("Modifier le style de paragraphe nommé"));
            QVERIFY(text() == written && s->doc().textStyles.paragraph[0].chars.value.tracking == 40);
            s->undo();
            QVERIFY(text().tracking == 0 && text().paraStyle == "Style de paragraphe 1" && s->doc().textStyles.paragraph[0] == was);
            s->redo();
            // Rien à prendre : une seule étape au plus ; le style de base garde les anciens noms
            const int same = s->history().index();
            paras->redefine();
            QVERIFY(s->history().index() <= same + 1);
            paras->editOptions("Style de paragraphe 1");
            qobject_cast<QCheckBox*>(paras->options()->findChild<QWidget*>(QStringLiteral("includeAlign")))->click();
            QCOMPARE(label(), QStringLiteral("Modifier le style de paragraphe nommé"));
            paras->closeOptions();
            paras->applyStyle("");
            QCOMPARE(label(), QStringLiteral("Appliquer le style de paragraphe"));
            restyle([](img::TextContent& x) { x.restyle([](img::CharStyle& r) { r.tracking = 70; }); });
            paras->clearOverride();
            QCOMPARE(label(), QStringLiteral("Effacer le remplacement"));

            // Nouveau, Dupliquer et Renommer changent la liste sans étape (PhotoCraft #31560)
            const int kept = s->history().index();
            const auto names = [&] {
                QStringList out;
                for (const img::TextStyle& x : s->doc().textStyles.paragraph) out << QString::fromStdString(x.name);
                return out;
            };
            const qsizetype had = names().size();
            paras->createStyle();
            const auto rename = [](TextStylesPanel* p, const QString& to) {
                auto* field = p->options()->findChild<QLineEdit*>(QStringLiteral("styleName"));
                field->setText(to);
                emit field->editingFinished();
            };
            rename(paras, QStringLiteral("Titre"));
            paras->closeOptions();
            QCOMPARE(names().size(), had + 1);
            QVERIFY(names().contains(QStringLiteral("Titre")));
            const auto choose = [&](const QString& name) {
                for (int k = 0; k < paras->list()->count(); ++k)
                    if (paras->list()->item(k)->text() == name) paras->list()->setCurrentRow(k, QItemSelectionModel::ClearAndSelect);
            };
            choose(QStringLiteral("Titre"));
            QMenu menu;
            paras->fillMenu(menu);
            for (QAction* x : menu.actions())
                if (x->text() == QStringLiteral("Dupliquer le style")) x->trigger();
            QCOMPARE(names().size(), had + 2);
            QCOMPARE(s->history().index(), kept);
            // Supprimer un style utilisé fait une étape, qu'Annuler défait sans rendre le style
            paras->applyStyle("Titre", true);
            const int applied = s->history().index();
            choose(QStringLiteral("Titre"));
            paras->findChild<QToolButton*>(QStringLiteral("styleDelete"))->click();
            QVERIFY(!names().contains(QStringLiteral("Titre")));
            QCOMPARE(s->history().index(), applied + 1);
            QCOMPARE(label(), QStringLiteral("Appliquer le style de paragraphe nommé"));
            s->undo();
            QCOMPARE(s->history().index(), applied);
            QVERIFY(!names().contains(QStringLiteral("Titre")));
            // Un nom de style de caractère vide ou déjà pris est refusé avec un message (PhotoCraft #28056)
            s->setActiveLayer(0);
            chars->createStyle();
            QVERIFY(!chars->options()->isVisible()); // un nouveau style de caractère n'ouvre pas sa boîte
            const QString first = QString::fromStdString(s->doc().textStyles.character.back().name);
            chars->createStyle();
            const std::string second = s->doc().textStyles.character.back().name;
            for (const QString& name : {QString(), first}) {
                QString why;
                QTimer::singleShot(0, &w, [&] {
                    if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) why = box->text(), box->accept();
                });
                chars->editOptions(second);
                rename(chars, name);
                chars->options()->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
                QVERIFY(chars->options()->isVisible()); // la boîte reste ouverte
                chars->closeOptions();
                QVERIFY(name.isEmpty() ? !why.isEmpty() : why.contains(first));
                QCOMPARE(s->doc().textStyles.character.back().name, second);
            }
            chars->closeOptions();
        }

        if (part == 3) {
            QMenu menu;
            paras->fillMenu(menu);
            QStringList rows;
            for (const QAction* x : menu.actions()) rows << (x->isSeparator() ? QStringLiteral("-") : x->text());
            QCOMPARE(rows, (QStringList{QStringLiteral("Nouveau style"), QStringLiteral("Options de style…"), QStringLiteral("-"), QStringLiteral("Dupliquer le style"),
                                        QStringLiteral("Supprimer le style"), QStringLiteral("Redéfinir le style"), QStringLiteral("Charger les styles de paragraphe…"), QStringLiteral("-"),
                                        QStringLiteral("Effacer le remplacement"), QStringLiteral("-"), w.command(QStringLiteral("type.loadDefaultTypeStyles"))->text(), w.command(QStringLiteral("type.saveDefaultTypeStyles"))->text()}));
        }
        s->setUnsaved(false);
        s->markSaved(QStringLiteral("/tmp/paragraphes.imagine"));
    }

    void actionsPanel()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(64, 64, true);
        QTRY_VERIFY(canvas->width() > 30);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({16, 16, 32, 32}, {255, 0, 0, 255});
        s->notifyPixels(QRect(0, 0, 64, 64));
        s->commit(QStringLiteral("Remplir"));
        ActionsPanel* panel = nullptr;
        for (QWidget* x : QApplication::allWidgets())
            if (auto* p = qobject_cast<ActionsPanel*>(x); p && p->window() == &w) panel = p;
        if (!panel) panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        QVERIFY(w.command(QStringLiteral("window.panel.actions"))->isEnabled());
        panel->setSets(ActionsPanel::defaultSets());
        QCOMPARE(panel->sets().size(), size_t(1));
        QCOMPARE(QString::fromStdString(panel->sets()[0].name), QStringLiteral("Actions par défaut"));
        const auto modal = [&](std::function<void(QDialog*)> set, bool ok = true) {
            QTimer::singleShot(0, &w, [set, ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    if (ok) dlg->accept();
                    else dlg->reject();
                }
            });
        };
        const auto pixels = [&] {
            std::vector<img::Rgba8> v;
            for (int y = 0; y < 64; y += 3)
                for (int x = 0; x < 64; x += 3) v.push_back(d.layer(0).pixelAt(x, y));
            return v;
        };
        const auto original = pixels();

        // Nouvelle action : la boîte (nom proposé, touche F3), puis l'enregistrement commence
        panel->select({0, -1, -1});
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("newActionDialog"));
            QCOMPARE(dlg->findChild<QLineEdit*>(QStringLiteral("actionName"))->text(), QStringLiteral("Action 1"));
            dlg->findChild<QLineEdit*>(QStringLiteral("actionName"))->setText(QStringLiteral("Négatif flou"));
            auto* key = dlg->findChild<QComboBox*>(QStringLiteral("actionKey"));
            key->setCurrentIndex(key->findText(QStringLiteral("F3")));
            dlg->findChild<QComboBox*>(QStringLiteral("actionColor"))->setCurrentIndex(1);
        });
        QVERIFY(panel->newAction());
        QVERIFY(panel->recording());
        const img::Action& action = panel->sets()[0].actions.at(0);
        QCOMPARE(QString::fromStdString(action.name), QStringLiteral("Négatif flou"));
        QCOMPARE(action.functionKey, 3);
        // Une commande sans boîte, une avec (Rayon 3), une annulée, une d'affichage que Photoshop garde : trois étapes
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        modal([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(3); });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        modal({}, false);
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        w.command(QStringLiteral("view.zoomIn"))->trigger();
        w.command(QStringLiteral("view.rulers"))->trigger(); // celle-ci non
        w.command(QStringLiteral("view.rulers"))->trigger();
        panel->findChild<QToolButton*>(QStringLiteral("actionStop"))->click();
        QVERIFY(!panel->recording());
        QCOMPARE(action.steps.size(), size_t(3));
        QCOMPARE(QString::fromStdString(action.steps[2].command), QStringLiteral("view.zoomIn"));
        panel->select({0, 0, 2});
        panel->deleteSelected();
        QCOMPARE(action.steps.size(), size_t(2));
        QCOMPARE(QString::fromStdString(action.steps[0].command), QStringLiteral("image.adjustments.invert"));
        QVERIFY(!action.steps[0].hasDialog);
        QCOMPARE(QString::fromStdString(action.steps[1].command), QStringLiteral("filter.blur.gaussianBlur"));
        QVERIFY(action.steps[1].hasDialog && !action.steps[1].dialog);
        QVERIFY(!action.steps[1].values.empty());
        QVERIFY(!action.steps[1].details.empty() && QString::fromStdString(action.steps[1].details[0]).startsWith(QStringLiteral("Rayon : 3")));
        const auto expected = pixels();
        QVERIFY(expected != original);

        // Lecture : le flou reprend son rayon enregistré, sans ouvrir de boîte à valider
        const auto back = [&] {
            while (s->history().index() > 0 && s->history().label(s->history().index()) != QStringLiteral("Remplir")) s->undo();
            QCOMPARE(pixels(), original);
        };
        back();
        modal([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(12); }); // un autre rayon retenu
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        back();
        panel->select({0, 0, -1});
        panel->play();
        QCOMPARE(pixels(), expected);
        // Lecture par la touche de fonction
        back();
        w.activateWindow();
        if (QTest::qWaitForWindowActive(&w)) {
            QTest::keyClick(canvas, Qt::Key_F3);
            QTRY_COMPARE(pixels(), expected);
            back();
        }
        // Commande de boîte de dialogue activée : la boîte s'ouvre avec le rayon enregistré, et attend
        panel->toggleDialog({0, 0, 1});
        QVERIFY(panel->sets()[0].actions[0].steps[1].dialog);
        double shown = 0;
        modal([&](QDialog* dlg) { shown = dlg->findChild<QDoubleSpinBox*>()->value(); });
        panel->playAction(0, 0);
        QCOMPARE(shown, 3.0);
        QCOMPARE(pixels(), expected);
        back();
        panel->toggleDialog({0, 0, 1});
        // Étape désactivée : sautée
        panel->toggleEnabled({0, 0, 1});
        panel->playAction(0, 0);
        QVERIFY(pixels() != expected);
        back();
        panel->toggleEnabled({0, 0, 1});

        // Point d'arrêt après le négatif : sans poursuite, la suite n'est pas jouée
        panel->select({0, 0, 0});
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->objectName(), QStringLiteral("insertStopDialog"));
            dlg->findChild<QPlainTextEdit*>(QStringLiteral("stopMessage"))->setPlainText(QStringLiteral("Vérifier"));
        });
        QVERIFY(panel->insertStop());
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(3));
        QString message;
        panel->stopMessage = [&](const QString& m, bool allow) {
            message = m;
            return allow;
        };
        panel->playAction(0, 0);
        QCOMPARE(message, QStringLiteral("Vérifier"));
        QVERIFY(pixels() != expected && pixels() != original); // le négatif seul
        back();
        panel->select({0, 0, 1});
        panel->deleteSelected();
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(2));

        // Commande indisponible : la question Continuer / Arrêter
        panel->sets()[0].actions[0].steps.insert(panel->sets()[0].actions[0].steps.begin(), img::ActionStep{"commande.inconnue", "Inconnue", true, false, false, {}, {}});
        QString error;
        panel->askContinue = [&](const QString& m) {
            error = m;
            return false;
        };
        panel->playAction(0, 0);
        QVERIFY(error.contains(QStringLiteral("Inconnue")));
        QCOMPARE(pixels(), original);
        panel->askContinue = [](const QString&) { return true; };
        panel->playAction(0, 0);
        QCOMPARE(pixels(), expected);
        back();
        panel->sets()[0].actions[0].steps.erase(panel->sets()[0].actions[0].steps.begin());

        // Insérer une commande de menu : la commande choisie est relevée, pas exécutée
        panel->select({0, 0, -1});
        panel->insertMenuItem();
        auto* insert = panel->findChild<QDialog*>(QStringLiteral("insertMenuItemDialog"));
        QVERIFY(insert);
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        QCOMPARE(pixels(), original);
        QVERIFY(insert->findChild<QLabel*>(QStringLiteral("insertMenuItemLabel"))->text().contains(QStringLiteral("Négatif")));
        insert->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(3));
        QVERIFY(panel->sets()[0].actions[0].steps[2].dialog);
        panel->select({0, 0, 2});
        panel->deleteSelected();

        // Mode Bouton : un bouton par action, qui la joue
        panel->setButtonMode(true);
        QPushButton* b = nullptr;
        for (QPushButton* x : panel->findChildren<QPushButton*>(QStringLiteral("actionButton")))
            if (x->text().startsWith(QStringLiteral("Négatif flou"))) b = x;
        QVERIFY(b);
        b->click();
        QCOMPARE(pixels(), expected);
        back();
        panel->setButtonMode(false);

        // Capture du panneau pour l'œil : action ouverte, étape avec son détail
        if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) {
            w.command(QStringLiteral("window.panel.actions"))->trigger();
            panel->select({0, 0, 1});
            panel->tree()->expandAll();
            QTest::qWait(100);
            panel->grab().save(shots + QStringLiteral("/actions.png"));
        }
        // Dupliquer, enregistrer et charger, puis relire les réglages gardés
        panel->select({0, 0, -1});
        panel->duplicateSelected();
        QCOMPARE(panel->sets()[0].actions.size(), size_t(2));
        QCOMPARE(panel->sets()[0].actions[1].functionKey, 0);
        const QString file = QDir::temp().filePath(QStringLiteral("imagine_actions_test.json"));
        QVERIFY(panel->saveActions(file, 0));
        QVERIFY(panel->loadActions(file, false));
        QCOMPARE(panel->sets().size(), size_t(2));
        QCOMPARE(panel->sets()[1], panel->sets()[0]);
        QFile::remove(file);
        {
            ActionsPanel again;
            QCOMPARE(again.sets(), panel->sets());
        }
        panel->clearAll();
        QVERIFY(panel->sets().empty());
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Les gestes des panneaux et des outils deviennent des étapes, rejouées sur un autre document et relues d'un .atn
    void gestureSteps_data()
    {
        QTest::addColumn<QString>("part");
        for (const char* part : {"layers", "channels", "paths", "history", "tools"}) QTest::newRow(part) << QString::fromLatin1(part);
    }
    void gestureSteps()
    {
        QFETCH(QString, part);
        using Kind = img::atn::Op::Kind;
        MainWindow w;
        w.resize(1500, 950);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.findChild<ActionsPanel*>();
        auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(panel && layers);
        // Deux documents de même contenu, l'un et l'autre avec deux calques du même nom
        const auto fresh = [&] {
            CanvasWidget* c = w.newDocument(200, 150, true);
            Session* s = c->session();
            for (const char* name : {"Ciel", "Arbre", "Ciel"}) {
                s->addLayer();
                s->renameLayer(s->doc().active(), QString::fromLatin1(name));
            }
            for (int i = 1; i < 4; ++i) s->doc().layer(i).pixels.fillRect({30 * i, 20, 60, 60}, {static_cast<uint8_t>(60 * i), 40, 200, 255});
            s->notifyPixels(QRect(0, 0, 200, 150));
            s->setActiveLayer(2);
            s->commit(QStringLiteral("Départ"));
            return c;
        };
        CanvasWidget* canvas = fresh();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        const auto state = [](Session* x) {
            QStringList out;
            const img::Document& d = x->doc();
            out << QStringLiteral("%1 × %2, actif %3").arg(d.width()).arg(d.height()).arg(d.activeOrNone());
            for (const img::Layer& l : d.layers())
                out << QStringLiteral("%1 %2 %3 %4 %5 %6 c%7 m%8 s%9").arg(QString::fromStdString(l.name)).arg(l.depth).arg(l.visible).arg(l.opacity).arg(l.fillOpacity).arg(int(l.blend)).arg(l.color).arg(l.mask.has_value()).arg(l.style ? int(l.style->items.size()) + 10 * l.style->enabled : 0)
                           + QStringLiteral(" v%1 e%2 t%3").arg(l.locks).arg(l.clipped).arg(l.text ? QString::fromStdString(l.text->text) : QString());
            for (const img::AlphaChannel& c : d.channels) out << QStringLiteral("couche %1 %2 %3 %4").arg(QString::fromStdString(c.name)).arg(c.opacity).arg(c.selectedAreas).arg(c.visible);
            for (const img::NamedPath& p : d.paths) out << QStringLiteral("tracé %1 %2 %3").arg(QString::fromStdString(p.name)).arg(p.work).arg(p.path.subpaths.size());
            out << QStringLiteral("tracé choisi %1, cible %2 %3").arg(d.activePath).arg(x->alphaTarget()).arg(x->editingMask());
            const img::Rect b = d.hasSelection() ? d.selection().bounds() : img::Rect{};
            out << QStringLiteral("sélection %1 %2 %3 %4").arg(b.x).arg(b.y).arg(b.w).arg(b.h);
            for (int i = 1; i < x->history().snapshotCount(); ++i) out << QString::fromStdString(x->history().snapshotName(i));
            return out;
        };
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Gestes"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QVERIFY(panel->recording());
        const auto& steps = panel->sets()[0].actions[0].steps;
        const auto kinds = [&] {
            std::vector<int> out;
            for (const img::ActionStep& step : steps) {
                const auto op = img::atn::op(step.values);
                out.push_back(op && step.command == img::kActionPhotoshopStep ? int(op->kind) : -1);
            }
            return out;
        };
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        // Un panneau rangé dans une colonne d'icônes n'est pas un enfant de la fenêtre
        const auto hidden = [&]<typename T>(T* found) {
            for (QWidget* x : QApplication::allWidgets())
                if (auto* it = qobject_cast<T*>(x)) found = it;
            return found;
        };
        const auto button = [&](QWidget* in, const char* name) { return in->findChild<QToolButton*>(QLatin1String(name)); };

        if (part == QLatin1String("layers")) {
            auto* list = layers->findChild<QListWidget*>();
            QTRY_COMPARE(list->count(), 4);
            const auto row = [&](int r, Qt::KeyboardModifiers mods = {}) {
                list->scrollToItem(list->item(r));
                QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, QPoint(list->visualItemRect(list->item(r)).right() - 40, list->visualItemRect(list->item(r)).center().y()));
                QCoreApplication::processEvents();
            };
            auto* blend = layers->findChild<QComboBox*>(QStringLiteral("layerBlendMode"));
            row(2); // le deuxième « Ciel »
            QCOMPARE(s->doc().active(), 1);
            QCOMPARE(steps.size(), size_t(1));
            QCOMPARE(img::atn::op(steps[0].values)->v[2], 1.0);
            QCOMPARE(QString::fromStdString(steps[0].details.at(0)), QStringLiteral("Nom : Ciel"));
            list->item(2)->setText(QStringLiteral("Nuages"));
            for (QSpinBox* spin : layers->findChildren<QSpinBox*>()) {
                if (spin->objectName() == QLatin1String("fill")) continue;
                spin->setValue(70);
                spin->setValue(55); // un seul réglage
                break;
            }
            layers->findChild<QSpinBox*>(QStringLiteral("fill"))->setValue(80);
            blend->setCurrentIndex(blend->findData(int(img::BlendMode::Multiply)));
            emit blend->activated(blend->currentIndex());
            QTRY_COMPARE(steps.size(), size_t(5));
            QCOMPARE(kinds(), (std::vector<int>{int(Kind::SelectLayer), int(Kind::SetLayer), int(Kind::SetLayer), int(Kind::LayerFill), int(Kind::SetLayer)}));
            QCOMPARE(img::atn::op(steps[2].values)->v[0], 55.0);
            row(0);
            row(1, Qt::ControlModifier);
            QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
            QCOMPARE(img::atn::op(steps.back().values)->v[1], 1.0);
            row(1, Qt::ControlModifier);
            QCOMPARE(img::atn::op(steps.back().values)->v[1], 3.0);
            button(layers, "newLayerButton")->click();
            QTest::mouseClick(button(layers, "newGroupButton"), Qt::LeftButton); // sans le Ctrl des clics d'avant
            QVERIFY(s->activeIsGroup());
            layers->droppedOnButton(1, QStringLiteral("newLayerButton"), false); // duplique le nouveau calque
            layers->droppedOnButton(1, QStringLiteral("deleteLayerButton"), false);
            layers->droppedOnButton(1, QStringLiteral("newGroupButton"), false);
            QCOMPARE(QString::fromStdString(steps.back().command), QStringLiteral("layer.groupLayers"));
            run("layer.layerMask.revealAll");
            QMenu colors;
            layers->addColorItems(&colors);
            colors.actions().at(3)->trigger();
            QCOMPARE(kinds().back(), int(Kind::LayerColor));
            // L'œil d'un autre calque, par son nom ; l'ordre, par le rang de Photoshop
            for (int r = 0; r < list->count(); ++r)
                if (list->item(r)->text() == QLatin1String("Nuages")) {
                    list->scrollToItem(list->item(r));
                    QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(10, list->visualItemRect(list->item(r)).center().y()));
                    QCoreApplication::processEvents();
                    QCOMPARE(kinds().back(), int(Kind::ShowLayer));
                    row(r);
                    const QRect top = list->visualItemRect(list->item(0));
                    QVERIFY(layers->dropLayers(r, QPoint(top.center().x(), top.top() + 1), false));
                    break;
                }
            QCOMPARE(kinds().back(), int(Kind::MoveTo));
            // Le style de la boîte, quel que soit le menu qui l'ouvre
            QTimer::singleShot(0, &w, [&] {
                if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->accept();
            });
            run("layer.layerStyle.dropShadow");
            QCOMPARE(kinds().back(), int(Kind::Style));
            QVERIFY(!steps.back().hasDialog);
        } else if (part == QLatin1String("channels")) {
            auto* channels = hidden(static_cast<ChannelsPanel*>(nullptr));
            QVERIFY(channels);
            s->selectMask(img::Mask::rect(200, 150, {10, 10, 50, 40}), QStringLiteral("Sélection"));
            QTRY_VERIFY(button(channels, "saveChannel")->isEnabled());
            button(channels, "saveChannel")->click();
            button(channels, "newChannel")->click();
            QTRY_COMPARE(steps.size(), size_t(2));
            auto* list = channels->findChild<QListWidget*>(QStringLiteral("channelList"));
            QTRY_COMPARE(list->count(), 6);
            channels->click(5, {});
            list->item(5)->setText(QStringLiteral("Détails"));
            channels->click(4, {});
            channels->click(4, Qt::ControlModifier);
            button(channels, "deleteChannel")->click();
            channels->click(0, {});
            QCOMPARE(kinds(), (std::vector<int>{int(Kind::SaveSelection), int(Kind::NewChannel), int(Kind::SelectChannel), int(Kind::RenameChannel), int(Kind::SelectChannel), int(Kind::LoadChannel),
                                                int(Kind::DeleteChannel), int(Kind::SelectChannel)}));
        } else if (part == QLatin1String("paths")) {
            auto* paths = hidden(static_cast<PathsPanel*>(nullptr));
            QVERIFY(paths);
            s->selectMask(img::Mask::rect(200, 150, {10, 10, 50, 40}), QStringLiteral("Sélection"));
            button(paths, "pathFromSelection")->click();
            QCOMPARE(s->paths().size(), size_t(1));
            button(paths, "pathSelection")->click();
            w.tools().foreground = QColor(20, 200, 90);
            button(paths, "pathFill")->click();
            button(paths, "pathStroke")->click();
            button(paths, "pathNew")->click();
            auto* list = paths->findChild<QListWidget*>(QStringLiteral("pathsList"));
            QTRY_VERIFY(list->count() >= 2);
            list->setCurrentRow(1); // le tracé de travail, sous le nouveau
            button(paths, "pathDelete")->click();
            QCOMPARE(kinds(), (std::vector<int>{int(Kind::WorkPath), int(Kind::PathSelection), int(Kind::FillPath), int(Kind::StrokePath), int(Kind::NewPath), int(Kind::SelectPath), int(Kind::DeletePath)}));
        } else if (part == QLatin1String("history")) {
            auto* history = w.findChild<HistoryPanel*>();
            QVERIFY(history);
            button(history, "historyNewSnapshot")->click();
            s->renameLayer(2, QStringLiteral("Autre"));
            auto* list = history->findChild<QListWidget*>(QStringLiteral("historyList"));
            QTRY_COMPARE(list->count(), s->history().snapshotCount() + s->history().count());
            list->setCurrentRow(s->history().snapshotCount() - 1);
            QCOMPARE(kinds(), (std::vector<int>{int(Kind::Snapshot), int(Kind::SelectSnapshot)}));
            QCOMPARE(QString::fromStdString(s->doc().layer(2).name), QStringLiteral("Arbre"));
        } else {
            w.setTool(Tool::RectMarquee);
            drag(at(20, 20), at(80, 70));
            w.setTool(Tool::EllipseMarquee);
            drag(at(60, 40), at(120, 110), Qt::ShiftModifier);
            QCOMPARE(kinds(), (std::vector<int>{int(Kind::Select), int(Kind::Select)}));
            QCOMPARE(img::atn::op(steps[1].values)->v[0], 11.0);
            QTest::keyClick(canvas, Qt::Key_Right);
            QTest::keyClick(canvas, Qt::Key_Right);
            QCOMPARE(steps.size(), size_t(3)); // deux flèches, un déplacement
            QCOMPARE(img::atn::op(steps[2].values)->v[3], 2.0);
            w.setTool(Tool::PaintBucket);
            w.tools().foreground = QColor(250, 120, 10);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(50, 40));
            QCOMPARE(kinds().back(), int(Kind::Bucket));
            w.setTool(Tool::Gradient);
            w.tools().gradient.classic = true;
            drag(at(20, 20), at(110, 90));
            QCOMPARE(kinds().back(), int(Kind::Gradient));
            run("select.deselect");
            w.setTool(Tool::MagicWand);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(3, 140));
            QCOMPARE(kinds().back(), int(Kind::Wand));
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(-3, 140));
            QCOMPARE(QString::fromStdString(steps.back().command), QStringLiteral("select.deselect"));
            w.setTool(Tool::Move);
            w.tools().move.autoSelect = false;
            drag(at(70, 40), at(84, 49));
            QCOMPARE(kinds().back(), int(Kind::Transform));
            run("edit.freeTransform");
            w.tools().transform.scaleX = 1.5;
            w.tools().transform.angle = 30;
            canvas->commitTransform();
            QCOMPARE(kinds().back(), int(Kind::Transform));
            QCOMPARE(img::atn::op(steps.back().values)->v[0], 150.0);
            w.setTool(Tool::Type);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(40, 120));
            QTRY_VERIFY(canvas->isEditingText());
            QTest::keyClicks(canvas, QStringLiteral("Bonjour"));
            canvas->commitText();
            QVERIFY(kinds().back() == int(Kind::NewText) || kinds().back() == int(Kind::AddText));
            w.setTool(Tool::Crop);
            drag(at(0, 0), at(12, 9)); // poignée du coin haut gauche
            canvas->commitCrop();
            QCOMPARE(kinds().back(), int(Kind::Crop));
            // Un trait : seulement avec « Permettre l'enregistrement d'outil »
            w.setTool(Tool::Brush);
            s->setActiveLayer(1);
            const size_t count = steps.size();
            drag(at(20, 20), at(60, 60));
            QCOMPARE(steps.size(), count);
            s->undo();
            QMenu menu;
            panel->fillMenu(menu);
            const auto toggle = [&] {
                for (QAction* one : menu.actions())
                    if (one->text() == QStringLiteral("Permettre l'enregistrement d'outil")) return one->trigger();
            };
            toggle();
            const auto off = qScopeGuard([] { ActionsPanel::setToolRecording(false); });
            QVERIFY(ActionsPanel::toolRecording());
            auto* list = layers->findChild<QListWidget*>();
            QTRY_COMPARE(list->count(), s->doc().layerCount());
            QCOMPARE(s->doc().active(), 1); // annuler garde le calque choisi juste avant le trait (PhotoCraft #1356)
            list->setCurrentRow(0); // l'action, elle, doit encore le choisir : le calque de texte était actif
            list->setCurrentRow(list->count() - 2);
            QCOMPARE(s->doc().active(), 1);
            const QImage bare = s->render();
            w.tools().foreground = QColor(20, 60, 220);
            drag(at(150, 100), at(175, 125));
            QTRY_VERIFY(!canvas->isStroking());
            QCOMPARE(kinds().back(), int(Kind::PaintStroke));
            QVERIFY(s->render() != bare);
            w.tools().foreground = QColor(250, 120, 10); // le trait garde sa couleur, le pot prend celle du moment
        }
        const std::vector<img::ActionStep> recorded = steps;
        QTRY_VERIFY(!canvas->isStroking());
        panel->stop();
        QCoreApplication::processEvents();
        if (part == QLatin1String("layers")) QTest::qWait(450); // l'opacité s'est validée
        const QStringList expected = state(s);
        const QImage image = s->render();

        // Un .atn garde les mêmes étapes, valeur pour valeur
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("gestes.atn"));
        img::atn::Report report;
        QVERIFY(panel->saveActions(file, 0, &report));
        for (const auto& own : report.own) qInfo("Pour Imagine seulement : %s", own.c_str());
        QVERIFY(panel->loadActions(file, true, &report));
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), recorded.size());
        for (size_t k = 0; k < recorded.size(); ++k) {
            QCOMPARE(QString::fromStdString(panel->sets()[0].actions[0].steps[k].command), QString::fromStdString(recorded[k].command));
            QCOMPARE(panel->sets()[0].actions[0].steps[k].values, recorded[k].values);
        }

        // Rejouées sur l'autre document : le même résultat
        panel->askContinue = [](const QString& why) {
            qWarning("%s", qPrintable(why));
            return false;
        };
        CanvasWidget* other = fresh();
        QTRY_VERIFY(other->width() > 100);
        if (part == QLatin1String("channels") || part == QLatin1String("paths")) other->session()->selectMask(img::Mask::rect(200, 150, {10, 10, 50, 40}), QStringLiteral("Sélection"));
        QVERIFY(panel->playAction(0, 0));
        if (part == QLatin1String("history")) other->session()->renameLayer(2, QStringLiteral("Arbre"));
        QCOMPARE(state(other->session()), expected);
        const QImage replayed = other->session()->render();
        QCOMPARE(replayed.size(), image.size());
        int far = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const QRgb a = image.pixel(x, y), b = replayed.pixel(x, y);
                far += std::max({std::abs(qRed(a) - qRed(b)), std::abs(qGreen(a) - qGreen(b)), std::abs(qBlue(a) - qBlue(b)), std::abs(qAlpha(a) - qAlpha(b))}) > 2;
            }
        QCOMPARE(far, 0);
        for (CanvasWidget* c : {canvas, other}) c->session()->setUnsaved(false);
    }

    // Ce que PhotoCraft enregistre et que Photoshop n'a pas toujours dans un .atn : la transformation d'un tracé, le dégradé
    // modifié sur l'image, l'œil des filtres dynamiques, les sélections intelligentes, les options de fusion avancées, la durée
    // d'un trait à l'aérographe et les réglages d'un script de Remplir ; rejoués ailleurs, ils rendent la même chose
    void ownGestureSteps_data()
    {
        QTest::addColumn<QString>("part");
        for (const char* part : {"path", "gradient", "filters", "quick", "object", "blending", "airbrush", "script", "pathEdit", "gradientPreset", "gradientContent", "symmetry", "artHistory", "masks", "dynamicMask", "frame", "propertyLink", "maskDrop"}) QTest::newRow(part) << QString::fromLatin1(part);
    }
    void ownGestureSteps()
    {
        QFETCH(QString, part);
        using Op = img::atn::Op;
        using Kind = Op::Kind;
        MainWindow w;
        w.resize(1500, 950);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.findChild<ActionsPanel*>();
        auto* layers = w.findChild<LayersPanel*>();
        QVERIFY(panel && layers);
        const auto run = [&](const char* id) { w.command(QLatin1String(id))->trigger(); };
        const auto modal = [&](std::function<void(QDialog*)> fill) {
            QTimer::singleShot(0, &w, [fill] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    fill(dlg);
                    dlg->accept();
                }
            });
        };
        const auto fresh = [&] {
            CanvasWidget* c = w.newDocument(200, 150, true);
            Session* s = c->session();
            s->addLayer();
            img::Document& d = s->doc();
            d.layer(1).pixels.fillRect({60, 40, 80, 60}, {200, 30, 30, 255});
            const auto square = [](double at, double side) {
                img::Path p;
                p.subpaths.push_back({true, {img::Knot::corner(at, at), img::Knot::corner(at + side, at), img::Knot::corner(at + side, at + side), img::Knot::corner(at, at + side)}, img::PathOp::Combine});
                return p;
            };
            d.paths.push_back({.name = "Autre", .path = square(5, 20)});
            d.paths.push_back({.name = "Carré", .path = square(30, 60)});
            s->notifyPixels(QRect(0, 0, 200, 150));
            s->setActiveLayer(1);
            if (part == QLatin1String("artHistory")) { // la source : l'instantané blanc
                d.layer(0).pixels.fillRect({0, 0, 200, 150}, {0, 0, 0, 255});
                d.layer(1).visible = false;
                s->setActiveLayer(0);
            } else if (part == QLatin1String("gradientContent")) {
                img::FillContent f;
                f.kind = img::FillContent::Kind::Gradient;
                f.stops = {{0.f, {1, 0, 0}}, {1.f, {0, 0, 1}}};
                s->newFillLayer(f, QStringLiteral("Dégradé 1"), QStringLiteral("Dégradé"));
            }
            s->commit(QStringLiteral("Départ"));
            if (part == QLatin1String("frame")) {
                img::makeFrame(d, img::rectShape(30, 20, 90, 70), {}, "Cadre");
                const int square = 1;
                s->setActiveLayer(square);
                s->commit(QStringLiteral("Cadre"));
            }
            if (part == QLatin1String("propertyLink") || part == QLatin1String("maskDrop")) {
                s->addLayer();
                d.layer(2).pixels.fillRect({10, 90, 30, 30}, {30, 30, 200, 255});
                d.layer(2).name = "Autre";
                s->setActiveLayer(1);
                s->commit(QStringLiteral("Calques"));
            }
            if (part == QLatin1String("maskDrop")) {
                s->selectMask(img::Mask::rect(200, 150, {0, 0, 100, 110}), QStringLiteral("Sélection"));
                s->addMask(Session::MaskKind::RevealSelection);
                d.layer(1).vmask = img::VectorMask{square(70, 30)};
                s->deselect();
                s->commit(QStringLiteral("Masques"));
            }
            if (part == QLatin1String("masks")) {
                s->addMask(Session::MaskKind::RevealAll);
                for (const int x : {70, 90}) {
                    s->selectMask(img::Mask::rect(200, 150, {x, 0, 30, 150}), QStringLiteral("Sélection"));
                    s->addExtraMask();
                }
                s->deselect();
            }
            if (part == QLatin1String("filters")) {
                run("layer.smartObjects.convertToSmartObject");
                modal([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(4); });
                run("filter.blur.gaussianBlur");
                run("image.adjustments.invert");
            }
            return c;
        };
        CanvasWidget* canvas = fresh();
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Gestes"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        const auto off = qScopeGuard([] { ActionsPanel::setToolRecording(false); });
        const auto& steps = panel->sets()[0].actions[0].steps;
        const auto ops = [&] {
            std::vector<img::atn::Op> out;
            for (const img::ActionStep& step : steps)
                for (const auto& op : img::atn::ops(step.values)) out.push_back(op);
            return out;
        };
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto drag = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            QTest::mouseMove(canvas, (from + to) / 2);
            QTest::mouseMove(canvas, to);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
        };
        int held = 0;
        if (part == QLatin1String("path")) {
            w.setTool(Tool::PathSelection);
            s->setActivePath(1);
            QVERIFY(canvas->beginTransform(CanvasWidget::TransformMode::Warp));
            for (auto& point : w.tools().transform.warp->mesh->points) point[0] += point[1] / 4;
            canvas->warpChanged();
            const img::Path before = d.paths[1].path;
            canvas->commitTransform();
            QVERIFY(!(d.paths[1].path == before));
            QVERIFY(canvas->beginTransform());
            w.tools().transform.scaleX = 0.5;
            canvas->commitTransform();
            QCOMPARE(ops().size(), size_t(2));
            QVERIFY(ops()[0].kind == Kind::PathTransform && ops()[0].v[0] >= 0 && ops()[1].kind == Kind::PathTransform && ops()[1].v[0] == -1);
            QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Transformer le tracé"));
            QCOMPARE(QString::fromStdString(steps[0].details.at(0)), QStringLiteral("Nom : Carré"));
            s->setActivePath(-1);
        } else if (part == QLatin1String("gradient")) {
            w.tools().foreground = Qt::black;
            w.tools().background = Qt::white;
            w.tools().gradient.classic = false;
            w.setTool(Tool::Gradient);
            drag(at(40, 75), at(160, 75)); // un nouveau calque
            w.tools().foreground = QColor(250, 20, 20);
            drag(at(160, 75), at(185, 140)); // sa fin
            QCOMPARE(ops().size(), size_t(2));
            const img::GradientLine line = img::gradientHandles(*d.activeLayer()->fill, img::fillFrame(*d.activeLayer(), d.bounds()));
            const QPointF from(at(line.start[0], line.start[1])), way = QPointF(at(line.end[0], line.end[1])) - from;
            const QPointF aside = QPointF(-way.y(), way.x()) / std::hypot(way.x(), way.y()) * 14; // la bande, hors de la ligne
            QTest::mouseClick(canvas, Qt::LeftButton, {}, (from + way * 0.3 + aside).toPoint()); // un arrêt de plus
            QCOMPARE(d.activeLayer()->fill->stops.size(), size_t(3));
            drag(at(20, 20), at(60, 130)); // redessiné
            const QString radial = QStringLiteral("propertiesGradientStyle1");
            QTRY_VERIFY(w.propertiesPanel()->findChild<QToolButton*>(radial));
            w.propertiesPanel()->findChild<QToolButton*>(radial)->click();
            const auto all = ops();
            QCOMPARE(all.size(), size_t(5));
            for (const auto& op : all) QCOMPARE(int(op.kind), int(Kind::GradientEdit));
            QCOMPARE(all[0].v[5], 1.0);
            QCOMPARE(int(all[3].v[0]), int(img::atn::Op::Line));
            QCOMPARE(int(all[4].v[0]), int(img::atn::Op::Style));
        } else if (part == QLatin1String("filters")) {
            auto* list = layers->findChild<QListWidget*>();
            const auto eye = [&](const QString& name) {
                QCoreApplication::processEvents();
                for (int r = 0; r < list->count(); ++r)
                    if (list->item(r)->text() == name) {
                        list->scrollToItem(list->item(r));
                        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(10, list->visualItemRect(list->item(r)).center().y()));
                        QCoreApplication::processEvents();
                        return true;
                    }
                return false;
            };
            QCOMPARE(d.activeLayer()->smart->filters.size(), size_t(2));
            QVERIFY(eye(QStringLiteral("Flou gaussien")));
            QVERIFY(!d.activeLayer()->smart->filters[0].visible);
            QVERIFY(eye(QStringLiteral("Filtres dynamiques")));
            QVERIFY(!d.activeLayer()->smart->filtersEnabled);
            QVERIFY(eye(QStringLiteral("Filtres dynamiques")));
            const auto all = ops();
            QCOMPARE(all.size(), size_t(3));
            QVERIFY(all[0].kind == Kind::FilterVisible && all[0].v[0] == 0 && all[0].v[2] == 0);
            QVERIFY(all[1].v[0] == -1 && all[1].v[2] == 0 && all[2].v[2] == 1);
        } else if (part == QLatin1String("quick")) {
            w.setTool(Tool::QuickSelection);
            w.tools().quick.op = img::Mask::Op::Replace;
            w.tools().quick.brush.size = 20;
            w.tools().quick.allLayers = true;
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 70));
            drag(at(20, 20), at(20, 60), Qt::ShiftModifier);
            QTest::keyRelease(canvas, Qt::Key_Shift);
            w.tools().quick.allLayers = false;
            QCOMPARE(ops().size(), size_t(2));
            QVERIFY(ops()[0].kind == Kind::QuickSelect && ops()[0].v[1] == 20 && ops()[0].v[2] == 1 && ops()[1].v[0] == img::atn::Op::Add);
        } else if (part == QLatin1String("object")) {
            w.setTool(Tool::ObjectSelection);
            w.tools().object.allLayers = true;
            w.tools().object.lasso = false;
            drag(at(45, 25), at(155, 115));
            QVERIFY(d.hasSelection());
            w.tools().object.finder = true;
            QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(100, 70));
            QTest::keyRelease(canvas, Qt::Key_Alt);
            w.tools().object.allLayers = false;
            QCOMPARE(ops().size(), size_t(2));
            QVERIFY(ops()[0].kind == Kind::ObjectSelect && img::atn::points(ops()[0].text).size() == 2);
            QVERIFY((int(ops()[1].v[1]) & img::atn::Op::AtPoint) && ops()[1].v[0] == img::atn::Op::Subtract);
        } else if (part == QLatin1String("blending")) {
            modal([](QDialog* dlg) {
                dlg->findChild<QCheckBox*>(QStringLiteral("styleChannel1"))->setChecked(false);
                dlg->findChild<QCheckBox*>(QStringLiteral("styleAdvanced1"))->setChecked(false);
                dlg->findChild<BlendIfSlider*>(QStringLiteral("styleBlendIfUnder"))->dragHalf(1, 200, true);
                auto* curve = static_cast<CurveEditor*>(dlg->findChild<QWidget*>(QStringLiteral("styleCurveEditor")));
                dlg->findChild<QComboBox*>(QStringLiteral("styleCurveChannel"))->setCurrentIndex(3);
                curve->setFocus();
                QTest::mouseClick(curve, Qt::LeftButton, {}, {100, 60});
                curve->setSelectedValue(.4f, .3f);
            });
            run("layer.layerStyle.blendingOptions");
            QCOMPARE(int(d.activeLayer()->advanced.excluded), 2);
            QCOMPARE(d.activeLayer()->advanced.curves.set().curves[3][0].points.size(), size_t(3));
            QCOMPARE(ops().size(), size_t(1));
            QVERIFY(ops()[0].kind == Kind::BlendOptions && !steps[0].hasDialog);
        } else if (part == QLatin1String("airbrush")) {
            ActionsPanel::setToolRecording(true);
            w.setTool(Tool::Brush);
            w.tools().foreground = QColor(20, 60, 220);
            auto& b = w.tools().activeBrush();
            b.size = 24;
            b.flow = 0.05f;
            b.buildUp = true;
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(30, 30));
            QTest::qWait(700);
            QTest::mouseMove(canvas, at(32, 120));
            QTest::qWait(300);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(32, 120));
            QTRY_VERIFY(!canvas->isStroking());
            QCOMPARE(ops().size(), size_t(1));
            QCOMPARE(int(ops()[0].kind), int(Kind::PaintStroke));
            held = d.layer(1).pixels.pixel(30, 30).a;
            QVERIFY(held > d.layer(1).pixels.pixel(31, 75).a + 20); // il s'est accumulé sous l'appui
            b.buildUp = false; // le trait garde ses réglages
            b.flow = 1;
        } else if (part == QLatin1String("pathEdit")) {
            // Un point déplacé, un tracé dessiné à la Plume, un point supprimé par Édition › Effacer, un composant déplacé
            w.setTool(Tool::DirectSelection);
            s->setActivePath(1);
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(30, 30));
            drag(at(30, 30), at(22, 14));
            const img::PathPoint moved = d.paths[1].path.subpaths[0].knots[0].anchor;
            QVERIFY(std::abs(moved.x - 22) < 1.5 && std::abs(moved.y - 14) < 1.5);
            QCOMPARE(ops().size(), size_t(1));
            QCOMPARE(int(ops()[0].kind), int(Kind::EditPath));
            QCOMPARE(QString::fromStdString(steps[0].details.at(0)), QStringLiteral("Nom : Carré"));
            const auto edit = img::atn::pathEdit(ops()[0]);
            QVERIFY(edit && edit->path == d.paths[1].path && edit->label == steps[0].label && !edit->label.empty());
            QTest::keyClick(canvas, Qt::Key_Delete);
            QCOMPARE(d.paths[1].path.subpaths[0].knots.size(), size_t(3));
            QCOMPARE(int(ops().back().kind), int(Kind::EditPath));
            s->setActivePath(-1);
            w.setTool(Tool::Pen);
            const size_t before = ops().size();
            for (const QPoint p : {at(110, 20), at(170, 30), at(150, 90)}) QTest::mouseClick(canvas, Qt::LeftButton, {}, p);
            QCOMPARE(d.paths.size(), size_t(3));
            QVERIFY(d.paths[2].work && ops().size() > before && ops().back().v[0] == img::atn::Op::WorkPath);
            // Nommer, dupliquer ou supprimer un tracé a déjà son étape
            const size_t drawn = ops().size();
            s->savePath(2, QStringLiteral("Triangle"));
            QCOMPARE(ops().size(), drawn);
            s->undo();
        } else if (part == QLatin1String("gradientPreset")) {
            auto* picker = w.panel(QStringLiteral("gradients"))->findChild<GradientPicker*>();
            QVERIFY(picker);
            w.tools().foreground = QColor(20, 200, 60);
            w.tools().background = QColor(240, 240, 20);
            s->setActiveLayer(0);
            picker->choose(0, 0); // l'arrière-plan : le dégradé de l'outil seulement
            QCOMPARE(ops().size(), size_t(0));
            s->setActiveLayer(1);
            picker->choose(0, 0);
            picker->choose(0, 1);
            QCOMPARE(d.layerCount(), 3);
            QCOMPARE(ops().size(), size_t(2));
            for (const auto& op : ops()) QVERIFY(op.kind == Kind::GradientPreset && op.v[0] == 0);
            QCOMPARE(QString::fromStdString(steps[0].label), QStringLiteral("Dégradé prédéfini"));
            // Déposé sur l'image
            img::GradientPreset own;
            own.name = "Mien";
            own.colors = {{0, img::GradientPreset::Source::Foreground}, {0.4f, img::GradientPreset::Source::Rgb, {0.1f, 0.2f, 0.9f}}, {1, img::GradientPreset::Source::Background}};
            own.opacity = {{0, 1}, {1, 0.5f}};
            own.colorMidpoints = {0.3f, 0.5f};
            own.smoothness = 1;
            const auto file = img::grd::writeLibrary({img::GradientGroup{"Essai", {own}}});
            QVERIFY(file);
            QMimeData mime;
            mime.setData(QLatin1String(GradientPicker::kMime), QByteArray(reinterpret_cast<const char*>(file->data()), qsizetype(file->size())));
            QDragEnterEvent enter(at(8, 8), Qt::CopyAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &enter);
            QDragMoveEvent move(at(8, 8), Qt::CopyAction, &mime, Qt::LeftButton, {});
            QApplication::sendEvent(canvas, &move);
            QDropEvent drop(QPointF(at(8, 8)), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(canvas, &drop);
            QCOMPARE(ops().size(), size_t(3));
            QVERIFY(ops()[2].v[0] == 1 && ops()[2].v[1] == 8 && ops()[2].v[2] == 8);
            QVERIFY(img::atn::gradientPreset(ops()[2]) == GradientPicker::presetFromMime(&mime));
        } else if (part == QLatin1String("gradientContent")) {
            modal([](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>(QStringLiteral("angle"))->setValue(30); dlg->findChild<QComboBox*>(QStringLiteral("style"))->setCurrentIndex(1); });
            run("layer.layerContentOptions");
            QCOMPARE(d.activeLayer()->fill->angle, 30.f);
            QCOMPARE(ops().size(), size_t(1));
            QVERIFY(ops()[0].kind == Kind::GradientEdit && (int(ops()[0].v[0]) & img::atn::Op::Style));
            QCOMPARE(steps.size(), size_t(1));
        } else if (part == QLatin1String("symmetry")) {
            w.setTool(Tool::Brush);
            w.chooseSymmetry(static_cast<int>(img::SymmetryMode::Radial), 4);
            QVERIFY(canvas->isTransforming());
            w.tools().transform.x += 20;
            w.tools().transform.angle = 30;
            canvas->commitTransform();
            QCOMPARE(ops().size(), size_t(2));
            QVERIFY(ops()[0].kind == Kind::Symmetry && ops()[0].v[0] == img::atn::Op::SymmetryPreset && ops()[0].v[2] == 4);
            QVERIFY(ops()[1].kind == Kind::PathTransform && ops()[1].v[5] == img::atn::Op::SymmetryAxes);
            QCOMPARE(QString::fromStdString(steps[1].label), QStringLiteral("Transformer la symétrie"));
            w.chooseSymmetry(-1);
            w.restoreLastSymmetry();
            QCOMPARE(ops().size(), size_t(4));
            QVERIFY(ops()[2].v[0] == img::atn::Op::SymmetryOff && ops()[3].v[0] == img::atn::Op::SymmetryLast);
            QVERIFY(s->symmetry() && std::abs(s->symmetry()->cx - 120) < 0.01);
        } else if (part == QLatin1String("artHistory")) {
            ActionsPanel::setToolRecording(true);
            w.setTool(Tool::ArtHistoryBrush);
            w.tools().artArea = 60;
            w.tools().artTolerance = 0;
            w.tools().artHistoryBrush.size = 4;
            w.tools().artHistoryBrush.hardness = 1;
            const auto restored = [](const img::Document& doc) {
                int n = 0;
                for (int y = 0; y < 150; ++y)
                    for (int x = 0; x < 200; ++x) n += doc.layer(0).pixels.pixel(x, y).r > 128;
                return n;
            };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 70));
            const int click = restored(d);
            QTRY_VERIFY_WITH_TIMEOUT(restored(d) > click, 5000); // l'appui prolongé
            QTest::mouseMove(canvas, at(120, 80));
            QTest::qWait(60);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(120, 80));
            held = restored(d);
            QCOMPARE(ops().size(), size_t(1));
            QCOMPARE(int(ops()[0].kind), int(Kind::PaintStroke));
            w.tools().artArea = 200; // le trait garde ses réglages
        } else if (part == QLatin1String("masks")) {
            // Rangée, vignette, œil et chaînon du panneau Calques, puis le menu d'un masque
            auto* list = layers->findChild<QListWidget*>();
            QTRY_COMPARE(list->count(), 4);
            const auto rect = [&](int row) { return list->visualItemRect(list->item(row)); };
            const auto click = [&](int row, int x) { QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(x, rect(row).center().y())); };
            const auto item = [&](const QString& label) {
                for (const auto& one : w.layerContextItems(d.active(), int(LayersPanel::MenuPart::Mask)))
                    if (one.label == label) return one;
                return MainWindow::ContextItem{};
            };
            click(1, rect(1).left() + 65);
            QTRY_COMPARE(d.chosenMaskIndex(), 1);
            item(QStringLiteral("Soustraire")).run();
            item(QStringLiteral("Inverser le masque de fusion")).run();
            item(QStringLiteral("Descendre le masque")).run();
            QCOMPARE(d.chosenMaskIndex(), 2);
            modal([](QDialog* dlg) { dlg->findChild<QLineEdit*>()->setText(QStringLiteral("Bord")); });
            item(QStringLiteral("Renommer le masque…")).run();
            QTRY_COMPARE(list->item(2)->text(), QStringLiteral("Bord"));
            click(1, rect(1).left() + 8);
            QTRY_VERIFY(!d.activeLayer()->mask->at(1).enabled);
            QCoreApplication::processEvents();
            click(1, rect(1).right() - 13);
            QTRY_VERIFY(!d.activeLayer()->mask->at(1).linked);
            const auto all = ops();
            QCOMPARE(all.size(), size_t(7));
            const std::array<int, 7> parts{Op::MaskChosen, Op::MaskOperation, Op::MaskInverted, Op::MaskMoved, Op::MaskNamed, Op::MaskEnabled, Op::MaskLinked};
            for (size_t k = 0; k < all.size(); ++k) QVERIFY(all[k].kind == Kind::MaskEdit && all[k].v[0] == parts[k]);
            QVERIFY(all[0].v[2] == 1 && all[4].text == "Bord" && all[5].v[1] == 0 && all[5].v[2] == 1);
            QCOMPARE(QString::fromStdString(steps[1].label), QStringLiteral("Opération du masque de fusion"));
            QCOMPARE(QString::fromStdString(steps[1].details.at(0)), QStringLiteral("Soustraire"));
        } else if (part == QLatin1String("dynamicMask")) {
            run("layer.layerMask.dynamicLuminosity");
            QTRY_VERIFY(w.findChild<QComboBox*>(QStringLiteral("dynamicMaskSource")));
            auto* source = w.findChild<QComboBox*>(QStringLiteral("dynamicMaskSource"));
            source->setCurrentIndex(1);
            emit source->activated(1);
            QVERIFY(s->chosenMask()->dynamic->source == img::DynamicMask::Source::Below);
            QCOMPARE(steps.size(), size_t(2));
            QCOMPARE(ops().size(), size_t(1));
            QVERIFY(ops()[0].kind == Kind::MaskEdit && ops()[0].v[0] == Op::MaskDynamic);
            QCOMPARE(QString::fromStdString(steps[1].label), QStringLiteral("Régler le masque dynamique"));
            source->setCurrentIndex(0); // réglé encore : la même étape
            emit source->activated(0);
            QCOMPARE(steps.size(), size_t(2));
            const auto kept = img::readDynamicSettings(ops()[0].text);
            QVERIFY(kept && kept->sameSettings(*s->chosenMask()->dynamic) && kept->source == img::DynamicMask::Source::Own);
        } else if (part == QLatin1String("frame")) {
            auto* list = layers->findChild<QListWidget*>();
            QTRY_COMPARE(list->count(), 3);
            const auto row = [&](const QString& name) {
                for (int k = 0; k < list->count(); ++k)
                    if (list->item(k)->text() == name) return k;
                return -1;
            };
            QVERIFY(layers->dropLayers(row(QString::fromStdString(d.layer(1).name)), list->visualItemRect(list->item(row(QStringLiteral("Cadre")))).center(), false));
            QCOMPARE(ops().size(), size_t(2));
            QVERIFY(ops()[0].kind == Kind::SelectLayer && ops()[1].kind == Kind::FillFrame && ops()[1].text == "Cadre");
        } else if (part == QLatin1String("maskDrop")) {
            QVERIFY(layers->dropMask(1, 2, false, true)); // le calque actif : sans nom
            QVERIFY(layers->dropMask(1, 2, true, false));
            QVERIFY(layers->dropMask(2, 1, true, true)); // d'un autre calque, par son nom
            QCOMPARE(ops().size(), size_t(3));
            QCOMPARE(QString::fromStdString(img::atn::parted(ops()[2].text).first), QStringLiteral("Autre"));
            QVERIFY(ops()[0].kind == Kind::MoveMask && ops()[0].v[0] == 2 && ops()[1].v[0] == 1);
            QCOMPARE(QString::fromStdString(img::atn::parted(ops()[0].text).first), QString());
            QCOMPARE(QString::fromStdString(img::atn::parted(ops()[0].text).second), QStringLiteral("Autre"));
        } else if (part == QLatin1String("propertyLink")) {
            auto* list = layers->findChild<QListWidget*>();
            QTRY_COMPARE(list->count(), 3);
            const auto pick = [&](int row, Qt::KeyboardModifiers mods) {
                list->scrollToItem(list->item(row));
                const QRect r = list->visualItemRect(list->item(row));
                QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, QPoint(r.right() - 40, r.center().y()));
                QCoreApplication::processEvents();
            };
            pick(1, Qt::NoModifier);
            pick(0, Qt::ControlModifier);
            QTest::keyRelease(&w, Qt::Key_Control);
            QCOMPARE(d.selectedLayers(), (std::vector<int>{1, 2}));
            const auto choose = [&](std::vector<std::pair<const char*, bool>> boxes) {
                modal([boxes](QDialog* dlg) {
                    for (const auto& [name, on] : boxes) dlg->findChild<QCheckBox*>(QLatin1String("propertyLink.") + QLatin1String(name))->setChecked(on);
                });
                run("layer.linkByProperty");
            };
            choose({{"pixels", false}, {"blend", false}, {"style", false}, {"masks", false}, {"transform", true}, {"opacity", true}});
            QCOMPARE(int(d.layer(1).shared.parts), int(img::ShareTransform | img::ShareOpacity));
            s->setActiveLayer(1); // seul choisi : l'autre reçoit la valeur
            recorder::add(recorder::layer(d, 1));
            const int state = s->history().index();
            for (QSpinBox* spin : layers->findChildren<QSpinBox*>())
                if (spin->objectName() != QLatin1String("fill")) {
                    spin->setValue(50);
                    break;
                }
            QTRY_COMPARE(s->history().index(), state + 1);
            QCOMPARE(int(d.layer(2).opacity), int(d.layer(1).opacity));
            const int x = d.layer(2).x;
            w.setTool(Tool::Move);
            drag(at(80, 70), at(100, 60)); // le calque actif et l'autre
            QVERIFY(d.layer(1).x > 0);
            QCOMPARE(d.layer(2).x, x + d.layer(1).x);
            choose({{"transform", false}, {"blend", true}}); // une propriété de moins, une de plus
            QCOMPARE(int(d.layer(2).shared.parts), int(img::ShareBlend | img::ShareOpacity));
            std::vector<img::atn::Op> links;
            for (const auto& op : ops())
                if (op.kind == Kind::PropertyLink) links.push_back(op);
            QCOMPARE(links.size(), size_t(2));
            QCOMPARE(int(links[0].v[0]), int(img::ShareTransform | img::ShareOpacity));
            QCOMPARE(int(links[1].v[0]), int(img::ShareBlend | img::ShareOpacity));
            for (const auto& step : steps)
                if (!step.details.empty() && img::atn::ops(step.values).front().kind == Kind::PropertyLink) {
                    QCOMPARE(QString::fromStdString(step.label), QStringLiteral("Lier par propriété"));
                    QVERIFY(QString::fromStdString(step.details.front()).startsWith(step.values == steps.back().values ? QStringLiteral("Opacité et fond, Mode") : QStringLiteral("Transformation")));
                }
        } else {
            QSettings().remove(QStringLiteral("fillScript"));
            QVERIFY(!PatternLibrary::instance().groups().empty());
            w.tools().pattern = PatternLibrary::instance().groups().front().items.front();
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* contents = dlg->findChildren<QComboBox*>().first();
                contents->setCurrentIndex(contents->findText(QStringLiteral("Motif")));
                dlg->findChild<QCheckBox*>(QStringLiteral("fillScripted"))->setChecked(true);
                dlg->findChild<QComboBox*>(QStringLiteral("fillScript"))->setCurrentIndex(0);
                modal([](QDialog* next) { next->findChild<QDoubleSpinBox*>(QStringLiteral("spacing"))->setValue(6); });
                dlg->accept();
            });
            run("edit.fill");
            QCOMPARE(steps.size(), size_t(1));
            QCOMPARE(QString::fromStdString(steps[0].command), QStringLiteral("edit.fill"));
            QCOMPARE(ops().size(), size_t(1));
            const auto fill = img::atn::scriptFill(ops()[0]);
            QVERIFY(fill && fill->script == img::PatternScript::BrickFill && fill->values.at("spacing") == 6);
            QSettings().remove(QStringLiteral("fillScript")); // l'étape ne lit pas les valeurs retenues
            w.tools().pattern = {};
        }
        const std::vector<img::ActionStep> recorded = steps;
        panel->stop();
        const QImage image = s->render();
        QVERIFY(!recorded.empty() && recorded.front().label != "Étape");

        // Un .atn les garde, valeur pour valeur
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("gestes.atn"));
        img::atn::Report report;
        QVERIFY(panel->saveActions(file, 0, &report));
        QVERIFY(panel->loadActions(file, true, &report));
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), recorded.size());
        for (size_t k = 0; k < recorded.size(); ++k) QCOMPARE(panel->sets()[0].actions[0].steps[k].values, recorded[k].values);

        panel->askContinue = [](const QString& why) {
            qWarning("%s", qPrintable(why));
            return false;
        };
        CanvasWidget* other = fresh();
        QTRY_VERIFY(other->width() > 100);
        img::Document& e = other->session()->doc();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(other->session()->render(), image);
        QCOMPARE(e.layerCount(), d.layerCount());
        QVERIFY(e.layer(1).advanced == d.layer(1).advanced);
        QCOMPARE(e.paths.size(), d.paths.size());
        for (size_t k = 0; k < d.paths.size(); ++k) QVERIFY(e.paths[k].path == d.paths[k].path && e.paths[k].name == d.paths[k].name);
        QVERIFY(e.activeLayer()->fill == nullptr || img::encodeFill(*e.activeLayer()->fill) == img::encodeFill(*d.activeLayer()->fill));
        QCOMPARE(other->session()->symmetry().has_value(), s->symmetry().has_value());
        if (s->symmetry()) QVERIFY(std::abs(other->session()->symmetry()->cx - s->symmetry()->cx) < 1e-6 && other->session()->symmetry()->axes == s->symmetry()->axes);
        QCOMPARE(e.hasSelection(), d.hasSelection());
        if (d.hasSelection())
            for (int y = 0; y < 150; ++y)
                for (int x = 0; x < 200; ++x)
                    if (e.selection().at(x, y) != d.selection().at(x, y)) QFAIL("La sélection rejouée diffère");
        if (part == QLatin1String("masks")) {
            const img::LayerMask &a = *d.activeLayer()->mask, &b = *e.activeLayer()->mask;
            QCOMPARE(b.count(), 3);
            QCOMPARE(e.chosenMaskIndex(), d.chosenMaskIndex());
            for (int k = 0; k < 3; ++k) QVERIFY(a.at(k).op == b.at(k).op && a.at(k).inverted == b.at(k).inverted && a.at(k).name == b.at(k).name && a.at(k).enabled == b.at(k).enabled && a.at(k).linked == b.at(k).linked);
        }
        if (part == QLatin1String("dynamicMask")) QVERIFY(e.activeLayer()->mask->dynamic && e.activeLayer()->mask->dynamic->sameSettings(*d.activeLayer()->mask->dynamic));
        if (part == QLatin1String("maskDrop")) QVERIFY(e.layer(1).mask && e.layer(1).vmask && e.layer(2).mask && e.layer(2).vmask);
        if (part == QLatin1String("frame")) QVERIFY(img::frameContent(e, e.active()) >= 0);
        if (part == QLatin1String("propertyLink")) QVERIFY(e.layer(1).shared.parts == d.layer(1).shared.parts && e.layer(1).shared == e.layer(2).shared && e.layer(2).x == d.layer(2).x);
        if (part == QLatin1String("airbrush")) QCOMPARE(int(e.layer(1).pixels.pixel(30, 30).a), held);
        if (part == QLatin1String("artHistory")) QVERIFY(held > 0);
        if (part == QLatin1String("script")) {
            // Marquée, l'étape rouvre les deux boîtes avec ses réglages
            auto sets = panel->sets();
            sets[0].actions[0].steps[0].dialog = true;
            panel->setSets(sets);
            double spacing = 0;
            bool scripted = false;
            QTimer watch;
            connect(&watch, &QTimer::timeout, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                if (auto* on = dlg->findChild<QCheckBox*>(QStringLiteral("fillScripted"))) scripted = on->isChecked();
                if (auto* field = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("spacing"))) spacing = field->value();
                dlg->accept();
            });
            watch.start(20);
            QVERIFY(panel->playAction(0, 0));
            QVERIFY(scripted);
            QCOMPARE(spacing, 6.0);
            QSettings().remove(QStringLiteral("fillScript"));
        }
        for (CanvasWidget* c : {canvas, other}) c->session()->setUnsaved(false);
        panel->askContinue = nullptr;
        panel->setSets(ActionsPanel::defaultSets());
    }

    // « Insérer des tracés » : la forme du tracé choisi entre dans l'action, et devient le tracé de travail à la lecture
    void insertPathStep()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(100, 80, true);
        Session* s = canvas->session();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Tracés"}}}});
        panel->select({0, 0, -1});
        const auto row = [&](bool& enabled, bool run) {
            QMenu menu;
            panel->fillMenu(menu);
            for (QAction* one : menu.actions())
                if (one->text() == QStringLiteral("Insérer des tracés")) {
                    enabled = one->isEnabled();
                    if (run) one->trigger();
                    return;
                }
        };
        bool enabled = true;
        row(enabled, true);
        QVERIFY(!enabled && panel->sets()[0].actions[0].steps.empty()); // aucun tracé choisi
        s->selectMask(img::Mask::rect(100, 80, {10, 12, 40, 30}), QStringLiteral("Sélection"));
        QVERIFY(s->workPathFromSelection(0.5));
        const img::Path shape = *s->pathAt(s->activePath());
        row(enabled, true);
        QVERIFY(enabled);
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("trace.atn"));
        img::atn::Report report;
        QVERIFY(panel->saveActions(file, 0, &report) && report.own.empty());
        QVERIFY(panel->loadActions(file, true, &report));
        Session* other = w.newDocument(100, 80, true)->session();
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(other->paths().size(), size_t(1));
        QVERIFY(other->paths()[0].work);
        const img::Path& got = other->paths()[0].path;
        QCOMPARE(got.subpaths.size(), shape.subpaths.size());
        const img::Rect a = img::pathMask(shape, 100, 80).bounds(), b = img::pathMask(got, 100, 80).bounds();
        QVERIFY(a == b);
        for (Session* one : {s, other}) one->setUnsaved(false);
    }

    // Une copie enregistrée par une action (PhotoCraft #17197, #21262) : dans un dossier, sous le nom du document et aplatie ;
    // elle ne remplace le fichier du document qu'avec son accord, et le document reste à enregistrer
    void copySteps()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir, other;
        const QString own = dir.filePath(QStringLiteral("image.tif"));
        Session* s = w.newDocument(60, 40, true)->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->addLayer();
        QVERIFY(w.writeFile(w.currentCanvas(), own, false));
        QCOMPARE(s->path(), own);
        s->doc().layer(1).pixels.fillRect({0, 0, 60, 40}, {30, 60, 210, 255});
        s->commit(QStringLiteral("Remplir"));
        auto* panel = w.findChild<ActionsPanel*>();
        using Op = img::atn::Op;
        const auto play = [&](Op op) {
            op.kind = Op::Kind::Save;
            img::ActionStep step{std::string(img::kActionPhotoshopStep)};
            step.values = {img::atn::value(op)};
            panel->askContinue = [](const QString&) { return false; };
            return panel->playSteps({step});
        };
        const auto bytes = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto folder = [](const QTemporaryDir& where, const char* format) { return img::atn::joined(where.path().toStdString(), format); };
        const QByteArray before = bytes(own);
        // Un autre dossier : le nom du document, l'image aplatie
        QVERIFY(play({.v = {1, 1, -1}, .text = folder(other, "tif")}));
        const int tab = w.documentArea()->tabs()->currentIndex();
        QVERIFY(w.openFile(other.filePath(QStringLiteral("image.tif"))));
        const img::Document flat = w.currentSession()->doc();
        w.documentArea()->tabs()->setCurrentIndex(tab);
        QCOMPARE(w.currentSession(), s);
        QCOMPARE(flat.layerCount(), 1);
        QVERIFY(flat.layer(0).pixelAt(5, 5).b > 200);
        QVERIFY(s->isModified() && s->path() == own);
        // PDF et GIF (actions de Photoshop) : le fichier s'écrit, le document garde le sien
        QVERIFY(play({.v = {1, 1, -1}, .text = folder(other, "pdf")}));
        QVERIFY(bytes(other.filePath(QStringLiteral("image.pdf"))).startsWith("%PDF"));
        QVERIFY(play({.v = {0, 0, -1}, .text = img::atn::joined(other.filePath(QStringLiteral("a.gif")).toStdString(), "gif")}));
        QVERIFY(bytes(other.filePath(QStringLiteral("a.gif"))).startsWith("GIF8"));
        QVERIFY(s->isModified() && s->path() == own);
        // Le dossier du document : refusé, puis avec l'accord
        QVERIFY(!play({.v = {1, 1, -1}, .text = folder(dir, "tif")}));
        QCOMPARE(bytes(own), before);
        QVERIFY(!play({.v = {1, 0, -1}, .text = img::atn::joined(own.toStdString(), "tif")}));
        QCOMPARE(bytes(own), before);
        QVERIFY(play({.v = {1, 0, -1, 1}, .text = img::atn::joined(own.toStdString(), "tif")}));
        QVERIFY(bytes(own) != before);
        QVERIFY(s->isModified() && s->path() == own);
        // Enregistrer une copie par-dessus, acceptée dans la boîte : l'étape garde l'accord
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Copie"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        QTimer watch;
        QString answer = own;
        connect(&watch, &QTimer::timeout, &w, [&] {
            QWidget* box = QApplication::activeModalWidget();
            if (auto* files = qobject_cast<QFileDialog*>(box)) {
                files->selectFile(answer);
                static_cast<QDialog*>(files)->done(QDialog::Accepted);
            } else if (auto* options = qobject_cast<QDialog*>(box)) options->accept();
        });
        const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
        watch.start(5);
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        answer = other.filePath(QStringLiteral("ailleurs.tif"));
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        watch.stop();
        panel->stop();
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(2));
        const auto first = img::atn::op(steps[0].values), second = img::atn::op(steps[1].values);
        QVERIFY(first && first->kind == Op::Kind::Save && first->v[0] == 1 && first->v[3] == 1);
        QVERIFY(second && second->v[0] == 1 && second->v[3] == 0);
        s->setUnsaved(false);
    }

    // Enregistrer une copie › Calques et Couches alpha (PhotoCraft #19865) : la boîte, ce que la copie garde, l'étape rejouée
    void copyWithoutLayersOrAlpha()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        Session* s = w.newDocument(40, 30, true)->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({0, 0, 20, 30}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        s->combineSelection(img::Mask::rect(40, 30, {2, 2, 10, 10}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->saveSelection(-1, QStringLiteral("Alpha 1"), img::Mask::Op::Replace));
        s->deselect();
        img::AlphaChannel spot;
        spot.name = "Encre";
        spot.spot = true;
        s->doc().channels.push_back(spot);
        s->commit(QStringLiteral("Ton direct"));
        QCOMPARE(s->doc().channels.size(), size_t(2));
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Copie"}}}});
        const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });
        QString answer;
        bool layers = true, alpha = true, cancel = false;
        int asked = 0;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            QWidget* box = QApplication::activeModalWidget();
            if (auto* files = qobject_cast<QFileDialog*>(box)) {
                files->selectFile(answer);
                files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(answer);
                static_cast<QDialog*>(files)->done(QDialog::Accepted);
            } else if (auto* options = qobject_cast<QDialog*>(box)) {
                if (auto* channels = options->findChild<QCheckBox*>(QStringLiteral("copyAlpha"))) {
                    ++asked;
                    QVERIFY(channels->isEnabled() && channels->isChecked());
                    channels->setChecked(alpha);
                    if (auto* b = options->findChild<QCheckBox*>(QStringLiteral("copyLayers"))) b->setChecked(layers);
                    if (cancel) return options->reject();
                }
                options->accept();
            }
        });
        watch.start(5);
        const auto copy = [&](const char* name, bool keepLayers, bool keepAlpha) {
            answer = dir.filePath(QString::fromLatin1(name)), layers = keepLayers, alpha = keepAlpha;
            w.command(QStringLiteral("file.saveACopy"))->trigger();
            return answer;
        };
        const auto read = [&](const QString& path) {
            const int tab = w.documentArea()->tabs()->currentIndex();
            img::Document d(1, 1);
            if (w.openFile(path)) {
                d = w.currentSession()->doc();
                w.currentSession()->setUnsaved(false);
            }
            w.documentArea()->tabs()->setCurrentIndex(tab);
            return d;
        };
        const auto names = [](const img::Document& d) {
            QStringList out;
            for (const auto& c : d.channels) out << QString::fromStdString(c.name);
            return out;
        };
        const QStringList both{QStringLiteral("Alpha 1"), QStringLiteral("Encre")}, ink{QStringLiteral("Encre")};
        img::Document d = read(copy("tout.psd", true, true));
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(names(d), both);
        d = read(copy("alpha.psd", true, false));
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(names(d), ink);
        panel->select({0, 0, -1});
        panel->startRecording();
        const QString flat = copy("plat.psd", false, false);
        panel->stop();
        d = read(flat);
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(names(d), ink);
        QCOMPARE(int(d.layer(0).pixelAt(5, 5).r), 200);
        // Le TIFF ne nomme pas ses couches : leur nombre suffit
        QCOMPARE(read(copy("tout.tif", true, true)).channels.size(), size_t(2));
        d = read(copy("calques.tif", true, false));
        QCOMPARE(d.layerCount(), 2);
        QCOMPARE(d.channels.size(), size_t(1));
        QCOMPARE(asked, 5);
        // Annuler n'écrit rien ; un PNG ne demande rien
        cancel = true;
        QVERIFY(!QFile::exists(copy("rien.psd", true, true)));
        QCOMPARE(asked, 6);
        QVERIFY(QFile::exists(copy("image.png", true, true)));
        QCOMPARE(asked, 6);
        // Le document ouvert garde tout ; l'étape rejouée laisse les mêmes choses, sans demander
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(names(s->doc()), both);
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(1));
        const auto op = img::atn::op(steps[0].values);
        QVERIFY(op && op->v[4] == 3);
        QVERIFY(QFile::remove(flat));
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(asked, 6);
        d = read(flat);
        QCOMPARE(d.layerCount(), 1);
        QCOMPARE(names(d), ink);
        // Sans arrière-plan, la copie aplatie garde sa transparence
        img::Document clear = s->doc();
        clear.layer(0).visible = false;
        clear.flatten("Fond", true);
        QVERIFY(clear.layerCount() == 1 && !clear.layer(0).background);
        QCOMPARE(int(clear.layer(0).pixelAt(30, 5).a), 0);
        watch.stop();
        s->setUnsaved(false);
    }

    // Fichier › Enregistrer demande avant de remplacer un fichier qu'une autre application a modifié (PhotoCraft #6596)
    void saveAsksWhenChangedOnDisk()
    {
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("image.psd"));
        CanvasWidget* canvas = w.newDocument(20, 20, true);
        Session* s = canvas->session();
        QVERIFY(w.writeFile(canvas, path));
        const auto edit = [&] {
            s->doc().layer(0).pixels.fillRect({0, 0, 5, 5}, {uint8_t(s->history().index() * 20), 9, 9, 255});
            s->notifyPixels(QRect(0, 0, 5, 5));
            s->commit(QStringLiteral("Remplir"));
        };
        const auto bytes = [&] {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QByteArray foreign("autre application");
        const auto intrude = [&] {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(foreign) == foreign.size();
        };
        int asked = 0;
        bool replace = false;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            ++asked;
            QCOMPARE(box->objectName(), QStringLiteral("changedOnDisk"));
            QVERIFY(box->text().contains(QStringLiteral("image.psd")));
            for (auto* b : box->buttons())
                if ((b->text() == QStringLiteral("Remplacer")) == replace) return b->click();
        });
        watch.start(5);
        // Personne n'y a touché : rien à demander, même après ses propres enregistrements ou une copie posée dessus
        for (int i = 0; i < 2; ++i) {
            edit();
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(!s->isModified());
        }
        edit();
        QVERIFY(w.writeFile(canvas, path, true));
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY(!s->isModified());
        QCOMPARE(asked, 0);
        // Modifié ailleurs : Annuler laisse le fichier et le document tels quels
        edit();
        QVERIFY(intrude());
        w.command(QStringLiteral("file.save"))->trigger();
        QCOMPARE(asked, 1);
        QCOMPARE(bytes(), foreign);
        QVERIFY(s->isModified());
        // Remplacer l'écrit, et la question ne revient pas
        replace = true;
        w.command(QStringLiteral("file.save"))->trigger();
        QCOMPARE(asked, 2);
        QVERIFY(!s->isModified() && bytes().startsWith("8BPS"));
        edit();
        w.command(QStringLiteral("file.save"))->trigger();
        QCOMPARE(asked, 2);
        // Rien à enregistrer : grisé ; le fichier modifié ou supprimé ailleurs, ou un changement, le rend (PhotoCraft #29977, #26071)
        {
            QAction* save = w.command(QStringLiteral("file.save"));
            const auto refresh = [&] {
                QEvent e(QEvent::ActivationChange);
                QApplication::sendEvent(&w, &e);
            };
            QVERIFY(!save->isEnabled());
            QVERIFY(intrude());
            refresh();
            QVERIFY(save->isEnabled());
            QVERIFY(QFile::remove(path));
            refresh();
            QVERIFY(save->isEnabled());
            save->trigger();
            QVERIFY(QFile::exists(path) && !save->isEnabled());
            edit();
            QVERIFY(save->isEnabled());
            s->undo();
            save->trigger();
            const QDateTime old = QDateTime::currentDateTime().addDays(-2);
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(old, QFileDevice::FileModificationTime));
            f.close();
            s->markSaved(path);
            QVERIFY(!save->isEnabled());
            QVERIFY(w.findChild<ActionsPanel*>()->playSteps({img::ActionStep{"file.save"}})); // une étape enregistre quand même
            QVERIFY(QFileInfo(path).lastModified() > old.addDays(1));
            QCOMPARE(asked, 2);
            const int tab = w.documentArea()->tabs()->currentIndex();
            CanvasWidget* fresh = w.newDocument(20, 20, true);
            QVERIFY(!save->isEnabled());
            fresh->session()->addLayer();
            QVERIFY(save->isEnabled());
            fresh->session()->setUnsaved(false);
            w.documentArea()->tabs()->setCurrentIndex(tab);
        }
        // Une action ne demande pas ; un fichier disparu est simplement écrit de nouveau
        auto* panel = w.findChild<ActionsPanel*>();
        edit();
        QVERIFY(intrude());
        QVERIFY(panel->playSteps({img::ActionStep{"file.save"}}));
        QCOMPARE(asked, 2);
        QVERIFY(bytes().startsWith("8BPS"));
        edit();
        QVERIFY(QFile::remove(path));
        w.command(QStringLiteral("file.save"))->trigger();
        QCOMPARE(asked, 2);
        QVERIFY(!s->isModified() && QFile::exists(path));
        watch.stop();
    }

    // Préférences › Général › Mettre à jour automatiquement les documents ouverts (PhotoCraft #21594, #25927)
    void reloadsChangedFiles()
    {
        const Preferences before = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(before); });
        Preferences prefs = before;
        QTemporaryDir dir;
        const auto put = [&](const QString& path, QColor color) { // un fichier d'un coup : jamais vu à moitié écrit
            QImage img(20, 20, QImage::Format_RGB32);
            img.fill(color);
            QByteArray bytes;
            QBuffer buffer(&bytes);
            if (!buffer.open(QIODevice::WriteOnly) || !img.save(&buffer, "PNG")) return false;
            QSaveFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size() && f.commit();
        };
        const auto red = [](Session* s) { return int(s->doc().layer(0).pixels.pixel(10, 10).r); };
        const QString one = dir.filePath(QStringLiteral("un.png")), two = dir.filePath(QStringLiteral("deux.png"));
        QVERIFY(put(one, QColor(10, 0, 0)) && put(two, QColor(20, 0, 0)));

        // Coupée : rien n'est regardé
        prefs.autoUpdateDocuments = false;
        prefs.save();
        {
            MainWindow off;
            off.show();
            QVERIFY(off.openFile(one));
            if (auto* watch = off.findChild<DiskWatch*>()) watch->setInterval(20);
            QTest::qWait(100);
            QVERIFY(put(one, QColor(30, 0, 0)));
            QTest::qWait(300);
            QCOMPARE(red(off.currentSession()), 10);
            QVERIFY(put(one, QColor(10, 0, 0)));
        }

        prefs.autoUpdateDocuments = true;
        prefs.save();
        MainWindow w;
        w.show();
        auto* watch = w.findChild<DiskWatch*>();
        QVERIFY(watch);
        watch->setInterval(20);
        QVERIFY(w.openFile(two));
        const QPointer<Session> back = w.currentSession();
        QVERIFY(w.openFile(one));
        const QPointer<Session> front = w.currentSession();
        QVERIFY(front && back && front != back);
        const auto states = [](Session* s) { return s->history().index(); };
        QTest::qWait(300);
        const int settled = int(states(front));
        // Une nouvelle date pour les mêmes octets ne relit rien
        {
            QFile f(one);
            QVERIFY(f.open(QIODevice::ReadWrite) && f.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
        }
        QTest::qWait(300);
        QCOMPARE(int(states(front)), settled);
        // Un document sans modification est relu, devant comme à l'arrière-plan
        QVERIFY(put(one, QColor(40, 0, 0)));
        QTRY_COMPARE(red(front), 40);
        QVERIFY(!front->isModified());
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("un.png")));
        // Son étape ne se confond pas avec Version précédente (PhotoCraft #29390)
        QCOMPARE(QString::fromStdString(front->history().label(front->history().index())), QStringLiteral("Mise à jour à partir du fichier"));
        QVERIFY(put(two, QColor(50, 0, 0)));
        QTRY_COMPARE(red(back), 50);
        QVERIFY(!back->isModified());
        QCOMPARE(w.currentSession(), front.data());

        // Modifié : une question par version
        int asked = 0;
        bool yes = false;
        QTimer answer;
        connect(&answer, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            ++asked;
            QCOMPARE(box->objectName(), QStringLiteral("reloadChanged"));
            QVERIFY(box->text().contains(QStringLiteral("un.png")));
            for (auto* b : box->buttons())
                if ((b->text() == QStringLiteral("Recharger")) == yes) return b->click();
        });
        answer.start(5);
        const auto edit = [&](uint8_t r) {
            front->doc().layer(0).pixels.fillRect({0, 0, 20, 20}, {r, 9, 9, 255});
            front->notifyPixels(QRect(0, 0, 20, 20));
            front->commit(QStringLiteral("Remplir"));
        };
        // Son propre enregistrement ne compte pas
        edit(60);
        w.command(QStringLiteral("file.save"))->trigger();
        QVERIFY(!front->isModified());
        const int saved = int(states(front));
        QTest::qWait(300);
        QCOMPARE(int(states(front)), saved);
        QCOMPARE(asked, 0);
        edit(70);
        QVERIFY(put(one, QColor(80, 0, 0)));
        QTRY_COMPARE(asked, 1);
        QTest::qWait(300);
        QCOMPARE(asked, 1); // Annuler : la même version ne redemande pas
        QCOMPARE(red(front), 70);
        QVERIFY(front->isModified());
        yes = true;
        QVERIFY(put(one, QColor(90, 0, 0)));
        QTRY_COMPARE(red(front), 90);
        QCOMPARE(asked, 2);
        QVERIFY(!front->isModified());

        // Illisible : un message, puis la version suivante est relue
        {
            QSaveFile f(one);
            QVERIFY(f.open(QIODevice::WriteOnly) && f.write("pas une image") > 0 && f.commit());
        }
        QTRY_VERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("ne peut pas être lu")));
        QCOMPARE(red(front), 90);
        QVERIFY(put(one, QColor(100, 0, 0)));
        QTRY_COMPARE(red(front), 100);
        QCOMPARE(asked, 2);
    }

    // Enregistrer sous, Enregistrer une copie et Exporter sous : l'étape garde le format, ses réglages et l'emplacement
    void saveSteps()
    {
        QSettings().remove(QStringLiteral("saveOptions")); // les réponses gardées d'un essai précédent changent les étapes
        MainWindow w;
        w.show();
        QTemporaryDir dir;
        const auto in = [&](const char* name) { return dir.filePath(QString::fromUtf8(name)); };
        const auto fresh = [&](QColor color) {
            Session* s = w.newDocument(60, 40, true)->session();
            s->doc().layer(0).pixels.fillRect({0, 0, 60, 40}, {uint8_t(color.red()), uint8_t(color.green()), uint8_t(color.blue()), 255});
            s->notifyPixels(QRect(0, 0, 60, 40));
            s->commit(QStringLiteral("Remplir"));
            return s;
        };
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Enregistrer"}}}});
        const auto& steps = panel->sets()[0].actions[0].steps;
        QStringList asked; // boîtes ouvertes
        QString answer;
        QTimer watch;
        watch.setInterval(5);
        connect(&watch, &QTimer::timeout, &w, [&] {
            QWidget* box = QApplication::activeModalWidget();
            if (auto* files = qobject_cast<QFileDialog*>(box)) {
                asked << QStringLiteral("fichier");
                if (answer.isEmpty()) return files->reject();
                files->selectFile(answer);
                files->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"))->setText(answer); // selectFile garde le nom proposé si le champ a le focus
                files->setLabelText(QFileDialog::Accept, QStringLiteral("OK"));
                static_cast<QDialog*>(files)->done(QDialog::Accepted);
            } else if (auto* exporter = qobject_cast<ExportAsDialog*>(box)) {
                if (asked.contains(QStringLiteral("export"))) return;
                asked << QStringLiteral("export");
                auto* format = exporter->findChild<QComboBox*>(QStringLiteral("exportFormat"));
                format->setCurrentIndex(format->findData(QStringLiteral("png")));
                exporter->findChild<QDoubleSpinBox*>(QStringLiteral("exportScale"))->setValue(50);
                for (auto* b : exporter->findChildren<QPushButton*>())
                    if (b->text() == QStringLiteral("Exporter")) QTimer::singleShot(0, b, &QPushButton::click); // hors de ce minuteur, que la boîte suivante attend
            } else if (auto* options = qobject_cast<QDialog*>(box)) {
                asked << QStringLiteral("options");
                options->accept();
            }
        });
        const bool native = QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] { QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, native); });

        Session* first = fresh(QColor(200, 40, 30));
        panel->select({0, 0, -1});
        panel->startRecording();
        watch.start();
        // Annulée : aucune étape
        w.command(QStringLiteral("file.saveAs"))->trigger();
        QCOMPARE(steps.size(), size_t(0));
        // Sous le nom du document : le dossier et le format seulement
        const QString title = first->title();
        answer = dir.filePath(title + QStringLiteral(".jpg"));
        w.command(QStringLiteral("file.saveAs"))->trigger();
        QVERIFY(QFileInfo::exists(answer));
        QCOMPARE(steps.size(), size_t(1));
        const auto saved = img::atn::op(steps[0].values);
        QVERIFY(saved && saved->kind == img::atn::Op::Kind::Save && saved->v[1] == 1 && saved->v[2] >= 0);
        QCOMPARE(QString::fromStdString(img::atn::parted(saved->text).first), QFileInfo(dir.path()).absoluteFilePath());
        answer = in("copie.png");
        w.command(QStringLiteral("file.saveACopy"))->trigger();
        QCOMPARE(steps.size(), size_t(2));
        answer = in("vignette.png");
        w.command(QStringLiteral("file.export.exportAs"))->trigger();
        QCOMPARE(steps.size(), size_t(3));
        QCOMPARE(QImage(answer).size(), QSize(30, 20));
        panel->stop();
        watch.stop();

        // Un .atn les garde ; les deux premières sont des étapes de Photoshop
        img::atn::Report report;
        const std::vector<img::ActionStep> recorded = steps;
        QVERIFY(panel->saveActions(in("actions.atn"), 0, &report));
        QCOMPARE(report.own.size(), size_t(1));
        QVERIFY(panel->loadActions(in("actions.atn"), true, &report));
        for (size_t k = 0; k < recorded.size(); ++k) QCOMPARE(panel->sets()[0].actions[0].steps[k].values, recorded[k].values);

        // Rejouées sur un autre document : aucune question, et chacun son nom
        for (const char* name : {"copie.png", "vignette.png"}) QVERIFY(QFile::remove(in(name)));
        Session* second = fresh(QColor(30, 60, 210));
        const QString other = second->title();
        QVERIFY(other != title);
        asked.clear();
        answer.clear();
        watch.start();
        QVERIFY(panel->playAction(0, 0));
        watch.stop();
        QVERIFY2(!asked.contains(QStringLiteral("fichier")) && !asked.contains(QStringLiteral("options")), qPrintable(asked.join(QLatin1Char(' '))));
        QVERIFY(QFileInfo::exists(dir.filePath(other + QStringLiteral(".jpg"))));
        const auto blue = [&](const QString& path) {
            const QColor c = QImage(path).pixelColor(5, 5);
            return c.blue() > 180 && c.red() < 60;
        };
        QVERIFY(blue(dir.filePath(other + QStringLiteral(".jpg"))) && blue(in("copie.png")) && blue(in("vignette.png")));
        QVERIFY(!blue(dir.filePath(title + QStringLiteral(".jpg"))));
        QCOMPARE(QImage(in("vignette.png")).size(), QSize(30, 20));

        // Traitement par lots : la priorité sur « Enregistrer sous » saute ces étapes, sans elle, elles écrivent leurs fichiers
        {
            QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("lot")));
            QImage source(8, 8, QImage::Format_RGB32);
            source.fill(Qt::red);
            QVERIFY(source.save(in("lot/c.png")));
            panel->sets()[0].actions[0].steps.resize(2);
            BatchSettings st;
            st.set = 0;
            st.action = 0;
            st.inputDir = in("lot");
            st.destination = BatchSettings::Destination::Folder;
            for (const bool priority : {true, false}) {
                QFile::remove(in("copie.png"));
                st.overrideSave = priority;
                st.outputDir = priority ? in("sortie1") : in("sortie2");
                QStringList errors;
                QCOMPARE(w.runBatch(st, &errors), 1);
                QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
                QCOMPARE(QDir(st.outputDir).entryList(QDir::Files).size(), 1);
                QCOMPARE(QFileInfo::exists(in("c.jpg")), !priority);
                QCOMPARE(QFileInfo::exists(in("copie.png")), !priority);
            }
        }

        // Les réponses des autres formats reviennent telles quelles
        imageio::WriteOptions tiff;
        tiff.tiff = img::TiffCompression::Lzw;
        tiff.tiffLayers = false;
        tiff.tiffTransparency = false;
        const QString kept = saveoptions::answers(tiff, false);
        imageio::WriteOptions back;
        QVERIFY(!kept.isEmpty() && saveoptions::setAnswers(back, kept));
        QVERIFY(back.tiff == tiff.tiff && !back.tiffLayers && back.tiffTransparency == std::optional(false));
        QVERIFY(saveoptions::answers({}, false).isEmpty() && !saveoptions::setAnswers(back, QStringLiteral("e30=")));
        for (Session* s : {first, second}) s->setUnsaved(false);
        QSettings().remove(QStringLiteral("exportAs"));
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Changer de mode dans une action : la réponse « Aplatir » est gardée, et rien n'est redemandé à la lecture
    void modeSteps()
    {
        MainWindow w;
        w.show();
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Mode"}}}});
        const auto fresh = [&] {
            Session* s = w.newDocument(40, 30, true)->session();
            s->addLayer();
            return s;
        };
        Session* first = fresh();
        panel->select({0, 0, -1});
        panel->startRecording();
        int boxes = 0;
        QTimer answer;
        connect(&answer, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            ++boxes;
            for (QAbstractButton* b : box->buttons())
                if (b->text() == QStringLiteral("Aplatir") || b->text() == QStringLiteral("Supprimer")) return b->click();
        });
        answer.start(5);
        w.command(QStringLiteral("image.mode.grayscale"))->trigger();
        panel->stop();
        QVERIFY(boxes > 0);
        const auto& steps = panel->sets()[0].actions[0].steps;
        QVERIFY(steps.size() == 1 && steps[0].values == std::vector<std::string>{img::atn::kModeFlatten});
        QTemporaryDir dir;
        img::atn::Report report;
        QVERIFY(panel->saveActions(dir.filePath(QStringLiteral("mode.atn")), 0, &report) && report.own.empty());
        QVERIFY(panel->loadActions(dir.filePath(QStringLiteral("mode.atn")), true, &report));
        Session* second = fresh();
        boxes = 0;
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(boxes, 0);
        QCOMPARE(second->doc().layerCount(), 1);
        QVERIFY(second->doc().color.format.mode == img::ColorMode::Grayscale);
        for (Session* s : {first, second}) s->setUnsaved(false);
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Un réglage que le mode ne garde pas : la question en CMJN, Lab et 32 bits ; la réponse est dans l'étape (PhotoCraft #28453)
    void modeStepsKeepTheAdjustmentChoice_data()
    {
        QTest::addColumn<QString>("command");
        QTest::addColumn<bool>("flatten");
        QTest::newRow("cmyk") << QStringLiteral("image.mode.cmyk") << true;
        QTest::newRow("lab") << QStringLiteral("image.mode.lab") << false;
        QTest::newRow("bits32") << QStringLiteral("image.mode.bits32") << true;
        QTest::newRow("bits32 garder") << QStringLiteral("image.mode.bits32") << false;
    }
    void modeStepsKeepTheAdjustmentChoice()
    {
        QFETCH(QString, command);
        QFETCH(bool, flatten);
        MainWindow w;
        w.show();
        auto* panel = w.findChild<ActionsPanel*>();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Mode"}}}});
        const auto fresh = [&] {
            Session* s = w.newDocument(40, 30, true)->session();
            s->addLayer();
            for (const auto kind : {img::Adjustment::Kind::HueSaturation, img::Adjustment::Kind::Invert})
                s->newAdjustmentLayer({.kind = kind}, QStringLiteral("Réglage"), QStringLiteral("Réglage"));
            return s;
        };
        Session* first = fresh();
        panel->select({0, 0, -1});
        panel->startRecording();
        int boxes = 0;
        QTimer answer;
        connect(&answer, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            ++boxes;
            if (!flatten) return box->button(QMessageBox::Ok)->click();
            for (QAbstractButton* b : box->buttons())
                if (b->text() == QStringLiteral("Aplatir")) return b->click();
        });
        answer.start(5);
        w.command(command)->trigger();
        panel->stop();
        QCOMPARE(boxes, 1);
        QCOMPARE(first->doc().layerCount(), flatten ? 1 : 3);
        Session* second = fresh();
        boxes = 0;
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(boxes, 0);
        QCOMPARE(second->doc().layerCount(), first->doc().layerCount());
        QVERIFY(second->doc().color.format == first->doc().color.format);
        for (Session* s : {first, second}) s->setUnsaved(false);
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Actions Photoshop (.atn) : chargées, jouées, arrêtées à l'étape sans équivalent, réécrites
    void photoshopActions()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(40, 40, true);
        QTRY_VERIFY(canvas->width() > 30);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 40}, {200, 100, 50, 255});
        s->notifyPixels(QRect(0, 0, 40, 40));
        s->commit(QStringLiteral("Remplir"));
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->clearAll();

        const auto step = [](const char* command, std::vector<std::string> values = {}, bool dialog = false) {
            img::ActionStep x;
            x.command = command;
            x.values = std::move(values);
            x.hasDialog = dialog;
            return x;
        };
        img::Adjustment dark{.kind = img::Adjustment::Kind::BrightnessContrast};
        dark.brightness = -60;
        img::Adjustment two{.kind = img::Adjustment::Kind::Posterize};
        two.levels = 2;
        img::psd::Writer unknown; // évènement que personne ne connaît
        for (const int b : {0, 1, 0, 0}) unknown.u8(static_cast<uint8_t>(b));
        unknown.tag("TEXT");
        unknown.u32(7);
        unknown.tag("inconnu");
        unknown.u32(7);
        unknown.tag("Inconnu");
        unknown.i32(0);
        img::ActionStep kept = step(img::kActionPhotoshopStep);
        kept.photoshop = img::base64Encode(unknown.out);
        img::Action a;
        a.name = "Essai";
        a.steps = {step("image.adjustments.invert"),
                   step("image.adjustments.brightnessContrast", {img::smartAdjustmentValue(dark)}),
                   step("layer.newAdjustmentLayer.posterize", {img::smartAdjustmentValue(two)}),
                   step("layer.createClippingMask", {img::atn::kClippingOn}),
                   step("layer.createClippingMask", {img::atn::kClippingOn}), // déjà écrêté : il le reste
                   kept,
                   step("layer.flattenImage")};
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("essai.atn"));
        {
            img::atn::Report report;
            const auto bytes = img::atn::write({img::ActionSet{"Photoshop", {a}}}, report);
            QVERIFY(report.own.empty());
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
        }
        // Le compte rendu nomme l'étape gardée ; Fichier › Ouvrir reconnaît aussi ces fichiers
        QString message;
        QTimer::singleShot(0, &w, [&message] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                message = box->informativeText();
                box->accept();
            }
        });
        QVERIFY(w.openFile(path));
        QCOMPARE(message, QStringLiteral("Essai › Inconnu"));
        QCOMPARE(panel->sets().size(), size_t(1));
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), a.steps.size());
        QCOMPARE(steps[0].label, w.command(QStringLiteral("image.adjustments.invert"))->text().remove(QLatin1Char('&')).toStdString());

        QStringList asked;
        panel->askContinue = [&asked](const QString& m) {
            asked << m;
            return false;
        };
        QVERIFY(!panel->playAction(0, 0));
        QCOMPARE(asked.size(), 1);
        QVERIFY(asked[0].contains(QStringLiteral("Inconnu")));
        QCOMPARE(s->doc().layerCount(), 2);
        QVERIFY(s->doc().layer(1).adjustment && s->doc().layer(1).adjustment->levels == 2 && s->doc().layer(1).clipped);
        const img::Rgba8 dark0 = s->doc().layer(0).pixels.pixel(5, 5);
        QVERIFY(dark0.r < 55 && dark0.g < 155 && dark0.b < 205 && dark0.b > dark0.r); // négatif, puis assombri

        // Éteinte, l'étape gardée n'arrête plus rien
        panel->toggleEnabled({0, 0, 5});
        panel->askContinue = [&asked](const QString& m) {
            asked << m;
            return true;
        };
        QVERIFY(panel->playAction(0, 0, 5));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(s->doc().layerCount(), 1);
        const QString copy = dir.filePath(QStringLiteral("copie.atn"));
        QVERIFY(panel->saveFile(copy, 0));
        const auto before = panel->sets();
        QVERIFY(panel->loadActions(copy, true));
        QCOMPARE(panel->sets(), before);
        QFile bad(dir.filePath(QStringLiteral("coupe.atn")));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write(QByteArray("\0\0\0\x10\0\0\0\x09" "abcdef", 14));
        bad.close();
        QVERIFY(!panel->loadActions(bad.fileName(), true));
        QCOMPARE(panel->sets(), before);

        // Évènements sans commande de menu : calque, couleurs, sélection, remplissage
        using Op = img::atn::Op;
        const auto op = [&step](Op o) { return step(img::kActionPhotoshopStep, {img::atn::value(o)}); };
        QVERIFY(w.command(QStringLiteral("layer.new.layerViaCopy"))->isEnabled());
        asked.clear();
        QVERIFY(panel->playSteps({
            step("layer.new.layerViaCopy"),
            op({.kind = Op::Kind::SetLayer, .v = {50, double(img::BlendMode::Multiply)}, .text = "Haut"}),
            op({.kind = Op::Kind::Color, .v = {0, 0, 1, 0}}),
            op({.kind = Op::Kind::SelectLayer, .v = {Op::Below}}),
            op({.kind = Op::Kind::Select, .v = {0, 25, 25, 75, 75, 1}}),
            op({.kind = Op::Kind::Fill, .v = {'f', 100, double(img::BlendMode::Normal), 0}}),
            op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Haut"}),
            op({.kind = Op::Kind::ShowLayer, .v = {0}}),
        }));
        QVERIFY(asked.isEmpty());
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->doc().active(), 1);
        QCOMPARE(s->doc().layer(1).name, std::string("Haut"));
        QVERIFY(s->doc().layer(1).blend == img::BlendMode::Multiply && s->doc().layer(1).opacity == 127 && !s->doc().layer(1).visible);
        QCOMPARE(s->doc().layer(0).pixels.pixel(20, 20), (img::Rgba8{0, 255, 0, 255}));
        QVERIFY(s->doc().layer(0).pixels.pixel(5, 5) != (img::Rgba8{0, 255, 0, 255}));
        QVERIFY(panel->playSteps({op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Absent"})})); // signalée, puis Continuer
        QCOMPARE(asked.size(), 1);

        // Couches, transformation, contour, style, recadrage : le même résultat que la commande
        {
            CanvasWidget* c = w.newDocument(60, 60, false);
            Session* t = c->session();
            t->doc().layer(0).pixels.fillRect({10, 10, 20, 20}, {255, 0, 0, 255});
            t->notifyPixels(QRect(0, 0, 60, 60));
            t->commit(QStringLiteral("Remplir"));
            const auto at = [t](int k, int x, int y) { return t->doc().layer(k).pixelAt(x, y); };
            asked.clear();
            QVERIFY(panel->playSteps({
                op({.kind = Op::Kind::Select, .v = {0, 10, 10, 20, 20}}),
                op({.kind = Op::Kind::SaveSelection, .text = "Coin"}),
                step("select.deselect"),
                op({.kind = Op::Kind::Transform, .v = {100, 100, 0, 5, 3}}),
                op({.kind = Op::Kind::LoadChannel, .v = {Op::Replace, Op::Channel}, .text = "Coin"}),
                op({.kind = Op::Kind::Select, .v = {10.0 * Op::Add, 40, 40, 50, 50}}),
            }));
            QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
            QCOMPARE(t->doc().channels.size(), size_t(1));
            QCOMPARE(t->doc().channels[0].name, std::string("Coin"));
            QCOMPARE(at(0, 15, 13), (img::Rgba8{255, 0, 0, 255}));
            QCOMPARE(at(0, 14, 14).a, uint8_t(0));
            QCOMPARE(t->doc().selection().at(12, 12), uint8_t(255));
            QCOMPARE(t->doc().selection().at(45, 45), uint8_t(255));
            QCOMPARE(t->doc().selection().at(30, 30), uint8_t(0));

            // Moitié de la taille autour du coin haut gauche, puis un calque avec ses réglages
            img::atn::Op half{.kind = Op::Kind::Transform, .v = {50, 50, 0, 0, 0, 1.0 + Op::MethodShift * (1 + static_cast<int>(img::Resample::Nearest))}};
            QVERIFY(panel->playSteps({
                step("select.deselect"),
                op(half),
                step("layer.new.layer", {img::atn::value(Op{.kind = Op::Kind::NewLayer, .v = {double(img::BlendMode::Screen), 40}, .text = "Lumière"}), "l:Lumière"}),
                op({.kind = Op::Kind::Select, .v = {0, 30, 30, 40, 40}}),
                op({.kind = Op::Kind::Stroke, .v = {2, 0, 100, double(img::BlendMode::Normal), 0}, .text = "0;0;1"}),
                step("select.deselect"),
            }));
            QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
            QCOMPARE(at(0, 16, 14), (img::Rgba8{255, 0, 0, 255}));
            QCOMPARE(at(0, 24, 22), (img::Rgba8{255, 0, 0, 255}));
            QCOMPARE(at(0, 26, 24).a, uint8_t(0));
            QCOMPARE(t->doc().layerCount(), 2);
            QVERIFY(t->doc().layer(1).name == "Lumière" && t->doc().layer(1).blend == img::BlendMode::Screen);
            QCOMPARE(at(1, 31, 35), (img::Rgba8{0, 0, 255, 255}));
            QCOMPARE(at(1, 35, 35).a, uint8_t(0));

            // « Marbled Glass » : le rendu des nuages et les filtres visent le masque du nouveau calque de remplissage
            {
                using img::psd::Descriptor;
                using img::psd::Value;
                std::vector<Value> colors, opacities;
                for (const int at : {0, 4096}) {
                    Descriptor rgb("RGBC");
                    for (const char* key : {"Rd  ", "Grn ", "Bl  "}) rgb.with(key, Value::dbl(at / 4096.0 * 255));
                    colors.push_back(Value::obj(Descriptor("Clrt").with("Clr ", Value::obj(rgb)).with("Type", Value::enumeration("Clry", "UsrS")).with("Lctn", Value::integer(at)).with("Mdpn", Value::integer(50))));
                    opacities.push_back(Value::obj(Descriptor("TrnS").with("Opct", Value::unit("#Prc", 100)).with("Lctn", Value::integer(at)).with("Mdpn", Value::integer(50))));
                }
                Descriptor grad("Grdn"), content("gradientLayer");
                grad.with("GrdF", Value::enumeration("GrdF", "CstS")).with("Intr", Value::dbl(4096)).with("Clrs", Value::listOf(colors)).with("Trns", Value::listOf(opacities));
                content.with("Angl", Value::unit("#Ang", 90)).with("Type", Value::enumeration("GrdT", "Lnr ")).with("Grad", Value::obj(grad));
                img::psd::Writer packed;
                img::psd::writeDescriptor(packed, content);
                QVERIFY(panel->playSteps({
                    op({.kind = Op::Kind::NewFill, .v = {double(img::BlendMode::Normal), 100, 0, 0, 0, 1}, .text = img::atn::joined("Verre", img::base64Encode(packed.out))}),
                    step("filter.render.clouds"),
                    step("filter.blur.motionBlur", {"-", "s:70", "r:70", "s:12", "r:12"}, true),
                }));
                QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
                QVERIFY(t->editingMask());
                const img::Layer& glass = t->doc().layer(t->doc().active());
                QVERIFY(glass.name == "Verre" && glass.fill && glass.mask);
                std::set<int> levels;
                for (int k = 0; k < 60; ++k) levels.insert(glass.mask->value(k, 30));
                QVERIFY(levels.size() > 3);
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::DeleteLayer, .text = "Verre"}), op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Lumière"})}));
            }

            // Copie décalée, perspective, image fusionnée, opérations, dégradé, fusion conditionnelle, liens, sélection étendue
            {
                const int kept = t->doc().layerCount();
                QVERIFY(panel->playSteps({
                    step("layer.new.layer", {img::atn::value(Op{.kind = Op::Kind::NewLayer, .v = {double(img::BlendMode::Normal), 100}, .text = "Essai"}), "l:Essai"}),
                    op({.kind = Op::Kind::Color, .v = {0, 0, 1, 0}}),
                    op({.kind = Op::Kind::Select, .v = {0, 10, 10, 20, 20}}),
                    op({.kind = Op::Kind::Fill, .v = {'f', 100, double(img::BlendMode::Normal), 0}}),
                    op({.kind = Op::Kind::CopySelected, .v = {50, 0, Op::Percent}}),
                    step("select.deselect"),
                }));
                QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
                const int here = t->doc().active();
                QCOMPARE(at(here, 15, 15), (img::Rgba8{0, 255, 0, 255}));
                QCOMPARE(at(here, 45, 15), (img::Rgba8{0, 255, 0, 255}));
                QCOMPARE(at(here, 30, 15).a, uint8_t(0));
                // 1 % par point autour du centre du contenu (30, 15) : le bord gauche s'étire, le droit se tasse
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::Transform, .v = {100, 100, 0, 0, 0, 0}, .text = "1;0"})}));
                QVERIFY(asked.isEmpty());
                const QRect bent = toQRect(img::contentBounds(t->doc().layer(here)));
                QVERIFY2(bent.left() < 6 && bent.right() < 49 && bent.right() > 40, qPrintable(QStringLiteral("%1 %2").arg(bent.left()).arg(bent.right())));

                QVERIFY(panel->playSteps({op({.kind = Op::Kind::ApplyMerged})}));
                QCOMPARE(at(here, 20, 18), (img::Rgba8{255, 0, 0, 255})); // le rouge du calque du dessous
                QVERIFY(panel->playSteps({
                    op({.kind = Op::Kind::Calculation, .v = {double(img::BlendMode::Multiply), 0, 1, 0}, .text = img::atn::joined("m0", "m0")}),
                }));
                QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
                QCOMPARE(t->doc().channels.size(), size_t(2));
                QCOMPARE(t->doc().channels[1].plane.value(20, 18), uint8_t(255));
                QVERIFY(panel->playSteps({
                    op({.kind = Op::Kind::DeleteChannel, .text = t->doc().channels[1].name}),
                    op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Essai"}),
                    op({.kind = Op::Kind::DefaultColors}),
                    op({.kind = Op::Kind::Gradient, .v = {0, 0, 100, 0, Op::Percent, 0}}),
                    op({.kind = Op::Kind::BlendIf, .v = {0}, .text = "10;20;200;255;0;0;255;255"}),
                    op({.kind = Op::Kind::LinkLayers, .text = "Lumière"}),
                }));
                QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
                QVERIFY(at(here, 2, 30).r < 40 && at(here, 57, 30).r > 215 && at(here, 57, 30).a == 255);
                const auto& range = t->doc().layer(here).advanced.blendIf[0][0];
                QVERIFY(range.black[0] == 10 && range.black[1] == 20 && range.white[0] == 200 && range.white[1] == 255);
                QVERIFY(t->doc().layer(here).link != 0);
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::SelectLayer, .v = {Op::Named, 1}, .text = "Lumière"})}));
                QCOMPARE(t->doc().selectedLayers().size(), size_t(2));

                // Cisaillement : les points de l'étape remplissent la courbe de la boîte, et l'image glisse d'un quart de hauteur
                QVERIFY(panel->playSteps({
                    op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Essai"}),
                    step("filter.distort.shear", {"-", "l:n;0;0.5;1;0.5", "b:1", "b:0"}, true),
                }));
                QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
                QVERIFY2(at(here, 5, 30).r > 150 && at(here, 18, 30).r < 60, qPrintable(QStringLiteral("%1 %2").arg(at(here, 5, 30).r).arg(at(here, 18, 30).r)));
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::DeleteLayer, .text = "Essai"}), op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Lumière"})}));
                QCOMPARE(t->doc().layerCount(), kept);

                CanvasWidget* flat = w.newDocument(20, 20, true);
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::IndexedExact})}));
                QVERIFY(asked.isEmpty() && flat->session()->doc().color.format.mode == img::ColorMode::Indexed);
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::Close, .v = {0}})}));
            }

            // Un .atn ne dit que le nom : il va dans son champ. Désélectionner sans sélection ne se plaint pas.
            const auto named = [&step](const char* id, std::vector<std::string> v) { return step(id, std::move(v), true); };
            QVERIFY(panel->playSteps({named("layer.new.group", {"l:Dossier"}), step("select.deselect"), named("layer.duplicate", {"l:Double"}), op({.kind = Op::Kind::DeleteLayer, .text = "Double"}),
                                      op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Dossier"}), op({.kind = Op::Kind::DeleteLayer, .text = "Dossier"}),
                                      op({.kind = Op::Kind::SelectLayer, .v = {Op::Named}, .text = "Lumière"})}));
            QVERIFY2(asked.isEmpty(), qPrintable(asked.join(QLatin1Char('\n'))));
            QCOMPARE(t->doc().layerCount(), 2);
            {
                const int before = w.findChildren<CanvasWidget*>().size();
                QVERIFY(panel->playSteps({named("image.duplicate", {"l:Copie", "b:1"})}));
                QCOMPARE(int(w.findChildren<CanvasWidget*>().size()), before + 1);
                Session* twin = nullptr;
                for (CanvasWidget* x : w.findChildren<CanvasWidget*>())
                    if (x->session()->title() == QStringLiteral("Copie")) twin = x->session();
                QVERIFY(twin);
                QCOMPARE(twin->doc().layerCount(), 1);
                QVERIFY(panel->playSteps({op({.kind = Op::Kind::Close, .v = {0}})}));
            }

            // Une action en appelle une autre ; une action introuvable s'arrête avec un message
            img::Action inner{.name = "Rogner", .steps = {op({.kind = Op::Kind::Crop, .v = {5, 5, 45, 55, 0, 1}})}};
            img::Action outer{.name = "Appel", .steps = {op({.kind = Op::Kind::Play, .text = img::atn::joined("Rogner", "Appels")})}};
            img::Action lost{.name = "Perdue", .steps = {op({.kind = Op::Kind::Play, .text = img::atn::joined("Absente", "Appels")})}};
            img::Action loop{.name = "Boucle", .steps = {op({.kind = Op::Kind::Play, .text = img::atn::joined("Boucle", "")})}};
            const auto held = panel->sets();
            panel->setSets({img::ActionSet{"Appels", {outer, inner, lost, loop}}});
            QVERIFY(panel->playAction(0, 0));
            QVERIFY(asked.isEmpty());
            QCOMPARE(t->doc().width(), 50);
            QCOMPARE(t->doc().height(), 40);
            panel->askContinue = [&asked](const QString& m) {
                asked << m;
                return false;
            };
            QVERIFY(!panel->playAction(0, 2));
            QCOMPARE(asked.size(), 1);
            QVERIFY(!panel->playAction(0, 3)); // sans fin : arrêtée
            QCOMPARE(asked.size(), 2);
            QVERIFY(panel->playAction(0, 0)); // et le panneau rejoue ensuite

            // Enregistrer sous, puis fermer sans enregistrer
            const QString out = dir.filePath(QStringLiteral("sortie.png"));
            const int tabs = w.findChildren<CanvasWidget*>().size();
            asked.clear();
            QVERIFY(panel->playSteps({op({.kind = Op::Kind::Save, .v = {1, 0, -1}, .text = img::atn::joined(out.toStdString(), "png")}), op({.kind = Op::Kind::Close, .v = {0}})}));
            QVERIFY(asked.isEmpty());
            QCOMPARE(QImage(out).size(), QSize(50, 40));
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCOMPARE(int(w.findChildren<CanvasWidget*>().size()), tabs - 1);
            panel->setSets(held);
        }
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Taille de l'image, Taille de la zone de travail, Nouveau calque et Remplir : enregistrés avec les réglages de
    // Photoshop, écrits dans un .atn, relus et rejoués ; la boîte d'une étape les montre
    void photoshopSettingsRecorded()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        Session* s = w.newDocument(100, 60, true)->session();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A", .steps = {}}}}});
        panel->select({0, 0, -1});
        const auto accept = [&w](std::function<void(QDialog*)> fill) {
            QTimer::singleShot(0, &w, [fill] {
                if (auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    fill(d);
                    d->accept();
                }
            });
        };
        const auto spin = [](QDialog* d, const char* name) { return d->findChild<QDoubleSpinBox*>(QLatin1String(name)); };
        const auto combo = [](QDialog* d, const char* name) { return d->findChild<QComboBox*>(QLatin1String(name)); };
        const auto run = [&w](const char* id) {
            w.command(QLatin1String(id))->trigger();
        };
        panel->startRecording();
        accept([&](QDialog* d) {
            combo(d, "imageUnit")->setCurrentIndex(0);
            spin(d, "imageWidth")->setValue(50);
            d->findChild<QAction*>(QStringLiteral("imageScaleStylesAction"))->setChecked(false);
        });
        run("image.imageSize");
        accept([&](QDialog* d) {
            combo(d, "canvasUnit")->setCurrentIndex(1);
            d->findChild<QCheckBox*>(QStringLiteral("canvasRelative"))->setChecked(true);
            spin(d, "canvasWidth")->setValue(10);
            combo(d, "canvasColor")->setCurrentText(QStringLiteral("Noir"));
        });
        run("image.canvasSize");
        accept([&](QDialog* d) { d->findChild<QSpinBox*>(QStringLiteral("layerOpacity"))->setValue(40); });
        run("layer.new.layer");
        accept([&](QDialog* d) { d->findChild<QComboBox*>()->setCurrentText(QStringLiteral("50 % gris")); });
        run("edit.fill");
        panel->stop();
        const QSize done = s->docRect().size();
        QCOMPARE(done, QSize(60, 30));

        using Op = img::atn::Op;
        const auto& steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(steps.size(), size_t(4));
        const auto size = img::atn::imageSize(steps[0].values);
        QVERIFY(size && size->percent && size->width == 50 && size->height == 0 && size->resolution == 0 && !size->scaleStyles);
        QVERIFY(!steps[0].details.empty());
        const auto canvas = img::atn::canvasSize(steps[1].values);
        QVERIFY(canvas && canvas->relative && canvas->width == 10 && canvas->height == 0 && canvas->color == 'k');
        const auto layer = img::atn::op(steps[2].values);
        QVERIFY(layer && layer->kind == Op::Kind::NewLayer && layer->v[1] == 40 && layer->text.empty());
        const auto fill = img::atn::op(steps[3].values);
        QVERIFY(fill && fill->kind == Op::Kind::Fill && fill->v[0] == 'g');

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("a.atn"));
        QVERIFY(panel->saveFile(path, 0));
        {
            QFile f(path);
            QVERIFY(f.open(QIODevice::ReadOnly));
            const QByteArray data = f.readAll();
            QVERIFY(!data.contains("imagineCommand"));
        }
        auto expected = panel->sets()[0].actions[0].steps;
        QVERIFY(panel->loadActions(path, true));
        for (size_t k = 0; k < expected.size(); ++k) {
            QCOMPARE(panel->sets()[0].actions[0].steps[k].command, expected[k].command);
            QCOMPARE(panel->sets()[0].actions[0].steps[k].values, expected[k].values);
        }

        Session* t = w.newDocument(200, 80, true)->session();
        panel->askContinue = [](const QString&) { return false; };
        QVERIFY(panel->playAction(0, 0));
        QCOMPARE(t->docRect().size(), QSize(110, 40));
        QCOMPARE(t->doc().layerCount(), 2);
        QCOMPARE(t->doc().layer(1).opacity, uint8_t(102));
        QCOMPARE(t->doc().layer(1).pixelAt(50, 20), (img::Rgba8{128, 128, 128, 255}));
        QCOMPARE(t->doc().layer(0).pixelAt(1, 20), (img::Rgba8{0, 0, 0, 255}));

        // Marquée, l'étape ouvre sa boîte avec ses réglages
        auto sets = panel->sets();
        sets[0].actions[0].steps[0].dialog = sets[0].actions[0].steps[1].dialog = true;
        sets[0].actions[0].steps.resize(2);
        panel->setSets(sets);
        QStringList seen;
        bool styles = true;
        QTimer watch;
        connect(&watch, &QTimer::timeout, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!d) return;
            if (auto* x = spin(d, "imageWidth")) {
                seen << x->text() + QString::number(combo(d, "imageUnit")->currentIndex());
                styles = d->findChild<QAction*>(QStringLiteral("imageScaleStylesAction"))->isChecked();
            }
            if (auto* x = spin(d, "canvasWidth")) seen << x->text() + combo(d, "canvasColor")->currentText();
            d->accept();
        });
        watch.start(20);
        QVERIFY(panel->playAction(0, 0));
        watch.stop();
        QCOMPARE(seen, (QStringList{QStringLiteral("50,000"), QStringLiteral("10Noir")}));
        QVERIFY(!styles);
        QCOMPARE(t->docRect().size(), QSize(65, 20));
        panel->askContinue = nullptr;
        for (Session* x : {s, t}) x->setUnsaved(false);
        panel->setSets(ActionsPanel::defaultSets());
    }

    // « Réinitialiser les actions » : les ensembles de PhotoCraft, numérotés à l'ajout ; toutes leurs actions se jouent
    // Les ensembles d'actions repliés le restent d'une session à l'autre (PhotoCraft 077f966567)
    void collapsedActionSets()
    {
        MainWindow w;
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->setSets({img::ActionSet{"Un", {}}, img::ActionSet{"Deux", {img::Action{}}}});
        auto* tree = panel->findChild<QTreeWidget*>();
        QVERIFY(tree->topLevelItem(1)->isExpanded());
        tree->topLevelItem(1)->setExpanded(false);
        QCOMPARE(QSettings().value(QStringLiteral("actions/collapsedSets")).toStringList(), QStringList{QStringLiteral("Deux")});
        MainWindow again;
        auto* other = again.findChild<ActionsPanel*>()->findChild<QTreeWidget*>();
        QVERIFY(!other->topLevelItem(1)->isExpanded());
        // Enregistrer dans l'ensemble l'ouvre le temps de l'enregistrement
        auto* p2 = again.findChild<ActionsPanel*>();
        other->setCurrentItem(other->topLevelItem(1)->child(0));
        other->topLevelItem(1)->setExpanded(false);
        p2->startRecording();
        p2->stop();
        QCOMPARE(QSettings().value(QStringLiteral("actions/collapsedSets")).toStringList(), QStringList{QStringLiteral("Deux")});
        other->topLevelItem(1)->setExpanded(true);
        QVERIFY(QSettings().value(QStringLiteral("actions/collapsedSets")).toStringList().isEmpty());
        panel->setSets(ActionsPanel::defaultSets());
    }

    void defaultActionLibrary()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        panel->resetActions(false);
        QCOMPARE(panel->sets().size(), size_t(6));
        for (const img::ActionSet& set : panel->sets()) QCOMPARE(set.actions.size(), size_t(6));
        QCOMPARE(panel->sets()[0].actions[0].steps[0].label, std::string("Négatif"));
        for (int set = 0; set < 6; ++set)
            for (int a = 0; a < 6; ++a) {
                w.newDocument(40, 30, true);
                Session* s = w.currentCanvas()->session();
                s->addLayer();
                s->doc().activeLayer()->pixels.fillRect({5, 5, 20, 15}, {200, 60, 30, 255}); // Nuages par différence refuse un calque vide (PhotoCraft #32197)
                s->commit(QStringLiteral("Pinceau"));
                panel->askContinue = [&](const QString&) { return false; };
                QVERIFY2(panel->playAction(set, a), panel->sets()[size_t(set)].actions[size_t(a)].name.c_str());
                using enum img::ColorMode;
                if (set == 2) QCOMPARE(int(w.currentCanvas()->session()->doc().color.format.mode), int((const img::ColorMode[]){Grayscale, Rgb, Cmyk, Lab, Rgb, Rgb}[a]));
                w.currentCanvas()->session()->markSaved(QStringLiteral("a.png"));
            }
        panel->askContinue = nullptr;
        panel->resetActions(true);
        QCOMPARE(panel->sets().size(), size_t(12));
        QCOMPARE(panel->sets()[9].name, panel->sets()[3].name + " 2");
        panel->setSets(ActionsPanel::defaultSets());
    }

    // Fichiers déposés : ouverts dans l'ordre naturel des noms
    void dropOnCanvas()
    {
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QImage source(24, 16, QImage::Format_RGB32);
        source.setDotsPerMeterX(2500);
        source.setDotsPerMeterY(2500);
        const auto first = dir.filePath(QStringLiteral("page_10.png"));
        const auto second = dir.filePath(QStringLiteral("page_2.png"));
        source.fill(Qt::red);
        QVERIFY(source.save(first));
        source.fill(Qt::green);
        QVERIFY(source.save(second));
        auto* view = w.newDocument(240, 180, false);
        Session* s = view->session();
        const auto at = [&](double x, double y) {
            return view->mapTo(&w, view->viewRotation().map(view->fromDoc({x, y})).toPoint());
        };
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const int frame = s->makeFrame(img::rectShape(20, 20, 60, 40), std::nullopt, QStringLiteral("Cadre"), -1);
        view->zoomTo(1, {});
        view->centerOn({120, 90});
        // Un dépôt hors du cadre sélectionné crée deux calques dans l'ordre reçu, sans tri par nom.
        dropFiles(w, at(175, 130), {first, second});
        QCOMPARE(w.documentArea()->count(), 1);
        QVERIFY(view->isTransforming() && active().name == "page_10");
        QCOMPARE(shownBox(w.tools().transform), QRectF(108, 82, 24, 16));
        QCOMPARE(img::frameContent(s->doc(), frame), -1);
        view->commitTransform();
        QTRY_VERIFY(view->isTransforming() && active().name == "page_2");
        view->cancelTransform();
        QCOMPARE(active().name, std::string("page_10"));
        const int before = s->history().index();
        // La position du pointeur dans une vue tournée désigne le cadre, même s'il n'est pas actif.
        view->setViewAngle(42);
        dropFiles(w, at(50, 40), {second});
        QVERIFY(!view->isTransforming() && active().name == "page_2" && active().smart);
        QCOMPARE(img::frameContent(s->doc(), frame + 1), frame);
        QCOMPARE(img::contentBounds(active()), (img::Rect{38, 32, 24, 16}));
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QCOMPARE(img::frameContent(s->doc(), frame), -1);
        view->setViewAngle(0);
        s->doc().layer(frame).locks = img::LockPosition;
        dropFiles(w, at(50, 40), {first});
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("cadre est verrouillé")));
        QCOMPARE(s->history().index(), before);
        QCOMPARE(img::frameContent(s->doc(), frame), -1);
        s->doc().layer(frame).locks = 0;
        // Un dépôt distinct valide la boîte précédente et ouvre immédiatement la suivante.
        dropFiles(w, at(140, 110), {first});
        QVERIFY(view->isTransforming());
        w.tools().transform.x += 8;
        dropFiles(w, at(160, 120), {second});
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(view->isTransforming() && active().name == "page_2");
        view->cancelTransform();
        QCOMPARE(img::contentBounds(active()).x, 116);
        // Hors de la vue, les fichiers s'ouvrent toujours dans l'ordre naturel de leurs noms.
        dropFiles(w, QPoint(50, 50), {first, second});
        QCOMPARE(w.documentArea()->count(), 3);
        QCOMPARE(w.canvasAt(1)->session()->path(), second);
        QCOMPARE(w.canvasAt(2)->session()->path(), first);
        // En mosaïque, le document visé reçoit le fichier, même si un autre était actif.
        auto* other = w.currentSession();
        QVERIFY(other != s);
        w.documentArea()->arrange(DocumentArea::Layout::TileAllVertically);
        QTRY_VERIFY(view->isVisible());
        dropFiles(w, view->mapTo(&w, view->rect().center()), {second});
        QCOMPARE(w.currentSession(), s);
        QVERIFY(view->isTransforming() && active().name == "page_2" && !other->isTransforming());
        view->cancelTransform();
    }

    // Des fichiers déposés vont sur le plan de travail actif, en son centre, où que soit le pointeur (PhotoCraft #22485)
    void dropOnArtboard()
    {
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QStringList files;
        for (const char* name : {"un", "deux"}) {
            files << dir.filePath(QLatin1String(name) + QStringLiteral(".png"));
            QImage source(24, 16, QImage::Format_RGB32);
            source.setDotsPerMeterX(2835); // 72 ppp
            source.setDotsPerMeterY(2835);
            source.fill(Qt::red);
            QVERIFY(source.save(files.back()));
        }
        auto* view = w.newDocument(400, 200, false);
        Session* s = view->session();
        s->doc().resolution = 72;
        s->makeArtboard(QRect(10, 10, 150, 150), QStringLiteral("A"));
        const uint64_t a = s->doc().activeLayer()->uid;
        s->makeArtboard(QRect(200, 10, 150, 150), QStringLiteral("B"));
        const uint64_t b = s->doc().activeLayer()->uid;
        const auto index = [&](uint64_t uid) {
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).uid == uid) return i;
            return -1;
        };
        const auto boardOf = [&] {
            const int at = img::artboardOf(s->doc(), s->doc().active());
            return at < 0 ? uint64_t(0) : s->doc().layer(at).uid;
        };
        const auto at = [&](double x, double y) { return view->mapTo(&w, view->fromDoc({x, y}).toPoint()); };
        const auto center = [&] { return shownBox(w.tools().transform).center(); };
        // Le pointeur est sur B, mais A est actif, même replié dans le panneau Calques
        s->doc().setActive(index(a));
        s->doc().layer(index(a)).expanded = false;
        dropFiles(w, at(275, 60), files);
        QVERIFY(view->isTransforming() && s->doc().activeLayer()->name == "un");
        QCOMPARE(boardOf(), a);
        QCOMPARE(center(), QPointF(85, 85));
        const uint64_t first = s->doc().activeLayer()->uid;
        view->commitTransform();
        QTRY_VERIFY(view->isTransforming() && s->doc().activeLayer()->name == "deux");
        QCOMPARE(boardOf(), a);
        QCOMPARE(center(), QPointF(85, 85));
        QCOMPARE(s->doc().active(), index(first) + 1);
        view->commitTransform();
        QTRY_VERIFY(!view->isTransforming());
        s->undo();
        s->undo();
        QCOMPARE(index(first), -1);
        // Le calque actif d'un plan : le fichier va juste au-dessus de lui
        s->doc().setActive(index(b));
        s->doc().layer(index(b)).expanded = true;
        s->addLayer();
        const uint64_t low = s->doc().activeLayer()->uid;
        s->addLayer();
        s->doc().setActive(index(low));
        QCOMPARE(boardOf(), b);
        dropFiles(w, at(60, 60), {files[0]});
        QCOMPARE(boardOf(), b);
        QCOMPARE(s->doc().active(), index(low) + 1);
        QCOMPARE(center(), QPointF(275, 85));
        view->cancelTransform();
        // Plan verrouillé, couvert par un autre : le fichier va dans celui-là, visible
        s->makeArtboard(QRect(60, 10, 150, 150), QStringLiteral("C"));
        const uint64_t c = s->doc().activeLayer()->uid;
        s->doc().setActive(index(a));
        s->doc().layer(index(a)).locks = img::LockAll;
        dropFiles(w, at(275, 60), {files[0]});
        QCOMPARE(boardOf(), c);
        QCOMPARE(center(), QPointF(85, 85));
        view->cancelTransform();
        s->doc().setActive(index(a));
        s->doc().layer(index(c)).visible = false;
        dropFiles(w, at(275, 60), {files[0]});
        QCOMPARE(boardOf(), uint64_t(0));
        QCOMPARE(s->doc().active(), index(a) + 1);
        view->cancelTransform();
    }

    // Un EPS, ou un .ai enregistré sans PDF : un plan de travail de la taille de sa boîte, transparent où rien n'est peint
    // (PhotoCraft crates/engine/tests/it/eps_smart_object.rs et crates/io/src/lib.rs)
    void epsFiles()
    {
        if (!img::pdfImportAvailable()) QSKIP("sans PDFium");
        const auto saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        auto prefs = saved;
        prefs.pdfDpi = 72;
        prefs.pdfFirstPage = prefs.pdfLastPage = 2; // ne concerne que les PDF
        prefs.alwaysCreateSmartObjectsWhenPlacing = prefs.skipTransformWhenPlacing = true;
        prefs.save();
        QTemporaryDir dir;
        const auto at = [&](const char* n) { return dir.filePath(QLatin1String(n)); };
        // Deux fois plus large que haut : la moitié gauche rouge, la droite vide
        const QByteArray body = "%%BoundingBox: 0 0 72 36\n%%EndComments\n1 0 0 setrgbcolor\n0 0 36 36 rectfill\nshowpage\n%%EOF\n", eps = "%!PS-Adobe-3.0 EPSF-3.0\n" + body;
        const std::string dos = psfixture::dosEps(eps.toStdString(), "tiff");
        QVERIFY(writeText(at("art.eps"), eps) && writeText(at("vieux.ai"), "%!PS-Adobe-3.0\n%%Creator: Adobe Illustrator(TM) 8.0\n" + body) &&
                writeText(at("dos.eps"), QByteArray::fromStdString(dos)) && writeText(at("mal nomme.png"), eps) && writeText(at("faux.psd"), eps) && writeText(at("simple.ps"), "%!\n" + body));
        // Une police que le fichier ne contient pas : celles du système la remplacent, accent et lettre grecque compris
        {
            const QByteArray text = "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 120 40\n%%EndComments\n/Helvetica-Bold findfont dup length dict begin "
                                    "{1 index /FID ne {def} {pop pop} ifelse} forall /Encoding Encoding 256 array copy def Encoding 66 /Eacute put currentdict end "
                                    "/H exch definefont 30 scalefont setfont 5 8 moveto (AB) show";
            img::PdfImportOptions options;
            options.dpi = 72;
            const auto r = documentio::readPages(text, options);
            QVERIFY2(r.error.empty(), r.error.c_str());
            int left = 0, right = 0;
            for (int y = 0; y < 40; ++y)
                for (int x = 0; x < 60; ++x) (x < 26 ? left : right) += r.doc.layer(0).pixelAt(x, y).a > 128;
            QVERIFY2(left > 60 && right > 60 && r.warnings.size() == 1, qPrintable(QStringLiteral("%1 %2 %3").arg(left).arg(right).arg(r.warnings.size())));
            // Le code 51 de ZapfDingbats et le nom Unicode de la coche doivent donner le même dessin, même sans la police.
            const auto mark = [&](const QByteArray& encoding) {
                return documentio::readPages("%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 50 50\n%%EndComments\n"
                                             "/ZapfDingbats findfont dup length dict begin {1 index /FID ne {def} {pop pop} ifelse} forall "
                                             "/Encoding Encoding 256 array copy def " + encoding +
                                             " currentdict end /Signes exch definefont 36 scalefont setfont 4 8 moveto (3) show", options);
            };
            const auto original = mark({}), unicode = mark("Encoding 51 /uni2713 put");
            QVERIFY(original.error.empty() && unicode.error.empty());
            QVERIFY(!img::contentBounds(original.doc.layer(0)).empty());
            for (int y = 0; y < 50; ++y)
                for (int x = 0; x < 50; ++x) QCOMPARE(original.doc.layer(0).pixelAt(x, y), unicode.doc.layer(0).pixelAt(x, y));
        }
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto halfRed = [](const img::Document& d) {
            return d.layerCount() == 2 && d.width() == 72 && d.height() == 36 && d.layer(0).pixelAt(10, 18) == (img::Rgba8{255, 0, 0, 255}) && d.layer(0).pixelAt(60, 18).a == 0;
        };
        for (const char* name : {"art.eps", "vieux.ai", "dos.eps", "mal nomme.png"}) {
            QVERIFY(w.openFile(at(name)));
            const img::Document& d = w.currentSession()->doc();
            QVERIFY2(halfRed(d) && d.layer(1).artboard && d.resolution == 72, name);
            QVERIFY(!w.statusBar()->currentMessage().contains(QStringLiteral("page")));
        }
        QVERIFY(w.openFile(at("faux.psd"), QStringLiteral("eps")) && halfRed(w.currentSession()->doc())); // Ouvrir sous
        const auto refused = [&](const QString& path, const QString& format = {}) {
            QString why;
            QTimer::singleShot(0, &w, [&why] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    why = box->text();
                    box->accept();
                }
            });
            return w.openFile(path, format) ? QString() : why;
        };
        QVERIFY(refused(at("simple.ps")).contains(QStringLiteral("simple.ps"))); // ni EPS ni fichier d'Illustrator
        QVERIFY(refused(at("art.eps"), QStringLiteral("pdf")).contains(QStringLiteral("PDF")));
        QVERIFY(writeText(at("texte.eps"), "rien") && refused(at("texte.eps")).contains(QStringLiteral("EPS")));
        QVERIFY(writeText(at("erreur.eps"), "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 9 9\nabsent\n") && refused(at("erreur.eps")).contains(QStringLiteral("undefined")));
        // Une erreur après la moitié du dessin garde celle-ci et le dit
        QVERIFY(writeText(at("moitie.eps"), QByteArray(eps).replace("showpage", "absent")));
        QVERIFY(w.openFile(at("moitie.eps")) && halfRed(w.currentSession()->doc()) && w.statusBar()->currentMessage().startsWith(QStringLiteral("EPS : ")));

        // Enregistrer demande un autre fichier : rien ne remplace le dessin, même sous l'extension d'un format qui s'écrit
        for (const auto& [name, format] : {std::pair{"mal nomme.png", ""}, {"faux.psd", "eps"}, {"art.eps", ""}}) {
            QVERIFY(w.openFile(at(name), QLatin1String(format)));
            Session* s = w.currentSession();
            s->addLayer();
            QString asked;
            QTimer::singleShot(0, &w, [&asked] {
                if (auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) {
                    asked = picker->windowTitle();
                    picker->reject();
                }
            });
            w.command(QStringLiteral("file.save"))->trigger();
            QVERIFY(s->isModified());
            QCOMPARE(asked, QStringLiteral("Enregistrer sous"));
            QCOMPARE(readBytes(at(name)), eps);
            s->undo();
        }

        // Déposer et Placer, puis Remplacer le contenu : le même dessin dans un objet dynamique
        auto* view = w.newDocument(200, 100, false);
        const img::Document& d = view->session()->doc();
        dropFiles(w, view->mapTo(&w, view->rect().center()), {at("art.eps")});
        QVERIFY(d.activeLayer()->smart && d.activeLayer()->smart->contents && halfRed(*d.activeLayer()->smart->contents));
        QCOMPARE(d.activeLayer()->name, std::string("art"));
        const img::Rect ink = img::contentBounds(*d.activeLayer());
        QVERIFY(ink.w == 36 && ink.h == 36);
        QImage photo(72, 36, QImage::Format_RGB32);
        photo.fill(Qt::cyan);
        QVERIFY(photo.save(at("photo.png")));
        w.replaceSmartContents(at("photo.png"));
        QVERIFY(d.activeLayer()->smart->contents->layerCount() == 1);
        QCOMPARE(d.activeLayer()->name, std::string("photo")); // le nom suit le fichier (PhotoCraft #31772)
        w.replaceSmartContents(at("vieux.ai"));
        QCOMPARE(d.activeLayer()->name, std::string("vieux"));
        QVERIFY(halfRed(*d.activeLayer()->smart->contents) && img::contentBounds(*d.activeLayer()) == ink);

        // Le contenu EPS d'un objet dynamique de PSD : celui qu'Imagine écrit, remplacé par le programme
        {
            QString error;
            const QString psd = at("objet.psd");
            QVERIFY2(psdfiles::write(psd, d, error), qPrintable(error));
            QByteArray bytes = readBytes(psd);
            const qsizetype inner = bytes.indexOf(QByteArray("8BPS\0", 5), 6); // pas le type de fichier qui le précède
            QVERIFY(inner > 0);
            const qsizetype size = static_cast<qsizetype>(qFromBigEndian<quint64>(bytes.constData() + inner - 9)); // sa longueur, puis un octet nul
            QVERIFY(size > eps.size() && inner + size <= bytes.size());
            bytes.replace(inner, size, QByteArray(eps).leftJustified(size, '\n'));
            QVERIFY(writeText(psd, bytes));
            img::Document back;
            QVERIFY2(psdfiles::read(psd, back, error), qPrintable(error));
            const auto it = std::ranges::find_if(back.layers(), [](const img::Layer& l) { return l.smart != nullptr; });
            QVERIFY(it != back.layers().end() && it->smart->contents && halfRed(*it->smart->contents));
        }

        // Un programme sans fin tourne dans son fil : la boîte d'attente répond, Annuler l'arrête sans message ni document
        QVERIFY(writeText(at("fin.eps"), "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 9 9\n{ { 1 0 div } stopped pop } loop\n"));
        const Session* before = w.currentSession();
        bool pressed = false;
        QTimer press;
        connect(&press, &QTimer::timeout, &w, [&] {
            if (auto* wait = qobject_cast<QProgressDialog*>(QApplication::activeModalWidget()); wait && !pressed) {
                pressed = true;
                wait->findChild<QPushButton*>()->click();
            }
        });
        press.start(20);
        QVERIFY(!w.openFile(at("fin.eps")) && pressed && w.currentSession() == before);
        press.stop();
        QVERIFY(!QApplication::activeModalWidget());

        // La ligne de commande
        const CliRun r = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("moitie.eps"), QStringLiteral("a.png")});
        QVERIFY2(r.code == 0 && r.err.contains(QStringLiteral("EPS : ")), qPrintable(r.err));
        const QImage out(at("a.png"));
        QVERIFY(out.width() == out.height() * 2 && out.pixelColor(out.width() / 4, 5) == QColor(Qt::red) && out.pixelColor(out.width() * 3 / 4, 5).alpha() == 0);
        const CliRun bad = imagineCli(dir.path(), {QStringLiteral("convert"), QStringLiteral("erreur.eps"), QStringLiteral("b.png")});
        QVERIFY(bad.code == 1 && bad.err.contains(QStringLiteral("undefined")) && !QFileInfo::exists(at("b.png")));
    }

    void dropPdfPages()
    {
        if (!img::pdfImportAvailable()) QSKIP("sans PDFium");
        const auto saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        auto prefs = saved;
        prefs.pdfDpi = 72;
        prefs.pdfFirstPage = prefs.pdfLastPage = 0;
        prefs.alwaysCreateSmartObjectsWhenPlacing = true;
        prefs.skipTransformWhenPlacing = false;
        prefs.save();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto page = [](int width, int height, int channel) {
            img::PdfImagePage p;
            p.width = width;
            p.height = height;
            p.px.resize(size_t(width * height * 3));
            for (size_t i = size_t(channel); i < p.px.size(); i += 3) p.px[i] = 255;
            return p;
        };
        const auto bytes = img::documentPdf({page(100, 60, 0), page(80, 80, 1), page(60, 100, 2)}, "");
        const auto pdf = dir.filePath(QStringLiteral("livre.PDF"));
        const auto other = dir.filePath(QStringLiteral("après.png"));
        QFile file(pdf);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(bytes.data(), qint64(bytes.size())), qint64(bytes.size()));
        file.close();
        QImage photo(20, 20, QImage::Format_RGB32);
        photo.fill(Qt::cyan);
        QVERIFY(photo.save(other));
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* view = w.newDocument(320, 240, false);
        Session* s = view->session();
        const auto& d = s->doc();
        const int before = d.layerCount();
        const auto at = view->mapTo(&w, view->rect().center());
        const auto contents = [&]() { return d.activeLayer()->smart ? d.activeLayer()->smart->contents.get() : nullptr; };
        dropFiles(w, at, {pdf, other});
        QVERIFY(view->isTransforming() && contents());
        QCOMPARE(contents()->width(), 100);
        QCOMPARE(contents()->layerCount(), 2);
        QCOMPARE(d.activeLayer()->smart->fileName, std::string("livre Page 1.imagine"));
        const auto moved = dir.filePath(QStringLiteral("source.pdf"));
        QVERIFY(QFile::rename(pdf, moved)); // les autres pages proviennent du même PDF
        view->commitTransform();
        QTRY_VERIFY(view->isTransforming() && contents() && contents()->width() == 80);
        view->cancelTransform();
        QTRY_VERIFY(view->isTransforming() && contents() && contents()->width() == 60);
        QCOMPARE(contents()->layer(0).pixelAt(20, 20).b, 255);
        view->commitTransform();
        QTRY_VERIFY(view->isTransforming() && d.activeLayer()->name == "après");
        view->cancelTransform();
        QCOMPARE(d.layerCount(), before + 2);
        const auto native = dir.filePath(QStringLiteral("pages.imagine"));
        QString error;
        QVERIFY2(s->writeNative(native, error), qPrintable(error));
        img::Document back;
        QVERIFY2(Session::readNative(native, back, error), qPrintable(error));
        QVERIFY(back.activeLayer()->smart && back.activeLayer()->smart->contents);
        QCOMPARE(back.activeLayer()->smart->fileName, std::string("livre Page 3.imagine"));
        QCOMPARE(back.activeLayer()->smart->contents->height(), 100);
        QCOMPARE(back.activeLayer()->smart->contents->width(), 60);
        s->undo();
        QCOMPARE(d.layerCount(), before + 1);
        // Une série choisie dans Importer et incorporer et un cadre prennent le PDF entier.
        // Refusé dans un document en mode Bitmap, avant tout changement (PhotoCraft #30967)
        {
            const auto format = std::exchange(s->doc().color.format, {img::ColorMode::Bitmap, img::SampleType::U8});
            const int layers = d.layerCount();
            w.placeFiles({moved});
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(box && box->text().contains(QStringLiteral("mode Bitmap")));
            box->accept();
            QVERIFY(!view->isTransforming());
            QCOMPARE(d.layerCount(), layers);
            s->doc().color.format = format;
        }
        w.placeFiles({moved, other});
        QVERIFY(view->isTransforming() && contents());
        QCOMPARE(contents()->layerCount(), 6);
        view->cancelTransform();
        QTRY_VERIFY(view->isTransforming() && d.activeLayer()->name == "après");
        view->cancelTransform();
        s->makeFrame(img::rectShape(20, 20, 80, 60), std::nullopt, QStringLiteral("Cadre"), -1);
        dropFiles(w, view->mapTo(&w, view->fromDoc({60, 50}).toPoint()), {moved});
        QVERIFY(!view->isTransforming() && contents());
        QCOMPARE(contents()->layerCount(), 6);
        // Un PDF trop long s'arrête à seize pages et laisse les autres fichiers dans la file.
        const auto many = img::documentPdf(std::vector<img::PdfImagePage>(19, page(20, 20, 1)), "");
        QVERIFY(file.open(QIODevice::WriteOnly));
        QCOMPARE(file.write(many.data(), qint64(many.size())), qint64(many.size()));
        file.close();
        dropFiles(w, at, {pdf, other});
        QVERIFY(view->isTransforming());
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("16 pages")));
        for (int n = 1; n <= 16; ++n) {
            QTRY_VERIFY(view->isTransforming() && contents());
            QCOMPARE(d.activeLayer()->smart->fileName, "livre Page " + std::to_string(n) + ".imagine");
            view->cancelTransform();
        }
        QTRY_VERIFY(view->isTransforming() && d.activeLayer()->name == "après");
        view->cancelTransform();
        // Une plage réduite à une seule page conserve son numéro et uniquement cette page.
        prefs.pdfFirstPage = prefs.pdfLastPage = 2;
        prefs.skipTransformWhenPlacing = true;
        prefs.save();
        MainWindow range;
        range.show();
        QVERIFY(QTest::qWaitForWindowExposed(&range));
        auto* v = range.newDocument(300, 240, false);
        dropFiles(range, v->mapTo(&range, v->rect().center()), {moved});
        const auto& obj = v->session()->doc().activeLayer()->smart;
        QVERIFY(!v->isTransforming() && obj && obj->contents);
        QCOMPARE(obj->fileName, std::string("source Page 2.imagine"));
        QCOMPARE(obj->contents->layerCount(), 2);
        QCOMPARE(obj->contents->width(), 80);
        QCOMPARE(obj->contents->layer(0).pixelAt(20, 20).g, 255);
        QVERIFY(!range.statusBar()->currentMessage().contains(QStringLiteral("pages lues")));
    }

    void droppedFilesInNameOrder()
    {
        QCOMPARE(MainWindow::inNameOrder({QStringLiteral("/z/page_10.png"), QStringLiteral("/b/Page_2.png"), QStringLiteral("/a/page_1.png")}),
                 QStringList({QStringLiteral("/a/page_1.png"), QStringLiteral("/b/Page_2.png"), QStringLiteral("/z/page_10.png")}));
    }

    // Préférences › Transparence : taille et couleurs du damier, dans la vue et les vignettes
    // Sans « Ouvrir les documents sous forme d'onglets », un nouveau document flotte (PhotoCraft 42b91e30b8)
    void openAsFloatingWindows()
    {
        QSettings().setValue(QStringLiteral("prefs/openAsTabs"), false);
        MainWindow w;
        QSettings().remove(QStringLiteral("prefs/openAsTabs"));
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* area = w.findChild<DocumentArea*>();
        CanvasWidget* c = w.newDocument(300, 200, true);
        QVERIFY(area->isFloating(c));
        QCOMPARE(area->floatingFrame(c)->size(), QSize(300, 200));
    }

    // « Réinitialiser les préférences à la fermeture » (PhotoCraft #25928) : la réponse vaut même si les Préférences sont
    // annulées, ne s'enregistre pas, et la fermeture garde ce que l'utilisateur a créé
    void resetPreferencesOnQuit()
    {
        QSettings settings;
        std::map<QString, QVariant> before;
        for (const QString& key : settings.allKeys()) before[key] = settings.value(key);
        const auto restore = qScopeGuard([&] {
            settings.clear();
            for (const auto& [key, value] : before) settings.setValue(key, value);
        });
        for (bool confirmed : {false, true}) {
            settings.setValue(QStringLiteral("prefs/historyStates"), 12);
            settings.setValue(QStringLiteral("prefs/userDictionary"), QStringList{QStringLiteral("imagine")});
            settings.setValue(QStringLiteral("files/recent"), QStringList{QStringLiteral("/tmp/a.png")});
            settings.setValue(QStringLiteral("curves/presets"), QStringLiteral("gardé"));
            settings.setValue(QStringLiteral("filter/galleryFolders"), 3);
            MainWindow w;
            settings.setValue(QStringLiteral("workspace/custom"), QStringList{QStringLiteral("Le mien")});
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->reject(); });
                auto* button = dlg->findChild<QPushButton*>(QStringLiteral("prefsResetOnQuit"));
                auto* warnings = dlg->findChild<QPushButton*>(QStringLiteral("prefsResetWarnings"));
                QVERIFY(button && warnings);
                QVERIFY(button->y() == warnings->y() && button->x() < warnings->x());
                QTimer::singleShot(0, dlg, [&] {
                    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                    QVERIFY(box && box->objectName() == QLatin1String("resetOnQuitConfirm"));
                    QCOMPARE(box->windowTitle(), QStringLiteral("Préférences"));
                    box->button(confirmed ? QMessageBox::Ok : QMessageBox::Cancel)->click();
                });
                button->click();
                QVERIFY(dlg->isVisible());
            });
            w.command(QStringLiteral("edit.preferences.general"))->trigger();
            QCOMPARE(settings.value(QStringLiteral("prefs/historyStates")).toInt(), 12); // rien avant la fermeture
            Preferences::load().save();
            QVERIFY(!settings.contains(QStringLiteral("prefs/resetOnQuit")));
            w.close();
            settings.sync();
            QCOMPARE(settings.contains(QStringLiteral("prefs/historyStates")), !confirmed);
            QCOMPARE(settings.contains(QStringLiteral("filter/galleryFolders")), !confirmed);
            QCOMPARE(settings.contains(QStringLiteral("window/docks")), !confirmed);
            QCOMPARE(settings.value(QStringLiteral("files/recent")).toStringList(), QStringList{QStringLiteral("/tmp/a.png")});
            QCOMPARE(settings.value(QStringLiteral("prefs/userDictionary")).toStringList(), QStringList{QStringLiteral("imagine")});
            QCOMPARE(settings.value(QStringLiteral("workspace/custom")).toStringList(), QStringList{QStringLiteral("Le mien")});
            QCOMPARE(settings.value(QStringLiteral("curves/presets")).toString(), QStringLiteral("gardé"));
        }
        { // l'espace de travail créé est encore là au lancement suivant
            MainWindow w;
            QCOMPARE(w.customWorkspaces(), QStringList{QStringLiteral("Le mien")});
        }
        // La limite des fichiers récents reste quand la liste la demande
        QStringList files;
        for (int i = 0; i < 21; ++i) files << QStringLiteral("/tmp/%1.png").arg(i);
        settings.setValue(QStringLiteral("prefs/recentFiles"), 30);
        settings.setValue(QStringLiteral("files/recent"), files);
        resetSavedSettings();
        QCOMPARE(Preferences::load().recentFiles, 30);
        settings.setValue(QStringLiteral("files/recent"), files.mid(1));
        resetSavedSettings();
        QCOMPARE(Preferences::load().recentFiles, 20);
    }

    // Gestion des fichiers › La liste des fichiers récents contient : un entier de 0 à 100, l'alerte sinon (PhotoCraft #25911)
    void recentFilesPreference()
    {
        const QString key = QStringLiteral("prefs/recentFiles");
        const QVariant was = QSettings().value(key);
        const auto restore = qScopeGuard([&] { was.isValid() ? QSettings().setValue(key, was) : QSettings().remove(key); });
        QSettings().setValue(key, 20);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* command = w.command(QStringLiteral("edit.preferences.fileHandling"));
        QVERIFY(command);
        const QString closest = QStringLiteral("Un entier compris entre 0 et 100 est requis. La valeur la plus proche a été insérée.");
        const QString previous = QStringLiteral("Saisie numérique incorrecte. Un entier compris entre 0 et 100 est requis. La dernière valeur valide a été rétablie.");
        // La boîte ouverte ; rend vrai si Entrée l'a fermée par OK
        const auto with = [&](const std::function<void(QDialog*, QSpinBox*)>& work) {
            bool ran = false, open = true;
            QTimer::singleShot(0, &w, [&] {
                QPointer<QDialog> dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] {
                    open = dlg && dlg->isVisible();
                    if (open) dlg->reject();
                });
                auto* field = dlg->findChild<QSpinBox*>(QStringLiteral("prefsRecentFiles"));
                QVERIFY(field);
                dlg->activateWindow();
                field->setFocus();
                QTRY_VERIFY(field->hasFocus());
                work(dlg, field);
                ran = true;
            });
            command->trigger();
            return ran && !open;
        };
        const auto type = [](QSpinBox* field, const QString& text) {
            field->window()->activateWindow();
            field->setFocus();
            QTRY_VERIFY(field->hasFocus());
            field->selectAll();
            QTest::keyClicks(field, text);
        };
        const auto alert = [](QDialog* dlg) { return dlg->findChildren<QMessageBox*>(QStringLiteral("prefsNumberAlert")); };
        QVERIFY(!with([&](QDialog*, QSpinBox* field) {
            for (const auto& [typed, text] : {std::pair{"1a.0", "10"}, {"7.5", "75"}, {"7,5", "75"}, {"-5", "-5"}, {"x", "-5"}, {"1-2", "12"}}) {
                type(field, QLatin1String(typed));
                QCOMPARE(field->text(), QLatin1String(text));
            }
            // Le texte collé aussi
            field->selectAll();
            QApplication::clipboard()->setText(QStringLiteral("4 b2"));
            QTest::keyClick(field, Qt::Key_V, Qt::ControlModifier);
            QCOMPARE(field->text(), QStringLiteral("42"));
        }));
        for (const Qt::Key leave : {Qt::Key_Tab, Qt::Key_Return}) {
            QVERIFY(!with([&](QDialog* dlg, QSpinBox* field) {
                type(field, QStringLiteral("55"));
                QTest::keyClick(field, Qt::Key_Tab);
                QCOMPARE(field->value(), 55);
                QVERIFY(alert(dlg).isEmpty());
                struct Entry {
                    const char* typed;
                    int kept;
                    QString text;
                };
                for (const Entry& e : {Entry{"101", 100, closest}, Entry{"99999999999999", 100, closest}, Entry{"-5", 0, closest}, Entry{"", 0, previous}, Entry{"-", 0, previous}}) {
                    type(field, QLatin1String(e.typed));
                    if (!*e.typed) QTest::keyClick(field, Qt::Key_Backspace);
                    QCOMPARE(field->text(), QLatin1String(e.typed));
                    QTest::keyClick(field, leave);
                    QTRY_VERIFY2(alert(dlg).size() == 1, qPrintable(QStringLiteral("« %1 », touche %2, texte %3").arg(QLatin1String(e.typed)).arg(int(leave)).arg(field->text())));
                    QTest::qWait(20);
                    QCOMPARE(alert(dlg).size(), qsizetype(1)); // une seule alerte
                    QMessageBox* box = alert(dlg).front();
                    QCOMPARE(box->text(), e.text);
                    QCOMPARE(box->windowTitle(), QStringLiteral("Préférences"));
                    QCOMPARE(box->icon(), QMessageBox::Critical);
                    box->accept();
                    QTRY_VERIFY(alert(dlg).isEmpty());
                    QVERIFY(dlg->isVisible());
                    QCOMPARE(field->value(), e.kept);
                    QCOMPARE(field->text(), QString::number(e.kept));
                }
            }));
        }
        QCOMPARE(Preferences::load().recentFiles, 20);
        // Un nombre permis : Entrée va jusqu'à OK
        for (const int count : {0, 55}) {
            QVERIFY(with([&](QDialog* dlg, QSpinBox* field) {
                type(field, QString::number(count));
                QTest::keyClick(field, Qt::Key_Return);
                QVERIFY(alert(dlg).isEmpty());
            }));
            QCOMPARE(Preferences::load().recentFiles, count);
        }
    }

    void checkerboardPreference()
    {
        Preferences p;
        QVERIFY(Checkerboard::from(p) == Checkerboard());
        p.checkerSize = 3;
        p.checkerColors = 6;
        Checkerboard c = Checkerboard::from(p);
        QCOMPARE(c.cell, 16);
        QCOMPARE(c.dark, QColor(204, 224, 248)); // PhotoCraft #25991
        p.checkerColors = Preferences::kCustomCheckerColors;
        p.checkerDark = QColor(10, 20, 30);
        c = Checkerboard::from(p);
        QImage im(12, 12, QImage::Format_RGB32);
        {
            QPainter painter(&im);
            c.paint(painter, im.rect());
        }
        QCOMPARE(im.pixelColor(2, 2), QColor(Qt::white));
        QCOMPARE(im.pixelColor(8, 2), QColor(10, 20, 30));
        QCOMPARE(im.pixelColor(8, 8), QColor(Qt::white));
        // La boîte : choisir « Aucune » et « Bleu »
        Preferences edited;
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->findChild<QComboBox*>(QStringLiteral("checkerSize"))->setCurrentIndex(0);
            auto* colors = dlg->findChild<QComboBox*>(QStringLiteral("checkerColors"));
            // Personnalisé…, trois gris, cinq couleurs, chacun son damier (PhotoCraft #25986)
            QStringList names;
            for (int i = 0; i < colors->count(); ++i) {
                names << colors->itemText(i);
                QCOMPARE(colors->itemIcon(i).isNull(), names.last().isEmpty());
            }
            QCOMPARE(names, QStringLiteral("Personnalisé…,,Clair,Moyen,Foncé,,Rouge,Orange,Vert,Bleu,Violet").split(QLatin1Char(',')));
            colors->setCurrentIndex(colors->findData(6));
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, edited, 0));
        QCOMPARE(edited.checkerSize, 0);
        QCOMPARE(edited.checkerColors, 6);
        QCOMPARE(Checkerboard::from(edited).cell, 0);
        // Personnalisé… : les deux sélecteurs à la suite, à partir des couleurs montrées ; annuler le premier garde le
        // choix d'avant, le second garde la première couleur ; les champs hexadécimaux (PhotoCraft #26402)
        edited.checkerSize = 2;
        edited.checkerLight = Qt::red;
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* colors = dlg->findChild<QComboBox*>(QStringLiteral("checkerColors"));
            auto* light = dlg->findChild<QToolButton*>(QStringLiteral("checkerSwatch0"));
            auto* dark = dlg->findChild<QToolButton*>(QStringLiteral("checkerSwatch1"));
            auto* preview = dlg->findChild<QLabel*>(QStringLiteral("checkerPreview"));
            QVERIFY(colors && light && dark && preview);
            QVERIFY(light->toolTip().startsWith(QStringLiteral("Première")) && dark->toolTip().startsWith(QStringLiteral("Deuxième")));
            // Les couleurs des pastilles, et celles de l'aperçu, par cases de 8 pixels
            const auto shown = [&] {
                const auto color = [](QToolButton* b) { return b->styleSheet().section(QLatin1Char(';'), 0, 0).section(QLatin1Char('#'), 1); };
                const QImage im = preview->pixmap().toImage();
                const QString pair = color(light) + color(dark);
                return im.pixelColor(2, 2).name().mid(1) + im.pixelColor(10, 2).name().mid(1) == pair ? pair : QStringLiteral("aperçu différent");
            };
            QCOMPARE(shown(), QStringLiteral("ffffffcce0f8"));
            const int custom = Preferences::kCustomCheckerColors;
            QStringList opened;
            const auto choose = [&](std::vector<QColor> answers) {
                for (size_t i = 0; i < answers.size(); ++i)
                    QTimer::singleShot(static_cast<int>(i) * 200, dlg, [&opened, c = answers[i]] {
                        auto* picker = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                        QVERIFY(picker);
                        opened << picker->color().name();
                        if (!c.isValid()) return picker->reject();
                        picker->setColor(c);
                        picker->accept();
                    });
                colors->setCurrentIndex(colors->findData(custom));
                emit colors->activated(colors->currentIndex());
            };
            choose({QColor()});
            QCOMPARE(opened, QStringList{QStringLiteral("#ffffff")});
            QCOMPARE(colors->currentData().toInt(), 6);
            QCOMPARE(shown(), QStringLiteral("ffffffcce0f8"));
            opened.clear();
            choose({QColor(0x10, 0x20, 0x30), QColor()});
            QCOMPARE(opened, (QStringList{QStringLiteral("#ffffff"), QStringLiteral("#cce0f8")}));
            QCOMPARE(colors->currentData().toInt(), custom);
            QCOMPARE(shown(), QStringLiteral("102030cce0f8"));
            opened.clear();
            choose({QColor(0x11, 0x22, 0x33), QColor(0x44, 0x55, 0x66)}); // de nouveau : à partir des siennes
            QCOMPARE(opened, (QStringList{QStringLiteral("#102030"), QStringLiteral("#cce0f8")}));
            QCOMPARE(shown(), QStringLiteral("112233445566"));
            // Une pastille part du choix de la liste, et passe à « Personnalisé… » (PhotoCraft #25985)
            colors->setCurrentIndex(colors->findData(3));
            QCOMPARE(shown(), QStringLiteral("ffffffffcccc"));
            QTimer::singleShot(0, dlg, [] {
                auto* picker = qobject_cast<ColorPickerDialog*>(QApplication::activeModalWidget());
                QVERIFY(picker);
                picker->setColor(QColor(0, 255, 0));
                picker->accept();
            });
            dark->click();
            QCOMPARE(colors->currentData().toInt(), custom);
            QCOMPARE(shown(), QStringLiteral("ffffff00ff00"));
            // « Aucune » : ni couleurs ni pastilles, l'aperçu blanc ; la taille revenue, les couleurs aussi
            auto* size = dlg->findChild<QComboBox*>(QStringLiteral("checkerSize"));
            size->setCurrentIndex(0);
            QVERIFY(!colors->isEnabled() && !light->isEnabled() && !dark->isEnabled());
            QVERIFY(light->styleSheet().contains(QLatin1String("transparent")));
            QCOMPARE(preview->pixmap().toImage().pixelColor(10, 2), QColor(Qt::white));
            size->setCurrentIndex(2);
            QVERIFY(colors->isEnabled() && light->isEnabled());
            QCOMPARE(shown(), QStringLiteral("ffffff00ff00"));
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, edited, 0));
        QCOMPARE(edited.checkerColors, int(Preferences::kCustomCheckerColors));
        QCOMPARE(edited.checkerLight, QColor(Qt::white));
        QCOMPARE(edited.checkerDark, QColor(0, 255, 0));
        // Limites du calque au survol (PhotoCraft #18994) : Couleur de ligne avec « Personnalisée… » en tête, largeur
        // parmi cinq valeurs, Couleur du panneau sans couleur personnalisée
        Preferences hover;
        QCOMPARE(hover.hoverLineColor, QColor(0x4a, 0x84, 0xff));
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* line = dlg->findChild<QComboBox*>(QStringLiteral("hoverLineColor"));
            auto* width = dlg->findChild<QComboBox*>(QStringLiteral("hoverLineWidth"));
            auto* panel = dlg->findChild<QComboBox*>(QStringLiteral("hoverPanelColor"));
            QCOMPARE(line->currentIndex(), 2);
            QCOMPARE(panel->currentIndex(), 0);
            QCOMPARE(width->count(), 5);
            QCOMPARE(width->currentData().toDouble(), 1.0);
            QCOMPARE(panel->count(), 9);
            line->setCurrentIndex(3);
            emit line->activated(3);
            panel->setCurrentIndex(4);
            emit panel->activated(4);
            width->setCurrentIndex(4);
            emit width->activated(4);
            // Le choix du sélecteur de couleurs n'est que pour Windows (PhotoCraft #21967) ; celui du HUD reste
            const auto shown = [&](const QString& text) {
                return std::ranges::any_of(dlg->findChildren<QLabel*>(), [&](const QLabel* l) { return l->text().remove(QLatin1Char('&')) == text; });
            };
#ifdef Q_OS_WIN
            QVERIFY(shown(QStringLiteral("Sélecteur de couleurs :")));
#else
            QVERIFY(!shown(QStringLiteral("Sélecteur de couleurs :")));
#endif
            QVERIFY(shown(QStringLiteral("Sélecteur de couleurs HUD :")));
            // La forme du sélecteur sur l'image, sept choix (PhotoCraft #25923)
            auto* hud = dlg->findChild<QComboBox*>(QStringLiteral("prefsHudColorPicker"));
            QVERIFY(hud && hud->isEnabled());
            QCOMPARE(hud->count(), 7);
            QCOMPARE(hud->currentIndex(), 0);
            hud->setCurrentIndex(5);
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, hover, 0));
        QCOMPARE(hover.hudColorPicker, 5);
        // Interface et Espace de travail : couleur de la zone de travail (#25946), Grands onglets en direct (#26017), et
        // l'avertissement d'Enregistrer une copie (#25907)
        {
            QSettings().remove(QStringLiteral("dialogs/doNotAppendCopySkip"));
            Preferences look;
            std::vector<bool> live;
            int warnings = 0;
            QTimer::singleShot(0, this, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                auto* canvas = dlg->findChild<QComboBox*>(QStringLiteral("prefsCanvasColor"));
                QVERIFY(canvas);
                canvas->setCurrentIndex(1);
                emit canvas->activated(1);
                auto* border = dlg->findChild<QComboBox*>(QStringLiteral("prefsCanvasBorder"));
                QVERIFY(border && border->count() == 3 && border->currentIndex() == 0);
                border->setCurrentIndex(1);
                auto* boards = dlg->findChild<QComboBox*>(QStringLiteral("prefsCanvasBorder3"));
                auto* boardColor = dlg->findChild<QComboBox*>(QStringLiteral("prefsCanvasColor3"));
                QVERIFY(boards && boardColor && boards->currentIndex() == 1);
                boards->setCurrentIndex(0);
                boardColor->setCurrentIndex(2);
                emit boardColor->activated(2);
                auto* large = dlg->findChild<QCheckBox*>(QStringLiteral("prefsLargeTabs"));
                QVERIFY(large && large->isChecked());
                large->setChecked(false);
                large->setChecked(true);
                auto* copy = dlg->findChild<QCheckBox*>(QStringLiteral("prefsDoNotAppendCopy"));
                for (int k = 0; k < 2; ++k) {
                    QTimer::singleShot(0, dlg, [&warnings] {
                        auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                        if (!box || box->objectName() != QStringLiteral("doNotAppendCopyBox")) return;
                        ++warnings;
                        box->checkBox()->setChecked(true);
                        box->button(QMessageBox::Ok)->click();
                    });
                    copy->setChecked(true);
                    QCoreApplication::processEvents();
                    if (k == 0) copy->setChecked(false);
                }
                QVERIFY(!dlg->findChildren<QAction*>(QStringLiteral("sliderArrow")).isEmpty());
                dlg->accept();
            });
            QVERIFY(askPreferences(nullptr, look, 0, [&live](bool on) { live.push_back(on); }));
            QCOMPARE(live, (std::vector<bool>{false, true}));
            QCOMPARE(warnings, 1);
            QVERIFY(look.largeTabs && look.doNotAppendCopy);
            QCOMPARE(look.pasteboard[0], 1);
            QCOMPARE(look.canvasBorder, (std::array<int, 4>{1, 0, 2, 0})); // une par mode d'écran, et les plans de travail (PhotoCraft #25948)
            QCOMPARE(look.pasteboard, (std::array<int, 4>{1, 0, 1, 2}));
        }
        // Réinitialiser toutes les boîtes d'avertissement : après confirmation, les « Ne plus afficher » sont oubliés
        QSettings().setValue(QStringLiteral("symmetry/skipUnsupportedTool"), true);
        QSettings().setValue(QStringLiteral("dialogs/deleteNoteSkip"), true);
        QSettings().setValue(QStringLiteral("dialogs/convertToLayersKeep"), true);
        Preferences warned;
        bool asked = false;
        QTimer::singleShot(0, this, [&asked] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QTimer::singleShot(0, [&asked] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (box && box->objectName() == QStringLiteral("resetWarningsConfirm")) {
                    asked = true;
                    box->button(QMessageBox::Ok)->click();
                }
            });
            dlg->findChild<QPushButton*>(QStringLiteral("prefsResetWarnings"))->click();
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, warned, 0));
        QVERIFY(asked);
        QVERIFY(!QSettings().contains(QStringLiteral("symmetry/skipUnsupportedTool")) && !QSettings().contains(QStringLiteral("dialogs/deleteNoteSkip")) &&
                !QSettings().contains(QStringLiteral("dialogs/convertToLayersKeep")));
        // Notifications (PhotoCraft #17388 à #17390) : entre Espace de travail et Outils ; le mode silencieux grise et
        // décoche les info-bulles enrichies, dont le réglage revient quand il s'éteint
        const QStringList pages = preferencePageIds();
        QCOMPARE(pages.indexOf(QStringLiteral("edit.preferences.notifications")), pages.indexOf(QStringLiteral("edit.preferences.workspace")) + 1);
        Preferences notes;
        QVERIFY(notes.richTooltipsOn());
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* quiet = dlg->findChild<QCheckBox*>(QStringLiteral("prefsQuietMode"));
            auto* rich = dlg->findChild<QCheckBox*>(QStringLiteral("prefsRichTooltips"));
            QVERIFY(rich->isChecked() && rich->isEnabled());
            quiet->setChecked(true);
            QVERIFY(!rich->isChecked() && !rich->isEnabled());
            quiet->setChecked(false);
            QVERIFY(rich->isChecked() && rich->isEnabled());
            quiet->setChecked(true);
            dlg->accept();
        });
        QVERIFY(askPreferences(nullptr, notes, int(pages.indexOf(QStringLiteral("edit.preferences.notifications")))));
        QVERIFY(notes.quietMode && notes.richTooltips && !notes.richTooltipsOn());
        // Les cartes d'outil : nom, lettre, ce que fait l'outil ; sans elles, « Outil Pinceau (B) »
        QVERIFY(ToolBox::toolTip(Tool::Brush).contains(QStringLiteral("Peint dans la couleur de premier plan")));
        ToolBox::richTooltips = false;
        QCOMPARE(ToolBox::toolTip(Tool::Brush), QStringLiteral("Outil Pinceau (B)"));
        ToolBox::richTooltips = true;
        QCOMPARE(hover.hoverLineColor, QColor(0xff, 0x4a, 0x4a));
        QCOMPARE(hover.hoverPanelColor, QColor(0xff, 0xff, 0x4a));
        QCOMPARE(hover.hoverLineWidth, 3.0);
        // Rechercher dans les préférences (PhotoCraft #18242 à #18246) : le focus à l'ouverture, les pages filtrées,
        // « voir tous les résultats » puis au plus sept réglages ; un choix montre la page et garde le texte ;
        // Suivant (Alt+N) efface la recherche
        Preferences searched;
        QTimer::singleShot(0, this, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* search = dlg->findChild<QLineEdit*>(QStringLiteral("prefsSearch"));
            auto* list = dlg->findChild<QListWidget*>();
            auto* completer = dlg->findChild<QCompleter*>(QStringLiteral("prefsSearchSuggestions"));
            QVERIFY(search && list && completer);
            QTRY_VERIFY(search->hasFocus());
            QCOMPARE(list->currentRow(), 0);
            QTest::keyClicks(search, QStringLiteral("subdiv"));
            QAbstractItemModel* m = completer->model();
            QCOMPARE(m->rowCount(), 2);
            QCOMPARE(m->index(0, 0).data().toString(), QStringLiteral("subdiv - voir tous les résultats"));
            QCOMPARE(m->index(1, 0).data().toString(), QStringLiteral("Subdivisions"));
            int shown = 0;
            for (int k = 0; k < list->count(); ++k) shown += !list->item(k)->isHidden();
            QCOMPARE(shown, 1);
            emit completer->activated(m->index(1, 0));
            QCOMPARE(list->currentItem()->text(), QStringLiteral("Repères, grille et tranches"));
            QCOMPARE(search->text(), QStringLiteral("subdiv"));
            // Le réglage choisi est entouré jusqu'à la recherche suivante ; « voir tous les résultats » les montre tous, avec
            // leur page et leur infobulle (PhotoCraft #25898)
            const auto marked = [dlg] { return dlg->findChild<QFrame*>(QStringLiteral("prefsFound")); };
            QVERIFY(marked() && marked()->isVisible());
            search->clear();
            QTest::keyClicks(search, QStringLiteral("niveaux de c"));
            QVERIFY(!marked());
            auto* results = dlg->findChild<QListWidget*>(QStringLiteral("prefsSearchResults"));
            QVERIFY(results && !results->isVisible());
            emit completer->activated(m->index(0, 0));
            QVERIFY(results->isVisible());
            QCOMPARE(results->count(), 1);
            QVERIFY(results->item(0)->text().startsWith(QStringLiteral("Niveaux de cache  —  Performances\nRéduction que")));
            emit results->itemClicked(results->item(0));
            QVERIFY(!results->isVisible() && marked());
            QCOMPARE(list->currentItem()->text(), QStringLiteral("Performances"));
            // Au plus sept réglages, ceux qui commencent par le texte d'abord
            search->clear();
            QTest::keyClicks(search, QStringLiteral("a"));
            QCOMPARE(m->rowCount(), 8);
            // Aucun résultat : la ligne le dit, la choisir ne change rien
            search->clear();
            QTest::keyClicks(search, QStringLiteral("zzqx"));
            QCOMPARE(m->rowCount(), 1);
            QVERIFY(m->index(0, 0).data().toString().startsWith(QStringLiteral("Aucun résultat")));
            const int row = list->currentRow();
            emit completer->activated(m->index(0, 0));
            QCOMPARE(list->currentRow(), row);
            // Suivant efface la recherche et rend toutes les pages
            QTest::keyClick(dlg, Qt::Key_N, Qt::AltModifier);
            QVERIFY(search->text().isEmpty());
            for (int k = 0; k < list->count(); ++k) QVERIFY(!list->item(k)->isHidden());
            dlg->reject();
        });
        QVERIFY(!askPreferences(nullptr, searched, 0));
    }

    void batchProcessing()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        ActionsPanel* panel = w.findChild<ActionsPanel*>();
        if (!panel)
            for (QWidget* x : QApplication::allWidgets())
                if (auto* p = qobject_cast<ActionsPanel*>(x); p && p->window() == &w) panel = p;
        QVERIFY(panel);
        panel->setSets(ActionsPanel::defaultSets());
        img::Action invert;
        invert.name = "Négatif";
        invert.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
        img::Action broken = invert;
        broken.name = "Cassée";
        broken.steps.insert(broken.steps.begin(), img::ActionStep{"commande.inconnue", "Inconnue", true, false, false, {}, {}});
        panel->sets()[0].actions = {invert, broken};

        QTemporaryDir in, out;
        QVERIFY(in.isValid() && out.isValid());
        QImage red(8, 8, QImage::Format_RGB32);
        red.fill(Qt::red);
        QVERIFY(red.save(in.filePath(QStringLiteral("b.png"))));
        QVERIFY(red.save(in.filePath(QStringLiteral("a.png"))));
        QVERIFY(QFile(in.filePath(QStringLiteral("notes.txt"))).open(QIODevice::WriteOnly));

        // La boîte : Exécuter, Source, Destination, Dénomination ; OK dit quel dossier manque (PhotoCraft #13669)
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QCOMPARE(dlg->objectName(), QStringLiteral("batchDialog"));
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("batchAction"))->count(), 2);
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("batchSource"))->currentText(), QStringLiteral("Dossier"));
            QCOMPARE(dlg->findChild<QLabel*>(QStringLiteral("batchExample"))->text(), QStringLiteral("Exemple : MonFichier.gif"));
            QVERIFY(dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->isEnabled());
            dlg->reject();
        });
        w.command(QStringLiteral("file.automate.batch"))->trigger();

        // Dossier vers dossier, avec la dénomination : chaque fichier inversé, nommé, fermé
        BatchSettings st;
        st.set = 0;
        st.action = 0;
        st.inputDir = in.path();
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = out.path();
        st.naming = {{img::BatchName::DocNameUpper, {}}, {img::BatchName::Text, "_"}, {img::BatchName::Serial2, {}}, {img::BatchName::Extension, {}}};
        st.startSerial = 4;
        QStringList errors;
        QCOMPARE(w.runBatch(st, &errors), 2);
        QVERIFY(errors.isEmpty());
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(0));
        const QImage a(out.filePath(QStringLiteral("A_04.png"))), b(out.filePath(QStringLiteral("B_05.png")));
        QVERIFY(!a.isNull() && !b.isNull());
        QCOMPARE(a.pixelColor(3, 3), QColor(0, 255, 255));
        QCOMPARE(QImage(in.filePath(QStringLiteral("a.png"))).pixelColor(3, 3), QColor(255, 0, 0)); // la source n'est pas touchée

        // Numéros de série (PhotoCraft #14875) : un fichier illisible donne le sien au suivant, un fichier absent garde le sien ;
        // un même nom ne sert pas deux fois
        {
            QTemporaryDir mixed;
            const auto at = [&mixed](const char* name) { return mixed.filePath(QLatin1String(name)); };
            QFile broken(at("m.png"));
            QVERIFY(broken.open(QIODevice::WriteOnly) && broken.write("illisible") == 9);
            broken.close();
            BatchSettings files = st;
            files.source = BatchSettings::Source::Files;
            files.files = {in.filePath(QStringLiteral("a.png")), at("m.png"), in.filePath(QStringLiteral("b.png"))};
            files.outputDir = at("sortie");
            files.startSerial = 1;
            files.logErrors = true;
            files.logFile = at("erreurs.txt");
            QCOMPARE(w.runBatch(files, &errors), 2);
            QCOMPARE(QDir(files.outputDir).entryList(QDir::Files), (QStringList{QStringLiteral("A_01.png"), QStringLiteral("B_02.png")}));
            files.files[1] = at("absent.png");
            files.outputDir = at("sortie2");
            QCOMPARE(w.runBatch(files, &errors), 2);
            QCOMPARE(QDir(files.outputDir).entryList(QDir::Files), (QStringList{QStringLiteral("A_01.png"), QStringLiteral("B_03.png")}));
            files.files = {in.filePath(QStringLiteral("a.png")), in.filePath(QStringLiteral("b.png"))};
            files.naming = {{img::BatchName::Text, "meme"}, {img::BatchName::Extension, {}}};
            files.outputDir = at("sortie3");
            w.runBatch(files, &errors);
            QCOMPARE(errors.size(), 1);
            QVERIFY(errors[0].contains(QStringLiteral("contient déjà le résultat")));
            for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(at("m.png"));
            w.command(QStringLiteral("file.closeAll"))->trigger();
        }

        // Sans destination : les documents restent ouverts, inversés
        st.destination = BatchSettings::Destination::None;
        QCOMPARE(w.runBatch(st, &errors), 2);
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(2));
        // Fichiers ouverts, Enregistrer et fermer : les fichiers eux-mêmes sont réécrits
        st.source = BatchSettings::Source::OpenFiles;
        st.destination = BatchSettings::Destination::SaveAndClose;
        QCOMPARE(w.runBatch(st, &errors), 2);
        QCOMPARE(w.findChildren<CanvasWidget*>().size(), qsizetype(0));
        QCOMPARE(QImage(in.filePath(QStringLiteral("a.png"))).pixelColor(3, 3), QColor(255, 0, 0)); // inversé deux fois

        // Fichiers ouverts vers un dossier : un document jamais enregistré reste ouvert (PhotoCraft d80875a64a)
        {
            QVERIFY(w.openFile(in.filePath(QStringLiteral("a.png"))));
            CanvasWidget* fresh = w.newDocument(8, 8, true);
            st.destination = BatchSettings::Destination::Folder;
            QCOMPARE(w.runBatch(st, &errors), 2);
            QCOMPARE(w.findChildren<CanvasWidget*>(), QList<CanvasWidget*>{fresh});
            fresh->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        }
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        w.command(QStringLiteral("file.closeAll"))->trigger();

        // Erreurs : arrêter au premier document, ou tout consigner dans un fichier
        st.source = BatchSettings::Source::Folder;
        st.destination = BatchSettings::Destination::None;
        st.action = 1;
        QCOMPARE(w.runBatch(st, &errors), 0);
        QCOMPARE(errors.size(), 1);
        QVERIFY(errors[0].startsWith(QStringLiteral("a.png : ")) && errors[0].contains(QStringLiteral("Inconnue")));
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        // Depuis la boîte, la question : Continuer passe au fichier suivant ; Arrêter demande encore, puis arrête
        {
            QStringList asked;
            QStringList answers = {QStringLiteral("Continuer"), QStringLiteral("Arrêter"), QStringLiteral("Arrêter")};
            QTimer answer;
            connect(&answer, &QTimer::timeout, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box || answers.isEmpty()) return;
                asked << box->informativeText();
                for (QAbstractButton* b : box->buttons())
                    if (b->text() == answers.first()) {
                        answers.removeFirst();
                        b->click();
                        return;
                    }
            });
            answer.start(10);
            QCOMPARE(w.runBatch(st, &errors, true), 0);
            QCOMPARE(asked, QStringList({QStringLiteral("a.png"), QStringLiteral("b.png"), QString()}));
            QCOMPARE(errors.size(), 2);
        }
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        st.logErrors = true;
        st.logFile = out.filePath(QStringLiteral("erreurs.txt"));
        QCOMPARE(w.runBatch(st, &errors), 2);
        QCOMPARE(errors.size(), 2);
        QFile log(st.logFile);
        QVERIFY(log.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromUtf8(log.readAll()).count(QLatin1Char('\n')), 2);
        for (CanvasWidget* c : w.findChildren<CanvasWidget*>()) c->session()->markSaved(in.filePath(QStringLiteral("a.png")));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        // Un fichier produit ou le journal ne remplace ni un autre fichier du traitement ni un document ouvert ailleurs
        const auto bytes = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QString pathA = in.filePath(QStringLiteral("a.png")), pathB = in.filePath(QStringLiteral("b.png"));
        const QByteArray beforeA = bytes(pathA), beforeB = bytes(pathB);
        QVERIFY(!beforeA.isEmpty() && !beforeB.isEmpty());
        st.action = 0;
        st.logErrors = false;
        st.logFile.clear();
        st.destination = BatchSettings::Destination::Folder;
        st.outputDir = in.path();
        st.naming = {{img::BatchName::Text, "b"}, {img::BatchName::Extension, {}}};
        const auto refused = [&] {
            const int done = w.runBatch(st, &errors);
            return done == 0 && errors.size() == 1 && errors[0].contains(QStringLiteral("remplacerait")) && w.findChildren<CanvasWidget*>().isEmpty() &&
                   bytes(pathA) == beforeA && bytes(pathB) == beforeB;
        };
        QVERIFY(refused());
        QTemporaryDir other;
        st.outputDir = other.path();
        st.naming = {{img::BatchName::DocName, {}}, {img::BatchName::Extension, {}}};
        st.logErrors = true;
        st.logFile = pathA;
        QVERIFY(refused());
        st.logFile = other.filePath(QStringLiteral("b.png"));
        QVERIFY(refused());
        QVERIFY(QDir(other.path()).isEmpty());
        st.logErrors = false;
        QVERIFY(red.save(other.filePath(QStringLiteral("b.png"))));
        const QByteArray opened = bytes(other.filePath(QStringLiteral("b.png")));
        QVERIFY(w.openFile(other.filePath(QStringLiteral("b.png"))));
        QCOMPARE(w.runBatch(st, &errors), 0);
        QCOMPARE(errors.size(), 1);
        QCOMPARE(bytes(other.filePath(QStringLiteral("b.png"))), opened);
        QVERIFY(!QFileInfo::exists(other.filePath(QStringLiteral("a.png"))));
        w.command(QStringLiteral("file.closeAll"))->trigger();
        // Le dossier de destination n'est retenu qu'après un traitement réussi lancé depuis la boîte
        const QString key = QStringLiteral("batch/outputDir");
        QSettings().remove(key);
        QCOMPARE(w.runBatch(st, &errors), 2);
        QVERIFY(errors.isEmpty() && !QSettings().contains(key));
        QCOMPARE(w.runBatch(st, &errors, true), 2);
        QCOMPARE(QSettings().value(key).toString(), other.path());
        QSettings().remove(key);
        panel->setSets(ActionsPanel::defaultSets());
    }

    void psdFilterGallery()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* s = w.newDocument(120, 80, true)->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Texture");
            d.layer(layer).pixels.fillRect({0, 0, 120, 80}, {40, 60, 200, 255});
            d.layer(layer).pixels.fillRect({20, 15, 50, 40}, {250, 210, 40, 255});
            return true;
        }, QStringLiteral("Motif"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> edit) {
            QTimer::singleShot(20, &w, [edit] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                edit(dlg);
            });
        };
        QSettings settings;
        const auto previous = settings.value("filter/gallery");
        const auto restore = qScopeGuard([&] {
            if (previous.isValid()) settings.setValue("filter/gallery", previous);
            else settings.remove("filter/gallery");
        });
        settings.remove("filter/gallery");
        w.tools().foreground = QColor(200, 35, 18);
        w.tools().background = QColor(245, 240, 50);
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const auto before = s->render();
        // La mise à l'échelle d'une texture se lit en pour cent (PhotoCraft #30060)
        modal([](QDialog* dlg) {
            auto* box = dlg->findChild<QComboBox*>("galleryFilter");
            box->setCurrentText(QStringLiteral("Placage de texture"));
            emit box->activated(box->currentIndex());
            QCOMPARE(dlg->findChild<QSpinBox*>("gallery_scaling")->text(), QStringLiteral("100 %"));
        });
        cmd("filter.filterGallery")->trigger();
        modal([](QDialog* dlg) {
            auto* box = dlg->findChild<QComboBox*>("galleryFilter");
            QVERIFY(box);
            box->setCurrentText(QStringLiteral("Chrome"));
            emit box->activated(box->currentIndex());
            auto* detail = dlg->findChild<QSpinBox*>("gallery_detail");
            QVERIFY(detail);
            detail->setValue(8);
            dlg->findChild<QToolButton*>("galleryNewEffect")->click();
            box->setCurrentText(QStringLiteral("Motif de demi-teintes"));
            emit box->activated(box->currentIndex());
            auto* pattern = dlg->findChild<QComboBox*>("gallery_patternType");
            QVERIFY(pattern && dlg->findChild<QSpinBox*>("gallery_size") && dlg->findChild<QSpinBox*>("gallery_contrast"));
            QCOMPARE(pattern->itemText(0), QStringLiteral("Cercle")); // l'ordre de Photoshop : cercle, point, ligne (#30059)
            QCOMPARE(pattern->currentIndex(), 1);
            pattern->setCurrentIndex(0);
            dlg->findChild<QSpinBox*>("gallery_size")->setValue(6);
            dlg->findChild<QSpinBox*>("gallery_contrast")->setValue(24);
            auto* effects = dlg->findChild<QListWidget*>("galleryEffects");
            QCOMPARE(effects->count(), 2);
            const QRect r = effects->visualItemRect(effects->item(1));
            QTest::mouseClick(effects->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 4, r.center().y()));
            QVERIFY(dlg->findChild<QLineEdit*>("galleryState")->text().contains("visible=0"));
            dlg->accept();
        });
        cmd("filter.filterGallery")->trigger();
        const auto image = s->render();
        QVERIFY(image != before);
        QTemporaryDir dir;
        const auto path = dir.filePath(QStringLiteral("galerie.psd"));
        QString error;
        QVERIFY2(psdfiles::write(path, s->doc(), error, nullptr, true), qPrintable(error));
        settings.remove("filter/gallery");
        w.tools().foreground = QColor(Qt::black);
        w.tools().background = QColor(Qt::white);
        QVERIFY(w.openFile(path));
        QVERIFY(!settings.contains("filter/gallery"));
        s = w.currentSession();
        s->setActiveLayer(layer);
        const auto& active = s->doc().layer(layer);
        QVERIFY(active.smart && active.smart->filters.size() == 1);
        QVERIFY(active.smart->filters[0].command == "filter.filterGallery" && active.smart->filters[0].fn);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), before);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), image);
        modal([](QDialog* dlg) {
            const QString state = dlg->findChild<QLineEdit*>("galleryState")->text();
            QVERIFY(state.startsWith("1#chrome;detail=8;"));
            QVERIFY(state.contains("visible=0|halftonePattern"));
            QVERIFY(dlg->findChild<QComboBox*>("gallery_patternType"));
            QCOMPARE(dlg->findChild<QComboBox*>("gallery_patternType")->currentIndex(), 0);
            QCOMPARE(dlg->findChild<QSpinBox*>("gallery_contrast")->value(), 24);
            QCOMPARE(dlg->findChild<QSpinBox*>("gallery_size")->value(), 6);
            dlg->findChild<QComboBox*>("gallery_patternType")->setCurrentIndex(2);
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        QVERIFY(s->render() != image);
        s->undo();
        QCOMPARE(s->render(), image);
    }

    void galleryMeasures()
    {
        using namespace gallerymetrics;
        const auto stripes = [](bool vertical) {
            QImage im(2, 2, QImage::Format_RGBA8888);
            for (int y = 0; y < 2; ++y)
                for (int x = 0; x < 2; ++x) im.setPixelColor(x, y, (vertical ? x : y) ? Qt::white : Qt::black);
            return profile(im);
        };
        // Même histogramme et même contraste global, directions opposées.
        const auto v = stripes(true), h = stripes(false);
        QCOMPARE(tones(v, h), 0.);
        QCOMPARE(texture(v, v, v, 0).imagine, 0.);
        QCOMPARE(texture(v, h, h, 0).imagine, 127.5);
        QCOMPARE(texture(v, h, v, 0).imagine, 63.75);
        QCOMPARE(texture(v, h, v, 0).photoshop, 127.5);
        QImage line(17, 1, QImage::Format_RGBA8888);
        line.fill(Qt::black);
        const auto black = profile(line);
        line.fill(Qt::red);
        QCOMPARE(tones(black, profile(line)), 85.);
        line.setPixelColor(16, 0, Qt::black);
        const auto end = profile(line);
        QCOMPARE(texture(black, end, end, 2).imagine, 85.);
        QCOMPARE(texture(black, end, end, 1).imagine, 85. / 13);
        QCOMPARE(texture(black, end, end, 0).imagine, 85. / 16);
    }

    void filterGallery()
    {
        QSettings().remove(QStringLiteral("filter/gallery"));
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CanvasWidget* canvas = w.newDocument(120, 80, true);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                d.layer(i).pixels.fillRect({0, 0, 120, 80}, {40, 60, 200, 255});
                d.layer(i).pixels.fillRect({20, 15, 50, 40}, {250, 210, 40, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [](Session* x) { return x->history().label(x->history().index()); };
        QVERIFY(cmd("filter.filterGallery")->isEnabled());
        const QImage before = s->render();
        const auto modal = [&](std::function<void(QDialog*)> set, bool ok = true) {
            QTimer::singleShot(0, &w, [set, ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    if (ok) dlg->accept();
                    else dlg->reject();
                }
            });
        };
        const auto state = [](QDialog* dlg) { return dlg->findChild<QLineEdit*>(QStringLiteral("galleryState"))->text(); };
        const auto choose = [](QDialog* dlg, const QString& name) {
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("galleryFilter"));
            const int i = box->findText(name);
            QVERIFY(i >= 0);
            box->setCurrentIndex(i);
            emit box->activated(i);
        };

        // La fenêtre de Photoshop : six dossiers, tous les filtres par ordre alphabétique, le Crayon de couleur la
        // première fois, ses réglages ; un seul calque d'effet, qu'on ne peut pas supprimer
        modal([&](QDialog* dlg) {
            // Toute la fenêtre, l'image entière dans la vue (400 % au plus)
            QTRY_VERIFY(dlg->isActiveWindow());
            QCOMPARE(dlg->geometry(), w.geometry());
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Crayon de couleur (Motif, 400 %)"));
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("galleryZoom"))->currentText(), QStringLiteral("400 %"));
            QTest::keyClick(dlg, Qt::Key_1, Qt::ControlModifier);
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Crayon de couleur (Motif, 100 %)"));
            QTest::keyClick(dlg, Qt::Key_Minus, Qt::ControlModifier);
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("galleryZoom"))->currentText(), QStringLiteral("66,67 %"));
            QTest::keyClick(dlg, Qt::Key_0, Qt::ControlModifier);
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Crayon de couleur (Motif, 400 %)"));
            QVERIFY(dlg->findChild<QLabel*>(QStringLiteral("galleryUsesColours")));
            QTRY_VERIFY(dlg->findChild<QLabel*>(QStringLiteral("galleryNote"))->text().startsWith(QStringLiteral("Aperçu")));
            QStringList folders;
            for (int c = 0; c < 6; ++c) folders << dlg->findChild<QToolButton*>(QStringLiteral("galleryFolder%1").arg(c))->text();
            QCOMPARE(folders, (QStringList{QStringLiteral("Artistiques"), QStringLiteral("Contours"), QStringLiteral("Distorsion"),
                                            QStringLiteral("Esquisse"), QStringLiteral("Esthétiques"), QStringLiteral("Textures")}));
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryList0"))->count(), 15);
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryList3"))->count(), 14);
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("galleryFolder0"))->isChecked()); // le dossier du filtre
            auto* box = dlg->findChild<QComboBox*>(QStringLiteral("galleryFilter"));
            QCOMPARE(box->count(), 47);
            QCOMPARE(box->itemText(0), QStringLiteral("Aérographe"));
            QCOMPARE(box->currentText(), QStringLiteral("Crayon de couleur"));
            QCOMPARE(dlg->findChild<QSpinBox*>(QStringLiteral("gallery_pencilWidth"))->value(), 4);
            QVERIFY(!dlg->findChild<QToolButton*>(QStringLiteral("galleryDeleteEffect"))->isEnabled());
            QVERIFY(!dlg->findChild<QCheckBox*>(QStringLiteral("preview"))->isVisible());
        }, false);
        cmd("filter.filterGallery")->trigger();
        QCOMPARE(s->render(), before); // annulé

        // Tampon, puis un nouveau calque d'effet changé en Grain (vignette du dossier Textures), masqué puis montré
        modal([&](QDialog* dlg) {
            choose(dlg, QStringLiteral("Tampon"));
            QVERIFY(dlg->windowTitle().startsWith(QStringLiteral("Tampon (")));
            QVERIFY(dlg->findChild<QSpinBox*>(QStringLiteral("gallery_lightDarkBalance")));
            dlg->findChild<QToolButton*>(QStringLiteral("galleryNewEffect"))->click();
            auto* effects = dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"));
            QCOMPARE(effects->count(), 2);
            QCOMPARE(effects->currentRow(), 0); // le nouveau, en haut
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("galleryDeleteEffect"))->isEnabled());
            auto* textures = dlg->findChild<QListWidget*>(QStringLiteral("galleryList5"));
            QListWidgetItem* grain = textures->findItems(QStringLiteral("Grain"), Qt::MatchExactly).value(0);
            QVERIFY(grain);
            emit textures->itemClicked(grain);
            QCOMPARE(effects->item(0)->text(), QStringLiteral("Grain"));
            QCOMPARE(effects->item(1)->text(), QStringLiteral("Tampon"));
            QVERIFY(dlg->findChild<QToolButton*>(QStringLiteral("galleryFolder5"))->isChecked());
            dlg->findChild<QSpinBox*>(QStringLiteral("gallery_intensity"))->setValue(70);
            QVERIFY(state(dlg).contains(QStringLiteral("grain;intensity=70")));
            // L'œil : un clic à gauche de la ligne masque l'effet, un second le montre
            const QRect r = effects->visualItemRect(effects->item(1));
            QTest::mouseClick(effects->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 4, r.center().y()));
            QVERIFY(state(dlg).contains(QStringLiteral("visible=0")));
            QTest::mouseClick(effects->viewport(), Qt::LeftButton, {}, QPoint(r.left() + 4, r.center().y()));
            QVERIFY(!state(dlg).contains(QStringLiteral("visible=0")));
            // Ordre de la pile : Tampon puis Grain
            QVERIFY(state(dlg).indexOf(QStringLiteral("stamp")) < state(dlg).indexOf(QStringLiteral("grain")));
            // Descendre et Monter ; Espace dans la liste : l'œil ; Ctrl+Z et Ctrl+Maj+Z, pas à pas
            QTRY_VERIFY(dlg->isActiveWindow());
            const QString kept = state(dlg);
            const auto button = [dlg](const char* name) { return dlg->findChild<QToolButton*>(QLatin1String(name)); };
            QVERIFY(!button("galleryMoveUp")->isEnabled());
            button("galleryMoveDown")->click();
            QVERIFY(state(dlg).indexOf(QStringLiteral("stamp")) > state(dlg).indexOf(QStringLiteral("grain")));
            QCOMPARE(effects->currentRow(), 1);
            QVERIFY(!button("galleryMoveDown")->isEnabled());
            QTest::keyClick(effects, Qt::Key_Space);
            QVERIFY(state(dlg).contains(QStringLiteral("visible=0")));
            const QString both = state(dlg);
            QTest::keyClick(effects, Qt::Key_Z, Qt::ControlModifier);
            QTest::keyClick(effects, Qt::Key_Z, Qt::ControlModifier);
            QCOMPARE(state(dlg), kept);
            QTest::keyClick(effects, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QTest::keyClick(effects, Qt::Key_Z, Qt::ControlModifier | Qt::ShiftModifier);
            QCOMPARE(state(dlg), both);
            QTest::keyClick(effects, Qt::Key_Z, Qt::ControlModifier);
            QTest::keyClick(effects, Qt::Key_Z, Qt::ControlModifier);
        });
        cmd("filter.filterGallery")->trigger();
        QCOMPARE(label(s), QStringLiteral("Galerie de filtres"));
        const QImage filtered = s->render();
        QVERIFY(filtered != before);
        // Les réglages sont gardés pour la fois suivante
        QVERIFY(QSettings().value(QStringLiteral("filter/gallery")).toString().contains(QStringLiteral("grain;intensity=70")));
        modal([&](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"))->count(), 2);
            QCOMPARE(dlg->findChild<QComboBox*>(QStringLiteral("galleryFilter"))->currentText(), QStringLiteral("Grain"));
            // Supprimer le calque d'effet choisi
            dlg->findChild<QToolButton*>(QStringLiteral("galleryDeleteEffect"))->click();
            QCOMPARE(dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"))->count(), 1);
        }, false);
        cmd("filter.filterGallery")->trigger();
        QCOMPARE(s->render(), filtered);

        // Tous les effets masqués : OK n'applique rien
        {
            const QVariant stack = QSettings().value(QStringLiteral("filter/gallery"));
            const int states = s->history().index();
            modal([&](QDialog* dlg) {
                auto* effects = dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"));
                for (int row : {0, 1}) {
                    effects->setCurrentRow(row);
                    QTest::keyClick(effects, Qt::Key_Space);
                }
            });
            cmd("filter.filterGallery")->trigger();
            QCOMPARE(s->history().index(), states);
            QCOMPARE(s->render(), filtered);
            QSettings().setValue(QStringLiteral("filter/gallery"), stack);
        }

        // Dernier filtre : la même pile
        QVERIFY(cmd("filter.lastFilter")->isEnabled());
        cmd("filter.lastFilter")->trigger();
        QVERIFY(s->render() != filtered);
        s->undo();
        QCOMPARE(s->render(), filtered);
        s->undo();
        QCOMPARE(s->render(), before);

        // Filtre dynamique : la pile est gardée avec lui et refaite à l'ouverture du fichier
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        QVERIFY(s->doc().layer(layer).smart);
        modal([&](QDialog* dlg) { choose(dlg, QStringLiteral("Contour lumineux")); });
        cmd("filter.filterGallery")->trigger();
        const img::Layer& smart = s->doc().layer(layer);
        QCOMPARE(smart.smart->filters.size(), size_t(1));
        QCOMPARE(QString::fromStdString(smart.smart->filters[0].name), QStringLiteral("Galerie de filtres"));
        const auto& values = smart.smart->filters[0].values;
        QVERIFY(std::any_of(values.begin(), values.end(), [](const std::string& v) { return v.starts_with("l:") && v.find("glowingEdges") != std::string::npos; }));
        const QImage glowing = s->render();
        QVERIFY(glowing != before);
        const QString saved = dir.filePath(QStringLiteral("galerie.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(saved));
        Session* reopened = w.currentSession();
        QVERIFY(reopened != s);
        QCOMPARE(reopened->render(), glowing);
        reopened->markSaved(saved);
        QSettings().remove(QStringLiteral("filter/gallery"));
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty()) {
            modal([&](QDialog* dlg) {
                for (const QSize size : {QSize(1366, 768), QSize(1920, 1080)}) {
                    dlg->parentWidget()->resize(size);
                    QTest::qWait(400);
                    dlg->grab().save(QStringLiteral("%1/galerie-de-filtres-%2.png").arg(dirPath).arg(size.width()));
                }
            }, false);
            cmd("filter.filterGallery")->trigger();
        }
    }

    // L'aperçu d'une grande image, calculé par bandes : les mêmes pixels qu'OK, un avancement, un abandon rapide
    void galleryPreviewBands()
    {
        QSettings().remove(QStringLiteral("filter/gallery"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(600, 1700, true)->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                for (int y = 0; y < 1700; y += 20)
                    for (int x = 0; x < 600; x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {static_cast<uint8_t>(x / 3), static_cast<uint8_t>(y / 7), static_cast<uint8_t>((x * y) % 256), 255});
                return true;
            },
            QStringLiteral("Test"));
        std::vector<QColor> shown;
        const std::vector<QPoint> points{{10, 5}, {300, 383}, {301, 384}, {77, 768}, {200, 1152}, {599, 1699}};
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            auto* view = dlg->findChild<PluginPreview*>(QStringLiteral("galleryPreview"));
            QSignalSpy progress(view, &PluginPreview::computing);
            view->setParams(img::json::Value(dlg->findChild<QLineEdit*>(QStringLiteral("galleryState"))->text().toStdString()));
            QTRY_VERIFY_WITH_TIMEOUT(view->settled(), 20000);
            QVERIFY(progress.count() >= 2);
            for (const QPoint& p : points) shown.push_back(view->resultAt(p));
            dlg->accept();
        });
        w.command(QStringLiteral("filter.filterGallery"))->trigger();
        QCOMPARE(shown.size(), points.size());
        const img::Layer& l = *s->doc().activeLayer();
        for (size_t i = 0; i < points.size(); ++i) {
            const auto p = l.pixelAt(points[i].x(), points[i].y());
            QVERIFY(std::abs(p.r - shown[i].red()) <= 1 && std::abs(p.g - shown[i].green()) <= 1 && std::abs(p.b - shown[i].blue()) <= 1);
        }
        QSettings().remove(QStringLiteral("filter/gallery"));
    }

    // Aperçu d'un grand document : un geste montre la partie visible sans bloquer la boîte ; au repos et après OK, les pixels
    // sont ceux du filtre entier
    void livePreview_data()
    {
        QTest::addColumn<QString>("command");
        QTest::addColumn<int>("field");
        QTest::addColumn<double>("value");
        QTest::newRow("gaussien") << QStringLiteral("filter.blur.gaussianBlur") << 0 << 9.0;
        QTest::newRow("accentuation") << QStringLiteral("filter.sharpen.unsharpMask") << 1 << 7.0;
        QTest::newRow("bruit") << QStringLiteral("filter.noise.reduceNoise") << 0 << 8.0;
        QTest::newRow("surface") << QStringLiteral("filter.blur.surfaceBlur") << 0 << 9.0;
        QTest::newRow("mediane") << QStringLiteral("filter.noise.median") << 0 << 6.0;
        QTest::newRow("objectif") << QStringLiteral("filter.blur.lensBlur") << 1 << 12.0;
        QTest::newRow("tourbillon") << QStringLiteral("filter.distort.twirl") << 0 << 120.0;
        QTest::newRow("inclinaison") << QStringLiteral("filter.blurGallery.tiltShift") << 0 << 22.0;
        QTest::newRow("mosaique") << QStringLiteral("filter.pixelate.mosaic") << 0 << 13.0;
        QTest::newRow("vibrance") << QStringLiteral("image.adjustments.vibrance") << 0 << 70.0;
        QTest::newRow("tons fonces") << QStringLiteral("image.adjustments.shadowsHighlights") << 0 << 80.0;
        QTest::newRow("ondulation") << QStringLiteral("filter.distort.ripple") << 0 << 260.0;
        QTest::newRow("pointillisme") << QStringLiteral("filter.pixelate.pointillize") << 0 << 12.0;
        QTest::newRow("extrusion") << QStringLiteral("filter.stylize.extrude") << 0 << 37.0;
        QTest::newRow("fibres") << QStringLiteral("filter.render.fibers") << 0 << 22.0;
        QTest::newRow("halo") << QStringLiteral("filter.render.lensFlare") << 0 << 140.0;
    }

    void livePreview()
    {
        QFETCH(QString, command);
        QFETCH(int, field);
        QFETCH(double, value);
        QSettings().clear();
        setFilterSeedOverride(7); // les filtres au hasard : le même motif à chaque ouverture
        const auto clean = qScopeGuard([] {
            QSettings().clear();
            setFilterSeedOverride({});
        });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        constexpr int W = 2000, H = 1500;
        auto* canvas = w.newDocument(W, H, true);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                std::vector<uint8_t> px(size_t(W) * H * 4);
                for (int y = 0; y < H; ++y)
                    for (int x = 0; x < W; ++x) {
                        uint8_t* p = &px[(size_t(y) * W + size_t(x)) * 4];
                        const uint32_t n = (uint32_t(x) * 73856093u ^ uint32_t(y) * 19349663u) * 2654435761u >> 28;
                        p[0] = uint8_t(x / 40 % 2 * 120 + 40 + n), p[1] = uint8_t(y / 9 + n), p[2] = uint8_t((x + y) / 30 % 2 * 90 + 60 + n), p[3] = 255;
                    }
                d.layer(i).pixels.writeRect({0, 0, W, H}, px.data(), W * 4);
                return true;
            },
            QStringLiteral("Test"));
        s->combineSelection(img::Mask::rect(W, H, {151, 133, 1500, 1201}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        const QImage before = s->render();
        const int states = s->history().count();
        QImage rest;
        enum class End { Accept, AcceptEarly, Cancel };
        const auto open = [&](End end) {
            bool ran = false;
            int partial = 0, complete = 0; // la boîte reste ouverte après OK, le temps du calcul complet
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (end == End::Cancel) dlg->reject(); else dlg->accept(); });
                QList<QDoubleSpinBox*> fields;
                for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->isVisible() && f->isEnabled() && f->objectName() != QLatin1String("filterPaneZoom")) fields << f;
                QVERIFY(field < fields.size());
                LivePreview* live = nullptr;
                QTRY_VERIFY((live = dlg->findChild<LivePreview*>()));
                QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
                connect(live, &LivePreview::shown, dlg, [&](bool all, double) { ++(all ? complete : partial); });
                QDoubleSpinBox* f = fields.at(field);
                for (int i = 1; i <= 4; ++i) {
                    f->setValue(value + i);
                    QTRY_VERIFY(!live->settled()); // rien n'est calculé dans le fil de l'interface
                    QTest::qWait(5);
                }
                f->setValue(value);
                QTRY_VERIFY(!live->settled());
                ran = true;
                if (end == End::AcceptEarly) return;
                QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
                QVERIFY(complete > 0 && partial + complete > 1);
                rest = s->render();
                QVERIFY(rest != before);
                QCOMPARE(rest.pixelColor(100, 100), before.pixelColor(100, 100)); // hors de la sélection
                // Case décochée pendant un calcul : l'image d'avant, et rien ne revient
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
                f->setValue(value + 1);
                QTRY_VERIFY(!live->settled());
                preview->setChecked(false);
                QTest::qWait(150);
                QCOMPARE(s->render(), before);
                f->setValue(value);
                preview->setChecked(true);
                QTRY_VERIFY_WITH_TIMEOUT(live->settled() && s->render() == rest, 60000);
            });
            w.command(command)->trigger();
            s->finishLate(); // un long calcul finit après la fermeture de la boîte
            QVERIFY(ran);
        };
        open(End::Cancel);
        QCOMPARE(s->render(), before);
        QCOMPARE(s->history().count(), states);
        open(End::Accept);
        QCOMPARE(s->render(), rest);
        s->undo();
        QCOMPARE(s->render(), before);
        const QImage kept = rest;
        open(End::AcceptEarly); // OK sans attendre le calcul complet
        QCOMPARE(s->render(), kept);
        s->undo();
        if (command.startsWith(QStringLiteral("filter."))) {
            // Le même filtre, sans boîte
            w.command(QStringLiteral("filter.lastFilter"))->trigger();
            s->finishLate();
            QCOMPARE(s->render(), kept);
        }
    }

    // Le même aperçu en 16 et 32 bits, CMJN et Lab, et pour ce qui n'est pas les pixels du calque : Dispersion, calques de
    // filtre et filtres dynamiques. L'image du geste ressemble à celle du repos, et celle du repos est celle d'OK
private:
    std::unique_ptr<MainWindow> previewWindow_; // de livePreviewTargets
    int previewRows_ = 0;
private slots:
    void livePreviewTargets_data()
    {
        QTest::addColumn<QString>("format");
        QTest::addColumn<QString>("before"); // ce qu'on prépare : sélection, objet dynamique, filtre déjà posé, calque au-dessus
        QTest::addColumn<QString>("command");
        QTest::addColumn<int>("field");
        QTest::addColumn<double>("value");
        QTest::addColumn<bool>("partial"); // une partie se calcule seule
        const QString gaussian = QStringLiteral("filter.blur.gaussianBlur"), displace = QStringLiteral("filter.distort.displace");
        const QString layer = QStringLiteral("layer.newFilterLayer.blur.gaussianBlur");
        previewRows_ = 0;
        const auto row = [this](const char* name, const char* format, const char* before, const QString& command, int field, double value, bool partial = true) {
            ++previewRows_;
            QTest::newRow(name) << QString::fromLatin1(format) << QString::fromLatin1(before) << command << field << value << partial;
        };
        row("16 bits", "bits16", "", gaussian, 0, 14);
        row("16 bits ondulation", "bits16", "selection", QStringLiteral("filter.distort.ripple"), 0, 400);
        row("32 bits", "bits32", "", gaussian, 0, 14);
        row("cmjn", "cmyk", "", gaussian, 0, 14);
        row("cmjn pointillisme", "cmyk", "", QStringLiteral("filter.pixelate.pointillize"), 0, 24);
        row("lab", "lab", "selection", gaussian, 0, 14);
        row("lab vibrance", "lab", "", QStringLiteral("image.adjustments.vibrance"), 0, 80);
        row("dispersion", "", "", displace, 0, 60);
        row("dispersion selection", "", "selection", displace, 0, 60);
        row("dispersion cmjn", "cmyk", "", displace, 0, 60);
        row("calque de filtre", "", "", layer, 0, 14);
        row("calque de filtre selection", "", "selection", layer, 0, 14);
        row("calque de filtre sous un autre", "", "above", layer, 0, 14);
        row("calque de filtre sous un autre, masque", "", "above selection", layer, 0, 14);
        row("calque de filtre sous un autre 16 bits", "bits16", "above", layer, 0, 14);
        row("calque de filtre sous un autre cmjn", "cmyk", "above", layer, 0, 14);
        row("calque de filtre dans un groupe", "", "group", layer, 0, 14);
        row("calque de filtre fondu", "", "faded", layer, 0, 14);
        row("calque de filtre sous un grain", "", "above grain", layer, 0, 14);
        row("calque de filtre sous une clarté", "", "above clarity", layer, 0, 14);
        row("calque de filtre sous une lumière 16 bits", "bits16", "above light", layer, 0, 14);
        row("filtre dynamique suivi d'un autre", "", "smart middle", gaussian, 0, 14);
        row("filtre dynamique suivi d'un autre, masque", "", "smart middle selection", gaussian, 0, 14);
        row("filtre dynamique suivi d'un autre 16 bits", "bits16", "smart middle", gaussian, 0, 14);
        row("filtre dynamique suivi de nuages", "", "smart middle clouds", gaussian, 0, 14, false);
        row("filtre dynamique fondu", "", "smart faded", gaussian, 0, 14);
        row("calque de filtre 16 bits", "bits16", "", layer, 0, 14);
        row("calque de filtre cmjn", "cmyk", "selection", layer, 0, 14);
        row("calque de filtre 32 bits", "bits32", "", layer, 0, 14);
        row("filtre dynamique", "", "smart", gaussian, 0, 14);
        row("filtre dynamique selection", "", "smart selection", gaussian, 0, 14);
        row("filtre dynamique en pile", "", "smart filtered", QStringLiteral("filter.distort.ripple"), 0, 400);
        row("filtre dynamique lab", "lab", "smart", gaussian, 0, 14);
        row("dispersion dynamique", "", "smart", displace, 0, 60);
    }

    void livePreviewTargets()
    {
        QFETCH(QString, format);
        QFETCH(QString, before);
        QFETCH(QString, command);
        QFETCH(int, field);
        QFETCH(double, value);
        QFETCH(bool, partial);
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        // Une seule fenêtre pour tous les cas : la construire prenait le tiers du temps
        if (!previewWindow_) previewWindow_ = std::make_unique<MainWindow>();
        MainWindow& w = *previewWindow_;
        const auto close = qScopeGuard([&] {
            for (int i = 0; CanvasWidget* open = w.canvasAt(i); ++i) open->session()->setUnsaved(false);
            w.command(QStringLiteral("file.closeAll"))->trigger();
            if (--previewRows_ <= 0) previewWindow_.reset();
        });
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        constexpr int W = 1200, H = 900;
        auto* canvas = w.newDocument(W, H, true);
        canvas->zoomTo(1.0 / 3, {0, 0}); // réduite, une partie se calcule d'abord, comme sur une grande image
        Session* s = canvas->session();
        if (!format.isEmpty()) {
            w.command(QStringLiteral("image.mode.") + format)->trigger();
            QVERIFY(!s->doc().color.format.plainRgb8());
        }
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                std::vector<uint8_t> px(size_t(W) * H * 4);
                for (int y = 0; y < H; ++y)
                    for (int x = 0; x < W; ++x) {
                        uint8_t* p = &px[(size_t(y) * W + size_t(x)) * 4];
                        p[0] = uint8_t(x / 80 % 2 * 120 + 60), p[1] = uint8_t(y / 9 + 40), p[2] = uint8_t((x + y) / 90 % 2 * 90 + 60), p[3] = 255;
                    }
                d.layer(i).pixels.writeRect({0, 0, W, H}, px.data(), W * 4);
                return true;
            },
            QStringLiteral("Test"));
        const auto modal = [&](const QString& id, const std::function<void(QDialog*)>& in) {
            bool ran = false;
            std::function<void()> look = [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                if (dlg->testAttribute(Qt::WA_DontShowOnScreen)) return QTimer::singleShot(0, &w, look); // un filtre voisin reconstruit
                in(dlg);
                ran = true;
            };
            if (id.startsWith(QLatin1String("edit"))) { // le calque de filtre actif, ou le premier filtre de l'objet, déjà là
                auto* panel = w.findChild<LayersPanel*>();
                if (id == QLatin1String("edit smart")) emit panel->editSmartFilterRequested(s->doc().active(), 0); // la boîte s'ouvre au tour suivant
                QTimer::singleShot(0, &w, look);
                if (id == QLatin1String("edit layer")) emit panel->editAdjustment(s->doc().active());
                for (int i = 0; i < 1000 && !ran; ++i) QTest::qWait(1);
                QTest::qWait(1);
            } else {
                QTimer::singleShot(0, &w, look);
                w.command(id)->trigger();
            }
            return ran;
        };
        const bool smart = before.contains(QStringLiteral("smart"));
        if (smart) w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        if (before.contains(QStringLiteral("filtered"))) QVERIFY(modal(QStringLiteral("filter.blur.boxBlur"), [](QDialog* dlg) { dlg->accept(); }));
        if (before.contains(QStringLiteral("grain")) || before.contains(QStringLiteral("clarity")) || before.contains(QStringLiteral("light"))) {
            const int under = s->doc().active();
            s->editLayers(
                [&](img::Document& d) {
                    using Kind = img::Adjustment::Kind;
                    img::Adjustment a;
                    a.kind = before.contains(QStringLiteral("grain")) ? Kind::Grain : before.contains(QStringLiteral("clarity")) ? Kind::ClarityDehaze : Kind::Light;
                    a.grainAmount = 30, a.clarity = 40, a.shadows = 30;
                    d.layer(d.addLayer("Réglage")).adjustment = std::make_shared<const img::Adjustment>(a);
                    return true;
                },
                QStringLiteral("Test"));
            s->setActiveLayer(under);
        }
        if (before.contains(QStringLiteral("group"))) {
            const int in = s->doc().active();
            const uint64_t uid = s->doc().layer(in).uid;
            s->editLayers(
                [in](img::Document& d) {
                    const int g = d.groupLayers(in, in, "Groupe");
                    d.layer(g).opacity = 200;
                    return true;
                },
                QStringLiteral("Test"));
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).uid == uid) s->setActiveLayer(i);
        }
        if (before.contains(QStringLiteral("above"))) {
            const int under = s->doc().active();
            s->editLayers(
                [](img::Document& d) {
                    const int i = d.addLayer("Dessus");
                    d.layer(i).pixels.fillRect({300, 300, 500, 200}, {10, 20, 30, 255});
                    return true;
                },
                QStringLiteral("Test"));
            s->setActiveLayer(under);
        }
        if (before.contains(QStringLiteral("selection"))) s->combineSelection(img::Mask::rect(W, H, {251, 233, 840, 601}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));

        // Un filtre déjà là, à modifier : suivi d'un autre dans l'objet, ou fondu
        QString opens = command;
        if (before.contains(QStringLiteral("middle")) || before.contains(QStringLiteral("faded"))) {
            opens = smart ? QStringLiteral("edit smart") : QStringLiteral("edit layer");
            QVERIFY(modal(command, [](QDialog* dlg) { dlg->accept(); }));
            if (before.contains(QStringLiteral("clouds"))) w.command(QStringLiteral("filter.render.clouds"))->trigger(), s->finishLate();
            else if (before.contains(QStringLiteral("middle"))) QVERIFY(modal(QStringLiteral("filter.distort.ripple"), [](QDialog* dlg) { dlg->accept(); }));
            const int at = s->doc().active();
            if (smart) {
                QCOMPARE(s->doc().layer(at).smart->filters.size(), size_t(before.contains(QStringLiteral("middle")) ? 2 : 1));
                s->editSmartFilters(at, QStringLiteral("Test"), [&](img::SmartObject& o) {
                    if (before.contains(QStringLiteral("faded"))) o.filters[0].opacity = 160, o.filters[0].blend = img::BlendMode::Screen;
                    else o.filters[1].opacity = before.contains(QStringLiteral("clouds")) ? 100 : 255;
                });
            } else {
                QVERIFY(s->doc().layer(at).filterLayer);
                s->editLayers(
                    [at](img::Document& d) {
                        d.layer(at).opacity = 160;
                        d.layer(at).blend = img::BlendMode::Screen;
                        return true;
                    },
                    QStringLiteral("Test"));
            }
        }

        const QImage start = s->render();
        const auto distance = [](const QImage& a, const QImage& b) {
            // Lissées : un contour au demi-pixel près est le même
            const auto smooth = [](const QImage& i) { return i.scaled(i.size() / 4, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32); };
            const QImage p = smooth(a), q = smooth(b);
            double sum = 0;
            for (int y = 0; y < p.height(); ++y)
                for (int x = 0; x < p.width(); ++x) {
                    const QRgb u = p.pixel(x, y), v = q.pixel(x, y);
                    sum += std::pow(qRed(u) - qRed(v), 2) + std::pow(qGreen(u) - qGreen(v), 2) + std::pow(qBlue(u) - qBlue(v), 2);
                }
            return std::sqrt(sum / (3.0 * p.width() * p.height()));
        };
        // L'image de la vue, sans les repères ni les pointillés de la sélection
        const auto view = [&] {
            QImage out(W / 2, H / 2, QImage::Format_RGB32);
            out.fill(Qt::black);
            QPainter p(&out);
            canvas->paintPictureAt(p, {0, 0}, 0.5, out.rect(), nullptr);
            return out;
        };
        const QImage bare = view();
        QImage rest, restView;
        QVERIFY(modal(opens, [&](QDialog* dlg) {
            const auto close = qScopeGuard([&] { dlg->accept(); });
            if (auto* source = dlg->findChild<QComboBox*>(QStringLiteral("displaceSource"))) source->setCurrentIndex(lastDocument(source));
            QList<QDoubleSpinBox*> fields;
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                if (f->isVisible() && f->isEnabled() && f->objectName() != QLatin1String("filterPaneZoom")) fields << f;
            QVERIFY(field < fields.size());
            LivePreview* live = nullptr;
            QTRY_VERIFY((live = dlg->findChild<LivePreview*>()));
            QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
            live->setImmediateMs(0); // une partie d'abord, même si la machine calcule tout en un instant
            fields[field]->setValue(value + 2);
            QTRY_VERIFY(!live->settled());
            QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
            QImage gesture;
            int parts = 0;
            const auto seen = connect(live, &LivePreview::shown, dlg, [&](bool all, double) {
                if (!all && !parts++) gesture = view();
            });
            fields[field]->setValue(value);
            QTRY_VERIFY(!live->settled()); // rien n'est calculé dans le fil de l'interface
            QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
            disconnect(seen);
            rest = s->render();
            restView = view();
            QVERIFY(rest != start);
            if (partial) {
                QVERIFY(parts > 0);
                const double away = distance(gesture, restView), effect = distance(bare, restView);
                QVERIFY2(effect > 1 && away < effect / 2, qPrintable(QStringLiteral("%1 sur %2").arg(away).arg(effect)));
            } else {
                QCOMPARE(parts, 0);
            }
            // Case décochée pendant un calcul : l'image d'avant
            auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
            fields[field]->setValue(value + 1);
            QTRY_VERIFY(!live->settled());
            preview->setChecked(false);
            QTest::qWait(100);
            QCOMPARE(s->render(), start);
            QCOMPARE(distance(view(), bare) < 0.5, true);
            fields[field]->setValue(value);
            preview->setChecked(true);
            QTRY_VERIFY_WITH_TIMEOUT(live->settled() && s->render() == rest, 60000);
            restView = view();
        }));
        s->finishLate(); // le calcul d'OK peut finir après la fermeture de la boîte
        QCOMPARE(s->render(), rest);
        QCOMPARE(view(), restView);
        emit s->pixelsChanged(QRect(0, 0, W, H)); // la vue recompose tout : l'image gardée de l'aperçu était la bonne
        QCOMPARE(view(), restView);
        s->undo();
        QCOMPARE(s->render(), start);
        s->redo();
        QCOMPARE(s->render(), rest);
    }

    // OK pendant un calcul, ou sans aperçu : la boîte d'un calque de filtre attend l'image complète, que la vue garde
    void livePreviewAccept()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        constexpr int W = 2000, H = 1500;
        auto* canvas = w.newDocument(W, H, true);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                for (int y = 0; y < H; y += 50)
                    for (int x = 0; x < W; x += 50) d.layer(i).pixels.fillRect({x, y, 50, 50}, {uint8_t(x / 9), uint8_t(y / 7), uint8_t(x * y % 256), 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto view = [&] {
            QImage out(W / 2, H / 2, QImage::Format_RGB32);
            out.fill(Qt::black);
            QPainter p(&out);
            canvas->paintPictureAt(p, {0, 0}, 0.5, out.rect(), nullptr);
            return out;
        };
        QImage wanted;
        for (const bool shown : {true, false}) {
            bool waited = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->accept(); waited = dlg->isVisible(); });
                auto* live = dlg->findChild<LivePreview*>();
                QVERIFY(live);
                QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
                auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
                if (!shown) preview->setChecked(false);
                QTest::qWait(20);
                for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->isVisible() && f->objectName() != QLatin1String("filterPaneZoom")) {
                        f->setValue(23);
                        break;
                    }
            });
            w.command(QStringLiteral("layer.newFilterLayer.blur.gaussianBlur"))->trigger();
            QVERIFY(waited);
            const auto& filter = s->doc().layer(s->doc().active()).filterLayer;
            QVERIFY(filter && filter->params[0] == 23);
            const QImage kept = view();
            emit s->pixelsChanged(QRect(0, 0, W, H));
            QCOMPARE(view(), kept);
            if (wanted.isNull()) wanted = s->render();
            QCOMPARE(s->render(), wanted);
            s->undo();
            QVERIFY(s->render() != wanted);
        }

        // Un filtre ordinaire aussi : son aperçu complet est le résultat, celui du calcul direct
        const int at = s->doc().active();
        img::Plane direct = static_cast<const img::Plane&>(s->doc().layer(at));
        img::applyFilter(direct, s->doc().bounds(), {}, false, [](img::FloatImage& px, int w, int h, int, int) { img::median(px, w, h, 9); });
        for (const bool hurried : {true, false}) {
            const int states = s->history().count();
            bool waited = false;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { dlg->accept(); waited = dlg->isVisible(); });
                LivePreview* live = nullptr;
                QTRY_VERIFY((live = dlg->findChild<LivePreview*>()));
                QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
                for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                    if (f->isVisible() && f->objectName() != QLatin1String("filterPaneZoom")) {
                        f->setValue(12);
                        QTRY_VERIFY(!live->settled());
                        f->setValue(9);
                        break;
                    }
                if (hurried) return;
                QTest::qWait(50);
                QTRY_VERIFY_WITH_TIMEOUT(live->settled(), 60000);
            });
            w.command(QStringLiteral("filter.noise.median"))->trigger();
            QCOMPARE(waited, hurried);
            QCOMPARE(s->history().count(), states); // il remplace l'état annulé
            std::vector<uint8_t> got(size_t(W) * H * 4), wants(got.size());
            s->doc().layer(at).pixels.readRect({0, 0, W, H}, got.data(), W * 4);
            direct.pixels.readRect({0, 0, W, H}, wants.data(), W * 4);
            QVERIFY(got == wants);
            s->undo();
        }
    }

    // Un document à calque de filtre se recompose dans un autre fil : la vue garde l'image d'avant, puis montre exactement
    // celle du calcul sur place. Annuler, refaire, peindre, fermer pendant ce temps reste sûr
    void latePicture()
    {
        QSettings().clear();
        QSettings().setValue(QStringLiteral("prefs/brushResultPreview"), false); // sous la pointe, il change la vue au repos
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        static constexpr int W = 2000, H = 1500;
        const auto open = [&](MainWindow& w) {
            w.show();
            auto* canvas = w.newDocument(W, H, true);
            canvas->session()->editLayers(
                [](img::Document& d) {
                    const int i = d.addLayer("Motif");
                    for (int y = 0; y < H; y += 20)
                        for (int x = 0; x < W; x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 9), uint8_t(y / 7), uint8_t(x * y % 256), 255});
                    return true;
                },
                QStringLiteral("Test"));
            return canvas;
        };
        const QString more = QStringLiteral("layer.newFilterLayer.blur.blurMore"), edges = QStringLiteral("layer.newFilterLayer.stylize.findEdges");
        {
            MainWindow w;
            auto* canvas = open(w);
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            Session* s = canvas->session();
            const QImage bare = canvas->grab().toImage();
            QVERIFY(!canvas->pictureLate());
            // La vue au repos, puis la même recomposée sur place
            const auto same = [&] {
                QTRY_VERIFY_WITH_TIMEOUT(!canvas->pictureLate(), 60000);
                const QImage shown = canvas->grab().toImage();
                QVERIFY(!canvas->pictureLate());
                emit s->pixelsChanged(QRect(0, 0, W, H));
                canvas->finishPicture();
                QVERIFY(canvas->grab().toImage() == shown);
            };
            for (const QString& id : {more, edges}) {
                w.command(id)->trigger();
                QVERIFY(canvas->pictureLate());
                same();
            }
            QVERIFY(canvas->grab().toImage() != bare);
            // Des changements qui se suivent sans attendre
            for (int i = 0; i < 12; ++i) {
                if (i % 3 == 2) s->redo();
                else s->undo();
                QTest::qWait(i % 4 * 5);
            }
            same();
            while (s->doc().filterMargin() >= 0) s->undo();
            canvas->grab();
            QVERIFY(!canvas->pictureLate());
            QVERIFY(canvas->grab().toImage() == bare);
            // Un trait pendant le calcul : l'image se compose sur place, le trait se voit
            w.command(more)->trigger();
            for (int i = 0; i < s->doc().layerCount(); ++i)
                if (s->doc().layer(i).name == "Motif") s->setActiveLayer(i);
            QTest::qWait(1);
            w.setTool(Tool::Brush);
            const QPoint at = canvas->rect().center();
            QTest::mousePress(canvas, Qt::LeftButton, {}, at);
            QTest::mouseMove(canvas, at + QPoint(40, 10));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at + QPoint(40, 10));
            same();
        }
        for (const bool window : {false, true}) {
            auto w = std::make_unique<MainWindow>();
            auto* canvas = open(*w);
            QVERIFY(QTest::qWaitForWindowExposed(w.get()));
            canvas->grab();
            w->command(edges)->trigger();
            canvas->grab(); // le calcul part
            QVERIFY(canvas->pictureLate());
            canvas->session()->markSaved(QStringLiteral("x.png"));
            if (window) w.reset();
            else w->command(QStringLiteral("file.close"))->trigger();
            QTest::qWait(20);
        }
    }

    // Des positions plus nombreuses que ce que le trait suit : la vue se redessine quand même, et le trait a les mêmes pixels
    void lateStroke()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(800, 600, true);
        QTRY_VERIFY(canvas->width() > 100);
        Session* s = canvas->session();
        w.command(QStringLiteral("image.mode.bits16"))->trigger(); // en 8 bits, le tramage change à chaque trait
        w.setTool(Tool::Brush);
        w.tools().brush.size = 30;
        w.tools().brush.smoothing.enabled = false; // même à 0, il finit l'arc en attente quand la machine tarde
        struct Slow : QObject {
            int paints = 0, wait = 0;
            bool eventFilter(QObject*, QEvent* e) override
            {
                if (e->type() == QEvent::Paint) ++paints;
                if (e->type() == QEvent::MouseMove && wait) QThread::msleep(static_cast<unsigned long>(wait));
                return false;
            }
        } slow;
        canvas->installEventFilter(&slow);
        QImage wanted;
        for (const bool late : {false, true}) {
            const auto at = [&](int i) { return canvas->fromDoc({60.0 + i * 11, 300 + 200 * std::sin(i / 6.0)}); };
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(0).toPoint());
            QCoreApplication::processEvents();
            slow.paints = 0;
            slow.wait = late ? 10 : 0;
            for (int i = 1; i <= 60; ++i) {
                const QPointF p = at(i).toPoint();
                QCoreApplication::postEvent(canvas, new QMouseEvent(QEvent::MouseMove, p, canvas->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, Qt::NoModifier));
                if (!late) QCoreApplication::processEvents();
            }
            QCoreApplication::sendPostedEvents(canvas, QEvent::MouseMove); // rien que les positions
            if (late) QVERIFY2(slow.paints >= 3, qPrintable(QString::number(slow.paints)));
            slow.wait = 0;
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(60).toPoint());
            const QImage got = s->render();
            if (!late) wanted = got;
            QCOMPARE(got, wanted);
            s->undo();
            QVERIFY(s->render() != wanted);
        }
    }

    // La boîte, le document ou la fenêtre se ferment pendant un calcul : il s'arrête, et rien n'est montré après
    void livePreviewClosing()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        const auto fill = [](img::Document& d) {
            const int i = d.addLayer("Motif");
            for (int y = 0; y < d.height(); y += 20)
                for (int x = 0; x < d.width(); x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 9), uint8_t(y / 7), uint8_t((x * y) % 256), 255});
            return true;
        };
        enum class How { Dialog, Document, Window };
        for (const char* command : {"filter.noise.median", "filter.distort.displace", "layer.newFilterLayer.noise.median", "smart", "filter.filterGallery"})
            for (const How how : {How::Dialog, How::Document, How::Window}) {
                auto w = std::make_unique<MainWindow>();
                w->show();
                QVERIFY(QTest::qWaitForWindowExposed(w.get()));
                Session* s = w->newDocument(2400, 1800, true)->session();
                s->editLayers(fill, QStringLiteral("Test"));
                const bool smart = QLatin1String(command) == QLatin1String("smart");
                if (smart) w->command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
                const QImage before = s->render();
                const int states = s->history().count();
                bool busy = false;
                QTimer::singleShot(0, w.get(), [&] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([&] { dlg->reject(); });
                    if (auto* source = dlg->findChild<QComboBox*>(QStringLiteral("displaceSource"))) source->setCurrentIndex(lastDocument(source));
                    if (auto* gallery = dlg->findChild<PluginPreview*>(QStringLiteral("galleryPreview"))) {
                        QTRY_VERIFY_WITH_TIMEOUT(gallery->settled(), 60000);
                        gallery->setEffectShown(false);
                        gallery->setParams(img::json::Value(dlg->findChild<QLineEdit*>(QStringLiteral("galleryState"))->text().toStdString()));
                        gallery->setEffectShown(true);
                        busy = !gallery->settled();
                        return;
                    }
                    LivePreview* live = nullptr;
                    QTRY_VERIFY((live = dlg->findChild<LivePreview*>()));
                    for (auto* f : dlg->findChildren<QDoubleSpinBox*>())
                        if (f->isVisible() && f->objectName() != QLatin1String("filterPaneZoom")) {
                            f->setValue(f->value() + 20);
                            break;
                        }
                    QTRY_VERIFY(!live->settled());
                    busy = true;
                });
                w->command(smart ? QStringLiteral("filter.noise.median") : QString::fromLatin1(command))->trigger();
                QVERIFY(busy);
                QCOMPARE(s->render(), before);
                QCOMPARE(s->history().count(), states);
                s->markSaved(QStringLiteral("x.png"));
                if (how == How::Document) w->command(QStringLiteral("file.close"))->trigger();
                if (how == How::Window) w.reset();
                QTest::qWait(20);
            }

        // La session disparaît avant son aperçu, puis l'aperçu avant la fin de son calcul
        auto session = std::make_unique<Session>(img::Document(1600, 1200), QStringLiteral("Nouveau"));
        QVERIFY(session->editLayers(fill, QStringLiteral("Test")));
        auto live = std::make_unique<LivePreview>(nullptr, session.get(), nullptr);
        int shown = 0;
        connect(live.get(), &LivePreview::shown, live.get(), [&] { ++shown; });
        std::atomic<bool> started{false}, release{false};
        const Session::Filter wait = [&](img::Plane&, const img::FilterArea& area, const img::Mask&) {
            started = true;
            while (!release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return static_cast<img::Rect>(area);
        };
        QVERIFY(live->request({wait, {}}));
        QTRY_VERIFY(started.load());
        session.reset();
        release = true;
        QTest::qWait(50);
        QCOMPARE(shown, 0);
        QVERIFY(live->settled());
        QVERIFY(!live->request({wait, {}}));

        session = std::make_unique<Session>(img::Document(1600, 1200), QStringLiteral("Nouveau"));
        QVERIFY(session->editLayers(fill, QStringLiteral("Test")));
        live = std::make_unique<LivePreview>(nullptr, session.get(), nullptr);
        started = release = false;
        std::thread later([&] {
            while (!started) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            release = true;
        });
        const bool asked = live->request({wait, {}});
        if (!asked) started = true;
        live.reset(); // attend la fin du calcul
        QVERIFY(asked && release);
        later.join();
        QTest::qWait(20);
    }

    // Aperçu dans les boîtes de filtre (PhotoCraft #3769) : 100 % centré à l'ouverture, zoom, déplacement, comparaison,
    // repère sur l'image ; la vue du document ne bouge pas
    void filterPane()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(1600, 1200, true);
        Session* s = canvas->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                for (int y = 0; y < 1200; y += 16)
                    for (int x = 0; x < 1600; x += 16) d.layer(i).pixels.fillRect({x, y, 16, 16}, {uint8_t(x / 7), uint8_t(y / 5), uint8_t((x * y) % 256), 255});
                return true;
            },
            QStringLiteral("Test"));
        const QImage before = s->render();
        const double viewZoom = canvas->zoom();
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* pane = dlg->findChild<FilterPane*>();
            auto* well = dlg->findChild<QWidget*>(QStringLiteral("filterPane"));
            QVERIFY(pane && well && well->isVisible());
            QCOMPARE(pane->zoom(), 1.0);
            QCOMPARE(pane->center(), QPointF(800, 600));
            auto* live = dlg->findChild<LivePreview*>(); // l'image dépasse kSmallArea : calcul à part
            QVERIFY(live);
            QTRY_VERIFY(live->settled());
            const QImage filtered = s->render();
            QVERIFY(filtered != before);
            const QPoint mid(well->width() / 2, well->height() / 2);
            const auto shows = [&](const QImage& image) {
                const QImage got = well->grab().toImage();
                const QPointF origin(std::round(well->width() / 2.0 - pane->center().x()), std::round(well->height() / 2.0 - pane->center().y()));
                for (const QPoint d : {QPoint(0, 0), QPoint(-50, 30), QPoint(41, -37)}) {
                    const QColor a = got.pixelColor(mid + d), b = image.pixelColor((mid + d - origin).toPoint());
                    if (std::abs(a.red() - b.red()) > 1 || std::abs(a.green() - b.green()) > 1 || std::abs(a.blue() - b.blue()) > 1) return false;
                }
                return true;
            };
            QVERIFY(shows(filtered));
            // Un réglage changé : l'aperçu suit l'image
            dlg->findChild<QDoubleSpinBox*>()->setValue(25);
            QTRY_VERIFY(s->render() != filtered);
            QTRY_VERIFY(live->settled());
            QVERIFY(shows(s->render()));
            // Case Aperçu tenue : l'image d'avant dans la boîte seulement
            auto* preview = dlg->findChild<QCheckBox*>(QStringLiteral("preview"));
            const QImage strong = s->render();
            QTest::mousePress(preview, Qt::LeftButton, {}, QPoint(6, preview->height() / 2));
            QVERIFY(shows(before));
            QCOMPARE(s->render(), strong);
            QTest::mouseRelease(preview, Qt::LeftButton, {}, QPoint(6, preview->height() / 2));
            QVERIFY(!preview->isChecked());
            QVERIFY(shows(before));
            QCOMPARE(s->render(), before);
            preview->setChecked(true);
            QTRY_COMPARE(s->render(), strong);
            QVERIFY(shows(strong));
            // Un clic centre, glisser déplace, sans sortir de l'image
            QTest::mouseClick(well, Qt::LeftButton, {}, mid + QPoint(40, -20));
            QVERIFY(QLineF(pane->center(), QPointF(840, 580)).length() < 1.5);
            const QPointF from = pane->center();
            QTest::mousePress(well, Qt::LeftButton, {}, mid);
            QTest::mouseMove(well, mid + QPoint(30, 10));
            QTest::mouseRelease(well, Qt::LeftButton, {}, mid + QPoint(30, 10));
            QCOMPARE(pane->center(), from - QPointF(30, 10));
            pane->centerOn({0, 0});
            QCOMPARE(pane->center(), QPointF(well->width() / 2.0, well->height() / 2.0));
            // Zoom : boutons, champ, touches ; un double clic montre toute l'image
            dlg->findChild<QToolButton*>(QStringLiteral("filterPaneIn"))->click();
            QCOMPARE(pane->zoom(), 1.5);
            dlg->findChild<QToolButton*>(QStringLiteral("filterPaneOut"))->click();
            dlg->findChild<QToolButton*>(QStringLiteral("filterPaneOut"))->click();
            QCOMPARE(pane->zoom(), 0.75);
            dlg->findChild<QDoubleSpinBox*>(QStringLiteral("filterPaneZoom"))->setValue(400);
            QCOMPARE(pane->zoom(), 4.0);
            QTest::mouseDClick(well, Qt::LeftButton, {}, mid);
            QVERIFY(pane->zoom() * 1600 <= well->width() + 1 && pane->zoom() < 1);
            QCOMPARE(pane->center(), QPointF(800, 600));
            QTest::qWait(200); // au repos, l'image réduite est composée
            QVERIFY(!well->grab().toImage().isNull());
            // Le repère : un clic sur l'image centre l'aperçu
            pane->setZoom(1);
            const auto global = [&](QPointF doc) { return canvas->mapToGlobal(canvas->fromDoc(doc).toPoint()); };
            imagepick::dragAt(dlg, global({1000, 400}), global({1000, 400}));
            QVERIFY(QLineF(pane->center(), QPointF(1000, 400)).length() < 1.5 / viewZoom);
            QCOMPARE(canvas->zoom(), viewZoom);
            if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) dlg->grab().save(dir + "/apercu-flou-gaussien.png");
            seen = true;
        });
        w.command(QStringLiteral("filter.blur.gaussianBlur"))->trigger();
        QVERIFY(seen);
        QCOMPARE(s->render(), before);
        // Un réglage d'image garde le seul aperçu sur l'image
        seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            seen = !dlg->findChild<FilterPane*>();
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QVERIFY(seen);
    }

    // Fermer la boîte n'attend pas un aperçu qui lit toute l'image ; un réglage changé abandonne l'ancien calcul
    void galleryPreviewCancel()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(400, 300, true)->session();
        std::atomic<bool> started{false}, aborted{false};
        PluginPreview::Process process;
        process.overlap = [](const img::json::Value&) { return 1 << 20; };
        process.apply = [&](img::FloatImage&, const img::Rect&, const img::json::Value&) {
            const auto abandoned = qScopeGuard([&] { aborted = std::uncaught_exceptions() > 0; });
            started = true;
            for (int i = 0; i < 20000; ++i) {
                img::cancellationPoint();
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        QElapsedTimer clock;
        {
            PluginPreview view(s, process);
            view.resize(300, 200);
            view.show();
            view.setParams(img::json::Value("a"));
            QTRY_VERIFY(started.load());
            clock.start();
            view.stop();
            QTRY_VERIFY(aborted.load());
            started = false;
            view.setParams(img::json::Value("b"));
            QTest::qWait(150);
            QVERIFY(!started);
        }
        {
            PluginPreview view(s, process);
            view.resize(300, 200);
            view.show();
            aborted = false;
            view.setParams(img::json::Value("a"));
            QTRY_VERIFY(started.load());
        }
        QVERIFY(aborted);
        QVERIFY(clock.elapsed() < 10000);
    }

    // Galerie de filtres : Espace et Ctrl ou Alt zooment le temps d'un clic ou d'un glissement, Espace seul déplace
    void galleryTemporaryZoom()
    {
        QSettings().remove(QStringLiteral("filter/gallery"));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(3000, 2000, true);
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { dlg->reject(); });
            auto* view = dlg->findChild<PluginPreview*>(QStringLiteral("galleryPreview"));
            QVERIFY(view);
            QTest::mouseMove(view, view->rect().center());
            view->setFocus();
            view->zoomTo(1);
            const QPoint at(view->width() / 3, view->height() / 3);
            QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, at);
            QCOMPARE(view->zoom(), 1.0);
            QTest::keyPress(view, Qt::Key_Space);
            QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, at);
            QCOMPARE(view->zoom(), CanvasWidget::nextZoomStop(1, true));
            QTest::mouseClick(view, Qt::LeftButton, Qt::AltModifier, at);
            QCOMPARE(view->zoom(), 1.0);
            QTest::mouseClick(view, Qt::LeftButton, Qt::AltModifier, at);
            QCOMPARE(view->zoom(), CanvasWidget::nextZoomStop(1, false));
            view->zoomTo(1);
            // Glisser vers la droite zoome en continu
            QTest::mousePress(view, Qt::LeftButton, Qt::ControlModifier, at);
            QTest::mouseMove(view, at + QPoint(150, 0));
            QTest::mouseRelease(view, Qt::LeftButton, Qt::ControlModifier, at + QPoint(150, 0));
            QVERIFY(std::abs(view->zoom() - 2) < 0.05);
            // Espace seul déplace ; relâché, Ctrl+clic ne zoome plus
            QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, at);
            QVERIFY(std::abs(view->zoom() - 2) < 0.05);
            QTest::keyRelease(view, Qt::Key_Space);
            QTest::mouseClick(view, Qt::LeftButton, Qt::ControlModifier, at);
            QVERIFY(std::abs(view->zoom() - 2) < 0.05);
            seen = true;
        });
        w.command(QStringLiteral("filter.filterGallery"))->trigger();
        QVERIFY(seen);
    }

    void galleryMenus()
    {
        QSettings settings;
        const auto initial = Preferences::load();
        const auto galleryKey = QStringLiteral("filter/gallery");
        const auto chromeKey = QStringLiteral("filter/galleryPreset/chrome");
        const auto previous = settings.value(galleryKey), preset = settings.value(chromeKey);
        const auto restore = qScopeGuard([&] {
            restorePreferences(initial);
            if (previous.isValid()) settings.setValue(galleryKey, previous);
            else settings.remove(galleryKey);
            if (preset.isValid()) settings.setValue(chromeKey, preset);
            else settings.remove(chromeKey);
        });
        settings.remove(QStringLiteral("prefs/galleryMenus"));
        settings.remove(chromeKey);
        const auto stack = QStringLiteral("1#grain;intensity=70|stamp;smoothness=4");
        settings.setValue(galleryKey, stack);
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const auto change = [&](bool enabled, bool accept) {
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (accept) d->accept(); else d->reject(); });
                auto* option = d->findChild<QCheckBox*>("prefGalleryMenus");
                QVERIFY(option && option->isEnabled() && option->isVisible());
                option->setChecked(enabled);
                shown = true;
            });
            w.command(QStringLiteral("edit.preferences.plugIns"))->trigger();
            QVERIFY(shown);
        };
        const auto count = [&] {
            int n = 0;
            for (auto* a : w.findChildren<QAction*>())
                if (a->isVisible() && a->objectName().startsWith(QStringLiteral("filter.gallery."))) ++n;
            return n;
        };
        QCOMPARE(count(), 0);
        change(true, false);
        QCOMPARE(count(), 0);
        QVERIFY(!Preferences::load().galleryMenus);
        change(true, true);
        QVERIFY(Preferences::load().galleryMenus);
        QCOMPARE(count(), 47);
        auto* chrome = w.findChild<QAction*>("filter.gallery.chrome");
        auto* glass = w.findChild<QAction*>("filter.gallery.glass");
        auto* edges = w.findChild<QAction*>("filter.gallery.glowingEdges");
        QVERIFY(chrome && glass && edges && !chrome->isEnabled());
        QCOMPARE(glass->parent(), w.command(QStringLiteral("filter.distort.displace"))->parent());
        QCOMPARE(edges->parent(), w.command(QStringLiteral("filter.stylize.emboss"))->parent());
        auto* s = w.newDocument(120, 80, true)->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Texture");
            d.layer(layer).pixels.fillRect({0, 0, 120, 80}, {128, 128, 128, 255});
            d.layer(layer).pixels.fillRect({40, 0, 60, 80}, {248, 210, 100, 255});
            return true;
        }, QStringLiteral("Motif"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(chrome->isEnabled());
        const auto open = [&](QAction* action, bool direct, bool apply) {
            bool shown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(d);
                const auto close = qScopeGuard([&] { if (apply) d->accept(); else d->reject(); });
                auto* effects = d->findChild<QListWidget*>("galleryEffects");
                QVERIFY(effects);
                QCOMPARE(effects->count(), direct ? 1 : 2);
                if (direct) {
                    auto* detail = d->findChild<QSpinBox*>("gallery_detail");
                    QVERIFY(detail);
                    if (apply) detail->setValue(8);
                    else QCOMPARE(detail->value(), 8);
                }
                shown = true;
            });
            action->trigger();
            QVERIFY(shown);
        };
        open(chrome, true, true);
        const auto& smart = s->doc().layer(s->doc().active()).smart;
        QVERIFY(smart && smart->filters.size() == 1);
        QCOMPARE(QString::fromStdString(smart->filters.front().command), QStringLiteral("filter.filterGallery"));
        QCOMPARE(QString::fromStdString(smart->filters.front().name), QStringLiteral("Chrome"));
        QCOMPARE(settings.value(galleryKey).toString(), stack);
        open(chrome, true, false);
        open(w.command(QStringLiteral("filter.filterGallery")), false, false);
        change(false, true);
        QCOMPARE(count(), 0);
        change(true, true);
        QCOMPARE(count(), 47);
        QVERIFY(chrome->isEnabled());
    }

    void galleryTexture()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QSettings settings;
        const QString key = QStringLiteral("filter/gallery");
        const auto old = settings.value(key);
        const auto restore = qScopeGuard([&] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
            if (old.isValid()) settings.setValue(key, old);
            else settings.remove(key);
        });
        settings.remove(key);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("relief été.png"));
        const auto psdPath = dir.filePath(QStringLiteral("texture.psd"));
        img::Document source(7, 11);
        const int index = source.addLayer("Texture");
        source.layer(index).pixels.fillRect({0, 0, 7, 11}, {255, 255, 255, 255});
        source.layer(index).pixels.fillRect({2, 0, 3, 11}, {0, 0, 0, 255});
        QString why;
        QVERIFY2(psdfiles::write(psdPath, source, why, nullptr, true), qPrintable(why));
        QImage tile(640, 160, QImage::Format_RGBA8888);
        for (int y = 0; y < tile.height(); ++y)
            for (int x = 0; x < tile.width(); ++x)
                tile.setPixelColor(x, y, QColor(x % 256, (y * 17) % 256, (x + y) % 256, x < 10 ? 0 : 255));
        QVERIFY(tile.save(path));

        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 80, true);
        auto* s = canvas->session();
        s->editLayers([](img::Document& d) {
            const int layer = d.addLayer("Gris");
            d.layer(layer).pixels.fillRect({0, 0, 120, 80}, {128, 128, 128, 255});
            return true;
        }, QStringLiteral("Fond"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        const int layer = s->doc().active();
        const auto before = s->render();
        QString encoded;
        QTimer::singleShot(0, &w, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const auto close = qScopeGuard([&] { if (dialog->isVisible()) dialog->reject(); });
            auto* box = dialog->findChild<QComboBox*>("galleryFilter");
            QVERIFY(box);
            box->setCurrentText(QStringLiteral("Placage de texture"));
            emit box->activated(box->currentIndex());
            auto* choice = dialog->findChild<QComboBox*>("gallery_texture");
            auto* button = dialog->findChild<QPushButton*>("galleryLoadTexture");
            auto* field = dialog->findChild<QLineEdit*>("galleryState");
            auto* fallback = dialog->findChild<QLabel*>("galleryTextureFallback");
            QVERIFY(button && choice && field && fallback && fallback->isHidden());
            QCOMPARE(choice->count(), 4);
            const auto selectFile = [&](const QString& file) {
                QTimer::singleShot(0, dialog, [file] {
                    auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                    QVERIFY(picker);
                    QTimer::singleShot(3000, picker, &QDialog::reject);
                    auto* edit = picker->findChild<QLineEdit*>("fileNameEdit");
                    QVERIFY(edit);
                    edit->setText(file);
                    QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                });
                button->click();
            };
            selectFile(psdPath);
            QVERIFY(field->text().contains(";surface=7,11,"));
            selectFile(path);
            QCOMPARE(choice->count(), 5);
            QCOMPARE(choice->currentIndex(), 4);
            QVERIFY(!choice->itemIcon(4).isNull());
            QVERIFY(!fallback->isHidden() && fallback->text().contains(choice->itemText(2)));
            encoded = field->text();
            QVERIFY(encoded.size() > 65536 && encoded.contains(";surface=512,128,") && !encoded.contains(path));
            choice->setCurrentIndex(2);
            QVERIFY(!field->text().contains(";surface=") && fallback->isHidden());
            choice->setCurrentIndex(4);
            QCOMPARE(field->text(), encoded);
            choice->setCurrentIndex(1);
            choice->setCurrentIndex(4);
            QVERIFY(fallback->text().contains(choice->itemText(1)));
            encoded = field->text();
            QTimer::singleShot(0, dialog, [] {
                if (auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget())) picker->reject();
            });
            button->click();
            QCOMPARE(field->text(), encoded);
            dialog->accept();
        });
        w.command(QStringLiteral("filter.filterGallery"))->trigger();
        QCOMPARE(settings.value(key).toString(), encoded);
        const auto result = s->render();
        QVERIFY(result != before);
        QVERIFY(QFile::remove(path));
        QVERIFY(QFile::remove(psdPath));
        settings.remove(key);
        for (const auto* suffix : {"imagine", "psd", "psb"}) {
            const auto output = dir.filePath(QStringLiteral("relief.") + QLatin1String(suffix));
            if (QLatin1String(suffix) == QStringLiteral("imagine")) QVERIFY(w.writeFile(canvas, output));
            else QVERIFY2(psdfiles::write(output, s->doc(), why, nullptr, true), qPrintable(why));
            QVERIFY(w.openFile(output));
            auto* reopened = w.currentSession();
            const auto& active = reopened->doc().layer(layer);
            QVERIFY(active.smart && active.smart->filters.size() == 1 && active.smart->filters.front().fn);
            const auto& values = active.smart->filters.front().values;
            QVERIFY(std::find(values.begin(), values.end(), "l:" + encoded.toStdString()) != values.end());
            QCOMPARE(reopened->render(), result);
            reopened->markSaved(output);
        }
    }

    void galleryLinkedTexture()
    {
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        QSettings settings;
        const auto key = QStringLiteral("filter/gallery");
        const auto old = settings.value(key);
        const auto restore = qScopeGuard([&] {
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
            if (old.isValid()) settings.setValue(key, old);
            else settings.remove(key);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = dir.filePath(QStringLiteral("lien.psd"));
        const auto texture = dir.filePath(QStringLiteral("copie.png"));
        QImage tile(8, 8, QImage::Format_RGB32);
        tile.fill(Qt::black);
        for (int i = 0; i < 8; ++i) tile.setPixelColor(i, i, Qt::white);
        QVERIFY(tile.save(texture));

        img::Document contents(36, 24), doc(36, 24);
        contents.addLayer("Source");
        contents.layer(0).pixels.fillRect({0, 0, 36, 24}, {128, 128, 128, 255});
        auto placed = img::smartLayerFromDocument(contents, "Papier", "papier.imagine");
        auto effect = img::gallery::makeEffect(img::gallery::find("texturizer"));
        effect.set("relief", 7);
        img::SmartFilter filter;
        filter.command = "filter.filterGallery";
        filter.values = {"-", "l:0#" + img::gallery::encode({effect})};
        auto item = img::psd::filterToItem(filter);
        QVERIFY(item && item->obj("Fltr"));
        auto fx = *item->obj("Fltr");
        img::psd::Value link;
        link.type = img::psd::Value::Type::Path;
        link.raw = {'t', 'x', 't', 'u', 38, 0, 0, 0, 13, 0, 0, 0, 'C', 0, ':', 0, 92, 0, 'T', 0, 'i', 0,
                    's', 0, 's', 0, 'u', 0, '.', 0, 'p', 0, 's', 0, 'd', 0, 0, 0};
        fx.set("TxtT", link);
        item->set("Fltr", img::psd::Value::obj(fx));
        QVERIFY(img::editSmartFilters(placed, doc.bounds(), [&](img::SmartObject& sm) {
            sm.filters.push_back(img::psd::filterFromItem(*item));
        }));
        doc.restore({placed}, 0);
        QString error;
        QVERIFY2(psdfiles::write(path, doc, error, nullptr, true), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        const auto smart = [&] { return s->doc().layer(0).smart; };
        QVERIFY(smart() && smart()->filters.size() == 1);
        const auto original = smart()->filters[0].values;
        const auto before = s->render();
        const int position = s->history().index();
        for (int step = 0; step < 3; ++step) {
            bool pickerShown = false, galleryShown = false;
            QTimer::singleShot(0, &w, [&] {
                auto* picker = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
                QVERIFY(picker);
                pickerShown = true;
                QTimer::singleShot(3000, picker, &QDialog::reject);
                QVERIFY(picker->windowTitle().contains(QStringLiteral("Tissu.psd")));
                QVERIFY(!picker->windowTitle().contains(QStringLiteral("C:")));
                auto* edit = picker->findChild<QLineEdit*>("fileNameEdit");
                QVERIFY(edit && edit->text().isEmpty());
                if (step == 0) return picker->reject();
                edit->setText(texture);
                QMetaObject::invokeMethod(picker, "accept", Qt::QueuedConnection);
                // La galerie peut tarder à s’ouvrir dans une construction --sanitize
                auto* waiting = new QTimer(&w);
                QObject::connect(waiting, &QTimer::timeout, &w, [&, waiting, tries = 0]() mutable {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if ((!dlg || !dlg->findChild<QSpinBox*>("gallery_relief")) && ++tries < 500) return;
                    waiting->stop();
                    waiting->deleteLater();
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                    galleryShown = true;
                    auto* relief = dlg->findChild<QSpinBox*>("gallery_relief");
                    auto* surface = dlg->findChild<QComboBox*>("gallery_texture");
                    QVERIFY(relief && surface);
                    QCOMPARE(relief->value(), 7);
                    QCOMPARE(surface->currentIndex(), 4);
                    if (step == 2) dlg->accept();
                });
                waiting->start(40);
            });
            w.editSmartFilter(0, 0);
            QVERIFY(pickerShown && galleryShown == (step != 0));
            if (step < 2) {
                QCOMPARE(s->history().index(), position);
                QCOMPARE(s->render(), before);
                QVERIFY(smart()->filters[0].values == original);
            }
        }
        QCOMPARE(s->history().index(), position + 1);
        const auto after = s->render();
        QVERIFY(after != before);
        const auto stack = img::gallery::recorded(smart()->filters[0].values);
        QVERIFY(stack.size() == 1 && stack[0].texture() && stack[0].texture()->w == 8);
        QVERIFY(QFile::remove(texture));
        s->undo();
        QVERIFY(smart()->filters[0].values == original);
        QCOMPARE(s->render(), before);
        s->redo();
        QCOMPARE(s->render(), after);
        const auto copy = dir.filePath(QStringLiteral("incorporée.psb"));
        QVERIFY2(psdfiles::write(copy, s->doc(), error, nullptr, true), qPrintable(error));
        QVERIFY(w.openFile(copy));
        QCOMPARE(w.currentSession()->render(), after);
    }

    void filterOnTextLayer()
    {
        MainWindow w;
        Session* s = w.newDocument(80, 40, true)->session();
        img::TextContent t;
        t.text = "Test";
        t.size = 20;
        t.m = {1, 0, 0, 1, 10, 30};
        s->setActiveLayer(s->newTextLayer(t));
        s->commitText(QStringLiteral("Texte"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto answer = [&w](const QString& label) {
            QTimer::singleShot(0, &w, [label] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                QVERIFY(box);
                const auto buttons = box->buttons();
                for (QAbstractButton* b : buttons)
                    if (b->text() == label) return b->click();
                box->reject();
            });
        };
        const auto text = [&] { return s->doc().activeLayer()->text != nullptr; };
        // Les réglages sont grisés, les filtres actifs : ils proposent de pixelliser (PhotoCraft, rasterize_prompt)
        QVERIFY(text() && !cmd("image.adjustments.levels")->isEnabled() && cmd("filter.stylize.findEdges")->isEnabled());
        const int before = s->history().index();
        answer({});
        cmd("filter.stylize.findEdges")->trigger();
        QVERIFY(text());
        QCOMPARE(s->history().index(), before);
        answer(QStringLiteral("Pixelliser"));
        cmd("filter.stylize.findEdges")->trigger();
        QVERIFY(!text());
        QCOMPARE(s->history().index(), before + 2); // deux états, comme PhotoCraft
        const QImage filtered = s->render();
        s->undo();
        s->undo();
        // Dernier filtre : sans question, en une seule étape (PhotoCraft #30213)
        QVERIFY(text() && cmd("filter.lastFilter")->isEnabled());
        cmd("filter.lastFilter")->trigger();
        QVERIFY(!text());
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->render(), filtered);
        s->undo();
        QVERIFY(text());
        answer(QStringLiteral("Convertir en objet dynamique"));
        cmd("filter.stylize.findEdges")->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
    }

    // Calque › Style de calque : les effets du calque sont cochés, même éteints ; ombres : angle et distance au clavier
    void styleMenuMarks()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        QVERIFY(cmd("layer.layerStyle.stroke")->isEnabled() && !cmd("layer.layerStyle.stroke")->isChecked());
        img::Effect e = img::defaultEffect(img::FxKind::Stroke);
        e.enabled = false;
        s->editLayers([&](img::Document& d) { d.layer(d.active()).style = std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {e}}); return true; },
                      QStringLiteral("Style"));
        QVERIFY(cmd("layer.layerStyle.stroke")->isChecked() && !cmd("layer.layerStyle.satin")->isChecked());
        // Boîte annulée : la coche revient à l'état du calque
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>(QStringLiteral("effectAngle")))
                if (f->maximum() == 360) {
                    f->setValue(200);
                    emit f->editingFinished();
                    QCOMPARE(f->value(), -160.0);
                    f->setValue(-200);
                    emit f->editingFinished();
                    QCOMPARE(f->value(), 160.0);
                    f->setValue(180);
                    emit f->editingFinished();
                    QCOMPARE(f->value(), 180.0);
                }
            dlg->reject();
        });
        cmd("layer.layerStyle.satin")->trigger();
        QVERIFY(!cmd("layer.layerStyle.satin")->isChecked() && cmd("layer.layerStyle.stroke")->isChecked());
    }

    // Un calque de remplissage verrouillé : le message vient à la place de la boîte (PhotoCraft 247a141fef)
    // Remplir : refusé avec plusieurs calques choisis, sauf vers un masque ou une couche (PhotoCraft #27902)
    void fillRefusedWithSeveralLayers()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        const int a = s->doc().active();
        s->addLayer();
        const int b = s->doc().active();
        QAction* fill = w.command(QStringLiteral("edit.fill"));
        const auto opens = [&] {
            bool opened = false;
            QTimer::singleShot(0, &w, [&opened] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    opened = dlg->windowTitle() == QStringLiteral("Remplir");
                    dlg->reject();
                }
            });
            fill->trigger();
            QApplication::processEvents();
            return opened;
        };
        QTRY_VERIFY(fill->isEnabled());
        QVERIFY(opens());
        s->setLayerSelection({a, b}, b);
        QTRY_VERIFY(!fill->isEnabled());
        const int states = s->history().count();
        QVERIFY(!opens());
        // Même si l'état grisé n'a pas encore suivi
        fill->setEnabled(true);
        QVERIFY(!opens());
        QCOMPARE(s->history().count(), states);
        QVERIFY(img::contentBounds(s->doc().layer(b)).empty());
        // Le masque du calque actif reste une cible
        s->setActiveLayer(b);
        QVERIFY(s->addMask(Session::MaskKind::RevealAll));
        s->setLayerSelection({a, b}, b);
        s->setEditingMask(true);
        QTRY_VERIFY(fill->isEnabled());
        QVERIFY(opens());
        s->setEditingMask(false);
        QTRY_VERIFY(!fill->isEnabled());
        // Mode Masque : la couche temporaire aussi
        w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
        QTRY_VERIFY(fill->isEnabled());
        w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
        QTRY_VERIFY(!fill->isEnabled());
        s->setActiveLayer(a);
        QTRY_VERIFY(fill->isEnabled());
        // Un groupe n'a pas de pixels ; son masque et une couche se remplissent, et le groupe n'est pas touché (PhotoCraft edits_channel)
        s->newGroup(QStringLiteral("Dossier"));
        QVERIFY(s->doc().activeLayer()->group);
        QTRY_VERIFY(!fill->isEnabled());
        w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
        QTRY_VERIFY(fill->isEnabled());
        QVERIFY(opens());
    }

    void lockedFillAlert()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        img::FillContent f;
        bool seen = false, picker = false;
        const auto open = [&] {
            seen = picker = false;
            QTimer::singleShot(0, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                seen = box && box->text().contains(QStringLiteral("verrouillés"));
                picker = !box && QApplication::activeModalWidget();
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
            });
            w.command(QStringLiteral("layer.layerContentOptions"))->trigger();
        };
        const auto lock = [&] { s->editLayers([](img::Document& d) { d.layer(d.active()).locks = img::LockPixels; return true; }, QStringLiteral("Verrou")); };
        f.kind = img::FillContent::Kind::Pattern;
        s->newFillLayer(f, QStringLiteral("Motif 1"), QStringLiteral("Motif"));
        lock();
        open();
        QVERIFY(seen);
        // Une couleur unie n'a pas de pixels à garder : sa boîte s'ouvre (PhotoCraft #27159)
        f.kind = img::FillContent::Kind::Solid;
        s->newFillLayer(f, QStringLiteral("Couleur 1"), QStringLiteral("Couleur"));
        lock();
        open();
        QVERIFY(!seen && picker);
    }

    void adjustHiddenOrEmpty()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        s->addLayer();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        static const char* ids[] = {"image.adjustments.hueSaturation", "image.adjustments.colorLookup", "image.adjustments.channelMixer",
                                    "image.adjustments.brightnessContrast", "image.adjustments.blackWhite"};
        const auto index = s->history().index();
        for (const char* id : ids) {
            QVERIFY(cmd(id)->isEnabled());
            bool seen = false;
            QTimer::singleShot(0, &w, [&seen] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    seen = box->text().contains(QStringLiteral("est vide"));
                    box->accept();
                } else if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->reject();
            });
            cmd(id)->trigger();
            QVERIFY2(seen, id);
            QCOMPARE(s->history().index(), index);
        }
        // Sur un masque de calque, Luminosité/Contraste et Noir et blanc restent disponibles.
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(true);
        for (const char* id : ids) QCOMPARE(cmd(id)->isEnabled(), id == ids[3] || id == ids[4]);
        s->setEditingMask(false);
        s->setLayerVisible(s->doc().active(), false);
        for (const char* id : ids) QVERIFY(!cmd(id)->isEnabled());
        QVERIFY(cmd("image.adjustments.levels")->isEnabled());
    }

    void psdSmartAdjustments()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        img::Document contents(36, 24), doc(36, 24);
        contents.addLayer("Source");
        for (int x = 0; x < 36; ++x)
            contents.layer(0).pixels.fillRect({x, 0, 1, 24}, {uint8_t(7 * x), uint8_t(230 - 5 * x), uint8_t(68 + x), 255});
        img::Layer placed = img::smartLayerFromDocument(contents, "Couleurs", "couleurs.imagine");
        img::Adjustment levels{.kind = img::Adjustment::Kind::Levels};
        levels.levelsMaster = {12 / 255.f, 230 / 255.f, 1.4f, 0, 1};
        img::Adjustment curves{.kind = img::Adjustment::Kind::Curves};
        curves.curveMaster = {{0, 0}, {65 / 255.f, 115 / 255.f}, {1, 1}};
        img::Adjustment hue{.kind = img::Adjustment::Kind::HueSaturation};
        hue.hue = 15;
        hue.saturation = 24;
        const std::array<std::string, 5> commands{"image.adjustments.levels", "image.adjustments.curves", "image.adjustments.hueSaturation",
                                                 "image.adjustments.invert", "image.adjustments.shadowsHighlights"};
        QVERIFY(img::editSmartFilters(placed, doc.bounds(), [&](img::SmartObject& sm) {
            for (const auto& command : commands) sm.filters.emplace_back().command = command;
            sm.filters[0].values = {"-", img::smartAdjustmentValue(levels)};
            sm.filters[1].values = {"-", img::smartAdjustmentValue(curves)};
            sm.filters[2].values = {"-", img::smartAdjustmentValue(hue)};
        }));
        doc.restore({placed}, 0);
        const QString path = dir.filePath(QStringLiteral("réglages.psd"));
        QString error;
        QVERIFY2(psdfiles::write(path, doc, error, nullptr, true), qPrintable(error));
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.openFile(path));
        Session* s = w.currentSession();
        const auto smart = [&] { return s->doc().layer(0).smart; };
        QVERIFY(smart() && smart()->filters.size() == commands.size());
        for (size_t i = 0; i < commands.size(); ++i) {
            QCOMPARE(smart()->filters[i].command, commands[i]);
            QVERIFY(smart()->filters[i].fn);
            QVERIFY(!smart()->filters[i].name.empty());
        }
        const auto image = s->render();
        for (int i = 0; i < int(commands.size()); ++i) {
            w.setSmartFilterVisible(0, i, false);
            QVERIFY(s->render() != image);
            w.setSmartFilterVisible(0, i, true);
            QCOMPARE(s->render(), image);
        }
        // Un filtre sans calcul possible ne s'active pas, ni par la ligne ni avec toute la pile
        {
            const auto before = smart();
            auto kept = std::make_shared<img::SmartObject>(*before);
            kept->filters[0].command = "psd.unsupportedFilter";
            kept->filters[0].visible = false;
            s->doc().layer(0).smart = kept;
            const int states = s->history().count();
            QSignalSpy refused(s, &Session::refused);
            w.setSmartFilterVisible(0, 0, true);
            QVERIFY(!smart()->filters[0].visible);
            auto off = std::make_shared<img::SmartObject>(*kept);
            off->filters[0].visible = true;
            off->filtersEnabled = false;
            s->doc().layer(0).smart = off;
            w.setSmartFilterVisible(0, -1, true);
            QVERIFY(!smart()->filtersEnabled);
            QCOMPARE(refused.count(), 2);
            QCOMPARE(s->history().count(), states);
            s->doc().layer(0).smart = before;
        }
        // Objet dynamique masqué : les transformations sont grisées (PhotoCraft #25398)
        QAction* free = w.command(QStringLiteral("edit.freeTransform"));
        QTRY_VERIFY(free->isEnabled());
        s->setLayerVisible(0, false);
        QTRY_VERIFY(!free->isEnabled() && !w.command(QStringLiteral("edit.transform.flipHorizontal"))->isEnabled());
        s->setLayerVisible(0, true);
        QTRY_VERIFY(free->isEnabled());
        QTimer::singleShot(20, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto* gamma = dlg->findChild<QDoubleSpinBox*>();
            QVERIFY(gamma);
            QCOMPARE(gamma->value(), 1.4);
            gamma->setValue(0.7);
            dlg->accept();
        });
        w.editSmartFilter(0, 0);
        QVERIFY(s->render() != image);
        s->undo();
        QCOMPARE(s->render(), image);
        // Une quantité autre que celle du descripteur PSD sans options reste éditable dans Imagine.
        QTimer::singleShot(20, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
            auto fields = dlg->findChildren<QDoubleSpinBox*>();
            QCOMPARE(fields.size(), 10);
            QCOMPARE(fields.front()->value(), 35.0);
            fields.front()->setValue(75);
            fields[4]->setValue(12);
            dlg->accept();
        });
        w.editSmartFilter(0, 4);
        const auto edited = s->render();
        QVERIFY(edited != image);
        QVERIFY(img::recordedAdjustmentFilter(smart()->filters[4]));
        const auto native = dir.filePath(QStringLiteral("réglages.imagine"));
        QVERIFY2(s->writeNative(native, error), qPrintable(error));
        QVERIFY(w.openFile(native));
        s = w.currentSession();
        w.setSmartFilterVisible(0, 4, false);
        QVERIFY(s->render() != edited);
        w.setSmartFilterVisible(0, 4, true);
        QCOMPARE(s->render(), edited);
    }

    void smartAdjustments()
    {
        // Image › Réglages sur un objet dynamique : un filtre dynamique refait à chaque rendu (PhotoCraft
        // adjust_as_smart_filter) ; sa boîte repart du réglage gardé
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(40, 30, true)->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Gris");
                d.layer(i).pixels.fillRect({0, 0, 40, 30}, {100, 100, 100, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        QVERIFY(active().smart);
        QVERIFY(cmd("image.adjustments.invert")->isEnabled() && cmd("image.adjustments.posterize")->isEnabled());

        // Négatif, sans boîte
        cmd("image.adjustments.invert")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(QString::fromStdString(active().smart->filters[0].command), QStringLiteral("image.adjustments.invert"));
        QCOMPARE(QString::fromStdString(active().smart->filters[0].name), QStringLiteral("Négatif"));
        QCOMPARE(active().pixelAt(5, 5).r, 155);
        QVERIFY(active().smart->contents); // le contenu n'a pas changé
        QCOMPARE(active().smart->contents->layer(active().smart->contents->layerCount() - 1).pixelAt(5, 5).r, 100);

        // Isohélie à 2 niveaux : le réglage gardé entier, puis la boîte modifiée en repart
        QTimer::singleShot(0, &w, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                dlg->findChild<QDoubleSpinBox*>()->setValue(2);
                dlg->accept();
            }
        });
        cmd("image.adjustments.posterize")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        const img::SmartFilter post = active().smart->filters[1];
        QVERIFY(std::any_of(post.values.begin(), post.values.end(), [](const std::string& v) { return v.starts_with("x:adj="); }));
        QCOMPARE(active().pixelAt(5, 5).r, 255); // 155 → 255 en deux niveaux
        int shown = 0;
        QTimer::singleShot(0, &w, [&shown] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                shown = static_cast<int>(dlg->findChild<QDoubleSpinBox*>()->value());
                dlg->reject();
            }
        });
        w.editSmartFilter(s->doc().active(), 1);
        QCOMPARE(shown, 2);
        QCOMPARE(active().smart->filters.size(), size_t(2));

        // Calcul perdu (document relu) : il se refait sans boîte d'après le réglage gardé
        const int layer = s->doc().active();
        auto sm = std::make_shared<img::SmartObject>(*active().smart);
        for (img::SmartFilter& f : sm->filters) f.fn = nullptr;
        s->doc().layer(layer).smart = sm;
        w.resolveSmartFilters(s);
        QVERIFY(s->doc().layer(layer).smart->filters[0].fn && s->doc().layer(layer).smart->filters[1].fn);
        QVERIFY(img::editSmartFilters(s->doc().layer(layer), s->doc().bounds(), [](img::SmartObject&) {}));
        QCOMPARE(s->doc().layer(layer).pixelAt(5, 5).r, 255);
    }

    void smartTextures()
    {
        MainWindow w;
        w.resize(1350, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 90, true);
        auto* s = canvas->session();
        const img::Rect box{26, 18, 60, 39};
        s->editLayers([&](img::Document& d) {
            const int layer = d.addLayer("Texture");
            d.layer(layer).pixels.fillRect(box, {40, 50, 90, 255});
            return true;
        }, QStringLiteral("Texture"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
        QVERIFY(active().smart);
        const auto checkPattern = [&] {
            QVERIFY(img::contentBounds(active()) == box);
            img::Layer copy = active();
            QVERIFY(img::transformSmartObject(copy, img::homographyOf(img::Affine::translation(-32, 13))));
            QVERIFY(img::contentBounds(copy) == box.translated(-32, 13));
            for (int y = box.y; y < box.bottom(); ++y)
                for (int x = box.x; x < box.right(); ++x)
                    QVERIFY(copy.pixelAt(x - 32, y + 13) == active().pixelAt(x, y));
        };
        w.tools().foreground = QColor(18, 100, 133);
        w.tools().background = QColor(249, 235, 32);
        const QImage original = s->render();
        for (const char* id : {"filter.render.clouds", "filter.render.differenceClouds"}) {
            cmd(id)->trigger();
            QVERIFY(s->render() != original);
            checkPattern();
            s->undo();
            QCOMPARE(s->render(), original);
        }
        // Chaque clic sur Randomiser remplace la graine, même à la réouverture de la boîte.
        const auto modal = [&](uint32_t expected, bool ok, uint32_t& result, int wavePass = 0) {
            QTimer::singleShot(0, &w, [expected, ok, &result, wavePass] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                QCOMPARE(lastFilterSeed(), std::optional<uint32_t>(expected));
                if (wavePass) {
                    auto* h = dlg->findChild<QSpinBox*>("waveScaleH");
                    auto* v = dlg->findChild<QSpinBox*>("waveScaleV");
                    QVERIFY(h && v);
                    if (wavePass == 1) {
                        h->setValue(45);
                        v->setValue(85);
                    } else {
                        QCOMPARE(h->value(), 45);
                        QCOMPARE(v->value(), 85);
                    }
                }
                QPushButton* button = nullptr;
                for (auto* b : dlg->findChildren<QPushButton*>())
                    if (b->text() == QObject::tr("Randomiser")) button = b;
                QVERIFY(button);
                button->click();
                QVERIFY(lastFilterSeed() && *lastFilterSeed() != expected);
                result = *lastFilterSeed();
                if (ok) dlg->accept();
            });
        };
        const auto seedOf = [](const img::SmartFilter& f) {
            for (const auto& v : f.values)
                if (v.starts_with("x:seed=")) return QString::fromStdString(v.substr(7)).toUInt();
            return 0u;
        };
        const auto override = qScopeGuard([] { setFilterSeedOverride(std::nullopt); });
        uint32_t first = 0, second = 0, cancelled = 0;
        setFilterSeedOverride(0xfedcba98u);
        modal(0xfedcba98u, true, first);
        cmd("filter.render.fibers")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(seedOf(active().smart->filters[0]), first);
        checkPattern();
        const QImage firstImage = s->render();
        w.tools().foreground = QColor(Qt::blue);
        w.tools().background = QColor(Qt::red);
        modal(first, true, second);
        w.editSmartFilter(layer, 0);
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(seedOf(active().smart->filters[0]), second);
        QCOMPARE(w.tools().foreground, QColor(Qt::blue));
        QCOMPARE(w.tools().background, QColor(Qt::red));
        const QImage edited = s->render();
        QVERIFY(edited != firstImage);
        const auto values = active().smart->filters[0].values;
        const int history = s->history().index();
        modal(second, false, cancelled);
        w.editSmartFilter(layer, 0);
        QCOMPARE(s->history().index(), history);
        QCOMPARE(s->render(), edited);
        QVERIFY(active().smart->filters[0].values == values);
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QVERIFY(active().smart->filters.back().values == values);
        QCOMPARE(s->render(), edited);
        s->undo();
        s->undo();
        QCOMPARE(s->render(), firstImage);
        s->redo();
        QCOMPARE(s->render(), edited);
        QTemporaryDir dir;
        const auto saved = dir.filePath(QStringLiteral("fibres.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        QVERIFY(w.openFile(saved));
        s = w.currentSession();
        s->setActiveLayer(layer);
        QVERIFY(active().smart && active().smart->filters[0].fn);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), original);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), edited);
        checkPattern();
        // Une graine invalide dans un ancien fichier ne fait pas échouer la reconstruction.
        auto sm = std::make_shared<img::SmartObject>(*active().smart);
        sm->filters[0].fn = {};
        for (auto& v : sm->filters[0].values)
            if (v.starts_with("x:seed=")) v = "x:seed=oops";
        s->doc().layer(layer).smart = sm;
        w.resolveSmartFilters(s);
        QVERIFY(active().smart->filters[0].fn);
        // Le même bouton renouvelle aussi le motif des ondes enregistrées.
        setFilterSeedOverride(42);
        modal(42, true, first, 1);
        cmd("filter.distort.wave")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QCOMPARE(seedOf(active().smart->filters[1]), first);
        modal(first, true, second, 2);
        w.editSmartFilter(layer, 1);
        QCOMPARE(seedOf(active().smart->filters[1]), second);
    }

    // Sur un grand objet dynamique, un filtre se rend dans un autre fil : le document garde l'état d'avant, puis reçoit exactement
    // le rendu fait sur place. Annuler, refaire, enregistrer, jouer une action ou fermer pendant ce temps attend ce rendu
    void lateSmartFilters()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto open = [&](MainWindow& w, int side) {
            w.resize(1200, 800);
            w.show();
            CanvasWidget* canvas = w.newDocument(side, side, true);
            canvas->session()->editLayers(
                [side](img::Document& d) {
                    const int i = d.addLayer("Motif");
                    for (int y = 0; y < side; y += 9)
                        for (int x = 0; x < side; x += 11) d.layer(i).pixels.fillRect({x, y, 11, 9}, {uint8_t(x / 5), uint8_t(y / 6), uint8_t(x * y % 251), 255});
                    return true;
                },
                QStringLiteral("Test"));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            return canvas;
        };
        const QString more = QStringLiteral("filter.blur.blurMore"), edges = QStringLiteral("filter.stylize.findEdges"), eye = QStringLiteral("layer.smartFilter.disableSmartFilters");
        auto w = std::make_unique<MainWindow>();
        CanvasWidget* canvas = open(*w, 1100);
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
        Session* s = canvas->session();
        const auto label = [&] { return s->history().label(s->history().index()); };
        const auto run = [&](const QString& id) { w->command(id)->trigger(); };
        // Les pixels du calque sont ceux de ses filtres, recalculés ici
        const auto exact = [&] {
            img::Layer again = *s->doc().activeLayer();
            img::renderSmartObject(again);
            const img::Rect r = again.bounds().united(s->doc().activeLayer()->bounds());
            std::vector<uint8_t> a(static_cast<size_t>(r.w) * r.h * 4), b(a.size());
            again.pixels.readRect(r.translated(-again.x, -again.y), a.data(), r.w * 4);
            s->doc().activeLayer()->pixels.readRect(r.translated(-s->doc().activeLayer()->x, -s->doc().activeLayer()->y), b.data(), r.w * 4);
            return a == b;
        };
        const QImage plain = s->render();
        const int start = s->history().index();
        run(more);
        QVERIFY(s->isLate());
        QCOMPARE(s->history().index(), start);
        QCOMPARE(s->render(), plain);
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->smart->filters[0].command), more);
        QVERIFY(exact());
        const QImage blurred = s->render();
        QVERIFY(blurred != plain);
        // Le filtre suivant attend celui d'avant
        run(edges);
        QVERIFY(s->isLate());
        run(QStringLiteral("filter.lastFilter"));
        QVERIFY(s->isLate());
        QCOMPARE(s->history().index(), start + 2);
        s->finishLate();
        QVERIFY(!s->isLate() && exact());
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(3));
        const QImage three = s->render();
        // Annuler, refaire, revenir pendant le calcul
        run(eye);
        QVERIFY(s->isLate());
        run(QStringLiteral("edit.undo"));
        QVERIFY(!s->isLate());
        QCOMPARE(s->render(), three);
        run(QStringLiteral("edit.redo"));
        QCOMPARE(s->render(), plain);
        run(eye);
        s->undo();
        QCOMPARE(s->render(), plain);
        run(eye);
        s->jumpTo(start + 1);
        QCOMPARE(s->render(), blurred);
        // Une touche ou un clic trouve le document d'après ; une touche de modification et le survol n'attendent pas
        run(edges);
        QTest::keyPress(canvas, Qt::Key_Shift);
        QTest::keyRelease(canvas, Qt::Key_Shift);
        QTest::mouseMove(canvas, canvas->rect().center());
        const bool still = s->isLate();
        QTest::keyClick(canvas, Qt::Key_F20);
        QVERIFY(!s->isLate());
        QVERIFY(still || label() == s->history().label(start + 2));
        QCOMPARE(s->history().index(), start + 2);
        w->setTool(Tool::Hand);
        run(eye);
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->rect().center());
        QVERIFY(!s->isLate());
        QCOMPARE(s->history().index(), start + 3);
        s->undo();
        // Opacité d'un filtre : la boîte reste libre, OK attend le dernier réglage sans bloquer
        QTimer::singleShot(0, w.get(), [&] {
            auto* dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            auto* opacity = dlg->findChild<QSpinBox*>(QStringLiteral("smartFilterOpacity"));
            for (int v = 90; v >= 40; v -= 10) {
                opacity->setValue(v);
                QCoreApplication::processEvents();
            }
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
        });
        run(QStringLiteral("layer.smartFilter.blendingOptions"));
        QCOMPARE(s->history().index(), start + 3);
        QCOMPARE(int(s->doc().activeLayer()->smart->filters.back().opacity), (40 * 255 + 50) / 100);
        QVERIFY(exact());
        // Annulée, elle rend l'image d'avant
        const QImage faded = s->render();
        QTimer::singleShot(0, w.get(), [&] {
            auto* dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            dlg->findChild<QSpinBox*>(QStringLiteral("smartFilterOpacity"))->setValue(80);
            QTest::qWait(5);
            dlg->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Cancel)->click();
        });
        run(QStringLiteral("layer.smartFilter.blendingOptions"));
        QCOMPARE(s->render(), faded);
        QCOMPARE(s->history().index(), start + 3);
        // Enregistré pendant le calcul : le fichier a le filtre
        const QString path = dir.filePath(QStringLiteral("filtre.imagine"));
        s->markSaved(path);
        run(more);
        QVERIFY(s->isLate());
        run(QStringLiteral("file.save"));
        QVERIFY(!s->isLate());
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray bytes = saved.readAll();
        img::Document back(1, 1);
        std::string error;
        QVERIFY2(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()), back, error), error.c_str());
        QCOMPARE(back.activeLayer()->smart->filters.size(), size_t(3));
        QImage written(1100, 1100, QImage::Format_RGBA8888_Premultiplied), here = written;
        back.composite(back.bounds(), written.bits(), written.bytesPerLine());
        s->doc().composite(back.bounds(), here.bits(), here.bytesPerLine());
        QVERIFY(written == here);
        // Une action attend chaque étape
        auto* panel = w->findChild<ActionsPanel*>();
        QVERIFY(panel);
        const QImage before = s->render();
        const int from = s->history().index();
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Filtres"}}}});
        panel->select({0, 0, -1});
        panel->startRecording();
        run(edges);
        run(more);
        panel->stop();
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(2));
        s->finishLate();
        const QImage recorded = s->render();
        s->jumpTo(from);
        QCOMPARE(s->render(), before);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(!s->isLate());
        QCOMPARE(s->render(), recorded);
        // Un petit document se calcule sur place
        CanvasWidget* small = open(*w, 400);
        run(more);
        QVERIFY(!small->session()->isLate());
        QCOMPARE(small->session()->doc().activeLayer()->smart->filters.size(), size_t(1));
        // Fermer l'onglet, puis la fenêtre, pendant le calcul
        QPointer<Session> gone = open(*w, 1100)->session();
        run(edges);
        QVERIFY(gone->isLate());
        gone->finishLate();
        gone->markSaved(dir.filePath(QStringLiteral("x.png")));
        run(eye);
        QTimer::singleShot(0, w.get(), [] { // l'état du filtre n'est pas enregistré
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->isVisible())
                    if (auto* no = box->button(QMessageBox::Discard)) no->click();
        });
        run(QStringLiteral("file.close"));
        QTRY_VERIFY(!gone);
        open(*w, 1100);
        run(edges);
        w.reset();
    }

    // Taille, rotation, mode et profondeur d'un grand document : calculés dans un autre fil quand ils durent (PhotoCraft #30071)
    void wholeDocumentApart()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] {
            QSettings().clear();
            Session::wholeWaitMs = wait;
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto w = std::make_unique<MainWindow>();
        w->resize(1200, 800);
        w->show();
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
        const auto open = [&] {
            CanvasWidget* canvas = w->newDocument(900, 700, false);
            canvas->session()->editLayers(
                [](img::Document& d) {
                    const int i = d.addLayer("Motif");
                    for (int y = 0; y < 700; y += 9)
                        for (int x = 0; x < 900; x += 11) d.layer(i).pixels.fillRect({x, y, 11, 9}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 251), 255});
                    return true;
                },
                QStringLiteral("Test"));
            return canvas;
        };
        const auto run = [&](const QString& id) { w->command(id)->trigger(); };
        const auto progress = [&] { return w->findChild<QProgressDialog*>(QStringLiteral("wholeProgress")); };
        const auto same = [](const img::Document& a, const img::Document& b) {
            if (a.bounds() != b.bounds() || !(a.color.format == b.color.format) || a.layerCount() != b.layerCount()) return false;
            for (int i = 0; i < a.layerCount(); ++i) {
                const auto n = static_cast<size_t>(a.color.format.channels());
                std::vector<float> x(static_cast<size_t>(a.width()) * static_cast<size_t>(a.height()) * n), y(x.size());
                img::readNative(a.layer(i).pixels, a.color, a.bounds().translated(-a.layer(i).x, -a.layer(i).y), x.data());
                img::readNative(b.layer(i).pixels, b.color, b.bounds().translated(-b.layer(i).x, -b.layer(i).y), y.data());
                if (x != y) return false;
            }
            return true;
        };
        CanvasWidget* canvas = open();
        Session* s = canvas->session();
        const auto label = [&] { return QString::fromStdString(s->history().label(s->history().index())); };
        const QString lab = QStringLiteral("image.mode.lab"), sixteen = QStringLiteral("image.mode.bits16"), turn = QStringLiteral("image.imageRotation.90cw");
        const img::Document start = s->doc();
        const int first = s->history().index();
        // Le calcul est court : fini avant de rendre la main, sans boîte
        Session::wholeWaitMs = 60000;
        for (const QString& id : {sixteen, lab, turn}) run(id);
        QVERIFY(!s->isLate() && !progress());
        QCOMPARE(s->history().index(), first + 3);
        const img::Document wanted = s->doc();
        QCOMPARE(wanted.bounds(), (img::Rect{0, 0, 700, 900}));
        s->jumpTo(first);
        QVERIFY(same(s->doc(), start));
        // Il dure : le document reste celui d'avant, une boîte le dit, et le résultat est le même au bit près
        Session::wholeWaitMs = 0;
        for (const QString& id : {sixteen, lab, turn}) {
            const img::Document before = s->doc();
            const int at = s->history().index();
            run(id);
            QVERIFY(s->isLate());
            QVERIFY(progress() && progress()->isVisible() && progress()->isModal());
            QVERIFY(same(s->doc(), before));
            QCOMPARE(s->history().index(), at);
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QCOMPARE(s->history().index(), at + 1);
            QTRY_VERIFY(!progress());
        }
        QVERIFY(same(s->doc(), wanted));
        s->jumpTo(first);
        {
            const Session::Later later(s);
            s->resizeImage(1350, 1050, img::Resample::Bicubic);
            QVERIFY(s->isLate());
            s->finishLate();
            const img::Document made = s->doc();
            s->jumpTo(first);
            Session::wholeWaitMs = 60000;
            s->resizeImage(1350, 1050, img::Resample::Bicubic);
            QVERIFY(same(s->doc(), made) && made.width() == 1350);
            s->jumpTo(first);
            Session::wholeWaitMs = 0;
        }
        {
            // Créer des calques d'après un style : de même
            img::LayerStyle style;
            style.items.push_back(img::Effect{});
            s->setLayerStyle(1, style, QStringLiteral("Style"));
            s->setActiveLayer(1);
            img::Document made = s->doc();
            QVERIFY(made.createStyleLayers(1) > 0);
            run(QStringLiteral("layer.layerStyle.createLayer"));
            QVERIFY(s->isLate() && s->doc().layerCount() == 2);
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QVERIFY(same(s->doc(), made) && made.layerCount() > 2);
            s->jumpTo(first);
        }
        // Annuler, de la boîte : le document et son historique sont ceux d'avant
        for (const bool key : {false, true}) {
            const int count = s->history().count();
            QTRY_VERIFY(!progress()); // celle d'avant
            run(lab);
            QVERIFY(progress());
            if (key) QTest::keyClick(progress(), Qt::Key_Escape);
            else progress()->findChild<QPushButton*>()->click();
            QVERIFY(same(s->doc(), start));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QTRY_VERIFY(!progress());
            QCOMPARE(s->history().index(), first);
            QVERIFY(same(s->doc(), start));
            QCOMPARE(s->history().count(), count);
        }
        // La commande suivante, Annuler du menu, attend le résultat
        run(sixteen);
        run(QStringLiteral("edit.undo"));
        QVERIFY(!s->isLate() && same(s->doc(), start));
        QCOMPARE(s->history().index(), first);
        // Un changement venu d'ailleurs pendant le calcul est gardé, et le calcul se refait sur lui
        run(sixteen);
        s->renameLayer(1, QStringLiteral("Autre"));
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(s->history().index(), first + 2);
        QCOMPARE(label(), QStringLiteral("16 bits/couche"));
        QCOMPARE(s->doc().layer(1).name, std::string("Autre"));
        QCOMPARE(s->doc().color.format.sample, img::SampleType::U16);
        // Enregistré pendant le calcul : le fichier a le résultat
        const QString path = dir.filePath(QStringLiteral("mode.imagine"));
        s->markSaved(path);
        run(lab);
        QVERIFY(s->isLate());
        run(QStringLiteral("file.save"));
        QVERIFY(!s->isLate());
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray bytes = saved.readAll();
        img::Document back(1, 1);
        std::string error;
        QVERIFY2(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()), back, error), error.c_str());
        QVERIFY(back.color.format.mode == img::ColorMode::Lab && same(back, s->doc()));
        // Un autre onglet devient actif : le résultat va à son document
        const int at = s->history().index();
        run(turn);
        QVERIFY(s->isLate());
        CanvasWidget* other = open();
        QVERIFY(w->currentCanvas() == other);
        const int theirs = other->session()->history().index();
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(s->history().index(), at + 1);
        QCOMPARE(s->doc().width(), 700);
        QCOMPARE(other->session()->history().index(), theirs);
        QCOMPARE(other->session()->doc().width(), 900);
        // Couleurs indexées : l'aperçu se calcule à part, OK garde son résultat
        s = other->session();
        img::Document indexed = s->doc();
        img::IndexedOptions options;
        options.palette = img::PaletteKind::Selective;
        options.colors = 12;
        options.forced = img::ForcedColors::BlackWhite;
        options.dither = img::DitherKind::Diffusion;
        options.amount = .75f;
        QVERIFY(img::convertToIndexed(indexed, options, "Index", "Fond"));
        for (const bool early : {false, true}) {
            const int before = s->history().index();
            QTimer::singleShot(0, w.get(), [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QSpinBox*>(QStringLiteral("colors"))->setValue(12);
                if (!early) QTRY_VERIFY_WITH_TIMEOUT(s->doc().color.format.mode == img::ColorMode::Indexed, 60000);
                dlg->accept();
            });
            run(QStringLiteral("image.mode.indexedColor"));
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(same(s->doc(), indexed) && s->doc().color.table->colors == indexed.color.table->colors);
            s->undo();
            QCOMPARE(s->doc().color.format.mode, img::ColorMode::Rgb);
        }
        // Fermer l'onglet, puis la fenêtre, pendant le calcul
        QPointer<Session> gone = s;
        s->markSaved(dir.filePath(QStringLiteral("x.png")));
        run(turn);
        QVERIFY(gone->isLate());
        QTimer::singleShot(0, w.get(), [] {
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->isVisible())
                    if (auto* no = box->button(QMessageBox::Discard)) no->click();
        });
        run(QStringLiteral("file.close"));
        QTRY_VERIFY(!gone);
        open();
        run(turn);
        w.reset();
    }

    // Appliquer une image sur un grand document : aperçu et OK calculés dans un autre fil (PhotoCraft #30071)
    void applyImageApart()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([] { QSettings().clear(); });
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(900, 700, false)->session();
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Motif");
                for (int y = 0; y < 700; y += 9)
                    for (int x = 0; x < 900; x += 11) d.layer(i).pixels.fillRect({x, y, 11, 9}, {uint8_t(x / 8), uint8_t(y / 9), uint8_t(x * y % 127), 128});
                img::AlphaChannel half;
                half.name = "Moitié";
                half.plane = img::channelFromSelection(img::Mask::rect(900, 700, {0, 0, 450, 700}));
                d.channels.push_back(std::move(half));
                return img::convertDepth(d, img::SampleType::U16, false, "Fond", "Calque");
            },
            QStringLiteral("Test"));
        const int at = s->history().index();
        const auto values = [&](const img::Plane& p) {
            std::vector<float> v(size_t(900) * 700 * 4);
            img::readNative(p.pixels, s->doc().color, s->doc().bounds().translated(-p.x, -p.y), v.data());
            return v;
        };
        const std::vector<float> before = values(s->doc().layer(1));
        img::Plane wanted = s->doc().layer(1);
        const std::vector<float> weight = img::grayPlane(s->doc(), -1, img::kSourceAlpha, false);
        img::applyImage(wanted, s->doc().color, s->doc().bounds(), {}, img::sourcePlanes(s->doc(), -1, 0, false), 900, {}, .6f, false, &weight);
        QVERIFY(values(wanted) != before);
        // 0 : OK sitôt le dernier réglage ; 1 : une fois l'aperçu montré ; 2 : Aperçu décoché ; 3 : Annuler pendant le calcul
        for (int how = 0; how < 4; ++how) {
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                QVERIFY(dlg);
                dlg->findChild<QSpinBox*>(QStringLiteral("applyOpacity"))->setValue(60);
                auto* channel = dlg->findChild<QComboBox*>(QStringLiteral("channelMaskChannel"));
                dlg->findChild<QCheckBox*>(QStringLiteral("channelMask"))->setChecked(true);
                channel->setCurrentIndex(channel->findText(QStringLiteral("Moitié")));
                QVERIFY(values(s->doc().layer(1)) == before); // rien n'a été calculé ici
                if (how == 1) QTRY_VERIFY(values(s->doc().layer(1)) == values(wanted));
                if (how == 2)
                    for (QCheckBox* box : dlg->findChildren<QCheckBox*>())
                        if (box->text() == QStringLiteral("Aperçu")) box->setChecked(false);
                dlg->findChild<QDialogButtonBox*>()->button(how == 3 ? QDialogButtonBox::Cancel : QDialogButtonBox::Ok)->click();
            });
            w.command(QStringLiteral("image.applyImage"))->trigger();
            QCOMPARE(s->history().index(), how == 3 ? at : at + 1);
            QVERIFY(values(s->doc().layer(1)) == (how == 3 ? before : values(wanted)));
            if (how < 3) s->undo();
            QVERIFY(values(s->doc().layer(1)) == before);
        }
    }

    // Trait sur le masque filtrant d'un grand objet dynamique : les filtres se calculent hors du fil de l'interface, une seule fois.
    // Le document reste celui d'avant le trait jusqu'au résultat, et tout ce qui le lit ou le change trouve le bon
    void lateFilterMask()
    {
        QSettings().clear();
        const auto clean = qScopeGuard([budget = img::smartStageBudget(0)] { // chaque rendu passe par les filtres : aucun résultat gardé
            img::smartStageBudget(budget);
            QSettings().clear();
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // Le filtre attend que gate s'ouvre
        const auto gate = std::make_shared<std::atomic<bool>>(true);
        const auto runs = std::make_shared<std::atomic<int>>(0);
        const auto open = [&](MainWindow& w, int side) {
            CanvasWidget* canvas = w.newDocument(side, side, true);
            Session* s = canvas->session();
            s->editLayers(
                [side](img::Document& d) {
                    const int i = d.addLayer("Motif");
                    for (int y = 0; y < side; y += 9)
                        for (int x = 0; x < side; x += 11) d.layer(i).pixels.fillRect({x, y, 11, 9}, {uint8_t(x / 5), uint8_t(y / 6), uint8_t(x * y % 251), 255});
                    return true;
                },
                QStringLiteral("Test"));
            w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
            s->editSmartFilters(s->doc().active(), QStringLiteral("Filtre"), [&](img::SmartObject& sm) {
                img::SmartFilter f;
                f.command = "filter.test.slow";
                f.fn = [gate, runs](img::Plane& p, const img::FilterArea& area, const img::Mask& sel) {
                    ++*runs;
                    while (!*gate) {
                        img::cancellationPoint();
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                    return img::applyFilter(p, area, sel, false, [](img::FloatImage& px, int, int, int, int) {
                        for (size_t i = 0; i < px.size(); ++i)
                            if (i % 4 != 3) px[i] = 1.f - px[i];
                    });
                };
                sm.filters = {f};
                sm.filterMask = img::LayerMask(255);
            });
            return canvas;
        };
        auto w = std::make_unique<MainWindow>();
        w->resize(1200, 800);
        w->show();
        CanvasWidget* canvas = open(*w, 1100);
        QVERIFY(QTest::qWaitForWindowExposed(w.get()));
        Session* s = canvas->session();
        w->setTool(Tool::Brush);
        w->tools().brush.size = 40;
        w->tools().brush.hardness = 1;
        w->tools().brush.smoothing.enabled = false;
        w->tools().foreground = Qt::black;
        const auto run = [&](const char* id) { w->command(QLatin1String(id))->trigger(); };
        const auto press = [&](CanvasWidget* c, QPoint at) { QTest::mousePress(c, Qt::LeftButton, {}, c->rect().center() + at); };
        const auto stroke = [&](CanvasWidget* c, int row) {
            press(c, {-80, row});
            for (int x = -60; x <= 80; x += 20) QTest::mouseMove(c, c->rect().center() + QPoint(x, row));
            QTest::mouseRelease(c, Qt::LeftButton, {}, c->rect().center() + QPoint(80, row));
        };
        // Le tramage d'un bord change d'un trait à l'autre : deux traits au même endroit ne se comparent pas au niveau près
        const auto openSoon = [&] {
            return std::async(std::launch::async, [gate] {
                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                *gate = true;
            });
        };
        const auto pixels = [&] { return s->doc().activeLayer()->pixels; };
        const auto exact = [&] {
            img::Layer again = *s->doc().activeLayer();
            img::renderSmartObject(again);
            const img::Rect r = s->doc().bounds();
            std::vector<uint8_t> a(static_cast<size_t>(r.w) * r.h * 4), b(a.size());
            again.pixels.readRect(r.translated(-again.x, -again.y), a.data(), r.w * 4);
            s->doc().activeLayer()->pixels.readRect(r.translated(-s->doc().activeLayer()->x, -s->doc().activeLayer()->y), b.data(), r.w * 4);
            return again.x == s->doc().activeLayer()->x && again.y == s->doc().activeLayer()->y && a == b;
        };
        // Les filtres sont prêts avant la fin du trait : il s'applique aussitôt, sans les refaire
        *runs = 0;
        s->setEditingFilterMask(true);
        QCOMPARE(w->tools().foreground, QColor(Qt::white)); // les couleurs des masques
        w->tools().foreground = Qt::black;
        QTRY_COMPARE(int(*runs), 1);
        const QImage plain = s->render();
        const int start = s->history().index();
        QTest::qWait(300);
        stroke(canvas, -60);
        s->finishLate();
        QCOMPARE(s->history().index(), start + 1);
        QImage one = s->render();
        QVERIFY(one != plain);
        const img::TileBuffer before = pixels();
        stroke(canvas, -20);
        QVERIFY(!s->isLate());
        QCOMPARE(s->history().index(), start + 2);
        QCOMPARE(int(*runs), 1);
        int changed = 0;
        for (const auto& [key, t] : before.tiles()) changed += pixels().tile(img::tileKeyX(key), img::tileKeyY(key)) != t.get();
        QVERIFY(changed > 0 && changed < int(before.tiles().size())); // les autres tuiles sont partagées avec l'état d'avant
        QVERIFY(exact());
        s->undo();
        QCOMPARE(s->render(), one);
        s->redo();
        s->undo();
        s->undo();
        QCOMPARE(s->render(), plain);
        // Pendant le trait, l'image suit ; au relâchement, celle d'un rendu entier, au bit près
        const int computed = *runs; // exact() refait aussi les filtres
        press(canvas, {-80, 60});
        for (int x = -60; x <= 40; x += 20) QTest::mouseMove(canvas, canvas->rect().center() + QPoint(x, 60));
        QTRY_VERIFY(s->render() != plain);
        const QImage half = s->render();
        QTest::mouseMove(canvas, canvas->rect().center() + QPoint(80, 60));
        QTRY_VERIFY(s->render() != half);
        QCOMPARE(s->history().index(), start);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->rect().center() + QPoint(80, 60));
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(int(*runs), computed);
        QVERIFY(exact());
        s->undo();
        QCOMPARE(s->render(), plain);
        stroke(canvas, 20); // après un retour, le dosage repart du bon masque
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(exact());
        s->undo();
        // Les autres outils aussi, sur un trait gris qui leur donne des bords à travailler
        QVERIFY(s->setHistorySource(start)); // les formes d'historique : le masque d'avant ce trait
        w->tools().foreground = QColor(128, 128, 128);
        stroke(canvas, 60);
        w->tools().foreground = Qt::black;
        const QImage gray = s->render();
        const auto middle = canvas->toDoc(QPointF(canvas->rect().center()));
        for (const Tool tool : {Tool::Eraser, Tool::Blur, Tool::Sharpen, Tool::Smudge, Tool::Dodge, Tool::Burn, Tool::CloneStamp, Tool::Healing, Tool::SpotHealing,
                                Tool::MixerBrush, Tool::PatternStamp, Tool::HistoryBrush, Tool::ArtHistoryBrush}) {
            const QByteArray name = QByteArray::number(int(tool));
            w->setTool(tool);
            for (const Tool own : {Tool::Blur, Tool::Sharpen, Tool::Smudge}) w->tools().retouchSettings(own).retouch.strength = 1;
            w->tools().clone.slot().source = middle + QPointF(0, -150);
            w->tools().clone.slot().owner = s;
            w->tools().clone.slot().offset.reset();
            w->tools().heal.offset.reset();
            const int before = s->history().index(), filters = *runs;
            press(canvas, {-40, 54});
            for (int k = 1; k <= 6; ++k) QTest::mouseMove(canvas, canvas->rect().center() + QPoint(-40 + 10 * k, 54 + 2 * k));
            QTRY_VERIFY2(s->render() != gray, name);
            QVERIFY2(canvas->isStroking() && s->history().index() == before, name);
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->rect().center() + QPoint(20, 66));
            QVERIFY2(s->history().index() == before + 1 && *runs == filters && exact(), name);
            s->undo();
            QVERIFY2(s->render() == gray, name);
        }
        w->setTool(Tool::Brush);
        s->undo();
        QCOMPARE(s->render(), plain);
        // Filtres pas encore calculés : l'image d'avant reste, l'état arrive avec le résultat
        const auto lateStroke = [&](int row) {
            s->setEditingFilterMask(false);
            *gate = false;
            s->setEditingFilterMask(true);
            stroke(canvas, row);
        };
        lateStroke(-60);
        QVERIFY(s->isLate());
        QCOMPARE(s->history().index(), start);
        QCOMPARE(s->render(), plain);
        QTest::mouseMove(canvas, canvas->rect().center());
        QVERIFY(s->isLate());
        *gate = true;
        QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(QString::fromStdString(s->history().label(start + 1)), QStringLiteral("Pinceau"));
        QVERIFY(exact());
        one = s->render();
        QVERIFY(one != plain);
        s->undo();
        // Prêts en plein trait : l'image rattrape ce qui est déjà peint, sans autre mouvement, puis suit
        *gate = false;
        s->setEditingFilterMask(false);
        s->setEditingFilterMask(true);
        press(canvas, {-80, 60});
        for (int x = -60; x <= 40; x += 20) QTest::mouseMove(canvas, canvas->rect().center() + QPoint(x, 60));
        QTest::qWait(60);
        QCOMPARE(s->render(), plain);
        *gate = true;
        QTRY_VERIFY(s->render() != plain);
        const QImage caught = s->render();
        QVERIFY(canvas->isStroking() && s->history().index() == start);
        QTest::mouseMove(canvas, canvas->rect().center() + QPoint(80, 60));
        QTRY_VERIFY(s->render() != caught);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->rect().center() + QPoint(80, 60));
        QVERIFY(!s->isLate());
        QCOMPARE(s->history().index(), start + 1);
        QVERIFY(exact());
        // Un deuxième trait attend le premier ; chacun a son état
        s->undo();
        lateStroke(-60);
        QVERIFY(s->isLate());
        {
            const auto soon = openSoon();
            stroke(canvas, -20);
        }
        s->finishLate();
        QCOMPARE(s->history().index(), start + 2);
        QVERIFY(exact());
        const QImage two = s->render();
        s->undo();
        one = s->render();
        QVERIFY(exact() && one != plain && one != two);
        // Annuler et refaire pendant le calcul
        lateStroke(-20);
        QVERIFY(s->isLate());
        {
            const auto soon = openSoon();
            run("edit.undo");
        }
        QCOMPARE(s->history().index(), start + 1);
        QCOMPARE(s->render(), one);
        run("edit.redo");
        QVERIFY(exact() && s->render() != one);
        s->undo();
        // Enregistrer pendant le calcul : le trait est dans le fichier
        const QString path = dir.filePath(QStringLiteral("masque.imagine"));
        s->markSaved(path);
        lateStroke(-20);
        QVERIFY(s->isLate());
        {
            const auto soon = openSoon();
            run("file.save");
        }
        QVERIFY(!s->isLate() && !s->isModified());
        QFile saved(path);
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray bytes = saved.readAll();
        img::Document back(1, 1);
        std::string error;
        QVERIFY2(img::decodeDocument(reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()), back, error), error.c_str());
        QImage written(1100, 1100, QImage::Format_RGBA8888_Premultiplied), here = written;
        back.composite(back.bounds(), written.bits(), written.bytesPerLine());
        s->doc().composite(back.bounds(), here.bits(), here.bytesPerLine());
        QVERIFY(written == here);
        QVERIFY(exact() && s->render() != one);
        s->undo();
        // La cible change en plein trait : il finit sur le masque
        *gate = false;
        s->setEditingFilterMask(false);
        s->setEditingFilterMask(true);
        press(canvas, {-80, 40});
        QTest::mouseMove(canvas, canvas->rect().center() + QPoint(40, 40));
        {
            const auto soon = openSoon();
            s->setEditingFilterMask(false);
        }
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, canvas->rect().center() + QPoint(40, 40));
        QVERIFY(!s->isLate() && !s->editingFilterMask());
        QCOMPARE(s->history().index(), start + 2);
        QVERIFY(exact() && s->render() != one);
        s->undo();
        // Une action enregistre un trait après l'autre, et les rejoue de même
        auto* panel = w->findChild<ActionsPanel*>();
        QVERIFY(panel);
        ActionsPanel::setToolRecording(true);
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "Traits"}}}});
        panel->select({0, 0, -1});
        s->setEditingFilterMask(true);
        panel->startRecording();
        stroke(canvas, 0);
        QVERIFY(!s->isLate());
        stroke(canvas, 60);
        QVERIFY(!s->isLate());
        panel->stop();
        QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(2));
        QCOMPARE(s->history().index(), start + 3);
        const QImage recorded = s->render();
        s->jumpTo(start + 1);
        QVERIFY(panel->playAction(0, 0));
        QVERIFY(!s->isLate());
        QCOMPARE(s->render(), recorded); // une action rejoue le tramage enregistré
        QVERIFY(exact());
        // Un objet déplacé depuis son dernier rendu : le trait tombe sous le pointeur
        s->setEditingFilterMask(false);
        s->jumpTo(start);
        s->editLayers(
            [](img::Document& d) {
                d.moveLayerBy(d.active(), 0, 90);
                return true;
            },
            QStringLiteral("Déplacer"));
        s->setEditingFilterMask(true);
        const QPointF centre = canvas->toDoc(canvas->rect().center());
        stroke(canvas, 0);
        s->finishLate();
        QCOMPARE(s->doc().activeLayer()->smart->filterMask->value(int(centre.x()), int(centre.y())), uint8_t(0));
        QVERIFY(exact());
        // Fermer l'onglet puis la fenêtre pendant le calcul
        QPointer<Session> gone = open(*w, 1100)->session();
        *gate = false;
        gone->setEditingFilterMask(true);
        stroke(w->currentCanvas(), 0);
        QVERIFY(gone->isLate());
        QTimer::singleShot(0, w.get(), [] {
            for (QWidget* top : QApplication::topLevelWidgets())
                if (auto* box = qobject_cast<QMessageBox*>(top); box && box->isVisible())
                    if (auto* no = box->button(QMessageBox::Discard)) no->click();
        });
        {
            const auto soon = openSoon();
            run("file.close");
        }
        QTRY_VERIFY(!gone);
        CanvasWidget* last = open(*w, 1100);
        *gate = false;
        last->session()->setEditingFilterMask(true);
        stroke(last, 0);
        QVERIFY(last->session()->isLate());
        w.reset(); // abandonné, sans attendre le filtre
    }

    void smartFilters()
    {
        MainWindow w;
        w.resize(1400, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        CanvasWidget* canvas = w.newDocument(60, 40, true);
        Session* s = canvas->session();
        const auto label = [](Session* x) { return x->history().label(x->history().index()); };
        s->editLayers(
            [](img::Document& d) {
                const int i = d.addLayer("Rouge");
                d.layer(i).pixels.fillRect({10, 10, 20, 12}, {255, 0, 0, 255});
                return true;
            },
            QStringLiteral("Test"));
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto modal = [&](std::function<void(QDialog*)> set, bool ok = true) {
            QTimer::singleShot(0, &w, [set, ok] {
                if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                    if (set) set(dlg);
                    if (ok) dlg->accept();
                    else dlg->reject();
                }
            });
        };
        const auto radius = [](double r) { return [r](QDialog* dlg) { dlg->findChild<QDoubleSpinBox*>()->setValue(r); }; };
        QVERIFY(!cmd("layer.smartFilter.clearSmartFilters")->isEnabled());
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        QVERIFY(active().smart);
        const QImage plain = s->render();
        const int layer = s->doc().active();

        // Sur un objet dynamique, les filtres du menu Filtre et les réglages sont actifs (des filtres dynamiques), sauf
        // Correspondance de la couleur
        QVERIFY(cmd("filter.blur.gaussianBlur")->isEnabled() && cmd("filter.render.clouds")->isEnabled());
        QVERIFY(!cmd("filter.blur.lensBlur")->isEnabled() && cmd("image.adjustments.invert")->isEnabled());
        QVERIFY(!cmd("image.adjustments.matchColor")->isEnabled());

        // Annulé : rien ne change
        modal(radius(3), false);
        cmd("filter.blur.gaussianBlur")->trigger();
        QVERIFY(active().smart->filters.empty());
        QCOMPARE(s->render(), plain);

        // Flou gaussien : un filtre dynamique avec ses réglages et un masque filtrant blanc
        QSettings().setValue(QStringLiteral("filter/gaussianRadius"), 1.0);
        modal(radius(3));
        cmd("filter.blur.gaussianBlur")->trigger();
        QCOMPARE(label(s), QStringLiteral("Flou gaussien"));
        QCOMPARE(active().smart->filters.size(), size_t(1));
        const img::SmartFilter first = active().smart->filters[0];
        QCOMPARE(QString::fromStdString(first.name), QStringLiteral("Flou gaussien"));
        QCOMPARE(QString::fromStdString(first.command), QStringLiteral("filter.blur.gaussianBlur"));
        const auto hasValue = [](const std::vector<std::string>& values, const char* v) { return std::find(values.begin(), values.end(), v) != values.end(); };
        QVERIFY(hasValue(first.values, "s:3"));
        QVERIFY(active().smart->filterMask && active().smart->filterMask->value(0, 0) == 255);
        QVERIFY(active().pixelAt(9, 15).a > 0 && active().pixelAt(9, 15).a < 255); // le bord flou
        const QImage blurred = s->render();
        QVERIFY(blurred != plain);
        QVERIFY(cmd("layer.smartFilter.clearSmartFilters")->isEnabled() && cmd("layer.smartFilter.deleteFilterMask")->isEnabled());

        // Panneau Calques : « Filtres dynamiques » puis le filtre, sous le calque
        auto* panel = w.findChild<LayersPanel*>();
        QVERIFY(panel);
        auto* list = panel->findChild<QListWidget*>();
        QVERIFY(list);
        QCoreApplication::processEvents(); // la liste est refaite après l'événement
        QStringList rows;
        for (int r = 0; r < list->count(); ++r) rows << list->item(r)->text();
        const qsizetype head = rows.indexOf(QStringLiteral("Filtres dynamiques"));
        QVERIFY(head > 0 && rows.value(head - 1) == QStringLiteral("Rouge") && rows.value(head + 1) == QStringLiteral("Flou gaussien"));
        // La liste des filtres se replie, comme celle des effets ; un document ouvert l'a fermée
        const auto shown = [&] {
            QCoreApplication::processEvents();
            return !list->findItems(QStringLiteral("Filtres dynamiques"), Qt::MatchExactly).isEmpty();
        };
        const auto toggle = [&] {
            const QRect row = list->visualItemRect(list->item(static_cast<int>(head) - 1));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(row.right() - 22 - 6, row.center().y()));
        };
        toggle();
        QVERIFY(!shown());
        toggle();
        QVERIFY(shown());
        panel->collapseEffects(s->doc());
        panel->setSession(nullptr);
        panel->setSession(s);
        QVERIFY(!shown());
        toggle();
        QVERIFY(shown());

        // Filtre › Dernier filtre : un deuxième filtre, avec les mêmes réglages
        QVERIFY(cmd("filter.lastFilter")->isEnabled());
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QVERIFY(active().smart->filters[1].values == first.values);
        s->undo();
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(s->render(), blurred);

        // Options de fusion : 50 %, l'image entre les deux
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->windowTitle(), QStringLiteral("Options de fusion (Flou gaussien)"));
            dlg->findChild<QSpinBox*>(QStringLiteral("smartFilterOpacity"))->setValue(50);
        });
        cmd("layer.smartFilter.blendingOptions")->trigger();
        QCOMPARE(active().smart->filters[0].opacity, uint8_t(128));
        const QImage half = s->render();
        QVERIFY(half != blurred && half != plain);
        s->undo();
        QCOMPARE(s->render(), blurred);

        // Désactiver les filtres dynamiques, puis les activer
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QVERIFY(!active().smart->filtersEnabled);
        QCOMPARE(s->render(), plain);
        QCOMPARE(cmd("layer.smartFilter.disableSmartFilters")->text(), QStringLiteral("Activer les filtres dynamiques"));
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), blurred);

        // Masque filtrant : peint en noir, le filtre ne s'applique plus ; désactivé, il revient
        s->setEditingFilterMask(true);
        QVERIFY(s->editingFilterMask() && s->editingMask() && !s->smartFilterTarget());
        s->paintTarget()->pixels.fillRect({0, 0, 60, 40}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        QCOMPARE(active().smart->filterMask->value(9, 15), uint8_t(0));
        QCOMPARE(s->render(), plain);
        s->setEditingFilterMask(false);
        cmd("layer.smartFilter.disableFilterMask")->trigger();
        QVERIFY(!active().smart->filterMask->enabled);
        QCOMPARE(s->render(), blurred);
        QCOMPARE(cmd("layer.smartFilter.disableFilterMask")->text(), QStringLiteral("Activer le masque filtrant"));
        cmd("layer.smartFilter.deleteFilterMask")->trigger();
        QVERIFY(!active().smart->filterMask && !cmd("layer.smartFilter.deleteFilterMask")->isEnabled());
        QCOMPARE(s->render(), blurred);

        // Le filtre suit une transformation de l'objet
        {
            TransformState t;
            t.box = QRectF(10, 10, 20, 12);
            t.x = 10;
            t.y = 10;
            t.scaleX = t.scaleY = 1;
            t.x = 15; // déplacé de 5 px
            QVERIFY(canvas->repeatTransform(t));
            QVERIFY(active().smart->filters.size() == 1 && active().pixelAt(14, 15).a > 0 && active().pixelAt(14, 15).a < 255);
            s->undo();
            QCOMPARE(s->render(), blurred);
        }

        // Enregistrement : le filtre est relu, son calcul reconstruit sans toucher aux réglages retenus
        QSettings().setValue(QStringLiteral("filter/gaussianRadius"), 7.0);
        const QString saved = dir.filePath(QStringLiteral("filtres.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(saved));
        Session* reopened = w.currentSession();
        QVERIFY(reopened != s);
        const img::Layer& back = reopened->doc().layer(layer);
        QVERIFY(back.smart && back.smart->filters.size() == 1 && back.smart->filters[0].fn);
        QCOMPARE(back.smart->filters[0].values, first.values);
        QCOMPARE(QSettings().value(QStringLiteral("filter/gaussianRadius")).toDouble(), 7.0);
        QCOMPARE(reopened->render(), blurred);
        // Rendu refait par le calcul reconstruit : même image
        reopened->setActiveLayer(layer);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QVERIFY(reopened->render() != blurred);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(reopened->render(), blurred);
        reopened->markSaved(saved);
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Modifier le filtre dynamique (double-clic) : la boîte reprend son rayon, un autre remplace le filtre
        modal([](QDialog* dlg) {
            QCOMPARE(dlg->findChild<QDoubleSpinBox*>()->value(), 3.0);
            dlg->findChild<QDoubleSpinBox*>()->setValue(1);
        });
        w.editSmartFilter(layer, 0);
        QCOMPARE(label(s), QStringLiteral("Modifier l'effet de filtre ( Flou gaussien )")); // PhotoCraft #31665
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QVERIFY(hasValue(active().smart->filters[0].values, "s:1"));
        QVERIFY(s->render() != blurred);
        s->undo();
        QCOMPARE(s->render(), blurred);

        // Nuages : sans boîte, sa graine est gardée ; la relecture donne la même image
        cmd("filter.render.clouds")->trigger();
        QCOMPARE(active().smart->filters.size(), size_t(2));
        QVERIFY(std::any_of(active().smart->filters[1].values.begin(), active().smart->filters[1].values.end(),
                            [](const std::string& v) { return v.starts_with("x:seed="); }));
        const QImage clouds = s->render();
        const QString saved2 = dir.filePath(QStringLiteral("nuages.imagine"));
        QVERIFY(w.writeFile(canvas, saved2));
        s->markSaved(QString());
        QVERIFY(w.openFile(saved2));
        Session* again = w.currentSession();
        again->setActiveLayer(layer);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(again->render(), clouds);
        again->markSaved(saved2);
        cmd("file.close")->trigger();
        QCOMPARE(w.currentSession(), s);

        // Menu du filtre (clic droit) : Supprimer le filtre dynamique ; Effacer les filtres dynamiques
        panel->menuChoice_ = 3;
        panel->openSmartFilterMenu(layer, -11);
        QCOMPARE(label(s), QStringLiteral("Supprimer le filtre dynamique"));
        QCOMPARE(active().smart->filters.size(), size_t(1));
        QCOMPARE(s->render(), blurred);
        cmd("layer.smartFilter.clearSmartFilters")->trigger();
        QVERIFY(active().smart->filters.empty() && !active().smart->filterMask);
        QCOMPARE(s->render(), plain);
        QVERIFY(!cmd("layer.smartFilter.clearSmartFilters")->isEnabled());

        // Une sélection devient le masque filtrant du premier filtre
        s->combineSelection(img::Mask::rect(60, 40, {0, 0, 20, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        modal(radius(3));
        cmd("filter.blur.gaussianBlur")->trigger();
        QCOMPARE(active().smart->filterMask->value(5, 5), uint8_t(255));
        QCOMPARE(active().smart->filterMask->value(40, 5), uint8_t(0));
        QCOMPARE(active().pixelAt(30, 15), (img::Rgba8{0, 0, 0, 0})); // à droite, hors du masque : bord net
        QVERIFY(active().pixelAt(9, 15).a > 0);
        QCoreApplication::processEvents();
        if (const QString dirPath = qEnvironmentVariable("IMAGINE_CAPTURES"); !dirPath.isEmpty())
            w.grab().save(dirPath + QStringLiteral("/filtres-dynamiques.png"));
    }

    // Déformation de la marionnette et de perspective sur un objet dynamique : des filtres dynamiques modifiables
    void smartWarpFilters()
    {
        MainWindow w;
        w.resize(1600, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto sets = panel->sets();
        const auto restore = qScopeGuard([&] {
            panel->stop();
            panel->setSets(sets);
        });
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        for (const bool puppet : {true, false}) {
            const char* id = puppet ? "edit.puppetWarp" : "edit.perspectiveWarp";
            CanvasWidget* canvas = w.newDocument(300, 200, true);
            QTRY_VERIFY(canvas->width() > 50);
            Session* s = canvas->session();
            const auto label = [&] { return s->history().label(s->history().index()); };
            const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
            const auto drag = [&](QPointF a, QPointF b) {
                QTest::mousePress(canvas, Qt::LeftButton, {}, at(a.x(), a.y()));
                for (int k = 1; k <= 4; ++k) {
                    const QPointF p = a + (b - a) * (k / 4.0);
                    QMouseEvent move(QEvent::MouseMove, QPointF(at(p.x(), p.y())), canvas->mapToGlobal(QPointF(at(p.x(), p.y()))), Qt::NoButton, Qt::LeftButton, {});
                    QApplication::sendEvent(canvas, &move);
                }
                QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(b.x(), b.y()));
            };
            s->editLayers(
                [](img::Document& d) {
                    const int i = d.addLayer("Barre");
                    for (int x = 50; x < 250; x += 20) d.layer(i).pixels.fillRect({x, 60, 12, 80}, {static_cast<uint8_t>(x), 60, 30, 255});
                    return true;
                },
                QStringLiteral("Test"));
            const int layer = s->doc().active();
            const auto shape = [&] { // la même déformation que sur un calque de pixels
                if (puppet) {
                    drag({60, 100}, {60, 100});
                    drag({240, 100}, {240, 130});
                } else {
                    drag({50, 60}, {240, 140});
                    w.findChild<QToolButton*>(QStringLiteral("perspectiveWarp"))->click();
                    drag({240, 60}, {225, 85});
                }
            };
            // Calque de pixels : les pixels changent, sans filtre
            const QImage plain = s->render();
            cmd(id)->trigger();
            shape();
            QVERIFY(canvas->commitTransform());
            QVERIFY(!s->doc().layer(layer).smart);
            const QImage pixels = s->render();
            QVERIFY2(pixels != plain, id);
            s->undo();
            cmd("layer.smartObjects.convertToSmartObject")->trigger();
            const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
            QCOMPARE(s->render(), plain);
            const int states = s->history().index();

            // Annulée : rien
            QVERIFY(cmd(id)->isEnabled());
            cmd(id)->trigger();
            QVERIFY(canvas->isTransforming());
            shape();
            canvas->cancelTransform();
            QVERIFY(active().smart->filters.empty() && s->history().index() == states);
            QCOMPARE(s->render(), plain);

            // Validée : un filtre dynamique ; l'action enregistrée le refait
            panel->setSets({img::ActionSet{.name = "Essai", .actions = {img::Action{.name = "Déformer"}}}});
            panel->select({0, 0, -1});
            panel->startRecording();
            cmd(id)->trigger();
            shape();
            QVERIFY(canvas->commitTransform());
            panel->stop();
            QCOMPARE(active().smart->filters.size(), size_t(1));
            QCOMPARE(active().smart->filters[0].command, std::string(id));
            QCOMPARE(s->history().index(), states + 1);
            const auto made = label();
            const QImage first = s->render();
            QVERIFY(first != plain);
            const auto kept = active().smart->filters[0].values;
            QCOMPARE(panel->sets()[0].actions[0].steps.size(), size_t(1));
            s->undo();
            QCOMPARE(s->render(), plain);
            QVERIFY(panel->playAction(0, 0));
            QCOMPARE(active().smart->filters.size(), size_t(1));
            QCOMPARE(label(), made);
            QCOMPARE(s->render(), first);

            // Relu : mêmes réglages, même image une fois recalculée
            const QString saved = dir.filePath(QStringLiteral("deformation.imagine"));
            QVERIFY(w.writeFile(canvas, saved));
            s->markSaved(QString()); // sinon son onglet reviendrait
            QVERIFY(w.openFile(saved));
            Session* again = w.currentSession();
            QVERIFY(again != s);
            QCOMPARE(again->doc().layer(layer).smart->filters.at(0).values, kept);
            again->setActiveLayer(layer);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QCOMPARE(again->render(), plain);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QCOMPARE(again->render(), first);
            again->markSaved(saved);
            cmd("file.close")->trigger();
            QCOMPARE(w.currentSession(), s);

            // Rouverte et validée telle quelle : rien ne bouge
            const int before = s->history().index();
            w.editSmartFilter(layer, 0);
            QVERIFY(canvas->isTransforming());
            if (puppet) QCOMPARE(w.tools().transform.puppet->warp.pins.size(), size_t(2));
            else QCOMPARE(w.tools().transform.perspective->planes.size(), size_t(1));
            canvas->commitTransform();
            QVERIFY(!canvas->isTransforming());
            QCOMPARE(s->history().index(), before);
            QCOMPARE(s->render(), first);
            // Modifiée : le même filtre, d'autres réglages ; Annuler rend les premiers
            const auto change = [&] {
                w.editSmartFilter(layer, 0);
                QVERIFY(canvas->isTransforming());
                if (puppet) drag({240, 130}, {240, 70});
                else drag({225, 85}, {235, 40});
                QVERIFY(canvas->commitTransform());
            };
            change();
            QCOMPARE(label(), QStringLiteral("Modifier l'effet de filtre ( %1 )").arg(QString::fromStdString(active().smart->filters[0].name)));
            QCOMPARE(active().smart->filters.size(), size_t(1));
            QVERIFY(active().smart->filters[0].values != kept);
            QVERIFY(s->render() != first);
            s->undo();
            QCOMPARE(s->render(), first);
            QCOMPARE(active().smart->filters[0].values, kept);

            // L'objet déplacé, puis son contenu refait à l'identique : la déformation suit
            s->editLayers([&](img::Document& d) { return d.layer(layer).x += 9, d.layer(layer).y += 5, true; }, QStringLiteral("Déplacement"));
            const QImage moved = s->render();
            QCOMPARE(moved.copy(9, 5, 291, 195), first.copy(0, 0, 291, 195));
            s->editLayers([&](img::Document& d) {
                return img::replaceSmartContents(d, d.layer(layer).smart->contentsId, std::make_shared<const img::Document>(*d.layer(layer).smart->contents), false) == 1;
            }, QStringLiteral("Contenu"));
            QCOMPARE(s->render(), moved);

            // PSD : jamais de descripteur deviné. La marionnette d'Imagine n'y a pas de place, et c'est dit
            std::vector<std::string> notes;
            std::string psdError;
            QVERIFY(!img::writePsd(s->doc(), psdError, &notes).empty());
            const bool warned = std::any_of(notes.begin(), notes.end(), [](const std::string& n) { return n.find("filtre dynamique") != std::string::npos; });
            QCOMPARE(warned, puppet);

            // Masqué : le filtre ne s'ouvre pas, et la barre d'état dit pourquoi
            s->editLayers([&](img::Document& d) { return d.layer(layer).visible = false, true; }, QStringLiteral("Masquer"));
            w.editSmartFilter(layer, 0);
            QVERIFY(!canvas->isTransforming());
            QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("ne peut pas être modifié")));
        }
    }

    // Modules externes sur un objet dynamique : WebAssembly et Filter Factory, réglages gardés (PhotoCraft « plugin.run »)
    void smartPluginFilters()
    {
        QTemporaryDir dir, saves;
        QVERIFY(dir.isValid() && saves.isValid());
        const QString fixtures = QStringLiteral(IMAGINE_TEST_FIXTURES);
        const auto install = [&](const char* name) { return QFile::copy(fixtures + QLatin1Char('/') + QLatin1String(name), dir.filePath(QLatin1String(name))); };
        QVERIFY(install("invert.wasm") && install("posterize.wasm"));
        {
            ffbuild::Spec red;
            red.category = "Bruit";
            red.title = "Rouge plein";
            red.popDialog = false;
            red.formula = {"255", "g", "b", "a"};
            const auto bytes = ffbuild::plugin(red);
            QFile f(dir.filePath(QStringLiteral("rouge.8bf")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
        }
        QSettings().setValue(QStringLiteral("prefs/extraPluginsOn"), true);
        QSettings().setValue(QStringLiteral("prefs/extraPluginsFolder"), dir.path());
        QSettings().remove(QStringLiteral("plugins/params"));
        const auto restore = qScopeGuard([] {
            QSettings().remove(QStringLiteral("prefs/extraPluginsOn"));
            QSettings().remove(QStringLiteral("prefs/extraPluginsFolder"));
            QSettings().remove(QStringLiteral("plugins/params"));
            img::plugin::registry::clear();
        });
        MainWindow w;
        w.resize(1000, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QCOMPARE(img::plugin::registry::list().size(), size_t(3));
        CanvasWidget* canvas = w.newDocument(40, 30, false);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 30}, {60, 120, 200, 255});
        s->pixelsChanged(QRect(0, 0, 40, 30));
        s->commit(QStringLiteral("Remplir"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        const auto label = [&] { return s->history().label(s->history().index()); };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const auto filters = [&]() -> const std::vector<img::SmartFilter>& { return s->doc().layer(0).smart->filters; };
        const auto pixel = [&] { return s->render().pixelColor(5, 5); };
        const auto item = [&](const char* id) {
            for (QMenu* m : w.findChildren<QMenu*>())
                if (m->title() == QStringLiteral("Filtre")) emit m->aboutToShow();
            return w.findChild<QAction*>(QStringLiteral("plugin:") + QLatin1String(id));
        };
        const auto inDialog = [&](const std::function<void(QDialog*)>& act, bool ok, const std::function<void()>& run) {
            bool seen = false;
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                timer.stop();
                const auto close = qScopeGuard([&] { ok ? d->accept() : d->reject(); });
                act(d);
                seen = true;
            });
            timer.start(10);
            run();
            return seen;
        };
        std::string invert, posterize, red;
        for (const auto& p : img::plugin::registry::list()) {
            const QString file = QFileInfo(QString::fromStdString(p->source())).fileName();
            (file == QStringLiteral("invert.wasm") ? invert : file == QStringLiteral("posterize.wasm") ? posterize : red) = p->id();
        }
        // Sans réglage : ajouté tout de suite
        QAction* inverted = item(invert.c_str());
        QVERIFY(inverted && inverted->isEnabled());
        inverted->trigger();
        QCOMPARE(filters().size(), size_t(1));
        QCOMPARE(filters()[0].command, std::string("plugin.run"));
        QCOMPARE(label(), QStringLiteral("Invert (WebAssembly)"));
        QCOMPARE(pixel(), QColor(195, 135, 55));
        s->undo();
        QCOMPARE(pixel(), QColor(60, 120, 200));
        s->redo();
        QCOMPARE(pixel(), QColor(195, 135, 55));
        // Filter Factory, au-dessus
        QAction* full = item(red.c_str());
        QVERIFY(full && full->isEnabled());
        full->trigger();
        QCOMPARE(filters().size(), size_t(2));
        QCOMPARE(pixel(), QColor(255, 135, 55));
        s->undo();
        s->undo();
        QVERIFY(filters().empty());
        // Avec réglages : l'aperçu montre l'entrée du filtre ; Annuler ne laisse rien
        QAction* levels = item(posterize.c_str());
        QVERIFY(levels && levels->isEnabled());
        const int states = s->history().index();
        const auto set = [](double v) { return [v](QDialog* d) { d->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"))->setValue(v); }; };
        QVERIFY(inDialog(set(2), false, [&] { levels->trigger(); }));
        QVERIFY(filters().empty() && s->history().index() == states);
        QVERIFY(inDialog([&](QDialog* d) {
            set(2)(d);
            auto* view = d->findChild<PluginPreview*>();
            QVERIFY(view);
            QTRY_VERIFY(view->settled() && view->resultAt({5, 5}) == QColor(0, 0, 255));
        }, true, [&] { levels->trigger(); }));
        QCOMPARE(filters().size(), size_t(1));
        QCOMPARE(filters()[0].name, std::string("Postérisation (WebAssembly)"));
        QCOMPARE(pixel(), QColor(0, 0, 255));
        const auto kept = filters()[0].values;
        QVERIFY(kept.at(0).find(posterize) != std::string::npos && kept.at(0).find("intensite") != std::string::npos); // tous les réglages
        // Dernier filtre l'ajoute une deuxième fois
        QVERIFY(cmd("filter.lastFilter")->isEnabled());
        cmd("filter.lastFilter")->trigger();
        QCOMPARE(filters().size(), size_t(2));
        QCOMPARE(filters()[1].values, kept);
        s->undo();
        // Rouvert avec ses réglages, puis modifié
        QSettings().remove(QStringLiteral("plugins/params"));
        QVERIFY(inDialog([](QDialog* d) {
            QCOMPARE(d->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"))->value(), 2.0);
            d->findChild<QDoubleSpinBox*>(QStringLiteral("plugin_niveaux"))->setValue(3);
        }, true, [&] { w.editSmartFilter(0, 0); }));
        QCOMPARE(filters().size(), size_t(1));
        QVERIFY(filters()[0].values != kept);
        QVERIFY(pixel() != QColor(0, 0, 255));
        s->undo();
        QCOMPARE(filters()[0].values, kept);
        QCOMPARE(pixel(), QColor(0, 0, 255));

        const QString saved = saves.filePath(QStringLiteral("module.imagine"));
        QVERIFY(w.writeFile(canvas, saved));
        // PSD : pas de place pour lui, et c'est dit
        std::vector<std::string> notes;
        std::string psdError;
        QVERIFY(!img::writePsd(s->doc(), psdError, &notes).empty());
        QVERIFY(std::any_of(notes.begin(), notes.end(), [](const std::string& n) { return n.find("filtre dynamique") != std::string::npos; }));
        // Module présent : recalculé à l'identique
        s->markSaved(QString()); // sinon son onglet reviendrait
        QVERIFY(w.openFile(saved));
        Session* again = w.currentSession();
        QVERIFY(again != s && again->doc().layer(0).smart->filters.at(0).fn);
        QCOMPARE(again->render().pixelColor(5, 5), QColor(0, 0, 255));
        again->markSaved(saved);
        cmd("file.close")->trigger();
        // Module absent : le résultat reste, le message nomme le filtre, ses réglages sont gardés
        QVERIFY(QFile::remove(dir.filePath(QStringLiteral("posterize.wasm"))));
        w.loadPlugins(true);
        QVERIFY(w.openFile(saved));
        again = w.currentSession();
        const auto lone = [&]() -> const img::SmartFilter& { return again->doc().layer(0).smart->filters.at(0); };
        QVERIFY(again != s && !lone().fn);
        QCOMPARE(lone().values, kept);
        QCOMPARE(again->render().pixelColor(5, 5), QColor(0, 0, 255));
        QVERIFY2(w.statusBar()->currentMessage().contains(QStringLiteral("Module externe absent")) && w.statusBar()->currentMessage().contains(QStringLiteral("Postérisation")),
                 qPrintable(w.statusBar()->currentMessage()));
        const QString copy = saves.filePath(QStringLiteral("copie.imagine"));
        QVERIFY(w.writeFile(w.currentCanvas(), copy));
        // Réinstallé : le filtre se retrouve sans rouvrir le fichier
        QVERIFY(install("posterize.wasm"));
        w.loadPlugins(true);
        QVERIFY(lone().fn);
        again->setActiveLayer(0);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(again->render().pixelColor(5, 5), QColor(60, 120, 200));
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(again->render().pixelColor(5, 5), QColor(0, 0, 255));
        QVERIFY(w.openFile(copy));
        QCOMPARE(w.currentSession()->doc().layer(0).smart->filters.at(0).values, kept);
    }

    // Impression : les tons directs dans un fichier PDF, et ce que la boîte dit de l'imprimante
    void printSpotPlates()
    {
        QTemporaryDir dir;
        MainWindow w;
        w.show();
        QVERIFY(w.newDocument(20, 10, true));
        Session* s = w.currentSession();
        img::Document doc(20, 10);
        doc.addLayer("Fond");
        doc.layer(0).pixels.fillRect({0, 0, 20, 10}, {30, 160, 70, 255});
        s->replaceColors(doc, QStringLiteral("Test"));
        PrintOptions o;
        o.printer = QString::fromLatin1(kPdfPrinter);
        int printed = 0;
        const auto print = [&](const PrintOptions& options) {
            const QString path = dir.filePath(QStringLiteral("page.pdf"));
            QFile::remove(path);
            QString error;
            if (!printDocument(&w, s, options, path, &error)) qWarning("%s", qPrintable(error));
            if (const QString shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty()) QFile::copy(path, shots + QStringLiteral("/impression-%1.pdf").arg(++printed));
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QByteArray plain = print(o);
        QVERIFY(plain.startsWith("%PDF") && !plain.contains("Separation"));
        QVERIFY(printInkNote(s->doc(), o).isEmpty());
        const auto channel = [](const char* name, bool spot, img::Rect r) {
            img::AlphaChannel c;
            c.name = name;
            c.spot = spot;
            c.color = {0.8f, 0.6f, 0.1f};
            c.plane = img::channelFromSelection(img::Mask::rect(20, 10, r));
            return c;
        };
        const auto stable = [](QByteArray pdf) { // sans les dates ni l'identifiant
            static const QRegularExpression dates(QStringLiteral("D:[0-9+'Z-]+|<[0-9A-Fa-f]{32}>"));
            return QString::fromLatin1(pdf).replace(dates, QString());
        };
        s->doc().channels = {channel("Alpha 1", false, {0, 0, 5, 5})};
        QCOMPARE(stable(print(o)), stable(plain)); // une couche alpha n'est pas une encre
        s->doc().channels = {channel("Or", true, {0, 0, 10, 10}), channel("Vernis", true, {5, 0, 10, 10})};
        const QByteArray spots = print(o);
        QCOMPARE(int(spots.count("/Separation /")), 2);
        QVERIFY(spots.contains("/Separation /Or ") && spots.contains("/Separation /Vernis ") && spots.contains("<pcsp:name>Vernis</pcsp:name>"));
        QCOMPARE(int(spots.count("/Type /Page ") + spots.count("/Type /Page/") + spots.count("/Type /Page\n")), int(plain.count("/Type /Page ") + plain.count("/Type /Page/") + plain.count("/Type /Page\n")));
        QVERIFY(printInkNote(s->doc(), o).contains(QStringLiteral("Or, Vernis")));
        PrintOptions paper = o;
        paper.printer = QStringLiteral("Une imprimante");
        QVERIFY(printInkNote(s->doc(), paper).contains(QStringLiteral("ne sont pas envoyés à l'imprimante (Or, Vernis)")));
        // Séparations d'un document CMJN : quatre encres, puis une page par ton direct
        img::Document cmyk = s->doc();
        QVERIFY(img::convertMode(cmyk, img::ColorMode::Cmyk, false, "Fond"));
        s->replaceColors(cmyk, QStringLiteral("CMJN"));
        PrintOptions plates = o;
        plates.colors = PrintColors::Separations;
        const QByteArray separated = print(plates);
        QVERIFY(separated.contains("/Count 6") && !separated.contains("/Separation /"));
        QVERIFY(printInkNote(s->doc(), plates).contains(QStringLiteral("sa page")));
        // Multicouche : les encres seules
        img::Document multi = s->doc();
        img::convertToMultichannel(multi, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Fond");
        const int inks = int(multi.channels.size());
        s->replaceColors(multi, QStringLiteral("Multicouche"));
        const QByteArray only = print(o);
        QCOMPARE(int(only.count("/Separation /")), inks);
        QVERIFY(!only.contains("/ColorSpace /DeviceRGB"));
        QVERIFY(printInkNote(s->doc(), paper).contains(QStringLiteral("les couleurs de l'écran")));
        // La boîte le montre
        s->doc().channels.front().name = "Encre dorée";
        PrintDialog box(&w, s);
        auto* note = box.findChild<QLabel*>(QStringLiteral("printInkNote"));
        QVERIFY(note && note->text().contains(QStringLiteral("Encre dorée")) && !note->isHidden());
    }

    // Arbre sur un objet dynamique : chaque filtre garde le cadre de sa propre sélection (PhotoCraft #32287).
    void smartTreeSelection()
    {
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(240, 180, true);
        Session* s = canvas->session();
        s->addLayer();
        s->fill({220, 220, 220, 255}, img::FillOptions{}, QStringLiteral("Remplir"));
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        cmd("layer.smartObjects.convertToSmartObject")->trigger();
        const int layer = s->doc().active();
        const QImage plain = s->render();
        const auto tree = [&](int replace, int height) {
            QImage preview;
            QTimer timer;
            QObject::connect(&timer, &QTimer::timeout, &w, [&] {
                auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                timer.stop();
                const auto close = qScopeGuard([&] { d->accept(); });
                auto* branches = d->findChild<QDoubleSpinBox*>(QStringLiteral("treeHeight"));
                auto* show = d->findChild<QCheckBox*>(QStringLiteral("preview"));
                QVERIFY(branches && show);
                branches->setValue(height);
                show->setChecked(false);
                show->setChecked(true);
                preview = s->render();
            });
            timer.start(10);
            if (replace < 0) {
                // Grisée sur un objet dynamique (PhotoCraft #32299) ; un filtre déjà posé garde ses réglages
                cmd("filter.render.tree")->setEnabled(true);
                cmd("filter.render.tree")->trigger();
            }
            else w.editSmartFilter(layer, replace);
            return !preview.isNull() && preview == s->render();
        };
        const auto drawn = [](const QImage& before, const QImage& after) {
            QRect box;
            for (int y = 0; y < before.height(); ++y)
                for (int x = 0; x < before.width(); ++x)
                    if (before.pixel(x, y) != after.pixel(x, y)) box |= QRect(x, y, 1, 1);
            return box;
        };
        const img::Mask left = img::Mask::rect(240, 180, {8, 12, 72, 80});
        s->selectMask(left, QStringLiteral("Gauche"));
        QVERIFY(tree(-1, 60));
        QVERIFY(s->doc().selection() == left);
        const QImage first = s->render();
        const QRect a = drawn(plain, first);
        QVERIFY(QRect(9, 13, 70, 78).contains(a) && std::max(a.width(), a.height()) > 58);
        // Démasquer le filtre ne révèle pas un arbre dessiné à la taille du document.
        cmd("layer.smartFilter.disableFilterMask")->trigger();
        QVERIFY(!s->doc().layer(layer).smart->filterMask->enabled);
        QCOMPARE(s->render(), first);
        s->selectMask(img::Mask::rect(240, 180, {152, 72, 80, 96}), QStringLiteral("Droite"));
        QVERIFY(tree(0, 95));
        QVERIFY(s->render() != first);
        QVERIFY(tree(0, 60));
        QCOMPARE(s->render(), first);
        // Les réglages sont les mêmes, mais le second arbre prend la nouvelle sélection.
        QVERIFY(tree(-1, 60));
        QCOMPARE(s->doc().layer(layer).smart->filters.size(), size_t(2));
        const QImage both = s->render();
        const QRect b = drawn(first, both);
        QVERIFY(QRect(153, 73, 78, 94).contains(b) && std::max(b.width(), b.height()) > 65);
        s->deselect();
        QTemporaryDir dir;
        const QString file = dir.filePath(QStringLiteral("arbres.imagine"));
        QVERIFY(w.writeFile(canvas, file));
        QVERIFY(w.openFile(file));
        s = w.currentSession();
        s->setActiveLayer(layer);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), plain);
        cmd("layer.smartFilter.disableSmartFilters")->trigger();
        QCOMPARE(s->render(), both);
        // Le déplacement de l'objet ne se cumule pas à chaque réouverture du filtre.
        s->editLayers([&](img::Document& d) {
            d.layer(layer).x += 5;
            d.layer(layer).y += 4;
            return true;
        }, QStringLiteral("Déplacement"));
        const QImage moved = s->render();
        QCOMPARE(moved.copy(5, 4, 235, 176), both.copy(0, 0, 235, 176));
        QVERIFY(tree(0, 60));
        QCOMPARE(s->render(), moved);
        QVERIFY(tree(0, 60));
        QCOMPARE(s->render(), moved);
    }

    // Fluidité, Grand-angle adaptatif, Flamme, Cadre et Arbre sur un objet dynamique : des filtres dynamiques, relus,
    // modifiés dans leur boîte, recalculés quand le contenu change ou que l'objet se déplace
    void smartWorkspaceFilters()
    {
        MainWindow w;
        w.resize(1300, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTemporaryDir dir;
        struct Case {
            const char* id;
            const char* label;
            std::function<void(QDialog*)> set, check, change;
        };
        const auto spin = [](const char* name, double v) { return [=](QDialog* d) { d->findChild<QDoubleSpinBox*>(QLatin1String(name))->setValue(v); }; };
        const auto reads = [](const char* name, double v) { return [=](QDialog* d) { QCOMPARE(d->findChild<QDoubleSpinBox*>(QLatin1String(name))->value(), v); }; };
        // Un trait de Déformation avant au milieu de la vue
        const auto stroke = [](int from, int to) {
            return [=](QDialog* d) {
                d->findChild<QDoubleSpinBox*>(QStringLiteral("liquifySize"))->setValue(50);
                auto* view = d->findChild<QWidget*>(QStringLiteral("liquifyView"));
                const QPoint mid = view->rect().center();
                QTest::mousePress(view, Qt::LeftButton, {}, mid + QPoint(from, 0));
                for (int k = 1; k <= 8; ++k) QTest::mouseMove(view, mid + QPoint(from + (to - from) * k / 8, 0));
                QTest::mouseRelease(view, Qt::LeftButton, {}, mid + QPoint(to, 0));
            };
        };
        const std::vector<Case> cases{
            {"filter.liquify", "Fluidité", stroke(-40, 60),
             [](QDialog* d) { QVERIFY(d->findChild<QPushButton*>(QStringLiteral("liquifyRestoreAll"))); }, stroke(20, -80)},
            {"filter.adaptiveWideAngle", "Grand-angle adaptatif",
             [](QDialog* d) {
                 auto* wide = static_cast<WideAngleDialog*>(d);
                 d->findChild<QComboBox*>(QStringLiteral("wideModel"))->setCurrentIndex(1);
                 d->findChild<QDoubleSpinBox*>(QStringLiteral("wideFocal"))->setValue(9);
                 d->findChild<QDoubleSpinBox*>(QStringLiteral("wideScale"))->setValue(90);
                 wide->addConstraint({{30, 20}, {150, 30}, img::WideOrientation::Horizontal});
             },
             [](QDialog* d) {
                 const img::WideAngle p = static_cast<WideAngleDialog*>(d)->settings();
                 QVERIFY(p.model == img::WideModel::Fisheye && p.focalLength == 9 && p.scale == 90 && p.constraints.size() == 1);
                 QVERIFY((p.constraints[0].b == std::array{150.0, 30.0}) && p.constraints[0].orientation == img::WideOrientation::Horizontal);
             },
             [](QDialog* d) { d->findChild<QDoubleSpinBox*>(QStringLiteral("wideScale"))->setValue(80); }},
            {"filter.render.flame", "Flamme", spin("flameWidth", 30), reads("flameWidth", 30), spin("flameWidth", 60)},
            {"filter.render.pictureFrame", "Cadre photo", spin("frameMargin", 12), reads("frameMargin", 12), spin("frameMargin", 4)},
            {"filter.render.tree", "Arbre", spin("treeHeight", 60), reads("treeHeight", 60), spin("treeHeight", 95)}};
        for (const Case& c : cases) {
            const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
            CanvasWidget* canvas = w.newDocument(200, 140, true);
            Session* s = canvas->session();
            const auto label = [&] { return s->history().label(s->history().index()); };
            s->editLayers(
                [](img::Document& d) {
                    const int i = d.addLayer("Bandes");
                    for (int x = 20; x < 180; x += 10) d.layer(i).pixels.fillRect({x, 10, 5, 110}, {200, 40, 30, 255});
                    return true;
                },
                QStringLiteral("Test"));
            cmd("layer.smartObjects.convertToSmartObject")->trigger();
            const int layer = s->doc().active();
            const auto active = [&]() -> const img::Layer& { return s->doc().layer(layer); };
            const QImage plain = s->render();
            QImage previewed;
            const auto open = [&](const std::function<void(QDialog*)>& set, bool ok, const std::function<void()>& run) {
                bool seen = false;
                QTimer timer;
                QObject::connect(&timer, &QTimer::timeout, &w, [&] {
                    auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if (!d) return;
                    timer.stop();
                    const auto close = qScopeGuard([&] { ok ? d->accept() : d->reject(); });
                    set(d);
                    QTest::qWait(250); // l'aperçu
                    previewed = s->render();
                    seen = true;
                });
                timer.start(10);
                run();
                return seen;
            };
            // Arbre est grisée sur un objet dynamique (PhotoCraft #32299), mais ceux d'un document existant restent modifiables
            const bool tree = QLatin1String(c.id) == QLatin1String("filter.render.tree");
            QCOMPARE(cmd(c.id)->isEnabled(), !tree);
            const auto apply = [&] {
                if (tree) cmd(c.id)->setEnabled(true);
                cmd(c.id)->trigger();
            };
            const int layers = s->doc().layerCount(), states = s->history().index();
            QVERIFY(open(c.set, false, apply));
            QVERIFY(active().smart->filters.empty());
            QCOMPARE(s->history().index(), states);
            QCOMPARE(s->render(), plain);

            QVERIFY(open(c.set, true, apply));
            QCOMPARE(label(), QString::fromUtf8(c.label));
            QCOMPARE(s->doc().layerCount(), layers);
            QCOMPARE(active().smart->filters.size(), size_t(1));
            const QImage first = s->render();
            QVERIFY2(first != plain, c.id);
            const bool workspace = QLatin1String(c.id) == QLatin1String("filter.liquify") || QLatin1String(c.id) == QLatin1String("filter.adaptiveWideAngle");
            if (!workspace) QCOMPARE(previewed, first); // leurs aperçus sont dans la boîte
            const std::string kept = active().smart->filters[0].values.at(0);
            s->undo();
            QCOMPARE(s->render(), plain);
            s->redo();
            QCOMPARE(s->render(), first);

            // Relu : mêmes réglages, même image une fois recalculée
            const QString saved = dir.filePath(QStringLiteral("filtre.imagine"));
            QVERIFY(w.writeFile(canvas, saved));
            s->markSaved(QString()); // sinon son onglet reviendrait
            QVERIFY(w.openFile(saved));
            Session* again = w.currentSession();
            QVERIFY(again != s);
            QCOMPARE(again->doc().layer(layer).smart->filters.at(0).values.at(0), kept);
            QVERIFY2(again->doc().layer(layer).smart->filters[0].fn, c.id);
            again->setActiveLayer(layer);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QCOMPARE(again->render(), plain);
            cmd("layer.smartFilter.disableSmartFilters")->trigger();
            QCOMPARE(again->render(), first);
            again->markSaved(saved);
            cmd("file.close")->trigger();
            QCOMPARE(w.currentSession(), s);

            // Rouvert et validé tel quel : rien ne bouge ; puis modifié
            QVERIFY(open(c.check, true, [&] { w.editSmartFilter(layer, 0); }));
            QCOMPARE(s->render(), first);
            QCOMPARE(active().smart->filters[0].values.at(0), kept);
            QVERIFY(open(c.change, true, [&] { w.editSmartFilter(layer, 0); }));
            QCOMPARE(label(), QStringLiteral("Modifier l'effet de filtre ( %1 )").arg(QString::fromStdString(active().smart->filters[0].name)));
            QCOMPARE(active().smart->filters.size(), size_t(1));
            QVERIFY2(s->render() != first, c.id);
            QVERIFY(active().smart->filters[0].values.at(0) != kept);
            s->undo();
            QCOMPARE(s->render(), first);

            // L'objet déplacé, puis son contenu refait à l'identique : rien ne saute ; un autre contenu, le même filtre
            s->editLayers([&](img::Document& d) { return d.layer(layer).x += 13, d.layer(layer).y += 6, true; }, QStringLiteral("Déplacement"));
            const img::Rgba8 middle = active().pixelAt(113, 76);
            const QImage moved = s->render();
            const auto refill = [&](bool other) {
                img::Document sub = *active().smart->contents;
                if (other) sub.layer(0).pixels.fillRect({20 - sub.layer(0).x, 10 - sub.layer(0).y, 100, 60}, {20, 60, 220, 255});
                s->editLayers([&](img::Document& d) {
                    return img::replaceSmartContents(d, d.layer(layer).smart->contentsId, std::make_shared<const img::Document>(std::move(sub)), false) == 1;
                }, QStringLiteral("Contenu"));
            };
            refill(false);
            const QRect inner(33, 16, 167, 110); // là où l'objet n'a pas quitté l'image
            QCOMPARE(active().pixelAt(113, 76), middle);
            if (QLatin1String(c.id) != QLatin1String("filter.render.pictureFrame")) QCOMPARE(s->render().copy(inner), moved.copy(inner));
            QVERIFY(open(c.check, true, [&] { w.editSmartFilter(layer, 0); }));
            QCOMPARE(active().pixelAt(113, 76), middle);
            refill(true);
            QVERIFY(s->render() != moved);
            QCOMPARE(active().smart->filters.size(), size_t(1));

            // En PSD, le filtre ne s'écrit pas : l'utilisateur est prévenu
            QString why;
            w.writeFile(canvas, dir.filePath(QStringLiteral("filtre.psd")), true, &why);
            QVERIFY2((why + w.statusBar()->currentMessage()).contains(QString::fromStdString(active().smart->filters[0].name)), qPrintable(why + w.statusBar()->currentMessage()));
            // Le masque filtrant visé, le rendu ne fait rien ; une couche alpha visée, il va sur un nouveau calque. Jamais dans les
            // pixels de l'objet, que le prochain rendu referait
            if (QLatin1String(c.id) == QLatin1String("filter.render.tree")) {
                s->setActiveLayer(layer);
                s->setEditingFilterMask(true);
                QVERIFY(s->editingFilterMask() && !cmd(c.id)->isEnabled());
                const img::Rgba8 trunk = active().pixelAt(100, 130);
                QVERIFY(open([](QDialog*) {}, true, apply));
                QCOMPARE(s->doc().layerCount(), layers);
                QCOMPARE(active().pixelAt(100, 130), trunk);
                s->setEditingFilterMask(false);
                const img::TileBuffer kept = active().pixels;
                QVERIFY(s->renderArt(img::art::tree({}, s->doc().bounds()), false, QStringLiteral("Arbre"), QStringLiteral("Arbre")));
                QCOMPARE(s->doc().layerCount(), layers + 1);
                for (int y = 0; y < 140; y += 3) QCOMPARE(s->doc().layer(layer).pixels.pixel(100, y), kept.pixel(100, y));
            }
            s->markSaved({});
        }
    }

    // Taille de l'image retire la ligne de la Règle, même pour la résolution seule (PhotoCraft #16575)
    void imageSizeClearsRuler()
    {
        MainWindow w;
        Session* s = w.newDocument(160, 120, true)->session();
        const img::Document::RulerLine line{16, 64, 66, 64};
        for (const auto& [width, res] : {std::pair{160, 144.0}, std::pair{320, 0.0}}) {
            s->setRuler(line);
            QSignalSpy cleared(s, &Session::rulerCleared);
            s->resizeImage(width, width * 3 / 4, img::Resample::Nearest, res);
            QVERIFY(!s->doc().ruler && cleared.count() == 1);
        }
        // Bitmap et Couleurs indexées : Automatique et Au plus proche seulement (PhotoCraft #14791)
        const auto methods = [&] {
            int n = -1;
            QTimer::singleShot(0, &w, [&n] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                auto* box = dlg->findChild<QComboBox*>(QStringLiteral("imageMethod"));
                n = 0;
                for (int k = 0; k < box->count(); ++k) n += box->itemText(k).isEmpty() ? 0 : 1;
                dlg->reject();
            });
            w.command(QStringLiteral("image.imageSize"))->trigger();
            return n;
        };
        QCOMPARE(methods(), 7);
        s->doc().color = img::DocumentColor{.format = {img::ColorMode::Indexed, img::SampleType::U8}};
        QCOMPARE(methods(), 2);
    }

    // Calque › Convertir en maquette (PhotoCraft) : commande sans ligne de menu, au clic droit d'une ligne sélectionnée ;
    // le filtre « Paramètres de la maquette » se règle dans sa boîte
    void mockup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        MainWindow w;
        CanvasWidget* canvas = w.newDocument(120, 90, true);
        Session* s = canvas->session();
        const auto cmd = [&](const char* id) { return w.command(QLatin1String(id)); };
        s->editLayers(
            [](img::Document& d) {
                const int base = d.addLayer("Tissu");
                for (int x = 0; x < 120; ++x) {
                    const auto v = static_cast<uint8_t>(128 + 90 * std::sin(x * 0.2));
                    d.layer(base).pixels.fillRect({x, 0, 1, 90}, {v, v, v, 255});
                }
                d.layer(d.addLayer("Logo")).pixels.fillRect({30, 20, 60, 50}, {200, 30, 30, 255});
                return true;
            },
            QStringLiteral("Test"));
        QVERIFY(!cmd("layer.convertToMockup")->isEnabled()); // l'illustration seule
        QFile original(dir.filePath(QStringLiteral("source.psd")));
        QVERIFY(w.writeFile(canvas, original.fileName()));
        QVERIFY(original.open(QIODevice::ReadOnly));
        const QByteArray before = original.readAll();
        original.close();
        s->doc().setLayerSelected(1, true);
        emit s->layersChanged();
        QVERIFY(cmd("layer.convertToMockup")->isEnabled());
        cmd("layer.convertToMockup")->trigger();
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Convertir en maquette"));
        const int layer = s->doc().active();
        const img::Layer& m = s->doc().layer(layer);
        QVERIFY(m.smart && m.smart->filters.size() == 1 && m.smart->filters[0].mockup);
        QCOMPARE(QString::fromStdString(m.smart->filters[0].name), QStringLiteral("Paramètres de la maquette"));
        const QImage converted = s->render();
        // Enregistrement direct ou par lot : la projection reste modifiable dans le document ouvert.
        QString why;
        QVERIFY(!w.writeFile(canvas, original.fileName(), false, &why));
        QVERIFY(why.contains(QStringLiteral("maquette")));
        const QString alias = dir.filePath(QStringLiteral("lien.psd"));
        if (QFile::link(original.fileName(), alias) && QFileInfo(alias).isSymLink()) {
            QVERIFY(!w.writeFile(canvas, alias, true, &why));
            QVERIFY(QFileInfo(alias).isSymLink());
        }
        QVERIFY(original.open(QIODevice::ReadOnly));
        QCOMPARE(original.readAll(), before);
        original.close();
        const QString copy = dir.filePath(QStringLiteral("copie.psb"));
        QVERIFY2(w.writeFile(canvas, copy, false, &why), qPrintable(why));
        QVERIFY(QFileInfo(copy).size() > 0);
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("maquette")));
        QCOMPARE(s->path(), original.fileName());
        QVERIFY(s->isModified() && img::hasMockups(s->doc()));
        QCOMPARE(s->render(), converted);
        // Double clic sur le filtre : la boîte de PhotoCraft, ses neuf réglages
        QTimer::singleShot(0, &w, [] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg && dlg->objectName() == QStringLiteral("mockupSettings"));
            for (const char* name : {"mockupDepth", "mockupLighting", "mockupTexture", "mockupAccent", "mockupNormals", "mockupSegmentation",
                                     "mockupColorMask", "mockupTolerance"})
                QVERIFY(dlg->findChild<QSpinBox*>(QLatin1String(name)));
            QVERIFY(dlg->findChild<QPushButton*>(QStringLiteral("mockupColor")));
            dlg->findChild<QSpinBox*>(QStringLiteral("mockupDepth"))->setValue(200);
            dlg->findChild<QSpinBox*>(QStringLiteral("mockupLighting"))->setValue(100);
            dlg->accept();
        });
        w.editSmartFilter(layer, 0);
        QCOMPARE(s->history().label(s->history().index()), QStringLiteral("Modifier l'effet de filtre ( Paramètres de la maquette )"));
        const img::Mockup& set = *s->doc().layer(layer).smart->filters[0].mockup;
        QVERIFY(set.settings.depth == 200 && set.settings.lighting == 100 && set.inputs);
        QVERIFY(s->render() != converted);
        s->undo();
        QCOMPARE(s->render(), converted);
        s->undo();
        QVERIFY(!s->doc().layer(2).smart);
    }

    void mockupMove()
    {
        MainWindow w;
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* canvas = w.newDocument(120, 90, true);
        Session* s = canvas->session();
        QVERIFY(s->editLayers([](img::Document& d) {
            const int base = d.addLayer("Tissu");
            d.layer(base).pixels.fillRect(d.bounds(), {210, 210, 210, 255});
            d.layer(base).pixels.fillRect({42, 0, 20, 90}, {60, 60, 60, 255});
            d.layer(d.addLayer("Logo")).pixels.fillRect({30, 20, 60, 50}, {200, 30, 30, 255});
            d.setLayerSelected(base, true);
            return img::convertToMockup(d) >= 0;
        }, QStringLiteral("Maquette")));
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        w.command(QStringLiteral("view.snap"))->setChecked(false);
        canvas->zoomTo(2, QPointF(canvas->rect().center()));
        const auto at = [&](int dx) { return canvas->fromDoc({60.0 + dx, 45}).toPoint(); };
        const img::Document start = s->doc();
        const auto expected = [&](int layer, int dx) {
            img::Document moved = start;
            moved.moveLayerBy(layer, dx, 0);
            img::refreshMockups(moved);
            return Session(std::move(moved), QStringLiteral("Rendu")).render();
        };
        const int states = s->history().count();
        const QImage original = s->render();
        // Pendant le geste, les plis et l'ombrage restent sur le tissu, même après un changement de sens.
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(0));
        QTest::mouseMove(canvas, at(-8));
        QCOMPARE(s->render(), expected(start.active(), -8));
        QTest::mouseMove(canvas, at(13));
        const QImage preview = s->render();
        QCOMPARE(preview, expected(start.active(), 13));
        QCOMPARE(s->history().count(), states);
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(13));
        QCOMPARE(s->render(), preview);
        QCOMPARE(s->history().count(), states + 1);
        s->undo();
        QCOMPARE(s->render(), original);
        // Déplacer le fond actualise aussi l'illustration. Un aller-retour laisse l'historique intact.
        s->setActiveLayer(1);
        QTest::mousePress(canvas, Qt::LeftButton, {}, at(0));
        QTest::mouseMove(canvas, at(9));
        QCOMPARE(s->render(), expected(1, 9));
        QTest::mouseMove(canvas, at(0));
        QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(0));
        QCOMPARE(s->render(), original);
        QVERIFY(s->history().canRedo());
    }

    void smartInterpolation()
    {
        MainWindow w;
        auto* canvas = w.newDocument(32, 24, true);
        Session* s = canvas->session();
        const auto box = [&] { return w.findChild<QComboBox*>(QStringLiteral("propertiesSmartInterpolation")); };
        const auto active = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        QVERIFY(!box());
        QVERIFY(s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Bord");
            d.layer(i).pixels.fillRect({0, 0, 4, 4}, {255, 0, 0, 255});
            d.layer(i).pixels.fillRect({2, 0, 2, 4}, {0, 0, 255, 255});
            return img::convertToSmartObject(d) && img::transformSmartObject(d.layer(d.active()), img::homographyOf({3, 0, 0, 3, 0, 0}));
        }, QStringLiteral("Placement")));
        QVERIFY(box() && box()->isEnabled() && box()->count() == 3);
        QCOMPARE(box()->currentIndex(), -1);
        QCOMPARE(box()->placeholderText(), QStringLiteral("Bicubique"));
        const int before = s->history().count();
        const auto pick = [&](int row) {
            auto* menu = box();
            menu->setCurrentIndex(row);
            emit menu->activated(row);
        };
        pick(2);
        QVERIFY(active().smart->method == img::Resample::Bicubic);
        QCOMPARE(s->history().count(), before + 1);
        pick(2);
        QCOMPARE(s->history().count(), before + 1);
        const QImage smooth = s->render();
        pick(0);
        QVERIFY(active().smart->method == img::Resample::Nearest && s->render() != smooth);
        QCOMPARE(s->history().count(), before + 2);
        s->undo();
        QCOMPARE(s->render(), smooth);
        QCOMPARE(box()->currentIndex(), 2);
        s->undo();
        QCOMPARE(box()->currentIndex(), -1);
        s->redo();
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(s->isTransforming() && !box()->isEnabled());
        canvas->cancelTransform();
        QVERIFY(box()->isEnabled());
        s->setLayerLocks(s->doc().active(), img::LockAll);
        QVERIFY(!box()->isEnabled());
        s->setLayerLocks(s->doc().active(), 0);
        QVERIFY(box()->isEnabled());
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("bord.png"));
        w.convertToLinked(path);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Convertir l'objet dynamique en objet lié"));
        QVERIFY(QFile::remove(path));
        const int count = s->history().count();
        QTimer::singleShot(0, &w, [] {
            auto* alert = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(alert);
            alert->accept();
        });
        pick(1);
        QCOMPARE(s->history().count(), count);
        QCOMPARE(box()->currentIndex(), 2);
        QVERIFY(active().smart->method == img::Resample::Bicubic);
    }

    void replaceDuringTransform()
    {
        MainWindow w;
        w.show();
        auto* c = w.newDocument(120, 80, false);
        auto* s = c->session();
        s->addLayer();
        s->doc().layer(1).pixels.fillRect({10, 10, 15, 25}, {255, 0, 0, 255});
        s->commit(QStringLiteral("Pixels"));
        const int before = s->history().index();
        QVERIFY(c->beginTransform());
        img::Document replacement(80, 60);
        replacement.addLayer("Autre document");
        s->replaceColors(replacement, QStringLiteral("Couleurs"));
        s->replaceDocument(replacement, QStringLiteral("Document"));
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().index(), before);
        QVERIFY(c->isTransforming());
        c->commitTransform();
        QCOMPARE(s->doc().layer(1).pixelAt(10, 10).r, 255);
        s->replaceDocument(replacement, QStringLiteral("Document"));
        QCOMPARE(s->doc().layerCount(), 1);
        QCOMPARE(s->doc().width(), 80);
    }

    void placeMultipleFiles()
    {
        const auto prefs = Preferences::load();
        const bool previous = QApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
        QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
        const auto restore = qScopeGuard([&] {
            restorePreferences(prefs);
            QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, previous);
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto image = [&](const char* name, int width, int height) {
            const QString path = dir.filePath(QLatin1String(name) + QStringLiteral(".imagine"));
            img::Document doc(width, height);
            doc.addLayer("Source");
            doc.layer(0).pixels.fillRect(doc.bounds(), {110, 75, 35, 255});
            QString error;
            return Session(std::move(doc), QStringLiteral("Test")).writeNative(path, error) ? path : QString();
        };
        const auto first = image("c", 20, 10), second = image("b", 8, 6), third = image("a", 12, 4);
        QVERIFY(!first.isEmpty() && !second.isEmpty() && !third.isEmpty());
        MainWindow w;
        w.resize(1350, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        auto* view = w.newDocument(40, 30, true);
        Session* s = view->session();
        const auto layer = [&]() -> const img::Layer& { return *s->doc().activeLayer(); };
        const int before = s->history().index();
        const bool dirty = s->isModified();
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            QTimer::singleShot(4000, dlg, &QDialog::reject);
            QCOMPARE(dlg->fileMode(), QFileDialog::ExistingFiles);
            auto* edit = dlg->findChild<QLineEdit*>("fileNameEdit");
            QVERIFY(edit);
            edit->setText(QStringLiteral("\"%1\" \"%2\" \"%3\"").arg(first, second, third));
            QMetaObject::invokeMethod(dlg, "accept", Qt::QueuedConnection);
        });
        w.command(QStringLiteral("file.placeEmbedded"))->trigger();
        QVERIFY(view->isTransforming() && layer().smart && layer().name == "c");
        QCOMPARE(shownBox(w.tools().transform), QRectF(10, 10, 20, 10));
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().index(), before);
        QCOMPARE(s->isModified(), dirty);
        w.tools().transform.x += 3;
        view->commitTransform();
        QCOMPARE(s->history().index(), before + 1);
        QCOMPARE(s->history().label(before + 1), QStringLiteral("Importer et incorporer un objet dynamique"));
        QCOMPARE(img::contentBounds(layer()).x, 13);
        QTRY_VERIFY(view->isTransforming() && layer().name == "b");
        QCOMPARE(shownBox(w.tools().transform), QRectF(16, 12, 8, 6));
        // Le troisième fichier est lu à son tour, y compris si son contenu change entre-temps.
        QCOMPARE(image("a", 10, 8), third);
        view->cancelTransform();
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().index(), before + 1);
        QVERIFY(!s->history().canRedo());
        QTRY_VERIFY(view->isTransforming() && layer().name == "a");
        QCOMPARE(shownBox(w.tools().transform), QRectF(15, 11, 10, 8));
        view->commitTransform();
        QCOMPARE(s->history().index(), before + 2);
        s->undo();
        QVERIFY(layer().name == "c" && s->history().canRedo());
        QCOMPARE(img::contentBounds(layer()).x, 13);
        w.placeFile(false, first);
        view->cancelTransform();
        QVERIFY(s->history().canRedo());
        s->redo();
        QCOMPARE(layer().name, std::string("a"));

        // La série attend que son document redevienne actif. Un fichier manquant ne l'interrompt pas.
        const auto missing = dir.filePath(QStringLiteral("absent.png"));
        w.placeFiles({first, missing, second});
        QVERIFY(view->isTransforming());
        view->commitTransform();
        auto* other = w.newDocument(20, 20, false);
        QTest::qWait(100);
        QCOMPARE(other->session()->doc().layerCount(), 1);
        QVERIFY(!other->isTransforming() && !s->isTransforming());
        w.documentArea()->tabs()->setCurrentIndex(0);
        QTRY_VERIFY(view->isTransforming() && layer().name == "b");
        QVERIFY(w.statusBar()->currentMessage().contains(QStringLiteral("absent.png")));
        view->cancelTransform();
        QVERIFY(!s->history().canRedo());
        // Un seul lien à la fois, même si l'importation incorporée accepte plusieurs fichiers.
        QTimer::singleShot(20, &w, [] {
            auto* dlg = qobject_cast<QFileDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            dlg->reject();
            QCOMPARE(dlg->fileMode(), QFileDialog::ExistingFile);
        });
        w.command(QStringLiteral("file.placeLinked"))->trigger();

        // La validation avant fermeture ne doit pas placer l'image suivante derrière la question.
        w.placeFiles({first, second});
        QVERIFY(view->isTransforming() && s->hasPendingPlaces());
        QTimer::singleShot(80, &w, [s] {
            auto* dialog = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(dialog);
            const bool waiting = s->hasPendingPlaces() && !s->isTransforming();
            dialog->button(QMessageBox::Discard)->click();
            QVERIFY(waiting);
        });
        w.command(QStringLiteral("file.close"))->trigger();
        QTest::qWait(100);
        QCOMPARE(w.currentCanvas(), other);
        QVERIFY(!other->isTransforming() && !other->session()->hasPendingPlaces());
        QCOMPARE(other->session()->doc().layerCount(), 1);

        auto direct = prefs;
        direct.skipTransformWhenPlacing = true;
        direct.save();
        MainWindow fast;
        fast.show();
        QVERIFY(QTest::qWaitForWindowExposed(&fast));
        Session* t = fast.newDocument(40, 30, true)->session();
        const int frame = t->makeFrame(img::rectShape(10, 5, 20, 20), std::nullopt, QStringLiteral("Cadre"), -1);
        const int start = t->history().index();
        fast.placeFiles({second, third, first});
        QCOMPARE(t->history().index(), start + 3);
        QVERIFY(!t->isTransforming() && img::frameContent(t->doc(), frame) == -1);
        QCOMPARE(t->doc().layer(frame + 1).name, std::string("b"));
        QCOMPARE(t->doc().layer(frame + 2).name, std::string("a"));
        QCOMPARE(t->doc().layer(frame + 3).name, std::string("c"));
        t->undo();
        QCOMPARE(t->doc().activeLayer()->name, std::string("a"));
    }

    void placePreferences()
    {
        const auto saved = Preferences::load();
        const auto restore = qScopeGuard([&] { restorePreferences(saved); });
        auto prefs = saved;
        prefs.resizeImageDuringPlace = prefs.alwaysCreateSmartObjectsWhenPlacing = true;
        prefs.createNewLayerWhenBrushing = false;
        prefs.skipTransformWhenPlacing = false;
        prefs.save();
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto file = dir.filePath(QStringLiteral("source.imagine"));
        img::Document source(161, 81);
        source.addLayer("Rouge");
        source.layer(0).pixels.fillRect(source.bounds(), {240, 40, 40, 255});
        QString error;
        QVERIFY2(Session(std::move(source), QStringLiteral("Test")).writeNative(file, error), qPrintable(error));
        {
            MainWindow w;
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            auto* view = w.newDocument(60, 40, false);
            auto* s = view->session();
            const auto select = [&](bool accept) {
                QTimer::singleShot(20, &w, [accept] {
                    auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    QVERIFY(dlg);
                    const auto close = qScopeGuard([&] { if (dlg->isVisible()) dlg->reject(); });
                    const auto* pages = dlg->findChild<QListWidget*>("preferencesPages");
                    QVERIFY(pages && !pages->horizontalScrollBar()->isVisible());
                    auto* fit = dlg->findChild<QCheckBox*>("prefsResizeImageDuringPlace");
                    auto* smart = dlg->findChild<QCheckBox*>("prefsPlaceSmart");
                    auto* skip = dlg->findChild<QCheckBox*>("prefsSkipPlaceTransform");
                    auto* brushLayer = dlg->findChild<QCheckBox*>("prefsCreateNewLayerWhenBrushing");
                    QVERIFY(brushLayer && !brushLayer->isChecked());
                    brushLayer->setChecked(true);
                    QVERIFY(fit && smart && skip && fit->isEnabled() && smart->isEnabled() && skip->isEnabled());
                    QVERIFY(fit->isChecked() && smart->isChecked() && !skip->isChecked());
                    fit->setChecked(false);
                    smart->setChecked(false);
                    skip->setChecked(true);
                    if (const auto shots = qEnvironmentVariable("IMAGINE_CAPTURES"); !shots.isEmpty())
                        dlg->grab().save(shots + QStringLiteral("/preferences-placement.png"));
                    if (accept) dlg->accept();
                });
                w.command(QStringLiteral("edit.preferences.general"))->trigger();
            };
            select(false);
            w.placeFile(false, file);
            QVERIFY(view->isTransforming() && s->doc().activeLayer()->smart);
            QCOMPARE(shownBox(w.tools().transform).width(), 60.);
            view->cancelTransform();
            QCOMPARE(s->doc().layerCount(), 1);
            select(true);
            const auto read = Preferences::load();
            QVERIFY(!read.resizeImageDuringPlace && !read.alwaysCreateSmartObjectsWhenPlacing && read.skipTransformWhenPlacing);
            QVERIFY(read.createNewLayerWhenBrushing && w.tools().createNewLayerWhenBrushing);
            const int before = s->history().index();
            w.placeFile(false, file);
            QVERIFY(!view->isTransforming() && !s->doc().activeLayer()->smart);
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(img::contentBounds(*s->doc().activeLayer()), (img::Rect{-51, -21, 161, 81}));
            s->undo();
            QCOMPARE(s->doc().layerCount(), 1);
        }
        // Un fichier lié et l'image d'un cadre restent des objets dynamiques.
        MainWindow again;
        again.show();
        QVERIFY(QTest::qWaitForWindowExposed(&again));
        auto* view = again.newDocument(60, 40, false);
        Session* s = view->session();
        again.placeFile(true, file);
        QVERIFY(!view->isTransforming() && s->doc().activeLayer()->smart);
        QCOMPARE(s->doc().activeLayer()->smart->linkedPath, file.toStdString());
        QCOMPARE(img::contentBounds(*s->doc().activeLayer()), (img::Rect{-51, -21, 161, 81}));
        const int frame = s->makeFrame(img::rectShape(10, 10, 40, 20), std::nullopt, QStringLiteral("Cadre 1"), -1);
        const int before = s->history().index();
        again.placeFile(false, file);
        QVERIFY(!view->isTransforming() && s->doc().layer(frame).smart);
        QCOMPARE(s->doc().active(), frame);
        QCOMPARE(img::contentBounds(s->doc().layer(frame)), (img::Rect{-51, -21, 161, 81}));
        QCOMPARE(s->history().index(), before + 1);
        s->undo();
        QVERIFY(s->doc().layer(frame).frame && img::frameContent(s->doc(), frame) == -1);

        // Le choix du calque de pixels reste indépendant de la transformation et du redimensionnement.
        prefs = Preferences::load(); // ce que la boîte a enregistré
        prefs.resizeImageDuringPlace = true;
        prefs.alwaysCreateSmartObjectsWhenPlacing = prefs.skipTransformWhenPlacing = false;
        prefs.save();
        MainWindow pixels;
        pixels.show();
        QVERIFY(QTest::qWaitForWindowExposed(&pixels));
        auto* c = pixels.newDocument(60, 40, false);
        pixels.placeFile(false, file);
        QVERIFY(c->isTransforming() && !c->session()->doc().activeLayer()->smart);
        QCOMPARE(pixels.tools().transform.box.width(), 60.);
        c->cancelTransform();
        QCOMPARE(c->session()->doc().layerCount(), 1);
        // L'état d'historique dit ce qui a été créé
        pixels.placeFile(false, file);
        c->commitTransform();
        QCOMPARE(c->session()->history().label(c->session()->history().index()), QStringLiteral("Importer une image"));
        pixels.placeFile(true, file);
        c->commitTransform();
        QVERIFY(c->session()->doc().activeLayer()->smart);
        QCOMPARE(c->session()->history().label(c->session()->history().index()), QStringLiteral("Importer et lier un objet dynamique"));
    }

    // Masque d'un calque entièrement verrouillé : ni densité ni contour progressif ; note du réglage Négatif
    void lockedMaskAndInvertNote()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        Session* s = w.newDocument(60, 40, false)->session();
        s->addMask(Session::MaskKind::RevealAll);
        img::Layer& l = s->doc().layer(s->doc().active());
        QVERIFY(l.mask);
        const int states = s->history().count();
        l.locks = img::LockAll;
        QVERIFY(!s->setMaskProperties(0.5f, 4.f, true));
        QVERIFY(l.mask->density == 1.f && l.mask->feather == 0.f);
        QCOMPARE(s->history().count(), states);
        l.locks = 0;
        QVERIFY(s->setMaskProperties(0.5f, 4.f, true));
        QCOMPARE(l.mask->density, 0.5f);
        s->newAdjustmentLayer({.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif 1"), QStringLiteral("Négatif"));
        QTRY_VERIFY(w.findChild<QLabel*>(QStringLiteral("adjustmentNote")));
        QCOMPARE(w.findChild<QLabel*>(QStringLiteral("adjustmentNote"))->text(), QStringLiteral("Aucune option pour Négatif"));
    }
};

static const UiTestsIn<UiTest08> registered;

#include "test_08.moc"

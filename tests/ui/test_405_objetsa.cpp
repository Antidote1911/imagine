#include "common.h"

#include "paintcursors.h"
#include "rulerline.h"
#include "selectmaskdialog.h"

class UiTest405ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1400, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        return c;
    }
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {})
    {
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::MouseButton button, Qt::MouseButtons held) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), button, held, mods);
            QApplication::sendEvent(c, &e);
        };
        send(QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, (a + b) / 2, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseMove, b, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
    }
    static bool close(QPointF a, QPointF b) { return std::abs(a.x() - b.x()) < 1e-6 && std::abs(a.y() - b.y()) < 1e-6; }
    // La règle du document et celle que la vue montre
    static bool rulerIs(CanvasWidget* c, QPointF a, QPointF b)
    {
        const auto& r = c->session()->doc().ruler;
        return r && c->ruler() && close({r->x1, r->y1}, a) && close({r->x2, r->y2}, b) && close(c->ruler()->start, a) && close(c->ruler()->end, b);
    }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    // Un calque rouge de 100,100 à 200,200 au-dessus de l'arrière-plan
    static int square(Session* s, const char* name = "Carré", img::Rect r = {100, 100, 100, 100})
    {
        s->addLayer();
        const int i = s->doc().active();
        s->editLayers(
            [&](img::Document& d) {
                d.layer(i).name = name;
                d.layer(i).pixels.fillRect(r, {200, 30, 30, 255});
                return true;
            },
            QStringLiteral("Carré"));
        return i;
    }

private slots:
    // La règle suit les rotations, les symétries, le recadrage et la zone de travail ; Annuler et Rétablir la remettent à sa
    // place dans la géométrie retrouvée. La poser ou la déplacer n'ajoute pas d'état, et reste (PhotoCraft transform_doc_marks)
    void rulerFollowsGeometry405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        w.setTool(Tool::Ruler);
        const int first = s->history().count();
        drag(c, {50, 60}, {150, 60});
        QVERIFY(rulerIs(c, {50, 60}, {150, 60}));
        QCOMPARE(s->history().count(), first);

        w.command(QStringLiteral("image.imageRotation.90cw"))->trigger();
        QCOMPARE(s->doc().width(), 300);
        QVERIFY(rulerIs(c, {240, 50}, {240, 150}));
        s->undo();
        QVERIFY(rulerIs(c, {50, 60}, {150, 60}));
        s->redo();
        QVERIFY(rulerIs(c, {240, 50}, {240, 150}));

        // Déplacée après la rotation, puis une étape sans géométrie : Annuler celle-ci garde la règle d'aujourd'hui
        const int turned = s->history().count();
        s->setRuler(img::Document::RulerLine{10, 20, 110, 20});
        QCOMPARE(s->history().count(), turned);
        s->selectMask(img::Mask::rect(300, 400, {20, 20, 50, 50}), QStringLiteral("Sélection"));
        s->setRuler(img::Document::RulerLine{10, 30, 110, 30});
        s->undo();
        QVERIFY(rulerIs(c, {10, 30}, {110, 30}));
        s->undo(); // la rotation : la règle posée avant elle
        QVERIFY(rulerIs(c, {50, 60}, {150, 60}));
        s->redo();
        QVERIFY(rulerIs(c, {10, 30}, {110, 30}));
        s->undo();

        w.command(QStringLiteral("image.imageRotation.flipCanvasHorizontal"))->trigger();
        QVERIFY(rulerIs(c, {350, 60}, {250, 60}));
        w.command(QStringLiteral("image.imageRotation.180"))->trigger();
        QVERIFY(rulerIs(c, {50, 240}, {150, 240}));
        s->undo();
        s->undo();
        QVERIFY(rulerIs(c, {50, 60}, {150, 60}));

        s->resizeCanvas(QRect(-10, -20, 420, 340), {255, 255, 255, 255});
        QVERIFY(rulerIs(c, {60, 80}, {160, 80}));
        s->undo();
        s->cropFrame(img::CropFrame{30, 40, 230, 140}, {});
        QCOMPARE(s->doc().width(), 200);
        QVERIFY(rulerIs(c, {20, 20}, {120, 20}));
        s->undo();
        QVERIFY(rulerIs(c, {50, 60}, {150, 60}));

        // Retirée : elle l'est dans tous les états de cette géométrie
        s->selectMask(img::Mask::rect(400, 300, {20, 20, 50, 50}), QStringLiteral("Sélection"));
        s->setRuler(std::nullopt);
        s->undo();
        QVERIFY(!s->doc().ruler && !c->ruler());
    }

    // Taille de l'image et le redressement retirent la règle ; Annuler la rend
    void rulerClearedAndBack405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        square(s);
        s->setRuler(img::Document::RulerLine{50, 60, 150, 70});
        s->resizeImage(200, 150, img::Resample::Bilinear);
        QVERIFY(!s->doc().ruler && !c->ruler());
        s->undo();
        QVERIFY(rulerIs(c, {50, 60}, {150, 70}));
        for (const bool crop : {true, false}) {
            QVERIFY(s->straighten({50, 60}, {150, 70}, crop));
            QVERIFY(!s->doc().ruler && !c->ruler());
            s->undo();
            QVERIFY(rulerIs(c, {50, 60}, {150, 70}));
        }
    }

    // Une règle simple n'a pas de croix à ses bouts ; un rapporteur a un point au sommet et une croix au bout (PhotoCraft #11988)
    void rulerEnds405()
    {
        const auto drawn = [](std::optional<QPointF> third) {
            QImage image(120, 100, QImage::Format_RGB32);
            image.fill(QColor(90, 90, 90));
            QPainter p(&image);
            drawRulerLine(p, {30, 50}, {90, 50}, third);
            p.end();
            return image;
        };
        const auto marked = [](const QImage& i, int x, int y) { return i.pixelColor(x, y) != QColor(90, 90, 90); };
        const QImage plain = drawn({}), angle = drawn(QPointF(30, 10));
        QVERIFY(marked(plain, 60, 50) && !marked(plain, 30, 46) && !marked(plain, 90, 46));
        QVERIFY(marked(angle, 27, 50) && marked(angle, 26, 10) && marked(angle, 34, 10) && !marked(angle, 90, 46));
    }

    // Un nouveau texte vertical a son nom dans l'historique (PhotoCraft #12058)
    void verticalTypeStep405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        for (const auto& [tool, name] : {std::pair{Tool::VerticalType, QStringLiteral("Calque de texte vertical")}, std::pair{Tool::Type, QStringLiteral("Calque de texte")}}) {
            w.setTool(tool);
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({tool == Tool::Type ? 40. : 300., 40}).toPoint());
            QVERIFY(c->isEditingText());
            QTest::keyClicks(c, QStringLiteral("abc"));
            c->commitText();
            QCOMPARE(label(c->session()), name);
        }
    }

    // Recadrage de perspective : sans cadre, Ctrl déplace le calque ; un cadre garde la touche (PhotoCraft #18083)
    void perspectiveCropCtrlMoves405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int i = square(s);
        const int from = s->doc().layer(i).x;
        const auto left = [&] { return s->doc().layer(i).x - from; };
        w.setTool(Tool::PerspectiveCrop);
        drag(c, {150, 150}, {190, 150}, Qt::ControlModifier);
        QVERIFY(!c->perspectiveQuad());
        QCOMPARE(left(), 40);
        drag(c, {20, 20}, {220, 160}, Qt::ControlModifier | Qt::AltModifier); // avec Alt, le cadre
        QVERIFY(c->perspectiveQuad());
        drag(c, {180, 150}, {200, 150}, Qt::ControlModifier);
        QCOMPARE(left(), 40);
        c->cancelCrop();
    }

    // Règle, Comptage et Annotation : Ctrl seul est le Déplacement ; avec Alt aussi, l'outil garde son appui (PhotoCraft #13457)
    void analysisToolsCtrlAlt405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int i = square(s);
        const int layers = s->doc().layerCount(), from = s->doc().layer(i).x;
        w.setTool(Tool::Ruler);
        drag(c, {150, 150}, {190, 150}, Qt::ControlModifier);
        QCOMPARE(s->doc().layer(i).x - from, 40);
        QVERIFY(!c->ruler());
        drag(c, {150, 150}, {190, 150}, Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(s->doc().layerCount(), layers); // pas de copie
        QCOMPARE(s->doc().layer(i).x - from, 40);
        QVERIFY(c->ruler());
    }

    // La déformation ouverte par le bouton de la barre sur une boîte intacte est une transformation manuelle ; la commande
    // garde son nom (PhotoCraft #17579)
    void warpToggleStep405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        square(s);
        auto& t = w.tools().transform;
        const auto bend = [&] {
            QVERIFY(t.warp);
            t.setWarpStyle(img::WarpStyle::Arc);
            t.warp->bend = 40;
            c->warpChanged();
            QVERIFY(c->commitTransform());
        };
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        c->toggleWarp();
        bend();
        QCOMPARE(label(s), QStringLiteral("Transformation manuelle"));
        s->undo();
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        bend();
        QCOMPARE(label(s), QStringLiteral("Déformation"));
        s->undo();
        // Rouverte par la commande depuis une boîte : son nom aussi
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        bend();
        QCOMPARE(label(s), QStringLiteral("Déformation"));
        s->undo();
        // Revenue à la boîte, la grille gardée : transformation manuelle
        w.command(QStringLiteral("edit.transform.warp"))->trigger();
        t.setWarpStyle(img::WarpStyle::Arc);
        t.warp->bend = 40;
        c->warpChanged();
        c->toggleWarp();
        QVERIFY(!t.warp && t.held);
        QVERIFY(c->commitTransform());
        QCOMPARE(label(s), QStringLiteral("Transformation manuelle"));
    }

    // Une forme tracée est un état au nom de son outil, sauf Rectangle et Étoile ; un tracé aussi (PhotoCraft #13244, #13354,
    // #13223, #13300, #13461)
    void shapeToolSteps405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const std::pair<Tool, QString> named[] = {{Tool::Line, QStringLiteral("Outil Trait")}, {Tool::Triangle, QStringLiteral("Outil Triangle")},
                                                  {Tool::EllipseShape, QStringLiteral("Outil Ellipse")}, {Tool::Polygon, QStringLiteral("Outil Polygone")},
                                                  {Tool::CustomShape, QStringLiteral("Outil Forme personnalisée")}};
        const auto draw = [&](Tool tool, QPointF a, QPointF b, bool alone = true) {
            w.setTool(tool);
            const int before = s->history().index();
            drag(c, a, b);
            const QString made = s->history().index() == before + 1 ? label(s) : QString();
            if (alone) s->undo(); // la suivante ne commence pas sur sa boîte
            return made;
        };
        for (const auto& [tool, name] : named) {
            w.setTool(tool);
            w.tools().shape.mode = ToolState::ShapeMode::Shape;
            w.tools().shape.newLayer = true;
            QCOMPARE(draw(tool, {40, 40}, {120, 110}), name);
        }
        QCOMPARE(draw(Tool::Rectangle, {40, 40}, {120, 110}), QStringLiteral("Nouveau calque de forme"));
        QCOMPARE(draw(Tool::Star, {40, 40}, {120, 110}), QStringLiteral("Nouveau calque de forme"));
        // Ajout avec la barre d'options : le Trait et la Forme personnalisée gardent leur nom
        w.setTool(Tool::Rectangle);
        draw(Tool::Rectangle, {40, 40}, {120, 110}, false);
        w.tools().shape.newLayer = false;
        w.tools().pathOp = img::PathOp::Combine;
        QCOMPARE(draw(Tool::Line, {150, 40}, {220, 110}), QStringLiteral("Outil Trait"));
        QCOMPARE(draw(Tool::EllipseShape, {150, 140}, {220, 200}), QStringLiteral("Ajouter une forme"));
        w.tools().shape.newLayer = true;
        s->undo();
        // Mode Tracé
        for (const auto& [tool, name] : named) {
            w.setTool(tool);
            w.tools().shape.mode = ToolState::ShapeMode::Path;
            QCOMPARE(draw(tool, {40, 40}, {120, 110}), name);
        }
        w.tools().shape.mode = ToolState::ShapeMode::Shape;
    }

    // Ctrl + clic droit : les calques sous le pointeur, avec tous les outils ; la Main choisie aussi (PhotoCraft #307, #20622)
    void ctrlRightClickLayers405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        square(s, "Dessous");
        const int top = square(s, "Dessus", {150, 150, 100, 100});
        const auto menu = [&](QPointF doc, Qt::KeyboardModifiers mods, const QString& choice = QStringLiteral("\x01")) {
            w.lastContextLabels_ = {QStringLiteral("aucun")};
            w.contextChoice_ = choice;
            const QPoint p = c->fromDoc(doc).toPoint();
            QContextMenuEvent e(QContextMenuEvent::Mouse, p, c->mapToGlobal(p), mods);
            QApplication::sendEvent(c, &e);
            w.contextChoice_ = QString();
            return w.lastContextLabels_;
        };
        const QStringList both{QStringLiteral("Dessus"), QStringLiteral("Dessous")};
        const QString ground = QString::fromStdString(s->doc().layer(0).name);
        for (const Tool tool : {Tool::Hand, Tool::Brush, Tool::Pen, Tool::Crop, Tool::Zoom}) {
            w.setTool(tool);
            QCOMPARE(menu({170, 170}, Qt::ControlModifier), both + QStringList{ground});
        }
        QCOMPARE(menu({110, 110}, Qt::ControlModifier), (QStringList{QStringLiteral("Dessous"), ground}));
        QCOMPARE(menu({-20, -20}, Qt::ControlModifier), QStringList{QStringLiteral("aucun")}); // rien dessous : pas de menu
        // Rectangle de sélection : Isoler les calques à la fin ; Dégradé, Ctrl + Alt : rien
        w.setTool(Tool::RectMarquee);
        const QStringList marquee = menu({170, 170}, Qt::ControlModifier);
        QCOMPARE(marquee.size(), 5);
        QCOMPARE(marquee[3], QStringLiteral("---"));
        w.setTool(Tool::Gradient);
        QCOMPARE(menu({170, 170}, Qt::ControlModifier | Qt::AltModifier), QStringList{QStringLiteral("aucun")});
        // Une ligne choisit son calque
        w.setTool(Tool::Hand);
        QCOMPARE(s->doc().active(), top);
        menu({170, 170}, Qt::ControlModifier, QStringLiteral("Dessous"));
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->name), QStringLiteral("Dessous"));
        // Sans Ctrl, le menu de la Main
        QCOMPARE(menu({170, 170}, {}).size(), 4);
    }

    // Une flèche déplace le calque d'un pixel d'écran, en pixels entiers du document ; Maj, toujours de dix (PhotoCraft #9511)
    void nudgeByScreenPixel405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        const int i = square(s);
        w.setTool(Tool::Move);
        const auto moved = [&](double zoom, Qt::KeyboardModifiers mods = {}) {
            c->zoomTo(zoom, c->rect().center());
            const int before = s->doc().layer(i).bounds().x;
            QTest::keyClick(c, Qt::Key_Right, mods);
            return s->doc().layer(i).bounds().x - before;
        };
        QCOMPARE(moved(1), 1);
        QCOMPARE(moved(0.5), 2);
        QCOMPARE(moved(0.25), 4);
        QCOMPARE(moved(2. / 3), 1);
        QCOMPARE(moved(2), 1);
        QCOMPARE(moved(0.25, Qt::ShiftModifier), 10);
    }

    // Le contour glissé au Lasso montre la flèche noire, même avec Maj ou Alt (PhotoCraft #19884)
    void lassoOutlineArrow405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        c->session()->selectMask(img::Mask::rect(400, 300, {100, 100, 100, 100}), QStringLiteral("Sélection"));
        w.setTool(Tool::Lasso);
        const auto send = [&](QEvent::Type type, QPointF doc, Qt::MouseButton button, Qt::MouseButtons held, Qt::KeyboardModifiers mods = {}) {
            const QPointF p = c->fromDoc(doc);
            QMouseEvent e(type, p, c->mapToGlobal(p), button, held, mods);
            QApplication::sendEvent(c, &e);
        };
        const QImage arrow = paintcursors::arrow(false, c->devicePixelRatioF()).pixmap().toImage();
        const auto shows = [&] { return c->cursor().pixmap().toImage() == arrow; };
        send(QEvent::MouseMove, {150, 150}, Qt::NoButton, Qt::NoButton);
        QVERIFY(!shows());
        send(QEvent::MouseButtonPress, {150, 150}, Qt::LeftButton, Qt::LeftButton);
        for (const auto mods : {Qt::KeyboardModifiers(), Qt::KeyboardModifiers(Qt::ShiftModifier), Qt::KeyboardModifiers(Qt::AltModifier)}) {
            send(QEvent::MouseMove, {170, 160}, Qt::NoButton, Qt::LeftButton, mods);
            QVERIFY(shows());
        }
        send(QEvent::MouseButtonRelease, {170, 160}, Qt::LeftButton, Qt::NoButton);
        send(QEvent::MouseMove, {171, 161}, Qt::NoButton, Qt::NoButton);
        QVERIFY(!shows());
    }

    // Une boîte de réglage laisse le zoom, l'épreuvage et les couleurs non imprimables à leurs raccourcis (PhotoCraft #14022)
    void viewKeysUnderDialog405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        square(c->session());
        const auto key = [&](const char* id) { return w.command(QLatin1String(id))->shortcut()[0]; };
        bool done = false;
        QTimer::singleShot(0, &w, [&] {
            auto* d = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(d);
            const auto closes = qScopeGuard([d] { d->reject(); });
            const double before = c->zoom();
            const auto press = [&](const char* id) { QTest::keyClick(d, key(id).key(), key(id).keyboardModifiers()); };
            press("view.zoomIn");
            QVERIFY(c->zoom() > before);
            press("view.zoomOut");
            QVERIFY(std::abs(c->zoom() - before) < 1e-6);
            const bool proof = w.command(QStringLiteral("view.proofColors"))->isChecked(), gamut = w.command(QStringLiteral("view.gamutWarning"))->isChecked();
            press("view.proofColors");
            QCOMPARE(w.command(QStringLiteral("view.proofColors"))->isChecked(), !proof);
            press("view.proofColors");
            press("view.gamutWarning");
            QCOMPARE(w.command(QStringLiteral("view.gamutWarning"))->isChecked(), !gamut);
            press("view.gamutWarning");
            // Les autres commandes restent à la fenêtre bloquée
            const int layers = c->session()->doc().layerCount();
            QTest::keyClick(d, Qt::Key_J, Qt::ControlModifier);
            QCOMPARE(c->session()->doc().layerCount(), layers);
            done = true;
        });
        w.command(QStringLiteral("image.adjustments.levels"))->trigger();
        QVERIFY(done);
    }

    // Sélectionner et masquer : la molette suit « Zoom avec la molette de défilement », et zoome avec Alt (PhotoCraft #21311)
    void selectMaskWheel405()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        square(c->session());
        c->session()->selectMask(img::Mask::rect(400, 300, {100, 100, 60, 60}), QStringLiteral("Sélection"));
        for (const bool zooms : {false, true}) {
            QSettings().setValue(QStringLiteral("prefs/wheelZooms"), zooms);
            bool done = false;
            QTimer::singleShot(0, &w, [&] {
                SelectMaskDialog* d = currentSelectMaskDialog();
                QVERIFY(d);
                const auto closes = qScopeGuard([d] { d->reject(); });
                auto* view = d->findChild<QWidget*>(QStringLiteral("selectMaskView"));
                QVERIFY(view);
                const auto turn = [&](Qt::KeyboardModifiers mods) {
                    const QString before = d->windowTitle(); // il dit le zoom
                    const QPointF at = view->rect().center();
                    QWheelEvent wheel(at, view->mapToGlobal(at), {}, {0, 240}, Qt::NoButton, mods, Qt::NoScrollPhase, false);
                    QApplication::sendEvent(view, &wheel);
                    return d->windowTitle() != before;
                };
                QCOMPARE(turn({}), zooms);
                QCOMPARE(turn(Qt::AltModifier), !zooms);
                QVERIFY(!turn(Qt::ControlModifier) || zooms);
                done = true;
            });
            w.command(QStringLiteral("select.selectAndMask"))->trigger();
            QVERIFY(done);
        }
        QSettings().remove(QStringLiteral("prefs/wheelZooms"));
    }
};

static const UiTestsIn<UiTest405ObjetsA> registered;

#include "test_405_objetsa.moc"

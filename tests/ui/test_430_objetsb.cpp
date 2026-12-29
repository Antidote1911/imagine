#include "common.h"

// Règles reprises de PhotoCraft : tracés copiés avec Alt, L et H des formes, noms des formes personnalisées, rotation par pas,
// échantillonnages et plans de travail, corbeille du masque vectoriel, panneaux pendant les déformations
class UiTest430ObjetsB : public UiTests {
    Q_OBJECT

    static bool shown(MainWindow& w)
    {
        w.resize(1200, 900);
        w.show();
        return QTest::qWaitForWindowExposed(&w);
    }

    static QPoint at(CanvasWidget* c, QPointF doc) { return c->viewRotation().map(c->fromDoc(doc)).toPoint(); }

    static void slide(QWidget* w, QPointF p, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent e(QEvent::MouseMove, p, w->mapToGlobal(p), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(w, &e);
    }

    static void move(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {}) { slide(c, at(c, doc), mods); }

    static void drag(CanvasWidget* c, std::initializer_list<QPointF> way, Qt::KeyboardModifiers mods = {})
    {
        QTest::mousePress(c, Qt::LeftButton, mods, at(c, *way.begin()));
        for (const QPointF& p : way) move(c, p, mods);
        QTest::mouseRelease(c, Qt::LeftButton, mods, at(c, *(way.end() - 1)));
    }

    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }

    static int named(Session* s, const char* name)
    {
        for (int i = 0; i < s->doc().layerCount(); ++i)
            if (s->doc().layer(i).name == name) return i;
        return -1;
    }

    static bool on(MainWindow& w, const char* name) { return w.findChild<LayersPanel*>()->findChild<QWidget*>(QLatin1String(name))->isEnabled(); }

    // Un calque « Bleu » de 60 × 40 en (100, 80), actif
    static CanvasWidget* blue(MainWindow& w)
    {
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        s->addLayer();
        s->doc().activeLayer()->name = "Bleu";
        s->doc().activeLayer()->pixels.fillRect({100, 80, 60, 40}, {0, 0, 255, 255});
        s->commit(QStringLiteral("Bleu"));
        return c;
    }

    static QDoubleSpinBox* field(MainWindow& w, const char* name)
    {
        for (auto* f : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>(QLatin1String(name)))
            if (f->isVisible()) return f;
        return nullptr;
    }

    static void type(QDoubleSpinBox* f, const QString& text)
    {
        f->setFocus();
        f->selectAll();
        QTest::keyClicks(f, text);
        QTest::keyClick(f, Qt::Key_Return);
    }

    // Répond à la question sur les formes dynamiques dès qu'elle s'ouvre
    static void answer(QObject* owner, QMessageBox::StandardButton with, int* asked)
    {
        auto* watch = new QTimer(owner);
        connect(watch, &QTimer::timeout, watch, [watch, with, asked] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box || box->objectName() != QLatin1String("liveShapePrompt")) return;
            watch->stop();
            watch->deleteLater();
            ++*asked;
            box->button(with)->click();
        });
        watch->start(5);
    }

private slots:
    // Sélection directe, Alt + glisser d'un segment d'une forme dynamique : Non enlève aussi les copies, Oui les garde en une étape
    // (PhotoCraft #13216)
    void refusedCopyOfALiveShape()
    {
        MainWindow w;
        QVERIFY(shown(w));
        QSettings().remove(QStringLiteral("dialogs/liveShapeToPathSkip"));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        w.setTool(Tool::Rectangle);
        drag(c, {{100, 80}, {140, 120}, {200, 180}});
        const auto shape = [&]() -> const img::VectorMask& { return *s->doc().activeLayer()->vmask; };
        QVERIFY(img::liveShape(shape()));
        const img::Path before = shape().path;
        const int state = s->history().index();
        w.setTool(Tool::DirectSelection);
        int asked = 0;
        for (const bool yes : {false, true}) {
            answer(&w, yes ? QMessageBox::Yes : QMessageBox::No, &asked);
            drag(c, {{150, 80}, {165, 95}, {190, 110}}, Qt::AltModifier);
            QCOMPARE(asked, yes ? 2 : 1);
            std::set<int> picked;
            for (const auto& [sub, knot] : c->pathSelection()) picked.insert(sub);
            QCOMPARE(shape().path.subpaths.size(), size_t(yes ? 2 : 1));
            QCOMPARE(picked, (std::set<int>{yes ? 1 : 0}));
            QCOMPARE(s->history().index(), state + yes);
            QCOMPARE(img::liveShape(shape()) != nullptr, !yes);
            if (!yes) QVERIFY(shape().path == before);
        }
        // Une copie ramenée à son départ ne demande rien et n'est pas gardée ; le sous-tracé reste choisi
        const int kept = s->history().index();
        const img::Path two = shape().path;
        drag(c, {{150, 80}, {165, 95}, {150, 80}}, Qt::AltModifier);
        QVERIFY(shape().path == two && s->history().index() == kept && c->pathSelection().size() == 4);
        s->setUnsaved(false);
    }

    // Sélection directe et Alt : depuis un segment, une copie du sous-tracé suit la souris ; depuis un point ou avec Maj, le
    // sous-tracé lui-même (PhotoCraft #13211)
    void directSelectionAltDrag()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        img::Subpath a, b;
        for (const auto& [x, y] : {std::pair{60., 60.}, {140., 60.}, {140., 120.}, {60., 120.}}) a.knots.push_back(img::Knot::corner(x, y));
        for (const auto& [x, y] : {std::pair{220., 60.}, {300., 60.}, {260., 120.}}) b.knots.push_back(img::Knot::corner(x, y));
        a.closed = b.closed = true;
        b.op = img::PathOp::Subtract;
        img::Path both;
        both.subpaths = {a, b};
        s->newPath(QStringLiteral("Deux"));
        s->doc().paths.back().path = both;
        s->commit(QStringLiteral("Deux"));
        const auto path = [&]() -> const img::Path& { return s->paths().front().path; };
        w.setTool(Tool::DirectSelection);
        const int state = s->history().index();
        QTest::mouseClick(c, Qt::LeftButton, Qt::AltModifier, at(c, {260, 60}));
        QCOMPARE(c->pathSelection().size(), size_t(3)); // un clic choisit le sous-tracé, sans étape
        QCOMPARE(s->history().index(), state);
        drag(c, {{260, 60}, {270, 100}, {280, 160}}, Qt::AltModifier);
        QCOMPARE(s->history().index(), state + 1);
        QCOMPARE(label(s), QStringLiteral("Faire glisser le tracé"));
        QCOMPARE(path().subpaths.size(), size_t(3));
        QVERIFY(path().subpaths[0] == a && path().subpaths[1] == b);
        QVERIFY(path().subpaths[2].op == b.op && std::abs(path().subpaths[2].knots[0].anchor.y - 160) < 1.5);
        QCOMPARE(c->pathSelection(), (std::set<std::pair<int, int>>{{2, 0}, {2, 1}, {2, 2}}));
        s->undo();
        for (const auto& [from, mods] : {std::pair{QPointF(100, 60), Qt::AltModifier | Qt::ShiftModifier}, {QPointF(60, 60), Qt::KeyboardModifiers(Qt::AltModifier)}}) {
            QTest::mouseClick(c, Qt::LeftButton, {}, at(c, {380, 280})); // plus rien de choisi
            drag(c, {from, from + QPointF(0, 30), from + QPointF(0, 60)}, mods);
            QCOMPARE(path().subpaths.size(), size_t(2));
            for (size_t k = 0; k < 4; ++k) QVERIFY(std::abs(path().subpaths[0].knots[k].anchor.y - a.knots[k].anchor.y - 60) < 1.5);
            QCOMPARE(s->history().index(), state + 1);
            s->undo();
        }
        s->setUnsaved(false);
    }

    // Maj, Alt ou les deux à l'appui choisissent l'opération, en une étape au nom de l'outil (PhotoCraft #13227, #13335, #13366)
    void shapeModifiersAtPress()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        const std::tuple<Tool, Qt::KeyboardModifiers, img::PathOp> cases[] = {
            {Tool::EllipseShape, Qt::ShiftModifier, img::PathOp::Combine},
            {Tool::Rectangle, Qt::AltModifier, img::PathOp::Subtract},
            {Tool::Triangle, Qt::ShiftModifier | Qt::AltModifier, img::PathOp::Intersect},
        };
        for (const auto& [tool, held, op] : cases) {
            w.setTool(Tool::Rectangle);
            drag(c, {{60, 60}, {120, 120}, {200, 180}});
            const int layers = s->doc().layerCount(), state = s->history().index();
            w.setTool(tool);
            QTest::mousePress(c, Qt::LeftButton, held, at(c, {150, 100}));
            for (const QPointF p : {QPointF(180, 130), QPointF(260, 220)}) move(c, p);
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(c, {260, 220}));
            QCOMPARE(s->doc().layerCount(), layers);
            QCOMPARE(s->history().index(), state + 1);
            const img::Path& path = s->doc().activeLayer()->vmask->path;
            QCOMPARE(path.subpaths.size(), size_t(2));
            QCOMPARE(path.subpaths.back().op, op);
            QVERIFY(label(s).contains(tool == Tool::EllipseShape ? QStringLiteral("llipse") : tool == Tool::Rectangle ? QStringLiteral("ectangle") : QStringLiteral("riangle")));
        }
        s->setUnsaved(false);
    }

    // L et H montrent aussi la forme que la Plume Courbure dessine (PhotoCraft #12907)
    void curvatureDraftSizeInOptions()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.resize(1900, 900);
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        w.tools().penShape = true;
        w.setTool(Tool::CurvaturePen);
        QTRY_VERIFY(field(w, "shapeWidth"));
        for (const QPointF p : {QPointF(50, 60), QPointF(150, 200)}) QTest::mouseClick(c, Qt::LeftButton, {}, at(c, p));
        QVERIFY(c->penDraftSize());
        QTRY_VERIFY(std::abs(field(w, "shapeWidth")->value() - 100) <= 1);
        QVERIFY(std::abs(field(w, "shapeHeight")->value() - 140) <= 1 && !field(w, "shapeWidth")->isEnabled());
        QTest::mouseClick(c, Qt::LeftButton, {}, at(c, {250, 60}));
        const auto size = c->penDraftSize();
        QVERIFY(size && size->height() >= 139); // la courbe passe sous le point du milieu
        QTRY_COMPARE(qRound(field(w, "shapeWidth")->value()), qRound(size->width()));
        QCOMPARE(qRound(field(w, "shapeHeight")->value()), qRound(size->height()));
        QTest::keyClick(c, Qt::Key_Return);
        QVERIFY(!c->penDraftSize());
        c->session()->setUnsaved(false);
    }

    // Contours du calque : le cadre d'un plan de travail, vide ou non ; toute l'image pour un remplissage (PhotoCraft #2413)
    void layerEdgesOfArtboardAndFill()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        w.command(QStringLiteral("view.show.layerEdges"))->trigger();
        s->newFillLayer(img::FillContent{}, QStringLiteral("Remplissage"), QStringLiteral("Couleur unie"));
        QVERIFY(s->doc().activeLayer()->fill);
        QCOMPARE(c->layerEdges(), (std::vector<img::Rect>{{0, 0, 400, 300}}));
        QVERIFY(s->makeArtboard(QRect(40, 30, 120, 90), QStringLiteral("Plan")) >= 0);
        QVERIFY(s->doc().activeLayer()->artboard);
        QCOMPARE(c->layerEdges(), (std::vector<img::Rect>{s->doc().activeLayer()->artboard->rect}));
        QCOMPARE(c->layerEdges().front().w, 120);
        s->setUnsaved(false);
    }

    // L et H d'une forme prennent des centièmes et une unité ; une saisie illisible ou hors des bornes est dite, comme pour Épaisseur
    // (PhotoCraft #22745, #28395, #28400)
    void shapeSizeFieldsReadLengths()
    {
        MainWindow w;
        QVERIFY(shown(w));
        w.resize(1900, 900);
        w.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        w.setTool(Tool::Rectangle);
        w.tools().shape.radii = {};
        drag(c, {{100, 80}, {140, 120}, {200, 180}});
        const auto size = [&] {
            const auto b = *s->doc().activeLayer()->vmask->path.curveBounds();
            return QSizeF(b[2] - b[0], b[3] - b[1]);
        };
        const auto alert = [&] { return w.findChild<QMessageBox*>(QStringLiteral("emptiedFieldAlert")); };
        QTRY_VERIFY(field(w, "shapeWidth") && field(w, "shapeWidth")->isEnabled());
        type(field(w, "shapeWidth"), QStringLiteral("80,25"));
        QTRY_VERIFY(std::abs(size().width() - 80.25) < 1e-3);
        QCOMPARE(field(w, "shapeWidth")->text(), QStringLiteral("80,25 px"));
        type(field(w, "shapeHeight"), QStringLiteral("60"));
        QTRY_VERIFY(std::abs(size().height() - 60) < 1e-3);
        QVERIFY(std::abs(size().width() - 80.25) < 1e-3); // l'autre côté n'est pas arrondi
        const double inch = 72 / 2.54;
        w.tools().textUnits.dpi = 72;
        type(field(w, "shapeWidth"), QStringLiteral("2 cm"));
        QTRY_VERIFY(std::abs(size().width() - 2 * inch) < 1e-3);
        QCOMPARE(field(w, "shapeWidth")->text(), QStringLiteral("2 cm"));
        type(field(w, "shapeWidth"), QStringLiteral("90 px"));
        QTRY_VERIFY(std::abs(size().width() - 90) < 1e-3);
        const int state = s->history().index();
        for (const char* name : {"shapeWidth", "shapeHeight", "shapeStrokeWidth"}) {
            const double kept = field(w, name)->value();
            type(field(w, name), QStringLiteral("abc"));
            QTRY_VERIFY2(alert(), name);
            QVERIFY(alert()->text().startsWith(QStringLiteral("Saisie numérique incorrecte.")));
            alert()->button(QMessageBox::Ok)->click();
            QTRY_VERIFY(!alert());
            QCOMPARE(field(w, name)->value(), kept);
            QCOMPARE(s->history().index(), state);
        }
        type(field(w, "shapeHeight"), QStringLiteral("0,2"));
        QTRY_VERIFY(alert());
        QVERIFY(alert()->text().contains(QStringLiteral("La valeur la plus proche a été insérée")));
        alert()->button(QMessageBox::Ok)->click();
        QTRY_VERIFY(!alert());
        QVERIFY(std::abs(size().height() - 1) < 1e-3);
        s->setUnsaved(false);
    }

    // Marionnette et déformation de perspective : seules les lignes attendent ; l'en-tête et l'historique restent clairs, et ce qui s'y
    // règle est gardé, que la déformation soit annulée ou validée
    void warpsLeaveTheHeaderLive()
    {
        MainWindow w;
        QVERIFY(shown(w));
        for (const char* command : {"edit.puppetWarp", "edit.perspectiveWarp"}) {
            for (const bool smart : {false, true}) {
                for (const bool keep : {false, true}) {
                    CanvasWidget* c = blue(w);
                    Session* s = c->session();
                    const int layer = s->doc().active();
                    if (smart) QVERIFY(s->editLayers([](img::Document& d) { return img::convertToSmartObject(d); }, QStringLiteral("Objet")));
                    const img::Rect whole = img::contentBounds(s->doc().layer(layer));
                    w.command(QLatin1String(command))->trigger();
                    QVERIFY(c->isPuppetWarping() || c->isPerspectiveWarping());
                    if (c->isPuppetWarping()) c->puppetSetPins({{.src = {105, 100}, .dst = {105, 100}}, {.src = {155, 100}, .dst = {150, 118}}}, {1});
                    else c->perspectiveSetPlanes({{{{{100, 80}, {160, 80}, {160, 120}, {100, 120}}}, {{{90, 70}, {160, 80}, {160, 120}, {95, 125}}}}}, 0);
                    QTRY_VERIFY(!on(w, "newLayerButton"));
                    for (const char* part : {"layerBlendMode", "panelOpacity", "fill", "layerFilterRow"}) QVERIFY2(on(w, part), part);
                    QVERIFY(w.findChild<HistoryPanel*>()->isEnabled());
                    const int before = s->history().index();
                    s->setSelectedOpacity(50);
                    s->commitLayerOpacity();
                    s->setSelectedBlend(img::BlendMode::Multiply);
                    s->setSelectedLock(img::LockPosition, true);
                    QVERIFY(c->isTransforming());
                    QCOMPARE(s->history().index(), before + 3);
                    c->setFocus();
                    QTest::keyClick(c, keep ? Qt::Key_Return : Qt::Key_Escape);
                    QVERIFY(!c->isTransforming());
                    const auto settings = [&] {
                        const img::Layer& l = s->doc().layer(layer);
                        return qRound(l.opacity / 2.55) == 50 && l.blend == img::BlendMode::Multiply && (l.locks & img::LockPosition);
                    };
                    QVERIFY(settings());
                    QCOMPARE(img::contentBounds(s->doc().layer(layer)) != whole, keep);
                    if (keep) s->undo();
                    // L'état enregistré pendant la déformation a ses pixels et son verrou
                    QVERIFY(settings());
                    QCOMPARE(img::contentBounds(s->doc().layer(layer)), whole);
                    s->undo();
                    QVERIFY(!(s->doc().layer(layer).locks & img::LockPosition));
                    QCOMPARE(img::contentBounds(s->doc().layer(layer)), whole);
                    s->setUnsaved(false);
                }
            }
        }
    }

    // Boîte de Transformer en cas de dépôt : Calques et Historique restent clairs ; une action y abandonne la boîte et part des pixels
    // d'avant, un défilement non (PhotoCraft cam_transform::cancel_stale)
    void contentMoveBoxGivesWayToThePanels()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(200, 120, true);
        c->fitToWindow();
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 200, 120}, {90, 140, 90, 255});
        s->doc().layer(0).pixels.fillRect({38, 54, 14, 3}, {250, 20, 20, 255});
        s->commit(QStringLiteral("Pinceau"));
        s->combineSelection(img::Mask::rect(200, 120, {34, 44, 22, 22}), img::Mask::Op::Replace, QStringLiteral("Lasso"));
        w.setTool(Tool::ContentAwareMove);
        auto* layers = w.findChild<LayersPanel*>();
        auto* list = w.findChild<HistoryPanel*>()->findChild<QListWidget*>(QStringLiteral("historyList"));
        const auto red = [&](int x) { return s->doc().layer(0).pixels.pixel(x, 55).r > 200; };
        const auto drop = [&] {
            drag(c, {{45, 55}, {95, 55}, {145, 55}});
            return c->contentMoveBoxUp() && QTest::qWaitFor([&] { return c->contentMovePreviewShown(); }, 20000);
        };
        const int state = s->history().index();
        QVERIFY(drop());
        QVERIFY(layers->isEnabled() && w.findChild<HistoryPanel*>()->isEnabled() && red(145));
        QWheelEvent wheel({5, 5}, list->viewport()->mapToGlobal(QPointF(5, 5)), {}, {0, -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(list->viewport(), &wheel);
        QVERIFY(c->contentMoveBoxUp());
        // Le bouton Nouveau calque : le calque d'avant garde ses pixels
        QTest::mouseClick(layers->findChild<QWidget*>(QStringLiteral("newLayerButton")), Qt::LeftButton);
        QVERIFY(!c->contentMoveBoxUp());
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->history().index(), state + 1);
        QVERIFY(red(45) && !red(145));
        s->undo();
        QVERIFY(red(45) && !red(145));
        // Un état d'avant, choisi dans l'historique
        s->setActiveLayer(0);
        QVERIFY(drop());
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualItemRect(list->item(s->history().snapshotCount())).center());
        QVERIFY(!c->contentMoveBoxUp());
        QTRY_VERIFY(s->history().index() < state);
        QVERIFY(!s->previewing());
        s->setUnsaved(false);
    }

    // Maj pendant une rotation : le tour va par pas de 15° depuis l'angle du départ, au cadre de transformation comme à la boîte de
    // Transformer en cas de dépôt (PhotoCraft #11099)
    void shiftRotationSnapsTheTurn()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = blue(w);
        const auto around = [](double r, double degrees) {
            const double a = degrees * std::numbers::pi / 180;
            return QPointF(130 + r * std::cos(a), 100 + r * std::sin(a));
        };
        w.command(QStringLiteral("edit.freeTransform"))->trigger();
        QVERIFY(c->isTransforming());
        const auto angle = [&] { return w.tools().transform.angle; };
        drag(c, {around(75, 5), around(75, 15), around(75, 30)});
        const double start = angle();
        QVERIFY(std::abs(start - 25) < 1.5 && std::abs(std::remainder(start, 15.0)) > 1);
        drag(c, {around(75, 60), around(75, 70), around(75, 78)}, Qt::ShiftModifier);
        QVERIFY(std::abs(angle() - start - 15) < 1e-6);
        // Par-dessus la demi-tour, le tour reste celui de la souris
        drag(c, {around(75, 170), around(75, 178), around(75, 188)}, Qt::ShiftModifier);
        QVERIFY(std::abs(angle() - start - 30) < 1e-6);
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Escape);
        c->session()->setUnsaved(false);
    }

    // Les échantillonnages de couleur suivent l'image quand un plan de travail agrandit le canevas en haut ou à gauche (PhotoCraft
    // #9302)
    void samplersFollowAGrownCanvas()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        const std::vector<QPoint> points{{20, 30}, {390, 290}};
        s->setSamplers(points);
        const auto shifted = [&](QPoint by) { return s->samplers() == std::vector<QPoint>{points[0] + by, points[1] + by}; };
        // Nouveau plan de travail tracé au-delà du bord
        QVERIFY(s->makeArtboard(QRect(-50, -40, 200, 150), QStringLiteral("Plan 1")) >= 0);
        const QPoint first(s->docRect().width() - 400, s->docRect().height() - 300);
        QVERIFY(first.x() >= 50 && first.y() >= 40);
        QVERIFY(shifted(first));
        s->undo();
        QVERIFY(shifted({}));
        s->redo();
        QVERIFY(shifted(first));
        // « + » à gauche, puis une flèche qui pousse le plan hors du canevas
        const int board = s->doc().active();
        const QSize was = s->docRect().size();
        QVERIFY(s->editLayers([&](img::Document& d) { return img::addArtboardBeside(d, board, img::ArtboardSide::Left, false, "Plan 2") >= 0; }, QStringLiteral("Nouveau plan de travail")));
        const QPoint second = first + QPoint(s->docRect().width() - was.width(), s->docRect().height() - was.height());
        QVERIFY(shifted(second));
        for (size_t k = 0; k < points.size(); ++k)
            QCOMPARE(QPoint(s->doc().samplers[k][0], s->doc().samplers[k][1]), s->samplers()[k]);
        const img::Rect r = s->doc().activeLayer()->artboard->rect;
        const bool atLeft = r.x == 0;
        const int width = s->docRect().width();
        w.setTool(Tool::Artboard);
        c->setFocus();
        QTest::keyClick(c, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(s->docRect().width(), width + (atLeft ? 10 : 0));
        QVERIFY(shifted(second + QPoint(atLeft ? 10 : 0, 0)));
        s->setUnsaved(false);
    }

    // Un calque de forme personnalisée porte le nom de sa forme, chacune comptée à part ; un nom qui finit par un numéro reste tel quel
    // (PhotoCraft #13459)
    void customShapeLayersCountPerShape()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        c->fitToWindow();
        Session* s = c->session();
        w.setTool(Tool::CustomShape);
        w.tools().shape.newLayer = true;
        const auto pick = [&](const QString& name) {
            const auto& all = ShapeLibrary::instance().groups();
            for (size_t g = 0; g < all.size(); ++g)
                for (size_t k = 0; k < all[g].items.size(); ++k)
                    if (all[g].items[k].name == name.toStdString()) {
                        qobject_cast<ShapePicker*>(w.panel(QStringLiteral("shapes")))->choose(int(g), int(k));
                        return true;
                    }
            return false;
        };
        QStringList names;
        double y = 10;
        for (const QString& shape : {QStringLiteral("Flèche droite"), QStringLiteral("Flèche droite"), QStringLiteral("Croissant de lune"), QStringLiteral("Flèche droite")}) {
            QVERIFY2(pick(shape), qPrintable(shape));
            drag(c, {{60, y}, {90, y + 30}, {120, y + 55}}); // loin du cadre de la précédente
            y += 70;
            names << QString::fromStdString(s->doc().activeLayer()->name);
        }
        QCOMPARE(names, (QStringList{QStringLiteral("Flèche droite 1"), QStringLiteral("Flèche droite 2"), QStringLiteral("Croissant de lune 1"), QStringLiteral("Flèche droite 3")}));
        const img::Path path = s->doc().activeLayer()->vmask->path;
        for (int k = 0; k < 2; ++k) {
            const int made = s->newShapeLayer(path, {}, QStringLiteral("Logo 7"));
            QCOMPARE(s->doc().layer(made).name, std::string("Logo 7"));
        }
        s->setUnsaved(false);
    }

    // Réinitialiser les caractères : la langue du calque reste, et le corps de l'outil descend à 0,01 pt, le minimum sur un calque
    // agrandi (PhotoCraft #17954, #12053)
    void resetCharacterKeepsLanguageAndSmallSize()
    {
        MainWindow w;
        QVERIFY(shown(w));
        CanvasWidget* c = w.newDocument(400, 300, true);
        Session* s = c->session();
        img::TextContent t = ToolState::startText();
        t.text = "Abc";
        t.m = {1, 0, 0, 1, 40, 100}, t.size = 40, t.tracking = 120, t.language = "de-DE";
        const int layer = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        auto* panel = qobject_cast<CharacterPanel*>(w.panel(QStringLiteral("character")));
        QVERIFY(panel);
        const auto text = [&]() -> const img::TextContent& { return *s->doc().layer(layer).text; };
        const auto reset = [&] {
            QMenu menu;
            panel->fillMenu(menu);
            menu.actions().last()->trigger();
        };
        w.setTool(Tool::Type);
        s->setActiveLayer(0);
        s->setActiveLayer(layer);
        w.tools().textDefault.size = 0.05f;
        reset();
        QVERIFY(std::abs(text().size - 0.05f) < 1e-5 && text().tracking == 0);
        QCOMPARE(text().language, std::string("de-DE"));
        img::TextContent big = text();
        big.tracking = 80;
        big.transform({10, 0, 0, 10, 0, 0});
        s->setLayerText(layer, big);
        s->commitText(QStringLiteral("Agrandi"));
        reset();
        QVERIFY(std::abs(text().size - 0.01f) < 1e-6 && text().tracking == 0);
        s->setUnsaved(false);
    }

    // Masque vectoriel déposé sur la corbeille : la question d'abord, sauf avec Alt ou après « Ne plus afficher » ; le calque reste
    // (PhotoCraft #3119, #19602, #19603)
    void vectorMaskOnTheTrash()
    {
        MainWindow w;
        QVERIFY(shown(w));
        const QString key = QStringLiteral("dialogs/trashVectorMaskSkip");
        QSettings().remove(key);
        CanvasWidget* c = blue(w);
        Session* s = c->session();
        QVERIFY(s->addVectorMask(0));
        auto* panel = w.findChild<LayersPanel*>();
        const uint64_t uid = s->doc().activeLayer()->uid;
        const auto masked = [&] { return s->doc().activeLayer()->vmask.has_value(); };
        const int state = s->history().index();
        int asked = 0;
        const auto drop = [&](bool alt, bool ok, bool skip) {
            QTimer watch;
            connect(&watch, &QTimer::timeout, &watch, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box || box->objectName() != QLatin1String("vectorMaskTrashPrompt")) return;
                watch.stop();
                ++asked;
                box->checkBox()->setChecked(skip);
                box->button(ok ? QMessageBox::Ok : QMessageBox::Cancel)->click();
            });
            watch.start(5);
            panel->droppedVectorMaskOnTrash(alt);
        };
        drop(false, false, true); // Annuler ne retient rien
        QVERIFY(asked == 1 && masked() && !QSettings().contains(key));
        QCOMPARE(s->history().index(), state);
        drop(false, true, false);
        QVERIFY(asked == 2 && !masked() && !QSettings().contains(key));
        QCOMPARE(label(s), QStringLiteral("Supprimer le masque vectoriel"));
        QCOMPARE(s->doc().activeLayer()->uid, uid);
        s->undo();
        drop(true, false, false); // Alt : tout de suite
        QVERIFY(asked == 2 && !masked());
        s->undo();
        drop(false, true, true);
        QVERIFY(asked == 3 && !masked() && QSettings().value(key).toBool());
        s->undo();
        drop(false, false, false); // retenu : sans question
        QVERIFY(asked == 3 && !masked());
        s->undo();
        s->setSelectedLock(img::LockAll, true); // Verrouiller tout : rien
        drop(true, false, false);
        QVERIFY(masked());
        s->setSelectedLock(img::LockAll, false);
        QSettings().remove(key);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest430ObjetsB> registered;
#include "test_430_objetsb.moc"

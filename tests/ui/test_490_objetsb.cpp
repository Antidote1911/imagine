#include "common.h"

#include "mainwindow_p.h"

// Passage sur un écran X11 : sélections, tranches, repères, tracés
class UiTest490ObjetsB : public UiTests {
    Q_OBJECT

    static void key(QWidget* to, int k)
    {
        QKeyEvent press(QEvent::KeyPress, k, Qt::NoModifier), release(QEvent::KeyRelease, k, Qt::NoModifier);
        QApplication::sendEvent(to, &press);
        QApplication::sendEvent(to, &release);
    }
    static void drive(QWidget* to, QPoint at, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent move(QEvent::MouseMove, at, to->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(to, &move);
    }
    // Un document de 200 pixels, à 100 %
    static CanvasWidget* open(MainWindow& w)
    {
        w.resize(1200, 850);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        if (!QTest::qWaitFor([&] { return canvas->width() > 300; })) return nullptr;
        canvas->zoomTo(1., QRectF(canvas->rect()).center());
        return canvas;
    }

private slots:
    // Maj + Alt, ou Alt, sans rien de sélectionné : une nouvelle sélection ; le bouton Intersection de la barre d'options, lui,
    // reste ce qu'il est (PhotoCraft #1106)
    void altWithoutSelectionDrawsANewOne()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc(QPointF(x, y)).toPoint(); };
        int alerts = 0;
        QTimer poll;
        connect(&poll, &QTimer::timeout, &w, [&] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) ++alerts, box->accept();
        });
        poll.start(10);
        const auto draw = [&](Qt::KeyboardModifiers mods) {
            s->deselect();
            QTest::mousePress(canvas, Qt::LeftButton, mods, at(60, 60));
            drive(canvas, at(90, 90), mods);
            drive(canvas, at(120, 120), mods);
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, at(120, 120));
            QTest::qWait(40);
            return s->doc().hasSelection();
        };
        const auto both = Qt::ShiftModifier | Qt::AltModifier;
        for (const Tool tool : {Tool::EllipseMarquee, Tool::RectMarquee, Tool::Lasso}) {
            w.setTool(tool);
            for (const Qt::KeyboardModifiers mods : {both, Qt::KeyboardModifiers(Qt::AltModifier)}) {
                if (tool == Tool::Lasso) { // Alt tenu garde le contour du Lasso ouvert : il se ferme touches relâchées
                    s->deselect();
                    QTest::mousePress(canvas, Qt::LeftButton, mods, at(60, 60));
                    drive(canvas, at(120, 60));
                    drive(canvas, at(120, 120));
                    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, at(120, 120));
                    QTest::qWait(40);
                    QVERIFY(s->doc().hasSelection());
                } else {
                    QVERIFY(draw(mods));
                }
                QCOMPARE(alerts, 0);
            }
        }
        w.setTool(Tool::EllipseMarquee);
        w.tools().selectionOp = img::Mask::Op::Intersect;
        QVERIFY(!draw({}));
        QCOMPARE(alerts, 1);
        w.tools().selectionOp = img::Mask::Op::Replace;
        s->setUnsaved(false);
    }

    // Une rangée se voit dès l'appui, avant tout mouvement
    void rowShowsOnPress()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        w.setTool(Tool::SingleRowMarquee);
        const QPoint at = canvas->fromDoc(QPointF(100, 100)).toPoint();
        QTest::mouseMove(canvas, at);
        QTest::qWait(60);
        QTest::qWaitFor([&] { return !canvas->isHidden(); });
        struct Painted : QObject {
            int count = 0;
            bool eventFilter(QObject*, QEvent* e) override { return count += e->type() == QEvent::Paint, false; }
        } painted;
        QCoreApplication::processEvents();
        canvas->installEventFilter(&painted);
        QMouseEvent press(QEvent::MouseButtonPress, at, canvas->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &press);
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        QVERIFY(painted.count > 0);
        QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, at);
        canvas->session()->setUnsaved(false);
    }

    // Échap, bouton tenu, remet la tranche, le repère et le point du tracé où ils étaient ; rien de neuf ne se fait et l'historique
    // ne bouge pas (PhotoCraft, EditEvent::Cancel)
    void escapeCancelsHandleDrags()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        const auto at = [&](double x, double y) { return canvas->fromDoc(QPointF(x, y)).toPoint(); };
        const auto abandoned = [&](QPoint from, QPoint to, Qt::KeyboardModifiers mods = {}) {
            const int state = s->history().index();
            QTest::mousePress(canvas, Qt::LeftButton, mods, from);
            drive(canvas, (from + to) / 2, mods);
            drive(canvas, to, mods);
            key(canvas, Qt::Key_Escape);
            drive(canvas, to + QPoint(5, 5), mods); // la suite du mouvement ne reprend pas le geste
            QTest::mouseRelease(canvas, Qt::LeftButton, mods, to);
            return s->history().index() == state;
        };
        // Tranche : tracée, redimensionnée, déplacée
        w.setTool(Tool::Slice);
        QVERIFY(abandoned(at(20, 20), at(80, 80)));
        QVERIFY(s->doc().slices.empty());
        const uint32_t id = s->addSlice({50, 50, 60, 60}, QStringLiteral("t"));
        s->selectSlices({id});
        w.setTool(Tool::SliceSelect);
        const img::Rect was = s->slice(id)->rect;
        QVERIFY(abandoned(at(110, 110), at(150, 140)));
        QCOMPARE(s->slice(id)->rect, was);
        QVERIFY(abandoned(at(80, 80), at(100, 60)));
        QCOMPARE(s->slice(id)->rect, was);
        // Repère, déplacé
        w.setTool(Tool::Move);
        s->addGuide({.vertical = true, .position = 100}, QStringLiteral("Repère"));
        QVERIFY(abandoned(at(100, 180), at(140, 180)));
        QCOMPARE(s->doc().guides.size(), size_t{1});
        QCOMPARE(s->doc().guides[0].position, 100.0);
        s->removeGuides({0}, QStringLiteral("Repère"));
        // Point d'un tracé, puis tout le tracé
        s->newPath(QStringLiteral("Tracé 1"));
        s->pathAt(0)->subpaths = {img::Subpath{.closed = true, .knots = {img::Knot::corner(30, 30), img::Knot::corner(150, 30), img::Knot::corner(150, 150), img::Knot::corner(30, 150)}}};
        s->pathEdited(QStringLiteral("Tracé"));
        const img::Path path = *s->pathAt(0);
        w.setTool(Tool::DirectSelection);
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, at(150, 90));
        QVERIFY(abandoned(at(150, 30), at(180, 60)));
        QCOMPARE(*s->pathAt(0), path);
        w.setTool(Tool::PathSelection);
        QVERIFY(abandoned(at(90, 90), at(110, 120)));
        QCOMPARE(*s->pathAt(0), path);
        QVERIFY(abandoned(at(90, 90), at(110, 120), Qt::AltModifier)); // la copie s'en va aussi
        QCOMPARE(*s->pathAt(0), path);
        s->setActivePath(-1);
        // Forme, Sélection d'objet, rectangle de zoom
        for (const Tool tool : {Tool::Rectangle, Tool::Line, Tool::CustomShape, Tool::ObjectSelection}) {
            w.setTool(tool);
            QVERIFY(abandoned(at(20, 20), at(120, 90)));
            QCOMPARE(s->doc().layerCount(), 1);
            QVERIFY(!s->doc().hasSelection());
        }
        s->setUnsaved(false);
    }

    // Le carré entre les deux barres de défilement ne montre pas l'image, et un clic n'y peint rien
    void scrollBarsCornerIsPlain()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        canvas->zoomTo(20., QRectF(canvas->rect()).center());
        auto* corner = canvas->findChild<QWidget*>(QStringLiteral("canvasScrollCorner"));
        QVERIFY(corner && corner->isVisible());
        QCOMPARE(corner->geometry().topLeft(), QPoint(canvas->verticalScrollBar()->x(), canvas->horizontalScrollBar()->y()));
        QCOMPARE(corner->geometry().bottomRight(), canvas->rect().bottomRight());
        const QPoint at = corner->geometry().center();
        QCOMPARE(QColor(canvas->grab().toImage().pixelColor(at)).rgb(), corner->palette().color(QPalette::Window).rgb());
        w.setTool(Tool::Brush);
        const int state = canvas->session()->history().index();
        QTest::mouseClick(corner, Qt::LeftButton);
        QCOMPARE(canvas->session()->history().index(), state);
        canvas->setScreenMode(2);
        QVERIFY(!corner->isVisible());
    }

    // Sans calque actif, l'onglet ne nomme rien : « (RVB/8) », jamais « (, RVB/8) »
    void tabNamesNoLayer()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->addLayer();
        QTabWidget* tabs = w.documentArea()->tabs();
        const auto title = [&] { return tabs->tabText(tabs->currentIndex()); };
        QTRY_VERIFY(title().contains(QStringLiteral(", RVB/8")));
        s->deselectLayers();
        QTRY_VERIFY2(title().contains(QStringLiteral("(RVB/8")), qPrintable(title()));
        s->setUnsaved(false);
    }

    // Sélectionner et masquer : le trait en cours est d'une seule teinte, d'un bout à l'autre
    void selectMaskStrokeIsEven()
    {
        img::Document doc(200, 200);
        doc.layer(doc.addLayer("Photo")).pixels.fillRect({0, 0, 200, 200}, {255, 0, 0, 255});
        doc.setSelection(img::Mask::rect(200, 200, {0, 0, 200, 200}));
        Session s(std::move(doc), QStringLiteral("Test"));
        SelectMaskDialog d(nullptr, &s, false);
        d.show();
        QVERIFY(QTest::qWaitForWindowExposed(&d));
        d.setView(SelectMaskDialog::View::MarchingAnts);
        auto* view = d.findChild<QWidget*>(QStringLiteral("selectMaskView"));
        QVERIFY(view);
        QTRY_VERIFY(!d.previewPending());
        d.setTool(SelectMaskDialog::Tool::Brush);
        const QPoint c = view->rect().center();
        QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, c - QPoint(60, 0));
        for (int x = -50; x <= 40; x += 10) drive(view, c + QPoint(x, 0));
        const QImage shot = view->grab().toImage();
        const double ratio = shot.devicePixelRatio();
        std::set<QRgb> tints;
        for (int x = -56; x <= 20; ++x) tints.insert(shot.pixel((QPointF(c + QPoint(x, 0)) * ratio).toPoint()));
        key(view, Qt::Key_Escape);
        QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, c);
        QCOMPARE(tints.size(), size_t{1});
        d.reject();
    }

    // Pixelliser › Tous les calques : grisé avec des calques de pixels, des groupes et des réglages ; un texte, une forme, un
    // remplissage ou un masque vectoriel le propose, quel que soit le calque actif (PhotoCraft #30595)
    void rasterizeAllFollowsEveryLayer()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w);
        QVERIFY(canvas);
        Session* s = canvas->session();
        QAction* all = w.command(QStringLiteral("layer.rasterize.allLayers"));
        s->addLayer();
        QTRY_VERIFY(!all->isEnabled());
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::Invert}, QStringLiteral("Négatif"), QStringLiteral("Négatif"));
        QTRY_VERIFY(!all->isEnabled());
        const int base = s->history().index();
        const std::vector<std::function<void()>> kinds = {
            [&] {
                img::Path p;
                p.subpaths = {img::Subpath{.closed = true, .knots = {img::Knot::corner(10, 10), img::Knot::corner(60, 10), img::Knot::corner(60, 60)}}};
                s->newShapeLayer(p, img::ToolColor(img::Rgba8{255, 0, 0, 255}), QStringLiteral("Forme"));
            },
            [&] { w.command(QStringLiteral("layer.vectorMask.revealAll"))->trigger(); },
        };
        for (const auto& make : kinds) {
            make();
            QTRY_VERIFY(all->isEnabled());
            for (int i = 0; i < s->doc().layerCount(); ++i) {
                s->setActiveLayer(i);
                QTRY_VERIFY(all->isEnabled());
            }
            all->trigger();
            QTRY_VERIFY(!all->isEnabled());
            s->jumpTo(base);
            QTRY_VERIFY(!all->isEnabled());
        }
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest490ObjetsB> registered;
#include "test_490_objetsb.moc"

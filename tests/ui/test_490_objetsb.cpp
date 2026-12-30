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
};

static const UiTestsIn<UiTest490ObjetsB> registered;
#include "test_490_objetsb.moc"

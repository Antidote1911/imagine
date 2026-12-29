#include "common.h"

class UiTest429ObjetsA : public UiTests {
    Q_OBJECT
    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300)
    {
        w.resize(1800, 900);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* c = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return c->width() > 100; })) return nullptr;
        w.command(QStringLiteral("view.actualPixels"))->trigger();
        c->setFocus();
        return c;
    }
    static void mouse(CanvasWidget* c, QEvent::Type type, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPointF p = c->fromDoc(doc);
        const bool move = type == QEvent::MouseMove;
        QMouseEvent e(type, p, c->mapToGlobal(p), move ? Qt::NoButton : Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, mods);
        QApplication::sendEvent(c, &e);
    }
    static void click(CanvasWidget* c, QPointF at)
    {
        mouse(c, QEvent::MouseMove, at);
        mouse(c, QEvent::MouseButtonPress, at);
        mouse(c, QEvent::MouseButtonRelease, at);
        QTest::qWait(QApplication::doubleClickInterval() / 40);
    }
    static img::TextContent content(const std::string& text, double x = 40, double y = 100, float size = 40)
    {
        img::TextContent t;
        t.text = text;
        t.size = size;
        t.m = {1, 0, 0, 1, x, y};
        return t;
    }
    static int addText(Session* s, const img::TextContent& t)
    {
        const int i = s->newTextLayer(t);
        s->commitText(QStringLiteral("Texte"));
        return i;
    }
    static QAction* cmd(MainWindow& w, const char* id) { return w.command(QLatin1String(id)); }
    static void rightClick(CanvasWidget* c, QPointF doc, Qt::KeyboardModifiers mods = {})
    {
        const QPoint at = c->fromDoc(doc).toPoint();
        QContextMenuEvent e(QContextMenuEvent::Mouse, at, c->mapToGlobal(at), mods);
        QApplication::sendEvent(c, &e);
    }
    // L'image d'un curseur peint, sans le mettre à la place du pointeur
    static bool sameCursor(const QCursor& a, const QCursor& b) { return a.hotSpot() == b.hotSpot() && a.pixmap().toImage() == b.pixmap().toImage(); }
    static void space(CanvasWidget* c, bool down) { down ? QTest::keyPress(c, Qt::Key_Space) : QTest::keyRelease(c, Qt::Key_Space); }

private slots:
    // Plume Courbure : un autre document affiché puis le premier ne change ni le tracé en cours, ni son historique. Échap ou un autre
    // outil y met fin comme sans détour (PhotoCraft #33419)
    void curvaturePenAcrossDocuments429()
    {
        MainWindow w;
        CanvasWidget* other = open(w);
        QVERIFY(other);
        const QPointF at[] = {{30, 120}, {70, 60}, {110, 120}, {150, 60}, {180, 120}};
        const auto show = [&](CanvasWidget* c) {
            w.documentArea()->tabs()->setCurrentIndex(w.documentArea()->indexOf(c));
            c->setFocus();
        };
        const auto fresh = [&] {
            CanvasWidget* c = w.newDocument(400, 300, true);
            w.command(QStringLiteral("view.actualPixels"))->trigger();
            w.setTool(Tool::CurvaturePen);
            c->setFocus();
            return c;
        };
        const auto work = [](CanvasWidget* c) { return c->session()->paths().empty() ? img::Path() : c->session()->paths().back().path; };
        const auto steps = [](CanvasWidget* c) {
            QStringList out;
            for (int i = 0; i < c->session()->history().count(); ++i) out << QString::fromStdString(c->session()->history().label(i));
            return out;
        };
        CanvasWidget* plain = fresh();
        for (const QPointF& p : at) click(plain, p);
        QCOMPARE(work(plain).subpaths.size(), size_t(1));
        QCOMPARE(work(plain).subpaths[0].knots.size(), size_t(5));
        for (const int before : {1, 3}) {
            CanvasWidget* c = fresh();
            for (int i = 0; i < 5; ++i) {
                if (i == before) {
                    show(other);
                    QVERIFY(w.currentCanvas() == other);
                    show(c);
                }
                click(c, at[i]);
            }
            QVERIFY(work(c) == work(plain));
            QCOMPARE(steps(c), steps(plain));
            // Dessiner dans l'autre document entre-temps n'y change rien non plus
            CanvasWidget* mixed = fresh();
            CanvasWidget* side = fresh();
            show(mixed);
            for (int i = 0; i < 5; ++i) {
                if (i == before) {
                    show(side);
                    click(side, {200, 200});
                    click(side, {240, 160});
                    show(mixed);
                }
                click(mixed, at[i]);
            }
            QVERIFY(work(mixed) == work(plain));
            QCOMPARE(work(side).subpaths.size(), size_t(1));
        }
        for (const int end : {0, 1}) { // Échap, un autre outil au retour
            CanvasWidget* c = fresh();
            for (int i = 0; i < 3; ++i) click(c, at[i]);
            show(other);
            if (end) w.setTool(Tool::Move);
            show(c);
            if (end) w.setTool(Tool::CurvaturePen);
            else QTest::keyClick(c, Qt::Key_Escape);
            const img::Path was = work(c);
            click(c, {250, 200});
            click(c, {300, 240});
            QCOMPARE(work(c).subpaths.size(), was.subpaths.size() + 1);
            QVERIFY(work(c).subpaths[0] == was.subpaths[0]);
        }
        for (auto* c : w.findChildren<CanvasWidget*>()) c->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest429ObjetsA> registered;
#include "test_429_objetsa.moc"

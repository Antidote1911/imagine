#include "common.h"

class UiTest422ObjetsA : public UiTests {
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
    static void drag(CanvasWidget* c, QPointF a, QPointF b, Qt::KeyboardModifiers mods = {})
    {
        mouse(c, QEvent::MouseButtonPress, a, mods);
        mouse(c, QEvent::MouseMove, (a + b) / 2, mods);
        mouse(c, QEvent::MouseMove, b, mods);
        mouse(c, QEvent::MouseButtonRelease, b, mods);
    }
    static QString label(Session* s) { return QString::fromStdString(s->history().label(s->history().index())); }
    static void select(Session* s, QRect r)
    {
        s->combineSelection(img::Mask::rect(s->doc().width(), s->doc().height(), {r.x(), r.y(), r.width(), r.height()}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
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
    static void addLayer(Session* s, const QString& name) { s->newLayer(name, 0, img::BlendMode::Normal, 100, false, {}); }

private slots:
    // Mode Nouvelle sélection : un clic dans la sélection la désélectionne en un état, un glisser déplace son contour ; Maj et
    // Alt gardent leur geste (PhotoCraft #11782, #12853, #18116)
    void clickInsideDeselects422()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        Session* s = c->session();
        for (const Tool t : {Tool::RectMarquee, Tool::EllipseMarquee, Tool::Lasso, Tool::PolygonLasso, Tool::MagicWand}) {
            w.setTool(t);
            w.tools().selectionOp = img::Mask::Op::Replace;
            const QByteArray name = QByteArray::number(int(t));
            select(s, {60, 60, 120, 90});
            int before = s->history().index();
            drag(c, {100, 100}, {100, 100});
            QVERIFY2(!s->doc().hasSelection(), name);
            QCOMPARE(s->history().index(), before + 1);
            QCOMPARE(label(s), QStringLiteral("Désélectionner"));
            // Le glisser déplace le contour
            select(s, {60, 60, 120, 90});
            before = s->history().index();
            drag(c, {100, 100}, {137, 121});
            QVERIFY2(s->doc().hasSelection(), name);
            const img::Rect b = s->doc().selection().bounds();
            QVERIFY2(b.x == 97 && b.y == 81 && b.w == 120, name);
            QCOMPARE(s->history().index(), before + 1);
            // Revenu à son départ, il garde la sélection sans état
            select(s, {60, 60, 120, 90});
            before = s->history().index();
            mouse(c, QEvent::MouseButtonPress, {100, 100});
            mouse(c, QEvent::MouseMove, {150, 100});
            mouse(c, QEvent::MouseMove, {100, 100});
            mouse(c, QEvent::MouseButtonRelease, {100, 100});
            QVERIFY2(s->doc().hasSelection(), name);
            QCOMPARE(s->history().index(), before);
        }
        // Maj : le Lasso polygonal commence un contour et garde la sélection
        w.setTool(Tool::PolygonLasso);
        select(s, {60, 60, 120, 90});
        const int before = s->history().index();
        drag(c, {100, 100}, {100, 100}, Qt::ShiftModifier);
        QVERIFY(s->doc().hasSelection());
        QCOMPARE(s->history().index(), before);
        QTest::keyClick(c, Qt::Key_Escape);
    }
};

static const UiTestsIn<UiTest422ObjetsA> registered;
#include "test_422_objetsa.moc"

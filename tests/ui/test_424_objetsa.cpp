#include "common.h"

class UiTest424ObjetsA : public UiTests {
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

    static QAction* cmd(MainWindow& w, const char* id) { return w.command(QLatin1String(id)); }
    static void rightClick(CanvasWidget* c, QPointF at)
    {
        QContextMenuEvent e(QContextMenuEvent::Mouse, at.toPoint(), c->mapToGlobal(at.toPoint()));
        QApplication::sendEvent(c, &e);
    }
    static QPolygonF box(MainWindow& w)
    {
        const TransformState& t = w.tools().transform;
        QPolygonF out;
        for (const QPointF& p : {t.box.topLeft(), t.box.topRight(), t.box.bottomRight(), t.box.bottomLeft()}) {
            const QPointF q = t.map(p);
            out << QPointF(std::round(q.x() * 100) / 100, std::round(q.y() * 100) / 100);
        }
        return out;
    }
    static img::Path square(double x, double y, double side)
    {
        img::Path p;
        p.subpaths.push_back({true, {img::Knot::corner(x, y), img::Knot::corner(x + side, y), img::Knot::corner(x + side, y + side), img::Knot::corner(x, y + side)}});
        return p;
    }
    static QString freeRow(MainWindow& w)
    {
        for (const auto& it : w.canvasContextItems({5, 5}))
            if (it.id == QLatin1String("edit.freeTransform")) return it.label;
        return {};
    }

private slots:
    // Plusieurs calques, choisis ou liés : la boîte et les contrôles de l'outil Déplacement les entourent entiers, une sélection
    // ne limitant que les pixels qui bougent (PhotoCraft #25373)
    void severalLayersFrameWhole424()
    {
        MainWindow w;
        CanvasWidget* c = open(w, 900, 600);
        QVERIFY(c);
        Session* s = c->session();
        img::Document& d = s->doc();
        w.setTool(Tool::Move);
        w.tools().move = {};
        w.tools().move.transformControls = true;
        const auto layer = [&](const char* name, img::Rect r) {
            addLayer(s, QLatin1String(name));
            d.activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
            s->commit(QStringLiteral("Remplir"));
            return d.active();
        };
        const int a = layer("A", {100, 100, 200, 200}), b = layer("B", {500, 300, 300, 200});
        const auto controls = [&] {
            const auto r = c->moveControlsRect();
            return r ? QRectF(c->toDoc(r->topLeft()), c->toDoc(r->bottomRight())).toRect() : QRect();
        };
        const auto opened = [&] {
            if (!c->beginTransform()) return QRect();
            const QRect r = w.tools().transform.box.toRect();
            c->cancelTransform();
            return r;
        };
        const QRect whole(100, 100, 700, 400), part(150, 150, 550, 300);
        s->setLayerSelection({a, b}, b);
        select(s, part);
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        // Seuls les pixels choisis bougent
        QVERIFY(c->beginTransform());
        w.tools().transform.y += 50;
        emit c->transformChanged();
        QVERIFY(c->applyTransform());
        QCOMPARE(int(d.layer(a).pixelAt(120, 120).a), 255);
        QCOMPARE(int(d.layer(a).pixelAt(170, 170).a), 0);
        QCOMPARE(int(d.layer(a).pixelAt(170, 340).a), 255);
        s->undo();
        // Un calque seul garde le cadre de la sélection
        s->setLayerSelection({a}, a);
        QCOMPARE(controls(), part);
        QCOMPARE(opened(), part);
        // La sélection ne touche que l'un des deux, puis aucun : des cadres qui se croisent ne suffisent pas
        s->setLayerSelection({a, b}, b);
        select(s, {520, 320, 20, 20});
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        select(s, {50, 150, 700, 400}); // elle dépasse des calques
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        img::Mask gap = img::Mask::rect(900, 600, {60, 60, 20, 500});
        gap.combine(img::Mask::rect(900, 600, {820, 60, 20, 500}), img::Mask::Op::Add);
        s->combineSelection(gap, img::Mask::Op::Replace, QStringLiteral("Bords"));
        QVERIFY(!d.selection().bounds().intersected(img::layerFrame(d.layer(a))).empty());
        QCOMPARE(controls(), QRect());
        QCOMPARE(opened(), QRect());
        // Un calque lié : le même cadre depuis l'un des deux
        select(s, part);
        d.layer(a).link = d.layer(b).link = 7;
        s->setLayerSelection({b}, b);
        QCOMPARE(controls(), whole);
        QCOMPARE(opened(), whole);
        select(s, {520, 320, 20, 20});
        QCOMPARE(controls(), whole);
        s->deselect();
        QCOMPARE(controls(), whole);
        // Une pièce flottante : les calques tels que sa pose les laisse
        select(s, {500, 300, 300, 200});
        s->setLayerSelection({b}, b);
        QVERIFY(s->beginMoveSelected(false, {}).isEmpty());
        s->moveSelectedTo(50, 60);
        s->endMoveSelected();
        QVERIFY(s->hasFloatingPixels());
        const QRect after = controls();
        QCOMPARE(after, opened());
        QVERIFY(after.contains(QRect(100, 100, 200, 200)) && after.bottom() + 1 == 560);
    }
};

static const UiTestsIn<UiTest424ObjetsA> registered;
#include "test_424_objetsa.moc"

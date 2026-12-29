#include "common.h"

class UiTest426ObjetsA : public UiTests {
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
    static void block(Session* s, const QString& name, img::Rect r)
    {
        addLayer(s, name);
        s->doc().activeLayer()->pixels.fillRect(r, {255, 0, 0, 255});
        s->commitText(name);
    }
    static QString picked(const QString& face, bool style) { return face.section(QLatin1Char('\t'), style ? 1 : 0, style ? 1 : 0); }

private slots:
    // Haut et Bas dans un champ de la barre : un pas, dix avec Maj depuis la valeur telle quelle ; rien avec Ctrl ni les touches
    // de page (PhotoCraft #16807, #16811)
    void arrowsStepBarFields426()
    {
        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        w.setTool(Tool::RectMarquee);
        QDoubleSpinBox* feather = nullptr;
        for (auto* f : w.findChild<OptionsBar*>()->findChildren<QDoubleSpinBox*>(QStringLiteral("selectionFeather")))
            if (f->isVisible()) feather = f;
        QVERIFY(feather);
        const auto press = [](QAbstractSpinBox* f, Qt::Key key, Qt::KeyboardModifiers m = {}) { QTest::keyClick(f, key, m); };
        feather->setValue(5.3);
        feather->setFocus();
        press(feather, Qt::Key_Up);
        QCOMPARE(feather->value(), 5.4);
        press(feather, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(feather->value(), 6.4);
        press(feather, Qt::Key_Down, Qt::AltModifier);
        QCOMPARE(feather->value(), 6.3);
        press(feather, Qt::Key_Up, Qt::ControlModifier);
        press(feather, Qt::Key_PageUp);
        press(feather, Qt::Key_PageDown);
        QCOMPARE(feather->value(), 6.3);
        press(feather, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(feather->value(), 5.3);
        w.setTool(Tool::MagicWand);
        auto* tolerance = w.findChild<OptionsBar*>()->findChild<QSpinBox*>(QStringLiteral("wandTolerance"));
        QVERIFY(tolerance && tolerance->isVisible());
        tolerance->setValue(53);
        tolerance->setFocus();
        press(tolerance, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(tolerance->value(), 63);
        press(tolerance, Qt::Key_Down, Qt::ControlModifier);
        QCOMPARE(tolerance->value(), 63);
        tolerance->setValue(4);
        press(tolerance, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(tolerance->value(), 0); // la borne
    }
};

static const UiTestsIn<UiTest426ObjetsA> registered;
#include "test_426_objetsa.moc"

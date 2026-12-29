#include "common.h"

#include "actionspanel.h"
#include "typefields.h"
#include "textrender.h"

#include <thread>

class UiTest418ObjetsA : public UiTests {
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
    static QRect bounds(Session* s)
    {
        const img::Rect b = s->doc().selection().bounds();
        return QRect(b.x, b.y, b.w, b.h);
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
    // Le texte d'un calque tel que ses réglages le dessinent
    static img::Layer drawn(const img::Layer& l)
    {
        img::Layer out;
        out.pixels.setColor(l.pixels.color());
        out.text = l.text;
        renderTextLayer(out);
        return out;
    }
    static bool samePixels(const img::Layer& a, const img::Layer& b)
    {
        const img::Rect r = img::contentBounds(a).united(img::contentBounds(b));
        for (int y = r.y; y < r.bottom(); ++y)
            for (int x = r.x; x < r.right(); ++x)
                if (!(a.pixelAt(x, y) == b.pixelAt(x, y))) return false;
        return !r.empty();
    }

private slots:
    // L et H du Recadrage en colonnes, de la taille des Préférences (PhotoCraft #16812)
    void cropColumns418()
    {
        const auto [column, gutter] = Preferences::columns();
        const CropLength two = CropSettings::parseSize(QStringLiteral("2 col"), 0);
        QVERIFY(two == (CropLength{2, CropLength::Columns}));
        QCOMPARE(CropSettings::lengthText(two), QStringLiteral("2 col"));
        QVERIFY(std::abs(two.pixels(144) - (2 * (column + gutter) - gutter) * 2) < 1e-9);
        QVERIFY(std::abs(two.in(1, 144).pixels(144) - two.pixels(144)) < 1e-9);
        QVERIFY(CropSettings::parseSize(QStringLiteral("3"), CropLength::Columns) == (CropLength{3, CropLength::Columns}));
        QVERIFY(CropSettings::parseSize(QStringLiteral("3 in"), CropLength::Columns) == (CropLength{3, 1}));

        MainWindow w;
        CanvasWidget* c = open(w);
        QVERIFY(c);
        c->session()->doc().resolution = 72;
        CropSettings& crop = w.tools().crop;
        crop.ratio = CropSettings::Size;
        crop.width = {4, 1};
        crop.height = {6, 1};
        crop.resolution = 0;
        w.setTool(Tool::Crop);
        auto* width = w.findChild<QLineEdit*>(QStringLiteral("cropWidth"));
        QTRY_VERIFY(width && width->isVisible());
        const double pixels = crop.width.pixels(72);
        emit width->customContextMenuRequested(QPoint(3, 3));
        auto* menu = width->findChild<QMenu*>(QStringLiteral("lengthUnits"));
        QVERIFY(menu && menu->actions().size() == 7);
        QCOMPARE(menu->actions().last()->text(), QStringLiteral("Colonnes"));
        menu->actions().last()->trigger();
        menu->close();
        QCOMPARE(crop.width.unit, int(CropLength::Columns));
        QVERIFY(std::abs(crop.width.pixels(72) - pixels) < 1e-6); // la même longueur
        width->setFocus();
        width->selectAll();
        QTest::keyClicks(width, QStringLiteral("2"));
        QTest::keyClick(width, Qt::Key_Return);
        QVERIFY(crop.width == two);
        QCOMPARE(width->text(), QStringLiteral("2 col"));
        crop.width = crop.height = {};
        c->session()->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest418ObjetsA> registered;
#include "test_418_objetsa.moc"

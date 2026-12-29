#include "common.h"

#include "core/colormode.h"
#include "mainwindow_p.h"

class UiTest423Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width = 400, int height = 300, bool white = true)
    {
        w.resize(1700, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, white);
        return QTest::qWaitFor([&] { return canvas->width() > 300; }) ? canvas : nullptr;
    }
    static void move(CanvasWidget* canvas, QPointF to, Qt::KeyboardModifiers mods = {})
    {
        QMouseEvent e(QEvent::MouseMove, to, canvas->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
        QApplication::sendEvent(canvas, &e);
    }
    static QMenu* modeMenu()
    {
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        return menu && menu->objectName() == QStringLiteral("paintModeMenu") ? menu : nullptr;
    }

private slots:
    // Le calque d'index de la palette Exacte : le Crayon peint ses pixels transparents, le Pinceau et la Gomme non, et le
    // verrou reste (PhotoCraft #28573)
    void pencilPaintsTransparentIndexPixels()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 100, 60, false);
        QVERIFY(canvas);
        Session* s = canvas->session();
        img::Document& d = s->doc();
        d.layer(0).pixels.fillRect({0, 0, 50, 60}, {0, 0, 0, 255});
        s->commit(QStringLiteral("Pinceau"));
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        o.forced = img::ForcedColors::None;
        QVERIFY(img::convertToIndexed(d, o, "Index", "Fond"));
        s->commit(QStringLiteral("Couleurs indexées"));
        QVERIFY(img::isIndexLayer(d, 0));
        const uint8_t locks = d.layer(0).locks;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&](int x, int y) { return int(d.layer(0).pixels.pixel(x - d.layer(0).x, y - d.layer(0).y).a); };
        QCOMPARE(alpha(75, 30), 0);
        w.tools().foreground = Qt::black;
        w.setTool(Tool::Brush);
        w.tools().brush.size = 8;
        w.tools().brush.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(75, 15));
        QCOMPARE(alpha(75, 15), 0);
        w.setTool(Tool::Pencil);
        w.tools().pencil.size = 8;
        w.tools().pencil.hardness = 1;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, at(75, 30));
        QCOMPARE(alpha(75, 30), 255);
        QCOMPARE(alpha(75, 45), 0);
        QCOMPARE(d.layer(0).locks, locks);
        s->undo();
        QCOMPARE(alpha(75, 30), 0);
    }
};

static const UiTestsIn<UiTest423Peinture> registered;

#include "test_423_peinture.moc"

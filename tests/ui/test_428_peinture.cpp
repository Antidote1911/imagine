#include "common.h"

#include "mainwindow_p.h"

#include "core/xmp.h"

class UiTest428Peinture : public UiTests {
    Q_OBJECT

    static CanvasWidget* open(MainWindow& w, int width, int height, int windowWidth = 1700)
    {
        w.resize(windowWidth, 1000);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w)) return nullptr;
        CanvasWidget* canvas = w.newDocument(width, height, true);
        if (!QTest::qWaitFor([&] { return canvas->width() > 300; })) return nullptr;
        canvas->fitToWindow();
        return canvas;
    }
    static QToolButton* butterfly(MainWindow& w)
    {
        for (QToolButton* b : w.findChild<OptionsBar*>()->findChildren<QToolButton*>(QStringLiteral("symmetry")))
            if (b->isVisible()) return b;
        return nullptr;
    }
    static std::array<int, 4> inksAt(Session* s, int x, int y)
    {
        const img::Layer& l = *s->doc().activeLayer();
        std::array<float, 5> px{};
        img::readNative(l.pixels, *l.pixels.color(), {x - l.x, y - l.y, 1, 1}, px.data());
        return {qRound(px[0] * 100), qRound(px[1] * 100), qRound(px[2] * 100), qRound(px[3] * 100)};
    }
    static bool close(const std::array<int, 4>& a, const std::array<int, 4>& b)
    {
        for (size_t i = 0; i < 4; ++i)
            if (std::abs(a[i] - b[i]) > 1) return false;
        return true;
    }

private slots:
    // Symétrie : Ondulation, Cercle, Spirale et Lignes parallèles créent leur tracé, et le trait se reflète de l'autre côté
    void symmetryCurvesAreCreated()
    {
        MainWindow w;
        CanvasWidget* canvas = open(w, 200, 200);
        QVERIFY(canvas);
        Session* s = canvas->session();
        s->addLayer();
        w.setTool(Tool::Brush);
        QToolButton* b = butterfly(w);
        QVERIFY(b && b->menu());
        const QStringList names{QStringLiteral("Symétrie en ondulation 1"), QStringLiteral("Symétrie en cercle 1"), QStringLiteral("Symétrie en spirale 1"),
                                QStringLiteral("Symétrie en lignes parallèles 1")};
        ToolState& t = w.tools();
        t.brush.size = 10;
        t.brush.hardness = 1;
        t.brush.smoothing.enabled = false;
        t.foreground = Qt::black;
        for (int i = 0; i < 4; ++i) {
            QVERIFY(b->menu()->actions()[4 + i]->isEnabled());
            b->menu()->actions()[4 + i]->trigger();
            QCOMPARE(int(s->paths().size()), i + 1);
            QCOMPARE(QString::fromStdString(s->paths()[size_t(i)].name), names[i]);
            QVERIFY(s->symmetry() && s->symmetry()->mode == img::SymmetryMode::Path && b->isChecked());
            QTest::keyClick(canvas, Qt::Key_Escape);
            QVERIFY(!canvas->isTransforming());
            // Un point de plus que sous le pointeur : son reflet
            QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({45.5, 100.5}).toPoint());
            const img::Layer& l = s->doc().layer(1);
            int columns = 0, last = -99;
            for (int x = 0; x < 200; ++x)
                for (int y = 0; y < 200; ++y)
                    if (l.pixelAt(x, y).a == 255 && std::hypot(x - 45, y - 100) > 12) {
                        if (x > last + 1) ++columns;
                        last = x;
                    }
            QVERIFY2(l.pixelAt(45, 100).a == 255 && columns >= 1, qPrintable(names[i]));
            s->undo();
        }
        // Un deuxième du même genre prend le numéro suivant
        w.chooseSymmetry(recorder::Op::SymmetryCurves + int(img::SymmetryCurve::Circle), -1, false);
        QCOMPARE(QString::fromStdString(s->paths().back().name), QStringLiteral("Symétrie en cercle 2"));
        // Une action la rejoue
        const size_t paths = s->paths().size();
        const recorder::Op spiral{.kind = recorder::Kind::Symmetry, .v = {recorder::Op::SymmetryPreset, double(recorder::Op::SymmetryCurves + int(img::SymmetryCurve::Spiral)), 1}};
        QVERIFY(w.actionsPanel()->playSteps({{.command = img::kActionPhotoshopStep, .label = "Étape", .values = {img::atn::value(spiral)}}}));
        QVERIFY(s->paths().size() == paths + 1 && s->paths().back().name == "Symétrie en spirale 2");
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest428Peinture> registered;
#include "test_428_peinture.moc"

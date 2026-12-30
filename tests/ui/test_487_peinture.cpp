#include "common.h"
#include "fullwindow.h"

// Le canevas comparé à l'écran entre l'affichage OpenGL et l'affichage logiciel
class UiTest487Peinture : public UiTests {
    Q_OBJECT

    // Un document opaque de colonnes noires et blanches d'un pixel
    static CanvasWidget* stripes(MainWindow& w, int width, int height)
    {
        CanvasWidget* canvas = w.newDocument(width, height, true);
        canvas->session()->editLayers([](img::Document& doc) {
            for (int x = 0; x < doc.width(); x += 2) doc.layer(0).pixels.fillRect({x, 0, 1, doc.height()}, {0, 0, 0, 255});
            return true;
        }, QStringLiteral("Colonnes"));
        return canvas;
    }

private slots:
    // Le coin de l'image se peint sur un pixel entier de l'écran, où que le défilement l'ait laissé
    void pictureOnWholePixels487()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(3000, 2000, true);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        const auto whole = [](QPointF p) { return QLineF(p, QPointF(p.toPoint())).length() < 1e-6; };
        for (const double angle : {0.0, 90.0}) {
            canvas->setViewAngle(angle);
            canvas->panBy(QPointF(-10.5, -7.25));
            const QPointF kept = canvas->fromDoc({0, 0});
            QVERIFY(!whole(canvas->viewRotation().map(kept)));
            {
                const CanvasWidget::Painted painted(*canvas);
                const QPointF corner = canvas->viewRotation().map(canvas->frame(canvas->rect()).document.topLeft());
                QVERIFY2(whole(corner), qPrintable(QStringLiteral("%1 : %2, %3").arg(angle).arg(corner.x()).arg(corner.y())));
            }
            QCOMPARE(canvas->fromDoc({0, 0}), kept); // le défilement ne dérive pas
        }
    }

    // Vue tournée et agrandie : des pixels nets, jamais les gris d'une interpolation
    void turnedPixelsStaySharp487()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = stripes(w, 200, 200);
        QTRY_VERIFY(canvas->width() > 100);
        QAction* grid = w.command(QStringLiteral("view.show.pixelGrid")); // ses lignes grises ne sont pas des pixels
        if (grid->isChecked()) grid->trigger();
        canvas->zoomTo(8, QRectF(canvas->rect()).center());
        canvas->setViewAngle(30);
        canvas->centerOn({100, 100});
        {
            const CanvasWidget::Painted painted(*canvas);
            const CanvasWidget::Frame f = canvas->frame(canvas->rect());
            QVERIFY(f.sharp && !f.smooth);
        }
        const QImage shown = canvas->grab(QRect(canvas->rect().center() - QPoint(60, 60), QSize(120, 120))).toImage();
        int grey = 0;
        for (int y = 0; y < shown.height(); ++y)
            for (int x = 0; x < shown.width(); ++x) grey += qGray(shown.pixel(x, y)) > 60 && qGray(shown.pixel(x, y)) < 195;
        QVERIFY2(grey < shown.width() * shown.height() / 50, qPrintable(QString::number(grey)));
        canvas->zoomTo(1.5, QRectF(canvas->rect()).center());
        QVERIFY(canvas->frame(canvas->rect()).smooth);
    }

    // Maj + Alt règle la couleur ou prélève : la ligne droite de Maj n'est pas annoncée
    void altHidesTheLine487()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 200, true);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        w.setTool(Tool::Brush);
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::NoModifier, at(40, 40));
        const QPoint end = at(150, 120);
        QEnterEvent enter(end, end, canvas->mapToGlobal(QPointF(end)));
        QApplication::sendEvent(canvas, &enter);
        QTest::mouseMove(canvas, end);
        QTest::keyPress(canvas, Qt::Key_Shift);
        QTRY_VERIFY(canvas->linePreview());
        QTest::keyPress(canvas, Qt::Key_Alt);
        QVERIFY(!canvas->linePreview());
        QTest::keyRelease(canvas, Qt::Key_Alt);
        QVERIFY(canvas->linePreview());
        QTest::keyRelease(canvas, Qt::Key_Shift);
        QVERIFY(!canvas->linePreview());
    }

    // Une pointe plate qui suit le trait : l'appui se voit tout de suite, et le premier tampon tourne quand le trait part
    // (PhotoCraft #35266)
    void firstDabTurnsWithTheStroke487()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(200, 300, true);
        Session* s = canvas->session();
        s->addLayer();
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        w.setTool(Tool::Brush);
        img::BrushSettings& b = w.tools().brush;
        b.size = 40;
        b.hardness = 1;
        b.roundness = 0.2f;
        b.pressureSize = false;
        b.shapeDynamics.enabled = true;
        b.shapeDynamics.angle.control = img::BrushControl::Direction;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        const auto alpha = [&](int x, int y) { return static_cast<int>(s->doc().layer(1).pixels.pixel(x - s->doc().layer(1).x, y - s->doc().layer(1).y).a); };
        for (const float smoothing : {0.f, 0.1f}) {
            b.smoothing.enabled = smoothing > 0;
            b.smoothing.amount = smoothing;
            b.smoothing.catchUpOnEnd = true; // sans lui, un geste plus bref que le retard du pinceau ne trace rien
            QTest::mousePress(canvas, Qt::LeftButton, {}, at(100, 100));
            QVERIFY(alpha(112, 100) == 255 && alpha(100, 86) == 0);
            for (int y = 105; y <= 200; y += 5) QTest::mouseMove(canvas, at(100, y));
            QTest::mouseRelease(canvas, Qt::LeftButton, {}, at(100, 200));
            QVERIFY(alpha(112, 100) == 0 && alpha(100, 86) == 255);
            s->undo();
            QTest::mouseClick(canvas, Qt::LeftButton, {}, at(100, 100));
            QVERIFY(alpha(112, 100) == 255 && alpha(100, 86) == 0);
            s->undo();
            QCOMPARE(alpha(100, 100), 0);
        }
    }

    // Le coin entre les barres de défilement a la couleur de la fenêtre, pas l'image
    void scrollBarCorner487()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(3000, 2000, true);
        QTRY_VERIFY(canvas->width() > 100);
        canvas->zoomActual();
        QVERIFY(canvas->horizontalScrollBar()->isVisible());
        const QImage shown = canvas->grab().toImage();
        QCOMPARE(shown.pixelColor(shown.width() - 3, shown.height() - 3), canvas->palette().color(QPalette::Window));
    }

    // Le plus grand zoom et 100 % se lisent en entier
    void valuesFitTheirFields487()
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        w.newDocument(60, 40, true);
        const auto* zoom = w.findChild<QLineEdit*>(QStringLiteral("statusZoom"));
        QVERIFY(zoom);
        QVERIFY(zoom->fontMetrics().horizontalAdvance(fullwindow::percent(CanvasWidget::maxZoom())) <= zoom->width() - 12);
        w.setTool(Tool::Brush);
        int seen = 0;
        for (const QSpinBox* field : w.findChildren<QSpinBox*>()) {
            if (!field->isVisible() || field->suffix() != QStringLiteral(" %") || !field->findChild<QAction*>(QStringLiteral("sliderArrow"))) continue;
            ++seen;
            QVERIFY(field->fontMetrics().horizontalAdvance(QStringLiteral("100 %")) <= field->width() - 50);
        }
        QVERIFY2(seen >= 2, qPrintable(QString::number(seen)));
    }

    // Le voile du masque de texte se peint en pixels de l'écran : à densité 2, une lettre a des bords plus fins que les points de Qt
    void typeMaskVeilInScreenPixels487()
    {
        MainWindow w;
        w.resize(900, 700);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* canvas = w.newDocument(300, 200, true);
        QTRY_VERIFY(canvas->width() > 300);
        canvas->zoomActual();
        canvas->centerOn({150, 100});
        w.setTool(Tool::HorizontalTypeMask);
        w.tools().text.size = 120;
        QTest::mouseClick(canvas, Qt::LeftButton, {}, canvas->fromDoc({80, 150}).toPoint());
        QVERIFY(canvas->isEditingText());
        QTest::keyClicks(canvas, QStringLiteral("O"));
        QImage shown(canvas->size() * 2, QImage::Format_RGB32);
        shown.setDevicePixelRatio(2);
        {
            const CanvasWidget::Painted painted(*canvas);
            QPainter p(&shown);
            canvas->paintOverlay(p, canvas->rect());
        }
        // Dans le haut de la lettre, loin du cadre et du point d'insertion : des carrés de 2 × 2 pixels qui ne sont pas unis
        const QRect in(canvas->fromDoc({95, 55}).toPoint(), canvas->fromDoc({155, 140}).toPoint());
        int fine = 0;
        for (int y = in.top(); y < in.bottom(); ++y)
            for (int x = in.left(); x < in.right(); ++x) {
                const QRgb a = shown.pixel(2 * x, 2 * y);
                fine += a != shown.pixel(2 * x + 1, 2 * y) || a != shown.pixel(2 * x, 2 * y + 1) || a != shown.pixel(2 * x + 1, 2 * y + 1);
            }
        QVERIFY2(fine > 60, qPrintable(QString::number(fine)));
    }
};

static const UiTestsIn<UiTest487Peinture> registered;
#include "test_487_peinture.moc"

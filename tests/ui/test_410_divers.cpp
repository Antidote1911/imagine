#include "common.h"

class UiTest410Divers : public UiTests {
    Q_OBJECT

private slots:
    // Renommer le calque : ni l'arrière-plan seul, ni en Couleurs indexées ; Magnétisme : pas sans document (PhotoCraft #30552, #32394)
    void renameAndSnapStates()
    {
        MainWindow w;
        w.show();
        QAction* rename = w.command(QStringLiteral("layer.renameLayer"));
        QAction* snap = w.command(QStringLiteral("view.snap"));
        QTRY_VERIFY(!snap->isEnabled());
        Session* s = w.newDocument(20, 20, true)->session();
        QTRY_VERIFY(snap->isEnabled());
        QVERIFY(s->doc().activeLayer()->background && !rename->isEnabled());
        s->addLayer();
        QTRY_VERIFY(rename->isEnabled());
        s->setLayerSelection({0, 1}, 0);
        QTRY_VERIFY(rename->isEnabled()); // l'arrière-plan avec un autre
    }

    // Un masque d'après la transparence laisse un calque tout opaque, blanc où il n'y avait rien (PhotoCraft #30516)
    void transparencyMaskLeavesOpaque()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, false)->session();
        s->doc().layer(0).pixels.fillRect({4, 4, 6, 6}, {200, 0, 0, 255});
        QVERIFY(s->addMask(Session::MaskKind::FromTransparency));
        const img::Layer& l = s->doc().layer(0);
        QCOMPARE(l.pixelAt(1, 1), (img::Rgba8{255, 255, 255, 255}));
        QCOMPARE(l.pixelAt(5, 5), (img::Rgba8{200, 0, 0, 255}));
        QVERIFY(l.mask && s->doc().activeLayer()->mask->value(1, 1) == 0);
    }

    // L'étape de l'œil d'un filtre dynamique dit l'effet et l'état obtenu (PhotoCraft #30611)
    void smartFilterEyeLabels()
    {
        img::SmartFilter f;
        f.command = "filter.blur.gaussianBlur";
        f.name = "Flou gaussien…";
        QCOMPARE(Session::filterEyeLabel(f, false), QStringLiteral("Désactiver l'effet de filtre ( Flou gaussien )"));
        f.command = "image.adjustments.vibrance";
        QCOMPARE(Session::filterEyeLabel(f, true), QStringLiteral("Activer l'effet de filtre ( Couleur et vibrance )"));
        QCOMPARE(Session::filtersEyeLabel(true), QStringLiteral("Activer tous les filtres dynamiques"));
    }

    // Pendant la saisie d'un texte, le menu Image ne garde que Taille de la zone de travail (PhotoCraft #30411)
    void imageMenuWhileTyping()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(200, 200, true);
        const auto on = [&](const char* id) { return w.command(QLatin1String(id))->isEnabled(); };
        QTRY_VERIFY(on("image.imageSize") && on("image.duplicate"));
        w.setTool(Tool::Type);
        QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc({80, 80}).toPoint());
        QVERIFY(c->isEditingText());
        QTest::keyClicks(c, QStringLiteral("Mot"));
        QTRY_VERIFY(!on("image.imageSize"));
        QVERIFY(!on("image.duplicate") && !on("image.adjustments.levels") && on("image.canvasSize"));
        c->commitText();
        QTRY_VERIFY(on("image.imageSize"));
    }

    // Tampon : Alt + Maj tenues montrent l'incrustation masquée, le temps de l'appui (PhotoCraft #27608)
    void cloneOverlayWhileHeld()
    {
        MainWindow w;
        w.show();
        CanvasWidget* canvas = w.newDocument(100, 60, true);
        Session* s = canvas->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 40, 60}, {200, 0, 0, 255});
        emit s->pixelsChanged({0, 0, 100, 60});
        w.setTool(Tool::CloneStamp);
        CloneSettings& c = w.tools().clone;
        c.overlay.show = c.overlay.autoHide = false;
        c.overlay.clipped = false;
        c.overlay.opacity = 100;
        const auto at = [&](double x, double y) { return canvas->fromDoc({x, y}).toPoint(); };
        QTest::mouseClick(canvas, Qt::LeftButton, Qt::AltModifier, at(20, 30));
        QTest::mouseMove(canvas, at(70, 30));
        QEnterEvent enter(QPointF(at(70, 30)), QPointF(at(70, 30)), QPointF(canvas->mapToGlobal(at(70, 30))));
        QApplication::sendEvent(canvas, &enter);
        const auto seen = [&] { return canvasView(canvas).pixelColor(at(88, 30) * canvas->devicePixelRatioF()); };
        const QColor without = seen();
        canvas->setFocus();
        QTest::keyPress(canvas, Qt::Key_Shift, Qt::ShiftModifier);
        QCOMPARE(seen(), without);
        QTest::keyPress(canvas, Qt::Key_Alt, Qt::ShiftModifier | Qt::AltModifier);
        QVERIFY(seen() != without || canvasView(canvas).pixelColor(at(60, 30) * canvas->devicePixelRatioF()) != QColor(Qt::white));
        QTest::keyRelease(canvas, Qt::Key_Alt, Qt::ShiftModifier);
        QTest::keyRelease(canvas, Qt::Key_Shift);
        QCOMPARE(seen(), without);
        QVERIFY(!c.overlay.show);
    }

    // Sélectionner et masquer part de la sélection, même quand un masque de fusion est ciblé (PhotoCraft #31862)
    void selectAndMaskPrefersSelection()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 60, false)->session();
        s->doc().layer(0).pixels.fillRect(s->doc().bounds(), {200, 80, 40, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll) && s->editingMask());
        s->selectMask(img::Mask::rect(60, 60, {10, 10, 20, 20}), QStringLiteral("Rectangle"));
        QVERIFY(s->editingMask());
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            SelectMaskDialog* d = currentSelectMaskDialog();
            QVERIFY(d);
            seen = !d->options().targetMask;
            d->reject();
        });
        w.command(QStringLiteral("select.selectAndMask"))->trigger();
        QVERIFY(seen);
    }
};

static const UiTestsIn<UiTest410Divers> registered;

#include "test_410_divers.moc"

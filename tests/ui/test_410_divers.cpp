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

    // Sélectionner et masquer part de la sélection, même quand un masque de fusion est ciblé (PhotoCraft #31862)
    void selectAndMaskPrefersSelection()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 60, false)->session();
        s->doc().layer(0).pixels.fillRect(s->doc().bounds(), {200, 80, 40, 255});
        QVERIFY(s->addMask(Session::MaskKind::RevealAll) && s->editingMask());
        s->setSelection(img::Mask::rect(60, 60, {10, 10, 20, 20}), QStringLiteral("Rectangle"));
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

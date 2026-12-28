#include "common.h"

#include "core/channels.h"

class UiTest409Divers : public UiTests {
    Q_OBJECT

private slots:
    // Verrouiller les calques : Position ne va pas au groupe choisi avec un calque, mais s'en ôte (PhotoCraft #30764)
    void positionLockSkipsGroup()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 40, false)->session();
        img::Document& d = s->doc();
        s->addLayer();
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        s->selectAllLayers();
        int group = -1, plain = -1;
        for (int i = 0; i < d.layerCount(); ++i) {
            if (d.layer(i).group) group = i;
            else if (d.parentOf(i) < 0 && !d.layer(i).background) plain = i;
        }
        QVERIFY(group >= 0 && plain >= 0);
        s->setSelectedLocks(0xff, img::LockPosition | img::LockPixels);
        QCOMPARE(int(d.layer(plain).locks), int(img::LockPosition | img::LockPixels));
        QCOMPARE(int(d.layer(group).locks), int(img::LockPixels));
        s->setLayerLocks(group, img::LockPosition);
        s->setSelectedLocks(img::LockPosition, 0);
        QCOMPARE(int(d.layer(group).locks), 0);
        QCOMPARE(int(d.layer(plain).locks), int(img::LockPixels));
        // Le groupe seul prend Position
        s->setActiveLayer(group);
        s->setSelectedLocks(img::LockPosition, img::LockPosition);
        QCOMPARE(int(d.layer(group).locks), int(img::LockPosition));
    }

    // Pas de ton direct en 32 bits, ni de fusion en niveaux de gris (PhotoCraft #32128)
    void spotChannelModes()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        QVERIFY(s->canNewSpot() && !s->canMergeSpot(0));
        QVERIFY(s->newSpotChannel({}));
        QVERIFY(s->canMergeSpot(0));
        const img::PixelFormat rgb = s->doc().color.format;
        s->doc().color.format = {img::ColorMode::Grayscale, img::SampleType::U8};
        QVERIFY(s->canNewSpot() && !s->canMergeSpot(0) && !s->mergeSpotChannel(0));
        s->doc().color.format = {img::ColorMode::Rgb, img::SampleType::F32};
        QVERIFY(!s->canNewSpot() && !s->newSpotChannel({}));
        s->doc().color.format = rgb;
        QCOMPARE(int(s->doc().channels.size()), 1);
    }

    // Arbre grisé sur un objet dynamique, sauf son masque de fusion visé (PhotoCraft #32299)
    void treeRefusesSmartObject()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, false)->session();
        QAction* tree = w.command(QStringLiteral("filter.render.tree"));
        QAction* flame = w.command(QStringLiteral("filter.render.pictureFrame"));
        QTRY_VERIFY(tree->isEnabled());
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QTRY_VERIFY(!tree->isEnabled());
        QVERIFY(flame->isEnabled());
        s->addMask(Session::MaskKind::RevealAll);
        QVERIFY(s->editingMask());
        QTRY_VERIFY(tree->isEnabled());
    }
};

static const UiTestsIn<UiTest409Divers> registered;

#include "test_409_divers.moc"

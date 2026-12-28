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
        s->setLayerSelection({group}, group);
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
        s->doc().layer(0).pixels.fillRect(s->doc().bounds(), {200, 80, 40, 255}); // un calque vide ouvrirait une question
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

    // Une ligne justifiée se serre jusqu'au minimum pour un mot de plus, et s'étire par ses lettres jusqu'au maximum (PhotoCraft #29162)
    void justifiedLineLimits()
    {
        for (const bool fractional : {true, false}) {
            img::TextContent t;
            t.firstStyle().size = 20;
            t.fractionalWidths = fractional;
            t.justify = img::ParaStyle::Justify::LastLeft;
            t.box = true;
            t.boxH = 400;
            t.text = "nn nn nn nn nn nn nn nn nn nn nn nn";
            t.spacing.word = {1, 1, 1};
            // La largeur de six mots, sans la dernière demi-espace qu'il leur faudrait
            t.boxW = 2000;
            // Les lignes se coupent sur les largeurs exactes, même quand elles se posent au pixel entier
            t.fractionalWidths = true;
            const auto whole = layoutText(t);
            t.fractionalWidths = fractional;
            QCOMPARE(int(whole->lines.size()), 1);
            const auto& c = whole->lines[0].carets;
            const double six = c[17] - c[0], space = c[3] - c[2];
            t.boxW = float(six - space / 2);
            const auto plain = layoutText(t);
            QCOMPARE(plain->lines[0].end, 15); // cinq mots et leur espace
            t.spacing.word = {0.8f, 1, 1};
            const auto tight = layoutText(t);
            QCOMPARE(tight->lines[0].end, 18);
            const auto& l = tight->lines[0].carets;
            QVERIFY2(std::abs(l[17] - l[0] - t.boxW) < 1.01, qPrintable(QString::number(l[17] - l[0])));
            if (fractional) QVERIFY(l[3] - l[2] < space);
            t.spacing.word = {0.95f, 1, 1}; // pas assez
            QCOMPARE(layoutText(t)->lines[0].end, 15);
            // Un retour forcé finit toujours la ligne
            t.spacing.word = {0.8f, 1, 1};
            t.text = "nn nn\xE2\x80\xA8nn nn nn nn nn nn nn nn";
            QCOMPARE(layoutText(t)->lines[0].end, 5);

            // Étirée : les lettres s'écartent, la ligne remplit toujours son cadre
            t.text = "nn nn nn nn nn nn nn nn nn nn nn nn";
            t.spacing.word = {1, 1, 1};
            t.spacing.letter = {0, 0, 0.5f};
            const auto wide = layoutText(t);
            QCOMPARE(wide->lines[0].end, 15);
            const auto &w = wide->lines[0].carets, &p = plain->lines[0].carets;
            QVERIFY(w[1] - w[0] > p[1] - p[0]);
            QVERIFY(w[3] - w[2] < p[3] - p[2]);
            QVERIFY2(std::abs(w[14] - w[0] - t.boxW) < 1.01, qPrintable(QString::number(w[14] - w[0])));
        }
    }
};

static const UiTestsIn<UiTest409Divers> registered;

#include "test_409_divers.moc"

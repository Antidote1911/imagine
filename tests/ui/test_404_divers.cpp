#include "common.h"

#include "core/channels.h"

class UiTest404Divers : public UiTests {
    Q_OBJECT

private slots:
    // Ctrl+/ bascule les verrous sans la boîte (PhotoCraft #30765)
    void lockLayersShortcut()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 60, false)->session();
        s->addLayer();
        s->addLayer();
        QVERIFY(QTest::qWaitForWindowActive(&w));
        QAction* lock = w.command(QStringLiteral("layer.lockLayers"));
        QTRY_VERIFY(lock->isEnabled());
        const auto key = [&] {
            QShortcutEvent event(lock->shortcut(), 1);
            QApplication::sendEvent(lock, &event);
        };
        const int layer = s->doc().active();
        s->setLayerLocks(layer, img::LockPosition | img::LockPixels);
        const int states = s->history().count();
        key();
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(int(s->doc().layer(layer).locks), int(img::LockAll));
        QCOMPARE(s->history().count(), states + 1);
        key();
        QCOMPARE(int(s->doc().layer(layer).locks), 0);
        // Deux calques : le plus haut décide
        s->selectAllLayers();
        const std::vector<int> both = s->doc().selectedLayers();
        QVERIFY(both.size() >= 2);
        s->setLayerLocks(both.front(), img::LockAll);
        key();
        for (int i : both)
            if (!s->doc().layer(i).background) QCOMPARE(int(s->doc().layer(i).locks), int(img::LockAll));
        key();
        for (int i : both) QCOMPARE(int(s->doc().layer(i).locks), s->doc().layer(i).background ? int(s->doc().layer(i).locks) : 0);
        // Un groupe seul : Tout seulement
        QVERIFY(w.command(QStringLiteral("layer.groupLayers"))->isEnabled());
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        const int group = s->doc().active();
        QVERIFY(s->doc().layer(group).group);
        s->setLayerLocks(group, img::LockPosition);
        key();
        QCOMPARE(int(s->doc().layer(group).locks), int(img::LockPosition | img::LockAll));
        key();
        QCOMPARE(int(s->doc().layer(group).locks), int(img::LockPosition));
    }

    // Fusionner les couches ne prend que des documents gris à plat, de même profondeur (PhotoCraft #32099)
    void mergeChannelsCandidates()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        QVERIFY(!img::canMergeChannels(s->doc(), s->doc())); // RVB
        img::Document gray = s->doc(), deep = s->doc();
        gray.color.format = {img::ColorMode::Grayscale, img::SampleType::U8};
        deep.color.format = {img::ColorMode::Grayscale, img::SampleType::U16};
        QVERIFY(img::canMergeChannels(gray, gray));
        QVERIFY(!img::canMergeChannels(deep, gray));
        gray.layer(0).background = false;
        QVERIFY(!img::canMergeChannels(gray, gray));
    }

    // Dupliquer le tracé : « copie », puis « copie 2 », en une seule étape (PhotoCraft #31588)
    void duplicatePathNames()
    {
        MainWindow w;
        Session* s = w.newDocument(60, 60, false)->session();
        s->combineSelection(img::Mask::rect(60, 60, {10, 10, 20, 20}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        QVERIFY(s->workPathFromSelection(2));
        s->savePath(0, QStringLiteral("Tracé 1"));
        const int states = s->history().count();
        const int first = s->duplicatePath(0);
        QCOMPARE(QString::fromStdString(s->paths()[size_t(first)].name), QStringLiteral("Tracé 1 copie"));
        QCOMPARE(s->activePath(), first);
        const int second = s->duplicatePath(0);
        QCOMPARE(QString::fromStdString(s->paths()[size_t(second)].name), QStringLiteral("Tracé 1 copie 2"));
        const int named = s->duplicatePath(0, QStringLiteral("Bord"));
        QCOMPARE(QString::fromStdString(s->paths()[size_t(named)].name), QStringLiteral("Bord"));
        QCOMPARE(s->history().count(), states + 3);
    }

    // Repères d'après la forme : les bords de la courbe, sans les tangentes ni le centre
    void guidesFromCurve()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(100, 100, false)->session();
        img::Path path;
        img::Subpath sub;
        sub.closed = true;
        // Une goutte : les tangentes montent à 0, la courbe s'arrête à 20
        sub.knots = {img::Knot{.anchor = {20, 80}, .in = {20, 80}, .out = {20, 0}}, img::Knot{.anchor = {80, 80}, .in = {80, 0}, .out = {80, 80}}};
        path.subpaths = {sub};
        QVERIFY(s->newShapeLayer(path, {}, QStringLiteral("Forme"), std::nullopt, QStringLiteral("Forme")) >= 0);
        QAction* guides = w.command(QStringLiteral("view.newGuidesFromShape"));
        QTRY_VERIFY(guides->isEnabled());
        guides->trigger();
        QCOMPARE(int(s->doc().guides.size()), 4);
        double top = 1000;
        for (const img::Guide& g : s->doc().guides)
            if (!g.vertical) top = std::min(top, g.position);
        QCOMPARE(top, 20.);
    }

    // Couleur automatique seulement en RVB (PhotoCraft #30440)
    void autoColorOnlyInRgb()
    {
        MainWindow w;
        Session* s = w.newDocument(20, 20, true)->session();
        QVERIFY(s->canAutoAdjust(img::AutoLevels::Color));
        s->doc().color.format = {img::ColorMode::Cmyk, img::SampleType::U8};
        QVERIFY(!s->canAutoAdjust(img::AutoLevels::Color) && s->canAutoAdjust(img::AutoLevels::Tone));
    }
};

static const UiTestsIn<UiTest404Divers> registered;

#include "test_404_divers.moc"

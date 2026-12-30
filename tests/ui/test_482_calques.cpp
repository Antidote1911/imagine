#include "common.h"

#include "mainwindow_p.h"

// Question avant de fondre un ton direct, calques masqués, flèches de l'outil Tranche, lot 482
class UiTest482Calques : public UiTests {
    Q_OBJECT

private slots:
    void init() { QSettings().clear(); }

    // Fusionner la couche de ton direct demande d'aplatir quand le document a plusieurs calques ; une action, un seul calque et une
    // fusion refusée ne demandent rien (PhotoCraft #27563)
    void mergeSpotAsksToFlatten()
    {
        MainWindow w;
        const auto inked = [&](int layers, img::ColorMode mode = img::ColorMode::Rgb) {
            Session* s = w.newDocument(20, 10, true)->session();
            for (int i = 1; i < layers; ++i) s->addLayer();
            if (mode != img::ColorMode::Rgb) s->doc().color.format.mode = mode;
            img::AlphaChannel ink;
            ink.name = "Encre";
            ink.spot = true;
            ink.opacity = 1;
            ink.color = {0, 0, 1};
            ink.plane = img::LayerMask(255);
            s->doc().channels.push_back(ink);
            s->commit(QStringLiteral("Encre"));
            return s;
        };
        ChannelsPanel* channels = nullptr; // un onglet caché n'a pas de parent
        for (QWidget* x : QApplication::allWidgets())
            if (x->objectName() == QLatin1String("channelsPanel")) channels = qobject_cast<ChannelsPanel*>(x);
        QVERIFY(channels);
        int asked = 0, told = 0;
        // Répond à la question (0 : Échap), après during ; le message qui peut suivre est fermé
        const auto merge = [&](int answer, const std::function<void()>& during = {}) {
            asked = told = 0;
            QTimer clock;
            clock.setInterval(5);
            connect(&clock, &QTimer::timeout, &w, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                if (box->objectName() != QLatin1String("mergeSpotFlatten")) {
                    ++told;
                    return box->accept();
                }
                ++asked;
                if (during) during();
                if (answer) box->button(QMessageBox::StandardButton(answer))->click();
                else QTest::keyClick(box, Qt::Key_Escape);
            });
            clock.start();
            emit channels->mergeSpotRequested(0);
        };
        Session* s = inked(1);
        merge(0);
        QVERIFY(asked == 0 && s->doc().channels.empty());

        s = inked(3);
        const int steps = s->history().index();
        for (const int no : {0, int(QMessageBox::Cancel)}) {
            merge(no);
            QVERIFY(asked == 1 && told == 0 && s->doc().channels.size() == 1 && s->doc().layerCount() == 3 && s->history().index() == steps);
        }
        merge(QMessageBox::Ok, [&] { s->addLayer(); });
        QVERIFY(asked == 1 && told == 1 && s->doc().channels.size() == 1 && s->doc().layerCount() == 4);
        s->undo();
        merge(QMessageBox::Ok);
        QVERIFY(asked == 1 && told == 0 && s->doc().channels.empty() && s->doc().layerCount() == 1);
        QCOMPARE(s->history().index(), steps + 1);
        s->undo();
        QVERIFY(s->doc().channels.size() == 1 && s->doc().layerCount() == 3);

        QVERIFY(s->canMergeSpot(0));
        s->doc().color.format.mode = img::ColorMode::Grayscale; // rien à y fondre : refusée sans question
        merge(QMessageBox::Ok);
        QVERIFY(asked == 0 && s->doc().channels.size() == 1);
        w.dropDocuments();
    }

    // Calques masqués est grisé quand il ne laisserait qu'aucun calque, ceux écrêtés sur un calque masqué compris (PhotoCraft #30492)
    void hiddenLayersCountsClipped()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 40, false)->session();
        s->addLayer();
        s->doc().layer(1).clipped = true;
        s->setLayerVisible(0, false);
        QVERIFY(!s->canRemoveHiddenLayers());
        s->doc().layer(1).locks = img::LockAll; // elle reste
        QVERIFY(s->canRemoveHiddenLayers());
        s->removeHiddenLayers();
        QCOMPARE(s->doc().layerCount(), 1);
        s->doc().layer(0).locks = 0;
        // Un groupe écrêté garde le calque verrouillé qu'il montre
        s->addLayer();
        w.command(QStringLiteral("layer.groupLayers"))->trigger();
        const int group = s->doc().activeOrNone();
        QVERIFY(group == 2 && s->doc().layer(group).group);
        s->doc().layer(0).clipped = false;
        s->doc().layer(group).clipped = true;
        s->setLayerVisible(0, false);
        QVERIFY(!s->canRemoveHiddenLayers());
        s->doc().layer(1).locks = img::LockAll;
        QVERIFY(s->canRemoveHiddenLayers());
        s->removeHiddenLayers();
        QCOMPARE(s->doc().layerCount(), 2);
        w.dropDocuments();
    }

    // Outil Tranche : dans une vue tournée ou retournée, la flèche suit l'écran, d'un pixel ou de dix (PhotoCraft #26605)
    void sliceArrowFollowsTheView()
    {
        MainWindow w;
        CanvasWidget* c = w.newDocument(200, 200, true);
        Session* s = c->session();
        w.setTool(Tool::Slice);
        const uint32_t id = s->addSlice({50, 50, 40, 40}, QStringLiteral("t"));
        s->selectSlices({id});
        const auto by = [&](int key, Qt::KeyboardModifiers mods = {}) {
            const img::Rect was = s->slice(id)->rect;
            QTest::keyClick(c, Qt::Key(key), mods);
            const img::Rect now = s->slice(id)->rect;
            return QPoint(now.x - was.x, now.y - was.y);
        };
        QCOMPARE(by(Qt::Key_Right), QPoint(1, 0));
        c->setViewAngle(90);
        QCOMPARE(by(Qt::Key_Right), QPoint(0, -1));
        QCOMPARE(by(Qt::Key_Down, Qt::ShiftModifier), QPoint(10, 0));
        c->setViewAngle(45);
        QCOMPARE(by(Qt::Key_Right, Qt::ShiftModifier), QPoint(7, -7));
        QCOMPARE(by(Qt::Key_Right), QPoint(1, -1));
        c->setViewAngle(0);
        c->setViewFlipped(true);
        QCOMPARE(by(Qt::Key_Right), QPoint(-1, 0));
        w.dropDocuments();
    }
};

static const UiTestsIn<UiTest482Calques> registered;
#include "test_482_calques.moc"

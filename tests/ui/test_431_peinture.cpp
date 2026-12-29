#include "common.h"

#include "mainwindow_p.h"

#include "core/smartobject.h"
#include "actionspanel.h"
#include "panelicons.h"

// Corrections automatiques gardées sur un objet dynamique ; colonnes d'icônes sans limite et panneau rouvert à sa place flottante
class UiTest431Peinture : public UiTests {
    Q_OBJECT

    static img::Document twoGrays()
    {
        img::Document doc(40, 20);
        img::Layer l;
        l.pixels.fillRect({0, 0, 20, 20}, {120, 100, 80, 255});
        l.pixels.fillRect({20, 0, 20, 20}, {160, 130, 100, 255});
        doc.restore({l}, 0);
        return doc;
    }

    static ads::CDockWidget* dockOf(MainWindow& w, const char* id) { return w.findChild<ads::CDockManager*>()->findDockWidget(QLatin1String(id)); }
    static void show(MainWindow& w)
    {
        w.resize(1700, 1000);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::qWait(50);
    }

private slots:
    // Un panneau fermé dans sa fenêtre flottante s'y rouvre, à la même place, même après avoir relancé Imagine
    void closedPanelReopensWhereItFloated()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        const QString history = QStringLiteral("history");
        QRect place;
        {
            MainWindow w;
            show(w);
            PanelIcons* icons = w.panelIcons();
            QToolButton* icon = nullptr;
            for (auto* b : icons->findChildren<QToolButton*>())
                if (b->accessibleName() == QStringLiteral("Historique")) icon = b;
            QVERIFY(icon);
            QTest::mousePress(icon, Qt::LeftButton, {}, QPoint(15, 15));
            QTest::mouseMove(icon, QPoint(-30, 25));
            QTest::mouseRelease(icons, Qt::LeftButton, {}, QPoint(-150, 80));
            QVERIFY(icons->isDetached(history));
            place = QRect(320, 260, 310, 330);
            dockOf(w, "history")->dockContainer()->floatingWidget()->setGeometry(place);
            dockOf(w, "history")->toggleView(false);
            QVERIFY(!icons->isRevealed(history));
            w.command(QStringLiteral("window.panel.history"))->trigger();
            QVERIFY(icons->isDetached(history) && !dockOf(w, "history")->isClosed());
            QCOMPARE(dockOf(w, "history")->dockContainer()->floatingWidget()->geometry(), place);
            dockOf(w, "history")->toggleView(false);
            w.close();
        }
        MainWindow w;
        show(w);
        QVERIFY(dockOf(w, "history")->isClosed());
        w.command(QStringLiteral("window.panel.history"))->trigger();
        QVERIFY(!dockOf(w, "history")->isClosed() && dockOf(w, "history")->isInFloatingContainer());
        QCOMPARE(dockOf(w, "history")->dockContainer()->floatingWidget()->size(), place.size());
        // Réinitialiser l'espace de travail rend l'icône, et Fenêtre l'ouvre dans son volet
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(w.panelIcons()->isRevealed(history) && !w.panelIcons()->isDetached(history));
        w.command(QStringLiteral("window.panel.history"))->trigger();
        QCOMPARE(w.panelIcons()->openPanel(), history);
        w.close();
    }

    // Chaque colonne réduite a la sienne, au-delà de quatre ; elles reviennent au lancement suivant et se rouvrent
    void moreThanFourIconColumns()
    {
        QSettings().remove(QStringLiteral("window/docks"));
        const QStringList ids{QStringLiteral("styles"), QStringLiteral("character"), QStringLiteral("paragraph"), QStringLiteral("notes"), QStringLiteral("cloneSource")};
        const auto columns = [](MainWindow& w) {
            QHash<QString, PanelIcons*> out;
            for (auto* c : w.findChildren<PanelIcons*>())
                if (c->isVisible())
                    for (const QString& id : c->shown()) out.insert(id, c);
            return out;
        };
        const auto apart = [&](MainWindow& w) {
            const auto of = columns(w);
            QSet<PanelIcons*> own;
            for (const QString& id : ids)
                if (of.contains(id)) own.insert(of[id]);
            return own.size();
        };
        {
            MainWindow w;
            show(w);
            w.newDocument(60, 40, true); // sans document, l'accueil masque les panneaux
            auto* dm = w.findChild<ads::CDockManager*>();
            for (const QString& id : ids) {
                ads::CDockWidget* d = dm->findDockWidget(id);
                QVERIFY2(d, qPrintable(id));
                w.showPanel(id);
                dm->addDockWidget(ads::RightDockWidgetArea, d, dm->centralWidget()->dockAreaWidget());
                QCoreApplication::processEvents();
                w.collapseColumn(d->dockAreaWidget());
                QTRY_VERIFY2(columns(w).contains(id), qPrintable(id));
            }
            QCOMPARE(int(apart(w)), int(ids.size()));
            w.close();
        }
        MainWindow w;
        show(w);
        w.newDocument(60, 40, true);
        QTRY_COMPARE(int(apart(w)), int(ids.size()));
        if (const auto dir = qEnvironmentVariable("IMAGINE_CAPTURES"); !dir.isEmpty()) w.grab().save(dir + QStringLiteral("/colonnes.png"));
        QVERIFY(QMetaObject::invokeMethod(columns(w)[ids.last()], "expandRequested"));
        QTRY_VERIFY(!dockOf(w, "cloneSource")->isClosed());
        w.command(QStringLiteral("workspace.reset"))->trigger();
        QVERIFY(!dockOf(w, "layers")->isClosed());
        w.close();
    }

    // Ctrl+Alt+E et Ctrl+Alt+Maj+E, ou Alt et une commande Fusionner : une copie fusionnée, les calques d'origine restent
    // (PhotoCraft #217)
    void stampsKeepTheLayers()
    {
        MainWindow w;
        show(w);
        const auto open = [&w](int selected) {
            img::Document doc(40, 20);
            for (int i = 0; i < 3; ++i) {
                img::Layer l;
                l.name = std::string("Calque ") + char('1' + i);
                l.pixels.fillRect({0, 0, 40 - 10 * i, 20}, {static_cast<uint8_t>(i == 0 ? 200 : 0), static_cast<uint8_t>(i == 1 ? 200 : 0), static_cast<uint8_t>(i == 2 ? 200 : 0), 255});
                doc.restore([&] { auto all = doc.layers(); all.push_back(l); return all; }(), i);
            }
            Session* s = w.addDocument(std::move(doc), QStringLiteral("estampe"))->session();
            if (selected > 1) s->selectAllLayers();
            return s;
        };
        const auto keys = [&w](Qt::KeyboardModifiers m) {
            w.activateWindow();
            QTRY_VERIFY(w.isActiveWindow());
            QTest::keyClick(&w, Qt::Key_E, m);
        };
        Session* s = open(1);
        keys(Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(s->doc().layerCount(), 3);
        QCOMPARE(s->doc().active(), 2);
        QCOMPARE(int(s->doc().layer(1).pixelAt(5, 5).b), 200);
        QCOMPARE(int(s->doc().layer(1).pixelAt(25, 5).g), 200);
        s->undo();
        QCOMPARE(int(s->doc().layer(1).pixelAt(5, 5).g), 200);
        s = open(3);
        keys(Qt::ControlModifier | Qt::AltModifier);
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(QString::fromStdString(s->doc().activeLayer()->name), QStringLiteral("Calque 3 (fusionné)"));
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(35, 5).r), 200);
        s = open(1);
        keys(Qt::ControlModifier | Qt::AltModifier | Qt::ShiftModifier);
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(int(s->doc().activeLayer()->pixelAt(25, 5).g), 200);
        // Un refus ne change rien
        s = open(1);
        s->setActiveLayer(0);
        const int states = s->history().count();
        QString why;
        QVERIFY(!s->stampDown(&why) && why.contains(QStringLiteral("en dessous")));
        QCOMPARE(s->history().count(), states);
        // Alt et la commande du menu, dans une action enregistrée, écrite en .atn, relue et rejouée
        auto* panel = w.findChild<ActionsPanel*>();
        QVERIFY(panel);
        const auto restore = qScopeGuard([&, saved = panel->sets()] { panel->stop(); panel->setSets(saved); });
        panel->setSets({img::ActionSet{"Essai", {img::Action{.name = "A"}}}});
        panel->select({0, 0, -1});
        s = open(1);
        panel->startRecording();
        for (const char* id : {"layer.mergeLayers", "layer.mergeVisible"}) {
            QTest::keyPress(&w, Qt::Key_Alt, Qt::AltModifier);
            w.command(QLatin1String(id))->trigger();
            QTest::keyRelease(&w, Qt::Key_Alt);
        }
        panel->stop();
        QCOMPARE(s->doc().layerCount(), 4);
        const std::vector<img::ActionStep> steps = panel->sets()[0].actions[0].steps;
        QCOMPARE(int(steps.size()), 2);
        img::atn::Report out, in;
        const auto sets = img::atn::read(img::atn::write(panel->sets(), out), in);
        QCOMPARE(int(sets.size()), 1);
        QCOMPARE(sets[0].actions[0].steps[0].values, steps[0].values);
        QCOMPARE(sets[0].actions[0].steps[1].values, steps[1].values);
        s = open(1);
        QVERIFY(panel->playSteps(sets[0].actions[0].steps));
        QCOMPARE(s->doc().layerCount(), 4);
        QCOMPARE(int(s->doc().layer(1).pixelAt(5, 5).b), 200);
    }

    // Préférence « Afficher les couches en couleur » : l'image et la vignette (PhotoCraft #2385)
    void channelsShowInColor()
    {
        const QString key = QStringLiteral("prefs/channelsInColor");
        const auto forget = qScopeGuard([&] { QSettings().remove(key); img::setChannelsInColor(false); });
        for (const bool on : {false, true}) {
            QSettings().setValue(key, on);
            MainWindow w;
            show(w);
            img::Document doc(200, 200);
            img::Layer l;
            l.pixels.fillRect({0, 0, 200, 200}, {64, 128, 192, 255});
            doc.restore({l}, 0);
            CanvasWidget* c = w.addDocument(std::move(doc), QStringLiteral("couches"));
            c->session()->selectChannel(1, false);
            QCOMPARE(c->session()->doc().colorShown[0], false);
            QTest::qWait(150);
            const QColor seen = c->grab().toImage().pixelColor(c->width() / 2, c->height() / 2);
            QCOMPARE(seen, on ? QColor(0, 128, 0) : QColor(128, 128, 128));
        }
    }

    // Ton, Contraste et Couleur automatiques changent l'aspect d'un objet dynamique, pas son contenu, et un nouveau rendu garde
    // la correction (PhotoCraft #30443)
    void autoAdjustStaysOnSmartObject()
    {
        using A = img::AutoLevels;
        for (const A kind : {A::Tone, A::Contrast, A::Color}) {
            Session plain(twoGrays(), QStringLiteral("Ouvrir")), s(twoGrays(), QStringLiteral("Ouvrir"));
            QVERIFY(plain.autoAdjust(kind));
            QVERIFY(img::convertToSmartObject(s.doc()));
            const auto contents = s.doc().layer(0).smart->contents;
            const auto at = [](Session& of, int x) { return of.doc().layer(0).pixelAt(x, 10); };
            const auto first = at(s, 5);
            const int steps = s.history().index();
            QVERIFY(s.canAutoAdjust(kind));
            QVERIFY(s.autoAdjust(kind));
            QCOMPARE(s.history().index(), steps + 1);
            QCOMPARE(s.doc().layer(0).smart->contents, contents);
            QCOMPARE(int(s.doc().layer(0).smart->filters.size()), 1);
            for (const int x : {5, 30}) QVERIFY(at(s, x) == at(plain, x));
            QVERIFY(at(s, 5) != first);
            img::renderSmartObject(s.doc().layer(0));
            for (const int x : {5, 30}) QVERIFY(at(s, x) == at(plain, x));
            s.undo();
            QVERIFY(at(s, 5) == first);
        }
        // Avec une sélection, seule sa zone change, et le masque filtrant la garde
        Session part(twoGrays(), QStringLiteral("Ouvrir"));
        QVERIFY(img::convertToSmartObject(part.doc()));
        part.doc().setSelection(img::Mask::rect(40, 20, {0, 0, 30, 20}));
        QVERIFY(part.autoAdjust(A::Tone));
        QVERIFY(part.doc().layer(0).pixelAt(25, 10) == (img::Rgba8{255, 255, 255, 255}));
        QVERIFY(part.doc().layer(0).pixelAt(35, 10) == (img::Rgba8{160, 130, 100, 255}));
        // Un autre filtre dynamique, un verrou ou un calque masqué la refusent
        for (int why = 0; why < 3; ++why) {
            Session no(twoGrays(), QStringLiteral("Ouvrir"));
            QVERIFY(img::convertToSmartObject(no.doc()));
            QVERIFY(no.canAutoAdjust(A::Tone));
            if (why == 0)
                img::editSmartFilters(no.doc().layer(0), no.doc().bounds(), [](img::SmartObject& sm) {
                    sm.filters.push_back({.command = "image.adjustments.invert", .name = "Négatif"});
                });
            else if (why == 1) no.setLayerLocks(0, img::LockPixels);
            else no.setLayerVisible(0, false);
            QVERIFY(!no.canAutoAdjust(A::Tone));
            QVERIFY(!no.autoAdjust(A::Tone));
        }
    }
};

static const UiTestsIn<UiTest431Peinture> registered;
#include "test_431_peinture.moc"

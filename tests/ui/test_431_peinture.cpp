#include "common.h"

#include "mainwindow_p.h"

#include "core/smartobject.h"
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

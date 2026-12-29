#include "common.h"
#include "panelicons.h"

// Règles reprises de PhotoCraft : panneau Annotations réduit en icône, grandes transformations calculées à part
class UiTest438ObjetsB : public UiTests {
    Q_OBJECT

private slots:
    // Dans une colonne d'icônes, le bouton du panneau Annotations suit son volet, ouvert ou fermé d'où que ce soit (PhotoCraft #26223)
    void notesToggleFollowsItsFlyout()
    {
        const auto forget = [] {
            for (const char* k : {"window/docks", "window/icons", "window/iconColumns", "workspace/current", "workspace/modified", "workspace/custom", "workspace/saved"})
                QSettings().remove(QLatin1String(k));
        };
        forget();
        const auto clean = qScopeGuard(forget);
        MainWindow w;
        w.resize(1400, 850);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(w.newDocument(300, 200, true));
        w.setTool(Tool::Note);
        auto* toggle = w.findChild<QToolButton*>(QStringLiteral("notesPanelToggle"));
        QVERIFY(toggle && !toggle->isChecked());
        auto* manager = w.findChild<ads::CDockManager*>();
        ads::CDockWidget* notes = manager->findDockWidget(QStringLiteral("notes"));
        ads::CDockWidget* layers = manager->findDockWidget(QStringLiteral("layers"));
        manager->addDockWidgetTabToArea(notes, layers->dockAreaWidget());
        notes->toggleView(true);
        notes->setAsCurrentTab();
        QTRY_VERIFY(toggle->isChecked());
        w.collapseColumn(layers->dockAreaWidget()->parentWidget());
        PanelIcons* column = w.iconColumn(1);
        QTRY_VERIFY(column->isVisible() && column->isRevealed(QStringLiteral("notes")));
        QTRY_VERIFY(!toggle->isChecked());
        toggle->click();
        QCOMPARE(column->openPanel(), QStringLiteral("notes"));
        QVERIFY(toggle->isChecked());
        column->close();
        QVERIFY(!toggle->isChecked());
        column->open(QStringLiteral("notes"));
        QVERIFY(toggle->isChecked());
        column->open(QStringLiteral("layers")); // un autre onglet du même volet
        QVERIFY(!toggle->isChecked());
        column->open(QStringLiteral("notes"));
        toggle->click();
        QVERIFY(column->openPanel().isEmpty() && !toggle->isChecked());
    }

    // Plusieurs calques, un texte, un objet dynamique, la Marionnette et la Déformation de perspective : à part, avec progression ;
    // Annuler rend la boîte telle qu'elle était, et le résultat est le même que tout de suite (PhotoCraft #1015)
    void largeLayerTransformsRunApart_data()
    {
        QTest::addColumn<QByteArray>("kind");
        QTest::addColumn<QByteArray>("how");
        for (const char* kind : {"calques", "partie", "texte", "objet", "pixels"})
            for (const char* how : {"rotation", "perspective", "grille", "marionnette", "plans"}) {
                const QByteArray k(kind), h(how);
                const bool pins = h == "marionnette" || h == "plans";
                if (k == "pixels" ? !pins : k == "objet" ? pins : pins || (h == "grille" && k != "texte") || (h == "perspective" && k == "texte")) continue;
                QTest::newRow(k + ' ' + h) << k << h;
            }
    }
    void largeLayerTransformsRunApart()
    {
        QFETCH(QByteArray, kind);
        QFETCH(QByteArray, how);
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(900, 700, true);
        QVERIFY(c);
        Session* s = c->session();
        if (kind == "texte") {
            img::TextContent t;
            t.text = "Imagine\nImagine";
            t.size = 150;
            t.m = {1, 0, 0, 1, 100, 250};
            s->newTextLayer(t);
            s->commit(QStringLiteral("Texte"));
        } else {
            s->editLayers([&](img::Document& d) {
                for (int n = 0; n < (kind == "calques" || kind == "partie" ? 2 : 1); ++n) {
                    const int i = d.addLayer("Motif");
                    for (int y = 100; y < 600; y += 20)
                        for (int x = 100 + 200 * n; x < 600 + 200 * n; x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 251), 255});
                    d.layer(i).mask = img::maskFromSelection(img::Mask::rect(900, 700, {150, 100, 550, 450}), true);
                }
                return true;
            }, QStringLiteral("Motif"));
            if (kind == "objet") s->editLayers([](img::Document& d) { return img::convertToSmartObject(d); }, QStringLiteral("Objet"));
            if (kind == "calques" || kind == "partie") s->setLayerSelection({1, 2}, 2);
            if (kind == "partie") s->combineSelection(img::Mask::rect(900, 700, {200, 200, 400, 250}), img::Mask::Op::Replace, QStringLiteral("Rectangle"));
        }
        const auto pixels = [&] {
            std::vector<uint8_t> all(900 * 700 * 4);
            s->doc().composite({0, 0, 900, 700}, all.data(), 900 * 4);
            return all;
        };
        TransformState& t = w.tools().transform;
        const auto turn = [&] {
            const char* id = how == "marionnette" ? "edit.puppetWarp" : how == "plans" ? "edit.perspectiveWarp" : how == "rotation" ? "edit.transform.rotate" : how == "grille" ? "edit.transform.warp" : "edit.transform.perspective";
            w.command(QLatin1String(id))->trigger();
            if (!c->isTransforming()) return false;
            if (t.puppet) c->puppetSetPins({{.src = {150, 150}, .dst = {150, 150}}, {.src = {500, 150}, .dst = {450, 250}}, {.src = {300, 500}, .dst = {300, 480}}}, {1});
            else if (t.perspective) c->perspectiveSetPlanes({{{{{100, 100}, {600, 100}, {600, 600}, {100, 600}}}, {{{160, 130}, {580, 100}, {600, 600}, {100, 560}}}}}, 0);
            else if (how == "rotation") t.angle = 17;
            else if (how == "perspective") t.makeQuad(), (*t.quad)[0] += QPointF(60, 0), (*t.quad)[1] -= QPointF(60, 0);
            else t.warp->style = img::WarpStyle::Arc, t.warp->bend = 25, emit c->transformChanged();
            return true;
        };
        const auto progress = [&] { return w.findChild<QProgressDialog*>(QStringLiteral("wholeProgress")); };
        for (int again = 0; again < (how == "grille" ? 2 : 1); ++again) { // la seconde fois, la déformation enregistrée se rouvre
            const auto start = pixels();
            const int before = s->history().index();
            Session::wholeWaitMs = 60000;
            QVERIFY(turn());
            if (again) t.warp->bend = 40;
            QVERIFY(c->applyTransform());
            QVERIFY(!s->isLate() && !c->isTransforming());
            QCOMPARE(s->history().index(), before + 1);
            const auto wanted = pixels();
            const auto area = s->doc().selection();
            const std::string name = s->doc().layer(1).name;
            QVERIFY(wanted != start);
            s->undo();
            QVERIFY(pixels() == start);
            Session::wholeWaitMs = 0;
            QVERIFY(turn());
            if (again) t.warp->bend = 40;
            const TransformState asked = t;
            QVERIFY(c->applyTransform());
            QVERIFY(s->isLate() && progress());
            QVERIFY(pixels() == start); // les calques d'avant, le temps du calcul
            progress()->findChild<QPushButton*>()->click();
            QTRY_VERIFY(!s->isLate() && c->isTransforming());
            QCOMPARE(s->history().index(), before);
            QVERIFY(t.quad == asked.quad && t.angle == asked.angle && t.warp.has_value() == asked.warp.has_value());
            QVERIFY(!asked.warp || img::sameWarp(*t.warp, *asked.warp));
            QVERIFY(t.puppet.has_value() == asked.puppet.has_value() && t.perspective.has_value() == asked.perspective.has_value());
            QVERIFY(!asked.puppet || (t.puppet->warp == asked.puppet->warp && t.puppet->undo.size() == asked.puppet->undo.size()));
            QVERIFY(!asked.perspective || t.perspective->planes == asked.perspective->planes);
            QVERIFY(c->applyTransform());
            QVERIFY(s->isLate());
            QTRY_VERIFY_WITH_TIMEOUT(!s->isLate(), 60000);
            QCoreApplication::processEvents();
            QVERIFY(!c->isTransforming());
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(pixels() == wanted);
            QVERIFY(s->doc().selection().bounds() == area.bounds() && s->doc().layer(1).name == name);
            s->undo();
            QVERIFY(pixels() == start);
            s->redo();
            QVERIFY(pixels() == wanted);
        }
        s->setUnsaved(false);
    }

    // Sur un objet dynamique, la Marionnette et la Déformation de perspective deviennent un filtre dynamique, rendu à part comme les
    // autres : la fenêtre ne se fige pas, et la boîte ne se rouvre pas après une autre commande abandonnée (PhotoCraft #1015)
    void largeSmartWarpsRunApart()
    {
        const auto clean = qScopeGuard([wait = Session::wholeWaitMs] { Session::wholeWaitMs = wait; });
        MainWindow w;
        w.resize(1600, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        CanvasWidget* c = w.newDocument(900, 700, true);
        QVERIFY(c);
        Session* s = c->session();
        s->editLayers([](img::Document& d) {
            const int i = d.addLayer("Motif");
            for (int y = 100; y < 600; y += 20)
                for (int x = 100; x < 600; x += 20) d.layer(i).pixels.fillRect({x, y, 20, 20}, {uint8_t(x / 4), uint8_t(y / 3), uint8_t(x * y % 251), 255});
            return img::convertToSmartObject(d);
        }, QStringLiteral("Objet"));
        const auto pixels = [&] {
            std::vector<uint8_t> all(900 * 700 * 4);
            s->doc().composite({0, 0, 900, 700}, all.data(), 900 * 4);
            return all;
        };
        const auto bend = [&](bool puppet) {
            w.command(QLatin1String(puppet ? "edit.puppetWarp" : "edit.perspectiveWarp"))->trigger();
            if (!c->isTransforming()) return false;
            if (puppet) c->puppetSetPins({{.src = {150, 150}, .dst = {150, 150}}, {.src = {500, 150}, .dst = {450, 250}}, {.src = {300, 500}, .dst = {300, 480}}}, {1});
            else c->perspectiveSetPlanes({{{{{100, 100}, {600, 100}, {600, 600}, {100, 600}}}, {{{160, 130}, {580, 100}, {600, 600}, {100, 560}}}}}, 0);
            return true;
        };
        for (const bool puppet : {true, false}) {
            const auto start = pixels();
            const int before = s->history().index();
            QVERIFY(bend(puppet));
            QVERIFY(c->commitTransform()); // tout de suite
            QVERIFY(!s->isLate());
            const auto wanted = pixels();
            QVERIFY(wanted != start);
            s->undo();
            QVERIFY(pixels() == start);
            QVERIFY(bend(puppet));
            QVERIFY(c->applyTransform());
            QVERIFY(s->isLate() && !s->isWholeLate() && !c->isTransforming());
            s->finishLate();
            QCOMPARE(s->history().index(), before + 1);
            QVERIFY(pixels() == wanted);
            // Une taille d'image abandonnée ensuite laisse la boîte fermée
            Session::wholeWaitMs = 0;
            {
                const Session::Later later(s);
                s->changeWhole(QStringLiteral("Taille"), [](img::Document&) { return QThread::msleep(200), true; }, [](img::Document) {});
            }
            QVERIFY(s->isWholeLate());
            s->cancelLate();
            QTest::qWait(50);
            s->finishLate();
            QVERIFY(!c->isTransforming());
        }
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest438ObjetsB> registered;
#include "test_438_objetsb.moc"

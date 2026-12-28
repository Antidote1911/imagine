#include "common.h"

// Derniers réglages par Alt, Arrière-plan sans style, dégradé et motif des incrustations, compositions : lot 412
class UiTest412Calques : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1200, 800);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    static bool dialogBox(MainWindow& w, QAction* action, const std::function<void(QDialog*)>& in)
    {
        bool seen = false;
        QTimer::singleShot(20, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(dlg);
            in(dlg);
            seen = true;
        });
        action->trigger();
        return seen;
    }
    static img::LayerStyle overlay(img::FxKind kind) { return {true, {img::defaultEffect(kind)}}; }

private slots:
    // Alt avec le raccourci : ces boîtes aussi repartent des réglages du dernier OK (#8900)
    void dialogsAtLastSettings()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(40, 40, false);
        canvas->session()->editLayers([](img::Document& d) {
            d.layer(0).pixels.fillRect({0, 0, 20, 40}, {200, 60, 40, 255});
            return true;
        }, QStringLiteral("Test"));
        for (const char* name : {"shadowsHighlights", "replaceColor", "matchColor", "hdrToning"}) {
            QAction* const menu = w.command(QStringLiteral("image.adjustments.") + QLatin1String(name));
            auto* const again = w.findChild<QAction*>(QStringLiteral("lastSettings.") + QLatin1String(name));
            QVERIFY2(menu && again, name);
            const auto run = [&](QAction* action, double step, bool ok) {
                double was = -1000;
                (void)dialogBox(w, action, [&](QDialog* dlg) {
                    // Le dernier champ : aucun autre souvenir ne le garde
                    auto* field = dlg->findChildren<QDoubleSpinBox*>().last();
                    was = field->value();
                    field->setValue(was + step);
                    ok ? dlg->accept() : dlg->reject();
                });
                return was;
            };
            const double neutral = run(menu, 7, false);
            QVERIFY2(neutral > -1000, name);
            const double step = neutral >= 90 ? -7 : 7;
            QVERIFY2(run(again, step, true) == neutral, name); // rien encore validé
            QVERIFY2(run(menu, 0, false) == neutral, name);
            QVERIFY2(std::abs(run(again, step, false) - (neutral + step)) < 1e-6, name);
            QVERIFY2(std::abs(run(again, 0, false) - (neutral + step)) < 1e-6, name); // Annuler n'a rien retenu
        }
    }

    // Vignettes masquées, chaque réglage garde l'icône de sa sorte (#9038)
    void adjustmentGlyphsWithoutThumbnails()
    {
        QSettings().setValue(QStringLiteral("layers/thumbnailSize"), 0);
        const auto restore = qScopeGuard([] { QSettings().remove(QStringLiteral("layers/thumbnailSize")); });
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        for (const auto kind : {img::Adjustment::Kind::Levels, img::Adjustment::Kind::Vibrance}) {
            img::Adjustment a;
            a.kind = kind;
            s->newAdjustmentLayer(a, QString(), QStringLiteral("Réglage"), img::BlendMode::Normal, 100, false);
        }
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto glyph = [&](int row) { return list->item(row)->data(Qt::DecorationRole).value<QPixmap>().toImage(); };
        QTRY_COMPARE(list->count(), 3);
        QVERIFY(!glyph(0).isNull() && !glyph(1).isNull() && !glyph(2).isNull());
        QVERIFY(glyph(0) != glyph(1) && glyph(1) != glyph(2) && glyph(0) != glyph(2));
    }

    // L'Arrière-plan actif grise les styles, sauf Copier et l'éclairage global ; Coller vaut si un autre calque choisi le prend
    void backgroundTakesNoStyle()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, true)->session();
        s->addLayer();
        const auto enabled = [&](const char* name) { return w.command(QStringLiteral("layer.layerStyle.") + QLatin1String(name))->isEnabled(); };
        s->editLayers([](img::Document& d) {
            d.layer(1).style = std::make_shared<const img::LayerStyle>(overlay(img::FxKind::ColorOverlay));
            return true;
        }, QStringLiteral("Test"));
        s->setActiveLayer(1);
        QVERIFY(enabled("blendingOptions") && enabled("dropShadow") && enabled("copyLayerStyle"));
        w.command(QStringLiteral("layer.layerStyle.copyLayerStyle"))->trigger();
        QTRY_VERIFY(enabled("pasteLayerStyle"));
        s->setActiveLayer(0);
        QVERIFY(s->doc().activeLayer()->background);
        for (const char* name : {"blendingOptions", "dropShadow", "gradientOverlay", "pasteLayerStyle", "clear"}) QTRY_VERIFY2(!enabled(name), name);
        QVERIFY(enabled("copyLayerStyle") && enabled("globalLight"));
    }

    // Incrustation en dégradé : la transparence et les points médians du dégradé choisi arrivent dans l'effet (#14911) ;
    // « Gris, blanc » vient en tête de la liste, sur cette page seulement (#16710)
    void overlayGradientKeepsItsStops()
    {
        LayerStyleDialog::State state;
        state.style = overlay(img::FxKind::GradientOverlay);
        LayerStyleDialog dialog(nullptr, state, img::FxKind::GradientOverlay, {});
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto usual = dialog.current()->gradient.stops;
        const auto factory = dialog.findChildren<QAction*>(QStringLiteral("overlayFactoryGradient"));
        QCOMPARE(factory.size(), 1);
        QToolButton* field = nullptr;
        for (auto* b : dialog.findChildren<QToolButton*>(QStringLiteral("effectGradient")))
            if (b->isVisible()) field = b;
        QVERIFY(field && field->menu()->actions().first() == factory.first());
        img::GradientPreset p;
        p.name = "Essai";
        p.colors = {{0, img::GradientPreset::Source::Foreground, {}}, {1, img::GradientPreset::Source::Rgb, {1, 0, 0}}};
        p.colorMidpoints = {0.25f};
        p.opacity = {{0, 1}, {1, 0}};
        p.opacityMidpoints = {0.75f};
        auto* picker = field->menu()->findChild<GradientPicker*>();
        if (!picker)
            for (QAction* a : field->menu()->actions())
                if (auto* wa = qobject_cast<QWidgetAction*>(a)) picker = qobject_cast<GradientPicker*>(wa->defaultWidget());
        QVERIFY(picker);
        emit picker->chosen(p);
        const auto g = dialog.current()->gradient;
        QCOMPARE(g.stops.size(), size_t(2));
        QCOMPARE(g.midpoints, std::vector<float>{0.25f});
        QCOMPARE(g.opacity.size(), size_t(2));
        QCOMPARE(g.opacity.back().second, 0.f);
        QCOMPARE(g.opacityMidpoints, std::vector<float>{0.75f});
        factory.first()->trigger();
        QVERIFY(dialog.current()->gradient.stops == usual);
        QVERIFY(dialog.current()->gradient.opacityMidpoints != g.opacityMidpoints);
    }

    // Le menu de l'Incrustation de motif : nouveau, renommer, cinq vues, motifs par défaut (#16974)
    void overlayPatternGear()
    {
        auto& lib = PatternLibrary::instance();
        lib.reset();
        const auto restore = qScopeGuard([&] { lib.reset(); });
        const auto base = lib.names().size();
        LayerStyleDialog::State state;
        state.style = overlay(img::FxKind::PatternOverlay);
        state.style.items.front().pattern = {"Du calque", 1, 1, {12, 45, 99, 255}};
        LayerStyleDialog dialog(nullptr, state, img::FxKind::PatternOverlay, {});
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        const auto action = [&](const char* name) { return dialog.findChild<QAction*>(QLatin1String(name)); };
        const auto named = [&](const char* name, const QString& text) {
            QTimer::singleShot(0, &dialog, [&, text] {
                auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
                QVERIFY(ask);
                ask->setTextValue(text);
                ask->accept();
            });
            action(name)->trigger();
        };
        named("overlayPatternNew", QStringLiteral("Gardé"));
        QCOMPARE(lib.names().size(), base + 1);
        QCOMPARE(lib.groups().back().items.back().name, std::string("Gardé"));
        QComboBox* field = nullptr;
        for (auto* c : dialog.findChildren<QComboBox*>(QStringLiteral("effectPattern")))
            if (c->isVisible()) field = c;
        QVERIFY(field);
        QCOMPARE(field->iconSize(), QSize(60, 60));
        field->setCurrentIndex(static_cast<int>(base));
        named("overlayPatternRename", QStringLiteral("Autre"));
        QCOMPARE(lib.groups().back().items.back().name, std::string("Autre"));
        auto* view = qobject_cast<QListView*>(field->view());
        QVERIFY(view);
        action("overlayPatternView4")->trigger();
        QCOMPARE(view->viewMode(), QListView::ListMode);
        QCOMPARE(view->iconSize(), QSize(64, 64));
        action("overlayPatternView1")->trigger();
        QCOMPARE(view->viewMode(), QListView::IconMode);
        QCOMPARE(view->iconSize(), QSize(32, 32));
        // Un motif d'usine supprimé revient, sans doubler les autres
        lib.remove(0);
        QCOMPARE(lib.names().size(), base);
        action("overlayPatternDefaults")->trigger();
        QCOMPARE(lib.names().size(), base + 1);
        action("overlayPatternDefaults")->trigger();
        QCOMPARE(lib.names().size(), base + 1);
    }

    // Exporter la base ou un calque d'un masque d'écrêtage donne le masque entier, à la taille de la base (#14813)
    void exportTakesTheClippingGroup()
    {
        MainWindow w;
        Session* s = w.newDocument(140, 140, false)->session();
        s->editLayers([](img::Document& d) {
            d.layer(0).pixels.fillRect({20, 20, 60, 60}, {0, 160, 0, 255});
            d.layer(0).blend = img::BlendMode::Screen;
            const int clip = d.addLayer("Écrêté");
            d.layer(clip).pixels.fillRect({50, 50, 60, 60}, {255, 255, 0, 255});
            d.layer(clip).clipped = true;
            const int other = d.addLayer("Autre");
            d.layer(other).pixels.fillRect({100, 0, 20, 20}, {0, 160, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        for (const int i : {0, 1}) {
            s->setActiveLayer(i);
            const auto assets = s->selectedAssets();
            QCOMPARE(assets.size(), size_t(1));
            QCOMPARE(assets.front().image.size(), QSize(60, 60));
            QCOMPARE(assets.front().origin, QPoint(20, 20));
            QCOMPARE(assets.front().image.pixelColor(5, 5), QColor(0, 160, 0));
            QCOMPARE(assets.front().image.pixelColor(50, 50), QColor(255, 255, 0));
        }
        // Le calque exporté se voit même masqué ; l'export de la base le laisse masqué (#15040)
        s->setLayerVisible(1, false);
        s->setActiveLayer(1);
        QCOMPARE(s->selectedAssets().front().image.pixelColor(50, 50), QColor(255, 255, 0));
        s->setActiveLayer(0);
        QCOMPARE(s->selectedAssets().front().image.pixelColor(50, 50), QColor(0, 160, 0));
        s->setActiveLayer(2);
        QCOMPARE(s->selectedAssets().front().image.size(), QSize(20, 20));
        QCOMPARE(s->doc().layer(0).blend, img::BlendMode::Screen);
    }

    // Fusionner des calques garde le calque du haut, Fusionner avec le calque inférieur celui du bas (#17802)
    void mergeKeepsALayer()
    {
        MainWindow w;
        Session* s = w.newDocument(40, 40, false)->session();
        s->editLayers([](img::Document& d) {
            for (const char* name : {"A", "B"}) d.layer(d.addLayer(name)).pixels.fillRect({name[0] == 'A' ? 0 : 20, 0, 15, 15}, {255, 0, 0, 255});
            return true;
        }, QStringLiteral("Test"));
        const uint64_t a = s->doc().layer(1).uid, b = s->doc().layer(2).uid;
        s->setLayerSelection({1, 2}, 2);
        s->mergeDown();
        QCOMPARE(s->doc().layerCount(), 2);
        QCOMPARE(s->doc().layer(1).uid, b);
        QCOMPARE(s->doc().layer(1).name, std::string("B"));
        s->undo();
        QCOMPARE(s->doc().layer(1).uid, a);
        s->setLayerSelection({2}, 2);
        s->mergeDown();
        QCOMPARE(s->doc().layer(1).uid, a);
    }

    // En mode Masque, la ligne du calque actif prend la couleur du masque ; pas avec plusieurs calques choisis (#17796)
    void quickMaskTintsTheActiveRow()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        s->addLayer();
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 2);
        // À droite du nom, loin de la vignette et de l'œil
        const auto redness = [&](int row) {
            const QRect r = list->visualItemRect(list->item(row));
            const QImage image = list->viewport()->grab(QRect(r.right() - 60, r.top() + 3, 1, 1)).toImage();
            return image.pixelColor(0, 0).red() - image.pixelColor(0, 0).green();
        };
        QVERIFY(redness(0) < 10);
        s->toggleQuickMask();
        QTRY_VERIFY(redness(0) > 60);
        QVERIFY(redness(1) < 10);
        s->toggleQuickMask();
        QTRY_VERIFY(redness(0) < 10);
    }

    // Dans Propriétés, le filtre choisi d'un Filtre photo a son propre état ; Annuler rend la densité saisie avant (#20598)
    void photoFilterPickIsItsOwnStep()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        s->newAdjustmentLayer(img::Adjustment{.kind = img::Adjustment::Kind::PhotoFilter}, QStringLiteral("Filtre photo 1"), QStringLiteral("Filtre photo"));
        auto* panel = w.findChild<PropertiesPanel*>();
        QVERIFY(panel);
        QComboBox* filter = nullptr;
        QTRY_VERIFY((filter = panel->findChild<QComboBox*>(QStringLiteral("filter"))));
        const auto now = [&] { return *s->doc().activeLayer()->adjustment; };
        const int before = s->history().count();
        panel->findChildren<QDoubleSpinBox*>().last()->setValue(60);
        QTRY_COMPARE(s->history().count(), before + 1);
        const auto typed = img::encodeAdjustment(now());
        filter->setCurrentIndex(5);
        emit filter->activated(5);
        QTRY_COMPARE(s->history().count(), before + 2);
        QVERIFY(img::encodeAdjustment(now()) != typed);
        s->undo();
        QCOMPARE(img::encodeAdjustment(now()), typed);
    }

    // La ligne choisie dans le panneau Compositions ne passe pas d'un document à l'autre
    void compSelectionStaysInItsDocument()
    {
        MainWindow w;
        show(w);
        const auto make = [&] {
            Session* s = w.newDocument(40, 40, false)->session();
            s->editLayers([](img::Document& d) { return img::newLayerComp(d, "Un", "", true, true, true) && img::newLayerComp(d, "Deux", "", true, true, true); }, QStringLiteral("Test"));
            return s;
        };
        Session* one = make();
        Session* two = make();
        LayerCompsPanel panel;
        panel.setSession(one);
        auto* list = panel.findChild<QListWidget*>(QStringLiteral("layerCompsList"));
        QVERIFY(list && list->count() > 0);
        list->setCurrentRow(1);
        QCOMPARE(panel.selectedComp(), one->doc().comps.list.front().id);
        panel.setSession(two); // la dernière appliquée de ce document
        QCOMPARE(panel.selectedComp(), two->doc().comps.lastApplied);
        QVERIFY(two->doc().comps.lastApplied != two->doc().comps.list.front().id);
    }
};

static const UiTestsIn<UiTest412Calques> registered;

#include "test_412_calques.moc"

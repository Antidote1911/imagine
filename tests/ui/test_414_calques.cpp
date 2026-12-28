#include "common.h"

#include <QContextMenuEvent>
#include <QInputDialog>

// Masque vectoriel appliqué, bulles des masques, motifs, calque d'index, champ du nom, ancrage des panneaux : lot 414
class UiTest414Calques : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }
    // Répond à la saisie d'un nom ; vide : annule
    static void answer(const QString& name, bool& seen)
    {
        QTimer::singleShot(50, qApp, [name, &seen] {
            auto* dlg = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            seen = true;
            dlg->setTextValue(name);
            name.isEmpty() ? dlg->reject() : dlg->accept();
        });
    }

private slots:
    // Appliquer le masque vectoriel : dans les pixels, en une étape ; le masque de fusion reste (#31380)
    void applyVectorMaskCommand()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(80, 60, false)->session();
        s->editLayers([](img::Document& d) {
            d.layer(0).pixels.fillRect({10, 10, 30, 30}, {200, 60, 40, 255});
            d.layer(0).vmask.emplace().path = img::rectShape(20, 15, 15, 15);
            d.layer(0).vmask->density = 0.5f;
            d.layer(0).mask.emplace(255);
            return true;
        }, QStringLiteral("Test"));
        QAction* apply = w.command(QStringLiteral("layer.vectorMask.apply"));
        QVERIFY(apply && apply->isEnabled());
        const auto pixel = [&](int x, int y) {
            std::array<uint8_t, 4> px{};
            s->doc().composite({x, y, 1, 1}, px.data(), 4);
            return px;
        };
        const auto in = pixel(27, 22), out = pixel(11, 39);
        const int steps = s->history().count();
        apply->trigger();
        const img::Layer& l = s->doc().layer(0);
        QVERIFY(!l.vmask && l.mask);
        QCOMPARE(s->history().count(), steps + 1);
        QCOMPARE(QString::fromStdString(s->history().label(s->history().index())), QStringLiteral("Appliquer le masque vectoriel"));
        QVERIFY(pixel(27, 22) == in && pixel(11, 39) == out);
        QCOMPARE(int(l.pixelAt(27, 22).a), 255);
        QVERIFY(std::abs(int(l.pixelAt(11, 39).a) - 128) <= 1);
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(s->doc().layer(0).vmask && int(s->doc().layer(0).pixelAt(11, 39).a) == 255);

        // Refusé : masque désactivé, Tout verrouiller, effets que le masque masque, dégradé aligné sur le calque
        const auto refused = [&](const std::function<void(img::Layer&)>& change) {
            img::Layer copy = s->doc().layer(0);
            change(copy);
            return img::canApplyVectorMask(s->doc().layer(0)) && !img::canApplyVectorMask(copy);
        };
        const auto style = [](img::FxKind kind) { return std::make_shared<const img::LayerStyle>(img::LayerStyle{true, {img::defaultEffect(kind)}}); };
        QVERIFY(refused([](img::Layer& x) { x.vmask->enabled = false; }));
        QVERIFY(refused([](img::Layer& x) { x.locks = img::LockAll; }));
        QVERIFY(refused([&](img::Layer& x) { x.style = style(img::FxKind::DropShadow), x.advanced.vmaskHidesEffects = true; }));
        QVERIFY(refused([&](img::Layer& x) { x.style = style(img::FxKind::DropShadow), x.advanced.transparencyShapes = false; }));
        QVERIFY(refused([&](img::Layer& x) { x.style = style(img::FxKind::GradientOverlay); }));
        QVERIFY(!refused([&](img::Layer& x) { x.style = style(img::FxKind::DropShadow); }));
        QVERIFY(refused([](img::Layer& x) { x.group = true; }));
    }

    // Densité et Contour progressif des masques ont une bulle, pas ceux du tracé d'une forme (#31398)
    void maskFieldTips()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        const auto mask = [&](bool shape) {
            s->editLayers([&](img::Document& d) {
                img::Layer& l = d.layer(0);
                l.shape = shape;
                l.vmask.emplace().path = img::rectShape(5, 5, 20, 20);
                if (shape) l.fill = std::make_shared<const img::FillContent>();
                return true;
            }, QStringLiteral("Test"));
        };
        const auto tip = [&](const char* name) {
            auto* p = w.findChild<PropertiesPanel*>();
            auto* field = p ? p->findChild<QWidget*>(QLatin1String(name)) : nullptr;
            return field ? field->toolTip() : QStringLiteral("absent");
        };
        mask(false);
        w.command(QStringLiteral("window.panel.properties"))->isChecked() ? void() : w.command(QStringLiteral("window.panel.properties"))->trigger();
        QTRY_COMPARE(tip("vectorMaskDensity"), QStringLiteral("Définir la densité du masque"));
        QCOMPARE(tip("vectorMaskDensityField"), QStringLiteral("Définir la densité du masque"));
        QCOMPARE(tip("vectorMaskFeatherField"), QStringLiteral("Définir le contour progressif du masque"));
        mask(true);
        QTRY_COMPARE(tip("vectorMaskDensityField"), QString());
    }

    // Panneau Motifs : un double-clic renomme ; le nouveau motif se place juste après celui qui est choisi (#31578)
    void patternsPanelNewAndRename()
    {
        PatternLibrary& lib = PatternLibrary::instance();
        lib.reset();
        MainWindow w;
        show(w);
        auto* dm = w.findChild<ads::CDockManager*>();
        dm->findDockWidget(QStringLiteral("patterns"))->setAsCurrentTab();
        auto* list = w.findChild<PatternPicker*>(QStringLiteral("patternsPanel"));
        auto* mode = list->parentWidget()->findChild<QToolButton*>(QStringLiteral("presetListMode"));
        auto* grid = list->parentWidget()->findChild<QAbstractItemView*>(QStringLiteral("presetGrid"));
        QVERIFY(list && mode && grid);
        const auto entry = [&](QMenu& menu) {
            list->fillMenu(menu);
            for (QAction* a : menu.actions())
                if (a->objectName() == QStringLiteral("patternsNew")) return a;
            return static_cast<QAction*>(nullptr);
        };
        {
            QMenu menu;
            QAction* none = entry(menu);
            QVERIFY(none && !none->isEnabled()); // sans document
        }
        Session* s = w.newDocument(16, 16, true)->session();
        QVERIFY(s);
        dm->findDockWidget(QStringLiteral("patterns"))->setAsCurrentTab();
        list->topLevelItem(0)->setExpanded(true);
        const int groups = int(lib.groups().size());
        const auto twice = [&](QAbstractItemView* view, const QString& name) {
            const QModelIndex at = view->model()->index(1, 0, view->model()->index(0, 0));
            const QPoint pos = view->visualRect(at).center();
            bool seen = false;
            QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, pos);
            answer(name, seen);
            QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, pos);
            for (int k = 0; k < 40 && !seen; ++k) QTest::qWait(10);
            return seen;
        };
        QTRY_VERIFY(grid->isVisible());
        QVERIFY(twice(grid, QStringLiteral("Rayé")));
        QCOMPARE(lib.groups()[0].items[1].name, std::string("Rayé"));
        mode->click();
        QTRY_VERIFY(list->isVisible());
        QVERIFY(twice(list, QStringLiteral("Rayures")));
        QCOMPARE(lib.groups()[0].items[1].name, std::string("Rayures"));

        const auto create = [&](const QString& name) {
            w.definePatternName_ = name;
            QMenu menu;
            QAction* a = entry(menu);
            QVERIFY(a && a->isEnabled());
            a->trigger();
        };
        list->clearSelection();
        list->setCurrentItem(list->topLevelItem(0)->child(1));
        create(QStringLiteral("À moi"));
        QCOMPARE(lib.groups()[0].items[2].name, std::string("À moi"));
        QCOMPARE(int(lib.groups().size()), groups);
        list->clearSelection();
        create(QStringLiteral("Seul"));
        QCOMPARE(lib.groups().back().items.back().name, std::string("Seul"));
        QCOMPARE(int(lib.groups().size()), groups + 1);
        lib.reset();
    }

    // Masquer les calques ne masque pas le calque d'index, comme son œil (#26992)
    void hideLayersKeepsIndexLayer()
    {
        MainWindow w;
        show(w);
        img::Document doc(40, 30);
        doc.addLayer("Photo");
        doc.layer(0).pixels.fillRect({0, 0, 20, 30}, {200, 40, 90, 255});
        img::IndexedOptions o;
        o.palette = img::PaletteKind::Exact;
        QVERIFY(img::convertToIndexed(doc, o, "Index", "Fond"));
        Session* s = w.addDocument(std::move(doc), {})->session();
        QVERIFY(img::isIndexLayer(s->doc(), 0));
        const int steps = s->history().count();
        s->toggleSelectedLayersVisible();
        QVERIFY(s->doc().layer(0).visible);
        QCOMPARE(s->history().count(), steps);
        // Un instantané des calques fusionnés n'en fait pas un arrière-plan
        const int at = s->newSnapshot(QStringLiteral("Fusion"), img::History::SnapshotFrom::MergedLayers);
        QVERIFY(at >= 0);
        img::Document back = s->doc();
        img::History own;
        own.reset(back, "Nouveau", "Sans titre-1");
        QVERIFY(own.newSnapshot(back, "Fusion", img::History::SnapshotFrom::MergedLayers) == 1 && own.restoreSnapshot(1, back));
        QVERIFY(!back.layer(0).background);
    }

    // Un clic droit dans le champ du nom ouvre le menu du texte, et le champ reste ouvert (#28447)
    void nameFieldContextMenu()
    {
        MainWindow w;
        show(w);
        w.activateWindow();
        QTRY_VERIFY(w.isActiveWindow());
        w.newDocument(40, 40, false);
        auto* panel = w.findChild<LayersPanel*>();
        QTRY_VERIFY(panel->isVisible());
        const auto settle = [] {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QCoreApplication::processEvents();
        };
        const auto field = [&]() -> QLineEdit* {
            for (auto* f : panel->findChild<QListWidget*>()->findChildren<QLineEdit*>())
                if (f->isVisible()) return f;
            return nullptr;
        };
        settle();
        panel->editActiveName();
        QTRY_VERIFY(field());
        settle();
        QPointer<QLineEdit> edit = field();
        edit->setText(QStringLiteral("Saisi"));
        QContextMenuEvent e(QContextMenuEvent::Mouse, {5, 5}, edit->mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(edit, &e);
        auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
        QVERIFY(menu && menu->actions().size() > 4);
        QVERIFY(edit && edit->isVisible());
        menu->close(); // sans rendre la main : la plateforme offscreen désactive ensuite la fenêtre, ce qui ferme le champ
        QVERIFY(edit && edit->isVisible());
        QCOMPARE(edit->text(), QStringLiteral("Saisi"));
    }

    // Paramètres de forme : la grille se place une fois sur la pointe de la forme choisie ailleurs (#28355)
    void tipGridShowsPickedPreset()
    {
        BrushLibrary& lib = BrushLibrary::instance();
        for (int k = 0; k < 80; ++k) {
            img::BrushPreset p = *lib.at(0);
            p.name = "Essai " + std::to_string(k);
            p.brush.tip.reset();
            p.brush.size = float(300 + k);
            lib.add(p);
        }
        ToolState tools;
        tools.tool = Tool::Brush;
        BrushSettingsPanel panel(&tools);
        panel.resize(620, 500);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* grid = panel.findChild<QListWidget*>(QStringLiteral("brushTips"));
        QVERIFY(grid && grid->verticalScrollBar()->maximum() > 0);
        const auto shown = [&] {
            auto* item = grid->currentItem();
            return item && grid->viewport()->rect().contains(grid->visualItemRect(item).center());
        };
        tools.brush = lib.at(lib.count() - 1)->brush;
        tools.brushPresets[tools.tool] = lib.at(lib.count() - 1)->name;
        panel.refresh();
        QTRY_VERIFY(grid->currentItem() && grid->currentItem()->text() == QStringLiteral("379"));
        QVERIFY(shown());
        // Défilée à la main, elle ne revient pas
        grid->verticalScrollBar()->setValue(0);
        panel.refresh();
        QCOMPARE(grid->verticalScrollBar()->value(), 0);
        QVERIFY(!shown());
        while (lib.count() && QString::fromStdString(lib.at(lib.count() - 1)->name).startsWith(QStringLiteral("Essai "))) lib.remove(lib.count() - 1);
    }

    // Réglages refusés en Couleurs indexées, Bitmap et Multicouche (#28272, #25661)
    void adjustmentsNeedAMode()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(24, 16, false)->session();
        const auto on = [&] {
            s->selectMask(img::Mask::rect(24, 16, {0, 0, 24, 16}), QStringLiteral("Sélection")); // remet les commandes à jour
            QApplication::processEvents();
            QStringList out;
            for (const char* id : {"brightnessContrast", "levels", "curves", "exposure", "channelMixer", "hueSaturation", "clarityDehaze", "grain"})
                if (w.command(QStringLiteral("layer.newAdjustmentLayer.") + QLatin1String(id))->isEnabled()) out << QLatin1String(id);
            return out;
        };
        QCOMPARE(int(on().size()), 8);
        for (const img::ColorMode mode : {img::ColorMode::Indexed, img::ColorMode::Bitmap, img::ColorMode::Multichannel}) {
            s->doc().color.format.mode = mode;
            QCOMPARE(on(), QStringList());
        }
        s->doc().color.format.mode = img::ColorMode::Rgb;
        QCOMPARE(int(on().size()), 8);
    }

    // Convertir pour les filtres dynamiques : « Ne plus afficher » n'est retenu qu'après une conversion (#30216)
    void smartFilterNoticeKeptAfterConversion()
    {
        const QString key = QStringLiteral("smartObjects/skipFilterNotice");
        QSettings().remove(key);
        const auto restore = qScopeGuard([&] { QSettings().remove(key); });
        MainWindow w;
        show(w);
        Session* s = w.newDocument(24, 16, false)->session();
        QStringList seen;
        QTimer closer;
        connect(&closer, &QTimer::timeout, &w, [&] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (!box) return;
            seen << box->text();
            if (box->checkBox()) box->checkBox()->setChecked(true);
            box->button(QMessageBox::Ok)->click();
        });
        closer.start(20);
        const auto run = [&] { w.command(QStringLiteral("filter.convertForSmartFilters"))->trigger(); };
        const bool empty = !img::convertToSmartObject(*std::make_unique<img::Document>(s->doc()), "Calque 0", true);
        run();
        QCOMPARE(QSettings().value(key).toBool(), !empty);
        if (empty) {
            QCOMPARE(int(seen.size()), 2); // la question, puis le refus
            s->editLayers([](img::Document& d) { d.layer(0).pixels.fillRect({2, 2, 10, 10}, {200, 40, 40, 255}); return true; }, QStringLiteral("Test"));
            run();
            QCOMPARE(int(seen.size()), 3);
        }
        QVERIFY(s->doc().layer(0).smart && QSettings().value(key).toBool());
    }

    // Déplacement refusé en entier : un groupe qui contient un calque verrouillé, un calque choisi ou lié verrouillé (#18138, #18139)
    void moveRefusedByInnerLock()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(80, 60, true);
        Session* s = canvas->session();
        w.setTool(Tool::Move);
        const auto build = [&](uint8_t child, bool board, uint8_t deep) {
            s->editLayers([&](img::Document& d) {
                while (d.layerCount() > 1) d.removeLayer(d.layerCount() - 1);
                std::vector<img::Layer> layers = d.layers();
                for (int k = 0; k < 3; ++k) {
                    img::Layer l;
                    l.name = "L" + std::to_string(k);
                    l.pixels.fillRect({10 + 10 * k, 10, 8, 8}, {200, 0, 0, 255});
                    l.depth = k == 0 ? 2 : 1;
                    if (k == 0) l.locks = deep;
                    if (k == 2) l.locks = child;
                    layers.push_back(l);
                    if (k == 0) {
                        img::Layer inner;
                        inner.name = "Dedans";
                        inner.group = true;
                        inner.depth = 1;
                        layers.push_back(inner);
                    }
                }
                img::Layer g;
                g.name = "G";
                g.group = true;
                if (board) g.artboard = img::Artboard{.rect = {0, 0, 60, 40}};
                layers.push_back(g);
                d.restore(std::move(layers), 5, {});
                return true;
            }, QStringLiteral("Test"));
        };
        QString said;
        connect(canvas, &CanvasWidget::message, &w, [&](const QString& text) { said = text; });
        const auto nudge = [&] {
            said.clear();
            const int x = img::contentBounds(s->doc().layer(1)).x;
            canvas->setFocus();
            QTest::keyClick(canvas, Qt::Key_Right);
            return img::contentBounds(s->doc().layer(1)).x - x;
        };
        build(0, false, 0);
        QCOMPARE(nudge(), 1);
        for (const uint8_t lock : {uint8_t(img::LockPosition), uint8_t(img::LockAll)}) {
            build(lock, false, 0);
            const int steps = s->history().count();
            QCOMPARE(nudge(), 0);
            QCOMPARE(said, QStringLiteral("Impossible de déplacer le groupe : il contient un calque verrouillé."));
            QCOMPARE(s->history().count(), steps);
        }
        build(img::LockPixels, false, img::LockPosition); // verrou des pixels, ou deux groupes plus bas : tout part
        QCOMPARE(nudge(), 1);
        build(img::LockAll, true, 0); // un plan de travail emporte tout
        QCOMPARE(nudge(), 1);
        build(0, false, 0);
        s->editLayers([](img::Document& d) {
            d.layer(5).link = d.layer(0).link = 7;
            return true;
        }, QStringLiteral("Lier"));
        QCOMPARE(nudge(), 0);
        QVERIFY(said.contains(QStringLiteral("des calques liés sont verrouillés")));
    }

    // Incrustation en dégradé : Méthode, dans l'ordre Perceptive, Linéaire, Classique, Lisse (#14903)
    void gradientOverlayMethodOrder()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        s->setLayerStyle(0, img::LayerStyle{true, {img::defaultEffect(img::FxKind::GradientOverlay)}}, QStringLiteral("Style"));
        QStringList items;
        QTimer::singleShot(100, &w, [&] {
            auto* dlg = QApplication::activeModalWidget();
            QVERIFY(dlg);
            for (auto* box : dlg->findChildren<QComboBox*>())
                if (box->findText(QStringLiteral("Perceptive")) >= 0 && items.isEmpty())
                    for (int k = 0; k < box->count(); ++k) items << box->itemText(k);
            qobject_cast<QDialog*>(dlg)->reject();
        });
        w.command(QStringLiteral("layer.layerStyle.gradientOverlay"))->trigger();
        QCOMPARE(items, (QStringList{QStringLiteral("Perceptive"), QStringLiteral("Linéaire"), QStringLiteral("Classique"), QStringLiteral("Lisse")}));
    }

    // Un panneau posé contre les documents devient une colonne, qui se réduit en icônes (#28295) ; fermer une rangée du bas rend
    // sa hauteur aux documents, pas à l'autre rangée (#28303)
    void panelsBesideDocuments()
    {
        QSettings().remove(QStringLiteral("window"));
        {
            MainWindow w;
            w.resize(1440, 900);
            w.show();
            QVERIFY(QTest::qWaitForWindowExposed(&w));
            w.newDocument(400, 300, true);
            auto* dm = w.findChild<ads::CDockManager*>();
            const auto dock = [&](const char* id) { return dm->findDockWidget(QLatin1String(id)); };
            const auto height = [&](const char* id) { return dock(id)->dockAreaWidget()->height(); };
            const auto headers = [&] {
                int n = 0;
                for (auto* b : dm->findChildren<QToolButton*>(QStringLiteral("collapseColumn"))) n += b->isVisible();
                return n;
            };
            QTRY_COMPARE(headers(), 1);
            dm->addDockWidget(ads::LeftDockWidgetArea, dock("swatches"), dm->centralWidget()->dockAreaWidget());
            QTRY_COMPARE(headers(), 2);
            dm->addDockWidget(ads::BottomDockWidgetArea, dock("channels"), dm->centralWidget()->dockAreaWidget());
            QTest::qWait(60);
            dm->addDockWidget(ads::TopDockWidgetArea, dock("paths"), dock("channels")->dockAreaWidget());
            QTest::qWait(60);
            QWidget* documents = dm->centralWidget()->dockAreaWidget();
            const int paths = height("paths"), channels = height("channels"), before = documents->height();
            QVERIFY(paths > 20 && channels > 20);
            dock("paths")->toggleView(false);
            QTest::qWait(60);
            QVERIFY2(std::abs(height("channels") - channels) <= 2, qPrintable(QStringLiteral("%1 %2").arg(channels).arg(height("channels"))));
            QVERIFY(documents->height() >= before + paths - 2);
            dock("paths")->toggleView(true);
            QTest::qWait(60);
            QVERIFY2(std::abs(height("paths") - paths) <= 2 && std::abs(documents->height() - before) <= 2,
                     qPrintable(QStringLiteral("%1 %2, %3 %4").arg(paths).arg(height("paths")).arg(before).arg(documents->height())));
        }
        QSettings().remove(QStringLiteral("window"));
    }
};

static const UiTestsIn<UiTest414Calques> registered;

#include "test_414_calques.moc"

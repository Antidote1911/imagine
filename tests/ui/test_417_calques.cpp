#include "common.h"

#include <QInputDialog>

// Forme sans fond, champ Opacité de Nouveau calque, vignette d'un cadre, dégradé des effets : lot 417
class UiTest417Calques : public UiTests {
    Q_OBJECT

    static void show(MainWindow& w)
    {
        w.resize(1300, 900);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
    }

private slots:
    // « Aucun » laisse la forme à son contour ; un Fond réglé à la main lui rend son fond (#16271)
    void shapeWithoutFill()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        s->editLayers([](img::Document& d) {
            img::Layer& l = d.layer(0);
            l.shape = true;
            l.vmask.emplace().path = img::rectShape(10, 10, 40, 40);
            l.fill = std::make_shared<const img::FillContent>();
            l.stroke.emplace().width = 4;
            return true;
        }, QStringLiteral("Test"));
        s->setShapeFill(0, std::nullopt);
        QVERIFY(s->doc().layer(0).unfilled());
        const int steps = s->history().count();
        s->setShapeFill(0, std::nullopt);
        QCOMPARE(s->history().count(), steps);
        s->setSelectedFillOpacity(50);
        QVERIFY(!s->doc().layer(0).noFill);
        s->setSelectedFillOpacity(0);
        QVERIFY(!s->doc().layer(0).unfilled());
        s->setShapeFill(0, std::nullopt); // à 0 % avec un fond, « Aucun » change encore la forme
        QVERIFY(s->doc().layer(0).unfilled());
        s->setShapeFill(0, img::FillContent{.color = {1, 0, 0}});
        QVERIFY(!s->doc().layer(0).noFill);
        QCOMPARE(int(s->doc().layer(0).fillOpacity), 255);
        // L'annulation rend l'état
        w.command(QStringLiteral("edit.undo"))->trigger();
        QVERIFY(s->doc().layer(0).unfilled());
    }

    // Nouveau calque : ce que vaut un texte tapé dans Opacité, et son curseur (#19641, #19642, #19644, #19645, #19646)
    void newLayerOpacityField()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(40, 40, false)->session();
        bool seen = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            const auto close = qScopeGuard([dlg] { dlg->accept(); });
            auto* f = dlg->findChild<QSpinBox*>(QStringLiteral("layerOpacity"));
            QVERIFY(f);
            f->setFocus();
            const QChar point = f->locale().decimalPoint().at(0), other = point == QLatin1Char(',') ? QLatin1Char('.') : QLatin1Char(',');
            const auto type = [&](const QString& text) {
                f->setValue(60);
                f->selectAll();
                QTest::keyClicks(f, text);
                return f->value();
            };
            QCOMPARE(type(QStringLiteral("33") + point + QLatin1Char('6')), 34);
            QTest::keyClick(f, Qt::Key_Up);
            QCOMPARE(f->value(), 35);
            QCOMPARE(type(QStringLiteral("33") + other + QLatin1Char('6')), 0);
            QCOMPARE(type(QStringLiteral("1e2")), 100);
            QCOMPARE(type(QStringLiteral("abc")), 60);
            // Le curseur s'ouvre, son bouton sous la flèche
            auto* arrow = f->findChild<QAction*>(QStringLiteral("sliderArrow"));
            QVERIFY(arrow);
            f->setValue(25);
            arrow->trigger();
            QPointer<QSlider> slider = QApplication::activePopupWidget() ? QApplication::activePopupWidget()->findChild<QSlider*>(QStringLiteral("popupSlider")) : nullptr;
            QVERIFY(slider);
            QStyleOptionSlider opt;
            opt.initFrom(slider);
            opt.minimum = 0, opt.maximum = 100, opt.sliderPosition = opt.sliderValue = 25;
            const int knob = slider->mapToGlobal(slider->style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, slider).center()).x();
            QToolButton* button = nullptr;
            for (auto* b : f->findChildren<QToolButton*>())
                if (b->defaultAction() == arrow) button = b;
            QVERIFY(button);
            QVERIFY2(std::abs(knob - button->mapToGlobal(button->rect().center()).x()) <= 6, qPrintable(QString::number(knob)));
            // Échap défait le dernier pas seulement ; Entrée garde la valeur et laisse la boîte ouverte
            QTest::keyClick(slider, Qt::Key_Right);
            QTest::keyClick(slider, Qt::Key_Right);
            QCOMPARE(f->value(), 27);
            QTest::keyClick(slider, Qt::Key_Escape);
            QCOMPARE(f->value(), 26);
            QTRY_VERIFY(!slider);
            QVERIFY(dlg->isVisible());
            arrow->trigger();
            slider = QApplication::activePopupWidget() ? QApplication::activePopupWidget()->findChild<QSlider*>(QStringLiteral("popupSlider")) : nullptr;
            QVERIFY(slider);
            QTest::keyClick(slider, Qt::Key_Left);
            QTest::keyClick(slider, Qt::Key_Return);
            QCOMPARE(f->value(), 25);
            QVERIFY(dlg->isVisible());
            QVERIFY(f->findChild<QLineEdit*>()->hasSelectedText());
            seen = true;
        });
        w.command(QStringLiteral("layer.new.layer"))->trigger();
        QVERIFY(seen);
        QCOMPARE(int(s->doc().activeLayer()->opacity), 64);
    }

    // Les commandes du panneau Dégradés sous la liste du dégradé d'un effet (#14911)
    void effectGradientCommands()
    {
        auto& store = GradientStore::instance();
        const auto kept = store.groups();
        const auto restore = qScopeGuard([&] { store.setGroups(kept); });
        store.reset();
        const auto usual = store.groups();
        LayerStyleDialog::State state;
        state.style = {true, {img::defaultEffect(img::FxKind::GradientOverlay)}};
        LayerStyleDialog dialog(nullptr, state, img::FxKind::GradientOverlay, {});
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QToolButton* field = nullptr;
        for (auto* b : dialog.findChildren<QToolButton*>(QStringLiteral("effectGradient")))
            if (b->isVisible()) field = b;
        QVERIFY(field);
        const auto action = [&](const char* name) {
            for (QAction* a : field->menu()->actions())
                if (a->objectName() == QLatin1String(name)) return a;
            return static_cast<QAction*>(nullptr);
        };
        QVERIFY(action("effectGradientImport"));
        QTimer::singleShot(0, &dialog, [] {
            auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            QVERIFY(ask);
            ask->setTextValue(QStringLiteral("Gardé"));
            ask->accept();
        });
        action("effectGradientNew")->trigger();
        QCOMPARE(store.groups().front().items.back().name, std::string("Gardé"));
        QCOMPARE(store.groups().front().items.size(), usual.front().items.size() + 1);
        // Un groupe retiré revient, le dégradé ajouté reste, rien ne double
        auto less = store.groups();
        less.erase(less.begin() + 1);
        store.setGroups(less);
        action("effectGradientDefaults")->trigger();
        QCOMPARE(store.groups().size(), usual.size());
        const auto once = store.groups();
        action("effectGradientDefaults")->trigger();
        QVERIFY(store.groups() == once);
        // Supprimer vise le dégradé choisi dans la liste
        GradientPicker* picker = nullptr;
        for (QAction* a : field->menu()->actions())
            if (auto* wa = qobject_cast<QWidgetAction*>(a)) picker = qobject_cast<GradientPicker*>(wa->defaultWidget());
        QVERIFY(picker);
        picker->showPreset(QStringLiteral("Gardé"));
        QVERIFY(action("effectGradientDelete")->isEnabled());
        QTimer::singleShot(0, &dialog, [] {
            auto* ask = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            QVERIFY(ask);
            ask->button(QMessageBox::Yes)->click();
        });
        action("effectGradientDelete")->trigger();
        QCOMPARE(store.groups().front().items.size(), usual.front().items.size());
    }

    // Vignette du contenu d'un cadre : la place du cadre, pas celle du document (#20794)
    void frameContentThumbnail()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(400, 100, false)->session();
        s->editLayers([](img::Document& d) {
            d.layer(0).pixels.fillRect({0, 0, 400, 100}, {220, 30, 30, 255});
            return img::makeFrame(d, img::rectShape(100, 0, 100, 100), std::nullopt, "Cadre", 0) >= 0;
        }, QStringLiteral("Test"));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        const auto content = [&] { return list->count() ? list->item(0)->data(Qt::UserRole + 20).value<QPixmap>() : QPixmap(); };
        QTRY_VERIFY(!content().isNull());
        QCOMPARE(content().width(), content().height());
    }

    // Cadre d'après des calques : la taille proposée, laissée telle quelle, reste celle des calques (#21724)
    void frameFromLayersKeepsProposedSize()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(100, 80, false)->session();
        s->editLayers([](img::Document& d) {
            d.layer(0).pixels.fillRect({10, 20, 31, 17}, {220, 30, 30, 255});
            return true;
        }, QStringLiteral("Test"));
        bool proposed = false;
        QTimer::singleShot(0, this, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* width = dlg->findChild<QDoubleSpinBox*>(QStringLiteral("frameWidth"));
            proposed = width && width->value() == 31 && ActionsPanel::keepsProposed(width);
            dlg->accept();
        });
        w.command(QStringLiteral("layer.new.frameFromLayers"))->trigger();
        QVERIFY(proposed);
        const img::Layer& l = *s->doc().activeLayer();
        QVERIFY(l.frame && l.vmask);
        const auto b = *l.vmask->path.controlBounds();
        QCOMPARE(b[2] - b[0], 31.0);
        QCOMPARE(b[3] - b[1], 17.0);
    }

    // Un clic sur la ligne d'un plan de travail prend l'outil Plan de travail à la place de Déplacement (#19671)
    void artboardRowTakesItsTool()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(200, 100, false)->session();
        s->editLayers([](img::Document& d) {
            d.addLayer("Dedans");
            const int board = d.addLayer("Plan");
            d.layer(board).group = true;
            d.layer(board).expanded = true;
            d.layer(board).artboard.emplace().rect = {20, 20, 120, 60};
            d.layer(board - 1).depth = 1;
            return true;
        }, QStringLiteral("Test"));
        auto* list = w.findChild<LayersPanel*>()->findChild<QListWidget*>();
        QTRY_COMPARE(list->count(), 3);
        const auto press = [&](int row, Qt::KeyboardModifiers mods = {}) {
            const QRect r = list->visualRect(list->model()->index(row, 0));
            QTest::mouseClick(list->viewport(), Qt::LeftButton, mods, QPoint(r.left() + 110, r.center().y()));
            QTest::qWait(QApplication::doubleClickInterval() + 20);
        };
        w.setTool(Tool::Move);
        press(1);
        QCOMPARE(w.tools().tool, Tool::Move);
        press(0, Qt::ControlModifier);
        QCOMPARE(w.tools().tool, Tool::Move);
        press(0);
        QCOMPARE(s->doc().layer(s->doc().active()).name, std::string("Plan"));
        QCOMPARE(s->doc().selectedLayers().size(), size_t(1));
        QCOMPARE(w.tools().tool, Tool::Artboard);
        w.setTool(Tool::Brush);
        press(1);
        press(0);
        QCOMPARE(w.tools().tool, Tool::Brush);
    }

    // Entrée et Échap quittent Opacité et Fond ; Échap rend la valeur d'avant (#19861)
    void layerFieldsGiveTheKeysBack()
    {
        MainWindow w;
        show(w);
        CanvasWidget* canvas = w.newDocument(60, 60, false);
        Session* s = canvas->session();
        s->addLayer();
        auto* panel = w.findChild<LayersPanel*>();
        for (const bool fill : {false, true}) {
            auto* field = panel->findChild<QSpinBox*>(fill ? QStringLiteral("fill") : QStringLiteral("panelOpacity"));
            QVERIFY(field);
            QTRY_VERIFY(field->isEnabled());
            const auto value = [&] { return int(fill ? s->doc().activeLayer()->fillOpacity : s->doc().activeLayer()->opacity); };
            field->setFocus();
            QTRY_VERIFY(field->hasFocus());
            field->selectAll();
            QTest::keyClicks(field, QStringLiteral("40"));
            QTest::keyClick(field, Qt::Key_Return);
            QTRY_VERIFY(canvas->hasFocus());
            QCOMPARE(value(), 102);
            field->setFocus();
            QTRY_VERIFY(field->hasFocus());
            field->selectAll();
            QTest::keyClicks(field, QStringLiteral("70"));
            QTest::keyClick(field, Qt::Key_Escape);
            QTRY_VERIFY(canvas->hasFocus());
            QCOMPARE(value(), 102);
        }
    }

    // Un masque lâché sans dépôt : son calque, et l'image visée (#20875)
    void maskReleasedWithoutDrop()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        s->addLayer();
        const int masked = s->doc().active();
        s->addMask(Session::MaskKind::RevealAll);
        s->setEditingMask(true);
        const auto uid = s->doc().activeLayer()->uid;
        auto* panel = w.findChild<LayersPanel*>();
        const int steps = s->history().count();
        panel->maskReleased(uid);
        QVERIFY(!s->editingMask());
        QCOMPARE(s->history().count(), steps);
        s->setActiveLayer(0);
        panel->maskReleased(uid);
        QCOMPARE(s->doc().active(), masked);
        QVERIFY(!s->editingMask() && s->hasMask());
        QCOMPARE(s->history().count(), steps);
    }

    // Valeurs de départ des lueurs et du satin (#14917, #14944, #14987) ; mise à l'échelle à 100 % sans étape (#14991)
    void effectStartValues()
    {
        for (const auto kind : {img::FxKind::OuterGlow, img::FxKind::InnerGlow}) {
            const img::Effect e = img::defaultEffect(kind);
            QVERIFY((e.color == std::array<float, 3>{1, 1, 1}));
            QVERIFY(e.opacity == .35f && e.size == 7);
        }
        const img::Effect satin = img::defaultEffect(img::FxKind::Satin);
        QVERIFY(satin.angle == 90 && satin.distance == 50 && satin.size == 80 && satin.contour.linear());

        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        s->addLayer();
        QVERIFY(s->setLayerStyle(s->doc().active(), img::LayerStyle{true, {satin}}, QStringLiteral("Style")));
        const int steps = s->history().count();
        auto* command = w.command(QStringLiteral("layer.layerStyle.scaleEffects"));
        QTRY_VERIFY(command->isEnabled());
        QTimer::singleShot(0, this, [] {
            if (auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget())) dlg->accept();
        });
        command->trigger();
        QCOMPARE(s->history().count(), steps);
        QCOMPARE(s->doc().activeLayer()->style->items.front().size, 80.f);
    }

    // Une étape de style jouée sur l'Arrière-plan est refusée sans rien changer (PhotoCraft 647b145011, c5230715d9)
    void backgroundRefusesStyleSteps()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, true)->session();
        s->addLayer();
        const img::LayerStyle style{true, {img::defaultEffect(img::FxKind::ColorOverlay)}};
        img::AdvancedBlending advanced;
        advanced.excluded = 2;
        QTimer closer; // l'alerte d'une étape refusée
        connect(&closer, &QTimer::timeout, this, [] {
            if (auto* box = qobject_cast<QDialog*>(QApplication::activeModalWidget())) box->reject();
        });
        closer.start(20);
        for (const img::atn::Op& op : {img::atn::styleOp(style), img::atn::blendOptionsOp(advanced)}) {
            const img::ActionStep step{.command = img::kActionPhotoshopStep, .label = "Style", .values = {img::atn::value(op)}};
            s->setActiveLayer(0);
            const int steps = s->history().count(), at = s->history().index();
            w.actionsPanel()->playSteps({step});
            QVERIFY(s->doc().layer(0).background && !s->doc().layer(0).style && s->doc().layer(0).advanced.isDefault());
            QCOMPARE(s->history().count(), steps);
            QCOMPARE(s->history().index(), at);
            s->setActiveLayer(1);
            QVERIFY(w.actionsPanel()->playSteps({step}));
            QCOMPARE(s->history().index(), at + 1);
        }
        QVERIFY(s->doc().layer(1).style && s->doc().layer(1).advanced.excluded == 2);
    }

    // Calque › Supprimer demande depuis un menu, pas autrement ; la case se retient avec Oui (#30494)
    void menuDeleteAsks()
    {
        MainWindow w;
        show(w);
        Session* s = w.newDocument(60, 60, false)->session();
        for (int k = 0; k < 4; ++k) s->addLayer();
        const QString key = QStringLiteral("dialogs/menuDeleteLayerSkip");
        QSettings().remove(key);
        auto* command = w.command(QStringLiteral("layer.delete"));
        int asked = 0;
        const auto pick = [&](QMessageBox::StandardButton answer, bool tick) {
            QTRY_VERIFY(command->isEnabled());
            QMenu menu(&w);
            menu.addAction(command);
            menu.popup(w.mapToGlobal(QPoint(200, 200)));
            QVERIFY(QTest::qWaitForWindowExposed(&menu));
            QTimer timer;
            connect(&timer, &QTimer::timeout, this, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                timer.stop();
                asked += box->objectName() == QLatin1String("menuDeletePrompt");
                box->checkBox()->setChecked(tick);
                box->button(answer)->click();
            });
            timer.start(20);
            QTest::mouseClick(&menu, Qt::LeftButton, {}, menu.actionGeometry(command).center());
            QCoreApplication::processEvents();
        };
        pick(QMessageBox::No, true);
        QCOMPARE(asked, 1);
        QCOMPARE(s->doc().layerCount(), 5);
        QVERIFY(!QSettings().contains(key));
        QTRY_VERIFY(command->isEnabled());
        command->trigger();
        QCOMPARE(asked, 1);
        QCOMPARE(s->doc().layerCount(), 4);
        pick(QMessageBox::Yes, true);
        QCOMPARE(asked, 2);
        QCOMPARE(s->doc().layerCount(), 3);
        QVERIFY(QSettings().value(key).toBool());
        pick(QMessageBox::Yes, false);
        QCOMPARE(asked, 2);
        QCOMPARE(s->doc().layerCount(), 2);
        QSettings().remove(key);
    }
};

static const UiTestsIn<UiTest417Calques> registered;
#include "test_417_calques.moc"

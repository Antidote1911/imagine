#include "common.h"

#include "../../src/ui/gradientpicker.h"
#include "../../src/ui/icons.h"
#include "../../src/ui/patternpicker.h"
#include "../../src/ui/presetpanel.h"
#include "../../src/ui/selectmaskdialog.h"
#include "../../src/ui/shapepicker.h"

// Échap pendant un glisser, icônes des outils et règles visibles, lot 434
class UiTest434Calques : public UiTests {
    Q_OBJECT

    static QImage iconOf(Tool tool) { return icons::pixmap(QString::fromLatin1(toolInfo(tool).icon), 48, Qt::black).toImage(); }

private slots:
    void init() { QSettings().clear(); }
    void cleanup() { QSettings().clear(); }

    // Échap, bouton tenu : le calque revient, avec ou sans le cadre, la copie d'Alt s'en va, et le relâchement ne fait rien
    void escapeAbandonsALayerDrag()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 80, true);
        Session* s = c->session();
        for (const int x : {10, 40}) {
            s->addLayer();
            s->doc().activeLayer()->pixels.fillRect({x, 10, 20, 20}, {200, 40, 30, 255});
            s->commit(QStringLiteral("Remplir"));
        }
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        const auto left = [&](int i) { return img::contentBounds(s->doc().layer(i)).x; };
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const int step = s->history().index();
        const auto drag = [&](Qt::KeyboardModifiers mods, bool escape) {
            QTest::mousePress(c, Qt::LeftButton, mods, at(50, 20));
            QTest::mouseMove(c, at(60, 25));
            QTest::mouseMove(c, at(75, 30));
            if (escape) QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseMove(c, at(80, 35));
            QTest::mouseRelease(c, Qt::LeftButton, mods, at(80, 35));
        };
        for (const bool outline : {false, true}) {
            w.tools().outlineLayerDrags = outline;
            for (const auto mods : {Qt::NoModifier, Qt::AltModifier}) {
                drag(mods, true);
                QCOMPARE(left(2), 40);
                QCOMPARE(s->doc().layerCount(), 3);
                QCOMPARE(s->doc().active(), 2);
                QCOMPARE(s->history().index(), step);
            }
            // Deux calques, puis avec une sélection emportée
            s->selectLayerRange(1, {1, 2});
            drag(Qt::NoModifier, true);
            QCOMPARE(left(1), 10);
            QCOMPARE(left(2), 40);
            QCOMPARE(s->doc().selectedLayers().size(), size_t(2));
            s->setActiveLayer(2);
            drag(Qt::NoModifier, false); // le geste suivant marche
            QVERIFY(left(2) > 60);
            QCOMPARE(s->history().index(), step + 1);
            s->undo();
        }
        w.dropDocuments();
    }

    // De même pour les pixels sélectionnés, le contour de la sélection, un calque verrouillé et l'arrière-plan
    void escapeAbandonsTheOtherDrags()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 80, false);
        Session* s = c->session();
        s->doc().layer(0).pixels.fillRect({0, 0, 100, 80}, {90, 140, 200, 255});
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({10, 10, 60, 50}, {200, 40, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto at = [&](int x, int y) { return c->fromDoc(QPointF(x, y)).toPoint(); };
        const auto drag = [&] {
            QTest::mousePress(c, Qt::LeftButton, {}, at(30, 30));
            QTest::mouseMove(c, at(40, 35));
            QTest::mouseMove(c, at(50, 40));
            QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseMove(c, at(55, 45));
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(55, 45));
        };
        s->selectMask(img::Mask::rect(100, 80, {20, 20, 20, 20}), QStringLiteral("Sélection"));
        const int step = s->history().index();
        const QImage before = s->render();
        for (const Tool tool : {Tool::Move, Tool::RectMarquee, Tool::Lasso}) {
            w.setTool(tool);
            drag();
            QCOMPARE(s->doc().selection().bounds().x, 20);
            QCOMPARE(s->render(), before);
            QCOMPARE(s->history().index(), step);
        }
        // Un rectangle ou une ellipse en cours : la sélection d'avant reste
        for (const Tool tool : {Tool::RectMarquee, Tool::EllipseMarquee}) {
            w.setTool(tool);
            QTest::mousePress(c, Qt::LeftButton, {}, at(60, 5));
            QTest::mouseMove(c, at(80, 30));
            QTest::mouseMove(c, at(90, 60));
            QTest::keyClick(c, Qt::Key_Escape);
            QTest::mouseRelease(c, Qt::LeftButton, {}, at(90, 60));
            QCOMPARE(s->doc().selection().bounds().x, 20);
            QCOMPARE(s->history().index(), step);
        }
        s->deselect();
        w.setTool(Tool::Move);
        w.tools().move.autoSelect = false;
        s->doc().activeLayer()->locks = img::LockPosition;
        const int locked = s->history().index();
        drag(); // le message ne vient pas : le geste est fini
        QVERIFY(!QApplication::activeModalWidget());
        QCOMPARE(s->history().index(), locked);
        QCOMPARE(img::contentBounds(s->doc().layer(1)).x, 10);
        w.dropDocuments();
    }

    // Gommes, tampons, formes d'historique, masques de texte, Yeux rouges, Remplissage de contour : chacun son icône
    void toolsOfAGroupHaveTheirOwnIcons()
    {
        const std::vector<std::vector<Tool>> groups{{Tool::Eraser, Tool::BackgroundEraser, Tool::MagicEraser},
            {Tool::CloneStamp, Tool::PatternStamp}, {Tool::HistoryBrush, Tool::ArtHistoryBrush, Tool::Remove, Tool::SpotHealing},
            {Tool::HorizontalTypeMask, Tool::VerticalTypeMask, Tool::Type, Tool::VerticalType}, {Tool::OutlineFill, Tool::Lasso}, {Tool::RedEye, Tool::Zoom}};
        for (const auto& group : groups)
            for (size_t i = 0; i < group.size(); ++i) {
                const QImage image = iconOf(group[i]);
                int ink = 0;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) ink += image.pixelColor(x, y).alpha() > 100;
                QVERIFY2(ink > 60, toolInfo(group[i]).icon);
                for (size_t k = 0; k < i; ++k) QVERIFY2(image != iconOf(group[k]), toolInfo(group[i]).icon);
            }
    }

    // Bas des panneaux Dégradés, Motifs et Formes : Créer un groupe, Créer et Supprimer
    void presetPanelsCreateAndDelete()
    {
        auto& store = GradientStore::instance();
        store.reset();
        const auto restore = qScopeGuard([&] { store.reset(); });
        {
            auto* gradients = new GradientPicker;
            gradients->enablePanelActions();
            PresetPanel panel(gradients);
            img::GradientPreset mine = store.groups()[1].items[0];
            panel.addGradientButtons([&] { return mine; });
            panel.resize(320, 360);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            const auto button = [&](const char* name) { return panel.findChild<QToolButton*>(QLatin1String(name)); };
            auto *group = button("presetNewGroup"), *create = button("presetNew"), *remove = button("presetDelete");
            QVERIFY(group && create && remove && group->isVisible() && create->isVisible() && remove->isVisible());
            QVERIFY(!remove->isEnabled());
            const size_t before = store.groups().size();
            group->click();
            QCOMPARE(store.groups().size(), before + 1);
            QCOMPARE(store.groups().back().name, std::string("Groupe"));
            QCOMPARE(gradients->currentItem()->text(0), QStringLiteral("Groupe"));
            QVERIFY(!remove->isEnabled()); // un groupe se supprime par son menu
            const size_t count = store.groups()[0].items.size();
            create->click();
            QCOMPARE(store.groups()[0].items.size(), count + 1);
            QCOMPARE(gradients->currentItem()->text(0), QStringLiteral("Personnalisé"));
            QVERIFY(store.groups()[0].items.back().colors == mine.colors);
            auto* name = panel.findChild<QLineEdit*>(); // aussitôt à renommer
            QVERIFY(name);
            name->setText(QStringLiteral("Le mien"));
            QTest::keyClick(name, Qt::Key_Return);
            QTRY_COMPARE(store.groups()[0].items.back().name, std::string("Le mien"));
            gradients->showPreset(QStringLiteral("Le mien"));
            QVERIFY(remove->isEnabled());
            QTimer::singleShot(0, &panel, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->button(QMessageBox::Yes)->click();
            });
            remove->click();
            QCOMPARE(store.groups()[0].items.size(), count);
        }
        MainWindow w;
        w.show();
        auto* patterns = w.panel(QStringLiteral("patterns"));
        auto* create = patterns->findChild<QToolButton*>(QStringLiteral("presetNew"));
        auto* remove = patterns->findChild<QToolButton*>(QStringLiteral("presetDelete"));
        QVERIFY(create && remove);
        QTRY_VERIFY(!create->isEnabled()); // comme Utiliser comme motif, sans image
        w.newDocument(40, 40, false);
        QTRY_VERIFY(create->isEnabled());
        auto* picker = patterns->findChild<PatternPicker*>();
        picker->clearSelection();
        QVERIFY(!remove->isEnabled());
        picker->showPattern(PatternLibrary::instance().groups()[0].items[0]);
        QVERIFY(remove->isEnabled());
        auto* shapes = w.panel(QStringLiteral("shapes"));
        auto* list = shapes->findChild<ShapePicker*>();
        auto* newShape = shapes->findChild<QToolButton*>(QStringLiteral("shapesNew"));
        QVERIFY(list && newShape && shapes->findChild<QToolButton*>(QStringLiteral("shapesDelete")));
        QVERIFY(!newShape->isEnabled()); // aucun tracé
        const int groups = list->topLevelItemCount();
        shapes->findChild<QToolButton*>(QStringLiteral("shapesNewGroup"))->click();
        QCOMPARE(list->topLevelItemCount(), groups + 1);
        ShapeLibrary::instance().removeGroup(groups);
        w.dropDocuments();
    }

    // Galerie de filtres : la liste des effets grandit avec la boîte, les boutons restent en bas
    void galleryEffectListFillsTheColumn()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(60, 40, false)->session();
        int small = 0, large = 0;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* effects = dlg->findChild<QListWidget*>(QStringLiteral("galleryEffects"));
            dlg->resize(1000, 640);
            QTest::qWait(50);
            small = effects->height();
            dlg->resize(1000, 940);
            QTest::qWait(50);
            large = effects->height();
            dlg->reject();
        });
        w.command(QStringLiteral("filter.filterGallery"))->trigger();
        QVERIFY2(small >= 190, qPrintable(QString::number(small)));
        QVERIFY2(large > small + 100, qPrintable(QStringLiteral("%1 %2").arg(small).arg(large)));
        s->setUnsaved(false);
    }

    // Masque montré seul ou en surimpression : son contour progressif et sa densité s'y voient
    void shownMaskKeepsItsFeather()
    {
        img::Document d(60, 20);
        d.addLayer("c");
        d.layer(0).pixels.fillRect({0, 0, 60, 20}, {255, 255, 255, 255});
        d.layer(0).mask.emplace(uint8_t(255));
        d.layer(0).mask->pixels.fillRect({0, 0, 30, 20}, {0, 0, 0, 255});
        d.setActive(0);
        const auto row = [&](int view) {
            d.maskView = view;
            std::vector<uint8_t> out(60 * 4);
            img::compositeView(d, {0, 10, 60, 1}, out.data(), 60 * 4);
            std::vector<int> v;
            for (int x = 0; x < 60; ++x) v.push_back(out[size_t(x) * 4 + 1]); // vert : gris du masque, ou blanc teinté de rouge
            return v;
        };
        QCOMPARE(row(1)[25], 0);
        QCOMPARE(row(1)[35], 255);
        const int veiled = row(2)[5];
        QVERIFY(veiled < 200 && row(2)[35] == 255);
        d.layer(0).mask->feather = 6;
        auto soft = row(1);
        QVERIFY2(soft[25] > 20 && soft[25] < 110 && soft[35] < 240 && soft[35] > 140, qPrintable(QStringLiteral("%1 %2").arg(soft[25]).arg(soft[35])));
        QVERIFY(row(2)[25] > veiled && row(2)[35] < 255);
        d.layer(0).mask->density = .5f;
        QVERIFY(std::abs(row(1)[2] - 128) < 6);
        // Inversé, il se montre toujours tel qu'il est peint
        d.layer(0).mask->density = 1;
        d.layer(0).mask->inverted = true;
        const auto same = row(1);
        QVERIFY(std::abs(same[25] - soft[25]) <= 2 && std::abs(same[35] - soft[35]) <= 2);
    }

    // Pièce et Déplacement basé sur le contenu posés sur du vide : une alerte. En Destination, la Pièce ne refuse que si la
    // sélection et l'arrivée sont vides toutes les deux
    void emptyPatchAlerts()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(100, 60, false);
        Session* s = c->session();
        s->doc().activeLayer()->pixels.fillRect({50, 0, 50, 60}, {90, 140, 60, 255});
        s->commit(QStringLiteral("Remplir"));
        QStringList alerts;
        connect(c, &CanvasWidget::refused, c, [&](const QString& why) { alerts << why; });
        const auto drag = [&](int x0, int x1) {
            s->combineSelection(img::Mask::rect(100, 60, {x0 - 6, 24, 12, 12}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
            const int step = s->history().index();
            QTimer::singleShot(0, c, [] {
                if (QWidget* box = QApplication::activeModalWidget()) box->close();
            });
            QTest::mousePress(c, Qt::LeftButton, {}, c->fromDoc(QPointF(x0, 30)).toPoint());
            QTest::mouseMove(c, c->fromDoc(QPointF((x0 + x1) / 2, 30)).toPoint());
            QTest::mouseMove(c, c->fromDoc(QPointF(x1, 30)).toPoint());
            QTest::mouseRelease(c, Qt::LeftButton, {}, c->fromDoc(QPointF(x1, 30)).toPoint());
            return s->history().index() - step;
        };
        w.setTool(Tool::Patch);
        w.tools().patch = {};
        w.tools().patch.contentAware = false;
        QCOMPARE(drag(12, 34), 0);
        QCOMPARE(alerts, QStringList{QStringLiteral("Impossible d'utiliser l'outil Pièce : la zone sélectionnée est vide.")});
        w.tools().patch.destination = true;
        QCOMPARE(drag(12, 34), 0);
        QCOMPARE(alerts.size(), 2);
        drag(80, 30); // du plein vers le vide : permis
        QCOMPARE(alerts.size(), 2);
        w.setTool(Tool::ContentAwareMove);
        w.tools().patch.transformOnDrop = false;
        QCOMPARE(drag(12, 34), 0);
        QCOMPARE(alerts.size(), 3);
        QVERIFY(alerts.last().contains(QStringLiteral("la zone sélectionnée est vide")));
        s->setUnsaved(false);
        w.dropDocuments();
    }

    // Groupe masqué au Correcteur et au Tampon, masque d'un calque masqué au Flou et à la Densité − : la barre d'état, sans alerte
    void hiddenTargetsWithoutAlert()
    {
        MainWindow w;
        w.show();
        CanvasWidget* c = w.newDocument(60, 40, false);
        Session* s = c->session();
        QStringList alerts, status;
        connect(c, &CanvasWidget::refused, c, [&](const QString& why) { alerts << why; });
        connect(c, &CanvasWidget::message, c, [&](const QString& text) { status << text; });
        const auto press = [&](Tool tool) {
            alerts.clear();
            status.clear();
            w.setTool(tool);
            QTimer::singleShot(0, c, [] {
                if (QWidget* box = QApplication::activeModalWidget()) box->close();
            });
            QTest::mouseClick(c, Qt::LeftButton, {}, c->fromDoc(QPointF(20, 20)).toPoint());
            return std::pair{alerts.size(), status.filter(QStringLiteral("masqué")).size()};
        };
        s->doc().activeLayer()->visible = false;
        QCOMPARE(press(Tool::Dodge).first, 1); // sur les pixels, l'alerte
        s->doc().activeLayer()->mask.emplace(uint8_t(255));
        s->setEditingMask(true);
        for (const Tool tool : {Tool::Dodge, Tool::Blur}) QCOMPARE(press(tool), std::pair(qsizetype(0), qsizetype(1)));
        s->setEditingMask(false);
        QVERIFY(s->groupSelected(QStringLiteral("Groupe")));
        QVERIFY(s->doc().activeLayer()->group);
        s->doc().activeLayer()->visible = false;
        for (const Tool tool : {Tool::Healing, Tool::CloneStamp}) QCOMPARE(press(tool), std::pair(qsizetype(0), qsizetype(1)));
        s->setUnsaved(false);
        w.dropDocuments();
    }

    // Bouton d'un groupe d'outils tenu puis quitté : la liste s'ouvre tout de suite
    void draggingOffAToolOpensItsGroup()
    {
        MainWindow w;
        w.show();
        w.setTool(Tool::Eraser);
        QToolButton* button = nullptr;
        for (auto* b : w.toolBox()->findChildren<QToolButton*>())
            if (b->menu() && b->isChecked() && b->isVisible()) button = b;
        QVERIFY(button);
        QTest::mousePress(button, Qt::LeftButton, {}, button->rect().center());
        QTest::mouseMove(button, button->rect().center() + QPoint(3, 0));
        QVERIFY(!button->menu()->isVisible());
        QTest::mouseMove(button, QPoint(button->width() + 20, 10));
        QVERIFY(button->menu()->isVisible());
        QMenu* menu = button->menu();
        QAction* last = menu->actions().last();
        const QPoint on = menu->actionGeometry(last).center();
        QTest::mouseMove(menu, on);
        QMouseEvent move(QEvent::MouseMove, on, menu->mapToGlobal(on), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(menu, &move);
        QTest::mouseRelease(menu, Qt::LeftButton, {}, on);
        QTRY_VERIFY(!menu->isVisible());
        QVERIFY(w.tools().tool != Tool::Eraser);
    }

    // Exposition, Lumière : une flèche change la dernière décimale
    void exposureArrowsStepByOneDecimal()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(20, 20, false)->session();
        QList<double> steps;
        QTimer::singleShot(0, &w, [&] {
            auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            for (auto* f : dlg->findChildren<QDoubleSpinBox*>()) steps << f->singleStep();
            dlg->reject();
        });
        w.command(QStringLiteral("image.adjustments.exposure"))->trigger();
        QCOMPARE(steps, (QList<double>{.01, .0001, .01}));
        s->setUnsaved(false);
    }

    // Améliorer le contour : aperçu réduit, le contour ne dépasse pas l'image
    void selectAndMaskAntsStayOnTheImage()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(1663, 47, false)->session();
        s->selectAll();
        SelectMaskDialog d(&w, s, false);
        d.resize(1000, 700);
        d.show();
        d.setView(SelectMaskDialog::View::MarchingAnts);
        QTRY_VERIFY(!d.previewPending() && !d.ants().empty());
        QCOMPARE(d.reduction(), 2);
        QCOMPARE(d.preview().size(), QSize(832, 24)); // 1664 × 48 : un pixel de trop
        qreal right = 0, bottom = 0;
        for (const img::Edge& e : d.ants()) {
            right = std::max(right, d.antPoint(e.x1, e.y1).x());
            bottom = std::max(bottom, d.antPoint(e.x1, e.y1).y());
        }
        QCOMPARE(right, 1663.0);
        QCOMPARE(bottom, 47.0);
        s->setUnsaved(false);
    }

    // Mode d'empilement : chaque calque visible compte pour lui-même, et un contenu tout masqué est refusé
    void stackModeTakesTheVisibleLayers()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 20, 40}, {40, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        s->addLayer();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 40, 40}, {200, 200, 200, 255});
        s->doc().activeLayer()->clipped = true;
        s->commit(QStringLiteral("Remplir"));
        const int top = s->doc().active();
        s->selectLayerRange(0, {0, top});
        const auto run = [&](const char* id) { w.command(QStringLiteral("layer.smartObjects.") + QLatin1String(id))->trigger(); };
        run("convertToSmartObject");
        const auto object = [&]() -> const img::Layer& { return s->doc().layer(s->doc().active()); };
        QVERIFY(object().smart && object().smart->contents);
        run("stackMode.minimum");
        QCOMPARE(int(object().pixelAt(5, 5).r), 40);
        QCOMPARE(int(object().pixelAt(30, 5).r), 200); // le calque écrêté, sans sa base
        run("stackMode.none");
        s->editLayers(
            [&](img::Document& d) {
                img::SmartObject sm = *d.layer(d.active()).smart;
                img::Document inside = *sm.contents;
                for (int i = 0; i < inside.layerCount(); ++i) inside.layer(i).visible = false;
                sm.contents = std::make_shared<const img::Document>(std::move(inside));
                d.layer(d.active()).smart = std::make_shared<const img::SmartObject>(std::move(sm));
                return true;
            },
            QStringLiteral("Masquer"));
        const int step = s->history().index();
        QString said;
        answerBox(&said);
        run("stackMode.mean");
        QCOMPARE(said, QStringLiteral("Le contenu de l'objet dynamique n'a aucun calque visible à combiner."));
        QCOMPARE(s->history().index(), step);
        QVERIFY(!object().smart->stackMode);
        s->setUnsaved(false);
    }

    // Baguette magique : une couche alpha ou un masque montré à la place de l'image est ce qu'elle lit
    void wandReadsTheShownGray()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 40, true)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 10, 40}, {220, 30, 30, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto wand = [&] {
            s->magicWand({5, 5}, 1, 0, true, false, false, img::Mask::Op::Replace);
            return s->doc().selection().bounds();
        };
        QCOMPARE(wand(), (img::Rect{0, 0, 10, 40}));
        // Couche alpha seule : blanche sur 25 pixels de large
        img::AlphaChannel a;
        a.plane = img::channelFromSelection(img::Mask::rect(40, 40, {0, 0, 25, 40}));
        s->doc().channels.push_back(a);
        s->doc().channels.back().visible = true;
        QCOMPARE(wand(), (img::Rect{0, 0, 10, 40})); // l'image se voit encore
        s->doc().colorShown = {false, false, false, false};
        QCOMPARE(wand(), (img::Rect{0, 0, 25, 40}));
        s->doc().colorShown = {true, true, true, true};
        s->doc().channels.clear();
        // Masque de fusion seul (Alt + clic sur sa vignette)
        s->combineSelection(img::Mask::rect(40, 40, {0, 0, 32, 40}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("layer.layerMask.revealSelection"))->trigger();
        QVERIFY(s->doc().activeLayer()->mask);
        s->doc().maskView = 1;
        QCOMPARE(wand(), (img::Rect{0, 0, 32, 40}));
        s->doc().maskView = 0;
        QCOMPARE(wand(), (img::Rect{0, 0, 10, 40}));
        s->setUnsaved(false);
    }

    // Noir et blanc en filtre dynamique : Auto lit l'entrée du filtre, au premier passage comme en le rouvrant
    void blackWhiteAutoReadsUnderTheSmartFilter()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 20, 30}, {204, 51, 51, 255});
        s->doc().activeLayer()->pixels.fillRect({20, 0, 20, 30}, {51, 204, 51, 255});
        s->commit(QStringLiteral("Remplir"));
        const auto autoMix = [&](const std::function<void()>& open, bool keep) {
            QList<double> mix;
            QTimer::singleShot(0, &w, [&] {
                auto* dlg = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dlg) return;
                QTRY_VERIFY(s->previewing());
                dlg->findChild<QPushButton*>(QStringLiteral("bwAuto"))->click();
                for (const auto* f : dlg->findChildren<QDoubleSpinBox*>()) mix << f->value();
                keep ? dlg->accept() : dlg->reject();
            });
            open();
            return mix;
        };
        QAction* command = w.command(QStringLiteral("image.adjustments.blackWhite"));
        const QList<double> plain = autoMix([&] { command->trigger(); }, false);
        QVERIFY(plain.size() >= 6);
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        QVERIFY(s->doc().activeLayer()->smart);
        QCOMPARE(autoMix([&] { command->trigger(); }, true), plain);
        QCOMPARE(s->doc().activeLayer()->smart->filters.size(), size_t(1));
        QCOMPARE(autoMix([&] { w.editSmartFilter(s->doc().active(), 0); }, false), plain);
        s->setUnsaved(false);
    }

    // Correction de l'objectif, Grand-angle adaptatif et Point de fuite : grisés quand un masque ou une couche est ciblé
    void lensFiltersNeedTheLayerPixels()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, false)->session();
        const auto check = [&](bool on) {
            for (const char* id : {"filter.lensCorrection", "filter.adaptiveWideAngle", "filter.vanishingPoint"})
                QCOMPARE(w.command(QLatin1String(id))->isEnabled(), on);
            QVERIFY(w.command(QStringLiteral("filter.liquify"))->isEnabled()); // Fluidité suit la cible
        };
        check(true);
        w.command(QStringLiteral("layer.layerMask.revealAll"))->trigger();
        QVERIFY(s->editingMask());
        check(false);
        s->setEditingMask(false);
        check(true);
        w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
        check(false);
        w.command(QStringLiteral("select.editInQuickMaskMode"))->trigger();
        check(true);
        s->setUnsaved(false);
    }

    // Le masque filtrant suit Taille de l'image et la rotation de l'image
    void filterMaskFollowsTheImage()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, true)->session();
        s->doc().activeLayer()->pixels.fillRect({0, 0, 40, 30}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        w.command(QStringLiteral("layer.smartObjects.convertToSmartObject"))->trigger();
        s->combineSelection(img::Mask::rect(40, 30, {0, 0, 10, 30}), img::Mask::Op::Replace, QStringLiteral("Rectangle de sélection"));
        w.command(QStringLiteral("image.adjustments.invert"))->trigger();
        s->deselect();
        const auto red = [](const img::Document& d, int x, int y) { return int(mergedAt(d, x, y).r); };
        QVERIFY(s->doc().activeLayer()->smart->filterMask);
        QCOMPARE(red(s->doc(), 5, 15), 55); // inversé dans la sélection seulement
        QCOMPARE(red(s->doc(), 15, 15), 200);
        img::Document large = s->doc();
        img::resizeDocument(large, 80, 60, img::Resample::Bicubic);
        QCOMPARE(red(large, 15, 30), 55);
        QCOMPARE(red(large, 30, 30), 200);
        img::Document turned = s->doc();
        img::turnDocument(turned, img::Turn::FlipHorizontal);
        QCOMPARE(red(turned, 35, 15), 55);
        QCOMPARE(red(turned, 5, 15), 200);
        img::Document tilted = s->doc();
        img::rotateDocument(tilted, 90, img::Resample::Bicubic);
        QCOMPARE(red(tilted, tilted.width() / 2, 5), 55);
        QCOMPARE(red(tilted, tilted.width() / 2, tilted.height() - 5), 200);
        s->setUnsaved(false);
    }

    // Style de calque : le nom d'un effet décoché est atténué, et davantage si le calque ne l'a pas
    void uncheckedEffectsAreDimmed()
    {
        MainWindow w;
        w.show();
        Session* s = w.newDocument(40, 30, false)->session();
        s->doc().activeLayer()->pixels.fillRect({5, 5, 20, 20}, {200, 40, 40, 255});
        s->commit(QStringLiteral("Remplir"));
        bool ran = false;
        QTimer::singleShot(0, &w, [&] {
            QWidget* dlg = QApplication::activeModalWidget();
            if (!dlg) return;
            auto* list = dlg->findChild<QTreeWidget*>();
            const auto row = [&](const char* name) { return list->findItems(QString::fromUtf8(name), Qt::MatchExactly).value(0); };
            const QBrush off = dlg->palette().brush(QPalette::PlaceholderText), absent = dlg->palette().brush(QPalette::Disabled, QPalette::Text);
            QCOMPARE(row("Ombre portée")->foreground(0).style(), Qt::NoBrush); // l'effet ouvert, coché
            QCOMPARE(row("Satin")->foreground(0).color(), absent.color());
            row("Ombre portée")->setCheckState(0, Qt::Unchecked);
            QTRY_COMPARE(row("Ombre portée")->foreground(0).color(), off.color());
            QVERIFY(row("Ombre portée")->isSelected() || list->currentItem() == row("Ombre portée"));
            ran = true;
            static_cast<QDialog*>(dlg)->reject();
        });
        w.command(QStringLiteral("layer.layerStyle.dropShadow"))->trigger();
        QVERIFY(ran);
        s->setUnsaved(false);
    }
};

static const UiTestsIn<UiTest434Calques> registered;
#include "test_434_calques.moc"
